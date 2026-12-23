<?php
session_start();
require_once 'db.php';

$message = '';
$msgType = 'error';

function readSkinsMetaIdx(): array {
    $p = __DIR__ . '/uploads/skins_meta.json';
    if (!file_exists($p)) return [];
    $raw = @file_get_contents($p);
    $d = is_string($raw) ? json_decode($raw, true) : null;
    return is_array($d) ? $d : [];
}

function writeSkinsMetaIdx(array $meta): void {
    $dir = __DIR__ . '/uploads';
    if (!is_dir($dir)) @mkdir($dir, 0755, true);
    @file_put_contents($dir . '/skins_meta.json', json_encode($meta, JSON_PRETTY_PRINT | JSON_UNESCAPED_UNICODE), LOCK_EX);
}

// 1. Регистрация нового игрока
if (isset($_POST['register'])) {
    $user = trim($_POST['username'] ?? '');
    $pass = trim($_POST['password'] ?? '');

    if (strlen($user) < 3 || strlen($user) > 16) {
        $message = "Никнейм должен быть от 3 до 16 символов!";
    } elseif (!preg_match('/^[a-zA-Z0-9_]+$/', $user)) {
        $message = "Разрешены только латинские буквы, цифры и _";
    } elseif (strlen($pass) < 4) {
        $message = "Пароль должен содержать минимум 4 символа!";
    } else {
        $hash = password_hash($pass, PASSWORD_BCRYPT);
        $stmt = $pdo->prepare("INSERT INTO users (username, password) VALUES (?, ?)");
        try {
            $stmt->execute([$user, $hash]);
            $_SESSION['user'] = $user;

            $uploadDir = __DIR__ . '/uploads/skins/';
            if (!is_dir($uploadDir)) @mkdir($uploadDir, 0755, true);
            $defaultSkin = $uploadDir . 'steve.png';
            if (file_exists($defaultSkin)) {
                @copy($defaultSkin, $uploadDir . $user . '.png');
                $pdo->prepare("UPDATE users SET skin_file = ? WHERE username = ?")->execute([$user . '.png', $user]);
            }

            header("Location: index.php");
            exit;
        } catch (PDOException $e) {
            $message = "Игрок с таким ником уже зарегистрирован!";
        }
    }
}

// 2. Вход в аккаунт
if (isset($_POST['login'])) {
    $user = trim($_POST['username'] ?? '');
    $pass = trim($_POST['password'] ?? '');

    $stmt = $pdo->prepare("SELECT * FROM users WHERE LOWER(username) = LOWER(?) LIMIT 1");
    $stmt->execute([$user]);
    $u = $stmt->fetch();

    $isValid = false;
    if ($u) {
        if (password_verify($pass, $u['password'])) {
            $isValid = true;
        } elseif ($pass === $u['password']) {
            $isValid = true;
        } elseif (md5($pass) === $u['password'] || hash('sha256', $pass) === $u['password']) {
            $isValid = true;
        }
    }

    if ($isValid) {
        $_SESSION['user'] = $u['username'];
        header("Location: index.php");
        exit;
    } else {
        $message = "Неверный логин или пароль!";
    }
}

// 3. Смена пароля
if (isset($_POST['change_password']) && isset($_SESSION['user'])) {
    $oldPass = trim($_POST['old_password'] ?? '');
    $newPass = trim($_POST['new_password'] ?? '');
    $confirmPass = trim($_POST['confirm_password'] ?? '');

    if (strlen($newPass) < 4) {
        $message = "Новый пароль должен быть от 4 символов!";
    } elseif ($newPass !== $confirmPass) {
        $message = "Новые пароли не совпадают!";
    } else {
        $stmt = $pdo->prepare("SELECT password FROM users WHERE username = ?");
        $stmt->execute([$_SESSION['user']]);
        $u = $stmt->fetch();

        $oldValid = false;
        if ($u) {
            if (password_verify($oldPass, $u['password'])) {
                $oldValid = true;
            } elseif ($oldPass === $u['password'] || md5($oldPass) === $u['password'] || hash('sha256', $oldPass) === $u['password']) {
                $oldValid = true;
            }
        }

        if ($oldValid) {
            $newHash = password_hash($newPass, PASSWORD_BCRYPT);
            $pdo->prepare("UPDATE users SET password = ? WHERE username = ?")->execute([$newHash, $_SESSION['user']]);
            $message = "Пароль успешно изменён!";
            $msgType = 'success';
        } else {
            $message = "Текущий пароль введён неверно!";
        }
    }
}

// 4. Загрузка скина
if (isset($_POST['upload_skin_action']) && isset($_SESSION['user'])) {
    if (isset($_FILES['skin']) && $_FILES['skin']['error'] === 0) {
        $info = @getimagesize($_FILES['skin']['tmp_name']);
        if ($info && $info['mime'] === 'image/png') {
            $w = (int)$info[0];
            $h = (int)$info[1];
            if (($w === 64 && ($h === 64 || $h === 32)) || ($w === 128 && ($h === 128 || $h === 64))) {
                $uploadDir = __DIR__ . '/uploads/skins/';
                if (!is_dir($uploadDir)) @mkdir($uploadDir, 0755, true);
                $newName = $_SESSION['user'] . '.png';
                if (move_uploaded_file($_FILES['skin']['tmp_name'], $uploadDir . $newName)) {
                    $pdo->prepare("UPDATE users SET skin_file = ? WHERE username = ?")->execute([$newName, $_SESSION['user']]);
                    $message = "Скин обновлён и синхронизирован с лаунчером!";
                    $msgType = 'success';
                } else {
                    $message = "Ошибка сохранения файла скина!";
                }
            } else {
                $message = "Размер скина должен быть 64x64, 64x32 или 128x128!";
            }
        } else {
            $message = "Файл скина должен быть формата .PNG!";
        }
    } else {
        $message = "Не удалось загрузить файл скина.";
    }
}

// 5. Загрузка плаща
if (isset($_POST['upload_cape_action']) && isset($_SESSION['user'])) {
    if (isset($_FILES['cape']) && $_FILES['cape']['error'] === 0) {
        $info = @getimagesize($_FILES['cape']['tmp_name']);
        if ($info && $info['mime'] === 'image/png') {
            $w = (int)$info[0];
            $h = (int)$info[1];
            $validCape = ($w >= 16 && $h >= 16 && $w <= 2048 && $h <= 2048);
            if ($validCape) {
                $capeDir = __DIR__ . '/uploads/capes/';
                if (!is_dir($capeDir)) @mkdir($capeDir, 0755, true);
                $newCape = $_SESSION['user'] . '_cape.png';
                if (move_uploaded_file($_FILES['cape']['tmp_name'], $capeDir . $newCape)) {
                    $pdo->prepare("UPDATE users SET cape_file = ? WHERE username = ?")->execute([$newCape, $_SESSION['user']]);
                    $message = "Плащ обновлён и синхронизирован с лаунчером!";
                    $msgType = 'success';
                } else {
                    $message = "Ошибка сохранения плаща!";
                }
            } else {
                $message = "Плащ должен быть PNG от 16x16 до 2048x2048!";
            }
        } else {
            $message = "Файл плаща должен быть формата .PNG!";
        }
    } else {
        $message = "Не удалось загрузить файл плаща.";
    }
}

// 6. Удаление плаща
if (isset($_POST['delete_cape_action']) && isset($_SESSION['user'])) {
    $stmt = $pdo->prepare("SELECT cape_file FROM users WHERE username = ?");
    $stmt->execute([$_SESSION['user']]);
    $cf = $stmt->fetchColumn();
    if ($cf) @unlink(__DIR__ . '/uploads/capes/' . $cf);
    @unlink(__DIR__ . '/uploads/capes/' . $_SESSION['user'] . '_cape.png');
    $pdo->prepare("UPDATE users SET cape_file = NULL WHERE username = ?")->execute([$_SESSION['user']]);
    $message = "Плащ удалён.";
    $msgType = 'success';
}

// 7. Переключение модели скина (AJAX / POST)
if (isset($_POST['set_skin_model']) && isset($_SESSION['user'])) {
    $m = ($_POST['set_skin_model'] === 'slim') ? 'slim' : 'default';
    $meta = readSkinsMetaIdx();
    $k = strtolower($_SESSION['user']);
    if (!isset($meta[$k]) || !is_array($meta[$k])) $meta[$k] = [];
    $meta[$k]['model'] = $m;
    writeSkinsMetaIdx($meta);
    if (!empty($_POST['ajax'])) {
        header('Content-Type: application/json');
        echo json_encode(['ok' => true, 'model' => $m]);
        exit;
    }
}

// 7.1. Переключение отображения аватарки скина в лаунчере (AJAX / POST)
if (isset($_POST['set_show_avatar']) && isset($_SESSION['user'])) {
    $show = ($_POST['set_show_avatar'] === '1' || $_POST['set_show_avatar'] === 'true');
    $meta = readSkinsMetaIdx();
    $k = strtolower($_SESSION['user']);
    if (!isset($meta[$k]) || !is_array($meta[$k])) $meta[$k] = [];
    $meta[$k]['showAvatar'] = $show;
    writeSkinsMetaIdx($meta);
    if (!empty($_POST['ajax'])) {
        header('Content-Type: application/json');
        echo json_encode(['ok' => true, 'showAvatar' => $show]);
        exit;
    }
}

// 8. Выход
if (isset($_GET['logout'])) {
    session_destroy();
    header("Location: index.php");
    exit;
}

// 9. Данные пользователя
$userData = null;
$skinDataUri = '';
$capeDataUri = '';
$skinModel = 'default';
$showAvatarInLauncher = true;

if (isset($_SESSION['user'])) {
    $stmt = $pdo->prepare("SELECT * FROM users WHERE username = ?");
    $stmt->execute([$_SESSION['user']]);
    $userData = $stmt->fetch();

    if ($userData) {
        $uName = $userData['username'];
        $meta = readSkinsMetaIdx();
        $skinModel = (($meta[strtolower($uName)]['model'] ?? 'default') === 'slim') ? 'slim' : 'default';
        $showAvatarInLauncher = !array_key_exists('showAvatar', $meta[strtolower($uName)] ?? []) || (bool)$meta[strtolower($uName)]['showAvatar'];

        $skinPath = __DIR__ . '/uploads/skins/' . $uName . '.png';
        if (!file_exists($skinPath) && !empty($userData['skin_file'])) {
            $cand = __DIR__ . '/uploads/skins/' . $userData['skin_file'];
            if (file_exists($cand)) $skinPath = $cand;
        }
        if (!file_exists($skinPath)) {
            $skinPath = __DIR__ . '/uploads/skins/steve.png';
        }
        if (file_exists($skinPath)) {
            $skinDataUri = 'data:image/png;base64,' . base64_encode(file_get_contents($skinPath));
        }

        if (!empty($userData['cape_file'])) {
            $capePath = __DIR__ . '/uploads/capes/' . $userData['cape_file'];
            if (file_exists($capePath)) {
                $capeDataUri = 'data:image/png;base64,' . base64_encode(file_get_contents($capePath));
            }
        }
    }
}
?>
<!DOCTYPE html>
<html lang="ru">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Gruppas RP — Личный кабинет</title>
    <link href="https://fonts.googleapis.com/css2?family=Inter:wght@400;600;700;800;900&display=swap" rel="stylesheet">
    <?php if ($userData): ?>
    <script src="https://cdn.jsdelivr.net/npm/skinview3d@3.0.1/bundles/skinview3d.bundle.js"></script>
    <?php endif; ?>
    <style>
        :root {
            --bg: #F5F3FF;
            --card-bg: rgba(255, 255, 255, 0.92);
            --card-border: rgba(184, 155, 255, 0.35);
            --text-main: #1A1528;
            --text-sub: #6B7280;
            --accent: #7C3AED;
            --accent-hover: #6D28D9;
            --input-bg: #FFFFFF;
            --input-border: #E5E7EB;
            --success: #10B981;
            --blob-1: rgba(196, 181, 253, 0.45);
            --blob-2: rgba(221, 214, 254, 0.4);
            --ip-box-bg: rgba(124, 58, 237, 0.08);
            --badge-bg: #EDE9FE;
        }

        [data-theme="dark"] {
            --bg: #0E0F17;
            --card-bg: rgba(23, 25, 38, 0.88);
            --card-border: rgba(139, 92, 246, 0.22);
            --text-main: #FFFFFF;
            --text-sub: #9CA3AF;
            --accent: #8B5CF6;
            --accent-hover: #7C3AED;
            --input-bg: #151724;
            --input-border: #2A2E45;
            --success: #10B981;
            --blob-1: rgba(109, 40, 217, 0.35);
            --blob-2: rgba(124, 58, 237, 0.25);
            --ip-box-bg: linear-gradient(145deg, rgba(139, 92, 246, 0.1), rgba(16, 185, 129, 0.05));
            --badge-bg: #0D0E15;
        }

        * { box-sizing: border-box; margin: 0; padding: 0; font-family: 'Inter', sans-serif; transition: background-color 0.25s ease, color 0.25s ease, border-color 0.25s ease; }
        body { background: var(--bg); color: var(--text-main); min-height: 100vh; position: relative; overflow-x: hidden; }

        .ambient-bg { position: fixed; top: 0; left: 0; width: 100vw; height: 100vh; z-index: -1; pointer-events: none; }
        .blob { position: absolute; border-radius: 50%; filter: blur(95px); }
        .blob-1 { width: 520px; height: 520px; background: var(--blob-1); top: -80px; left: -80px; }
        .blob-2 { width: 460px; height: 460px; background: var(--blob-2); bottom: -60px; right: -60px; }

        header {
            width: 100%; max-width: 1160px; margin: 0 auto; padding: 20px 20px; display: flex; align-items: center; justify-content: space-between;
        }
        .brand { display: flex; align-items: center; gap: 12px; font-size: 20px; font-weight: 800; text-decoration: none; color: var(--text-main); }
        .brand-logo { width: 42px; height: 42px; background: var(--accent); color: #fff; border-radius: 12px; display: flex; align-items: center; justify-content: center; font-size: 22px; font-weight: 900; box-shadow: 0 4px 16px rgba(139, 92, 246, 0.35); }

        .header-actions { display: flex; align-items: center; gap: 10px; }
        .theme-toggle-btn {
            background: var(--card-bg); border: 1px solid var(--card-border); color: var(--text-main);
            padding: 8px 14px; border-radius: 12px; cursor: pointer; font-size: 13px; font-weight: 700;
            display: flex; align-items: center; gap: 6px;
        }
        .theme-toggle-btn:hover { border-color: var(--accent); }

        .wrapper { max-width: 1140px; margin: 14px auto 40px; padding: 0 20px; }
        .glass-card {
            background: var(--card-bg);
            backdrop-filter: blur(16px);
            -webkit-backdrop-filter: blur(16px);
            border: 1px solid var(--card-border);
            border-radius: 24px;
            box-shadow: 0 20px 45px rgba(0, 0, 0, 0.08);
            padding: 28px;
        }
        [data-theme="dark"] .glass-card { box-shadow: 0 20px 45px rgba(0, 0, 0, 0.45); }

        .auth-box { max-width: 440px; margin: 40px auto 0; }
        .title { font-size: 26px; font-weight: 800; margin-bottom: 6px; }
        .subtitle { font-size: 14px; color: var(--text-sub); margin-bottom: 24px; }

        .tabs { display: flex; background: var(--input-bg); border: 1px solid var(--input-border); border-radius: 12px; padding: 4px; margin-bottom: 20px; }
        .tab-btn { flex: 1; padding: 10px; background: transparent; border: none; color: var(--text-sub); font-weight: 700; border-radius: 9px; cursor: pointer; font-size: 13px; }
        .tab-btn.active { background: var(--accent); color: #FFF; }

        .field { margin-bottom: 14px; }
        .field label { display: block; font-size: 13px; font-weight: 600; color: var(--text-sub); margin-bottom: 6px; }
        input[type="text"], input[type="password"] {
            width: 100%; padding: 12px 14px; background: var(--input-bg); border: 1px solid var(--input-border); border-radius: 12px; color: var(--text-main); font-size: 14px;
        }
        input:focus { outline: none; border-color: var(--accent); }

        .btn-action {
            width: 100%; padding: 13px; background: var(--accent); border: none; border-radius: 12px; color: #FFF; font-weight: 700; font-size: 14px; cursor: pointer;
        }
        .btn-action:hover { background: var(--accent-hover); transform: translateY(-1px); }

        .msg { padding: 11px 14px; border-radius: 12px; font-size: 13px; font-weight: 600; margin-bottom: 16px; text-align: center; }
        .msg.error { background: rgba(239, 68, 68, 0.15); color: #EF4444; border: 1px solid rgba(239, 68, 68, 0.3); }
        .msg.success { background: rgba(16, 185, 129, 0.15); color: #10B981; border: 1px solid rgba(16, 185, 129, 0.3); }

        .grid-dash { display: grid; grid-template-columns: 1.45fr 0.95fr; gap: 20px; align-items: stretch; }
        @media(max-width: 920px) { .grid-dash { grid-template-columns: 1fr; } }

        .panel-box {
            background: var(--input-bg); border: 1px solid var(--input-border); border-radius: 18px; padding: 20px;
        }
        .panel-title { font-size: 15px; font-weight: 800; margin-bottom: 14px; display: flex; align-items: center; gap: 8px; }

        .profile-split { display: grid; grid-template-columns: 190px 1fr; gap: 18px; align-items: stretch; }
        @media(max-width: 600px) { .profile-split { grid-template-columns: 1fr; } }

        .skin-box {
            background: var(--ip-box-bg);
            border: 1px solid var(--card-border);
            border-radius: 14px;
            padding: 10px 8px;
            display: flex;
            flex-direction: column;
            align-items: center;
            justify-content: space-between;
        }
        #skin_canvas { width: 170px; height: 225px; cursor: grab; display: block; }
        #skin_canvas:active { cursor: grabbing; }

        .mini-pills { display: flex; gap: 4px; width: 100%; margin-top: 6px; }
        .mini-pill {
            flex: 1; padding: 5px 4px; border-radius: 8px; border: 1px solid var(--input-border);
            background: var(--input-bg); color: var(--text-sub); font-size: 11px; font-weight: 700; cursor: pointer;
        }
        .mini-pill.active { background: var(--accent); color: #fff; border-color: var(--accent); }

        .user-header-card { display: flex; align-items: center; gap: 12px; margin-bottom: 14px; }
        .user-avatar {
            width: 50px; height: 50px; border-radius: 12px; background: var(--accent); color: #fff;
            display: flex; align-items: center; justify-content: center; font-size: 22px; font-weight: 900;
            box-shadow: 0 4px 14px rgba(139, 92, 246, 0.35); overflow: hidden; flex-shrink: 0;
        }
        .info-row { display: flex; justify-content: space-between; padding: 7px 0; border-bottom: 1px dashed var(--input-border); font-size: 13px; }
        .info-row:last-of-type { border-bottom: none; }
        .info-row span:first-child { color: var(--text-sub); }
        .info-row span:last-child { font-weight: 700; }
        .toggle-bar { margin-top: 16px; background: var(--card); border: 1px solid var(--border); border-radius: 14px; padding: 14px 18px; display: flex; align-items: center; justify-content: space-between; gap: 16px; }
        .toggle-switch { position: relative; display: inline-block; width: 46px; height: 24px; flex-shrink: 0; }
        .toggle-switch input { opacity: 0; width: 0; height: 0; }
        .toggle-slider { position: absolute; cursor: pointer; inset: 0; background: #2d3342; border-radius: 999px; transition: background 0.2s; border: 1px solid rgba(255,255,255,0.08); }
        .toggle-slider:before { content: ""; position: absolute; height: 18px; width: 18px; left: 2px; top: 2px; background: #fff; border-radius: 50%; transition: transform 0.2s; }
        .toggle-switch input:checked + .toggle-slider { background: #8b5cf6; border-color: #a78bfa; }
        .toggle-switch input:checked + .toggle-slider:before { transform: translateX(22px); }

        .skin-actions { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 14px; }
        .btn-mini {
            flex: 1; min-width: 118px; padding: 9px 10px; border-radius: 10px; border: none;
            font-size: 12px; font-weight: 700; cursor: pointer; text-align: center;
        }
        .btn-mini-primary { background: var(--accent); color: #fff; }
        .btn-mini-primary:hover { background: var(--accent-hover); }
        .btn-mini-secondary { background: transparent; color: var(--text-main); border: 1px solid var(--input-border); }
        .btn-mini-secondary:hover { border-color: var(--accent); color: var(--accent); }
        .btn-mini-danger { flex: 0 0 auto; min-width: auto; padding: 9px 12px; background: rgba(239, 68, 68, 0.12); color: #EF4444; border: 1px solid rgba(239, 68, 68, 0.3); }
        .btn-mini-danger:hover { background: #EF4444; color: #fff; }

        .server-status-box {
            background: var(--ip-box-bg);
            border: 1px solid var(--card-border);
            border-radius: 18px; padding: 16px 20px; margin-bottom: 20px;
            display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap; gap: 14px;
        }
        .ip-badge {
            background: var(--badge-bg); border: 1px solid var(--input-border); padding: 8px 14px; border-radius: 10px; font-family: monospace; font-size: 14px; cursor: pointer;
            display: inline-flex; align-items: center; gap: 8px;
        }
        .ip-badge:hover { border-color: var(--accent); color: var(--accent); }

        .btn-logout {
            padding: 8px 16px; border-radius: 10px; border: 1px solid #EF4444; color: #EF4444; text-decoration: none; font-size: 13px; font-weight: 700;
        }
        .btn-logout:hover { background: #EF4444; color: #fff; }
    </style>
</head>
<body>

<div class="ambient-bg">
    <div class="blob blob-1"></div>
    <div class="blob blob-2"></div>
</div>

<header>
    <a href="index.php" class="brand">
        <div class="brand-logo">G</div>
        <span>Gruppas RP</span>
    </a>
    <div class="header-actions">
        <button class="theme-toggle-btn" onclick="toggleTheme()" id="themeBtn">🌓 Тема</button>
        <?php if ($userData): ?>
            <a href="?logout=1" class="btn-logout">Выйти</a>
        <?php endif; ?>
    </div>
</header>

<div class="wrapper">
<?php if (!$userData): ?>
    <div class="glass-card auth-box">
        <div class="title" style="text-align:center;">Личный кабинет</div>
        <div class="subtitle" style="text-align:center;">Войдите или создайте игровой профиль</div>

        <?php if ($message): ?>
            <div class="msg <?= $msgType ?>"><?= htmlspecialchars($message) ?></div>
        <?php endif; ?>

        <div class="tabs">
            <button class="tab-btn active" id="tabLogin" onclick="showTab('login')">Вход</button>
            <button class="tab-btn" id="tabReg" onclick="showTab('reg')">Регистрация</button>
        </div>

        <form method="POST" id="formLogin">
            <div class="field">
                <label>Игровой ник</label>
                <input type="text" name="username" placeholder="Например: Gruppas_Official" required>
            </div>
            <div class="field">
                <label>Пароль</label>
                <input type="password" name="password" placeholder="Введите пароль" required>
            </div>
            <button type="submit" name="login" class="btn-action">Войти в профиль</button>
        </form>

        <form method="POST" id="formReg" style="display:none;">
            <div class="field">
                <label>Желаемый ник</label>
                <input type="text" name="username" placeholder="От 3 до 16 символов" required>
            </div>
            <div class="field">
                <label>Пароль</label>
                <input type="password" name="password" placeholder="Минимум 4 символа" required>
            </div>
            <button type="submit" name="register" class="btn-action" style="background:var(--success);">Зарегистрироваться</button>
        </form>
    </div>

<?php else: ?>
    <div class="glass-card">
        <div class="server-status-box">
            <div>
                <div style="font-size:12px; font-weight:700; color:var(--text-sub); text-transform:uppercase; letter-spacing:0.5px;">Игровой сервер</div>
                <div style="font-size:18px; font-weight:900; margin-top:2px;">Gruppas RP • 1.21.1 NeoForge</div>
            </div>
            <div style="display:flex; align-items:center; gap:12px;">
                <div class="ip-badge" onclick="copyIp('roosevelt-ruled.tun.ply.gg')" title="Нажмите, чтобы скопировать">
                    <span style="color:#10B981;">●</span> roosevelt-ruled.tun.ply.gg
                    <span style="font-size:12px; color:var(--text-sub);">(Копировать)</span>
                </div>
            </div>
        </div>

        <?php if ($message): ?>
            <div class="msg <?= $msgType ?>"><?= htmlspecialchars($message) ?></div>
        <?php endif; ?>

        <div class="grid-dash">
            <!-- Левая колонка: 3D-модель скина/плаща + Профиль -->
            <div class="panel-box">
                <div class="panel-title">👤 Профиль аккаунта</div>
                <div class="profile-split">
                    <div class="skin-box">
                        <canvas id="skin_canvas"></canvas>
                        <div class="mini-pills">
                            <button type="button" class="mini-pill <?= $skinModel === 'default' ? 'active' : '' ?>" id="btnClassic" onclick="changeModel('default')">Стив</button>
                            <button type="button" class="mini-pill <?= $skinModel === 'slim' ? 'active' : '' ?>" id="btnSlim" onclick="changeModel('slim')">Алекс</button>
                            <button type="button" class="mini-pill active" id="btnAnim" onclick="toggleWalking()">Пауза</button>
                        </div>
                    </div>

                    <div style="display:flex; flex-direction:column; justify-content:space-between;">
                        <div>
                            <div class="user-header-card">
                                <div class="user-avatar" id="avatarWrap">
                                    <canvas id="head_canvas" width="50" height="50" style="width:50px;height:50px;image-rendering:pixelated;"></canvas>
                                </div>
                                <div>
                                    <div style="font-size:19px; font-weight:800;"><?= htmlspecialchars($userData['username']) ?></div>
                                    <div style="font-size:12px; color:var(--success); font-weight:600;">● Готов к игре</div>
                                </div>
                            </div>

                            <div class="info-row">
                                <span>ID профиля:</span>
                                <span>#<?= htmlspecialchars($userData['id']) ?></span>
                            </div>
                            <div class="info-row">
                                <span>Дата регистрации:</span>
                                <span><?= !empty($userData['created_at']) ? date("d.m.Y", strtotime($userData['created_at'])) : 'Недавно' ?></span>
                            </div>
                            <div class="info-row">
                                <span>Роль / Статус:</span>
                                <span style="color:var(--accent);">Игрок сервера</span>
                            </div>
                            <div class="info-row">
                                <span>Плащ:</span>
                                <span style="color:<?= $capeDataUri ? '#10B981' : 'var(--text-sub)' ?>;"><?= $capeDataUri ? 'Установлен' : 'Нет' ?></span>
                            </div>
                        </div>

                        <div class="skin-actions">
                            <form method="POST" enctype="multipart/form-data" id="skinUploadForm" style="display:none;">
                                <input type="hidden" name="upload_skin_action" value="1">
                                <input type="file" name="skin" id="skinFileInp" accept=".png,image/png" onchange="if(this.files.length) document.getElementById('skinUploadForm').submit();">
                            </form>
                            <form method="POST" enctype="multipart/form-data" id="capeUploadForm" style="display:none;">
                                <input type="hidden" name="upload_cape_action" value="1">
                                <input type="file" name="cape" id="capeFileInp" accept=".png,image/png" onchange="if(this.files.length) document.getElementById('capeUploadForm').submit();">
                            </form>

                            <button type="button" class="btn-mini btn-mini-primary" onclick="document.getElementById('skinFileInp').click()">Загрузить скин</button>
                            <button type="button" class="btn-mini btn-mini-secondary" onclick="document.getElementById('capeFileInp').click()">Загрузить плащ</button>
                            <?php if ($capeDataUri): ?>
                                <form method="POST" style="display:inline-flex;">
                                    <button type="submit" name="delete_cape_action" class="btn-mini btn-mini-danger" title="Удалить плащ">✕</button>
                                </form>
                            <?php endif; ?>
                        </div>
                    </div>
                </div>
            </div>

            <!-- Правая колонка: Смена пароля -->
            <div class="panel-box">
                <div class="panel-title">🔒 Безопасность</div>
                <form method="POST">
                    <div class="field">
                        <label>Старый пароль</label>
                        <input type="password" name="old_password" placeholder="Текущий пароль" required>
                    </div>
                    <div class="field">
                        <label>Новый пароль</label>
                        <input type="password" name="new_password" placeholder="Минимум 4 символа" required>
                    </div>
                    <div class="field">
                        <label>Повторите новый пароль</label>
                        <input type="password" name="confirm_password" placeholder="Повторите пароль" required>
                    </div>
                    <button type="submit" name="change_password" class="btn-action">Обновить пароль</button>
                </form>
            </div>
        </div>
    </div>

    <script>
        let viewer = null;
        let walkAnimation = null;
        let isWalking = true;
        const activeSkin = "<?= $skinDataUri ?>";
        const activeCape = "<?= $capeDataUri ?>";
        let currentModel = "<?= $skinModel ?>";

        function drawHeadAvatar(src) {
            const c = document.getElementById("head_canvas");
            if (!c || !src) return;
            const ctx = c.getContext("2d");
            const img = new Image();
            img.onload = () => {
                ctx.imageSmoothingEnabled = false;
                ctx.clearRect(0, 0, c.width, c.height);
                ctx.drawImage(img, 8, 8, 8, 8, 0, 0, c.width, c.height);
                ctx.drawImage(img, 40, 8, 8, 8, 0, 0, c.width, c.height);
            };
            img.src = src;
        }

        window.addEventListener("DOMContentLoaded", () => {
            drawHeadAvatar(activeSkin);
            const canvas = document.getElementById("skin_canvas");
            if (!canvas || typeof skinview3d === "undefined") return;

            const opts = {
                canvas: canvas,
                width: 170,
                height: 225,
                skin: activeSkin || undefined,
                model: currentModel
            };
            if (activeCape && activeCape.length > 50) {
                opts.cape = activeCape;
            }
            viewer = new skinview3d.SkinViewer(opts);
            if (viewer.globalLight) viewer.globalLight.intensity = 2.6;
            if (viewer.cameraLight) viewer.cameraLight.intensity = 1.4;
            viewer.fov = 64;
            viewer.zoom = 0.88;
            viewer.controls.enableRotate = true;
            viewer.controls.enableZoom = false;

            walkAnimation = viewer.animations.add(skinview3d.WalkingAnimation);
            walkAnimation.speed = 0.6;
            viewer.autoRotate = true;
            viewer.autoRotateSpeed = 0.85;
            canvas.addEventListener("mousedown", () => { viewer.autoRotate = false; });
        });

        function changeModel(modelType) {
            currentModel = modelType;
            document.getElementById('btnClassic').classList.toggle('active', modelType === 'default');
            document.getElementById('btnSlim').classList.toggle('active', modelType === 'slim');
            if (viewer && activeSkin) {
                viewer.loadSkin(activeSkin, { model: modelType });
            }
            const fd = new FormData();
            fd.append('set_skin_model', modelType);
            fd.append('ajax', '1');
            fetch('index.php', { method: 'POST', body: fd });
        }

        function toggleWalking() {
            if (!walkAnimation) return;
            isWalking = !isWalking;
            walkAnimation.paused = !isWalking;
            document.getElementById('btnAnim').innerText = isWalking ? "Пауза" : "Ходьба";
        }

        function toggleLauncherAvatar(enabled) {
            const lbl = document.getElementById('toggleLauncherAvatarLabel');
            if (lbl) {
                lbl.innerText = enabled ? 'Скин' : 'Буква';
                lbl.style.color = enabled ? '#2ed573' : '#94a3b8';
            }
            const fd = new FormData();
            fd.append('set_show_avatar', enabled ? '1' : '0');
            fd.append('ajax', '1');
            fetch('index.php', { method: 'POST', body: fd });
        }
    </script>
        <div class="toggle-bar">
            <div>
                <div style="font-size:14px; font-weight:700; color:var(--text);">Аватарка скина в лаунчере</div>
                <div style="font-size:12px; color:var(--text-sub); margin-top:2px;">Когда выключено — вместо головы скина в лаунчере отображается буква ника</div>
            </div>
            <div style="display:flex; align-items:center; gap:12px;">
                <span id="toggleLauncherAvatarLabel" style="font-size:12px; font-weight:700; color:<?= $showAvatarInLauncher ? '#2ed573' : '#94a3b8' ?>;"><?= $showAvatarInLauncher ? 'Скин' : 'Буква' ?></span>
                <label class="toggle-switch">
                    <input type="checkbox" id="toggleLauncherAvatar" <?= $showAvatarInLauncher ? 'checked' : '' ?> onchange="toggleLauncherAvatar(this.checked)">
                    <span class="toggle-slider"></span>
                </label>
            </div>
        </div>
<?php endif; ?>
</div>

<script>
    (function initTheme() {
        const savedTheme = localStorage.getItem('gruppas_theme');
        const prefersDark = window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches;
        if (savedTheme === 'dark' || (!savedTheme && prefersDark)) {
            document.documentElement.setAttribute('data-theme', 'dark');
            updateThemeBtnText('dark');
        } else {
            document.documentElement.removeAttribute('data-theme');
            updateThemeBtnText('light');
        }
    })();

    function toggleTheme() {
        const isDark = document.documentElement.getAttribute('data-theme') === 'dark';
        if (isDark) {
            document.documentElement.removeAttribute('data-theme');
            localStorage.setItem('gruppas_theme', 'light');
            updateThemeBtnText('light');
        } else {
            document.documentElement.setAttribute('data-theme', 'dark');
            localStorage.setItem('gruppas_theme', 'dark');
            updateThemeBtnText('dark');
        }
    }

    function updateThemeBtnText(mode) {
        const btn = document.getElementById('themeBtn');
        if (btn) btn.innerText = (mode === 'dark') ? '🌙 Тёмная' : '☀️ Светлая';
    }

    function showTab(t) {
        document.getElementById('formLogin').style.display = (t === 'login') ? 'block' : 'none';
        document.getElementById('formReg').style.display = (t === 'reg') ? 'block' : 'none';
        document.getElementById('tabLogin').classList.toggle('active', t === 'login');
        document.getElementById('tabReg').classList.toggle('active', t === 'reg');
    }

    function copyIp(text) {
        navigator.clipboard.writeText(text).then(() => {
            alert('IP адрес скопирован: ' + text);
        });
    }
</script>

</body>
</html>
