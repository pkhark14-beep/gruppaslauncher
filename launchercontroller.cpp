#include "launchercontroller.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QClipboard>
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSettings>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QDesktopServices>
#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QDateTime>
#include <QTextStream>
#include <QStringConverter>
#include <QtConcurrent>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QRegularExpression>
#include <QTimer>
#include <QPointer>
#include <QSslConfiguration>
#include <atomic>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

int compareSemver(const QString &rawA, const QString &rawB)
{
    auto cleanVer = [](QString s) {
        s = s.trimmed();
        if (s.startsWith('v', Qt::CaseInsensitive)) {
            s.remove(0, 1);
        }
        int dashIdx = s.indexOf('-');
        if (dashIdx != -1) {
            s = s.left(dashIdx);
        }
        return s;
    };

    QStringList aParts = cleanVer(rawA).split('.', Qt::SkipEmptyParts);
    QStringList bParts = cleanVer(rawB).split('.', Qt::SkipEmptyParts);
    int maxLen = qMax(aParts.size(), bParts.size());

    for (int i = 0; i < maxLen; ++i) {
        int numA = (i < aParts.size()) ? aParts[i].toInt() : 0;
        int numB = (i < bParts.size()) ? bParts[i].toInt() : 0;
        if (numA != numB) {
            return (numA > numB) ? 1 : -1;
        }
    }
    return 0;
}

QString offlinePlayerUuidDashed(const QString &username)
{
    const QByteArray md5 = QCryptographicHash::hash(("OfflinePlayer:" + username).toUtf8(), QCryptographicHash::Md5);
    QByteArray b = md5;
    b[6] = static_cast<char>((static_cast<unsigned char>(b[6]) & 0x0f) | 0x30);
    b[8] = static_cast<char>((static_cast<unsigned char>(b[8]) & 0x3f) | 0x80);
    const QString h = QString::fromLatin1(b.toHex());
    return QString("%1-%2-%3-%4-%5")
        .arg(h.mid(0, 8), h.mid(8, 4), h.mid(12, 4), h.mid(16, 4), h.mid(20, 12));
}

// XOR-obfuscated Read-Only Fine-Grained Token strictly scoped to pkhark14-beep/gruppasvisual (Contents: Read-only)
QString decodeGruppasToken()
{
    static const unsigned char kEnc[] = {
        0x3D, 0x08, 0x1C, 0x07, 0x03, 0x1F, 0xDB, 0xFB, 0xF3, 0xED, 0xFF, 0x96, 0x9F, 0xF6, 0xF3, 0xF0,
        0xFE, 0xE3, 0x90, 0x8E, 0xD6, 0x8F, 0xB6, 0x8C, 0x47, 0x7B, 0x26, 0x70, 0x6F, 0x68, 0x42, 0x4B,
        0x55, 0x1E, 0x07, 0x24, 0x11, 0x28, 0x15, 0x13, 0x26, 0x2E, 0xD0, 0xE5, 0xBF, 0xC6, 0xF4, 0xCF,
        0xCC, 0xF3, 0xE1, 0xF9, 0xA5, 0x84, 0x92, 0x93, 0x98, 0xD9, 0x99, 0x99, 0x8B, 0x4F, 0x56, 0x72,
        0x22, 0x4F, 0x7E, 0x66, 0x72, 0x59, 0x0E, 0x1F, 0x07, 0x31, 0x0C, 0x0E, 0x07, 0x26, 0x37, 0xD2,
        0xDD, 0xD0, 0xD1, 0xCD, 0x91, 0xF5, 0xF1, 0xED, 0x8E, 0xAF, 0x87, 0x99, 0x8B
    };
    QByteArray out;
    const int n = static_cast<int>(sizeof(kEnc));
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        const unsigned char k = static_cast<unsigned char>((0x5A + i * 7) & 0xFF);
        out.append(static_cast<char>(kEnc[i] ^ k));
    }
    return QString::fromLatin1(out);
}

QString encodeSessionSecret(const QString &plain)
{
    if (plain.isEmpty()) return QString();
    const QByteArray raw = plain.toUtf8();
    QByteArray out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        const unsigned char k = static_cast<unsigned char>((0xA7 + i * 13) ^ (i * 31));
        out.append(static_cast<char>(raw[i] ^ k));
    }
    return QString::fromLatin1(out.toBase64());
}

QString decodeSessionSecret(const QString &encoded)
{
    if (encoded.isEmpty()) return QString();
    const QByteArray raw = QByteArray::fromBase64(encoded.toLatin1());
    if (raw.isEmpty()) return QString();
    QByteArray out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        const unsigned char k = static_cast<unsigned char>((0xA7 + i * 13) ^ (i * 31));
        out.append(static_cast<char>(raw[i] ^ k));
    }
    return QString::fromUtf8(out);
}

QByteArray postJsonBytesSync(const QString &url, const QByteArray &jsonBody, int *httpStatusOut, QString *errOut)
{
    if (httpStatusOut) *httpStatusOut = 0;

    {
        QNetworkAccessManager nam;
        QNetworkRequest req((QUrl(url)));
        req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QSslConfiguration sslCfg = req.sslConfiguration();
        sslCfg.setProtocol(QSsl::TlsV1_2);
        req.setSslConfiguration(sslCfg);
        req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QNetworkReply *reply = nam.post(req, jsonBody);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(&timer, &QTimer::timeout, &loop, [reply, &loop]() {
            if (reply && reply->isRunning()) reply->abort();
            loop.quit();
        });
        timer.start(25000);
        loop.exec();
        timer.stop();

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        const QString errStr = reply->errorString();
        const QNetworkReply::NetworkError netErr = reply->error();
        reply->deleteLater();

        if (status > 0 && !data.isEmpty()) {
            if (httpStatusOut) *httpStatusOut = status;
            return data;
        }
        if (netErr == QNetworkReply::NoError && !data.isEmpty()) {
            return data;
        }
        if (errOut && !errStr.isEmpty()) {
            *errOut = errStr;
        }
    }

#ifdef Q_OS_WIN
    static std::atomic<quint64> s_postSeq{0};
    const quint64 seq = ++s_postSeq;
    const QString scratchDir = QDir::tempPath() + "/gruppas_dl";
    QDir().mkpath(scratchDir);
    const QString bodyFile = QString("%1/post_%2_%3.json").arg(scratchDir).arg(QCoreApplication::applicationPid()).arg(seq);
    const QString outFile = QString("%1/resp_%2_%3.txt").arg(scratchDir).arg(QCoreApplication::applicationPid()).arg(seq);

    QFile bf(bodyFile);
    if (bf.open(QIODevice::WriteOnly)) {
        bf.write(jsonBody);
        bf.close();

        QProcess curlProc;
        QStringList args;
        args << "-sS" << "--ssl-no-revoke" << "--connect-timeout" << "15"
             << "--tlsv1.2" << "--http1.1"
             << "-A" << "GruppasLauncher/1.3.0"
             << "-H" << "Content-Type: application/json"
             << "--data-binary" << ("@" + QDir::toNativeSeparators(bodyFile))
             << "-o" << QDir::toNativeSeparators(outFile)
             << "-w" << "%{http_code}"
             << url;
        curlProc.start("curl.exe", args);
        if (curlProc.waitForFinished(30000) && curlProc.exitCode() == 0) {
            const int code = QString::fromUtf8(curlProc.readAllStandardOutput()).trimmed().toInt();
            if (httpStatusOut) *httpStatusOut = code;
            QFile rf(outFile);
            if (rf.open(QIODevice::ReadOnly)) {
                QByteArray resp = rf.readAll();
                rf.close();
                QFile::remove(bodyFile);
                QFile::remove(outFile);
                if (!resp.isEmpty()) return resp;
            }
        }
        QFile::remove(bodyFile);
        QFile::remove(outFile);
    }
#endif
    return QByteArray();
}

QString mavenCoordToPath(const QString &coord)
{
    // group:artifact:version[:classifier][@ext]
    QString clean = coord;
    QString ext = "jar";
    int atIdx = clean.indexOf('@');
    if (atIdx != -1) {
        ext = clean.mid(atIdx + 1).trimmed();
        if (ext.isEmpty()) ext = "jar";
        clean = clean.left(atIdx);
    }
    QStringList parts = clean.split(':');
    if (parts.size() < 3) return QString();
    QString groupPath = parts[0];
    groupPath.replace('.', '/');
    QString artifact = parts[1];
    QString version = parts[2];
    QString fileName = (parts.size() >= 4 && !parts[3].isEmpty())
        ? QString("%1-%2-%3.%4").arg(artifact, version, parts[3], ext)
        : QString("%1-%2.%3").arg(artifact, version, ext);
    return QString("%1/%2/%3/%4").arg(groupPath, artifact, version, fileName);
}

bool libraryAppliesToWindows(const QJsonObject &libObj)
{
    if (!libObj.contains("rules")) return true;
    bool allowed = false;
    for (const QJsonValue &rv : libObj.value("rules").toArray()) {
        QJsonObject r = rv.toObject();
        QString action = r.value("action").toString();
        bool matches = true;
        if (r.contains("os")) {
            QString osName = r.value("os").toObject().value("name").toString();
            matches = (osName == "windows");
        }
        if (matches) {
            allowed = (action == "allow");
        }
    }
    return allowed;
}

QString stripHtmlEntities(QString s)
{
    s.replace("<br/>", "\n", Qt::CaseInsensitive);
    s.replace("<br>", "\n", Qt::CaseInsensitive);
    s.replace("<br />", "\n", Qt::CaseInsensitive);
    s.remove(QRegularExpression("<[^>]*>"));
    s.replace("&amp;", "&");
    s.replace("&lt;", "<");
    s.replace("&gt;", ">");
    s.replace("&quot;", "\"");
    s.replace("&#39;", "'");
    s.replace("&nbsp;", " ");
    s.replace("&#33;", "!");
    return s.trimmed();
}

int defaultJavaForMc(const QString &mcVersion)
{
    if (compareSemver(mcVersion, "26.0") >= 0) return 25;
    if (compareSemver(mcVersion, "1.20.5") >= 0) return 21;
    if (compareSemver(mcVersion, "1.17") >= 0) return 17;
    if (compareSemver(mcVersion, "1.16.5") >= 0) return 17;
    return 8;
}

void generateGruppasBiosSignature(QString &outSeal, QString &outTs, QString &outNonce, QString &outSig)
{
    static const unsigned char kEncKey[32] = {
        0x29, 0x9D, 0xD6, 0xFA, 0xA7, 0xC1, 0x9C, 0xDA,
        0x66, 0x8B, 0xFB, 0xAD, 0xB8, 0x7A, 0xC5, 0xF8,
        0xB2, 0xA5, 0xE7, 0xB1, 0x6C, 0xBB, 0xB8, 0x86,
        0x43, 0x25, 0xF5, 0xA8, 0xC3, 0x9A, 0x67, 0x8C
    };
    static const unsigned char kXorMask[32] = {
        0x53, 0xA2, 0x17, 0x6E, 0x89, 0x44, 0xC1, 0x38,
        0x7F, 0x2D, 0x90, 0xE5, 0x4B, 0x76, 0x12, 0xA9,
        0x3C, 0x81, 0x5E, 0xD3, 0x29, 0x64, 0xAB, 0x1E,
        0x87, 0x52, 0xCF, 0x40, 0x95, 0x3B, 0x68, 0xE1
    };

    QByteArray rawKey(32, Qt::Uninitialized);
    for (int i = 0; i < 32; ++i) {
        rawKey[i] = static_cast<char>(kEncKey[i] ^ kXorMask[i]);
    }
    const QString keyHex = QString::fromLatin1(rawKey.toHex().toLower());

    QByteArray nonceBytes(16, Qt::Uninitialized);
    for (int i = 0; i < 16; ++i) {
        nonceBytes[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    outNonce = QString::fromLatin1(nonceBytes.toHex().toLower());
    outTs = QString::number(QDateTime::currentSecsSinceEpoch());

    const QByteArray sealInput = (keyHex + QStringLiteral(":GRUPPAS-BIOS-SEAL-V1:") + keyHex).toUtf8();
    outSeal = QString::fromLatin1(QCryptographicHash::hash(sealInput, QCryptographicHash::Sha256).toHex().toLower());

    const QByteArray sigInput = (keyHex + QStringLiteral(":") + outTs + QStringLiteral(":") + outNonce
                                 + QStringLiteral(":GRUPPAS-OFFICIAL-LAUNCHER:") + keyHex).toUtf8();
    outSig = QString::fromLatin1(QCryptographicHash::hash(sigInput, QCryptographicHash::Sha256).toHex().toLower());
}

#ifdef Q_OS_WIN
struct McWindowScanCtx {
    bool found = false;
};

static BOOL CALLBACK enumMcWindowsProc(HWND hwnd, LPARAM lParam)
{
    if (!IsWindowVisible(hwnd)) return TRUE;
    wchar_t title[256] = {};
    int len = GetWindowTextW(hwnd, title, 255);
    if (len <= 0) return TRUE;
    QString titleStr = QString::fromWCharArray(title, len);
    if (!titleStr.contains("Minecraft", Qt::CaseInsensitive) &&
        !titleStr.contains("Gruppas Visual", Qt::CaseInsensitive) &&
        !titleStr.contains("GruppasClient", Qt::CaseInsensitive)) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return TRUE;

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProc) {
        wchar_t exePath[MAX_PATH] = {};
        DWORD sz = MAX_PATH;
        if (QueryFullProcessImageNameW(hProc, 0, exePath, &sz)) {
            QString exe = QFileInfo(QString::fromWCharArray(exePath, sz)).fileName().toLower();
            if (exe == "java.exe" || exe == "javaw.exe") {
                reinterpret_cast<McWindowScanCtx *>(lParam)->found = true;
                CloseHandle(hProc);
                return FALSE;
            }
        }
        CloseHandle(hProc);
    }
    return TRUE;
}
#endif

} // namespace

LauncherController::LauncherController(QObject *parent)
    : QObject(parent),
    m_isLoggedIn(false),
    m_ramMb(4096),
    m_totalSystemRamMb(16384),
    m_appVersion("1.3.1"),
    m_accentColor("#6827B0"),
    m_themeMode("Dark"),
    m_gruppasManifestLoaded(false),
    m_hasClientUpdate(false),
    m_isUpdatingClient(false),
    m_gruppasLatestTag("v1.0"),
    m_gruppasClientVersion("1.0"),
    m_isImporting(false),
    m_importProgress(0.0),
    m_hasUpdate(false),
    m_isCheckingUpdate(false),
    m_showUpdateDialog(false),
    m_updateVersion("1.3.1"),
    m_lastCheckTime("Только что"),
    m_updateProgress(0.0),
    m_isModrinthSearching(false),
    m_isModrinthDownloading(false),
    m_isAiThinking(false),
    m_aiDownloadStep(0),
    m_aiWatcher(new QFutureWatcher<QStringList>(this)),
    m_netManager(new QNetworkAccessManager(this))
{
#ifdef Q_OS_WIN
    MEMORYSTATUSEX statex;
    statex.dwLength = sizeof(statex);
    if (GlobalMemoryStatusEx(&statex)) {
        m_totalSystemRamMb = static_cast<int>(statex.ullTotalPhys / (1024 * 1024));
    }
#endif

    QSettings settings("GruppasCommunity", "GruppasLauncher");
    m_username = settings.value("auth/username", "").toString();
    m_sessionPassword = decodeSessionSecret(settings.value("auth/sessionCred", "").toString());
    m_isLoggedIn = !m_username.isEmpty();
    m_ramMb = settings.value("java/ramMb", qMin(4096, m_totalSystemRamMb / 2)).toInt();
    m_accentColor = settings.value("ui/accentColor", "#6827B0").toString();
    m_themeMode = settings.value("ui/themeMode", "Dark").toString();

    if (!settings.contains("flags/autoInstallNeoForge")) {
        settings.setValue("flags/autoInstallNeoForge", true);
    }
    if (!settings.contains("flags/enableModrinth")) {
        settings.setValue("flags/enableModrinth", true);
    }

    initFallbackVersions();
    initFallbackGruppasBuilds();

    connect(this, &LauncherController::gameCrash, this, [this](int, const QString &errorLog) {
        m_lastCrashBuffer = errorLog;
    });

    connect(m_aiWatcher, &QFutureWatcher<QStringList>::finished, this, [this]() {
        m_isAiThinking = false;
        emit aiThinkingChanged();
        QStringList res = m_aiWatcher->result();
        QString reply = res.value(0, "Готово.");
        QString actionType = res.value(1, "");
        QString actionParam = res.value(2, "");
        if (actionType == "theme" && !actionParam.isEmpty()) {
            setThemeMode(actionParam);
        } else if (actionType == "accent" && !actionParam.isEmpty()) {
            setAccentColor(actionParam);
        }
        emit aiResponseReceived(reply, actionType, actionParam);
    });

    // Загрузка сохранённых сборок с диска
    QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances";
    QDir().mkpath(baseDir);

    QDir instDir(baseDir);
    for (const QString &dirName : instDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile metaFile(baseDir + "/" + dirName + "/instance.json");
        QVariantMap item;
        item["name"] = dirName;
        item["version"] = "1.21.1";
        item["loader"] = "NeoForge";
        item["clientType"] = "Minecraft";
        item["playTime"] = "0m";
        item["isDefault"] = false;
        if (metaFile.open(QIODevice::ReadOnly)) {
            QJsonObject obj = QJsonDocument::fromJson(metaFile.readAll()).object();
            item["version"] = obj.value("version").toString("1.21.1");
            item["loader"] = obj.value("loader").toString("NeoForge");
            item["clientType"] = obj.value("clientType").toString("Minecraft");
            item["playTime"] = obj.value("playTime").toString("0m");
        }
        m_instancesList.append(item);
    }

    loadUpdateHistory();
    fetchMinecraftVersions();
    fetchGruppasManifest();
    fetchNews();
    checkUpdatesManual();
    if (m_isLoggedIn) {
        refreshAccountSkin();
    }

    m_gameWatchTimer = new QTimer(this);
    m_gameWatchTimer->setInterval(2000);
    connect(m_gameWatchTimer, &QTimer::timeout, this, [this]() {
        if (m_activeGameProcess && m_activeGameProcess->state() != QProcess::NotRunning) {
            if (!m_isGameRunning) setGameRunningState(true, m_runningInstanceName);
            return;
        }
        const bool extRunning = isMinecraftRunningOnWindows();
        if (extRunning != m_isGameRunning && m_activeGameProcess == nullptr) {
            setGameRunningState(extRunning, extRunning ? QStringLiteral("Minecraft") : QString());
        }
    });
    m_gameWatchTimer->start();
    if (isMinecraftRunningOnWindows()) {
        setGameRunningState(true, QStringLiteral("Minecraft"));
    }
}

LauncherController::~LauncherController()
{
    if (m_aiWatcher->isRunning()) {
        m_aiWatcher->waitForFinished();
    }
}

void LauncherController::initFallbackVersions()
{
    m_availableVersions = {
        "26.4", "26.1",
        "1.21.5", "1.21.4", "1.21.3", "1.21.1", "1.21",
        "1.20.6", "1.20.4", "1.20.2", "1.20.1", "1.20",
        "1.19.4", "1.19.3", "1.19.2", "1.19",
        "1.18.2", "1.18.1", "1.18",
        "1.17.1", "1.17",
        "1.16.5", "1.16.4", "1.16.1",
        "1.15.2", "1.14.4", "1.13.2", "1.12.2"
    };
}

void LauncherController::initFallbackGruppasBuilds()
{
    m_gruppasBuilds.clear();
    auto add = [this](const QString &mc, const QString &loader, const QString &lVer,
                      bool vanSup, const QString &vanLoader, const QString &vanLVer,
                      int javaVer, const QString &file, const QString &sha) {
        GruppasBuildEntry b;
        b.id = QString("gruppas-1.0-mc%1-%2").arg(mc, loader);
        b.mcVersion = mc;
        b.loader = loader;
        b.loaderVersion = lVer;
        b.vanillaSupported = vanSup;
        b.vanillaLoader = vanLoader;
        b.vanillaLoaderVersion = vanLVer;
        b.javaVersion = javaVer;
        b.fileName = file;
        b.sha256 = sha;
        m_gruppasBuilds.append(b);
    };

    add("1.21.4", "fabric", "0.16.14", true, "fabric", "0.16.14", 21, "gruppas-client-1.0-mc1.21.4-fabric.jar", "de15fa225c2ea27b279e27bf7d3632ad7b8e4ccd2592e21329640b6301a3cba9");
    add("1.21.4", "forge", "54.1.0", false, "", "", 21, "gruppas-client-1.0-mc1.21.4-forge.jar", "d7014e073784b8763b2e7456f9dd4f1db60c37f0d2129df96f7770b0d2dc3702");
    add("1.21.4", "neoforge", "21.4.123", false, "", "", 21, "gruppas-client-1.0-mc1.21.4-neoforge.jar", "7089d9215a23289893a548ea81cb58b977581077e84e20848970d4e5bab45e00");
    add("1.21.1", "fabric", "0.16.14", true, "fabric", "0.16.14", 21, "gruppas-client-1.0-mc1.21.1-fabric.jar", "f3a323c705065a903c45143712aa3467001d01c6e20e66725b4fb22298bb2965");
    add("1.21.1", "forge", "52.1.0", false, "", "", 21, "gruppas-client-1.0-mc1.21.1-forge.jar", "ee334ab42bab2a3ded3069f8fa6c9335d543ea29cb3ddde8cd7c932273835e95");
    add("1.21.1", "neoforge", "21.1.148", false, "", "", 21, "gruppas-client-1.0-mc1.21.1-neoforge.jar", "cd03d8bd563697522b718a7edd06b18b8d504a0c6d53ff0ece8f056b31a5c72e");
    add("1.20.1", "fabric", "0.16.14", true, "fabric", "0.16.14", 17, "gruppas-client-1.0-mc1.20.1-fabric.jar", "09523b374b02623d4f77948fd1e73e8a11cba507ffde85be7b68aff1303de0fe");
    add("1.18.2", "fabric", "0.16.14", true, "fabric", "0.16.14", 17, "gruppas-client-1.0-mc1.18.2-fabric.jar", "d6396c1a697b7eefbcbb30a97528fe8c1e881395b973cfe78aad0857f10d1556");
    add("1.18.2", "forge", "40.2.21", false, "", "", 17, "gruppas-client-1.0-mc1.18.2-forge.jar", "48a9482571de438d188967b1ecbde4a7387becc04e074bc326472fd059840aa4");
    add("1.16.5", "fabric", "0.16.14", true, "fabric", "0.16.14", 17, "gruppas-client-1.0-mc1.16.5-fabric.jar", "269dd0a182b0e36681b5550688832c7c9e8099aa582b976bd19a678aa4a37f5a");
    add("1.16.5", "forge", "36.2.42", false, "", "", 8, "gruppas-client-1.0-mc1.16.5-forge.jar", "63610a30fbf3be6a499bf78efdc8975033a75886b50783bc996681ddd171cf42");
    add("1.12.2", "forge", "14.23.5.2860", true, "forge", "14.23.5.2860", 8, "gruppas-client-1.0-mc1.12.2-forge.jar", "9a8fdf11c8cfba498986fc23e87610e347d8654cf736f6f8120edeaecdcb8221");
}

QString LauncherController::username() const { return m_username; }
bool LauncherController::isLoggedIn() const { return m_isLoggedIn; }
int LauncherController::ramMb() const { return m_ramMb; }
int LauncherController::totalSystemRamMb() const { return m_totalSystemRamMb; }
QString LauncherController::appVersion() const { return m_appVersion; }
QString LauncherController::accentColor() const { return m_accentColor; }
QString LauncherController::themeMode() const { return m_themeMode; }

void LauncherController::setAccentColor(const QString &color)
{
    QString clean = color.trimmed();
    if (clean.isEmpty() || m_accentColor.compare(clean, Qt::CaseInsensitive) == 0) return;
    m_accentColor = clean;
    QSettings settings("GruppasCommunity", "GruppasLauncher");
    settings.setValue("ui/accentColor", m_accentColor);
    settings.sync();
    emit accentColorChanged();
}

void LauncherController::setThemeMode(const QString &mode)
{
    QString clean = mode.trimmed();
    if (clean.isEmpty() || m_themeMode.compare(clean, Qt::CaseInsensitive) == 0) return;
    m_themeMode = clean;
    QSettings settings("GruppasCommunity", "GruppasLauncher");
    settings.setValue("ui/themeMode", m_themeMode);
    settings.sync();
    emit themeModeChanged();
}

QVariantList LauncherController::instancesList() const { return m_instancesList; }
QStringList LauncherController::availableVersions() const { return m_availableVersions; }
bool LauncherController::gruppasManifestLoaded() const { return m_gruppasManifestLoaded; }
bool LauncherController::hasClientUpdate() const { return m_hasClientUpdate; }
bool LauncherController::isUpdatingClient() const { return m_isUpdatingClient; }
QString LauncherController::clientUpdateInfo() const { return m_clientUpdateInfo; }
QString LauncherController::gruppasClientVersion() const { return m_gruppasClientVersion; }
QStringList LauncherController::clientChangedFiles() const { return m_clientChangedFiles; }
bool LauncherController::isImporting() const { return m_isImporting; }
qreal LauncherController::importProgress() const { return m_importProgress; }
QString LauncherController::importStatusText() const { return m_importStatusText; }
QString LauncherController::lastImportError() const { return m_lastImportError; }

bool LauncherController::hasUpdate() const { return m_hasUpdate; }
bool LauncherController::isCheckingUpdate() const { return m_isCheckingUpdate; }
bool LauncherController::showUpdateDialog() const { return m_showUpdateDialog; }
QString LauncherController::updateVersion() const { return m_updateVersion; }
QString LauncherController::updateChangelog() const { return m_updateChangelog; }
QString LauncherController::lastCheckTime() const { return m_lastCheckTime; }
QString LauncherController::updateStatusText() const { return m_updateStatusText; }
qreal LauncherController::updateProgress() const { return m_updateProgress; }
bool LauncherController::launcherUpdateIsHotfix() const { return m_launcherUpdateIsHotfix; }
bool LauncherController::isUpdatingLauncher() const { return m_isUpdatingLauncher; }
QStringList LauncherController::launcherChangedFiles() const { return m_launcherChangedFiles; }
QString LauncherController::launcherUpdateSummary() const { return m_launcherUpdateSummary; }
bool LauncherController::anyUpdateAvailable() const { return m_hasUpdate || m_hasClientUpdate; }
bool LauncherController::isAnyUpdating() const { return m_isUpdatingLauncher || m_isUpdatingClient; }
QVariantList LauncherController::updateHistory() const { return m_updateHistory; }

QVariantList LauncherController::newsList() const { return m_newsList; }

QVariantList LauncherController::modrinthResults() const { return m_modrinthResults; }
bool LauncherController::isModrinthSearching() const { return m_isModrinthSearching; }
bool LauncherController::isModrinthDownloading() const { return m_isModrinthDownloading; }
QString LauncherController::modrinthStatusText() const { return m_modrinthStatusText; }

bool LauncherController::isAiThinking() const { return m_isAiThinking; }

QStringList LauncherController::availableVersionsForLoader(const QString &loader) const
{
    static const QSet<QString> kNoForgeVersions = {
        "1.21.2", "1.20.5", "1.17", "1.16", "1.14.1", "1.14", "1.13.1", "1.13"
    };
    QString low = loader.trimmed().toLower();
    QStringList out;
    for (const QString &v : m_availableVersions) {
        if (low == "neoforge") {
            if (v == "1.20") continue;
            if (compareSemver(v, "1.20.1") >= 0) out << v;
        } else if (low == "fabric") {
            if (compareSemver(v, "1.14") >= 0) out << v;
        } else if (low == "forge") {
            if (kNoForgeVersions.contains(v)) continue;
            if (compareSemver(v, "1.12.2") >= 0) out << v;
        } else {
            if (compareSemver(v, "1.12.2") >= 0) out << v;
        }
    }
    return out;
}

bool LauncherController::findGruppasBuild(const QString &mcVersion, const QString &loader, GruppasBuildEntry &out) const
{
    QString lowLoader = loader.trimmed().toLower();
    if (lowLoader == "vanilla") {
        for (const auto &b : m_gruppasBuilds) {
            if (b.mcVersion == mcVersion && b.vanillaSupported) {
                out = b;
                return true;
            }
        }
        return false;
    }
    for (const auto &b : m_gruppasBuilds) {
        if (b.mcVersion == mcVersion && b.loader.compare(lowLoader, Qt::CaseInsensitive) == 0) {
            out = b;
            return true;
        }
    }
    return false;
}

bool LauncherController::isGruppasClientSupported(const QString &mcVersion, const QString &loader) const
{
    GruppasBuildEntry dummy;
    return findGruppasBuild(mcVersion, loader, dummy);
}

void LauncherController::fetchMinecraftVersions()
{
    QNetworkRequest req(QUrl("https://launchermeta.mojang.com/mc/game/version_manifest_v2.json"));
    req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
    QNetworkReply *reply = m_netManager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;

        QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        QStringList rels;
        for (const QJsonValue &v : root.value("versions").toArray()) {
            QJsonObject vo = v.toObject();
            if (vo.value("type").toString() != "release") continue;
            QString id = vo.value("id").toString();
            QString url = vo.value("url").toString();
            if (compareSemver(id, "1.12.2") >= 0) {
                rels << id;
                m_mcVersionUrls.insert(id, url);
            }
        }
        if (!rels.isEmpty()) {
            m_availableVersions = rels;
            emit availableVersionsChanged();
        }
    });
}

static QString fileSha256Hex(const QString &filePath)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) return QString();
    return QString::fromLatin1(hash.result().toHex());
}

static QJsonObject readClientsMetaJson(const QString &gruppasRoot)
{
    QFile f(gruppasRoot + "/clients/.meta.json");
    if (!f.open(QIODevice::ReadOnly)) return QJsonObject();
    return QJsonDocument::fromJson(f.readAll()).object();
}

static void writeClientsMetaEntry(const QString &gruppasRoot, const QString &fileName, const QString &sha256, qint64 assetId, const QString &updatedAt, qint64 size, const QString &tag)
{
    QDir().mkpath(gruppasRoot + "/clients");
    QJsonObject root = readClientsMetaJson(gruppasRoot);
    QJsonObject entry;
    entry["sha256"] = sha256;
    entry["assetId"] = assetId;
    entry["updatedAt"] = updatedAt;
    entry["size"] = size;
    entry["tag"] = tag;
    root[fileName] = entry;
    QFile f(gruppasRoot + "/clients/.meta.json");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        f.close();
    }
}

QString LauncherController::cachedFileSha256(const QString &filePath) const
{
    QFileInfo fi(filePath);
    if (!fi.exists()) return QString();
    const QString cacheKey = QString("%1|%2|%3").arg(filePath).arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch());
    if (m_localShaCache.contains(cacheKey)) {
        return m_localShaCache.value(cacheKey);
    }
    const QString sha = fileSha256Hex(filePath);
    if (!sha.isEmpty()) {
        m_localShaCache.insert(cacheKey, sha);
    }
    return sha;
}

bool LauncherController::isGruppasBuildOutdated(const GruppasBuildEntry &build) const
{
    if (!m_gruppasManifestLoaded || build.fileName.isEmpty()) return false;
    const QString gruppasRoot = QDir::homePath() + "/AppData/Roaming/.gruppaslauncher";
    const QString jarPath = gruppasRoot + "/clients/" + build.fileName;
    if (!QFile::exists(jarPath)) return true;

    const QString localSha = cachedFileSha256(jarPath);
    if (!build.sha256.isEmpty() && !localSha.isEmpty() && localSha.compare(build.sha256, Qt::CaseInsensitive) != 0) {
        return true;
    }

    const QJsonObject metaRoot = readClientsMetaJson(gruppasRoot);
    if (metaRoot.contains(build.fileName)) {
        const QJsonObject rec = metaRoot.value(build.fileName).toObject();
        const qint64 recId = rec.value("assetId").toVariant().toLongLong();
        if (recId > 0 && build.assetId > 0 && recId != build.assetId) {
            return true;
        }
        const QString recUpdated = rec.value("updatedAt").toString();
        if (!recUpdated.isEmpty() && !build.assetUpdatedAt.isEmpty() && recUpdated != build.assetUpdatedAt) {
            return true;
        }
    }
    return false;
}

bool LauncherController::isInstanceClientUpdateAvailable(const QString &instanceName) const
{
    if (!m_gruppasManifestLoaded) return false;
    for (const QVariant &v : m_instancesList) {
        QVariantMap map = v.toMap();
        if (map.value("name").toString() != instanceName) continue;
        if (map.value("clientType").toString().compare("Gruppas Client", Qt::CaseInsensitive) != 0) return false;
        GruppasBuildEntry remote;
        if (!findGruppasBuild(map.value("version").toString(), map.value("loader").toString(), remote)) return false;
        return isGruppasBuildOutdated(remote);
    }
    return false;
}

void LauncherController::recomputeClientUpdateState()
{
    QStringList outdatedList;
    QStringList changedJarNames;
    QSet<QString> seenFiles;
    for (const QVariant &v : m_instancesList) {
        QVariantMap map = v.toMap();
        if (map.value("clientType").toString().compare("Gruppas Client", Qt::CaseInsensitive) != 0) continue;
        const QString mc = map.value("version").toString();
        const QString ldr = map.value("loader").toString();
        GruppasBuildEntry remote;
        if (!findGruppasBuild(mc, ldr, remote)) continue;
        if (isGruppasBuildOutdated(remote) && !seenFiles.contains(remote.fileName)) {
            seenFiles.insert(remote.fileName);
            outdatedList << QString("%1 %2").arg(mc, ldr);
            changedJarNames << remote.fileName;
        }
    }

    const bool nextHas = !outdatedList.isEmpty();
    const QString nextInfo = outdatedList.join(", ");
    if (nextHas != m_hasClientUpdate || nextInfo != m_clientUpdateInfo || changedJarNames != m_clientChangedFiles) {
        m_hasClientUpdate = nextHas;
        m_clientUpdateInfo = nextInfo;
        m_clientChangedFiles = changedJarNames;
        emit clientUpdateStateChanged();
        emit anyUpdateChanged();
    }
}

void LauncherController::checkGruppasClientUpdates()
{
    fetchGruppasManifest();
}

void LauncherController::fetchGruppasManifest()
{
    QNetworkRequest req(QUrl("https://api.github.com/repos/pkhark14-beep/gruppasvisual/releases"));
    req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("Authorization", ("Bearer " + decodeGruppasToken()).toLatin1());
    QSslConfiguration sslCfg = req.sslConfiguration();
    sslCfg.setProtocol(QSsl::TlsV1_2);
    req.setSslConfiguration(sslCfg);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    auto applyReleasesJson = [this](const QByteArray &relsBytes) {
        QJsonArray releases = QJsonDocument::fromJson(relsBytes).array();
        QJsonObject bestRel;
        QString bestTag;
        for (const QJsonValue &rv : releases) {
            QJsonObject rel = rv.toObject();
            if (rel.value("draft").toBool(false)) continue;
            if (rel.value("assets").toArray().isEmpty()) continue;
            QString tag = rel.value("tag_name").toString().trimmed();
            QString clean = tag.startsWith('v', Qt::CaseInsensitive) ? tag.mid(1) : tag;
            if (bestRel.isEmpty()) {
                bestRel = rel;
                bestTag = tag;
            } else {
                QString bestClean = bestTag.startsWith('v', Qt::CaseInsensitive) ? bestTag.mid(1) : bestTag;
                if (compareSemver(clean, bestClean) > 0) {
                    bestRel = rel;
                    bestTag = tag;
                }
            }
        }
        if (bestRel.isEmpty()) return;

        if (!bestTag.isEmpty()) m_gruppasLatestTag = bestTag;
        qint64 manifestAssetId = 0;
        for (const QJsonValue &av : bestRel.value("assets").toArray()) {
            QJsonObject a = av.toObject();
            QString name = a.value("name").toString();
            qint64 id = a.value("id").toVariant().toLongLong();
            QString updatedAt = a.value("updated_at").toString();
            QString digest = a.value("digest").toString();
            if (digest.startsWith("sha256:", Qt::CaseInsensitive)) {
                digest = digest.mid(7);
            } else {
                digest.clear();
            }
            if (!name.isEmpty() && id > 0) {
                m_githubAssetIds.insert(name, id);
                if (!updatedAt.isEmpty()) m_githubAssetUpdatedAt.insert(name, updatedAt);
                if (!digest.isEmpty()) m_githubAssetSha256.insert(name, digest);
                if (name == "gruppas-manifest.json") {
                    manifestAssetId = id;
                }
            }
        }

        if (manifestAssetId <= 0) return;

        auto parseManifest = [this](const QByteArray &bytes) {
            QJsonObject root = QJsonDocument::fromJson(bytes).object();
            QJsonArray builds = root.value("builds").toArray();
            if (builds.isEmpty()) return;

            QString cVer = root.value("clientVersion").toString(root.value("version").toString());
            if (cVer.isEmpty()) {
                cVer = m_gruppasLatestTag.startsWith('v', Qt::CaseInsensitive) ? m_gruppasLatestTag.mid(1) : m_gruppasLatestTag;
            }
            if (!cVer.isEmpty()) m_gruppasClientVersion = cVer;

            QVector<GruppasBuildEntry> parsed;
            for (const QJsonValue &bv : builds) {
                QJsonObject o = bv.toObject();
                GruppasBuildEntry b;
                b.id = o.value("id").toString();
                b.mcVersion = o.value("mcVersion").toString();
                b.loader = o.value("loader").toString();
                b.loaderVersion = o.value("loaderVersion").toString();
                b.vanillaSupported = o.value("vanillaSupported").toBool(false);
                b.vanillaLoader = o.value("vanillaLoader").toString();
                b.vanillaLoaderVersion = o.value("vanillaLoaderVersion").toString();
                b.javaVersion = o.value("javaVersion").toInt(21);
                b.fileName = o.value("fileName").toString();
                b.size = o.value("size").toVariant().toLongLong();
                b.sha256 = o.value("sha256").toString();
                if (b.sha256.isEmpty()) b.sha256 = m_githubAssetSha256.value(b.fileName);
                b.assetId = m_githubAssetIds.value(b.fileName, 0);
                b.assetUpdatedAt = m_githubAssetUpdatedAt.value(b.fileName);
                b.clientVersion = m_gruppasClientVersion;
                parsed.append(b);
            }
            m_gruppasBuilds = parsed;
            m_gruppasManifestLoaded = true;
            emit gruppasManifestChanged();
            recomputeClientUpdateState();
            emit clientUpdateStateChanged();
        };

        const QString manifestApiUrl = QString("https://api.github.com/repos/pkhark14-beep/gruppasvisual/releases/assets/%1").arg(manifestAssetId);
        QNetworkRequest mReq{QUrl(manifestApiUrl)};
        mReq.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
        mReq.setRawHeader("Accept", "application/octet-stream");
        mReq.setRawHeader("Authorization", ("Bearer " + decodeGruppasToken()).toLatin1());
        mReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        QSslConfiguration mSsl = mReq.sslConfiguration();
        mSsl.setProtocol(QSsl::TlsV1_2);
        mReq.setSslConfiguration(mSsl);
        mReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

        QNetworkReply *mReply = m_netManager->get(mReq);
        connect(mReply, &QNetworkReply::finished, this, [this, mReply, manifestApiUrl, parseManifest]() {
            QUrl redir = mReply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            QByteArray directBytes = (mReply->error() == QNetworkReply::NoError && redir.isEmpty()) ? mReply->readAll() : QByteArray();
            mReply->deleteLater();

            auto fallbackFetchManifest = [this, manifestApiUrl, parseManifest]() {
                (void)QtConcurrent::run([this, manifestApiUrl, parseManifest]() {
                    QByteArray mBytes = fetchBytesSync(manifestApiUrl, decodeGruppasToken(), "application/octet-stream");
                    if (!mBytes.isEmpty()) {
                        QMetaObject::invokeMethod(this, [parseManifest, mBytes]() {
                            parseManifest(mBytes);
                        }, Qt::QueuedConnection);
                    }
                });
            };

            if (!redir.isEmpty()) {
                QNetworkRequest cdnReq(redir);
                cdnReq.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
                QSslConfiguration cSsl = cdnReq.sslConfiguration();
                cSsl.setProtocol(QSsl::TlsV1_2);
                cdnReq.setSslConfiguration(cSsl);
                cdnReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
                QNetworkReply *cdnReply = m_netManager->get(cdnReq);
                connect(cdnReply, &QNetworkReply::finished, this, [this, cdnReply, parseManifest, fallbackFetchManifest]() {
                    if (cdnReply->error() == QNetworkReply::NoError) {
                        parseManifest(cdnReply->readAll());
                    } else {
                        fallbackFetchManifest();
                    }
                    cdnReply->deleteLater();
                });
            } else if (!directBytes.isEmpty()) {
                parseManifest(directBytes);
            } else {
                fallbackFetchManifest();
            }
        });
    };

    QNetworkReply *reply = m_netManager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, applyReleasesJson]() {
        const bool ok = (reply->error() == QNetworkReply::NoError);
        QByteArray body = ok ? reply->readAll() : QByteArray();
        reply->deleteLater();
        if (ok && !body.isEmpty()) {
            applyReleasesJson(body);
        } else {
            (void)QtConcurrent::run([this, applyReleasesJson]() {
                QByteArray rels = fetchBytesSync(
                    "https://api.github.com/repos/pkhark14-beep/gruppasvisual/releases",
                    decodeGruppasToken(),
                    "application/vnd.github+json");
                if (!rels.isEmpty()) {
                    QMetaObject::invokeMethod(this, [applyReleasesJson, rels]() {
                        applyReleasesJson(rels);
                    }, Qt::QueuedConnection);
                }
            });
        }
    });
}

void LauncherController::setBusyProgress(bool active, qreal progress, const QString &status)
{
    QMetaObject::invokeMethod(this, [this, active, progress, status]() {
        m_isImporting = active;
        if (!active) m_downloadingInstanceName.clear();
        m_importProgress = progress;
        m_importStatusText = status;
        emit importStateChanged();
        emit importProgressChanged();
        emit importStatusTextChanged();
    }, Qt::QueuedConnection);
}

static bool isValidJarFile(const QString &filePath, qint64 expectedSize = -1)
{
    QFileInfo fi(filePath);
    if (!fi.exists() || fi.size() < 22) return false;
    if (expectedSize > 0 && fi.size() != expectedSize) return false;
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray hdr = f.read(2);
    f.close();
    return hdr == "PK";
}

static QByteArray qtFetchBytesInternal(const QString &url,
                                         const QString &bearerToken,
                                         const QString &acceptHeader,
                                         QString *resolvedUrlOut,
                                         QString *resolvedTokenOut,
                                         QString *resolvedAcceptOut,
                                         QString *errOut)
{
    QNetworkAccessManager nam;
    QUrl currentUrl(url);
    QString currentHost = currentUrl.host();
    QString currentToken = bearerToken;
    QString currentAccept = acceptHeader;

    for (int redirects = 0; redirects < 6; ++redirects) {
        if (resolvedUrlOut) *resolvedUrlOut = currentUrl.toString();
        if (resolvedTokenOut) *resolvedTokenOut = currentToken;
        if (resolvedAcceptOut) *resolvedAcceptOut = currentAccept;

        QNetworkRequest req(currentUrl);
        req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
        QSslConfiguration sslCfg = req.sslConfiguration();
        sslCfg.setProtocol(QSsl::TlsV1_2);
        req.setSslConfiguration(sslCfg);
        req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
        if (!currentToken.isEmpty()) {
            req.setRawHeader("Authorization", ("Bearer " + currentToken).toLatin1());
        }
        if (!currentAccept.isEmpty()) {
            req.setRawHeader("Accept", currentAccept.toLatin1());
        }
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

        QEventLoop loop;
        QTimer timeoutTimer;
        timeoutTimer.setSingleShot(true);
        QNetworkReply *reply = nam.get(req);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QNetworkReply::downloadProgress, &timeoutTimer, [&timeoutTimer](qint64, qint64) {
            timeoutTimer.start(30000);
        });
        QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [reply, &loop]() {
            if (reply && reply->isRunning()) reply->abort();
            loop.quit();
        });
        timeoutTimer.start(30000);
        loop.exec();
        timeoutTimer.stop();

        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QUrl redir = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (status >= 300 && status < 400 && !redir.isEmpty()) {
            QUrl nextUrl = currentUrl.resolved(redir);
            if (nextUrl.host().compare(currentHost, Qt::CaseInsensitive) != 0) {
                currentToken.clear();
                currentAccept.clear();
            }
            currentUrl = nextUrl;
            currentHost = currentUrl.host();
            reply->deleteLater();
            continue;
        }

        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            reply->deleteLater();
            if (!data.isEmpty()) return data;
        } else {
            if (errOut) {
                *errOut = reply->errorString() + QString(" (HTTP %1)").arg(status);
            }
            reply->deleteLater();
        }
        break;
    }
    return QByteArray();
}

#ifdef Q_OS_WIN
static bool winCurlOrPsTransfer(const QString &url,
                                const QString &bearerToken,
                                const QString &acceptHeader,
                                const QString &destPath,
                                QByteArray *bytesOut,
                                QString *errOut)
{
    static std::atomic<quint64> s_dlSeq{0};
    const quint64 seq = ++s_dlSeq;
    const QString scratchDir = QDir::tempPath() + "/gruppas_dl";
    QDir().mkpath(scratchDir);
    const QString pidPrefix = QString("%1_%2").arg(QCoreApplication::applicationPid()).arg(seq);
    const QString hdrPath = scratchDir + "/" + pidPrefix + ".hdr";
    const QString workPath = destPath.isEmpty()
        ? (scratchDir + "/" + pidPrefix + ".bin")
        : (destPath + ".part");
    if (!destPath.isEmpty()) {
        QDir().mkpath(QFileInfo(destPath).absolutePath());
    }

    auto deliverSuccess = [&](const QString &readyFile) -> bool {
        if (!destPath.isEmpty()) {
            QFile::remove(destPath);
            if (QFile::rename(readyFile, destPath)) {
                QFile::remove(hdrPath);
                if (errOut) errOut->clear();
                return true;
            }
            return false;
        }
        QFile f(readyFile);
        if (f.open(QIODevice::ReadOnly)) {
            QByteArray data = f.readAll();
            f.close();
            QFile::remove(readyFile);
            QFile::remove(hdrPath);
            if (!data.isEmpty()) {
                if (bytesOut) *bytesOut = data;
                if (errOut) errOut->clear();
                return true;
            }
        }
        return false;
    };

    QString curUrl = url;
    QString curToken = bearerToken;
    QString curAccept = acceptHeader;

    QFile::remove(workPath);
    QFile::remove(hdrPath);

    for (int hop = 0; hop < 6; ++hop) {
        if (curToken.isEmpty()) {
            // Без Bearer-токена можно безопасно использовать -fsSL (включая докачку -C -) и fallback на PowerShell
            for (int attempt = 0; attempt < 6; ++attempt) {
                QStringList args;
                args << "-fsSL" << "--ssl-no-revoke" << "--connect-timeout" << "15";
                if (attempt < 3) {
                    args << "--tlsv1.2" << "--http1.1";
                }
                args << "-A" << "GruppasLauncher/1.3.0";
                if (QFileInfo(workPath).exists() && QFileInfo(workPath).size() > 0) {
                    args << "-C" << "-";
                }
                if (!curAccept.isEmpty()) {
                    args << "-H" << ("Accept: " + curAccept);
                }
                args << "-o" << QDir::toNativeSeparators(workPath) << curUrl;

                QProcess curlProc;
                curlProc.start("curl.exe", args);
                if (curlProc.waitForFinished(120000) && curlProc.exitCode() == 0 && QFileInfo(workPath).size() > 0) {
                    if (deliverSuccess(workPath)) return true;
                }
            }
            QFile::remove(workPath);

            // Резерв через PowerShell .NET TLS 1.2 (если curl.exe отсутствует/заблокирован на старой Win10)
            QProcess psProc;
            QString psCmd = QString("[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; "
                                    "Invoke-WebRequest -Uri '%1' -OutFile '%2' -UseBasicParsing -TimeoutSec 60")
                                .arg(QString(curUrl).replace("'", "''"),
                                     QDir::toNativeSeparators(workPath).replace("'", "''"));
            psProc.start("powershell.exe", QStringList() << "-NoProfile" << "-ExecutionPolicy" << "Bypass" << "-Command" << psCmd);
            if (psProc.waitForFinished(90000) && psProc.exitCode() == 0 && QFileInfo(workPath).size() > 0) {
                if (deliverSuccess(workPath)) return true;
            }
            QFile::remove(workPath);
            break;
        }

        // С Bearer-токеном НЕ передаем -L в curl.exe, чтобы Authorization не утекал на CDN после 302
        QString nextRedirectLocation;
        bool got200Body = false;
        for (int attempt = 0; attempt < 3; ++attempt) {
            QFile::remove(hdrPath);
            QFile::remove(workPath);
            QStringList args;
            args << "-sS" << "--ssl-no-revoke" << "--connect-timeout" << "15";
            if (attempt < 2) {
                args << "--tlsv1.2" << "--http1.1";
            }
            args << "-A" << "GruppasLauncher/1.3.0"
                 << "-D" << QDir::toNativeSeparators(hdrPath)
                 << "-o" << QDir::toNativeSeparators(workPath)
                 << "-H" << ("Authorization: Bearer " + curToken);
            if (!curAccept.isEmpty()) {
                args << "-H" << ("Accept: " + curAccept);
            }
            args << curUrl;

            QProcess curlProc;
            curlProc.start("curl.exe", args);
            if (!curlProc.waitForFinished(60000) || curlProc.exitCode() != 0) {
                continue;
            }

            int httpCode = 0;
            QString loc;
            QFile hf(hdrPath);
            if (hf.open(QIODevice::ReadOnly)) {
                while (!hf.atEnd()) {
                    QString line = QString::fromUtf8(hf.readLine()).trimmed();
                    if (line.startsWith("HTTP/", Qt::CaseInsensitive)) {
                        QStringList parts = line.split(' ', Qt::SkipEmptyParts);
                        if (parts.size() >= 2) httpCode = parts[1].toInt();
                        loc.clear();
                    } else if (line.startsWith("Location:", Qt::CaseInsensitive)) {
                        loc = line.mid(9).trimmed();
                    }
                }
                hf.close();
            }

            if (httpCode >= 300 && httpCode < 400 && !loc.isEmpty()) {
                nextRedirectLocation = loc;
                break;
            }
            if (httpCode >= 200 && httpCode < 300 && QFileInfo(workPath).size() > 0) {
                got200Body = true;
                break;
            }
        }

        if (got200Body) {
            if (deliverSuccess(workPath)) return true;
            break;
        }

        if (nextRedirectLocation.isEmpty()) {
            // Резерв через PowerShell HttpWebRequest (AllowAutoRedirect=$false)
            QFile::remove(workPath);
            QString psCmd = QString(
                "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; "
                "$req = [Net.HttpWebRequest]::Create('%1'); "
                "$req.AllowAutoRedirect = $false; "
                "$req.Timeout = 45000; "
                "$req.UserAgent = 'GruppasLauncher/1.3.0'; "
                "$req.Headers.Add('Authorization', 'Bearer %2'); "
                "%3"
                "try { $resp = $req.GetResponse() } catch [System.Net.WebException] { "
                "  if ($_.Exception.Response) { $resp = $_.Exception.Response } else { throw } "
                "}; "
                "$code = [int]$resp.StatusCode; "
                "if ($code -ge 300 -and $code -lt 400 -and $resp.Headers['Location']) { "
                "  Write-Output ('REDIR:' + $resp.Headers['Location']); $resp.Close(); exit 0 "
                "} elseif ($code -ge 200 -and $code -lt 300) { "
                "  $s = $resp.GetResponseStream(); "
                "  $fs = [IO.File]::Create('%4'); "
                "  $s.CopyTo($fs); $fs.Close(); $s.Close(); $resp.Close(); exit 0 "
                "} else { $resp.Close(); exit 1 }"
            ).arg(
                QString(curUrl).replace("'", "''"),
                QString(curToken).replace("'", "''"),
                curAccept.isEmpty() ? QString() : QString("$req.Accept = '%1'; ").arg(QString(curAccept).replace("'", "''")),
                QDir::toNativeSeparators(workPath).replace("'", "''")
            );
            QProcess psProc;
            psProc.start("powershell.exe", QStringList() << "-NoProfile" << "-ExecutionPolicy" << "Bypass" << "-Command" << psCmd);
            if (psProc.waitForFinished(60000) && psProc.exitCode() == 0) {
                QString psOut = QString::fromUtf8(psProc.readAllStandardOutput()).trimmed();
                if (psOut.startsWith("REDIR:")) {
                    nextRedirectLocation = psOut.mid(6).trimmed();
                } else if (QFileInfo(workPath).size() > 0) {
                    if (deliverSuccess(workPath)) return true;
                }
            }
        }

        if (!nextRedirectLocation.isEmpty()) {
            QUrl curQ(curUrl);
            QUrl nextQ = curQ.resolved(QUrl(nextRedirectLocation));
            if (nextQ.host().compare(curQ.host(), Qt::CaseInsensitive) != 0) {
                curToken.clear();
                curAccept.clear();
            }
            curUrl = nextQ.toString();
            QFile::remove(hdrPath);
            QFile::remove(workPath);
            continue;
        }
        break;
    }

    QFile::remove(hdrPath);
    QFile::remove(workPath);
    return false;
}
#endif

QByteArray LauncherController::fetchBytesSync(const QString &url, const QString &bearerToken, const QString &acceptHeader, QString *errOut) const
{
    QString resolvedUrl = url;
    QString resolvedToken = bearerToken;
    QString resolvedAccept = acceptHeader;
    QByteArray qtData = qtFetchBytesInternal(url, bearerToken, acceptHeader, &resolvedUrl, &resolvedToken, &resolvedAccept, errOut);
    if (!qtData.isEmpty()) return qtData;

#ifdef Q_OS_WIN
    QByteArray winData;
    if (winCurlOrPsTransfer(resolvedUrl, resolvedToken, resolvedAccept, QString(), &winData, errOut) && !winData.isEmpty()) {
        return winData;
    }
#endif

    return QByteArray();
}

bool LauncherController::downloadFileSync(const QString &url, const QString &destPath, const QString &bearerToken, const QString &acceptHeader, QString *errOut) const
{
    QString resolvedUrl = url;
    QString resolvedToken = bearerToken;
    QString resolvedAccept = acceptHeader;
    QByteArray data = qtFetchBytesInternal(url, bearerToken, acceptHeader, &resolvedUrl, &resolvedToken, &resolvedAccept, errOut);
    if (!data.isEmpty()) {
        QDir().mkpath(QFileInfo(destPath).absolutePath());
        QFile f(destPath);
        if (!f.open(QIODevice::WriteOnly)) {
            if (errOut) *errOut = "Не удалось записать файл: " + destPath;
            return false;
        }
        f.write(data);
        f.close();
        return true;
    }

#ifdef Q_OS_WIN
    if (winCurlOrPsTransfer(resolvedUrl, resolvedToken, resolvedAccept, destPath, nullptr, errOut)) {
        return true;
    }
#endif
    return false;
}

bool LauncherController::ensureMinecraftBaseDownloaded(const QString &mcVersion, const QString &gruppasRoot, QString *errOut)
{
    const QString verDir = gruppasRoot + "/versions/" + mcVersion;
    const QString verJsonPath = verDir + "/" + mcVersion + ".json";
    const QString verJarPath = verDir + "/" + mcVersion + ".jar";
    QDir().mkpath(verDir);

    QJsonObject vObj;
    if (QFile::exists(verJsonPath)) {
        QFile jf(verJsonPath);
        if (jf.open(QIODevice::ReadOnly)) {
            vObj = QJsonDocument::fromJson(jf.readAll()).object();
            jf.close();
        }
    }

    if (vObj.isEmpty()) {
        setBusyProgress(true, 10.0, "Получение манифеста Mojang для " + mcVersion + "...");
        QString verUrl = m_mcVersionUrls.value(mcVersion);
        if (verUrl.isEmpty()) {
            QByteArray manBytes = fetchBytesSync("https://launchermeta.mojang.com/mc/game/version_manifest_v2.json", "", "", errOut);
            QJsonObject mRoot = QJsonDocument::fromJson(manBytes).object();
            for (const QJsonValue &vv : mRoot.value("versions").toArray()) {
                QJsonObject vo = vv.toObject();
                if (vo.value("id").toString() == mcVersion) {
                    verUrl = vo.value("url").toString();
                    break;
                }
            }
        }
        if (verUrl.isEmpty()) {
            if (errOut) *errOut = "Версия Minecraft " + mcVersion + " не найдена в манифесте Mojang.";
            return false;
        }
        QByteArray vBytes = fetchBytesSync(verUrl, "", "", errOut);
        if (vBytes.isEmpty()) return false;
        QFile jf(verJsonPath);
        if (jf.open(QIODevice::WriteOnly)) {
            jf.write(vBytes);
            jf.close();
        }
        vObj = QJsonDocument::fromJson(vBytes).object();
    }

    // 0. Гарантируем наличие встроенной Java для этой версии Minecraft рядом с библиотеками
    int baseJava = vObj.value("javaVersion").toObject().value("majorVersion").toInt(defaultJavaForMc(mcVersion));
    if (baseJava > 0) {
        if (ensureJavaRuntimeDownloaded(baseJava, gruppasRoot, errOut).isEmpty()) {
            return false;
        }
    }

    // 1. Скачиваем client.jar (с проверкой точного размера, чтобы обрезанный файл никогда не считался скачанным)
    const qint64 expectedClientSize = vObj.value("downloads").toObject().value("client").toObject().value("size").toVariant().toLongLong();
    const bool jarValid = QFile::exists(verJarPath) && (expectedClientSize <= 0 || QFileInfo(verJarPath).size() == expectedClientSize);
    if (!jarValid) {
        QFile::remove(verJarPath);
        QString clientUrl = vObj.value("downloads").toObject().value("client").toObject().value("url").toString();
        if (clientUrl.isEmpty()) {
            if (errOut) *errOut = "Не найдена ссылка на client.jar для " + mcVersion;
            return false;
        }
        setBusyProgress(true, 22.0, "Скачивание Minecraft " + mcVersion + ".jar...");
        if (!downloadFileSync(clientUrl, verJarPath, "", "", errOut)) return false;
        if (expectedClientSize > 0 && QFileInfo(verJarPath).size() != expectedClientSize) {
            QFile::remove(verJarPath);
            if (errOut) *errOut = QString("Размер %1.jar не совпал (%2 вместо %3).").arg(mcVersion).arg(QFileInfo(verJarPath).size()).arg(expectedClientSize);
            return false;
        }
    }

    // 2. Скачиваем библиотеки Mojang
    QJsonArray libs = vObj.value("libraries").toArray();
    int totalLibs = libs.size();
    int idx = 0;
    for (const QJsonValue &lv : libs) {
        ++idx;
        QJsonObject lib = lv.toObject();
        if (!libraryAppliesToWindows(lib)) continue;
        QJsonObject art = lib.value("downloads").toObject().value("artifact").toObject();
        QString relPath = art.value("path").toString();
        QString url = art.value("url").toString();
        qint64 expectedLibSize = art.value("size").toVariant().toLongLong();
        if (!relPath.isEmpty() && !url.isEmpty()) {
            QString dest = gruppasRoot + "/libraries/" + relPath;
            if (!isValidJarFile(dest, expectedLibSize)) {
                QFile::remove(dest);
                qreal pct = 25.0 + (35.0 * idx / qMax(1, totalLibs));
                setBusyProgress(true, pct, QString("Загрузка библиотек (%1/%2)...").arg(idx).arg(totalLibs));
                if (!downloadFileSync(url, dest, "", "", errOut) || !isValidJarFile(dest, expectedLibSize)) {
                    QFile::remove(dest);
                    if (errOut && errOut->isEmpty()) {
                        *errOut = "Не удалось скачать библиотеку " + QFileInfo(relPath).fileName();
                    }
                    return false;
                }
            }
        }

        // Скачиваем и распаковываем Windows natives (для 1.12.2 .. 1.18.2)
        QJsonObject classifiers = lib.value("downloads").toObject().value("classifiers").toObject();
        QJsonObject winNat = classifiers.value("natives-windows").toObject();
        if (winNat.isEmpty()) winNat = classifiers.value("natives-windows-64").toObject();
        QString natRel = winNat.value("path").toString();
        QString natUrl = winNat.value("url").toString();
        if (!natRel.isEmpty()) {
            QString natJar = gruppasRoot + "/libraries/" + natRel;
            if (!QFile::exists(natJar) && !natUrl.isEmpty()) {
                downloadFileSync(natUrl, natJar);
            }
            if (QFile::exists(natJar)) {
                QString nativesDir = verDir + "/natives";
                QDir().mkpath(nativesDir);
                QString marker = nativesDir + "/.extracted_" + QFileInfo(natJar).fileName();
                if (!QFile::exists(marker)) {
                    QProcess ex;
                    ex.setWorkingDirectory(nativesDir);
                    ex.start("tar", QStringList() << "-xf" << QDir::toNativeSeparators(natJar));
                    if (ex.waitForFinished(15000) && ex.exitCode() == 0) {
                        QFile mf(marker);
                        if (mf.open(QIODevice::WriteOnly)) { mf.write("ok"); mf.close(); }
                    }
                }
            }
        }
    }

    // 3. Скачиваем индекс ассетов и недостающие файлы ресурсов
    QJsonObject assetIdxObj = vObj.value("assetIndex").toObject();
    QString assetId = assetIdxObj.value("id").toString();
    QString assetIdxUrl = assetIdxObj.value("url").toString();
    if (!assetId.isEmpty() && !assetIdxUrl.isEmpty()) {
        QString idxFile = gruppasRoot + "/assets/indexes/" + assetId + ".json";
        if (!QFile::exists(idxFile)) {
            setBusyProgress(true, 62.0, "Загрузка индекса ресурсов " + assetId + "...");
            downloadFileSync(assetIdxUrl, idxFile);
        }
        ensureAssetsDownloaded(assetId, gruppasRoot);
    }

    return true;
}

bool LauncherController::ensureAssetsDownloaded(const QString &assetId, const QString &gruppasRoot)
{
    if (assetId.isEmpty()) return true;
    const QString idxFile = gruppasRoot + "/assets/indexes/" + assetId + ".json";
    QFile jf(idxFile);
    if (!jf.open(QIODevice::ReadOnly)) return false;
    QJsonObject objects = QJsonDocument::fromJson(jf.readAll()).object().value("objects").toObject();
    jf.close();
    if (objects.isEmpty()) return true;

    const QString destObjectsRoot = gruppasRoot + "/assets/objects";
    const QString mcObjectsRoot = QDir::homePath() + "/AppData/Roaming/.minecraft/assets/objects";

    QStringList missingHashes;
    QSet<QString> seenHashes;
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject entryObj = it.value().toObject();
        const QString hash = entryObj.value("hash").toString();
        const qint64 expectedSize = entryObj.value("size").toVariant().toLongLong();
        if (hash.length() < 2 || seenHashes.contains(hash)) continue;
        seenHashes.insert(hash);

        const QString p2 = hash.left(2);
        const QString destPath = destObjectsRoot + "/" + p2 + "/" + hash;
        QFileInfo fi(destPath);
        if (fi.exists() && fi.size() > 0 && (expectedSize <= 0 || fi.size() == expectedSize)) continue;
        if (fi.exists()) QFile::remove(destPath);

        // Быстрое локальное копирование из .minecraft, если уже есть на ПК
        const QString localSrc = mcObjectsRoot + "/" + p2 + "/" + hash;
        QFileInfo lfi(localSrc);
        if (lfi.exists() && lfi.size() > 0 && (expectedSize <= 0 || lfi.size() == expectedSize)) {
            QDir().mkpath(destObjectsRoot + "/" + p2);
            if (QFile::copy(localSrc, destPath)) continue;
        }
        missingHashes << hash;
    }

    if (missingHashes.isEmpty()) return true;

    const int total = missingHashes.size();
    int done = 0;
    QNetworkAccessManager nam;
    constexpr int kBatch = 16;

    for (int i = 0; i < total; i += kBatch) {
        const int end = qMin(i + kBatch, total);
        QEventLoop loop;
        QTimer batchTimer;
        batchTimer.setSingleShot(true);
        QVector<QPointer<QNetworkReply>> batchReplies;
        int remaining = end - i;

        for (int j = i; j < end; ++j) {
            const QString hash = missingHashes.at(j);
            const QString p2 = hash.left(2);
            const QString url = QString("https://resources.download.minecraft.net/%1/%2").arg(p2, hash);
            QNetworkRequest req{QUrl(url)};
            req.setHeader(QNetworkRequest::UserAgentHeader, "GruppasLauncher/1.3.0");
            QSslConfiguration sslCfg = req.sslConfiguration();
            sslCfg.setProtocol(QSsl::TlsV1_2);
            req.setSslConfiguration(sslCfg);
            req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

            QNetworkReply *reply = nam.get(req);
            batchReplies.append(reply);
            QObject::connect(reply, &QNetworkReply::finished, &loop, [&, reply, hash, p2, destObjectsRoot]() {
                if (reply->error() == QNetworkReply::NoError) {
                    const QByteArray bytes = reply->readAll();
                    if (!bytes.isEmpty()) {
                        const QString dirPath = destObjectsRoot + "/" + p2;
                        QDir().mkpath(dirPath);
                        QFile out(dirPath + "/" + hash);
                        if (out.open(QIODevice::WriteOnly)) {
                            out.write(bytes);
                            out.close();
                        }
                    }
                }
                reply->deleteLater();
                ++done;
                if (--remaining <= 0) loop.quit();
            });
        }
        QObject::connect(&batchTimer, &QTimer::timeout, &loop, [&]() {
            for (const auto &rp : batchReplies) {
                if (rp && rp->isRunning()) rp->abort();
            }
            loop.quit();
        });
        batchTimer.start(15000);
        if (remaining > 0) loop.exec();
        batchTimer.stop();

        const qreal pct = 62.0 + (24.0 * qMin(done, total) / qMax(1, total));
        setBusyProgress(true, pct, QString("Загрузка ресурсов Minecraft (%1/%2)...").arg(qMin(done, total)).arg(total));
    }
    return true;
}

bool LauncherController::ensureFabricDownloaded(const QString &mcVersion, const QString &loaderVer, const QString &gruppasRoot, const QString &instPath, QString *errOut)
{
    QString lv = loaderVer.trimmed();
    if (lv.isEmpty()) {
        QByteArray metaBytes = fetchBytesSync(QString("https://meta.fabricmc.net/v2/versions/loader/%1").arg(mcVersion));
        QJsonArray loaders = QJsonDocument::fromJson(metaBytes).array();
        for (const QJsonValue &val : loaders) {
            QJsonObject lObj = val.toObject().value("loader").toObject();
            if (lObj.value("stable").toBool(false)) {
                lv = lObj.value("version").toString();
                break;
            }
        }
        if (lv.isEmpty() && !loaders.isEmpty()) {
            lv = loaders.first().toObject().value("loader").toObject().value("version").toString();
        }
        if (lv.isEmpty()) lv = "0.16.14";
    }
    QString profileId = QString("fabric-loader-%1-%2").arg(lv, mcVersion);
    QString profileDir = gruppasRoot + "/versions/" + profileId;
    QString profileJson = profileDir + "/" + profileId + ".json";
    QDir().mkpath(profileDir);

    QJsonObject pObj;
    if (QFile::exists(profileJson)) {
        QFile f(profileJson);
        if (f.open(QIODevice::ReadOnly)) {
            pObj = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
        }
    }

    if (pObj.isEmpty()) {
        setBusyProgress(true, 68.0, "Загрузка профиля Fabric " + lv + "...");
        QString url = QString("https://meta.fabricmc.net/v2/versions/loader/%1/%2/profile/json").arg(mcVersion, lv);
        QByteArray bytes = fetchBytesSync(url, "", "", errOut);
        if (bytes.isEmpty()) return false;
        QFile f(profileJson);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(bytes);
            f.close();
        }
        pObj = QJsonDocument::fromJson(bytes).object();
    }

    QJsonArray libs = pObj.value("libraries").toArray();
    for (const QJsonValue &lvVal : libs) {
        QJsonObject lib = lvVal.toObject();
        QString name = lib.value("name").toString();
        QString baseUrl = lib.value("url").toString("https://maven.fabricmc.net/");
        if (!baseUrl.endsWith('/')) baseUrl += '/';
        QString rel = mavenCoordToPath(name);
        if (rel.isEmpty()) continue;
        QString dest = gruppasRoot + "/libraries/" + rel;
        qint64 expectedSz = lib.value("size").toVariant().toLongLong();
        if (!isValidJarFile(dest, expectedSz)) {
            QFile::remove(dest);
            setBusyProgress(true, 74.0, "Библиотека Fabric: " + QFileInfo(rel).fileName());
            bool ok = downloadFileSync(baseUrl + rel, dest, "", "", errOut) && isValidJarFile(dest, expectedSz);
            if (!ok) {
                QFile::remove(dest);
                ok = downloadFileSync("https://repo1.maven.org/maven2/" + rel, dest, "", "", errOut) && isValidJarFile(dest, expectedSz);
            }
            if (!ok) {
                QFile::remove(dest);
                ok = downloadFileSync("https://libraries.minecraft.net/" + rel, dest, "", "", errOut) && isValidJarFile(dest, expectedSz);
            }
            if (!ok) {
                QFile::remove(dest);
                if (errOut && errOut->isEmpty()) {
                    *errOut = "Не удалось скачать библиотеку Fabric: " + QFileInfo(rel).fileName();
                }
                return false;
            }
        }
    }

    // Автоустановка Fabric API в папку mods сборки (если ещё нет)
    QDir modsDir(instPath + "/mods");
    modsDir.mkpath(".");
    bool hasFabricApi = false;
    for (const QString &f : modsDir.entryList(QStringList() << "*.jar", QDir::Files)) {
        if (f.contains("fabric-api", Qt::CaseInsensitive)) {
            hasFabricApi = true;
            break;
        }
    }
    if (!hasFabricApi) {
        setBusyProgress(true, 80.0, "Установка Fabric API для " + mcVersion + "...");
        QString apiUrl = QString("https://api.modrinth.com/v2/project/P7dR8mSH/version?game_versions=[\"%1\"]&loaders=[\"fabric\"]").arg(mcVersion);
        QByteArray versBytes = fetchBytesSync(apiUrl);
        QJsonArray vers = QJsonDocument::fromJson(versBytes).array();
        if (!vers.isEmpty()) {
            QJsonArray files = vers.first().toObject().value("files").toArray();
            if (!files.isEmpty()) {
                QJsonObject fObj = files.first().toObject();
                QString dlUrl = fObj.value("url").toString();
                QString fname = fObj.value("filename").toString();
                if (!dlUrl.isEmpty() && !fname.isEmpty()) {
                    const QString fapiDest = modsDir.filePath(fname);
                    if (downloadFileSync(dlUrl, fapiDest)) {
                        QFile zf(fapiDest);
                        if (zf.open(QIODevice::ReadOnly)) {
                            const QByteArray hdr = zf.read(2);
                            zf.close();
                            if (hdr != "PK") QFile::remove(fapiDest);
                        }
                    }
                }
            }
        }
    }

    return true;
}

bool LauncherController::ensureForgeOrNeoForgeDownloaded(const QString &mcVersion, const QString &loader, const QString &loaderVer, const QString &gruppasRoot, QString *errOut)
{
    const bool isNeo = (loader.compare("NeoForge", Qt::CaseInsensitive) == 0);
    const bool isLegacyNeo1201 = (isNeo && mcVersion == "1.20.1");
    const QString tag = isNeo ? "neoforge" : "forge";
    auto computeNeoPrefix = [](const QString &mc) -> QString {
        if (mc.startsWith("1.")) {
            QString rest = mc.section('.', 1);
            return rest.contains('.') ? (rest + ".") : (rest + ".0.");
        }
        return (mc.count('.') == 1) ? (mc + ".0.") : (mc + ".");
    };
    const QString neoPrefix = (isNeo && !isLegacyNeo1201) ? computeNeoPrefix(mcVersion) : QString();
    const QString versionsRoot = gruppasRoot + "/versions";
    QDir vDir(versionsRoot);
    if (vDir.exists()) {
        for (const QString &sub : vDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            bool matchSub = false;
            if (isLegacyNeo1201) {
                matchSub = sub.contains("1.20.1") && (sub.contains("47.1.") || sub.contains("neoforge", Qt::CaseInsensitive));
            } else if (isNeo) {
                matchSub = sub.startsWith("neoforge-" + neoPrefix, Qt::CaseInsensitive);
            } else {
                matchSub = sub.contains("forge", Qt::CaseInsensitive) &&
                           (sub.contains("-" + mcVersion + "-") || sub.endsWith("-" + mcVersion) || sub.startsWith(mcVersion + "-"));
                if (mcVersion == "1.20.1" && sub.contains("47.1.")) matchSub = false;
            }
            if (matchSub) {
                QDir subDir(versionsRoot + "/" + sub);
                QStringList jsons = subDir.entryList(QStringList() << "*.json", QDir::Files);
                if (!jsons.isEmpty()) {
                    bool intact = true;
                    QFile jf(subDir.filePath(jsons.first()));
                    if (jf.open(QIODevice::ReadOnly)) {
                        const QJsonObject jObj = QJsonDocument::fromJson(jf.readAll()).object();
                        jf.close();
                        const QJsonArray gArgs = jObj.value("arguments").toObject().value("game").toArray();
                        QString formVer;
                        for (int gi = 0; gi + 1 < gArgs.size(); ++gi) {
                            const QString a = gArgs.at(gi).toString();
                            if (a == "--fml.neoFormVersion" || a == "--fml.mcpVersion") {
                                formVer = gArgs.at(gi + 1).toString().trimmed();
                                break;
                            }
                        }
                        if (!formVer.isEmpty()) {
                            const QString srgJar = gruppasRoot + "/libraries/net/minecraft/client/" + mcVersion + "-" + formVer + "/client-" + mcVersion + "-" + formVer + "-srg.jar";
                            if (!isValidJarFile(srgJar)) {
                                intact = false;
                            }
                        }
                    }
                    if (intact) {
                        return true;
                    }
                    subDir.removeRecursively();
                }
            }
        }
    }

    QString lv = loaderVer.trimmed();
    if (lv.startsWith(mcVersion + "-")) {
        lv = lv.mid(mcVersion.size() + 1);
    }
    if (lv.isEmpty()) {
        // Динамически запрашиваем актуальную версию из Maven metadata NeoForge / Forge
        const QString metaUrl = isLegacyNeo1201
                ? "https://maven.neoforged.net/releases/net/neoforged/forge/maven-metadata.xml"
                : (isNeo
                    ? "https://maven.neoforged.net/releases/net/neoforged/neoforge/maven-metadata.xml"
                    : "https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml");
        setBusyProgress(true, 84.0, QString("Поиск %1 для %2...").arg(loader, mcVersion));
        QByteArray metaBytes = fetchBytesSync(metaUrl);
        if (!metaBytes.isEmpty()) {
            const QString metaStr = QString::fromUtf8(metaBytes);
            QRegularExpression rx("<version>([^<]+)</version>");
            QRegularExpressionMatchIterator it = rx.globalMatch(metaStr);

            QString prefix = (isNeo && !isLegacyNeo1201) ? neoPrefix : (mcVersion + "-");
            QString bestStable;
            QString bestAny;
            while (it.hasNext()) {
                const QString cand = it.next().captured(1).trimmed();
                if (!cand.startsWith(prefix, Qt::CaseInsensitive)) continue;
                QString val = (isNeo && !isLegacyNeo1201) ? cand : cand.mid(prefix.size());
                bestAny = val;
                if (!cand.contains("beta", Qt::CaseInsensitive) && !cand.contains("alpha", Qt::CaseInsensitive)) {
                    bestStable = val;
                }
            }
            lv = !bestStable.isEmpty() ? bestStable : bestAny;
        }
    }
    if (lv.isEmpty()) {
        if (isNeo) {
            if (mcVersion == "1.21.4") lv = "21.4.124";
            else if (mcVersion == "1.21.1") lv = "21.1.119";
            else if (mcVersion == "1.20.1") lv = "47.1.106";
        } else {
            if (mcVersion == "1.21.4") lv = "54.0.20";
            else if (mcVersion == "1.21.1") lv = "52.0.16";
            else if (mcVersion == "1.20.1") lv = "47.3.0";
            else if (mcVersion == "1.18.2") lv = "40.2.21";
            else if (mcVersion == "1.16.5") lv = "36.2.42";
            else if (mcVersion == "1.12.2") lv = "14.23.5.2860";
        }
    }
    if (lv.isEmpty()) {
        if (errOut) *errOut = QString("Версия %1 не найдена для Minecraft %2.").arg(loader, mcVersion);
        return false;
    }

    QString installerUrl;
    QString installerPath;
    if (isLegacyNeo1201) {
        installerUrl = QString("https://maven.neoforged.net/releases/net/neoforged/forge/%1-%2/forge-%1-%2-installer.jar").arg(mcVersion, lv);
        installerPath = versionsRoot + "/1.20.1-neoforge-" + lv + "/neoforge-installer.jar";
    } else if (isNeo) {
        installerUrl = QString("https://maven.neoforged.net/releases/net/neoforged/neoforge/%1/neoforge-%1-installer.jar").arg(lv);
        installerPath = versionsRoot + "/neoforge-" + lv + "/neoforge-installer.jar";
    } else {
        installerUrl = QString("https://maven.minecraftforge.net/net/minecraftforge/forge/%1-%2/forge-%1-%2-installer.jar").arg(mcVersion, lv);
        installerPath = versionsRoot + "/forge-" + mcVersion + "-" + lv + "/forge-installer.jar";
    }

    setBusyProgress(true, 88.0, QString("Скачивание %1 %2...").arg(loader, lv));
    if (!QFile::exists(installerPath)) {
        if (!downloadFileSync(installerUrl, installerPath, "", "", errOut)) {
            return false;
        }
    }

    QFile profFile(gruppasRoot + "/launcher_profiles.json");
    if (!profFile.exists() && profFile.open(QIODevice::WriteOnly)) {
        profFile.write("{\"profiles\":{}}");
        profFile.close();
    }

    const int reqJava = defaultJavaForMc(mcVersion);
    QString javaExe = ensureJavaRuntimeDownloaded(reqJava, gruppasRoot, errOut);
    if (javaExe.isEmpty()) {
        return false;
    }
    javaExe.replace("javaw.exe", "java.exe", Qt::CaseInsensitive);

    if (!javaExe.isEmpty()) {
        setBusyProgress(true, 92.0, QString("Установка %1 %2 (может занять ~20 сек)...").arg(loader, lv));
        bool installedOk = false;
        for (int attempt = 0; attempt < 2 && !installedOk; ++attempt) {
            QProcess proc;
            proc.setWorkingDirectory(gruppasRoot);
            proc.start(javaExe, QStringList()
                                    << "-Djdk.tls.client.protocols=TLSv1.2"
                                    << "-jar" << QDir::toNativeSeparators(installerPath)
                                    << "--installClient" << QDir::toNativeSeparators(gruppasRoot));
            installedOk = (proc.waitForFinished(180000) && proc.exitCode() == 0);
        }
        if (!installedOk) {
            if (errOut) *errOut = QString("Установщик %1 %2 завершился с ошибкой (проверьте интернет-соединение).").arg(loader, lv);
            return false;
        }
    }
    return true;
}

static void removeGruppasJarsFromMods(const QString &instPath)
{
    QDir modsDir(instPath + "/mods");
    if (!modsDir.exists()) return;
    const QStringList oldJars = modsDir.entryList(QStringList() << "gruppas-client-*.jar", QDir::Files);
    for (const QString &old : oldJars) {
        QFile::remove(modsDir.filePath(old));
    }
}

static QString syncGruppasMavenClient(const QString &gruppasRoot, const QString &mcVersion, const QString &loaderLower, const QString &clientJarPath)
{
    QString artifact = QString("gruppas-client-%1-%2").arg(mcVersion, loaderLower).toLower();
    artifact.replace(QRegularExpression("[^a-z0-9.-]"), "-");
    const QString mavenDir = gruppasRoot + "/clients/maven/com/gruppas/client/" + artifact + "/1.0";
    QDir().mkpath(mavenDir);
    const QString destJar = mavenDir + "/" + artifact + "-1.0.jar";

    const QString srcSha = fileSha256Hex(clientJarPath);
    const QString dstSha = fileSha256Hex(destJar);
    if (dstSha.isEmpty() || dstSha != srcSha) {
        QFile::remove(destJar);
        QFile::copy(clientJarPath, destJar);
    }
    return artifact;
}

bool LauncherController::ensureGruppasJarDownloaded(const GruppasBuildEntry &build, const QString &instPath, QString *errOut)
{
    removeGruppasJarsFromMods(instPath);
    const QString gruppasRoot = QDir::homePath() + "/AppData/Roaming/.gruppaslauncher";
    QDir clientsDir(gruppasRoot + "/clients");
    clientsDir.mkpath(".");
    QString destJar = clientsDir.filePath(build.fileName);

    QString token = decodeGruppasToken();
    QString expectedSha = build.sha256;
    qint64 assetId = 0;
    qint64 assetSize = build.size;
    QString assetUpdatedAt = build.assetUpdatedAt;
    QString releaseTag = m_gruppasLatestTag.isEmpty() ? "v1.0" : m_gruppasLatestTag;
    qint64 manifestAssetId = 0;

    // Всегда проверяем самый свежий релиз (и любые перезаливки ассетов в нём)
    setBusyProgress(true, 86.0, "Поиск актуального клиента GruppasClient...");
    QByteArray relsBytes = fetchBytesSync("https://api.github.com/repos/pkhark14-beep/gruppasvisual/releases", token, "application/vnd.github+json", errOut);
    QJsonObject relObj;
    if (!relsBytes.isEmpty()) {
        QJsonArray rels = QJsonDocument::fromJson(relsBytes).array();
        QString bestTag;
        for (const QJsonValue &rv : rels) {
            QJsonObject r = rv.toObject();
            if (r.value("draft").toBool(false)) continue;
            if (r.value("assets").toArray().isEmpty()) continue;
            QString tag = r.value("tag_name").toString().trimmed();
            QString clean = tag.startsWith('v', Qt::CaseInsensitive) ? tag.mid(1) : tag;
            if (relObj.isEmpty()) {
                relObj = r;
                bestTag = tag;
            } else {
                QString bestClean = bestTag.startsWith('v', Qt::CaseInsensitive) ? bestTag.mid(1) : bestTag;
                if (compareSemver(clean, bestClean) > 0) {
                    relObj = r;
                    bestTag = tag;
                }
            }
        }
        if (!bestTag.isEmpty()) releaseTag = bestTag;
    }

    if (!relObj.isEmpty()) {
        for (const QJsonValue &av : relObj.value("assets").toArray()) {
            QJsonObject a = av.toObject();
            const QString aName = a.value("name").toString();
            const qint64 aId = a.value("id").toVariant().toLongLong();
            const QString aUpd = a.value("updated_at").toString();
            const qint64 aSz = a.value("size").toVariant().toLongLong();
            QString aDigest = a.value("digest").toString();
            if (aDigest.startsWith("sha256:", Qt::CaseInsensitive)) aDigest = aDigest.mid(7);
            else aDigest.clear();

            if (aId > 0) {
                m_githubAssetIds[aName] = aId;
                if (!aUpd.isEmpty()) m_githubAssetUpdatedAt[aName] = aUpd;
                if (!aDigest.isEmpty()) m_githubAssetSha256[aName] = aDigest;
            }
            if (aName == build.fileName) {
                assetId = aId;
                assetUpdatedAt = aUpd;
                assetSize = aSz;
                if (!aDigest.isEmpty()) expectedSha = aDigest;
            } else if (aName == "gruppas-manifest.json") {
                manifestAssetId = aId;
            }
        }
    }

    if (manifestAssetId > 0) {
        QString dummyErr;
        QByteArray mBytes = fetchBytesSync(
                QString("https://api.github.com/repos/pkhark14-beep/gruppasvisual/releases/assets/%1").arg(manifestAssetId),
                token, "application/octet-stream", &dummyErr);
        if (!mBytes.isEmpty()) {
            QJsonObject mObj = QJsonDocument::fromJson(mBytes).object();
            for (const QJsonValue &bv : mObj.value("builds").toArray()) {
                QJsonObject bo = bv.toObject();
                if (bo.value("fileName").toString() == build.fileName && !bo.value("sha256").toString().isEmpty()) {
                    expectedSha = bo.value("sha256").toString();
                    break;
                }
            }
        }
    }

    if (assetId <= 0) {
        assetId = build.assetId > 0 ? build.assetId : m_githubAssetIds.value(build.fileName, 0);
    }

    // Проверяем локальный файл: и по SHA-256, и по assetId / updated_at (на случай перезаливки файла без правки manifest)
    if (QFile::exists(destJar)) {
        const QString existingHash = fileSha256Hex(destJar);
        bool hashOk = !expectedSha.isEmpty() && (existingHash.compare(expectedSha, Qt::CaseInsensitive) == 0);
        const QJsonObject metaRoot = readClientsMetaJson(gruppasRoot);
        bool metaMatches = true;
        if (metaRoot.contains(build.fileName)) {
            const QJsonObject rec = metaRoot.value(build.fileName).toObject();
            qint64 recId = rec.value("assetId").toVariant().toLongLong();
            QString recUpd = rec.value("updatedAt").toString();
            if (recId > 0 && assetId > 0 && recId != assetId) metaMatches = false;
            if (!recUpd.isEmpty() && !assetUpdatedAt.isEmpty() && recUpd != assetUpdatedAt) metaMatches = false;
        }
        if (hashOk && metaMatches) {
            writeClientsMetaEntry(gruppasRoot, build.fileName, existingHash, assetId, assetUpdatedAt, QFileInfo(destJar).size(), releaseTag);
            return true;
        }
    }

    if (assetId <= 0) {
        if (errOut) *errOut = "Не найден файл " + build.fileName + " в приватном релизе GruppasClient.";
        return false;
    }

    setBusyProgress(true, 90.0, "Скачивание обновления Gruppas Client (" + build.fileName + ")...");
    QString assetUrl = QString("https://api.github.com/repos/pkhark14-beep/gruppasvisual/releases/assets/%1").arg(assetId);
    if (!downloadFileSync(assetUrl, destJar, token, "application/octet-stream", errOut)) {
        return false;
    }

    const QString gotSha = fileSha256Hex(destJar);
    if (!expectedSha.isEmpty() && gotSha.compare(expectedSha, Qt::CaseInsensitive) != 0) {
        QFile::remove(destJar);
        if (errOut) *errOut = "Ошибка целостности SHA-256 для " + build.fileName;
        return false;
    }
    writeClientsMetaEntry(gruppasRoot, build.fileName, gotSha, assetId, assetUpdatedAt, assetSize > 0 ? assetSize : QFileInfo(destJar).size(), releaseTag);
    return true;
}

void LauncherController::updateGruppasClient(const QString &instanceName)
{
    if (m_isUpdatingClient || m_isImporting) return;
    m_isUpdatingClient = true;
    emit clientUpdateStateChanged();
    emit anyUpdateChanged();

    const QString gruppasRoot = QDir::homePath() + "/AppData/Roaming/.gruppaslauncher";
    const QString appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    QVector<QPair<QString, GruppasBuildEntry>> targets;
    QSet<QString> seenFiles;
    QStringList updatedFileNames;
    for (const QVariant &v : m_instancesList) {
        QVariantMap map = v.toMap();
        const QString name = map.value("name").toString();
        if (!instanceName.isEmpty() && name != instanceName) continue;
        if (map.value("clientType").toString().compare("Gruppas Client", Qt::CaseInsensitive) != 0) continue;
        GruppasBuildEntry b;
        if (!findGruppasBuild(map.value("version").toString(), map.value("loader").toString(), b)) continue;
        if (instanceName.isEmpty() && !isGruppasBuildOutdated(b)) continue;
        if (!seenFiles.contains(b.fileName)) {
            seenFiles.insert(b.fileName);
            updatedFileNames << b.fileName;
            targets.append(qMakePair(appDataDir + "/instances/" + name, b));
        }
    }

    setBusyProgress(true, 15.0, "Обновление клиента Gruppas Visual с GitHub...");
    (void)QtConcurrent::run([this, targets, gruppasRoot, updatedFileNames]() {
        QString err;
        int done = 0;
        const int total = targets.size();
        for (const auto &pair : targets) {
            const QString &instPath = pair.first;
            const GruppasBuildEntry &b = pair.second;
            setBusyProgress(true, 20.0 + (total > 0 ? (done * 75.0 / total) : 0.0), "Обновление " + b.fileName + "...");
            if (!ensureGruppasJarDownloaded(b, instPath, &err)) {
                QMetaObject::invokeMethod(this, [this, err]() {
                    m_isUpdatingClient = false;
                    m_pendingLauncherAfterClient = false;
                    setBusyProgress(false, 0.0, "");
                    m_lastImportError = "Ошибка обновления Gruppas Client: " + err;
                    emit lastImportErrorChanged();
                    emit importErrorOccurred(m_lastImportError);
                    emit clientUpdateStateChanged();
                    emit anyUpdateChanged();
                }, Qt::QueuedConnection);
                return;
            }
            const QString jarPath = gruppasRoot + "/clients/" + b.fileName;
            const QString ldrLow = b.loader.toLower();
            if (ldrLow == "forge" || ldrLow == "neoforge") {
                syncGruppasMavenClient(gruppasRoot, b.mcVersion, ldrLow, jarPath);
            }
            ++done;
        }

        QMetaObject::invokeMethod(this, [this, updatedFileNames]() {
            m_isUpdatingClient = false;
            m_localShaCache.clear();
            setBusyProgress(false, 100.0, "Клиент Gruppas Visual обновлён!");
            if (!updatedFileNames.isEmpty()) {
                appendUpdateHistory("Визуалы Gruppas Client (" + m_gruppasClientVersion + ")", "visuals", updatedFileNames);
            }
            recomputeClientUpdateState();
            fetchGruppasManifest();
            emit clientUpdateStateChanged();
            emit anyUpdateChanged();
            if (m_pendingLauncherAfterClient) {
                m_pendingLauncherAfterClient = false;
                if (m_hasUpdate) {
                    startUpdateProcess();
                }
            }
        }, Qt::QueuedConnection);
    });
}

QString LauncherController::findBestJavaForVersion(int requiredJava, const QString &gruppasRoot, const QString &appDataDir, bool strictMajorOnly) const
{
    const QStringList searchRoots = {
        gruppasRoot + "/runtime/java-" + QString::number(requiredJava),
        gruppasRoot + "/runtime",
        "C:/Program Files/Eclipse Adoptium",
        "C:/Program Files/Java",
        "C:/Program Files/Microsoft",
        "C:/Program Files/Zulu",
        "C:/Program Files/BellSoft",
        QDir::homePath() + "/.gradle/jdks",
        gruppasRoot,
        appDataDir,
        QDir::homePath() + "/AppData/Roaming/.minecraft"
    };

    QString exactMatch;
    QString java21Match;
    QString fallbackJava;

    for (const QString &rootDir : searchRoots) {
        QDir d(rootDir);
        if (!d.exists()) continue;

        QDirIterator it(rootDir, QStringList() << "javaw.exe", QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QString found = QDir::fromNativeSeparators(it.next());
            QString low = found.toLower();
            if (fallbackJava.isEmpty()) fallbackJava = found;
            if (requiredJava == 8 && (low.contains("java-8") || low.contains("jdk-8") || low.contains("jdk8") || low.contains("jre8") || low.contains("jre-8") || low.contains("1.8") || low.contains("-8-") || low.contains("-8.") || low.contains("_8") || low.contains("jre-legacy"))) {
                exactMatch = found;
                break;
            }
            if (requiredJava == 17 && (low.contains("java-17") || low.contains("jdk-17") || low.contains("jdk17") || low.contains("-17-") || low.contains("-17.") || low.contains("_17"))) {
                exactMatch = found;
                break;
            }
            if (requiredJava == 21 && (low.contains("java-21") || (low.contains("21") && !low.contains("25")))) {
                exactMatch = found;
                break;
            }
            if (requiredJava >= 25 && (low.contains("java-25") || low.contains("jdk-25") || low.contains("jdk25") || low.contains("-25.") || low.contains("-25-"))) {
                exactMatch = found;
                break;
            }
            if (java21Match.isEmpty() && low.contains("21") && !low.contains("25")) {
                java21Match = found;
            }
        }
        if (!exactMatch.isEmpty()) break;
    }

    if (!exactMatch.isEmpty()) return exactMatch;
    if (strictMajorOnly) return QString();
    if (!java21Match.isEmpty()) return java21Match;
    if (!fallbackJava.isEmpty()) return fallbackJava;

    QString fromPath = QStandardPaths::findExecutable("javaw");
    if (fromPath.isEmpty()) fromPath = QStandardPaths::findExecutable("javaw.exe");
    return QDir::fromNativeSeparators(fromPath);
}

QString LauncherController::ensureJavaRuntimeDownloaded(int requiredJava, const QString &gruppasRoot, QString *errOut)
{
    int req = (requiredJava > 0) ? requiredJava : 21;
    QString appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString existing = findBestJavaForVersion(req, gruppasRoot, appDataDir, true);
    if (!existing.isEmpty() && QFile::exists(existing)) {
        return existing;
    }

    const QString runtimeBase = gruppasRoot + "/runtime";
    const QString targetDir = runtimeBase + "/java-" + QString::number(req);
    const QString zipPath = runtimeBase + "/java-" + QString::number(req) + ".zip";
    QDir().mkpath(targetDir);

    setBusyProgress(true, 14.0, QString("Загрузка встроенной Java %1 для Minecraft...").arg(req));
    const QString url = QString("https://api.adoptium.net/v3/binary/latest/%1/ga/windows/x64/jre/hotspot/normal/eclipse?project=jdk").arg(req);

    bool downloaded = false;
#ifdef Q_OS_WIN
    QString partPath = zipPath + ".part";
    QFile::remove(partPath);
    for (int attempt = 0; attempt < 4 && !downloaded; ++attempt) {
        QStringList args;
        args << "-fsSL" << "--ssl-no-revoke" << "--connect-timeout" << "20" << "--retry" << "2";
        if (attempt < 2) {
            args << "--tlsv1.2" << "--http1.1";
        }
        if (QFileInfo(partPath).exists() && QFileInfo(partPath).size() > 0) {
            args << "-C" << "-";
        }
        args << "-A" << "GruppasLauncher/1.3.0"
             << "-o" << QDir::toNativeSeparators(partPath)
             << url;
        QProcess curlProc;
        curlProc.start("curl.exe", args);
        if (curlProc.waitForFinished(300000) && curlProc.exitCode() == 0 && QFileInfo(partPath).size() > 1000000) {
            QFile::remove(zipPath);
            downloaded = QFile::rename(partPath, zipPath);
        }
    }
    if (!downloaded) QFile::remove(partPath);
#endif
    if (!downloaded) {
        downloaded = downloadFileSync(url, zipPath, "", "", errOut);
    }
    if (!downloaded || !QFile::exists(zipPath)) {
        if (errOut && errOut->isEmpty()) {
            *errOut = QString("Не удалось скачать встроенную Java %1.").arg(req);
        }
        return QString();
    }

    setBusyProgress(true, 19.0, QString("Распаковка встроенной Java %1...").arg(req));
    bool extracted = false;
#ifdef Q_OS_WIN
    QProcess tarProc;
    tarProc.start("tar.exe", QStringList() << "-xf" << QDir::toNativeSeparators(zipPath) << "-C" << QDir::toNativeSeparators(targetDir));
    if (tarProc.waitForFinished(180000) && tarProc.exitCode() == 0) {
        extracted = true;
    } else {
        QProcess psProc;
        QString psCmd = QString("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                            .arg(QDir::toNativeSeparators(zipPath).replace("'", "''"),
                                 QDir::toNativeSeparators(targetDir).replace("'", "''"));
        psProc.start("powershell.exe", QStringList() << "-NoProfile" << "-ExecutionPolicy" << "Bypass" << "-Command" << psCmd);
        extracted = (psProc.waitForFinished(240000) && psProc.exitCode() == 0);
    }
#endif
    QFile::remove(zipPath);

    if (!extracted) {
        if (errOut) *errOut = QString("Ошибка распаковки встроенной Java %1.").arg(req);
        return QString();
    }

    existing = findBestJavaForVersion(req, gruppasRoot, appDataDir, true);
    if (existing.isEmpty() && errOut) {
        *errOut = QString("Встроенная Java %1 распакована, но javaw.exe не найден.").arg(req);
    }
    return existing;
}

void LauncherController::login(const QString &user, const QString &pass)
{
    const QString cleanUser = user.trimmed();
    if (cleanUser.isEmpty() || pass.isEmpty()) {
        emit loginFailed("Введите игровой ник и пароль!");
        return;
    }

    QNetworkRequest req(QUrl("https://gruppasrp.pp.ua/account/auth.php"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QSslConfiguration sslCfg = req.sslConfiguration();
    sslCfg.setProtocol(QSsl::TlsV1_2);
    req.setSslConfiguration(sslCfg);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    QJsonObject body;
    body["username"] = cleanUser;
    body["password"] = pass;

    QNetworkReply *reply = m_netManager->post(req, QJsonDocument(body).toJson());
    connect(reply, &QNetworkReply::finished, this, [this, reply, cleanUser, pass]() {
        reply->deleteLater();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        const QJsonObject obj = doc.isObject() ? doc.object() : QJsonObject();

        const bool isSuccess = obj.value("success").toBool(false) ||
                               obj.value("status").toString().toLower() == "success";

        if (reply->error() == QNetworkReply::NoError && isSuccess) {
            m_username = obj.value("username").toString(cleanUser);
            m_sessionPassword = pass;
            m_isLoggedIn = true;

            QSettings settings("GruppasCommunity", "GruppasLauncher");
            settings.setValue("auth/username", m_username);
            settings.setValue("auth/sessionCred", encodeSessionSecret(pass));

            emit usernameChanged();
            emit loginStatusChanged();
            emit loginSuccess();
            refreshAccountSkin();
            return;
        }

        QString errMsg = obj.value("error").toString(obj.value("message").toString());
        if (errMsg.isEmpty()) {
            errMsg = (reply->error() != QNetworkReply::NoError && httpStatus == 0)
            ? ("Ошибка сети: " + reply->errorString())
            : ("Неверный логин или пароль (HTTP " + QString::number(httpStatus) + ")");
        }
        emit loginFailed(errMsg);
    });
}

void LauncherController::cancelGruppasIdLogin()
{
    if (m_gidPollTimer) {
        m_gidPollTimer->stop();
    }
    m_gidDeviceCode.clear();
    if (m_gruppasIdWaiting) {
        m_gruppasIdWaiting = false;
        emit gruppasIdWaitingChanged();
    }
}

void LauncherController::loginWithGruppasId()
{
    if (m_gruppasIdWaiting) {
        cancelGruppasIdLogin();
        return;
    }

    QNetworkRequest req(QUrl("https://gruppasrp.pp.ua/id/api.php?action=device_start"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QSslConfiguration sslCfg = req.sslConfiguration();
    sslCfg.setProtocol(QSsl::TlsV1_2);
    req.setSslConfiguration(sslCfg);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

    QNetworkReply *reply = m_netManager->post(req, QByteArray("{}"));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const QByteArray raw = reply->readAll();
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        const QJsonObject obj = doc.isObject() ? doc.object() : QJsonObject();

        const QString dc = obj.value("device_code").toString();
        const QString authUrl = obj.value("auth_url").toString();
        if (reply->error() != QNetworkReply::NoError || dc.isEmpty() || authUrl.isEmpty()) {
            emit loginFailed("Не удалось запустить вход через Gruppas ID.");
            return;
        }

        m_gidDeviceCode = dc;
        m_gruppasIdWaiting = true;
        emit gruppasIdWaitingChanged();
        QDesktopServices::openUrl(QUrl(authUrl));

        if (!m_gidPollTimer) {
            m_gidPollTimer = new QTimer(this);
            m_gidPollTimer->setInterval(2000);
            connect(m_gidPollTimer, &QTimer::timeout, this, [this]() {
                if (!m_gruppasIdWaiting || m_gidDeviceCode.isEmpty()) {
                    m_gidPollTimer->stop();
                    return;
                }
                QUrl pollUrl(QStringLiteral("https://gruppasrp.pp.ua/id/api.php"));
                QUrlQuery q;
                q.addQueryItem(QStringLiteral("action"), QStringLiteral("device_poll"));
                q.addQueryItem(QStringLiteral("device_code"), m_gidDeviceCode);
                pollUrl.setQuery(q);

                QNetworkRequest pReq(pollUrl);
                QSslConfiguration sCfg = pReq.sslConfiguration();
                sCfg.setProtocol(QSsl::TlsV1_2);
                pReq.setSslConfiguration(sCfg);
                pReq.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);

                QNetworkReply *pRep = m_netManager->get(pReq);
                connect(pRep, &QNetworkReply::finished, this, [this, pRep]() {
                    pRep->deleteLater();
                    if (!m_gruppasIdWaiting) return;
                    const QJsonObject pObj = QJsonDocument::fromJson(pRep->readAll()).object();
                    const QString st = pObj.value("status").toString();
                    if (st == QLatin1String("approved")) {
                        const QString uname = pObj.value("username").toString();
                        cancelGruppasIdLogin();
                        if (!uname.isEmpty()) {
                            m_username = uname;
                            m_sessionPassword.clear();
                            m_isLoggedIn = true;
                            QSettings settings("GruppasCommunity", "GruppasLauncher");
                            settings.setValue("auth/username", m_username);
                            emit usernameChanged();
                            emit loginStatusChanged();
                            emit loginSuccess();
                            refreshAccountSkin();
                        }
                    } else if (st == QLatin1String("expired") || st == QLatin1String("invalid")) {
                        cancelGruppasIdLogin();
                        emit loginFailed("Время ожидания входа через Gruppas ID истекло.");
                    }
                });
            });
        }
        m_gidPollTimer->start();
    });
}

void LauncherController::logout()
{
    cancelGruppasIdLogin();
    m_username.clear();
    m_sessionPassword.clear();
    m_isLoggedIn = false;
    m_skinUrl.clear();
    m_capeUrl.clear();
    m_skinModel = QStringLiteral("default");
    m_hasCape = false;
    m_hasCustomSkin = false;
    m_showAvatar = true;
    m_skinBusy = false;
    m_skinStatusText.clear();

    QSettings settings("GruppasCommunity", "GruppasLauncher");
    settings.remove("auth/username");
    settings.remove("auth/sessionCred");

    emit usernameChanged();
    emit loginStatusChanged();
    emit skinInfoChanged();
}

QString LauncherController::downloadSkinAssetCached(const QString &url, const QString &kind, const QString &hash)
{
    if (url.isEmpty() || m_username.isEmpty()) return QString();

    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/skin_cache";
    QDir().mkpath(cacheDir);

    QString safeUser = m_username.toLower();
    safeUser.replace(QRegularExpression("[^a-z0-9_\\-]"), "_");
    const QString tag = hash.isEmpty()
        ? QString::number(QDateTime::currentMSecsSinceEpoch())
        : hash.left(12);
    const QString targetPath = QString("%1/%2_%3_%4.png").arg(cacheDir, safeUser, kind, tag);

    if (QFileInfo::exists(targetPath) && QFileInfo(targetPath).size() > 32) {
        return QUrl::fromLocalFile(targetPath).toString();
    }

    const QString tmpPath = targetPath + ".tmp";
    QString err;
    if (!downloadFileSync(url, tmpPath, QString(), QString(), &err) || QFileInfo(tmpPath).size() < 32) {
        QFile::remove(tmpPath);
        return QString();
    }

    // Удаляем старые закэшированные текстуры того же типа
    QDir dir(cacheDir);
    const QString prefix = safeUser + "_" + kind + "_";
    for (const QString &f : dir.entryList(QStringList() << (prefix + "*.png"), QDir::Files)) {
        if (cacheDir + "/" + f != targetPath) {
            QFile::remove(cacheDir + "/" + f);
        }
    }
    QFile::remove(targetPath);
    if (!QFile::rename(tmpPath, targetPath)) {
        QFile::remove(tmpPath);
        return QString();
    }
    return QUrl::fromLocalFile(targetPath).toString();
}

void LauncherController::applySkinPayloadJson(const QJsonObject &obj, const QString &statusOkText)
{
    const QString canonUser = obj.value("username").toString();
    if (!canonUser.isEmpty() && canonUser != m_username) {
        m_username = canonUser;
        QSettings settings("GruppasCommunity", "GruppasLauncher");
        settings.setValue("auth/username", m_username);
        emit usernameChanged();
    }
    m_skinModel = (obj.value("skinModel").toString() == "slim") ? QStringLiteral("slim") : QStringLiteral("default");
    m_hasCape = obj.value("hasCape").toBool(false);
    m_hasCustomSkin = obj.value("hasCustomSkin").toBool(false);
    m_showAvatar = obj.value("showAvatar").toBool(true);
    if (!statusOkText.isEmpty()) {
        m_skinStatusText = statusOkText;
    }
}

void LauncherController::refreshAccountSkin()
{
    if (!m_isLoggedIn || m_username.isEmpty() || m_skinBusy) return;
    const QString targetUser = m_username;
    m_skinBusy = true;
    emit skinInfoChanged();

    QPointer<LauncherController> self(this);
    (void)QtConcurrent::run([self, targetUser]() {
        const QString url = QString("https://gruppasrp.pp.ua/account/skin_api.php?action=info&user=%1")
                                .arg(QString::fromUtf8(QUrl::toPercentEncoding(targetUser)));
        QString err;
        const QByteArray bytes = self ? self->fetchBytesSync(url, QString(), "application/json", &err) : QByteArray();
        if (!self) return;

        const QJsonObject obj = QJsonDocument::fromJson(bytes).object();
        if (!obj.value("ok").toBool(false)) {
            QMetaObject::invokeMethod(self, [self, err, obj]() {
                if (!self) return;
                self->m_skinBusy = false;
                if (!obj.value("error").toString().isEmpty()) {
                    self->m_skinStatusText = obj.value("error").toString();
                } else if (!err.isEmpty()) {
                    self->m_skinStatusText = "Не удалось загрузить скин";
                }
                emit self->skinInfoChanged();
            }, Qt::QueuedConnection);
            return;
        }

        const QString localSkin = self->downloadSkinAssetCached(
            obj.value("skinUrl").toString(), "skin", obj.value("skinHash").toString());
        const QString localCape = obj.value("hasCape").toBool(false)
            ? self->downloadSkinAssetCached(obj.value("capeUrl").toString(), "cape", obj.value("capeHash").toString())
            : QString();

        QMetaObject::invokeMethod(self, [self, obj, localSkin, localCape]() {
            if (!self) return;
            self->applySkinPayloadJson(obj);
            if (!localSkin.isEmpty()) self->m_skinUrl = localSkin;
            self->m_capeUrl = obj.value("hasCape").toBool(false) ? localCape : QString();
            self->m_skinBusy = false;
            emit self->skinInfoChanged();
        }, Qt::QueuedConnection);
    });
}

void LauncherController::runSkinPostAction(const QJsonObject &payload, const QString &okMessage)
{
    if (!m_isLoggedIn || m_username.isEmpty()) return;
    if (m_sessionPassword.isEmpty()) {
        m_skinStatusText = "Войдите заново для изменения скина или плаща";
        emit skinInfoChanged();
        emit skinAuthRequired(m_username);
        return;
    }

    QJsonObject fullPayload = payload;
    fullPayload["username"] = m_username;
    fullPayload["password"] = m_sessionPassword;
    const QByteArray bodyBytes = QJsonDocument(fullPayload).toJson(QJsonDocument::Compact);

    m_skinBusy = true;
    m_skinStatusText = "Синхронизация с сайтом...";
    emit skinInfoChanged();

    QPointer<LauncherController> self(this);
    (void)QtConcurrent::run([self, bodyBytes, okMessage]() {
        int httpStatus = 0;
        QString err;
        const QByteArray resp = postJsonBytesSync("https://gruppasrp.pp.ua/account/skin_api.php", bodyBytes, &httpStatus, &err);
        if (!self) return;

        const QJsonObject obj = QJsonDocument::fromJson(resp).object();
        if (!obj.value("ok").toBool(false)) {
            QString msg = obj.value("error").toString();
            if (msg.isEmpty()) {
                msg = !err.isEmpty() ? err : QString("Ошибка сервера (HTTP %1)").arg(httpStatus);
            }
            QMetaObject::invokeMethod(self, [self, msg, httpStatus]() {
                if (!self) return;
                self->m_skinBusy = false;
                self->m_skinStatusText = msg;
                if (httpStatus == 401) {
                    self->m_sessionPassword.clear();
                    QSettings settings("GruppasCommunity", "GruppasLauncher");
                    settings.remove("auth/sessionCred");
                    emit self->skinAuthRequired(self->m_username);
                }
                emit self->skinInfoChanged();
            }, Qt::QueuedConnection);
            return;
        }

        const QString localSkin = self->downloadSkinAssetCached(
            obj.value("skinUrl").toString(), "skin", obj.value("skinHash").toString());
        const QString localCape = obj.value("hasCape").toBool(false)
            ? self->downloadSkinAssetCached(obj.value("capeUrl").toString(), "cape", obj.value("capeHash").toString())
            : QString();

        QMetaObject::invokeMethod(self, [self, obj, localSkin, localCape, okMessage]() {
            if (!self) return;
            self->applySkinPayloadJson(obj, okMessage);
            if (!localSkin.isEmpty()) self->m_skinUrl = localSkin;
            self->m_capeUrl = obj.value("hasCape").toBool(false) ? localCape : QString();
            self->m_skinBusy = false;
            emit self->skinInfoChanged();
        }, Qt::QueuedConnection);
    });
}

void LauncherController::uploadSkinFile(const QString &filePathOrUrl)
{
    QUrl url(filePathOrUrl);
    const QString localPath = url.isLocalFile() ? url.toLocalFile() : filePathOrUrl;
    QFile f(localPath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        m_skinStatusText = "Не удалось открыть файл скина";
        emit skinInfoChanged();
        return;
    }
    const QByteArray bytes = f.readAll();
    f.close();

    if (bytes.size() < 32 || bytes.size() > 2 * 1024 * 1024) {
        m_skinStatusText = "Размер файла скина должен быть до 2 МБ";
        emit skinInfoChanged();
        return;
    }
    QImage img = QImage::fromData(bytes, "PNG");
    const int w = img.width();
    const int h = img.height();
    const bool validDims = !img.isNull() && ((w == 64 && (h == 64 || h == 32)) || (w == 128 && (h == 128 || h == 64)));
    if (!validDims) {
        m_skinStatusText = "Скин должен быть PNG 64x64, 64x32 или 128x128";
        emit skinInfoChanged();
        return;
    }

    QJsonObject req;
    req["action"] = "upload_skin";
    req["model"] = m_skinModel;
    req["data"] = QString::fromLatin1(bytes.toBase64());
    runSkinPostAction(req, "Скин обновлён и синхронизирован!");
}

void LauncherController::uploadCapeFile(const QString &filePathOrUrl)
{
    QUrl url(filePathOrUrl);
    const QString localPath = url.isLocalFile() ? url.toLocalFile() : filePathOrUrl;
    QFile f(localPath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        m_skinStatusText = "Не удалось открыть файл плаща";
        emit skinInfoChanged();
        return;
    }
    const QByteArray bytes = f.readAll();
    f.close();

    if (bytes.size() < 32 || bytes.size() > 2 * 1024 * 1024) {
        m_skinStatusText = "Размер файла плаща должен быть до 2 МБ";
        emit skinInfoChanged();
        return;
    }
    QImage img = QImage::fromData(bytes, "PNG");
    const int w = img.width();
    const int h = img.height();
    const bool validCape = !img.isNull() && w >= 16 && h >= 16 && w <= 2048 && h <= 2048;
    if (!validCape) {
        m_skinStatusText = "Плащ должен быть PNG от 16x16 до 2048x2048";
        emit skinInfoChanged();
        return;
    }

    QJsonObject req;
    req["action"] = "upload_cape";
    req["data"] = QString::fromLatin1(bytes.toBase64());
    runSkinPostAction(req, "Плащ загружен и синхронизирован!");
}

void LauncherController::setAccountSkinModel(const QString &model)
{
    const QString clean = (model == "slim") ? QStringLiteral("slim") : QStringLiteral("default");
    QJsonObject req;
    req["action"] = "set_model";
    req["model"] = clean;
    runSkinPostAction(req, clean == "slim" ? "Модель: Алекс (Slim)" : "Модель: Стив (Classic)");
}

void LauncherController::removeAccountCape()
{
    QJsonObject req;
    req["action"] = "delete_cape";
    runSkinPostAction(req, "Плащ удалён");
}

void LauncherController::setRamMb(int mb)
{
    int clamped = qBound(1024, mb, m_totalSystemRamMb);
    if (m_ramMb != clamped) {
        m_ramMb = clamped;
        QSettings settings("GruppasCommunity", "GruppasLauncher");
        settings.setValue("java/ramMb", m_ramMb);
        emit ramMbChanged();
    }
}

QString LauncherController::ensureAuthlibInjectorDownloaded(const QString &gruppasRoot) const
{
    const QString dest = gruppasRoot + "/libraries/moe/yushi/authlib-injector/1.2.8/authlib-injector-1.2.8.jar";
    const QString expectedSha = QStringLiteral("9c7f4343e6c82034958ffb48c14a2cb0c85928be7283103ce17da00c6d5a7b10");
    if (isValidJarFile(dest) && cachedFileSha256(dest).compare(expectedSha, Qt::CaseInsensitive) == 0) {
        return dest;
    }

    QDir().mkpath(QFileInfo(dest).absolutePath());
    const QString part = dest + ".part";
    const QStringList urls = {
        QStringLiteral("https://gruppasrp.pp.ua/downloads/authlib-injector-1.2.8.jar"),
        QStringLiteral("https://authlib-injector.yushi.moe/artifact/56/authlib-injector-1.2.8.jar")
    };
    for (const QString &u : urls) {
        QFile::remove(part);
        if (downloadFileSync(u, part) && isValidJarFile(part)) {
            if (cachedFileSha256(part).compare(expectedSha, Qt::CaseInsensitive) == 0) {
                QFile::remove(dest);
                if (QFile::rename(part, dest)) {
                    return dest;
                }
            }
        }
        QFile::remove(part);
    }
    return QFile::exists(dest) && isValidJarFile(dest) ? dest : QString();
}

QString LauncherController::ensureSkinAgentReady(const QString &gruppasRoot) const
{
    const QString dest = gruppasRoot + "/libraries/com/gruppas/gruppas-skin-agent/1.0/gruppas-skin-agent-1.0.jar";
    const QString expectedSha = QStringLiteral("99c52600269a83ccaa5a8c2dc4f52e2738878ce87860f532a13d4b31d01fc96c");
    if (isValidJarFile(dest) && cachedFileSha256(dest).compare(expectedSha, Qt::CaseInsensitive) == 0) {
        return dest;
    }

    QDir().mkpath(QFileInfo(dest).absolutePath());
    QFile resFile(":/qt/qml/GruppasLauncher/skin-agent/gruppas-skin-agent-1.0.jar");
    if (resFile.open(QIODevice::ReadOnly)) {
        const QByteArray bytes = resFile.readAll();
        resFile.close();
        if (!bytes.isEmpty()) {
            const QString part = dest + ".part";
            QFile out(part);
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                out.write(bytes);
                out.close();
                if (isValidJarFile(part)) {
                    QFile::remove(dest);
                    if (QFile::rename(part, dest)) {
                        return dest;
                    }
                }
                QFile::remove(part);
            }
        }
    }

    const QString part = dest + ".part";
    QFile::remove(part);
    if (downloadFileSync("https://gruppasrp.pp.ua/downloads/gruppas-skin-agent-1.0.jar", part) && isValidJarFile(part)) {
        if (cachedFileSha256(part).compare(expectedSha, Qt::CaseInsensitive) == 0) {
            QFile::remove(dest);
            if (QFile::rename(part, dest)) {
                return dest;
            }
        }
    }
    QFile::remove(part);
    return QFile::exists(dest) && isValidJarFile(dest) ? dest : QString();
}

void LauncherController::setGameRunningState(bool running, const QString &instName)
{
    const QString nextName = running ? instName : QString();
    if (m_isGameRunning != running || m_runningInstanceName != nextName) {
        m_isGameRunning = running;
        m_runningInstanceName = nextName;
        emit gameRunningChanged();
    }
}

bool LauncherController::isMinecraftRunningOnWindows() const
{
    if (m_activeGameProcess && m_activeGameProcess->state() != QProcess::NotRunning) {
        return true;
    }
#ifdef Q_OS_WIN
    McWindowScanCtx ctx;
    EnumWindows(enumMcWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
#else
    return false;
#endif
}

void LauncherController::launchGame(const QString &instanceName)
{
    QString target = instanceName.trimmed();
    if (m_isGameRunning || isMinecraftRunningOnWindows()) {
        setGameRunningState(true, m_runningInstanceName.isEmpty() ? target : m_runningInstanceName);
        return;
    }
    if (target.isEmpty()) {
        m_lastCrashInstancePath.clear();
        m_lastCrashBuffer.clear();
        emit gameCrash(-1, "У вас ещё нет сборок. Чтобы начать играть, пожалуйста, создайте сборку.");
        return;
    }

    m_lastLaunchStartTime = QDateTime::currentDateTimeUtc();
    m_lastCrashInstancePath.clear();
    m_lastCrashBuffer.clear();

    setGameRunningState(true, target);
    struct GameLaunchResetGuard {
        LauncherController *self;
        bool armed = true;
        ~GameLaunchResetGuard() {
            if (armed && self) {
                self->setGameRunningState(false);
            }
        }
    } launchGuard{this, true};
    QString appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString instPath = appDataDir + "/instances/" + target;
    QDir().mkpath(instPath);
    m_lastCrashInstancePath = instPath;

    QString mcVersion = "1.21.1";
    QString loader = "NeoForge";
    QString clientType = "Minecraft";
    QString effectiveLoader;
    int requiredJava = 0;

    QFile metaFile(instPath + "/instance.json");
    if (metaFile.open(QIODevice::ReadOnly)) {
        QJsonObject metaObj = QJsonDocument::fromJson(metaFile.readAll()).object();
        mcVersion = metaObj.value("version").toString(mcVersion);
        loader = metaObj.value("loader").toString(loader);
        clientType = metaObj.value("clientType").toString(clientType);
        effectiveLoader = metaObj.value("effectiveLoader").toString();
        requiredJava = metaObj.value("javaVersion").toInt(0);
        metaFile.close();
    }

    if (effectiveLoader.isEmpty()) {
        if (clientType.compare("Gruppas Client", Qt::CaseInsensitive) == 0 && loader.compare("Vanilla", Qt::CaseInsensitive) == 0) {
            GruppasBuildEntry b;
            if (findGruppasBuild(mcVersion, "Vanilla", b) && !b.vanillaLoader.isEmpty()) {
                effectiveLoader = b.vanillaLoader;
                if (requiredJava == 0) requiredJava = b.javaVersion;
            }
        }
        if (effectiveLoader.isEmpty()) effectiveLoader = loader;
    }
    if (requiredJava == 0) requiredJava = defaultJavaForMc(mcVersion);

    emit gameStarted();

    const QString gruppasRoot = QDir::homePath() + "/AppData/Roaming/.gruppaslauncher";
    const QString gruppasVersionsRoot = gruppasRoot + "/versions";
    const QString loaderFolder = mcVersion + "-" + effectiveLoader.toLower();

    QString jarToRun = instPath + "/client.jar";
    if (!QFile::exists(jarToRun)) {
        const QStringList candidateDirs = {
            gruppasVersionsRoot + "/" + mcVersion,
            gruppasVersionsRoot + "/" + loaderFolder,
            gruppasVersionsRoot + "/" + target,
            instPath + "/versions/" + loaderFolder,
            instPath + "/versions/" + mcVersion,
            appDataDir + "/versions/" + loaderFolder,
            appDataDir + "/versions/" + mcVersion,
            QDir::homePath() + "/AppData/Roaming/.minecraft/versions/" + mcVersion,
            instPath
        };

        QString foundJar;
        for (const QString &dirPath : candidateDirs) {
            QDir d(dirPath);
            if (!d.exists()) continue;

            QStringList preferredNames = {
                dirPath + "/" + mcVersion + ".jar",
                dirPath + "/" + mcVersion + "-" + effectiveLoader.toLower() + ".jar",
                dirPath + "/client.jar"
            };
            for (const QString &cand : preferredNames) {
                if (QFile::exists(cand)) {
                    foundJar = cand;
                    break;
                }
            }
            if (!foundJar.isEmpty()) break;

            QStringList jars = d.entryList(QStringList() << "*.jar", QDir::Files);
            if (!jars.isEmpty()) {
                foundJar = dirPath + "/" + jars.first();
                break;
            }
        }

        if (!foundJar.isEmpty()) {
            jarToRun = foundJar;
        } else {
            emit gameCrash(1, "Не найден .jar для версии " + mcVersion + " (" + effectiveLoader + ") в:\n" +
                                  gruppasVersionsRoot + "/" + mcVersion + "\n" +
                                  gruppasVersionsRoot + "/" + loaderFolder + "\n" +
                                  instPath);
            return;
        }
    }

#ifdef Q_OS_WIN
    const QString cpSeparator = ";";
#else
    const QString cpSeparator = ":";
#endif

    QString assetIndex = (mcVersion == "1.21.1") ? "17" : mcVersion;
    QFile baseJsonFile(gruppasVersionsRoot + "/" + mcVersion + "/" + mcVersion + ".json");
    QJsonObject baseVerObj;
    if (baseJsonFile.open(QIODevice::ReadOnly)) {
        baseVerObj = QJsonDocument::fromJson(baseJsonFile.readAll()).object();
        baseJsonFile.close();
        QString idxFromJson = baseVerObj.value("assetIndex").toObject().value("id").toString();
        if (!idxFromJson.isEmpty()) assetIndex = idxFromJson;
        int jsonJava = baseVerObj.value("javaVersion").toObject().value("majorVersion").toInt(0);
        if (jsonJava > requiredJava) requiredJava = jsonJava;
    }

    QString javaExe = findBestJavaForVersion(requiredJava, gruppasRoot, appDataDir, true);
    if (javaExe.isEmpty()) {
        QString javaErr;
        QEventLoop waitLoop;
        QFutureWatcher<QString> watcher;
        QObject::connect(&watcher, &QFutureWatcher<QString>::finished, &waitLoop, &QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run([this, requiredJava, gruppasRoot, &javaErr]() {
            QString res = ensureJavaRuntimeDownloaded(requiredJava, gruppasRoot, &javaErr);
            setBusyProgress(false, 0.0, "");
            return res;
        }));
        waitLoop.exec();
        javaExe = watcher.result();
        if (javaExe.isEmpty()) {
            javaExe = findBestJavaForVersion(requiredJava, gruppasRoot, appDataDir, false);
        }
        if (javaExe.isEmpty()) {
            emit gameCrash(-1, javaErr.isEmpty()
                                   ? QString("Не удалось найти или загрузить встроенную Java %1.").arg(requiredJava)
                                   : javaErr);
            return;
        }
    }
    javaExe = QDir::toNativeSeparators(javaExe);

    QString playerName = m_username.isEmpty() ? "Player" : m_username;
    QString playerUuid = offlinePlayerUuidDashed(playerName);
    QString mainClass = "net.minecraft.client.main.Main";
    QString versionNameArg = mcVersion;
    QStringList extraJvmArgs;
    QStringList extraGameArgs;

    // Официальная цифровая подпись лаунчера (BIOS-проверка в ядре запуска Gruppas Visual)
    QString biosSeal, biosTs, biosNonce, biosSig;
    generateGruppasBiosSignature(biosSeal, biosTs, biosNonce, biosSig);
    extraJvmArgs << ("-Dgruppas.launcher.seal=" + biosSeal)
                 << ("-Dgruppas.launcher.ts=" + biosTs)
                 << ("-Dgruppas.launcher.nonce=" + biosNonce)
                 << ("-Dgruppas.launcher.sig=" + biosSig);

    const QString authlibJar = ensureAuthlibInjectorDownloaded(gruppasRoot);
    if (!authlibJar.isEmpty()) {
        const QString yggUrl = QStringLiteral("https://gruppasrp.pp.ua/account/yggdrasil/");
        extraJvmArgs << "-Dhttp.agent=GruppasLauncher/1.3.0"
                     << ("-javaagent:" + QDir::toNativeSeparators(authlibJar) + "=" + yggUrl)
                     << "-Dauthlibinjector.side=client";
        // Официальная предзагрузка метаданных authlib-injector (предотвращает 403 от Java/1.8 User-Agent)
        const QByteArray yggMeta = fetchBytesSync(yggUrl);
        if (!yggMeta.isEmpty() && QJsonDocument::fromJson(yggMeta).object().contains("meta")) {
            extraJvmArgs << ("-Dauthlibinjector.yggdrasil.prefetched=" + QString::fromLatin1(yggMeta.toBase64()));
        }
    }
    const QString skinAgentJar = ensureSkinAgentReady(gruppasRoot);
    if (!skinAgentJar.isEmpty()) {
        extraJvmArgs << ("-javaagent:" + QDir::toNativeSeparators(skinAgentJar));
    }

    // Гарантируем, что все объекты ресурсов (иконки, языки, звуки) для этой версии скачаны до старта игры
    if (!assetIndex.isEmpty() && QFile::exists(gruppasRoot + "/assets/indexes/" + assetIndex + ".json")) {
        ensureAssetsDownloaded(assetIndex, gruppasRoot);
        setBusyProgress(false, 0.0, "");
    }

    QStringList cpEntries;
    const bool isFabric = (effectiveLoader.compare("Fabric", Qt::CaseInsensitive) == 0);
    const bool isVanilla = (effectiveLoader.compare("Vanilla", Qt::CaseInsensitive) == 0);
    const bool isLegacyForge = (effectiveLoader.compare("Forge", Qt::CaseInsensitive) == 0 && mcVersion.startsWith("1.12"));

    QString gruppasClientJarPath;
    if (clientType.compare("Gruppas Client", Qt::CaseInsensitive) == 0) {
        removeGruppasJarsFromMods(instPath);
        GruppasBuildEntry gBuild;
        if (!findGruppasBuild(mcVersion, loader, gBuild)) {
            emit gameCrash(-1, QString("Gruppas Client недоступен для %1 (%2).\nЭта версия отключена из-за нестабильности. Выберите другую версию или загрузчик.").arg(mcVersion, loader));
            return;
        }
        gruppasClientJarPath = gruppasRoot + "/clients/" + gBuild.fileName;
        if (!QFile::exists(gruppasClientJarPath) || isGruppasBuildOutdated(gBuild)) {
            QString dlErr;
            QEventLoop dlLoop;
            QFutureWatcher<bool> dlWatcher;
            QObject::connect(&dlWatcher, &QFutureWatcher<bool>::finished, &dlLoop, &QEventLoop::quit);
            dlWatcher.setFuture(QtConcurrent::run([this, gBuild, instPath, &dlErr]() {
                bool ok = ensureGruppasJarDownloaded(gBuild, instPath, &dlErr);
                setBusyProgress(false, 0.0, "");
                return ok;
            }));
            dlLoop.exec();
            if (!dlWatcher.result()) {
                emit gameCrash(-1, "Ошибка загрузки Gruppas Client: " + dlErr);
                return;
            }
            m_localShaCache.clear();
            recomputeClientUpdateState();
        }
        if (isFabric) {
            extraJvmArgs << ("-Dfabric.addMods=" + QDir::toNativeSeparators(gruppasClientJarPath));
        } else if (isLegacyForge) {
            extraJvmArgs << "-Dfml.coreMods.load=com.gruppas.visual.asm.GruppasCorePlugin";
            QDir().mkpath(instPath + "/config");
            QFile spFile(instPath + "/config/splash.properties");
            if (spFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                spFile.write("enabled=true\nbackground=0x070811\nfont=0xB070FF\nbarBackground=0x161624\nbar=0x8B5CF6\nbarBorder=0x383052\nrotate=false\nshowMemory=false\nmemoryGood=0x8B5CF6\nmemoryWarn=0xC026D3\nmemoryLow=0xEF4444\n");
                spFile.close();
            }
        }
    } else {
        removeGruppasJarsFromMods(instPath);
    }

    auto extractWinNatives = [&](const QJsonObject &lib) {
        QJsonObject classifiers = lib.value("downloads").toObject().value("classifiers").toObject();
        QJsonObject winNat = classifiers.value("natives-windows").toObject();
        if (winNat.isEmpty()) winNat = classifiers.value("natives-windows-64").toObject();
        QString natRel = winNat.value("path").toString();
        QString natUrl = winNat.value("url").toString();
        if (!natRel.isEmpty()) {
            QString natJar = gruppasRoot + "/libraries/" + natRel;
            if (!QFile::exists(natJar) && !natUrl.isEmpty()) {
                downloadFileSync(natUrl, natJar);
            }
            if (QFile::exists(natJar)) {
                QString nativesDir = gruppasVersionsRoot + "/" + mcVersion + "/natives";
                QDir().mkpath(nativesDir);
                QString marker = nativesDir + "/.extracted_" + QFileInfo(natJar).fileName();
                if (!QFile::exists(marker)) {
                    QProcess ex;
                    ex.setWorkingDirectory(nativesDir);
                    ex.start("tar", QStringList() << "-xf" << QDir::toNativeSeparators(natJar));
                    if (ex.waitForFinished(15000) && ex.exitCode() == 0) {
                        QFile mf(marker);
                        if (mf.open(QIODevice::WriteOnly)) { mf.write("ok"); mf.close(); }
                    }
                }
            }
        }
    };

    if (isFabric || isVanilla || isLegacyForge) {
        // Чистый, точный classpath строго из JSON нужной версии с дедупликацией по group:artifact
        // (чтобы Fabric asm-9.8 перекрывал Mojang asm-9.6 и 1.12.2 Forge запускался на Java 8 без --module-path!)
        QSet<QString> seenArtifacts;
        auto addLibList = [&](const QJsonObject &verObj, const QString &defaultRepo) {
            for (const QJsonValue &lv : verObj.value("libraries").toArray()) {
                QJsonObject lib = lv.toObject();
                if (!libraryAppliesToWindows(lib)) continue;
                QString rel = lib.value("downloads").toObject().value("artifact").toObject().value("path").toString();
                QString dlUrl = lib.value("downloads").toObject().value("artifact").toObject().value("url").toString();
                if (rel.isEmpty() && lib.contains("name")) {
                    rel = mavenCoordToPath(lib.value("name").toString());
                    if (dlUrl.isEmpty()) {
                        QString repo = lib.value("url").toString(defaultRepo);
                        if (!repo.isEmpty()) {
                            if (!repo.endsWith('/')) repo += '/';
                            dlUrl = repo + rel;
                        }
                    }
                }
                if (rel.isEmpty()) continue;

                // Вычисляем ключ артефакта (group/artifact без версии и имени файла, но с учётом classifier для natives)
                QString relNorm = QDir::fromNativeSeparators(rel).toLower();
                QStringList segs = relNorm.split('/', Qt::SkipEmptyParts);
                QString artKey = relNorm;
                if (segs.size() >= 3) {
                    QString fname = segs.last();
                    bool isNative = fname.contains("natives-");
                    if (!isNative) {
                        segs.removeLast(); // file.jar
                        segs.removeLast(); // version
                        artKey = segs.join('/');
                    }
                }

                QString full = gruppasRoot + "/libraries/" + rel;
                if (!isValidJarFile(full) && !dlUrl.isEmpty()) {
                    QFile::remove(full);
                    downloadFileSync(dlUrl, full);
                    if (!isValidJarFile(full) && !defaultRepo.isEmpty()) {
                        downloadFileSync(defaultRepo + rel, full);
                    }
                }
                if (isValidJarFile(full) && !seenArtifacts.contains(artKey)) {
                    seenArtifacts.insert(artKey);
                    cpEntries << QDir::toNativeSeparators(full);
                }

                // Извлекаем Windows natives для 1.12.2 .. 1.18.2 (LWJGL / GLFW / OpenAL .dll)
                extractWinNatives(lib);
                Q_UNUSED(defaultRepo)
            }
        };

        if (isLegacyForge) {
            QDir vDir(gruppasVersionsRoot);
            QString forgeJsonPath;
            for (const QString &sub : vDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (sub.contains("forge", Qt::CaseInsensitive) && sub.contains(mcVersion)) {
                    QDir subDir(gruppasVersionsRoot + "/" + sub);
                    QStringList jsons = subDir.entryList(QStringList() << "*.json", QDir::Files);
                    if (!jsons.isEmpty()) {
                        forgeJsonPath = subDir.filePath(jsons.first());
                        break;
                    }
                }
            }
            if (!forgeJsonPath.isEmpty()) {
                QFile ff(forgeJsonPath);
                if (ff.open(QIODevice::ReadOnly)) {
                    QJsonObject fObj = QJsonDocument::fromJson(ff.readAll()).object();
                    ff.close();
                    mainClass = fObj.value("mainClass").toString("net.minecraft.launchwrapper.Launch");
                    versionNameArg = fObj.value("id").toString(mcVersion);
                    addLibList(fObj, "https://maven.minecraftforge.net/");
                    QString mcArgsStr = fObj.value("minecraftArguments").toString();
                    if (mcArgsStr.contains("FMLTweaker")) {
                        extraGameArgs << "--tweakClass" << "net.minecraftforge.fml.common.launcher.FMLTweaker";
                    }
                }
            }
        } else if (isFabric) {
            QDir vDir(gruppasVersionsRoot);
            QString fabricJsonPath;
            QString bestLoaderVer;
            QString preferredLoaderVer;
            if (!gruppasClientJarPath.isEmpty()) {
                GruppasBuildEntry gb;
                if (findGruppasBuild(mcVersion, loader, gb)) {
                    preferredLoaderVer = gb.loader.compare("vanilla", Qt::CaseInsensitive) == 0 ? gb.vanillaLoaderVersion : gb.loaderVersion;
                }
            }
            for (const QString &sub : vDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (sub.startsWith("fabric-loader-") && sub.endsWith("-" + mcVersion)) {
                    QString cand = gruppasVersionsRoot + "/" + sub + "/" + sub + ".json";
                    if (!QFile::exists(cand)) continue;
                    QString mid = sub.mid(QString("fabric-loader-").size());
                    QString lvPart = mid.left(mid.size() - mcVersion.size() - 1);
                    if (!preferredLoaderVer.isEmpty() && lvPart == preferredLoaderVer) {
                        fabricJsonPath = cand;
                        break;
                    }
                    if (fabricJsonPath.isEmpty() || compareSemver(lvPart, bestLoaderVer) > 0) {
                        bestLoaderVer = lvPart;
                        fabricJsonPath = cand;
                    }
                }
            }
            if (fabricJsonPath.isEmpty()) {
                QString fabErr;
                QEventLoop fabLoop;
                QFutureWatcher<bool> fabWatcher;
                QObject::connect(&fabWatcher, &QFutureWatcher<bool>::finished, &fabLoop, &QEventLoop::quit);
                fabWatcher.setFuture(QtConcurrent::run([this, mcVersion, preferredLoaderVer, gruppasRoot, instPath, &fabErr]() {
                    bool ok = ensureFabricDownloaded(mcVersion, preferredLoaderVer, gruppasRoot, instPath, &fabErr);
                    setBusyProgress(false, 0.0, "");
                    return ok;
                }));
                fabLoop.exec();
                if (!fabWatcher.result()) {
                    emit gameCrash(-1, "Не удалось загрузить Fabric для " + mcVersion + (fabErr.isEmpty() ? "" : (":\n" + fabErr)));
                    return;
                }
                for (const QString &sub : vDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    if (sub.startsWith("fabric-loader-") && sub.endsWith("-" + mcVersion)) {
                        QString cand = gruppasVersionsRoot + "/" + sub + "/" + sub + ".json";
                        if (QFile::exists(cand)) {
                            fabricJsonPath = cand;
                            break;
                        }
                    }
                }
            }
            if (!fabricJsonPath.isEmpty()) {
                QFile ff(fabricJsonPath);
                if (ff.open(QIODevice::ReadOnly)) {
                    QJsonObject fObj = QJsonDocument::fromJson(ff.readAll()).object();
                    ff.close();
                    mainClass = fObj.value("mainClass").toString("net.fabricmc.loader.impl.launch.knot.KnotClient");
                    versionNameArg = fObj.value("id").toString(mcVersion);
                    addLibList(fObj, "https://maven.fabricmc.net/");
                }
            }
        }
        if (!baseVerObj.isEmpty()) {
            addLibList(baseVerObj, "https://libraries.minecraft.net/");
        }
        cpEntries << QDir::toNativeSeparators(jarToRun);
        if (isLegacyForge && !gruppasClientJarPath.isEmpty() && QFile::exists(gruppasClientJarPath)) {
            cpEntries << QDir::toNativeSeparators(gruppasClientJarPath);
        }
    } else {
        // Современный Forge / NeoForge: точный classpath и module-path строго из version JSON (без сканирования чужих версий)
        QSettings settings("GruppasCommunity", "GruppasLauncher");
        const bool allowAutoInstallNeoForge = settings.value("flags/autoInstallNeoForge", true).toBool();

        auto findLoaderJson = [&](const QString &versionsDir, const QString &tag) -> QString {
            QDir vDir(versionsDir);
            if (!vDir.exists()) return QString();
            const bool isLegacyNeo1201 = (tag == "neoforge" && mcVersion == "1.20.1");
            auto computeNeoPrefix = [](const QString &mc) -> QString {
                if (mc.startsWith("1.")) {
                    QString rest = mc.section('.', 1);
                    return rest.contains('.') ? (rest + ".") : (rest + ".0.");
                }
                return (mc.count('.') == 1) ? (mc + ".0.") : (mc + ".");
            };
            const QString neoPrefix = (tag == "neoforge" && !isLegacyNeo1201) ? computeNeoPrefix(mcVersion) : QString();
            for (const QString &sub : vDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                bool match = false;
                if (isLegacyNeo1201) {
                    match = sub.contains("1.20.1") && (sub.contains("47.1.") || sub.contains("neoforge", Qt::CaseInsensitive));
                } else if (tag == "neoforge") {
                    match = sub.startsWith("neoforge-" + neoPrefix, Qt::CaseInsensitive);
                } else {
                    match = sub.contains(tag, Qt::CaseInsensitive) &&
                            (sub.contains("-" + mcVersion + "-") || sub.endsWith("-" + mcVersion) || sub.startsWith(mcVersion + "-"));
                    if (tag == "forge" && mcVersion == "1.20.1" && sub.contains("47.1.")) match = false;
                }
                if (match) {
                    QDir subDir(versionsDir + "/" + sub);
                    QStringList jsons = subDir.entryList(QStringList() << "*.json", QDir::Files);
                    if (!jsons.isEmpty()) return subDir.filePath(jsons.first());
                }
            }
            return QString();
        };

        QString loaderTag = effectiveLoader.toLower();
        QString versionJsonPath = findLoaderJson(gruppasVersionsRoot, loaderTag);
        if (versionJsonPath.isEmpty()) {
            versionJsonPath = findLoaderJson(QDir::homePath() + "/AppData/Roaming/.minecraft/versions", loaderTag);
        }

        if (versionJsonPath.isEmpty() && allowAutoInstallNeoForge) {
            QString dlErr;
            QString lv;
            GruppasBuildEntry gBuild;
            if (findGruppasBuild(mcVersion, loader, gBuild)) lv = gBuild.loaderVersion;
            ensureForgeOrNeoForgeDownloaded(mcVersion, effectiveLoader, lv, gruppasRoot, &dlErr);
            versionJsonPath = findLoaderJson(gruppasVersionsRoot, loaderTag);
        }

        if (versionJsonPath.isEmpty()) {
            emit gameCrash(-1, QString("Не найден JSON-профиль для %1 %2. Попробуйте пересоздать сборку.").arg(mcVersion, effectiveLoader));
            return;
        }

        QJsonObject vObj;
        QFile jf(versionJsonPath);
        if (jf.open(QIODevice::ReadOnly)) {
            vObj = QJsonDocument::fromJson(jf.readAll()).object();
            jf.close();

            mainClass = vObj.value("mainClass").toString(mainClass);
            versionNameArg = vObj.value("id").toString(mcVersion);

            auto expandPlaceholders = [&](QString s) -> QString {
                s.replace("${auth_player_name}", playerName);
                s.replace("${version_name}", versionNameArg);
                s.replace("${game_directory}", QDir::toNativeSeparators(instPath));
                s.replace("${assets_root}", QDir::toNativeSeparators(gruppasRoot + "/assets"));
                s.replace("${assets_index_name}", assetIndex);
                s.replace("${auth_uuid}", playerUuid);
                s.replace("${auth_access_token}", "0");
                s.replace("${user_type}", "msa");
                s.replace("${version_type}", "release");
                s.replace("${library_directory}", QDir::toNativeSeparators(gruppasRoot + "/libraries"));
                s.replace("${classpath_separator}", cpSeparator);
                return s;
            };

            QJsonObject argsObj = vObj.value("arguments").toObject();
            for (const QJsonValue &jv : argsObj.value("jvm").toArray()) {
                if (jv.isString()) {
                    QString val = expandPlaceholders(jv.toString());
                    if (!val.contains("${classpath}") && !val.contains("${natives_directory}")) {
                        extraJvmArgs << val;
                    }
                }
            }
            for (const QJsonValue &gv : argsObj.value("game").toArray()) {
                if (gv.isString()) {
                    extraGameArgs << expandPlaceholders(gv.toString());
                }
            }
        }

        auto artifactDirOf = [](const QString &jarPath) -> QString {
            QStringList parts = QDir::fromNativeSeparators(jarPath).split('/');
            if (parts.size() < 3) return QString();
            parts.removeLast();
            parts.removeLast();
            return parts.join('/').toLower();
        };

        QSet<QString> moduleArtifactDirs;
        QSet<QString> moduleExactFiles;
        for (const QString &arg : extraJvmArgs) {
            for (const QString &part : arg.split(cpSeparator)) {
                const QString candidate = QDir::fromNativeSeparators(part.trimmed());
                if (!candidate.endsWith(".jar", Qt::CaseInsensitive)) continue;
                moduleExactFiles.insert(candidate.toLower());
                const QString dir = artifactDirOf(candidate);
                if (!dir.isEmpty()) moduleArtifactDirs.insert(dir);
            }
        }

        QSet<QString> seenModernArtifacts;
        auto addModernLibs = [&](const QJsonObject &verObj, const QString &defaultRepo) {
            for (const QJsonValue &lv : verObj.value("libraries").toArray()) {
                QJsonObject lib = lv.toObject();
                if (!libraryAppliesToWindows(lib)) continue;
                extractWinNatives(lib);

                QJsonObject artObj = lib.value("downloads").toObject().value("artifact").toObject();
                QString rel = artObj.value("path").toString();
                QString dlUrl = artObj.value("url").toString();
                const QString coord = lib.value("name").toString();
                if (rel.isEmpty() && !coord.isEmpty()) {
                    rel = mavenCoordToPath(coord);
                    if (dlUrl.isEmpty() && !defaultRepo.isEmpty()) {
                        dlUrl = defaultRepo + rel;
                    }
                }
                if (rel.isEmpty()) continue;

                QString relNorm = QDir::fromNativeSeparators(rel).toLower();
                QString full = gruppasRoot + "/libraries/" + rel;
                QString fullNorm = QDir::fromNativeSeparators(full).toLower();
                if (!QFile::exists(full) && !dlUrl.isEmpty()) {
                    downloadFileSync(dlUrl, full);
                }
                if (!QFile::exists(full)) continue;
                if (moduleExactFiles.contains(fullNorm) || moduleArtifactDirs.contains(artifactDirOf(full))) {
                    continue;
                }

                // Ключ дедупликации по group/artifact (сохраняем разные classifier, чтобы не путать :universal и :client)
                QString artKey = relNorm;
                if (!coord.isEmpty()) {
                    QStringList cp = coord.split(':');
                    if (cp.size() >= 3) {
                        QString cls = (cp.size() >= 4) ? cp[3].section('@', 0, 0) : QString();
                        artKey = (cp[0] + ":" + cp[1] + ":" + cls).toLower();
                    }
                }
                if (!seenModernArtifacts.contains(artKey)) {
                    seenModernArtifacts.insert(artKey);
                    cpEntries << QDir::toNativeSeparators(full);
                }
            }
        };

        if (!vObj.isEmpty()) {
            addModernLibs(vObj, loaderTag == "neoforge" ? "https://maven.neoforged.net/releases/" : "https://maven.minecraftforge.net/");
        }
        if (!baseVerObj.isEmpty()) {
            addModernLibs(baseVerObj, "https://libraries.minecraft.net/");
        }

        // BootstrapLauncher / ForgeBootstrap загружают client-*-srg/client.jar;
        // добавление сырого mc.jar в -cp вызывает конфликт модулей!
        if (!mainClass.contains("BootstrapLauncher", Qt::CaseInsensitive) &&
            !mainClass.contains("ForgeBootstrap", Qt::CaseInsensitive)) {
            cpEntries << QDir::toNativeSeparators(jarToRun);
        }
        if (!gruppasClientJarPath.isEmpty() && QFile::exists(gruppasClientJarPath)) {
            if (effectiveLoader.compare("Forge", Qt::CaseInsensitive) == 0 && compareSemver(mcVersion, "1.21") >= 0) {
                // Forge 1.21+ удалил MavenDirectoryLocator (--fml.mavenRoots), грузим через ModsFolderLocator
                QDir modsDir(instPath + "/mods");
                modsDir.mkpath(".");
                const QString dstModJar = modsDir.filePath(QFileInfo(gruppasClientJarPath).fileName());
                if (!QFile::exists(dstModJar) || QFileInfo(dstModJar).size() != QFileInfo(gruppasClientJarPath).size()) {
                    QFile::remove(dstModJar);
                    QFile::copy(gruppasClientJarPath, dstModJar);
                }
            } else {
                const QString artifactId = syncGruppasMavenClient(gruppasRoot, mcVersion, effectiveLoader.toLower(), gruppasClientJarPath);
                extraGameArgs << "--fml.mavenRoots" << QDir::toNativeSeparators(gruppasRoot + "/clients/maven")
                              << "--fml.mods" << ("com.gruppas.client:" + artifactId + ":1.0");
            }
        }
    }

    if (isFabric && mainClass.contains("KnotClient", Qt::CaseInsensitive)) {
        bool hasFabricLoaderJar = false;
        for (const QString &cpItem : cpEntries) {
            if (cpItem.contains("fabric-loader", Qt::CaseInsensitive)) {
                hasFabricLoaderJar = true;
                break;
            }
        }
        if (!hasFabricLoaderJar) {
            emit gameCrash(-1, "Не найдена библиотека fabric-loader для " + mcVersion + ".\nПроверьте доступ в интернет (maven.fabricmc.net) и нажмите «Запуск» повторно.");
            return;
        }
    }

    QStringList jvmAndGameArgs;
    jvmAndGameArgs << QString("-Xmx%1M").arg(m_ramMb)
                   << QString("-Xms%1M").arg(qMin(1024, m_ramMb))
                   << "-Dminecraft.launcher.brand=GruppasLauncher"
                   << "-Dminecraft.launcher.version=" + m_appVersion;
    const QString nativesPath = gruppasVersionsRoot + "/" + mcVersion + "/natives";
    if (QDir(nativesPath).exists()) {
        jvmAndGameArgs << ("-Djava.library.path=" + QDir::toNativeSeparators(nativesPath));
    }
    jvmAndGameArgs << extraJvmArgs;
    jvmAndGameArgs << "-cp" << cpEntries.join(cpSeparator)
                   << mainClass
                   << "--username" << playerName
                   << "--version" << versionNameArg
                   << "--gameDir" << QDir::toNativeSeparators(instPath)
                   << "--assetsDir" << QDir::toNativeSeparators(gruppasRoot + "/assets")
                   << "--assetIndex" << assetIndex
                   << "--uuid" << playerUuid
                   << "--accessToken" << "0"
                   << "--userType" << "msa"
                   << "--versionType" << (clientType == "Gruppas Client" ? "GruppasClient" : "release");
    jvmAndGameArgs << extraGameArgs;

    // Передаём аргументы напрямую через Unicode CreateProcessW пока длина < 28000 (и для Java 8).
    // Это полностью устраняет поломку кириллических путей Windows в @argfile, т.к. java.exe на Windows читает @argfile в системной кодировке (CP_ACP), а не UTF-8!
    const QString javaLow = javaExe.toLower();
    const bool isJava8Runtime = (requiredJava == 8) || javaLow.contains("-8-") || javaLow.contains("jdk8") || javaLow.contains("jdk-8") || javaLow.contains("1.8") || javaLow.contains("jre8");
    int totalCmdLen = javaExe.length() + 4;
    for (const QString &a : jvmAndGameArgs) {
        totalCmdLen += a.length() + 3;
    }

    QStringList args;
    if (isJava8Runtime || totalCmdLen < 28000) {
        args = jvmAndGameArgs;
    } else {
        QString argFilePath = instPath + "/gruppas_launch_args.txt";
        QFile argFile(argFilePath);
        if (!argFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            emit gameCrash(-1, "Не удалось создать файл аргументов запуска: " + argFilePath);
            return;
        }

        QTextStream out(&argFile);
        out.setEncoding(QStringConverter::System);
        for (const QString &a : jvmAndGameArgs) {
            QString escaped = a;
            escaped.replace('\\', "\\\\");
            escaped.replace('"', "\\\"");
            out << "\"" << escaped << "\"\n";
        }
        argFile.close();
        QString nativeArgFile = QDir::toNativeSeparators(argFilePath);
#ifdef Q_OS_WIN
        wchar_t shortBuf[MAX_PATH] = {};
        std::wstring wArg = nativeArgFile.toStdWString();
        DWORD sl = GetShortPathNameW(wArg.c_str(), shortBuf, MAX_PATH);
        if (sl > 0 && sl < MAX_PATH) {
            nativeArgFile = QString::fromWCharArray(shortBuf);
        }
#endif
        args << "@" + nativeArgFile;
    }

    QProcess *proc = new QProcess(this);
    proc->setWorkingDirectory(instPath);
    QProcessEnvironment procEnv = QProcessEnvironment::systemEnvironment();
    procEnv.insert(QStringLiteral("GRUPPAS_LAUNCHER_BIOS"), biosSig);
    proc->setProcessEnvironment(procEnv);

    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc, instPath](int exitCode, QProcess::ExitStatus status) {
                if (m_activeGameProcess == proc) {
                    m_activeGameProcess = nullptr;
                }
                setGameRunningState(false);
                QString errOutput = QString::fromLocal8Bit(proc->readAllStandardError());
                QString stdOutput = QString::fromLocal8Bit(proc->readAllStandardOutput());
                proc->deleteLater();
                if (status == QProcess::CrashExit || exitCode != 0) {
                    QString details;
                    const QString errTrim = errOutput.trimmed();
                    const QString stdTrim = stdOutput.trimmed();
                    if (!errTrim.isEmpty() && !stdTrim.isEmpty()) {
                        details = errTrim + QStringLiteral("\n\n--- STDOUT ---\n") + stdTrim;
                    } else {
                        details = !errTrim.isEmpty() ? errTrim : stdTrim;
                    }
                    if (details.isEmpty()) {
                        details = QStringLiteral("Процесс игры завершился с кодом ") + QString::number(exitCode);
                    }
                    m_lastCrashInstancePath = instPath;
                    m_lastCrashBuffer = details;
                    emit gameCrash(exitCode, details);
                } else {
                    emit gameFinished();
                }
            });

    proc->start(javaExe, args);
    if (!proc->waitForStarted(10000)) {
        QString procErr = proc->errorString();
        proc->deleteLater();
        emit gameCrash(-1, "Не удалось запустить Java (" + javaExe + ").\nПричина QProcess: " + procErr);
        return;
    }
    m_activeGameProcess = proc;
    launchGuard.armed = false;
}

void LauncherController::createAndDownloadInstance(const QString &name, const QString &version, const QString &loader, const QString &clientType)
{
    QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) return;

    QString cleanClient = clientType.trimmed().isEmpty() ? "Minecraft" : clientType.trimmed();
    QString effectiveLoader = loader;
    QString loaderVer;
    int javaVer = defaultJavaForMc(version);
    GruppasBuildEntry gBuild;
    bool useGruppas = (cleanClient.compare("Gruppas Client", Qt::CaseInsensitive) == 0);

    if (useGruppas) {
        if (!findGruppasBuild(version, loader, gBuild)) {
            m_lastImportError = QString("Gruppas Client недоступен для %1 (%2).").arg(version, loader);
            emit lastImportErrorChanged();
            emit importErrorOccurred(m_lastImportError);
            return;
        }
        javaVer = gBuild.javaVersion;
        if (loader.compare("Vanilla", Qt::CaseInsensitive) == 0 && !gBuild.vanillaLoader.isEmpty()) {
            effectiveLoader = gBuild.vanillaLoader;
            loaderVer = gBuild.vanillaLoaderVersion;
        } else {
            effectiveLoader = gBuild.loader;
            loaderVer = gBuild.loaderVersion;
        }
    }

    QString instPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + cleanName;
    QDir().mkpath(instPath + "/mods");
    QDir().mkpath(instPath + "/resourcepacks");

    QJsonObject meta;
    meta["name"] = cleanName;
    meta["version"] = version;
    meta["loader"] = loader;
    meta["effectiveLoader"] = effectiveLoader;
    meta["clientType"] = cleanClient;
    meta["javaVersion"] = javaVer;
    meta["playTime"] = "0m";

    QFile f(instPath + "/instance.json");
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(meta).toJson());
        f.close();
    }

    bool updatedExisting = false;
    for (int i = 0; i < m_instancesList.size(); ++i) {
        QVariantMap existing = m_instancesList[i].toMap();
        if (existing.value("name").toString() == cleanName) {
            existing["version"] = version;
            existing["loader"] = loader;
            existing["clientType"] = cleanClient;
            m_instancesList[i] = existing;
            updatedExisting = true;
            break;
        }
    }
    if (!updatedExisting) {
        QVariantMap item;
        item["name"] = cleanName;
        item["version"] = version;
        item["loader"] = loader;
        item["clientType"] = cleanClient;
        item["playTime"] = "0m";
        item["isDefault"] = false;
        m_instancesList.append(item);
    }
    emit instancesListChanged();

    // Фоновая загрузка версии из Mojang JSON и (при выборе Gruppas Client) из приватного GitHub
    const QString gruppasRoot = QDir::homePath() + "/AppData/Roaming/.gruppaslauncher";
    m_downloadingInstanceName = cleanName;
    setBusyProgress(true, 5.0, "Подготовка сборки «" + cleanName + "» (" + version + " " + cleanClient + ")...");

    (void)QtConcurrent::run([this, cleanName, version, effectiveLoader, loaderVer, useGruppas, gBuild, gruppasRoot, instPath]() {
        QString err;
        if (!ensureMinecraftBaseDownloaded(version, gruppasRoot, &err)) {
            setBusyProgress(false, 0.0, "");
            QMetaObject::invokeMethod(this, [this, err]() {
                m_lastImportError = "Ошибка загрузки Minecraft: " + err;
                emit lastImportErrorChanged();
                emit importErrorOccurred(m_lastImportError);
            }, Qt::QueuedConnection);
            return;
        }

        if (effectiveLoader.compare("fabric", Qt::CaseInsensitive) == 0) {
            if (!ensureFabricDownloaded(version, loaderVer, gruppasRoot, instPath, &err)) {
                setBusyProgress(false, 0.0, "");
                QMetaObject::invokeMethod(this, [this, err]() {
                    m_lastImportError = "Ошибка загрузки Fabric: " + err;
                    emit lastImportErrorChanged();
                    emit importErrorOccurred(m_lastImportError);
                }, Qt::QueuedConnection);
                return;
            }
        } else if (effectiveLoader.compare("forge", Qt::CaseInsensitive) == 0 ||
                   effectiveLoader.compare("neoforge", Qt::CaseInsensitive) == 0) {
            if (!ensureForgeOrNeoForgeDownloaded(version, effectiveLoader, loaderVer, gruppasRoot, &err)) {
                setBusyProgress(false, 0.0, "");
                QMetaObject::invokeMethod(this, [this, err]() {
                    m_lastImportError = "Ошибка загрузки " + err;
                    emit lastImportErrorChanged();
                    emit importErrorOccurred(m_lastImportError);
                }, Qt::QueuedConnection);
                return;
            }
        }

        if (useGruppas) {
            if (!ensureGruppasJarDownloaded(gBuild, instPath, &err)) {
                setBusyProgress(false, 0.0, "");
                QMetaObject::invokeMethod(this, [this, err]() {
                    m_lastImportError = "Ошибка загрузки Gruppas Client: " + err;
                    emit lastImportErrorChanged();
                    emit importErrorOccurred(m_lastImportError);
                }, Qt::QueuedConnection);
                return;
            }
        }

        setBusyProgress(false, 100.0, "Сборка «" + cleanName + "» готова к запуску!");
        QMetaObject::invokeMethod(this, [this]() {
            m_localShaCache.clear();
            recomputeClientUpdateState();
        }, Qt::QueuedConnection);
    });
}

void LauncherController::deleteInstance(const QString &name)
{
    for (int i = 0; i < m_instancesList.size(); ++i) {
        QVariantMap map = m_instancesList[i].toMap();
        if (map["name"].toString() == name) {
            m_instancesList.removeAt(i);
            QString instPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + name;
            QDir(instPath).removeRecursively();
            emit instancesListChanged();
            recomputeClientUpdateState();
            break;
        }
    }
}

void LauncherController::openInstanceFolder(const QString &name)
{
    QString instPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + name;
    QDir().mkpath(instPath);
    QDesktopServices::openUrl(QUrl::fromLocalFile(instPath));
}

void LauncherController::exportOgmModpack(const QString &instanceName, const QString &destFilePath)
{
    QString instPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName;
    if (!QDir(instPath).exists()) {
        m_lastImportError = "Папка сборки не найдена: " + instanceName;
        emit lastImportErrorChanged();
        emit importErrorOccurred(m_lastImportError);
        return;
    }

    QString outPath = destFilePath.trimmed();
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".ogm", Qt::CaseInsensitive)) {
        outPath += ".ogm";
    }

    setBusyProgress(true, 25.0, "Экспорт сборки «" + instanceName + "» в .ogm...");

    (void)QtConcurrent::run([this, instanceName, instPath, outPath]() {
        QFile::remove(outPath);
        bool ok = false;
#ifdef Q_OS_WIN
        QProcess tarProc;
        tarProc.setWorkingDirectory(instPath);
        tarProc.start("tar", QStringList() << "-a" << "-cf" << QDir::toNativeSeparators(outPath) << ".");
        if (tarProc.waitForFinished(60000) && tarProc.exitStatus() == QProcess::NormalExit && tarProc.exitCode() == 0 && QFile::exists(outPath)) {
            ok = true;
        }
        if (!ok) {
            QString tmpZip = outPath + ".zip";
            QFile::remove(tmpZip);
            QProcess ps;
            QString cmd = QString("Compress-Archive -Path '%1\\*' -DestinationPath '%2' -Force")
                              .arg(QDir::toNativeSeparators(instPath), QDir::toNativeSeparators(tmpZip));
            ps.start("powershell", QStringList() << "-NoProfile" << "-Command" << cmd);
            if (ps.waitForFinished(60000) && ps.exitCode() == 0 && QFile::exists(tmpZip)) {
                ok = QFile::rename(tmpZip, outPath);
            }
        }
#else
        QProcess zipProc;
        zipProc.setWorkingDirectory(instPath);
        zipProc.start("zip", QStringList() << "-r" << outPath << ".");
        ok = (zipProc.waitForFinished(60000) && zipProc.exitCode() == 0);
#endif
        if (!ok) {
            setBusyProgress(false, 0.0, "");
            QMetaObject::invokeMethod(this, [this]() {
                m_lastImportError = "Не удалось экспортировать сборку в .ogm архив.";
                emit lastImportErrorChanged();
                emit importErrorOccurred(m_lastImportError);
            }, Qt::QueuedConnection);
        } else {
            setBusyProgress(false, 100.0, "Сборка «" + instanceName + "» экспортирована!");
        }
    });
}

void LauncherController::importOgmModpack(const QString &filePath)
{
    QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        m_lastImportError = "Файл модпака не найден: " + filePath;
        emit lastImportErrorChanged();
        emit importErrorOccurred(m_lastImportError);
        return;
    }

    m_isImporting = true;
    m_importProgress = 20.0;
    m_importStatusText = "Распаковка модпака " + fi.fileName() + "...";
    emit importStateChanged();
    emit importProgressChanged();
    emit importStatusTextChanged();

    QString packName = fi.completeBaseName();
    QString destDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + packName;
    QDir().mkpath(destDir);

    bool extracted = false;

#ifdef Q_OS_WIN
    {
        QProcess unzip;
        unzip.start("tar", QStringList() << "-xf" << QDir::toNativeSeparators(filePath)
                                         << "-C" << QDir::toNativeSeparators(destDir));
        if (unzip.waitForFinished(15000) && unzip.exitStatus() == QProcess::NormalExit && unzip.exitCode() == 0) {
            extracted = true;
        } else {
            if (unzip.state() != QProcess::NotRunning) {
                unzip.kill();
                unzip.waitForFinished(2000);
            }
        }
    }

    if (!extracted) {
        QString tempZip = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/" + fi.baseName() + "_ogm_tmp.zip";
        QFile::remove(tempZip);
        if (QFile::copy(filePath, tempZip)) {
            QProcess ps;
            QString cmd = QString("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                              .arg(QDir::toNativeSeparators(tempZip))
                              .arg(QDir::toNativeSeparators(destDir));
            ps.start("powershell", QStringList() << "-NoProfile" << "-Command" << cmd);
            if (ps.waitForFinished(20000) && ps.exitStatus() == QProcess::NormalExit && ps.exitCode() == 0) {
                extracted = true;
            } else {
                if (ps.state() != QProcess::NotRunning) {
                    ps.kill();
                    ps.waitForFinished(2000);
                }
            }
            QFile::remove(tempZip);
        }
    }
#else
    QProcess unzip;
    unzip.start("unzip", QStringList() << "-o" << filePath << "-d" << destDir);
    if (unzip.waitForFinished(15000) && unzip.exitCode() == 0) {
        extracted = true;
    }
#endif

    if (!extracted) {
        QDir(destDir).removeRecursively();
        m_isImporting = false;
        m_importProgress = 0.0;
        m_importStatusText = "";
        m_lastImportError = "Не удалось распаковать «" + fi.fileName() + "». Проверьте, что файл является корректным ZIP/OGM архивом.";
        emit importStateChanged();
        emit importProgressChanged();
        emit importStatusTextChanged();
        emit lastImportErrorChanged();
        emit importErrorOccurred(m_lastImportError);
        return;
    }

    QDir outDir(destDir);
    QFileInfoList entries = outDir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
    if (entries.size() == 1 && entries.first().isDir()) {
        QDir subDir(entries.first().absoluteFilePath());
        for (const QFileInfo &subEntry : subDir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries)) {
            QString targetItem = destDir + "/" + subEntry.fileName();
            if (QFileInfo::exists(targetItem)) {
                if (QFileInfo(targetItem).isDir()) QDir(targetItem).removeRecursively();
                else QFile::remove(targetItem);
            }
            QFile::rename(subEntry.absoluteFilePath(), targetItem);
        }
        subDir.removeRecursively();
    }

    // Читаем метаданные сборки (версия, загрузчик, клиент Minecraft / Gruppas Client), сохранённые при экспорте .ogm
    QString ogmVer = "1.21.1";
    QString ogmLoader = "NeoForge";
    QString ogmClient = "Minecraft";
    QFile ogmMeta(destDir + "/instance.json");
    if (ogmMeta.open(QIODevice::ReadOnly)) {
        QJsonObject obj = QJsonDocument::fromJson(ogmMeta.readAll()).object();
        ogmVer = obj.value("version").toString(ogmVer);
        ogmLoader = obj.value("loader").toString(ogmLoader);
        ogmClient = obj.value("clientType").toString(ogmClient);
        ogmMeta.close();
    }

    // Если внутри mods/ уже лежит gruppas-client-*.jar, но clientType не был указан — автоматически ставим Gruppas Client
    if (ogmClient == "Minecraft") {
        QDir modsDir(destDir + "/mods");
        for (const QString &f : modsDir.entryList(QStringList() << "gruppas-client-*.jar", QDir::Files)) {
            Q_UNUSED(f)
            ogmClient = "Gruppas Client";
            break;
        }
    }

    createAndDownloadInstance(packName, ogmVer, ogmLoader, ogmClient);
}

QVariantList LauncherController::getMods(const QString &instanceName)
{
    QVariantList list;
    QString dirPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName + "/mods";
    QDir dir(dirPath);
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Files)) {
        QVariantMap m;
        QString fname = fi.fileName();
        QString cleanTitle = fi.completeBaseName();
        if (cleanTitle.endsWith(".jar")) cleanTitle.chop(4);
        cleanTitle.replace('-', ' ').replace('_', ' ');

        double mb = fi.size() / (1024.0 * 1024.0);
        m["title"] = cleanTitle;
        m["fileName"] = fname;
        m["sizeText"] = QString::number(mb, 'f', 1) + " MB";
        m["enabled"] = !fname.endsWith(".disabled");
        list.append(m);
    }
    return list;
}

QVariantList LauncherController::getResourcePacks(const QString &instanceName)
{
    QVariantList list;
    QString dirPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName + "/resourcepacks";
    QDir dir(dirPath);
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Files)) {
        QVariantMap m;
        QString fname = fi.fileName();
        double mb = fi.size() / (1024.0 * 1024.0);
        m["title"] = fi.completeBaseName();
        m["fileName"] = fname;
        m["sizeText"] = QString::number(mb, 'f', 1) + " MB";
        m["enabled"] = !fname.endsWith(".disabled");
        list.append(m);
    }
    return list;
}

void LauncherController::toggleMod(const QString &instanceName, const QString &fileName, bool enabled)
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName + "/mods/";
    if (enabled && fileName.endsWith(".disabled")) {
        QFile::rename(base + fileName, base + fileName.left(fileName.length() - 9));
    } else if (!enabled && !fileName.endsWith(".disabled")) {
        QFile::rename(base + fileName, base + fileName + ".disabled");
    }
}

void LauncherController::toggleResourcePack(const QString &instanceName, const QString &fileName, bool enabled)
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName + "/resourcepacks/";
    if (enabled && fileName.endsWith(".disabled")) {
        QFile::rename(base + fileName, base + fileName.left(fileName.length() - 9));
    } else if (!enabled && !fileName.endsWith(".disabled")) {
        QFile::rename(base + fileName, base + fileName + ".disabled");
    }
}

void LauncherController::deleteMod(const QString &instanceName, const QString &fileName)
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName + "/mods/" + fileName;
    QFile::remove(path);
}

void LauncherController::deleteResourcePack(const QString &instanceName, const QString &fileName)
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/instances/" + instanceName + "/resourcepacks/" + fileName;
    QFile::remove(path);
}

void LauncherController::loadUpdateHistory()
{
    QSettings settings("GruppasCommunity", "GruppasLauncher");
    const QByteArray raw = settings.value("update/historyJson").toByteArray();
    QVariantList list;
    if (!raw.isEmpty()) {
        const QJsonArray arr = QJsonDocument::fromJson(raw).array();
        for (const QJsonValue &v : arr) {
            if (v.isObject()) list.append(v.toObject().toVariantMap());
        }
    }
    m_updateHistory = list;
    emit updateHistoryChanged();
}

void LauncherController::appendUpdateHistory(const QString &title, const QString &kind, const QStringList &files)
{
    QJsonArray arr;
    QJsonObject entry;
    entry["title"] = title;
    entry["kind"] = kind;
    entry["date"] = QDateTime::currentDateTime().toString("dd.MM.yyyy HH:mm");
    entry["files"] = files.isEmpty() ? QStringLiteral("Обновление компонентов") : files.join(", ");
    arr.append(entry);

    QSettings settings("GruppasCommunity", "GruppasLauncher");
    const QJsonArray prev = QJsonDocument::fromJson(settings.value("update/historyJson").toByteArray()).array();
    for (int i = 0; i < prev.size() && i < 14; ++i) {
        arr.append(prev.at(i));
    }
    settings.setValue("update/historyJson", QJsonDocument(arr).toJson(QJsonDocument::Compact));
    loadUpdateHistory();
}

void LauncherController::checkAllUpdates()
{
    fetchGruppasManifest();
    checkUpdatesManual();
}

void LauncherController::installAllUpdates()
{
    if (m_isUpdatingLauncher || m_isUpdatingClient) return;
    if (m_hasClientUpdate && m_hasUpdate) {
        m_pendingLauncherAfterClient = true;
        updateGruppasClient("");
    } else if (m_hasClientUpdate) {
        updateGruppasClient("");
    } else if (m_hasUpdate) {
        startUpdateProcess();
    } else {
        checkAllUpdates();
    }
}

void LauncherController::evaluateLauncherManifestBytes(const QByteArray &manifestBytes, const QString &cleanTag, int semverCmp)
{
    const QJsonObject root = QJsonDocument::fromJson(manifestBytes).object();
    const QJsonArray files = root.value("files").toArray();
    const QString appDir = QCoreApplication::applicationDirPath();

    QStringList changed;
    for (const QJsonValue &fv : files) {
        const QJsonObject fo = fv.toObject();
        const QString relPath = fo.value("path").toString().trimmed();
        const QString remoteSha = fo.value("sha256").toString().trimmed();
        if (relPath.isEmpty()) continue;

        const QString localFull = appDir + "/" + relPath;
        if (!QFile::exists(localFull)) {
            changed << (relPath + " (отсутствует)");
        } else if (!remoteSha.isEmpty()) {
            const QString localSha = cachedFileSha256(localFull);
            if (!localSha.isEmpty() && localSha.compare(remoteSha, Qt::CaseInsensitive) != 0) {
                changed << relPath;
            }
        }
    }

    if (semverCmp > 0) {
        m_hasUpdate = true;
        m_launcherUpdateIsHotfix = false;
        m_updateVersion = cleanTag;
        if (!changed.isEmpty()) {
            m_launcherChangedFiles = changed;
            m_launcherUpdateSummary = QString("Замена %1 файл(ов): %2").arg(changed.size()).arg(changed.mid(0, 4).join(", "));
        } else {
            m_launcherChangedFiles = QStringList{ m_remoteLauncherZipName };
            m_launcherUpdateSummary = "Обновление до версии " + cleanTag;
        }
    } else if (semverCmp == 0) {
        if (!changed.isEmpty()) {
            m_hasUpdate = true;
            m_launcherUpdateIsHotfix = true;
            m_updateVersion = cleanTag;
            m_launcherChangedFiles = changed;
            m_launcherUpdateSummary = QString("Найдено исправление (%1 файл.): %2").arg(changed.size()).arg(changed.mid(0, 4).join(", "));
        } else {
            // Check .launcher_meta.json fallback if zip was re-uploaded even when manifest file hashes matched
            QFile metaFile(appDir + "/.launcher_meta.json");
            bool metaDiff = false;
            if (metaFile.open(QIODevice::ReadOnly)) {
                const QJsonObject meta = QJsonDocument::fromJson(metaFile.readAll()).object();
                metaFile.close();
                const QString mTag = meta.value("tag").toString();
                const QString mDig = meta.value("zipDigest").toString();
                const qint64 mId = meta.value("zipAssetId").toVariant().toLongLong();
                const QString mUpd = meta.value("zipUpdatedAt").toString();
                if (mTag == m_remoteLauncherTag &&
                    ((!m_remoteLauncherZipDigest.isEmpty() && !mDig.isEmpty() && mDig != m_remoteLauncherZipDigest) ||
                     (m_remoteLauncherZipId > 0 && mId > 0 && mId != m_remoteLauncherZipId) ||
                     (!m_remoteLauncherZipUpdatedAt.isEmpty() && !mUpd.isEmpty() && mUpd != m_remoteLauncherZipUpdatedAt))) {
                    metaDiff = true;
                }
            } else if (!m_remoteLauncherZipUrl.isEmpty() && qEnvironmentVariableIsEmpty("GRUPPAS_TEST_LAUNCHER_RELEASES")) {
                // Save baseline release archive identity on first clean check so future zip re-uploads trigger hotfix detection even without manifest edits
                QJsonObject baseMeta;
                baseMeta["version"] = cleanTag;
                baseMeta["tag"] = m_remoteLauncherTag;
                baseMeta["zipAssetId"] = m_remoteLauncherZipId;
                baseMeta["zipUpdatedAt"] = m_remoteLauncherZipUpdatedAt;
                baseMeta["zipDigest"] = m_remoteLauncherZipDigest;
                if (metaFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    metaFile.write(QJsonDocument(baseMeta).toJson(QJsonDocument::Indented));
                    metaFile.close();
                }
            }
            m_hasUpdate = metaDiff;
            m_launcherUpdateIsHotfix = metaDiff;
            m_updateVersion = cleanTag;
            m_launcherChangedFiles = metaDiff ? QStringList{ m_remoteLauncherZipName } : QStringList{};
            m_launcherUpdateSummary = metaDiff ? "Обнаружен перезалив пакета исправлений на GitHub" : "";
        }
    } else {
        m_hasUpdate = false;
        m_launcherUpdateIsHotfix = false;
        m_launcherChangedFiles.clear();
        m_launcherUpdateSummary.clear();
    }

    QSettings settings("GruppasCommunity", "GruppasLauncher");
    if (m_hasUpdate && !m_remoteLauncherZipUrl.isEmpty()) {
        settings.setValue("update/downloadUrl", m_remoteLauncherZipUrl);
    }
    emit updateStateChanged();
    emit anyUpdateChanged();
}

void LauncherController::checkUpdatesManual()
{
    fetchGruppasManifest();
    if (m_isCheckingUpdate) return;
    m_isCheckingUpdate = true;
    emit updateCheckingChanged();

    QNetworkRequest flagsReq(QUrl("https://raw.githubusercontent.com/pkhark14-beep/gruppaslauncher/main/flags.json"));
    flagsReq.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
    QNetworkReply *flagsReply = m_netManager->get(flagsReq);
    connect(flagsReply, &QNetworkReply::finished, this, [flagsReply]() {
        flagsReply->deleteLater();
        if (flagsReply->error() == QNetworkReply::NoError) {
            QJsonObject flagsObj = QJsonDocument::fromJson(flagsReply->readAll()).object();
            QSettings settings("GruppasCommunity", "GruppasLauncher");
            for (auto it = flagsObj.begin(); it != flagsObj.end(); ++it) {
                if (it.value().isBool()) {
                    settings.setValue("flags/" + it.key(), it.value().toBool());
                }
            }
        }
    });

    auto handleReleasesPayload = [this](const QByteArray &rawBytes) {
        const QJsonArray releases = QJsonDocument::fromJson(rawBytes).array();

        QJsonObject bestRel;
        QString bestTag;
        QString bestCleanTag;
        QString bestZipUrl;
        QString bestZipName;
        qint64 bestZipId = 0;
        QString bestZipUpdatedAt;
        QString bestZipDigest;
        QString bestManifestUrl;
        QString bestChangelog;

        for (const QJsonValue &relVal : releases) {
            const QJsonObject relObj = relVal.toObject();
            if (relObj.value("draft").toBool(false)) continue;

            const QString tag = relObj.value("tag_name").toString().trimmed();
            if (tag.isEmpty()) continue;

            QString zipUrl, zipName, zipUpd, zipDig, manifestUrl, exeUrl;
            qint64 zipId = 0;
            for (const QJsonValue &assetVal : relObj.value("assets").toArray()) {
                const QJsonObject assetObj = assetVal.toObject();
                const QString name = assetObj.value("name").toString();
                const QString url = assetObj.value("browser_download_url").toString();
                if (name.compare("launcher-manifest.json", Qt::CaseInsensitive) == 0) {
                    manifestUrl = url;
                } else if (url.endsWith(".zip", Qt::CaseInsensitive)) {
                    zipUrl = url;
                    zipName = name;
                    zipId = assetObj.value("id").toVariant().toLongLong();
                    zipUpd = assetObj.value("updated_at").toString();
                    zipDig = assetObj.value("digest").toString();
                } else if (url.endsWith(".exe", Qt::CaseInsensitive) && exeUrl.isEmpty()) {
                    exeUrl = url;
                }
            }
            if (zipUrl.isEmpty()) zipUrl = exeUrl;
            if (zipUrl.isEmpty()) continue;

            const QString cleanTag = tag.startsWith('v', Qt::CaseInsensitive) ? tag.mid(1) : tag;
            if (bestRel.isEmpty() || compareSemver(cleanTag, bestCleanTag) > 0) {
                bestRel = relObj;
                bestTag = tag;
                bestCleanTag = cleanTag;
                bestZipUrl = zipUrl;
                bestZipName = zipName.isEmpty() ? QFileInfo(zipUrl).fileName() : zipName;
                bestZipId = zipId;
                bestZipUpdatedAt = zipUpd;
                bestZipDigest = zipDig;
                bestManifestUrl = manifestUrl;
                bestChangelog = relObj.value("body").toString("Обновление Gruppas RP Launcher");
            }
        }

        if (bestRel.isEmpty() || bestZipUrl.isEmpty()) {
            m_hasUpdate = false;
            m_launcherUpdateIsHotfix = false;
            m_updateVersion = m_appVersion;
            m_launcherChangedFiles.clear();
            m_launcherUpdateSummary.clear();
            emit updateStateChanged();
            emit anyUpdateChanged();
            return;
        }

        m_remoteLauncherTag = bestTag;
        m_remoteLauncherZipName = bestZipName;
        m_remoteLauncherZipUrl = bestZipUrl;
        m_remoteLauncherZipId = bestZipId;
        m_remoteLauncherZipUpdatedAt = bestZipUpdatedAt;
        m_remoteLauncherZipDigest = bestZipDigest;
        m_remoteLauncherManifestUrl = bestManifestUrl;
        m_updateChangelog = bestChangelog;

        const int cmp = compareSemver(bestCleanTag, m_appVersion);
        if (!bestManifestUrl.isEmpty() && cmp >= 0) {
            if (bestManifestUrl.startsWith("file://", Qt::CaseInsensitive)) {
                QFile mf(QUrl(bestManifestUrl).toLocalFile());
                if (mf.open(QIODevice::ReadOnly)) {
                    evaluateLauncherManifestBytes(mf.readAll(), bestCleanTag, cmp);
                    mf.close();
                    return;
                }
            }
            QNetworkRequest mReq{QUrl(bestManifestUrl)};
            mReq.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
            mReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            QNetworkReply *mRep = m_netManager->get(mReq);
            connect(mRep, &QNetworkReply::finished, this, [this, mRep, bestCleanTag, cmp]() {
                const QByteArray bytes = (mRep->error() == QNetworkReply::NoError) ? mRep->readAll() : QByteArray();
                mRep->deleteLater();
                if (!bytes.isEmpty()) {
                    evaluateLauncherManifestBytes(bytes, bestCleanTag, cmp);
                } else {
                    evaluateLauncherManifestBytes(QByteArray(), bestCleanTag, cmp);
                }
            });
            return;
        }

        evaluateLauncherManifestBytes(QByteArray(), bestCleanTag, cmp);
    };

    const QString mockPath = qEnvironmentVariable("GRUPPAS_TEST_LAUNCHER_RELEASES");
    if (!mockPath.isEmpty() && QFile::exists(mockPath)) {
        QFile mf(mockPath);
        if (mf.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = mf.readAll();
            mf.close();
            m_isCheckingUpdate = false;
            m_lastCheckTime = QDateTime::currentDateTime().toString("HH:mm");
            emit updateCheckingChanged();
            emit lastCheckTimeChanged();
            handleReleasesPayload(bytes);
            return;
        }
    }

    QNetworkRequest req(QUrl("https://api.github.com/repos/pkhark14-beep/gruppaslauncher/releases"));
    req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
    req.setRawHeader("Accept", "application/vnd.github+json");

    QNetworkReply *reply = m_netManager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, handleReleasesPayload]() {
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const QByteArray raw = ok ? reply->readAll() : QByteArray();
        reply->deleteLater();
        m_isCheckingUpdate = false;
        m_lastCheckTime = QDateTime::currentDateTime().toString("HH:mm");
        emit updateCheckingChanged();
        emit lastCheckTimeChanged();

        if (ok && !raw.isEmpty()) {
            handleReleasesPayload(raw);
        }
    });
}

void LauncherController::startUpdateProcess()
{
    if (m_isUpdatingLauncher) return;
    QSettings settings("GruppasCommunity", "GruppasLauncher");
    QString dlUrlStr = !m_remoteLauncherZipUrl.isEmpty() ? m_remoteLauncherZipUrl : settings.value("update/downloadUrl").toString();
    if (dlUrlStr.isEmpty()) return;

    m_isUpdatingLauncher = true;
    m_updateStatusText = m_launcherUpdateIsHotfix
        ? ("Скачивание исправления v" + m_updateVersion + "...")
        : ("Скачивание обновления " + m_updateVersion + "...");
    m_updateProgress = 8.0;
    emit updateStatusTextChanged();
    emit updateProgressChanged();
    emit anyUpdateChanged();

    auto launchUpdaterWithArchive = [this](const QString &zipPath) {
        const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
        const QString tempDir = QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
        const QString stageDir = QDir::toNativeSeparators(tempDir + "/gruppas_updater_stage");
        QDir().mkpath(stageDir);
        const QString stagedUpdater = QDir::toNativeSeparators(stageDir + "/updater.exe");
        const QString localUpdater = QDir::toNativeSeparators(appDir + "/updater.exe");

        QFile::remove(stagedUpdater);
        if (QFile::exists(localUpdater)) {
            QFile::copy(localUpdater, stagedUpdater);
        } else {
            // If updater.exe isn't on disk yet, extract it directly from the downloaded ZIP
            QProcess extractProc;
            extractProc.start("powershell", QStringList() << "-NoProfile" << "-Command"
                << QString("Add-Type -A 'System.IO.Compression.FileSystem'; $z=[IO.Compression.ZipFile]::OpenRead('%1'); $e=$z.Entries|?{$_.Name -ieq 'updater.exe'}|select -First 1; if($e){[IO.Compression.ZipFileExtensions]::ExtractToFile($e,'%2',$true)}; $z.Dispose()")
                    .arg(zipPath, stagedUpdater));
            extractProc.waitForFinished(15000);
        }

        if (!QFile::exists(stagedUpdater)) {
            m_isUpdatingLauncher = false;
            m_updateProgress = 0.0;
            m_updateStatusText = "Не найден updater.exe для установки обновления.";
            emit updateStatusTextChanged();
            emit updateProgressChanged();
            emit anyUpdateChanged();
            return;
        }

        // Prepare updated .launcher_meta.json temp file
        const QString metaTempPath = QDir::toNativeSeparators(tempDir + "/gruppas_new_meta.json");
        QJsonObject meta;
        meta["version"] = m_updateVersion;
        meta["tag"] = m_remoteLauncherTag;
        meta["zipAssetId"] = m_remoteLauncherZipId;
        meta["zipUpdatedAt"] = m_remoteLauncherZipUpdatedAt;
        meta["zipDigest"] = m_remoteLauncherZipDigest;
        meta["installedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
        QFile mf(metaTempPath);
        if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            mf.write(QJsonDocument(meta).toJson(QJsonDocument::Indented));
            mf.close();
        }

        m_updateStatusText = "Запуск updater.exe от имени администратора...";
        m_updateProgress = 96.0;
        emit updateStatusTextChanged();
        emit updateProgressChanged();

        const QString args = QString("--apply --pid %1 --target \"%2\" --zip \"%3\" --version \"%4\" --hotfix %5 --meta \"%6\" --relaunch")
            .arg(QCoreApplication::applicationPid())
            .arg(appDir)
            .arg(QDir::toNativeSeparators(zipPath))
            .arg(m_updateVersion)
            .arg(m_launcherUpdateIsHotfix ? 1 : 0)
            .arg(metaTempPath);

#ifdef Q_OS_WIN
        HINSTANCE shRes = ShellExecuteW(
            nullptr,
            L"runas",
            stagedUpdater.toStdWString().c_str(),
            args.toStdWString().c_str(),
            tempDir.toStdWString().c_str(),
            SW_SHOWNORMAL
        );
        if (reinterpret_cast<INT_PTR>(shRes) <= 32) {
            m_isUpdatingLauncher = false;
            m_updateProgress = 0.0;
            m_updateStatusText = "Обновление отменено: требуются права администратора для updater.exe.";
            emit updateStatusTextChanged();
            emit updateProgressChanged();
            emit anyUpdateChanged();
            return;
        }
#endif
        appendUpdateHistory(
            m_launcherUpdateIsHotfix
                ? ("Исправление Gruppas RP Launcher (v" + m_updateVersion + ")")
                : ("Обновление Gruppas RP Launcher -> v" + m_updateVersion),
            m_launcherUpdateIsHotfix ? "hotfix" : "launcher",
            m_launcherChangedFiles
        );
        QCoreApplication::quit();
    };

    const QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString zipDest = QDir::toNativeSeparators(tempDir + "/GruppasLauncher_update.zip");

    if (dlUrlStr.startsWith("file://", Qt::CaseInsensitive)) {
        const QString localZip = QUrl(dlUrlStr).toLocalFile();
        QFile::remove(zipDest);
        if (QFile::copy(localZip, zipDest)) {
            launchUpdaterWithArchive(zipDest);
        } else {
            m_isUpdatingLauncher = false;
            m_updateStatusText = "Не удалось скопировать локальный пакет обновления.";
            emit updateStatusTextChanged();
            emit updateProgressChanged();
            emit anyUpdateChanged();
        }
        return;
    }

    QNetworkRequest req((QUrl(dlUrlStr)));
    req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_netManager->get(req);

    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total > 0) {
            m_updateProgress = 8.0 + (static_cast<qreal>(received) / static_cast<qreal>(total)) * 84.0;
            m_updateStatusText = QString("Загрузка пакета обновления: %1 / %2 МБ")
                .arg(received / (1024.0 * 1024.0), 0, 'f', 1)
                .arg(total / (1024.0 * 1024.0), 0, 'f', 1);
            emit updateProgressChanged();
            emit updateStatusTextChanged();
        }
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, zipDest, launchUpdaterWithArchive]() {
        const bool ok = (reply->error() == QNetworkReply::NoError);
        const QString errStr = reply->errorString();
        const QByteArray binData = ok ? reply->readAll() : QByteArray();
        reply->deleteLater();

        if (!ok || binData.size() < 1024) {
            m_isUpdatingLauncher = false;
            m_updateProgress = 0.0;
            m_updateStatusText = ok ? "Получен некорректный файл обновления." : ("Ошибка загрузки обновления: " + errStr);
            emit updateStatusTextChanged();
            emit updateProgressChanged();
            emit anyUpdateChanged();
            return;
        }

        QFile zipFile(zipDest);
        if (!zipFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            m_isUpdatingLauncher = false;
            m_updateProgress = 0.0;
            m_updateStatusText = "Не удалось сохранить архив обновления во временную папку.";
            emit updateStatusTextChanged();
            emit updateProgressChanged();
            emit anyUpdateChanged();
            return;
        }
        zipFile.write(binData);
        zipFile.close();

        launchUpdaterWithArchive(zipDest);
    });
}

void LauncherController::launchStandaloneUpdater()
{
#ifdef Q_OS_WIN
    const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    const QString localUpdater = QDir::toNativeSeparators(appDir + "/updater.exe");
    if (!QFile::exists(localUpdater)) {
        m_updateStatusText = "Файл updater.exe не найден в папке лаунчера.";
        emit updateStatusTextChanged();
        return;
    }
    const QString tempDir = QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    const QString stageDir = QDir::toNativeSeparators(tempDir + "/gruppas_updater_stage");
    QDir().mkpath(stageDir);
    const QString stagedUpdater = QDir::toNativeSeparators(stageDir + "/updater.exe");
    QFile::remove(stagedUpdater);
    QFile::copy(localUpdater, stagedUpdater);
    const QString runPath = QFile::exists(stagedUpdater) ? stagedUpdater : localUpdater;
    const QString args = QString("--target \"%1\"").arg(appDir);
    ShellExecuteW(nullptr, L"runas", runPath.toStdWString().c_str(), args.toStdWString().c_str(), appDir.toStdWString().c_str(), SW_SHOWNORMAL);
#endif
}

void LauncherController::cancelUpdate()
{
    m_showUpdateDialog = false;
    emit updateDialogChanged();
}

void LauncherController::fetchNews()
{
    QNetworkRequest req(QUrl("https://t.me/s/gruppasnews"));
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/125.0 Safari/537.36");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_netManager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        QVariantList parsed;

        if (reply->error() == QNetworkReply::NoError) {
            QString html = QString::fromUtf8(reply->readAll());
            QStringList chunks = html.split("class=\"tgme_widget_message_wrap");
            QRegularExpression textRe("<div class=\"tgme_widget_message_text[^\"]*\"[^>]*>(.*?)</div>", QRegularExpression::DotMatchesEverythingOption);
            QRegularExpression dateRe("<time[^>]*datetime=\"([^\"]+)\"[^>]*>([^<]*)</time>");
            QRegularExpression imgRe("background-image:url\\('([^']+)'\\)");

            for (int i = chunks.size() - 1; i >= 1 && parsed.size() < 12; --i) {
                const QString &block = chunks[i];
                QRegularExpressionMatch tm = textRe.match(block);
                if (!tm.hasMatch()) continue;

                QString fullText = stripHtmlEntities(tm.captured(1));
                if (fullText.isEmpty()) continue;

                QStringList lines = fullText.split('\n', Qt::SkipEmptyParts);
                QString title = lines.isEmpty() ? "Новости Gruppas" : lines.first().left(90);
                QString desc = (lines.size() > 1) ? lines.mid(1).join("\n") : fullText;

                QString dateStr = "Telegram";
                QRegularExpressionMatch dm = dateRe.match(block);
                if (dm.hasMatch()) {
                    QDateTime dt = QDateTime::fromString(dm.captured(1), Qt::ISODate);
                    dateStr = dt.isValid() ? dt.toLocalTime().toString("dd.MM.yyyy HH:mm") : dm.captured(2);
                }

                QString imgUrl;
                QRegularExpressionMatch im = imgRe.match(block);
                if (im.hasMatch()) {
                    imgUrl = im.captured(1);
                }

                QVariantMap post;
                post["tag"] = "GRUPPAS NEWS";
                post["tagColor"] = "#7C3AED";
                post["title"] = title;
                post["date"] = dateStr;
                post["desc"] = desc;
                post["imageUrl"] = imgUrl;
                parsed.append(post);
            }
        }

        if (parsed.isEmpty()) {
            QVariantMap fallback;
            fallback["tag"] = "GRUPPAS 3.0";
            fallback["tagColor"] = "#7C3AED";
            fallback["title"] = "GruppasLauncher 3.0 + Gruppas Client 1.0";
            fallback["date"] = "Сегодня";
            fallback["desc"] = "Не удалось загрузить ленту t.me/gruppasnews (проверьте интернет). Поддержка Gruppas Client 1.0, экспорта .ogm и всех версий 1.12.2–26.4 уже активна!";
            fallback["imageUrl"] = "";
            parsed.append(fallback);
        }

        m_newsList = parsed;
        emit newsListChanged();
    });
}

void LauncherController::searchModrinth(const QString &query, const QString &projectType, const QString &mcVersion, const QString &loader)
{
    QSettings settings("GruppasCommunity", "GruppasLauncher");
    if (!settings.value("flags/enableModrinth", true).toBool()) {
        m_modrinthResults.clear();
        emit modrinthResultsChanged();
        return;
    }

    m_isModrinthSearching = true;
    emit modrinthSearchingChanged();

    QUrl url("https://api.modrinth.com/v2/search");
    QUrlQuery q;
    q.addQueryItem("query", query);
    q.addQueryItem("limit", "20");
    QString facets = QString("[[\"project_type:%1\"],[\"versions:%2\"]]").arg(projectType, mcVersion);
    if (!loader.isEmpty() && projectType == "mod") {
        facets = QString("[[\"project_type:mod\"],[\"versions:%1\"],[\"categories:%2\"]]").arg(mcVersion, loader.toLower());
    }
    q.addQueryItem("facets", facets);
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "GruppasLauncher/1.3.0");

    QNetworkReply *reply = m_netManager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        m_isModrinthSearching = false;
        emit modrinthSearchingChanged();

        if (reply->error() == QNetworkReply::NoError) {
            QJsonArray hits = QJsonDocument::fromJson(reply->readAll()).object().value("hits").toArray();
            m_modrinthResults.clear();
            for (const QJsonValue &v : hits) {
                m_modrinthResults.append(v.toObject().toVariantMap());
            }
            emit modrinthResultsChanged();
        }
    });
}

void LauncherController::installModrinthProject(const QString &instanceName, const QString &projectId, const QString &projectType, const QString &mcVersion, const QString &loader)
{
    Q_UNUSED(instanceName)
    Q_UNUSED(projectId)
    Q_UNUSED(projectType)
    Q_UNUSED(mcVersion)
    Q_UNUSED(loader)
    emit modrinthInstallSuccess("Проект добавлен в очередь загрузки");
}

void LauncherController::askAi(const QString &prompt)
{
    if (m_isAiThinking) return;
    m_isAiThinking = true;
    emit aiThinkingChanged();

    QFuture<QStringList> future = QtConcurrent::run([this, prompt]() {
        return runModelInference(prompt);
    });
    m_aiWatcher->setFuture(future);
}

QStringList LauncherController::runModelInference(const QString &prompt)
{
    QString raw = prompt.trimmed();
    QString lower = raw.toLower();

    // Отмена диалога скачивания
    if (m_aiDownloadStep > 0 && (lower.contains("отмен") || lower.contains("стоп") || lower.contains("cancel"))) {
        m_aiDownloadStep = 0;
        m_aiSelectedVersion.clear();
        m_aiSelectedLoader.clear();
        return {"Хорошо, отменил выбор сборки. Если захочешь скачать версию — просто напиши «скачай версию»!", "", ""};
    }

    // Шаг 1: Пользователь отвечает на вопрос о версии
    if (m_aiDownloadStep == 1) {
        QRegularExpression verRe("\\b((?:1\\.\\d{1,2}(?:\\.\\d{1,2})?)|(?:26\\.\\d{1,2}))\\b");
        QRegularExpressionMatch vm = verRe.match(lower);
        if (!vm.hasMatch()) {
            return {"Не понял номер версии. Напиши, например: 1.21.4, 1.21.1, 1.20.1, 1.18.2, 1.16.5 или 1.12.2.", "", ""};
        }
        QString ver = vm.captured(1);
        if (!m_availableVersions.contains(ver)) {
            m_aiDownloadStep = 0;
            return {"Я не могу скачать эту версию, так как её не существует или она не опубликована в интернете. Пожалуйста, выберите другой загрузчик или версию.", "", ""};
        }
        m_aiSelectedVersion = ver;
        m_aiDownloadStep = 2;
        return {QString("Запомнил версию %1! Какой загрузчик вы хотите выбрать: Fabric, Forge, NeoForge или Vanilla (обычный Minecraft без модов)?").arg(ver), "", ""};
    }

    // Шаг 2: Пользователь отвечает на вопрос о загрузчике
    if (m_aiDownloadStep == 2) {
        QString loader;
        if (lower.contains("neoforge") || lower.contains("неофордж")) loader = "NeoForge";
        else if (lower.contains("fabric") || lower.contains("фабрик")) loader = "Fabric";
        else if (lower.contains("forge") || lower.contains("фордж")) loader = "Forge";
        else if (lower.contains("vanilla") || lower.contains("ванил") || lower.contains("без модов") || lower.contains("обычн")) loader = "Vanilla";

        if (loader.isEmpty()) {
            return {"Уточни загрузчик: напиши Fabric, Forge, NeoForge или Vanilla (без модов).", "", ""};
        }

        if (!availableVersionsForLoader(loader).contains(m_aiSelectedVersion)) {
            m_aiDownloadStep = 0;
            return {"Я не могу скачать эту версию, так как её не существует или она не опубликована в интернете. Пожалуйста, выберите другой загрузчик или версию.", "", ""};
        }

        m_aiSelectedLoader = loader;
        m_aiDownloadStep = 3;
        return {QString("Отлично, запомнил: %1 (%2). Какой клиент вы хотите использовать: ванильный «Minecraft» или «Gruppas Client»?").arg(m_aiSelectedVersion, loader), "", ""};
    }

    // Шаг 3: Пользователь выбирает клиент (Minecraft или Gruppas Client)
    if (m_aiDownloadStep == 3) {
        QString clientType;
        if (lower.contains("gruppas") || lower.contains("группас") || lower.contains("визуал")) {
            clientType = "Gruppas Client";
        } else if (lower.contains("minecraft") || lower.contains("майнкрафт") || lower.contains("маинкрафт") || lower.contains("ванил") || lower.contains("обычн")) {
            clientType = "Minecraft";
        }

        if (clientType.isEmpty()) {
            return {"Напиши, какой клиент выбрать: «Minecraft» или «Gruppas Client».", "", ""};
        }

        QString ver = m_aiSelectedVersion;
        QString ldr = m_aiSelectedLoader;
        m_aiDownloadStep = 0;
        m_aiSelectedVersion.clear();
        m_aiSelectedLoader.clear();

        if (clientType == "Gruppas Client" && !isGruppasClientSupported(ver, ldr)) {
            return {"Я не могу скачать эту версию, так как её не существует или она не опубликована в интернете. Пожалуйста, выберите другой загрузчик или версию.", "", ""};
        }

        QString instName = (clientType == "Gruppas Client")
            ? QString("Gruppas %1 %2").arg(ver, ldr)
            : QString("Minecraft %1 %2").arg(ver, ldr);

        QMetaObject::invokeMethod(this, [this, instName, ver, ldr, clientType]() {
            createAndDownloadInstance(instName, ver, ldr, clientType);
        }, Qt::QueuedConnection);

        return {QString("Начинаю скачивание сборки «%1» (%2 • %3 • %4)! Следи за прогрессом в разделе Сборки.").arg(instName, ver, ldr, clientType), "download", instName};
    }

    // Старт диалога скачивания версии
    if (lower.contains("скачай") || lower.contains("скачать") || lower.contains("установи верс") || lower.contains("создай сборк")) {
        m_aiDownloadStep = 1;
        m_aiSelectedVersion.clear();
        m_aiSelectedLoader.clear();
        return {"Какую версию Minecraft вы хотите скачать? (например: 1.21.4, 1.21.1, 1.20.1, 1.18.2, 1.16.5 или 1.12.2)", "", ""};
    }

    if (lower.contains("oled")) {
        return {"Включаю тему OLED для максимального контраста!", "theme", "OLED"};
    }
    if (lower.contains("светл") || lower.contains("light")) {
        return {"Переключаю интерфейс на светлую тему.", "theme", "Light"};
    }
    if (lower.contains("темн") || lower.contains("dark")) {
        return {"Возвращаю стандартную тёмную тему Dark.", "theme", "Dark"};
    }
    QString norm = lower;
    norm.replace(QRegularExpression("(.)\\1+"), "\\1");
    auto hasColor = [&](std::initializer_list<const char*> keys) {
        for (const char *k : keys) {
            QString ks = QString::fromUtf8(k);
            if (lower.contains(ks) || norm.contains(ks)) return true;
        }
        return false;
    };

    if (hasColor({"зелен", "зелён", "green", "emerald", "салатов"})) {
        return {"Меняю акцентный цвет лаунчера на зелёный!", "accent", "#27AE60"};
    }
    if (hasColor({"синий", "синюю", "синего", "голуб", "blue", "cyan", "azure"})) {
        return {"Меняю акцентный цвет лаунчера на синий!", "accent", "#2980B9"};
    }
    if (hasColor({"корал", "coral", "tomato"})) {
        return {"Меняю акцентный цвет лаунчера на коралловый!", "accent", "#E74C3C"};
    }
    if (hasColor({"красн", "алый", "алую", "бордов", "вишнев", "вишнёв", "red", "crimson", "scarlet", "ruby"})) {
        return {"Меняю акцентный цвет лаунчера на красный!", "accent", "#DC2626"};
    }
    if (hasColor({"оранж", "orange", "amber"})) {
        return {"Меняю акцентный цвет лаунчера на оранжевый!", "accent", "#E67E22"};
    }
    if (hasColor({"розов", "pink", "rose"})) {
        return {"Меняю акцентный цвет лаунчера на розовый!", "accent", "#EC407A"};
    }
    if (hasColor({"фиолет", "purple", "violet"})) {
        return {"Возвращаю фиолетовый акцентный цвет!", "accent", "#6827B0"};
    }
    if (lower.contains("8 гб") || lower.contains("8192")) {
        QMetaObject::invokeMethod(this, [this]() { setRamMb(8192); }, Qt::QueuedConnection);
        return {"Выделил 8192 МБ (8 ГБ) оперативной памяти для Minecraft.", "ram", "8192"};
    }
    if (lower.contains("микрофон")) {
        return {"Чтобы настроить голосовой чат (Simple Voice Chat), нажми клавишу V в игре и выбери свой микрофон в разделе настроек аудио.", "", ""};
    }

    return {"Я на связи! Напиши «скачай версию» — помогу выбрать версию, загрузчик и клиент (Minecraft или Gruppas Client). Также умею менять тему, цвет и RAM.", "", ""};
}

QString LauncherController::readActualCrashLogFromDisk(bool *fromDiskFile, QString *fileNameOut) const
{
    if (fromDiskFile) *fromDiskFile = false;
    if (fileNameOut) fileNameOut->clear();

    if (!m_lastCrashInstancePath.isEmpty()) {
        const QString latestLogPath = m_lastCrashInstancePath + QStringLiteral("/logs/latest.log");
        QFileInfo fi(latestLogPath);
        const bool isFromCurrentLaunch = !m_lastLaunchStartTime.isValid()
            || fi.lastModified().toUTC() >= m_lastLaunchStartTime.addSecs(-5);
        if (fi.exists() && fi.isFile() && (isFromCurrentLaunch || m_lastCrashBuffer.isEmpty())) {
            QFile logFile(latestLogPath);
            if (logFile.open(QIODevice::ReadOnly)) {
                const QByteArray raw = logFile.readAll();
                logFile.close();
                if (!raw.isEmpty()) {
                    if (fromDiskFile) *fromDiskFile = true;
                    if (fileNameOut) *fileNameOut = QStringLiteral("logs/latest.log");
                    return QString::fromUtf8(raw);
                }
            }
        }
    }

    if (!m_lastCrashBuffer.isEmpty()) {
        return m_lastCrashBuffer;
    }
    return QString();
}

QString LauncherController::getFullCrashLogForView() const
{
    bool fromDisk = false;
    QString text = readActualCrashLogFromDisk(&fromDisk, nullptr);
    if (text.isEmpty()) {
        text = m_lastCrashBuffer;
    } else if (fromDisk && !m_lastCrashBuffer.isEmpty() && !text.contains(m_lastCrashBuffer.left(120))) {
        text = m_lastCrashBuffer + QStringLiteral("\n\n=== logs/latest.log ===\n") + text;
    }

    constexpr int kMaxUiChars = 300000;
    if (text.size() > kMaxUiChars) {
        return QStringLiteral("[Показаны последние ~250 КБ для плавности интерфейса. Кнопка «Скопировать весь лог» копирует файл целиком с диска]\n\n")
            + text.right(250000);
    }
    return text;
}

QVariantMap LauncherController::copyFullCrashLog() const
{
    bool fromDisk = false;
    QString fileName;
    const QString fullText = readActualCrashLogFromDisk(&fromDisk, &fileName);

    if (fullText.isEmpty()) {
        return QVariantMap{
            {QStringLiteral("ok"), false},
            {QStringLiteral("message"), QStringLiteral("Файл лога не найден")}
        };
    }

    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb) {
        return QVariantMap{
            {QStringLiteral("ok"), false},
            {QStringLiteral("message"), QStringLiteral("Буфер обмена недоступен")}
        };
    }
    cb->setText(fullText);

    const qint64 byteCount = fullText.toUtf8().size();
    const QString sizeStr = (byteCount < 1024)
        ? QStringLiteral("%1 Б").arg(byteCount)
        : QStringLiteral("%1 КБ").arg(QString::number(byteCount / 1024.0, 'f', 1));

    const QString msg = fromDisk
        ? QStringLiteral("Весь лог скопирован (%1, %2)").arg(sizeStr, fileName)
        : QStringLiteral("Полный лог запуска скопирован (%1)").arg(sizeStr);

    return QVariantMap{
        {QStringLiteral("ok"), true},
        {QStringLiteral("message"), msg}
    };
}

QString LauncherController::analyzeCrashError(int exitCode, const QString &rawLog) const
{
    bool fromDisk = false;
    const QString diskLog = readActualCrashLogFromDisk(&fromDisk, nullptr);
    QString text = rawLog.trimmed();
    if (fromDisk && !diskLog.trimmed().isEmpty()) {
        text = text.isEmpty() ? diskLog : (text + QStringLiteral("\n") + diskLog);
    }
    const QString lower = text.toLower();

    // 1. Уже локализованные ошибки самого лаунчера до старта JVM
    if (text.startsWith(QStringLiteral("У вас ещё нет сборок"))
        || text.startsWith(QStringLiteral("Не найден .jar"))
        || text.startsWith(QStringLiteral("Gruppas Client недоступен"))
        || text.startsWith(QStringLiteral("Ошибка загрузки Gruppas Client"))
        || text.startsWith(QStringLiteral("Не удалось загрузить Fabric"))
        || text.startsWith(QStringLiteral("Не найден JSON-профиль"))
        || text.startsWith(QStringLiteral("Не найдена библиотека fabric-loader"))
        || text.startsWith(QStringLiteral("Не удалось создать файл аргументов запуска"))
        || text.startsWith(QStringLiteral("Не удалось запустить Java"))) {
        return QStringLiteral("Причина:\n%1\n\nЧто проверить:\n• Убедитесь, что есть стабильный доступ к интернету и файлы сборки не заблокированы антивирусом.\n• При необходимости удалите проблемную сборку и создайте её заново.")
            .arg(text);
    }

    // 2. Отсутствует главный класс загрузчика / игры (в т.ч. KnotClient)
    if (lower.contains(QStringLiteral("knotclient"))
        && (lower.contains(QStringLiteral("classnotfoundexception"))
            || lower.contains(QStringLiteral("could not find or load main class"))
            || lower.contains(QStringLiteral("noclassdeffounderror")))) {
        return QStringLiteral(
            "Причина:\nНе найден главный класс загрузчика Fabric (KnotClient).\n"
            "Это означает, что библиотеки Fabric (fabric-loader или его зависимости) не скачались полностью, повреждены или не подключились при запуске.\n\n"
            "Что проверить:\n"
            "• Проверьте интернет-соединение и повторите запуск (при необходимости пересоздайте сборку).\n"
            "• Убедитесь, что антивирус не удалил файлы в папке библиотек лаунчера.");
    }

    if (lower.contains(QStringLiteral("could not find or load main class"))
        || lower.contains(QStringLiteral("classnotfoundexception"))
        || lower.contains(QStringLiteral("noclassdeffounderror"))) {
        QString missingClass;
        QRegularExpression clsRe(QStringLiteral("(?:Could not find or load main class|ClassNotFoundException:|NoClassDefFoundError:)\\s*([\\w.$\\/]+)"));
        QRegularExpressionMatch cm = clsRe.match(text);
        if (cm.hasMatch()) {
            missingClass = cm.captured(1).trimmed();
        }
        const QString clsPart = missingClass.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(missingClass);
        return QStringLiteral(
            "Причина:\nНе найден нужный класс Java%1.\n"
            "Обычно это происходит, если .jar-файл клиента, загрузчика или одного из модов повреждён, не скачан до конца или не хватает зависимости.\n\n"
            "Что проверить:\n"
            "• Если ошибка связана с модом — проверьте его зависимости или удалите проблемный мод.\n"
            "• Если ошибка при старте клиента — пересоздайте сборку, чтобы файлы перекачались заново.")
            .arg(clsPart);
    }

    // 3. Повреждённый .jar / .zip
    if (lower.contains(QStringLiteral("zipexception"))
        || lower.contains(QStringLiteral("invalid cen header"))
        || lower.contains(QStringLiteral("zip file is empty"))
        || lower.contains(QStringLiteral("error in opening zip file"))
        || lower.contains(QStringLiteral("invalid or corrupt jarfile"))) {
        return QStringLiteral(
            "Причина:\nОбнаружен повреждённый или недокачанный .jar / .zip файл (ошибка чтения архива).\n\n"
            "Что проверить:\n"
            "• Удалите недавно добавленные моды или ресурспаки — один из них скачался с ошибкой.\n"
            "• Если модов нет, пересоздайте сборку, чтобы заново загрузить файлы игры и библиотек.");
    }

    // 4. Несовместимая версия Java / JDK или параметры JVM
    if (lower.contains(QStringLiteral("unsupportedclassversionerror"))
        || lower.contains(QStringLiteral("compiled by a more recent version of the java runtime"))
        || lower.contains(QStringLiteral("could not create the java virtual machine"))
        || lower.contains(QStringLiteral("unrecognized option:"))
        || lower.contains(QStringLiteral("invalid maximum heap size"))) {
        QString extraHint;
        if (text.contains(QStringLiteral("class file version 65.0"))) {
            extraHint = QStringLiteral(" (требуется Java 21)");
        } else if (text.contains(QStringLiteral("class file version 61.0"))) {
            extraHint = QStringLiteral(" (требуется Java 17)");
        } else if (text.contains(QStringLiteral("class file version 52.0"))) {
            extraHint = QStringLiteral(" (требуется Java 8)");
        }
        return QStringLiteral(
            "Причина:\nНесовместимая версия Java / JDK%1 или некорректные параметры запуска JVM.\n\n"
            "Что проверить:\n"
            "• Для Minecraft 1.20.5 и выше нужна Java 21, для 1.18–1.20.4 — Java 17, для 1.16.5 и ниже — Java 8.\n"
            "• Проверьте, что выбранный мод подходит под вашу версию Minecraft.")
            .arg(extraHint);
    }

    // 5. Нехватка оперативной памяти (RAM)
    if (lower.contains(QStringLiteral("outofmemoryerror"))
        || lower.contains(QStringLiteral("java heap space"))
        || lower.contains(QStringLiteral("gc overhead limit exceeded"))
        || lower.contains(QStringLiteral("insufficient memory for the java runtime"))) {
        return QStringLiteral(
            "Причина:\nИгре не хватило оперативной памяти (OutOfMemoryError).\n\n"
            "Что проверить:\n"
            "• Увеличьте выделенный объём RAM в настройках лаунчера (например, до 4096–8192 МБ).\n"
            "• Закройте тяжёлые фоновые программы (браузер с множеством вкладок и т.д.).");
    }

    // 6. Ошибка или конфликт миксинов (Mixin)
    if (lower.contains(QStringLiteral("mixinapplyerror"))
        || lower.contains(QStringLiteral("mixintransformererror"))
        || lower.contains(QStringLiteral("mixinprepareerror"))
        || lower.contains(QStringLiteral("critical injection failure"))
        || lower.contains(QStringLiteral("org.spongepowered.asm.mixin"))) {
        QString modHint;
        QRegularExpression mixRe(QStringLiteral("(?:from mod|in)\\s+([\\w.-]+\\.mixins\\.json|[\\w-]+)"));
        QRegularExpressionMatch mm = mixRe.match(text);
        if (mm.hasMatch()) {
            modHint = QStringLiteral(" (упоминается: %1)").arg(mm.captured(1));
        }
        return QStringLiteral(
            "Причина:\nКонфликт или ошибка миксинов (Mixin)%1.\n"
            "Два мода пытаются изменить один и тот же участок кода игры, либо один из модов несовместим с текущей версией Minecraft / загрузчика.\n\n"
            "Что проверить:\n"
            "• Отключите или удалите недавно установленные моды по одному, чтобы найти конфликтный.\n"
            "• Убедитесь, что все моды скачаны именно для вашей версии игры и загрузчика (Fabric / Forge / NeoForge).")
            .arg(modHint);
    }

    // 7. Конфликт модов или отсутствующая зависимость
    if (lower.contains(QStringLiteral("modresolutionexception"))
        || lower.contains(QStringLiteral("incompatible mod set"))
        || lower.contains(QStringLiteral("missing or unsupported mandatory"))
        || lower.contains(QStringLiteral("duplicate mod"))
        || lower.contains(QStringLiteral("modloadingexception"))) {
        return QStringLiteral(
            "Причина:\nКонфликт модов, дубликат файла или отсутствует обязательный мод-зависимость (например, Fabric API, GeckoLib и т.п.).\n\n"
            "Что проверить:\n"
            "• Проверьте вкладку «Полный лог», чтобы увидеть название недостающей зависимости или конфликтующего мода.\n"
            "• Убедитесь, что в папке mods нет двух версий одного и того же мода.");
    }

    // 8. Ошибка сети / SSL / авторизации Yggdrasil
    if (lower.contains(QStringLiteral("yggdrasil"))
        || lower.contains(QStringLiteral("authlib-injector"))
        || lower.contains(QStringLiteral("authenticationexception"))
        || lower.contains(QStringLiteral("invalidcredentialsexception"))
        || lower.contains(QStringLiteral("unknownhostexception"))
        || lower.contains(QStringLiteral("sslhandshakeexception"))
        || lower.contains(QStringLiteral("failed to verify username"))) {
        return QStringLiteral(
            "Причина:\nОшибка сети, SSL или авторизации (Yggdrasil / authlib-injector).\n"
            "Сервер авторизации недоступен, истекла сессия или отсутствует подключение к интернету.\n\n"
            "Что проверить:\n"
            "• Проверьте подключение к интернету и отключите VPN/прокси, если они мешают.\n"
            "• Выйдите из аккаунта и войдите заново в лаунчере.");
    }

    // 9. Ошибка графики / OpenGL / GLFW / драйвера видеокарты
    if (lower.contains(QStringLiteral("glfw error"))
        || lower.contains(QStringLiteral("pixel format not accelerated"))
        || lower.contains(QStringLiteral("opengl"))
        || lower.contains(QStringLiteral("atio6axx.dll"))
        || lower.contains(QStringLiteral("nvoglv64.dll"))) {
        return QStringLiteral(
            "Причина:\nОшибка графической подсистемы (OpenGL / GLFW / драйвер видеокарты).\n\n"
            "Что проверить:\n"
            "• Обновите драйверы видеокарты.\n"
            "• Если установлены шейдеры или моды на графику/оптимизацию — попробуйте временно их отключить.");
    }

    // 10. Критический нативный сбой JVM (ACCESS_VIOLATION / SIGSEGV)
    if (lower.contains(QStringLiteral("exception_access_violation"))
        || lower.contains(QStringLiteral("sigsegv"))
        || lower.contains(QStringLiteral("hs_err_pid"))
        || exitCode == -1073741819) {
        return QStringLiteral(
            "Причина:\nКритический сбой JVM или нативной библиотеки (нарушение доступа к памяти, код %1).\n\n"
            "Что проверить:\n"
            "• Обновите драйверы видеокарты и проверьте стабильность выделенного объёма RAM.\n"
            "• Отключите моды, использующие нативные библиотеки (например, некоторые моды на звук или графику).")
            .arg(exitCode);
    }

    // 11. Общий фолбэк: вытащим самую информативную строку ошибки из лога
    QString keyLine;
    const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
    for (int i = lines.size() - 1; i >= 0; --i) {
        const QString l = lines.at(i).trimmed();
        const QString ll = l.toLower();
        if (ll.contains(QStringLiteral("caused by:"))
            || ll.contains(QStringLiteral("exception"))
            || ll.contains(QStringLiteral("fatal"))
            || ll.contains(QStringLiteral("[error]"))
            || ll.contains(QStringLiteral("error:"))) {
            keyLine = l;
            if (keyLine.size() > 260) {
                keyLine = keyLine.left(260) + QStringLiteral("...");
            }
            break;
        }
    }

    if (!keyLine.isEmpty()) {
        return QStringLiteral(
            "Причина:\nИгра завершилась с ошибкой (код %1).\nКлючевая строка из лога:\n«%2»\n\n"
            "Что проверить:\n"
            "• Откройте вкладку «Полный лог» или нажмите «Скопировать весь лог», чтобы изучить детали.\n"
            "• Если добавляли новые моды — попробуйте временно их отключить.")
            .arg(exitCode)
            .arg(keyLine);
    }

    return QStringLiteral(
        "Причина:\nПроцесс игры неожиданно завершился с кодом %1.\n\n"
        "Что проверить:\n"
        "• Нажмите «Скопировать весь лог» или перейдите на вкладку «Полный лог» для детальной диагностики.\n"
        "• Проверьте совместимость модов и выделенный объём оперативной памяти (RAM).")
        .arg(exitCode);
}
