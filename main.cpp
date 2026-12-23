#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QIcon>
#include <QFileInfo>
#include <QTimer>
#include <QUrl>
#include <QSslConfiguration>
#include "launchercontroller.h"

int main(int argc, char *argv[])
{
    // Задаем стиль Basic через окружение — никаких дополнительных хедеров и ошибок компоновки
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");

    QGuiApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/icons/app.ico"));

    QSslConfiguration defaultSsl = QSslConfiguration::defaultConfiguration();
    defaultSsl.setProtocol(QSsl::TlsV1_2);
    QSslConfiguration::setDefaultConfiguration(defaultSsl);

    LauncherController *launcher = new LauncherController(&app);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("launcherController", launcher);
    engine.rootContext()->setContextProperty("launcher", launcher);

    const QUrl url(u"qrc:/qt/qml/GruppasLauncher/Main.qml"_qs);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [url](QObject *obj, const QUrl &objUrl) {
                         if (!obj && url == objUrl)
                             QCoreApplication::exit(-1);
                     }, Qt::QueuedConnection);

    engine.load(url);

    QString importPath;
    const QStringList arguments = app.arguments();
    for (int index = 1; index < arguments.size(); ++index) {
        QString candidatePath = arguments.at(index);
        const QUrl candidateUrl(candidatePath);
        if (candidateUrl.isLocalFile())
            candidatePath = candidateUrl.toLocalFile();

        const QFileInfo candidateInfo(candidatePath);
        const QString suffix = candidateInfo.suffix().toLower();
        if (candidateInfo.isFile() && (suffix == "ogm" || suffix == "zip")) {
            importPath = candidateInfo.absoluteFilePath();
            break;
        }
    }

    if (!importPath.isEmpty() && !engine.rootObjects().isEmpty()) {
        QTimer::singleShot(0, &app, [launcher, importPath]() {
            launcher->importOgmModpack(importPath);
        });
    }

    return app.exec();
}