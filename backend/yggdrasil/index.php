<?php
declare(strict_types=1);

header('Access-Control-Allow-Origin: *');
header('Access-Control-Allow-Methods: GET, POST, OPTIONS');
header('Access-Control-Allow-Headers: Content-Type, Authorization');
header('X-Authlib-Injector-API-Location: https://gruppasrp.pp.ua/account/yggdrasil/');
header('Cache-Control: no-store, no-cache, must-revalidate');

if ($_SERVER['REQUEST_METHOD'] === 'OPTIONS') {
    http_response_code(204);
    exit;
}

require_once __DIR__ . '/../db.php';

function sendJson($data, int $code = 200): never {
    http_response_code($code);
    header('Content-Type: application/json; charset=utf-8');
    echo json_encode($data, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    exit;
}

function sendYggError(string $error, string $message, int $code = 403): never {
    sendJson(['error' => $error, 'errorMessage' => $message], $code);
}

function offlinePlayerUuidNoDash(string $username): string {
    $md5 = md5('OfflinePlayer:' . $username, true);
    $bytes = array_values(unpack('C16', $md5));
    $bytes[6] = ($bytes[6] & 0x0f) | 0x30; // UUID v3
    $bytes[8] = ($bytes[8] & 0x3f) | 0x80; // IETF variant
    return bin2hex(pack('C16', ...$bytes));
}

function getPrivateKeyPem(): string {
    $path = '/home/gruppascomunity/private/yggdrasil_private.pem';
    return is_readable($path) ? (string)file_get_contents($path) : '';
}

function getPublicKeyPem(): string {
    $path = '/home/gruppascomunity/private/yggdrasil_public.pem';
    return is_readable($path) ? (string)file_get_contents($path) : '';
}

function getSkinModelForUser(string $username): string {
    $metaPath = __DIR__ . '/../uploads/skins_meta.json';
    if (!is_readable($metaPath)) return 'default';
    $meta = json_decode((string)file_get_contents($metaPath), true);
    if (!is_array($meta)) return 'default';
    $m = (string)($meta[strtolower($username)]['model'] ?? 'default');
    return ($m === 'slim') ? 'slim' : 'default';
}

function findAccountByName(PDO $pdo, string $name): ?array {
    $stmt = $pdo->prepare('SELECT id, username, password, skin_file, cape_file FROM users WHERE LOWER(username) = LOWER(?) LIMIT 1');
    $stmt->execute([$name]);
    $row = $stmt->fetch(PDO::FETCH_ASSOC);
    return $row ?: null;
}

function findAccountByUuid(PDO $pdo, string $rawUuid): ?array {
    $clean = strtolower(str_replace('-', '', trim($rawUuid)));
    if (strlen($clean) !== 32) return null;
    $stmt = $pdo->query('SELECT id, username, password, skin_file, cape_file FROM users');
    while ($row = $stmt->fetch(PDO::FETCH_ASSOC)) {
        $u = (string)$row['username'];
        if (offlinePlayerUuidNoDash($u) === $clean || offlinePlayerUuidNoDash(strtolower($u)) === $clean) {
            return $row;
        }
    }
    return null;
}

function buildTexturesProperty(array $account, bool $unsigned = false): array {
    $u = (string)$account['username'];
    $uuid = offlinePlayerUuidNoDash($u);

    $skinDir = __DIR__ . '/../uploads/skins/';
    $skinPath = null;
    if (file_exists($skinDir . $u . '.png')) {
        $skinPath = $skinDir . $u . '.png';
    } elseif (!empty($account['skin_file']) && file_exists($skinDir . $account['skin_file'])) {
        $skinPath = $skinDir . $account['skin_file'];
    } elseif (file_exists($skinDir . 'steve.png')) {
        $skinPath = $skinDir . 'steve.png';
    }

    $capePath = null;
    if (!empty($account['cape_file'])) {
        $cand = __DIR__ . '/../uploads/capes/' . $account['cape_file'];
        if (file_exists($cand)) {
            $capePath = $cand;
        }
    }

    $textures = [];
    if ($skinPath !== null) {
        $skinHash = (string)@hash_file('sha256', $skinPath);
        $skinEntry = [
            'url' => 'https://gruppasrp.pp.ua/account/yggdrasil/textures/' . $skinHash,
        ];
        if (getSkinModelForUser($u) === 'slim') {
            $skinEntry['metadata'] = ['model' => 'slim'];
        }
        $textures['SKIN'] = $skinEntry;
    }

    if ($capePath !== null) {
        $capeHash = (string)@hash_file('sha256', $capePath);
        $textures['CAPE'] = [
            'url' => 'https://gruppasrp.pp.ua/account/yggdrasil/textures/' . $capeHash,
        ];
    }

    $payload = [
        'timestamp' => (int)round(microtime(true) * 1000),
        'profileId' => $uuid,
        'profileName' => $u,
        'textures' => empty($textures) ? new stdClass() : $textures,
    ];
    if (!$unsigned) {
        $payload['signatureRequired'] = true;
    }

    $valueB64 = base64_encode((string)json_encode($payload, JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE));
    $prop = [
        'name' => 'textures',
        'value' => $valueB64,
    ];

    if (!$unsigned) {
        $privPem = getPrivateKeyPem();
        if ($privPem !== '') {
            $pkey = openssl_pkey_get_private($privPem);
            if ($pkey !== false && openssl_sign($valueB64, $sigRaw, $pkey, OPENSSL_ALGO_SHA1)) {
                $prop['signature'] = base64_encode($sigRaw);
            }
        }
    }
    return $prop;
}

function buildProfileResponse(array $account, bool $unsigned = false): array {
    $u = (string)$account['username'];
    return [
        'id' => offlinePlayerUuidNoDash($u),
        'name' => $u,
        'properties' => [buildTexturesProperty($account, $unsigned)],
    ];
}

function readJsonInput(): array {
    $raw = file_get_contents('php://input');
    if (!is_string($raw) || $raw === '') return [];
    $data = json_decode($raw, true);
    return is_array($data) ? $data : [];
}

$reqPath = (string)(parse_url($_SERVER['REQUEST_URI'] ?? '/', PHP_URL_PATH) ?? '/');
$basePrefix = rtrim(dirname($_SERVER['SCRIPT_NAME'] ?? '/account/yggdrasil/index.php'), '/');
if ($basePrefix !== '' && str_starts_with($reqPath, $basePrefix)) {
    $route = substr($reqPath, strlen($basePrefix));
} else {
    $route = $reqPath;
}
if (str_starts_with($route, '/index.php')) {
    $route = substr($route, strlen('/index.php'));
}
$route = '/' . ltrim($route, '/');
$method = strtoupper($_SERVER['REQUEST_METHOD'] ?? 'GET');

// 1. Корневой мета-эндпоинт Yggdrasil
if ($route === '/' || $route === '') {
    sendJson([
        'meta' => [
            'serverName' => 'Gruppas RP',
            'implementationName' => 'GruppasYggdrasil',
            'implementationVersion' => '1.0.0',
            'links' => [
                'homepage' => 'https://gruppasrp.pp.ua/account/',
                'register' => 'https://gruppasrp.pp.ua/account/',
            ],
            'feature.non_email_login' => true,
            'feature.no_mojang_namespace' => true,
        ],
        'skinDomains' => [
            'gruppasrp.pp.ua',
            '.gruppasrp.pp.ua',
            'gruppascomunity.alwaysdata.net',
            '.alwaysdata.net',
        ],
        'signaturePublickey' => getPublicKeyPem(),
    ]);
}

if ($route === '/status') {
    sendJson(['Status' => 'OK']);
}

// 1.5. Раздача PNG скинов и плащей по SHA-256 (чтобы Minecraft ProfileTexture.getHash() был уникальным)
if (preg_match('#^/textures/([0-9a-fA-F]{32,64})(?:\.png)?$#', $route, $tm)) {
    $wantHash = strtolower($tm[1]);
    $dirs = [__DIR__ . '/../uploads/skins/', __DIR__ . '/../uploads/capes/'];
    foreach ($dirs as $d) {
        if (!is_dir($d)) continue;
        foreach (glob($d . '*.png') ?: [] as $f) {
            if (@hash_file('sha256', $f) === $wantHash) {
                header('Content-Type: image/png');
                header('Cache-Control: public, max-age=31536000, immutable');
                header('Content-Length: ' . filesize($f));
                readfile($f);
                exit;
            }
        }
    }
    http_response_code(404);
    exit;
}

// 2. Профиль по UUID (SessionServer)
if (preg_match('#^/sessionserver/session/minecraft/profile/([0-9a-fA-F-]+)$#', $route, $m)) {
    $unsigned = (($_GET['unsigned'] ?? 'true') === 'true');
    $acc = findAccountByUuid($pdo, $m[1]);
    if (!$acc) {
        http_response_code(204);
        exit;
    }
    sendJson(buildProfileResponse($acc, $unsigned));
}

// 3. Join / HasJoined (SessionServer)
if ($route === '/sessionserver/session/minecraft/join' && $method === 'POST') {
    http_response_code(204);
    exit;
}

if ($route === '/sessionserver/session/minecraft/hasJoined') {
    $user = trim((string)($_GET['username'] ?? ''));
    $acc = $user !== '' ? findAccountByName($pdo, $user) : null;
    if (!$acc) {
        http_response_code(204);
        exit;
    }
    sendJson(buildProfileResponse($acc, false));
}

// 4. Поиск UUID по нику (старый и новый Authlib 5+/6+)
if ($route === '/api/profiles/minecraft' || $route === '/minecraftservices/minecraft/profile/lookup/bulk/byname') {
    $names = readJsonInput();
    $out = [];
    foreach ($names as $name) {
        if (!is_string($name) || trim($name) === '') continue;
        $acc = findAccountByName($pdo, trim($name));
        if ($acc) {
            $out[] = [
                'id' => offlinePlayerUuidNoDash((string)$acc['username']),
                'name' => (string)$acc['username'],
            ];
        }
    }
    sendJson($out);
}

if (preg_match('#^/(?:api/users/profiles/minecraft|minecraftservices/minecraft/profile/lookup/name)/([^/]+)$#', $route, $m)) {
    $acc = findAccountByName($pdo, rawurldecode($m[1]));
    if (!$acc) {
        http_response_code(204);
        exit;
    }
    sendJson([
        'id' => offlinePlayerUuidNoDash((string)$acc['username']),
        'name' => (string)$acc['username'],
    ]);
}

// 5. Authserver (authenticate / refresh / validate / invalidate / signout)
if ($route === '/authserver/authenticate' && $method === 'POST') {
    $in = readJsonInput();
    $user = trim((string)($in['username'] ?? ''));
    $pass = (string)($in['password'] ?? '');
    $acc = $user !== '' ? findAccountByName($pdo, $user) : null;
    $stored = $acc ? (string)$acc['password'] : '';
    $ok = $acc && $pass !== '' && (
        password_verify($pass, $stored)
        || hash_equals($stored, hash('sha256', $pass))
        || hash_equals($stored, md5($pass))
        || hash_equals($stored, $pass)
    );
    if (!$ok) {
        sendYggError('ForbiddenOperationException', 'Неверный логин или пароль', 403);
    }
    $u = (string)$acc['username'];
    $profile = ['id' => offlinePlayerUuidNoDash($u), 'name' => $u];
    $clientToken = (string)($in['clientToken'] ?? bin2hex(random_bytes(16)));
    $resp = [
        'accessToken' => bin2hex(random_bytes(16)),
        'clientToken' => $clientToken,
        'availableProfiles' => [$profile],
        'selectedProfile' => $profile,
    ];
    if (!empty($in['requestUser'])) {
        $resp['user'] = ['id' => $profile['id'], 'properties' => []];
    }
    sendJson($resp);
}

if ($route === '/authserver/validate' && $method === 'POST') {
    http_response_code(204);
    exit;
}

if ($route === '/authserver/refresh' && $method === 'POST') {
    $in = readJsonInput();
    $resp = [
        'accessToken' => (string)($in['accessToken'] ?? bin2hex(random_bytes(16))),
        'clientToken' => (string)($in['clientToken'] ?? bin2hex(random_bytes(16))),
    ];
    if (!empty($in['selectedProfile'])) {
        $resp['selectedProfile'] = $in['selectedProfile'];
    }
    sendJson($resp);
}

if ($route === '/authserver/invalidate' || $route === '/authserver/signout') {
    http_response_code(204);
    exit;
}

http_response_code(404);
sendJson(['error' => 'NotFoundException', 'errorMessage' => 'Unknown Yggdrasil route: ' . $route], 404);
