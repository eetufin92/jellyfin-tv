#include "core/AppConfig.hpp"
#include "core/ImageCache.hpp"
#include "core/JellyfinClient.hpp"
#include "player/MpvPlayerItem.hpp"
#include "player/PlaybackController.hpp"
#include "player/PresetManager.hpp"
#include "system/AiModelManager.hpp"
#include "system/DisplayModeController.hpp"
#include "system/LosslessScalingController.hpp"
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#include "system/MprisController.hpp"
#endif

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QMutex>
#include <QMutexLocker>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSurfaceFormat>
#include <QTextStream>
#include <QUrl>

#include <clocale>
#include <cstdio>

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
extern "C" int av_jni_set_java_vm(void *vm, void *log_ctx);
#endif

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {
#ifdef Q_OS_WIN
QMutex g_logMutex;
QString g_lastErrorMessage;
QString g_winExeDir;

QString windowsLogPath()
{
    if (!g_winExeDir.isEmpty()) {
        return g_winExeDir + QStringLiteral("/jellyfin-tv.log");
    }
    return QDir::tempPath() + QStringLiteral("/jellyfin-tv.log");
}

void windowsMessageHandler(QtMsgType type, const QMessageLogContext &, const QString &msg)
{
    if (type < QtWarningMsg) {
        return;
    }
    QMutexLocker locker(&g_logMutex);
    g_lastErrorMessage = msg;
    QFile f(windowsLogPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&f);
        out << QDateTime::currentDateTime().toString(Qt::ISODate)
            << " [" << (type == QtFatalMsg ? "FATAL" : (type == QtCriticalMsg ? "CRIT" : "WARN")) << "] "
            << msg << "\n";
    }
    if (type == QtFatalMsg) {
        const QString text = QStringLiteral("jellyfin-tv failed to start:\n\n%1\n\nLog: %2").arg(msg, QDir::toNativeSeparators(windowsLogPath()));
        MessageBoxW(nullptr, reinterpret_cast<LPCWSTR>(text.utf16()), L"jellyfin-tv Error", MB_OK | MB_ICONERROR);
    }
}
#endif

class RemoteKeyNormalizer : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
            auto *ke = static_cast<QKeyEvent *>(event);
            int mapped = 0;
            if (ke->key() == Qt::Key_Select) {
                mapped = Qt::Key_Return;
            } else if (ke->key() == Qt::Key_Exit || ke->key() == Qt::Key_Cancel) {
                mapped = Qt::Key_Back;
            }
            if (mapped != 0) {
                QKeyEvent synthetic(ke->type(),
                                    mapped,
                                    ke->modifiers(),
                                    ke->nativeScanCode(),
                                    ke->nativeVirtualKey(),
                                    ke->nativeModifiers(),
                                    ke->text(),
                                    ke->isAutoRepeat(),
                                    ke->count());
                QCoreApplication::sendEvent(obj, &synthetic);
                return true;
            }
        }
        return QObject::eventFilter(obj, event);
    }
};
} // namespace

int main(int argc, char *argv[])
{
#ifdef Q_OS_LINUX
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }
    qputenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1");
#endif

    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

#ifdef Q_OS_WIN
    wchar_t modPath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, modPath, MAX_PATH) > 0) {
        g_winExeDir = QFileInfo(QString::fromWCharArray(modPath)).absolutePath();
    }
    qInstallMessageHandler(windowsMessageHandler);
#endif

    QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
#ifdef Q_OS_ANDROID
    fmt.setRenderableType(QSurfaceFormat::OpenGLES);
    fmt.setVersion(3, 0);
#else
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
#endif
    fmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    fmt.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(fmt);

    QGuiApplication app(argc, argv);
#ifdef Q_OS_ANDROID
    if (JavaVM *vm = QJniEnvironment::javaVM()) {
        av_jni_set_java_vm(vm, nullptr);
    }
#endif
    // Required by libmpv after QGuiApplication changes locale
    std::setlocale(LC_NUMERIC, "C");

    RemoteKeyNormalizer keyNormalizer(&app);
    app.installEventFilter(&keyNormalizer);

    app.setApplicationName(QStringLiteral("jellyfin-tv"));
    app.setOrganizationName(QStringLiteral("jellyfin-tv"));
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/JellyfinTV/resources/jellyfin-tv.png")));
#ifdef Q_OS_LINUX
    app.setDesktopFileName(QStringLiteral("jellyfin-tv"));
#endif

    AppConfig config;
    ImageCache imageCache;
    JellyfinClient client(&config, &imageCache);
    PresetManager presets;
    PlaybackController playback(&config, &client, &presets);
    DisplayModeController displayMode(&config);
    LosslessScalingController losslessScaling(&config);
    AiModelManager aiModels(&config);
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    MprisController mpris(&playback);
#endif
    QObject::connect(&displayMode, &DisplayModeController::modeSwitched,
                     &playback, &PlaybackController::handleDisplayModeSwitched);
    QObject::connect(&displayMode, &DisplayModeController::modeReadyNoSwitch,
                     &playback, &PlaybackController::handleDisplayModeNoSwitch);

    qmlRegisterType<MpvPlayerItem>("JellyfinTV", 1, 0, "MpvPlayerItem");

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("AppConfig"), &config);
    engine.rootContext()->setContextProperty(QStringLiteral("ImageCache"), &imageCache);
    engine.rootContext()->setContextProperty(QStringLiteral("Jellyfin"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("Presets"), &presets);
    engine.rootContext()->setContextProperty(QStringLiteral("Playback"), &playback);
    engine.rootContext()->setContextProperty(QStringLiteral("DisplayMode"), &displayMode);
    engine.rootContext()->setContextProperty(QStringLiteral("LosslessScaling"), &losslessScaling);
    engine.rootContext()->setContextProperty(QStringLiteral("AiModels"), &aiModels);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, []() {
        QCoreApplication::exit(1);
    }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/JellyfinTV/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
#ifdef Q_OS_WIN
        const QString detail = g_lastErrorMessage.isEmpty()
                                   ? QStringLiteral("Failed to load QML root object.")
                                   : g_lastErrorMessage;
        const QString text = QStringLiteral("jellyfin-tv failed to initialize UI:\n\n%1\n\nSee log: %2")
                                 .arg(detail, QDir::toNativeSeparators(windowsLogPath()));
        MessageBoxW(nullptr, reinterpret_cast<LPCWSTR>(text.utf16()), L"jellyfin-tv Error", MB_OK | MB_ICONERROR);
#endif
        return 1;
    }

    displayMode.start();
    playback.setDisplayModeAvailable(displayMode.isAvailable());
    client.initialize();

    return app.exec();
}
