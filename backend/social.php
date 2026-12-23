<?php
declare(strict_types=1);

header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: no-store, no-cache, must-revalidate');

function respond(array $data, int $code = 200): void {
    http_response_code($code);
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    exit;
}

if ($_SERVER['REQUEST_METHOD'] === 'OPTIONS') {
    respond(['ok' => true]);
}

$raw = file_get_contents('php://input');
$input = is_string($raw) && $raw !== '' ? json_decode($raw, true) : [];
if (!is_array($input)) {
    $input = [];
}

$action = trim((string)($input['action'] ?? $_GET['action'] ?? 'ping'));

$dataDir = __DIR__ . '/social_data';
$worldsDir = $dataDir . '/worlds';
if (!is_dir($worldsDir) && !@mkdir($worldsDir, 0755, true) && !is_dir($worldsDir)) {
    respond(['ok' => false, 'error' => 'Cannot create social_data directory'], 500);
}
if (!file_exists($dataDir . '/.htaccess')) {
    @file_put_contents($dataDir . '/.htaccess', "Require all denied\nDeny from all\n");
}

try {
    $pdo = new PDO('sqlite:' . $dataDir . '/social.sqlite', null, null, [
        PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
        PDO::ATTR_TIMEOUT => 5,
    ]);
    $pdo->exec('PRAGMA journal_mode = WAL;');
    $pdo->exec('PRAGMA busy_timeout = 5000;');
} catch (Throwable $e) {
    respond(['ok' => false, 'error' => 'SQLite error: ' . $e->getMessage()], 500);
}

$pdo->exec("
CREATE TABLE IF NOT EXISTS users (
    username TEXT PRIMARY KEY COLLATE NOCASE,
    secret_hash TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'offline',
    mc_version TEXT NOT NULL DEFAULT '',
    loader TEXT NOT NULL DEFAULT '',
    world_name TEXT NOT NULL DEFAULT '',
    tunnel_addr TEXT NOT NULL DEFAULT '',
    shared_worlds TEXT NOT NULL DEFAULT '[]',
    last_seen INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE IF NOT EXISTS friend_requests (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    sender TEXT NOT NULL COLLATE NOCASE,
    recipient TEXT NOT NULL COLLATE NOCASE,
    created_at INTEGER NOT NULL,
    UNIQUE(sender, recipient)
);
CREATE TABLE IF NOT EXISTS friends (
    user_a TEXT NOT NULL COLLATE NOCASE,
    user_b TEXT NOT NULL COLLATE NOCASE,
    created_at INTEGER NOT NULL,
    PRIMARY KEY(user_a, user_b)
);
CREATE TABLE IF NOT EXISTS friend_perms (
    owner TEXT NOT NULL COLLATE NOCASE,
    target TEXT NOT NULL COLLATE NOCASE,
    allow_online INTEGER NOT NULL DEFAULT 1,
    allow_menu INTEGER NOT NULL DEFAULT 0,
    allow_offline INTEGER NOT NULL DEFAULT 0,
    shared_world TEXT NOT NULL DEFAULT '',
    PRIMARY KEY(owner, target)
);
CREATE TABLE IF NOT EXISTS messages (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    sender TEXT NOT NULL COLLATE NOCASE,
    recipient TEXT NOT NULL COLLATE NOCASE,
    text TEXT NOT NULL,
    created_at INTEGER NOT NULL,
    is_read INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_msg_pair ON messages(sender, recipient, id);
CREATE TABLE IF NOT EXISTS host_requests (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    owner TEXT NOT NULL COLLATE NOCASE,
    requester TEXT NOT NULL COLLATE NOCASE,
    world_name TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS cloud_worlds (
    owner TEXT NOT NULL COLLATE NOCASE,
    world_name TEXT NOT NULL COLLATE NOCASE,
    mc_version TEXT NOT NULL DEFAULT '',
    file_path TEXT NOT NULL DEFAULT '',
    size_bytes INTEGER NOT NULL DEFAULT 0,
    version_num INTEGER NOT NULL DEFAULT 1,
    updated_at INTEGER NOT NULL DEFAULT 0,
    updated_by TEXT NOT NULL DEFAULT '',
    active_host TEXT NOT NULL DEFAULT '',
    active_tunnel TEXT NOT NULL DEFAULT '',
    lease_at INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY(owner, world_name)
);
");

function cleanNick(?string $s): string {
    $s = trim((string)$s);
    if (!preg_match('/^[A-Za-z0-9_]{3,16}$/', $s)) {
        return '';
    }
    return $s;
}

function normPair(string $u1, string $u2): array {
    return strcasecmp($u1, $u2) <= 0 ? [$u1, $u2] : [$u2, $u1];
}

function authUser(PDO $pdo, string $username, string $secret): void {
    $stmt = $pdo->prepare('SELECT secret_hash FROM users WHERE username = ?');
    $stmt->execute([$username]);
    $row = $stmt->fetch(PDO::FETCH_ASSOC);
    $hash = $secret !== '' ? hash('sha256', $secret) : hash('sha256', 'legacy:' . strtolower($username));
    if (!$row) {
        $ins = $pdo->prepare("INSERT INTO users (username, secret_hash, status, last_seen) VALUES (?, ?, 'online', ?)");
        $ins->execute([$username, $hash, time()]);
        return;
    }
    if ($secret !== '' && !hash_equals((string)$row['secret_hash'], $hash)) {
        // Разрешаем смену локального ключа при запуске с другого ПК, ВМ или новой сборки
        $upd = $pdo->prepare('UPDATE users SET secret_hash = ? WHERE username = ?');
        $upd->execute([$hash, $username]);
    }
}

function areFriends(PDO $pdo, string $u1, string $u2): bool {
    [$a, $b] = normPair($u1, $u2);
    $stmt = $pdo->prepare('SELECT 1 FROM friends WHERE user_a = ? AND user_b = ?');
    $stmt->execute([$a, $b]);
    return (bool)$stmt->fetchColumn();
}

function safeWorldKey(string $s): string {
    return preg_replace('/[^A-Za-z0-9_.-]/', '_', $s) ?: 'world';
}

$now = time();

if ($action === 'ping') {
    respond(['ok' => true, 'time' => $now]);
}

$user = cleanNick($input['user'] ?? '');
$secret = trim((string)($input['secret'] ?? ''));
if ($user === '') {
    respond(['ok' => false, 'error' => 'Invalid username'], 400);
}
authUser($pdo, $user, $secret);

switch ($action) {
    case 'heartbeat': {
        $status = (string)($input['status'] ?? 'menu');
        if (!in_array($status, ['menu', 'in_world', 'server', 'offline'], true)) {
            $status = 'menu';
        }
        $mcVersion = substr(trim((string)($input['mcVersion'] ?? '')), 0, 24);
        $loader = substr(trim((string)($input['loader'] ?? '')), 0, 24);
        $worldName = substr(trim((string)($input['worldName'] ?? '')), 0, 64);
        $tunnelAddr = substr(trim((string)($input['tunnelAddr'] ?? '')), 0, 128);
        $sharedWorlds = $input['sharedWorlds'] ?? [];
        if (!is_array($sharedWorlds)) $sharedWorlds = [];
        $sharedJson = json_encode(array_slice($sharedWorlds, 0, 20), JSON_UNESCAPED_UNICODE);

        $stmt = $pdo->prepare('UPDATE users SET status=?, mc_version=?, loader=?, world_name=?, tunnel_addr=?, shared_worlds=?, last_seen=? WHERE username=?');
        $stmt->execute([$status, $mcVersion, $loader, $worldName, $tunnelAddr, $sharedJson, $now, $user]);

        // Refresh cloud world host lease if we are currently hosting a cloud world
        $cloudOwner = cleanNick($input['cloudOwner'] ?? '');
        $cloudWorld = trim((string)($input['cloudWorld'] ?? ''));
        if ($cloudOwner !== '' && $cloudWorld !== '' && $tunnelAddr !== '') {
            $cw = $pdo->prepare('UPDATE cloud_worlds SET active_host=?, active_tunnel=?, lease_at=? WHERE owner=? AND world_name=?');
            $cw->execute([$user, $tunnelAddr, $now, $cloudOwner, $cloudWorld]);
        }

        respond(['ok' => true, 'time' => $now]);
    }

    case 'friends_state': {
        $stmt = $pdo->prepare('SELECT CASE WHEN LOWER(user_a)=LOWER(?) THEN user_b ELSE user_a END AS peer FROM friends WHERE user_a=? OR user_b=?');
        $stmt->execute([$user, $user, $user]);
        $peers = $stmt->fetchAll(PDO::FETCH_COLUMN);

        $friendsOut = [];
        foreach ($peers as $peer) {
            $uStmt = $pdo->prepare('SELECT username, status, mc_version, loader, world_name, tunnel_addr, shared_worlds, last_seen FROM users WHERE username=?');
            $uStmt->execute([$peer]);
            $u = $uStmt->fetch(PDO::FETCH_ASSOC) ?: [
                'username' => $peer, 'status' => 'offline', 'mc_version' => '', 'loader' => '',
                'world_name' => '', 'tunnel_addr' => '', 'shared_worlds' => '[]', 'last_seen' => 0
            ];

            $isOnline = ((int)$u['last_seen'] > 0) && (($now - (int)$u['last_seen']) <= 30) && ($u['status'] !== 'offline');
            $effectiveStatus = $isOnline ? (string)$u['status'] : 'offline';

            // Their permissions FOR ME (can I join them?)
            $pTheir = $pdo->prepare('SELECT allow_online, allow_menu, allow_offline, shared_world FROM friend_perms WHERE owner=? AND target=?');
            $pTheir->execute([$peer, $user]);
            $theirPerms = $pTheir->fetch(PDO::FETCH_ASSOC) ?: ['allow_online' => 1, 'allow_menu' => 0, 'allow_offline' => 0, 'shared_world' => ''];

            // My permissions FOR THEM (settings gear!)
            $pMy = $pdo->prepare('SELECT allow_online, allow_menu, allow_offline, shared_world FROM friend_perms WHERE owner=? AND target=?');
            $pMy->execute([$user, $peer]);
            $myPerms = $pMy->fetch(PDO::FETCH_ASSOC) ?: ['allow_online' => 1, 'allow_menu' => 0, 'allow_offline' => 0, 'shared_world' => ''];

            // Check if a cloud world exists for this peer
            $cwRow = null;
            if ((int)$theirPerms['allow_offline'] === 1) {
                $cwStmt = $pdo->prepare('SELECT world_name, mc_version, size_bytes, version_num, updated_at, active_host, active_tunnel, lease_at FROM cloud_worlds WHERE owner=? ORDER BY updated_at DESC LIMIT 1');
                $cwStmt->execute([$peer]);
                $cwRow = $cwStmt->fetch(PDO::FETCH_ASSOC) ?: null;
            }

            $canJoin = false;
            $joinMode = 'none';
            $tunnelAddr = '';
            $joinWorld = (string)$u['world_name'];
            $joinMcVersion = (string)$u['mc_version'];

            if ($isOnline && $effectiveStatus === 'in_world' && (int)$theirPerms['allow_online'] === 1 && $u['tunnel_addr'] !== '') {
                $canJoin = true;
                $joinMode = 'live';
                $tunnelAddr = (string)$u['tunnel_addr'];
            } elseif ($isOnline && $effectiveStatus === 'in_world' && (int)$theirPerms['allow_online'] === 1) {
                $canJoin = true;
                $joinMode = 'menu_host';
            } elseif ($isOnline && $effectiveStatus === 'menu' && (int)$theirPerms['allow_menu'] === 1) {
                $sharedName = trim((string)$theirPerms['shared_world']);
                if ($sharedName !== '') {
                    $canJoin = true;
                    $joinMode = 'menu_host';
                    $joinWorld = $sharedName;
                }
            } elseif ((int)$theirPerms['allow_offline'] === 1 && $cwRow && (int)$cwRow['size_bytes'] > 0) {
                $canJoin = true;
                $joinMcVersion = (string)$cwRow['mc_version'];
                $joinWorld = (string)$cwRow['world_name'];
                $leaseFresh = ((int)$cwRow['lease_at'] > 0) && (($now - (int)$cwRow['lease_at']) <= 30) && ($cwRow['active_tunnel'] !== '');
                if ($leaseFresh) {
                    $joinMode = 'cloud_live';
                    $tunnelAddr = (string)$cwRow['active_tunnel'];
                } else {
                    $joinMode = 'cloud_download';
                }
            }

            $uCntStmt = $pdo->prepare('SELECT COUNT(*) FROM messages WHERE sender=? AND recipient=? AND is_read=0');
            $uCntStmt->execute([$peer, $user]);
            $unread = (int)$uCntStmt->fetchColumn();

            $lastMsgStmt = $pdo->prepare('SELECT id, sender, text, created_at FROM messages WHERE (sender=? AND recipient=?) OR (sender=? AND recipient=?) ORDER BY id DESC LIMIT 1');
            $lastMsgStmt->execute([$user, $peer, $peer, $user]);
            $lastMsg = $lastMsgStmt->fetch(PDO::FETCH_ASSOC) ?: null;

            $friendsOut[] = [
                'username' => (string)$u['username'],
                'online' => $isOnline,
                'status' => $effectiveStatus,
                'mcVersion' => $joinMcVersion,
                'loader' => (string)$u['loader'],
                'worldName' => $joinWorld,
                'canJoin' => $canJoin,
                'joinMode' => $joinMode,
                'tunnelAddr' => $tunnelAddr,
                'unread' => $unread,
                'lastMessage' => $lastMsg ? (string)$lastMsg['text'] : '',
                'lastMessageTime' => $lastMsg ? (int)$lastMsg['created_at'] : 0,
                'cloudVersion' => $cwRow ? (int)$cwRow['version_num'] : 0,
                'cloudUpdatedAt' => $cwRow ? (int)$cwRow['updated_at'] : 0,
                'myPerms' => [
                    'allowOnline' => (int)$myPerms['allow_online'] === 1,
                    'allowMenu' => (int)$myPerms['allow_menu'] === 1,
                    'allowOffline' => (int)$myPerms['allow_offline'] === 1,
                    'sharedWorld' => (string)$myPerms['shared_world'],
                ],
                'theirPerms' => [
                    'allowOnline' => (int)$theirPerms['allow_online'] === 1,
                    'allowMenu' => (int)$theirPerms['allow_menu'] === 1,
                    'allowOffline' => (int)$theirPerms['allow_offline'] === 1,
                    'sharedWorld' => (string)$theirPerms['shared_world'],
                ],
            ];
        }

        $incStmt = $pdo->prepare('SELECT sender FROM friend_requests WHERE recipient=? ORDER BY created_at DESC');
        $incStmt->execute([$user]);
        $incoming = $incStmt->fetchAll(PDO::FETCH_COLUMN);

        $outStmt = $pdo->prepare('SELECT recipient FROM friend_requests WHERE sender=? ORDER BY created_at DESC');
        $outStmt->execute([$user]);
        $outgoing = $outStmt->fetchAll(PDO::FETCH_COLUMN);

        // Pending auto-host requests (< 45 sec) for this owner
        $hrStmt = $pdo->prepare('SELECT id, requester, world_name, created_at FROM host_requests WHERE owner=? AND created_at>=? ORDER BY id DESC LIMIT 5');
        $hrStmt->execute([$user, $now - 45]);
        $startRequests = $hrStmt->fetchAll(PDO::FETCH_ASSOC);

        respond([
            'ok' => true,
            'time' => $now,
            'friends' => $friendsOut,
            'incoming' => $incoming,
            'outgoing' => $outgoing,
            'startRequests' => $startRequests,
        ]);
    }

    case 'friend_add': {
        $target = cleanNick($input['target'] ?? '');
        if ($target === '' || strcasecmp($target, $user) === 0) {
            respond(['ok' => false, 'error' => 'Некорректный ник'], 400);
        }
        if (areFriends($pdo, $user, $target)) {
            respond(['ok' => true, 'message' => "$target уже в друзьях!"]);
        }
        // Check reverse request -> auto-accept!
        $rev = $pdo->prepare('SELECT id FROM friend_requests WHERE sender=? AND recipient=?');
        $rev->execute([$target, $user]);
        if ($rev->fetchColumn()) {
            $pdo->prepare('DELETE FROM friend_requests WHERE (sender=? AND recipient=?) OR (sender=? AND recipient=?)')
                ->execute([$user, $target, $target, $user]);
            [$a, $b] = normPair($user, $target);
            $pdo->prepare('INSERT OR IGNORE INTO friends (user_a, user_b, created_at) VALUES (?, ?, ?)')->execute([$a, $b, $now]);
            respond(['ok' => true, 'accepted' => true, 'message' => "$target принят в друзья!"]);
        }
        $pdo->prepare('INSERT OR IGNORE INTO friend_requests (sender, recipient, created_at) VALUES (?, ?, ?)')->execute([$user, $target, $now]);
        respond(['ok' => true, 'accepted' => false, 'message' => "Заявка в друзья отправлена $target!"]);
    }

    case 'friend_accept': {
        $from = cleanNick($input['from'] ?? '');
        if ($from === '') respond(['ok' => false, 'error' => 'Invalid nick'], 400);
        $pdo->prepare('DELETE FROM friend_requests WHERE (sender=? AND recipient=?) OR (sender=? AND recipient=?)')
            ->execute([$from, $user, $user, $from]);
        [$a, $b] = normPair($user, $from);
        $pdo->prepare('INSERT OR IGNORE INTO friends (user_a, user_b, created_at) VALUES (?, ?, ?)')->execute([$a, $b, $now]);
        respond(['ok' => true, 'message' => "Друг $from добавлен!"]);
    }

    case 'friend_decline': {
        $from = cleanNick($input['from'] ?? '');
        if ($from !== '') {
            $pdo->prepare('DELETE FROM friend_requests WHERE sender=? AND recipient=?')->execute([$from, $user]);
        }
        respond(['ok' => true]);
    }

    case 'friend_remove': {
        $target = cleanNick($input['target'] ?? '');
        if ($target !== '') {
            [$a, $b] = normPair($user, $target);
            $pdo->prepare('DELETE FROM friends WHERE user_a=? AND user_b=?')->execute([$a, $b]);
            $pdo->prepare('DELETE FROM friend_perms WHERE (owner=? AND target=?) OR (owner=? AND target=?)')
                ->execute([$user, $target, $target, $user]);
        }
        respond(['ok' => true]);
    }

    case 'friend_perms': {
        $target = cleanNick($input['target'] ?? '');
        if ($target === '' || !areFriends($pdo, $user, $target)) {
            respond(['ok' => false, 'error' => 'Игрок не в друзьях'], 403);
        }
        $allowOnline = !empty($input['allowOnline']) ? 1 : 0;
        $allowMenu = !empty($input['allowMenu']) ? 1 : 0;
        $allowOffline = !empty($input['allowOffline']) ? 1 : 0;
        $sharedWorld = substr(trim((string)($input['sharedWorld'] ?? '')), 0, 64);

        $stmt = $pdo->prepare('INSERT INTO friend_perms (owner, target, allow_online, allow_menu, allow_offline, shared_world)
                               VALUES (?, ?, ?, ?, ?, ?)
                               ON CONFLICT(owner, target) DO UPDATE SET
                               allow_online=excluded.allow_online, allow_menu=excluded.allow_menu,
                               allow_offline=excluded.allow_offline, shared_world=excluded.shared_world');
        $stmt->execute([$user, $target, $allowOnline, $allowMenu, $allowOffline, $sharedWorld]);
        respond(['ok' => true]);
    }

    case 'chat_send': {
        $to = cleanNick($input['to'] ?? '');
        $text = trim((string)($input['text'] ?? ''));
        if ($to === '' || $text === '') {
            respond(['ok' => false, 'error' => 'Empty peer or text'], 400);
        }
        if (mb_strlen($text, 'UTF-8') > 1000) {
            $text = mb_substr($text, 0, 1000, 'UTF-8');
        }
        $stmt = $pdo->prepare('INSERT INTO messages (sender, recipient, text, created_at, is_read) VALUES (?, ?, ?, ?, 0)');
        $stmt->execute([$user, $to, $text, $now]);
        $id = (int)$pdo->lastInsertId();
        respond(['ok' => true, 'id' => $id, 'createdAt' => $now]);
    }

    case 'chat_history': {
        $peer = cleanNick($input['peer'] ?? '');
        $sinceId = (int)($input['sinceId'] ?? 0);
        if ($peer === '') {
            respond(['ok' => false, 'error' => 'Invalid peer'], 400);
        }
        $stmt = $pdo->prepare('SELECT id, sender, recipient, text, created_at AS createdAt
                               FROM messages
                               WHERE ((sender=? AND recipient=?) OR (sender=? AND recipient=?)) AND id > ?
                               ORDER BY id ASC LIMIT 200');
        $stmt->execute([$user, $peer, $peer, $user, $sinceId]);
        $rows = $stmt->fetchAll(PDO::FETCH_ASSOC);

        // Mark incoming as read
        $pdo->prepare('UPDATE messages SET is_read=1 WHERE sender=? AND recipient=? AND is_read=0')->execute([$peer, $user]);
        respond(['ok' => true, 'messages' => $rows]);
    }

    case 'request_host': {
        $owner = cleanNick($input['owner'] ?? '');
        $worldName = substr(trim((string)($input['worldName'] ?? '')), 0, 64);
        if ($owner === '' || !areFriends($pdo, $user, $owner)) {
            respond(['ok' => false, 'error' => 'Нет доступа к другу'], 403);
        }
        $pStmt = $pdo->prepare('SELECT allow_online, allow_menu, shared_world FROM friend_perms WHERE owner=? AND target=?');
        $pStmt->execute([$owner, $user]);
        $perm = $pStmt->fetch(PDO::FETCH_ASSOC);
        $uStmt = $pdo->prepare('SELECT status, world_name, last_seen FROM users WHERE username=?');
        $uStmt->execute([$owner]);
        $ownerRow = $uStmt->fetch(PDO::FETCH_ASSOC);
        $ownerOnline = $ownerRow && ((int)$ownerRow['last_seen'] > 0) && (($now - (int)$ownerRow['last_seen']) <= 30);
        $inWorldAllowed = $ownerOnline && ($ownerRow['status'] === 'in_world') && (!$perm || (int)$perm['allow_online'] === 1);
        $menuAllowed = $perm && (int)$perm['allow_menu'] === 1;
        if (!$inWorldAllowed && !$menuAllowed) {
            respond(['ok' => false, 'error' => 'Друг не разрешил вход в свой мир'], 403);
        }
        if ($worldName === '' && $ownerRow && $ownerRow['status'] === 'in_world') {
            $worldName = (string)$ownerRow['world_name'];
        }
        if ($worldName === '' && $perm) $worldName = (string)$perm['shared_world'];
        $pdo->prepare('INSERT INTO host_requests (owner, requester, world_name, created_at) VALUES (?, ?, ?, ?)')
            ->execute([$owner, $user, $worldName, $now]);
        respond(['ok' => true, 'worldName' => $worldName]);
    }

    case 'clear_host_requests': {
        $pdo->prepare('DELETE FROM host_requests WHERE owner=?')->execute([$user]);
        respond(['ok' => true]);
    }

    case 'world_upload_chunk': {
        $owner = cleanNick($input['owner'] ?? $user);
        $worldName = trim((string)($input['worldName'] ?? ''));
        $uploadId = preg_replace('/[^A-Za-z0-9_-]/', '', (string)($input['uploadId'] ?? 'u1'));
        $chunkIdx = (int)($input['index'] ?? 0);
        $b64 = (string)($input['data'] ?? '');
        if ($owner === '' || $worldName === '' || $b64 === '') {
            respond(['ok' => false, 'error' => 'Invalid chunk params'], 400);
        }
        if (strcasecmp($owner, $user) !== 0) {
            $pStmt = $pdo->prepare('SELECT allow_offline FROM friend_perms WHERE owner=? AND target=?');
            $pStmt->execute([$owner, $user]);
            $p = $pStmt->fetch(PDO::FETCH_ASSOC);
            if (!$p || (int)$p['allow_offline'] !== 1) {
                respond(['ok' => false, 'error' => 'Нет прав на синхронизацию мира'], 403);
            }
        }
        $rawChunk = base64_decode($b64, true);
        if ($rawChunk === false) {
            respond(['ok' => false, 'error' => 'Bad base64'], 400);
        }
        $partPath = $worldsDir . '/' . safeWorldKey($owner . '__' . $worldName) . '_' . $uploadId . '.part';
        if ($chunkIdx === 0) {
            @unlink($partPath);
        }
        $currentSize = file_exists($partPath) ? filesize($partPath) : 0;
        if ($currentSize + strlen($rawChunk) > 60 * 1024 * 1024) {
            @unlink($partPath);
            respond(['ok' => false, 'error' => 'Архив мира превышает лимит 60 МБ для веб-хранилища'], 413);
        }
        file_put_contents($partPath, $rawChunk, FILE_APPEND | LOCK_EX);
        respond(['ok' => true, 'bytes' => $currentSize + strlen($rawChunk)]);
    }

    case 'world_commit': {
        $owner = cleanNick($input['owner'] ?? $user);
        $worldName = trim((string)($input['worldName'] ?? ''));
        $mcVersion = substr(trim((string)($input['mcVersion'] ?? '')), 0, 24);
        $uploadId = preg_replace('/[^A-Za-z0-9_-]/', '', (string)($input['uploadId'] ?? 'u1'));
        $releaseLease = !empty($input['releaseLease']);
        $key = safeWorldKey($owner . '__' . $worldName);
        $partPath = $worldsDir . '/' . $key . '_' . $uploadId . '.part';
        $finalPath = $worldsDir . '/' . $key . '.zip';
        if (!file_exists($partPath)) {
            respond(['ok' => false, 'error' => 'Upload buffer missing'], 404);
        }
        if (!@rename($partPath, $finalPath)) {
            @copy($partPath, $finalPath);
            @unlink($partPath);
        }
        $sz = (int)filesize($finalPath);
        $stmt = $pdo->prepare("INSERT INTO cloud_worlds (owner, world_name, mc_version, file_path, size_bytes, version_num, updated_at, updated_by, active_host, active_tunnel, lease_at)
                               VALUES (?, ?, ?, ?, ?, 1, ?, ?, '', '', 0)
                               ON CONFLICT(owner, world_name) DO UPDATE SET
                               mc_version=excluded.mc_version, file_path=excluded.file_path,
                               size_bytes=excluded.size_bytes, version_num=cloud_worlds.version_num + 1,
                               updated_at=excluded.updated_at, updated_by=excluded.updated_by" .
                               ($releaseLease ? ", active_host='', active_tunnel='', lease_at=0" : ''));
        $stmt->execute([$owner, $worldName, $mcVersion, $finalPath, $sz, $now, $user]);
        respond(['ok' => true, 'sizeBytes' => $sz]);
    }

    case 'world_acquire_host': {
        $owner = cleanNick($input['owner'] ?? '');
        $worldName = trim((string)($input['worldName'] ?? ''));
        if ($owner === '' || $worldName === '') {
            respond(['ok' => false, 'error' => 'Invalid params'], 400);
        }
        if (strcasecmp($owner, $user) !== 0) {
            $pStmt = $pdo->prepare('SELECT allow_offline FROM friend_perms WHERE owner=? AND target=?');
            $pStmt->execute([$owner, $user]);
            $p = $pStmt->fetch(PDO::FETCH_ASSOC);
            if (!$p || (int)$p['allow_offline'] !== 1) {
                respond(['ok' => false, 'error' => 'Нет прав на этот облачный мир'], 403);
            }
        }
        $cw = $pdo->prepare('SELECT * FROM cloud_worlds WHERE owner=? AND world_name=?');
        $cw->execute([$owner, $worldName]);
        $row = $cw->fetch(PDO::FETCH_ASSOC);
        if (!$row || !file_exists((string)$row['file_path'])) {
            respond(['ok' => false, 'error' => 'Облачный мир ещё не загружен владельцем'], 404);
        }
        $leaseFresh = ((int)$row['lease_at'] > 0) && (($now - (int)$row['lease_at']) <= 30) && ($row['active_tunnel'] !== '');
        if ($leaseFresh && strcasecmp((string)$row['active_host'], $user) !== 0) {
            respond([
                'ok' => true,
                'role' => 'join',
                'host' => (string)$row['active_host'],
                'tunnelAddr' => (string)$row['active_tunnel'],
                'mcVersion' => (string)$row['mc_version']
            ]);
        }
        $pdo->prepare("UPDATE cloud_worlds SET active_host=?, active_tunnel='', lease_at=? WHERE owner=? AND world_name=?")
            ->execute([$user, $now, $owner, $worldName]);
        respond([
            'ok' => true,
            'role' => 'download_and_host',
            'sizeBytes' => (int)$row['size_bytes'],
            'versionNum' => (int)$row['version_num'],
            'mcVersion' => (string)$row['mc_version']
        ]);
    }

    case 'world_download_chunk': {
        $owner = cleanNick($input['owner'] ?? '');
        $worldName = trim((string)($input['worldName'] ?? ''));
        $offset = max(0, (int)($input['offset'] ?? 0));
        $length = min(1024 * 1024, max(65536, (int)($input['length'] ?? 524288)));
        if (strcasecmp($owner, $user) !== 0) {
            $pStmt = $pdo->prepare('SELECT allow_offline FROM friend_perms WHERE owner=? AND target=?');
            $pStmt->execute([$owner, $user]);
            $p = $pStmt->fetch(PDO::FETCH_ASSOC);
            if (!$p || (int)$p['allow_offline'] !== 1) {
                respond(['ok' => false, 'error' => 'Forbidden'], 403);
            }
        }
        $cw = $pdo->prepare('SELECT file_path, size_bytes FROM cloud_worlds WHERE owner=? AND world_name=?');
        $cw->execute([$owner, $worldName]);
        $row = $cw->fetch(PDO::FETCH_ASSOC);
        if (!$row || !file_exists((string)$row['file_path'])) {
            respond(['ok' => false, 'error' => 'Not found'], 404);
        }
        $fp = fopen((string)$row['file_path'], 'rb');
        fseek($fp, $offset);
        $chunk = fread($fp, $length);
        fclose($fp);
        respond([
            'ok' => true,
            'offset' => $offset,
            'totalSize' => (int)$row['size_bytes'],
            'eof' => ($offset + strlen((string)$chunk)) >= (int)$row['size_bytes'],
            'data' => base64_encode((string)$chunk)
        ]);
    }

    default:
        respond(['ok' => false, 'error' => 'Unknown action'], 400);
}
