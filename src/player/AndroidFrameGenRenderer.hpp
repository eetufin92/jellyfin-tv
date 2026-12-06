#pragma once

#include <QtGlobal>

#ifdef Q_OS_ANDROID

#include <QElapsedTimer>
#include <QOpenGLFramebufferObject>
#include <QPointer>
#include <QQuickFramebufferObject>
#include <QString>

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <atomic>
#include <memory>

class MpvPlayerItem;

/// Lightweight Android renderer supporting native passthrough as well as VSync-driven
/// mpv display-resample / tscale temporal cadence smoothing.
class AndroidFrameGenRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit AndroidFrameGenRenderer(MpvPlayerItem *item, mpv_handle *mpv);
    ~AndroidFrameGenRenderer() override;

    void synchronize(QQuickFramebufferObject *item) override;
    void render() override;
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override;

private:
    void renderPassthrough(QOpenGLFramebufferObject *targetFbo, bool nonBlocking);
    void publishStats();

    struct CallbackCtx {
        QPointer<MpvPlayerItem> item;
        std::atomic<bool> alive{true};
    };
    static void onMpvUpdate(void *ctx);

    QPointer<MpvPlayerItem> m_item;
    mpv_handle *m_mpv = nullptr;
    mpv_render_context *m_mpvGl = nullptr;
    std::shared_ptr<CallbackCtx> m_cbCtx;

    // Synchronized state from GUI thread
    QString m_mode = QStringLiteral("off");
    bool m_paused = false;
    bool m_mediaLoaded = false;
    double m_containerFps = 0.0;
    double m_screenHz = 60.0;

    // Live diagnostics
    QElapsedTimer m_statTimer;
    int m_statOutFrames = 0;
    int m_statMpvFrames = 0;
};

#endif // Q_OS_ANDROID
