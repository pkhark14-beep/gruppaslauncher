#ifndef LAUNCHERCONTROLLER_H
#define LAUNCHERCONTROLLER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QDateTime>
#include <QHash>
#include <QVector>
#include <QFuture>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>

class QProcess;
class QTimer;

struct GruppasBuildEntry {
    QString id;
    QString mcVersion;
    QString loader;
    QString loaderVersion;
    bool vanillaSupported = false;
    QString vanillaLoader;
    QString vanillaLoaderVersion;
    int javaVersion = 21;
    QString fileName;
    qint64 size = 0;
    QString sha256;
    qint64 assetId = 0;
    QString assetUpdatedAt;
    QString clientVersion;
};

class LauncherController : public QObject
{
    Q_OBJECT

    // Свойства пользователя и системы
    Q_PROPERTY(QString username READ username NOTIFY usernameChanged)
    Q_PROPERTY(bool isLoggedIn READ isLoggedIn NOTIFY loginStatusChanged)
    Q_PROPERTY(bool isGruppasIdWaiting READ isGruppasIdWaiting NOTIFY gruppasIdWaitingChanged)
    Q_PROPERTY(QString skinUrl READ skinUrl NOTIFY skinInfoChanged)
    Q_PROPERTY(QString capeUrl READ capeUrl NOTIFY skinInfoChanged)
    Q_PROPERTY(QString skinModel READ skinModel NOTIFY skinInfoChanged)
    Q_PROPERTY(bool hasCape READ hasCape NOTIFY skinInfoChanged)
    Q_PROPERTY(bool hasCustomSkin READ hasCustomSkin NOTIFY skinInfoChanged)
    Q_PROPERTY(bool showAvatar READ showAvatar NOTIFY skinInfoChanged)
    Q_PROPERTY(bool skinBusy READ skinBusy NOTIFY skinInfoChanged)
    Q_PROPERTY(QString skinStatusText READ skinStatusText NOTIFY skinInfoChanged)
    Q_PROPERTY(int ramMb READ ramMb NOTIFY ramMbChanged)
    Q_PROPERTY(int totalSystemRamMb READ totalSystemRamMb CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)

    // Оформление (сохраняется в QSettings)
    Q_PROPERTY(QString accentColor READ accentColor WRITE setAccentColor NOTIFY accentColorChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)

    // Сборки и версии
    Q_PROPERTY(QVariantList instancesList READ instancesList NOTIFY instancesListChanged)
    Q_PROPERTY(QStringList availableVersions READ availableVersions NOTIFY availableVersionsChanged)
    Q_PROPERTY(bool gruppasManifestLoaded READ gruppasManifestLoaded NOTIFY gruppasManifestChanged)
    Q_PROPERTY(bool hasClientUpdate READ hasClientUpdate NOTIFY clientUpdateStateChanged)
    Q_PROPERTY(bool isUpdatingClient READ isUpdatingClient NOTIFY clientUpdateStateChanged)
    Q_PROPERTY(QString clientUpdateInfo READ clientUpdateInfo NOTIFY clientUpdateStateChanged)
    Q_PROPERTY(QString gruppasClientVersion READ gruppasClientVersion NOTIFY clientUpdateStateChanged)
    Q_PROPERTY(QStringList clientChangedFiles READ clientChangedFiles NOTIFY clientUpdateStateChanged)
    Q_PROPERTY(bool isImporting READ isImporting NOTIFY importStateChanged)
    Q_PROPERTY(QString downloadingInstanceName READ downloadingInstanceName NOTIFY importStateChanged)
    Q_PROPERTY(qreal importProgress READ importProgress NOTIFY importProgressChanged)
    Q_PROPERTY(QString importStatusText READ importStatusText NOTIFY importStatusTextChanged)
    Q_PROPERTY(QString lastImportError READ lastImportError NOTIFY lastImportErrorChanged)
    Q_PROPERTY(bool isGameRunning READ isGameRunning NOTIFY gameRunningChanged)
    Q_PROPERTY(QString runningInstanceName READ runningInstanceName NOTIFY gameRunningChanged)

    // Обновления
    Q_PROPERTY(bool hasUpdate READ hasUpdate NOTIFY updateStateChanged)
    Q_PROPERTY(bool isCheckingUpdate READ isCheckingUpdate NOTIFY updateCheckingChanged)
    Q_PROPERTY(bool showUpdateDialog READ showUpdateDialog NOTIFY updateDialogChanged)
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY updateStateChanged)
    Q_PROPERTY(QString updateChangelog READ updateChangelog NOTIFY updateStateChanged)
    Q_PROPERTY(QString lastCheckTime READ lastCheckTime NOTIFY lastCheckTimeChanged)
    Q_PROPERTY(QString updateStatusText READ updateStatusText NOTIFY updateStatusTextChanged)
    Q_PROPERTY(qreal updateProgress READ updateProgress NOTIFY updateProgressChanged)
    Q_PROPERTY(bool launcherUpdateIsHotfix READ launcherUpdateIsHotfix NOTIFY updateStateChanged)
    Q_PROPERTY(bool isUpdatingLauncher READ isUpdatingLauncher NOTIFY updateProgressChanged)
    Q_PROPERTY(QStringList launcherChangedFiles READ launcherChangedFiles NOTIFY updateStateChanged)
    Q_PROPERTY(QString launcherUpdateSummary READ launcherUpdateSummary NOTIFY updateStateChanged)
    Q_PROPERTY(bool anyUpdateAvailable READ anyUpdateAvailable NOTIFY anyUpdateChanged)
    Q_PROPERTY(bool isAnyUpdating READ isAnyUpdating NOTIFY anyUpdateChanged)
    Q_PROPERTY(QVariantList updateHistory READ updateHistory NOTIFY updateHistoryChanged)

    // Новости Telegram
    Q_PROPERTY(QVariantList newsList READ newsList NOTIFY newsListChanged)

    // Каталог Modrinth
    Q_PROPERTY(QVariantList modrinthResults READ modrinthResults NOTIFY modrinthResultsChanged)
    Q_PROPERTY(bool isModrinthSearching READ isModrinthSearching NOTIFY modrinthSearchingChanged)
    Q_PROPERTY(bool isModrinthDownloading READ isModrinthDownloading NOTIFY modrinthDownloadingChanged)
    Q_PROPERTY(QString modrinthStatusText READ modrinthStatusText NOTIFY modrinthStatusTextChanged)

    // ИИ-помощник
    Q_PROPERTY(bool isAiThinking READ isAiThinking NOTIFY aiThinkingChanged)

public:
    explicit LauncherController(QObject *parent = nullptr);
    ~LauncherController();

    QString username() const;
    bool isLoggedIn() const;
    QString skinUrl() const { return m_skinUrl; }
    QString capeUrl() const { return m_capeUrl; }
    QString skinModel() const { return m_skinModel; }
    bool hasCape() const { return m_hasCape; }
    bool hasCustomSkin() const { return m_hasCustomSkin; }
    bool showAvatar() const { return m_showAvatar; }
    bool skinBusy() const { return m_skinBusy; }
    QString skinStatusText() const { return m_skinStatusText; }
    int ramMb() const;
    int totalSystemRamMb() const;
    QString appVersion() const;

    QString accentColor() const;
    QString themeMode() const;

    QVariantList instancesList() const;
    QStringList availableVersions() const;
    bool gruppasManifestLoaded() const;
    bool hasClientUpdate() const;
    bool isUpdatingClient() const;
    QString clientUpdateInfo() const;
    QString gruppasClientVersion() const;
    QStringList clientChangedFiles() const;
    bool isImporting() const;
    QString downloadingInstanceName() const { return m_downloadingInstanceName; }
    qreal importProgress() const;
    QString importStatusText() const;
    QString lastImportError() const;
    bool isGameRunning() const { return m_isGameRunning; }
    QString runningInstanceName() const { return m_runningInstanceName; }
    bool isGruppasIdWaiting() const { return m_gruppasIdWaiting; }

    bool hasUpdate() const;
    bool isCheckingUpdate() const;
    bool showUpdateDialog() const;
    QString updateVersion() const;
    QString updateChangelog() const;
    QString lastCheckTime() const;
    QString updateStatusText() const;
    qreal updateProgress() const;
    bool launcherUpdateIsHotfix() const;
    bool isUpdatingLauncher() const;
    QStringList launcherChangedFiles() const;
    QString launcherUpdateSummary() const;
    bool anyUpdateAvailable() const;
    bool isAnyUpdating() const;
    QVariantList updateHistory() const;

    QVariantList newsList() const;

    QVariantList modrinthResults() const;
    bool isModrinthSearching() const;
    bool isModrinthDownloading() const;
    QString modrinthStatusText() const;

    bool isAiThinking() const;

    Q_INVOKABLE QStringList availableVersionsForLoader(const QString &loader) const;
    Q_INVOKABLE bool isGruppasClientSupported(const QString &mcVersion, const QString &loader) const;
    Q_INVOKABLE bool isInstanceClientUpdateAvailable(const QString &instanceName) const;
    Q_INVOKABLE QString analyzeCrashError(int exitCode, const QString &rawLog) const;
    Q_INVOKABLE QString getFullCrashLogForView() const;
    Q_INVOKABLE QVariantMap copyFullCrashLog() const;

public slots:
    void setAccentColor(const QString &color);
    void setThemeMode(const QString &mode);

    void login(const QString &user, const QString &pass);
    void loginWithGruppasId();
    void cancelGruppasIdLogin();
    void logout();

    void refreshAccountSkin();
    void uploadSkinFile(const QString &filePathOrUrl);
    void uploadCapeFile(const QString &filePathOrUrl);
    void setAccountSkinModel(const QString &model);
    void removeAccountCape();

    void launchGame(const QString &instanceName);
    void setRamMb(int mb);
    void createAndDownloadInstance(const QString &name, const QString &version, const QString &loader, const QString &clientType = QStringLiteral("Minecraft"));
    void deleteInstance(const QString &name);
    void openInstanceFolder(const QString &name);
    void importOgmModpack(const QString &filePath);
    void exportOgmModpack(const QString &instanceName, const QString &destFilePath);

    QVariantList getMods(const QString &instanceName);
    QVariantList getResourcePacks(const QString &instanceName);
    void toggleMod(const QString &instanceName, const QString &fileName, bool enabled);
    void toggleResourcePack(const QString &instanceName, const QString &fileName, bool enabled);
    void deleteMod(const QString &instanceName, const QString &fileName);
    void deleteResourcePack(const QString &instanceName, const QString &fileName);

    void checkUpdatesManual();
    void checkAllUpdates();
    void installAllUpdates();
    void startUpdateProcess();
    void launchStandaloneUpdater();
    void cancelUpdate();

    void fetchNews();
    void fetchMinecraftVersions();
    void fetchGruppasManifest();
    void checkGruppasClientUpdates();
    void updateGruppasClient(const QString &instanceName = QString());

    // Modrinth API
    void searchModrinth(const QString &query, const QString &projectType, const QString &mcVersion, const QString &loader);
    void installModrinthProject(const QString &instanceName, const QString &projectId, const QString &projectType, const QString &mcVersion, const QString &loader);

    void askAi(const QString &prompt);

signals:
    void usernameChanged();
    void loginStatusChanged();
    void ramMbChanged();
    void accentColorChanged();
    void themeModeChanged();
    void instancesListChanged();
    void availableVersionsChanged();
    void gruppasManifestChanged();
    void clientUpdateStateChanged();
    void importStateChanged();
    void importProgressChanged();
    void importStatusTextChanged();
    void lastImportErrorChanged();

    void updateStateChanged();
    void updateCheckingChanged();
    void updateDialogChanged();
    void lastCheckTimeChanged();
    void updateStatusTextChanged();
    void updateProgressChanged();
    void anyUpdateChanged();
    void updateHistoryChanged();

    void newsListChanged();

    void modrinthResultsChanged();
    void modrinthSearchingChanged();
    void modrinthDownloadingChanged();
    void modrinthStatusTextChanged();
    void modrinthInstallSuccess(const QString &title);
    void modrinthInstallFailed(const QString &reason);

    void loginSuccess();
    void loginFailed(const QString &reason);
    void gruppasIdWaitingChanged();
    void skinInfoChanged();
    void skinAuthRequired(const QString &username);
    void gameStarted();
    void gameFinished();
    void gameCrash(int exitCode, const QString &errorLog);
    void gameRunningChanged();

    void aiThinkingChanged();
    void aiResponseReceived(const QString &reply, const QString &actionType, const QString &actionParam);

    void importErrorOccurred(const QString &errorMessage);

private:
    QStringList runModelInference(const QString &prompt);
    void initFallbackGruppasBuilds();
    void initFallbackVersions();
    bool findGruppasBuild(const QString &mcVersion, const QString &loader, GruppasBuildEntry &out) const;
    bool isGruppasBuildOutdated(const GruppasBuildEntry &build) const;
    void recomputeClientUpdateState();
    QString cachedFileSha256(const QString &filePath) const;
    void setBusyProgress(bool active, qreal progress, const QString &status);
    bool downloadFileSync(const QString &url, const QString &destPath, const QString &bearerToken = QString(), const QString &acceptHeader = QString(), QString *errOut = nullptr) const;
    QByteArray fetchBytesSync(const QString &url, const QString &bearerToken = QString(), const QString &acceptHeader = QString(), QString *errOut = nullptr) const;
    bool ensureMinecraftBaseDownloaded(const QString &mcVersion, const QString &gruppasRoot, QString *errOut);
    bool ensureAssetsDownloaded(const QString &assetId, const QString &gruppasRoot);
    bool ensureFabricDownloaded(const QString &mcVersion, const QString &loaderVer, const QString &gruppasRoot, const QString &instPath, QString *errOut);
    bool ensureForgeOrNeoForgeDownloaded(const QString &mcVersion, const QString &loader, const QString &loaderVer, const QString &gruppasRoot, QString *errOut);
    bool ensureGruppasJarDownloaded(const GruppasBuildEntry &build, const QString &instPath, QString *errOut);
    QString ensureAuthlibInjectorDownloaded(const QString &gruppasRoot) const;
    QString ensureSkinAgentReady(const QString &gruppasRoot) const;
    QString findBestJavaForVersion(int requiredJava, const QString &gruppasRoot, const QString &appDataDir, bool strictMajorOnly = false) const;
    QString ensureJavaRuntimeDownloaded(int requiredJava, const QString &gruppasRoot, QString *errOut);
    void applySkinPayloadJson(const QJsonObject &obj, const QString &statusOkText = QString());
    QString downloadSkinAssetCached(const QString &url, const QString &kind, const QString &hash);
    void runSkinPostAction(const QJsonObject &payload, const QString &okMessage);
    void evaluateLauncherManifestBytes(const QByteArray &manifestBytes, const QString &cleanTag, int semverCmp);
    void appendUpdateHistory(const QString &title, const QString &kind, const QStringList &files);
    void loadUpdateHistory();
    void setGameRunningState(bool running, const QString &instName = QString());
    bool isMinecraftRunningOnWindows() const;
    QString readActualCrashLogFromDisk(bool *fromDiskFile = nullptr, QString *fileNameOut = nullptr) const;
    void emitCrashWithLog(int exitCode, const QString &details);

    QString m_username;
    QString m_sessionPassword;
    bool m_isLoggedIn;
    QString m_skinUrl;
    QString m_capeUrl;
    QString m_skinModel = QStringLiteral("default");
    bool m_hasCape = false;
    bool m_hasCustomSkin = false;
    bool m_showAvatar = true;
    bool m_skinBusy = false;
    QString m_skinStatusText;
    int m_ramMb;
    int m_totalSystemRamMb;
    QString m_appVersion;

    QString m_accentColor;
    QString m_themeMode;

    QVariantList m_instancesList;
    QStringList m_availableVersions;
    QHash<QString, QString> m_mcVersionUrls;
    QVector<GruppasBuildEntry> m_gruppasBuilds;
    QHash<QString, qint64> m_githubAssetIds;
    QHash<QString, QString> m_githubAssetUpdatedAt;
    QHash<QString, QString> m_githubAssetSha256;
    mutable QHash<QString, QString> m_localShaCache;
    bool m_gruppasManifestLoaded;
    bool m_hasClientUpdate;
    bool m_isUpdatingClient;
    QString m_clientUpdateInfo;
    QString m_gruppasLatestTag;
    QString m_gruppasClientVersion;
    QStringList m_clientChangedFiles;

    bool m_isImporting;
    QString m_downloadingInstanceName;
    qreal m_importProgress;
    QString m_importStatusText;
    QString m_lastImportError;

    bool m_hasUpdate;
    bool m_isCheckingUpdate;
    bool m_showUpdateDialog;
    QString m_updateVersion;
    QString m_updateChangelog;
    QString m_lastCheckTime;
    QString m_updateStatusText;
    qreal m_updateProgress;
    bool m_launcherUpdateIsHotfix = false;
    bool m_isUpdatingLauncher = false;
    bool m_pendingLauncherAfterClient = false;
    QStringList m_launcherChangedFiles;
    QString m_launcherUpdateSummary;
    QString m_remoteLauncherTag;
    QString m_remoteLauncherZipName;
    QString m_remoteLauncherZipUrl;
    qint64 m_remoteLauncherZipId = 0;
    QString m_remoteLauncherZipUpdatedAt;
    QString m_remoteLauncherZipDigest;
    QString m_remoteLauncherManifestUrl;
    QVariantList m_updateHistory;

    QVariantList m_newsList;

    QVariantList m_modrinthResults;
    bool m_isModrinthSearching;
    bool m_isModrinthDownloading;
    QString m_modrinthStatusText;

    bool m_isAiThinking;
    int m_aiDownloadStep; // 0=idle, 1=waiting version, 2=waiting loader, 3=waiting client
    QString m_aiSelectedVersion;
    QString m_aiSelectedLoader;
    QFutureWatcher<QStringList> *m_aiWatcher;
    QNetworkAccessManager *m_netManager;

    bool m_isGameRunning = false;
    QString m_runningInstanceName;
    QProcess *m_activeGameProcess = nullptr;
    QTimer *m_gameWatchTimer = nullptr;
    bool m_gruppasIdWaiting = false;
    QTimer *m_gidPollTimer = nullptr;
    QString m_gidDeviceCode;
    QString m_lastCrashInstancePath;
    QString m_lastCrashBuffer;
    QDateTime m_lastLaunchStartTime;
};

#endif // LAUNCHERCONTROLLER_H
