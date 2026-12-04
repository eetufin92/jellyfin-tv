#include "core/AppConfig.hpp"
#include "core/ImageCache.hpp"
#include "core/JellyfinClient.hpp"
#include "player/MpvPlayerItem.hpp"
#include "player/PlaybackController.hpp"
#include "player/PresetManager.hpp"
#include "system/DisplayModeController.hpp"
#include "system/LosslessScalingController.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QUrl>

#include <clocale>

namespace {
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

    QGuiApplication app(argc, argv);
    // Required by libmpv after QGuiApplication changes locale
    std::setlocale(LC_NUMERIC, "C");

    RemoteKeyNormalizer keyNormalizer(&app);
    app.installEventFilter(&keyNormalizer);

    app.setApplicationName(QStringLiteral("jellyfin-tv"));
    app.setOrganizationName(QStringLiteral("jellyfin-tv"));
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

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, []() {
        QCoreApplication::exit(1);
    }, Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/JellyfinTV/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    displayMode.start();
    playback.setDisplayModeAvailable(displayMode.isAvailable());
    client.initialize();

    return app.exec();
}
