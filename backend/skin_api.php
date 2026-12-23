<?php
declare(strict_types=1);

header('Content-Type: application/json; charset=utf-8');
header('Access-Control-Allow-Origin: *');
header('Access-Control-Allow-Methods: GET, POST, OPTIONS');
header('Access-Control-Allow-Headers: Content-Type');
header('Cache-Control: no-store, no-cache, must-revalidate');

if ($_SERVER['REQUEST_METHOD'] === 'OPTIONS') {
    http_response_code(204);
    exit;
}

require_once __DIR__ . '/db.php';

function replyJson(array $data, int $code = 200): never {
    http_response_code($code);
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    exit;
}

function getSkinsMetaPath(): string {
    return __DIR__ . '/uploads/skins_meta.json';
}

function readSkinsMeta(): array {
    $path = getSkinsMetaPath();
    if (!file_exists($path)) return [];
    $raw = @file_get_contents($path);
    $arr = is_string($raw) ? json_decode($raw, true) : null;
    return is_array($arr) ? $arr : [];
}

function writeSkinsMeta(array $meta): void {
    $dir = __DIR__ . '/uploads';
    if (!is_dir($dir)) @mkdir($dir, 0755, true);
    @file_put_contents(getSkinsMetaPath(), json_encode($meta, JSON_PRETTY_PRINT | JSON_UNESCAPED_UNICODE), LOCK_EX);
}

function getUserSkinModel(string $username): string {
    $meta = readSkinsMeta();
    $key = strtolower($username);
    $m = (string)($meta[$key]['model'] ?? 'default');
    return ($m === 'slim') ? 'slim' : 'default';
}

function setUserSkinModel(string $username, string $model): string {
    $clean = ($model === 'slim') ? 'slim' : 'default';
    $meta = readSkinsMeta();
    $key = strtolower($username);
    if (!isset($meta[$key]) || !is_array($meta[$key])) $meta[$key] = [];
    $meta[$key]['model'] = $clean;
    writeSkinsMeta($meta);
    return $clean;
}

function getUserShowAvatar(string $username): bool {
    $meta = readSkinsMeta();
    $key = strtolower($username);
    if (!isset($meta[$key]) || !array_key_exists('showAvatar', $meta[$key])) return true;
    return (bool)$meta[$key]['showAvatar'];
}

function findAccount(PDO $pdo, string $username): ?array {
    $stmt = $pdo->prepare('SELECT id, username, password, skin_file, cape_file, created_at FROM users WHERE LOWER(username) = LOWER(?) LIMIT 1');
    $stmt->execute([$username]);
    $row = $stmt->fetch(PDO::FETCH_ASSOC);
    return $row ?: null;
}

function verifyAccountPassword(array $account, string $password): bool {
    if ($password === '') return false;
    $stored = (string)$account['password'];
    return password_verify($password, $stored)
        || hash_equals($stored, hash('sha256', $password))
        || hash_equals($stored, md5($password))
        || hash_equals($stored, $password);
}

function resolveUserSkinPath(array $account): ?string {
    $skinDir = __DIR__ . '/uploads/skins/';
    $u = (string)$account['username'];
    if (file_exists($skinDir . $u . '.png')) return $skinDir . $u . '.png';
    if (!empty($account['skin_file']) && file_exists($skinDir . $account['skin_file'])) return $skinDir . $account['skin_file'];
    return null;
}

function buildUserSkinPayload(array $account): array {
    $u = (string)$account['username'];
    $skinPath = resolveUserSkinPath($account);
    $defaultPath = __DIR__ . '/uploads/skins/steve.png';
    $effectiveSkin = $skinPath ?? (file_exists($defaultPath) ? $defaultPath : null);
    $skinHash = $effectiveSkin ? hash_file('sha256', $effectiveSkin) : '';
    $skinVer = $effectiveSkin ? (string)filemtime($effectiveSkin) : '0';

    $capePath = null;
    if (!empty($account['cape_file'])) {
        $cand = __DIR__ . '/uploads/capes/' . $account['cape_file'];
        if (file_exists($cand)) $capePath = $cand;
    }
    $capeHash = $capePath ? hash_file('sha256', $capePath) : '';
    $capeVer = $capePath ? (string)filemtime($capePath) : '0';

    $scheme = (!empty($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== 'off') ? 'https' : 'http';
    $host = $_SERVER['HTTP_HOST'] ?? 'gruppasrp.pp.ua';
    $base = $scheme . '://' . $host . rtrim(dirname($_SERVER['SCRIPT_NAME']), '/');

    return [
        'ok' => true,
        'username' => $u,
        'skinModel' => getUserSkinModel($u),
        'showAvatar' => getUserShowAvatar($u),
        'hasCustomSkin' => $skinPath !== null,
        'skinUrl' => $base . '/get_skin.php?user=' . rawurlencode($u) . '&v=' . $skinVer,
        'skinHash' => $skinHash,
        'hasCape' => $capePath !== null,
        'capeUrl' => $capePath ? ($base . '/cape.php?user=' . rawurlencode($u) . '&v=' . $capeVer) : '',
        'capeHash' => $capeHash,
    ];
}

$rawInput = file_get_contents('php://input');
$input = (is_string($rawInput) && $rawInput !== '') ? json_decode($rawInput, true) : [];
if (!is_array($input)) $input = [];

$action = trim((string)($input['action'] ?? $_GET['action'] ?? 'info'));

if ($_SERVER['REQUEST_METHOD'] === 'GET' || $action === 'info') {
    $user = trim((string)($_GET['user'] ?? $input['username'] ?? ''));
    if ($user === '') {
        replyJson(['ok' => false, 'error' => 'Укажите пользователя'], 400);
    }
    $acc = findAccount($pdo, $user);
    if (!$acc) {
        replyJson(['ok' => false, 'error' => 'Аккаунт не найден'], 404);
    }
    replyJson(buildUserSkinPayload($acc));
}

$username = trim((string)($input['username'] ?? ''));
$password = (string)($input['password'] ?? '');
$acc = $username !== '' ? findAccount($pdo, $username) : null;
if (!$acc || !verifyAccountPassword($acc, $password)) {
    replyJson(['ok' => false, 'error' => 'Неверный логин или пароль'], 401);
}
$canonUser = (string)$acc['username'];

if ($action === 'set_model') {
    $model = (string)($input['model'] ?? 'default');
    setUserSkinModel($canonUser, $model);
    $acc = findAccount($pdo, $canonUser) ?? $acc;
    replyJson(buildUserSkinPayload($acc));
}

if ($action === 'upload_skin') {
    $b64 = (string)($input['data'] ?? '');
    if (str_contains($b64, ',')) {
        $b64 = substr($b64, strpos($b64, ',') + 1);
    }
    $bytes = base64_decode($b64, true);
    if ($bytes === false || strlen($bytes) < 32 || strlen($bytes) > 2 * 1024 * 1024) {
        replyJson(['ok' => false, 'error' => 'Некорректный PNG файл скина'], 400);
    }
    $info = @getimagesizefromstring($bytes);
    if (!$info || $info['mime'] !== 'image/png') {
        replyJson(['ok' => false, 'error' => 'Файл скина должен быть формата PNG'], 400);
    }
    $w = (int)$info[0];
    $h = (int)$info[1];
    $validDims = ($w === 64 && ($h === 64 || $h === 32)) || ($w === 128 && ($h === 128 || $h === 64));
    if (!$validDims) {
        replyJson(['ok' => false, 'error' => 'Размер скина должен быть 64x64, 64x32 или 128x128'], 400);
    }

    $skinDir = __DIR__ . '/uploads/skins/';
    if (!is_dir($skinDir)) @mkdir($skinDir, 0755, true);
    $fileName = $canonUser . '.png';
    if (@file_put_contents($skinDir . $fileName, $bytes, LOCK_EX) === false) {
        replyJson(['ok' => false, 'error' => 'Не удалось сохранить файл скина'], 500);
    }
    $pdo->prepare('UPDATE users SET skin_file = ? WHERE id = ?')->execute([$fileName, $acc['id']]);
    if (!empty($input['model'])) {
        setUserSkinModel($canonUser, (string)$input['model']);
    }
    $acc = findAccount($pdo, $canonUser) ?? $acc;
    replyJson(buildUserSkinPayload($acc));
}

if ($action === 'upload_cape') {
    $b64 = (string)($input['data'] ?? '');
    if (str_contains($b64, ',')) {
        $b64 = substr($b64, strpos($b64, ',') + 1);
    }
    $bytes = base64_decode($b64, true);
    if ($bytes === false || strlen($bytes) < 32 || strlen($bytes) > 2 * 1024 * 1024) {
        replyJson(['ok' => false, 'error' => 'Некорректный PNG файл плаща'], 400);
    }
    $info = @getimagesizefromstring($bytes);
    if (!$info || $info['mime'] !== 'image/png') {
        replyJson(['ok' => false, 'error' => 'Файл плаща должен быть формата PNG'], 400);
    }
    $w = (int)$info[0];
    $h = (int)$info[1];
    $validCape = ($w >= 16 && $h >= 16 && $w <= 2048 && $h <= 2048);
    if (!$validCape) {
        replyJson(['ok' => false, 'error' => 'Плащ должен быть PNG от 16x16 до 2048x2048'], 400);
    }

    $capeDir = __DIR__ . '/uploads/capes/';
    if (!is_dir($capeDir)) @mkdir($capeDir, 0755, true);
    $fileName = $canonUser . '_cape.png';
    if (@file_put_contents($capeDir . $fileName, $bytes, LOCK_EX) === false) {
        replyJson(['ok' => false, 'error' => 'Не удалось сохранить файл плаща'], 500);
    }
    $pdo->prepare('UPDATE users SET cape_file = ? WHERE id = ?')->execute([$fileName, $acc['id']]);
    $acc = findAccount($pdo, $canonUser) ?? $acc;
    replyJson(buildUserSkinPayload($acc));
}

if ($action === 'delete_cape') {
    if (!empty($acc['cape_file'])) {
        @unlink(__DIR__ . '/uploads/capes/' . $acc['cape_file']);
    }
    @unlink(__DIR__ . '/uploads/capes/' . $canonUser . '_cape.png');
    $pdo->prepare('UPDATE users SET cape_file = NULL WHERE id = ?')->execute([$acc['id']]);
    $acc = findAccount($pdo, $canonUser) ?? $acc;
    replyJson(buildUserSkinPayload($acc));
}

if ($action === 'reset_skin') {
    $skinDir = __DIR__ . '/uploads/skins/';
    $defaultSkin = $skinDir . 'steve.png';
    $userSkin = $skinDir . $canonUser . '.png';
    if (file_exists($defaultSkin)) {
        @copy($defaultSkin, $userSkin);
        $pdo->prepare('UPDATE users SET skin_file = ? WHERE id = ?')->execute([$canonUser . '.png', $acc['id']]);
    } else {
        @unlink($userSkin);
        $pdo->prepare('UPDATE users SET skin_file = NULL WHERE id = ?')->execute([$acc['id']]);
    }
    setUserSkinModel($canonUser, 'default');
    $acc = findAccount($pdo, $canonUser) ?? $acc;
    replyJson(buildUserSkinPayload($acc));
}

replyJson(['ok' => false, 'error' => 'Unknown action'], 400);
