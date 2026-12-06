#pragma once

#include <QtGlobal>

#ifdef Q_OS_ANDROID

#include <QElapsedTimer>
#include <QOpenGLBuffer>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QPointer>
#include <QQuickFramebufferObject>
#include <QSize>
#include <QString>

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <atomic>
#include <memory>

class MpvPlayerItem;

/// Custom OpenGL ES 3.0 renderer for Android supporting passthrough mpv rendering
/// as well as GPU motion-compensated 2x / Display-Hz frame generation.
class AndroidFrameGenRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit AndroidFrameGenRenderer(MpvPlayerItem *item, mpv_handle *mpv);
    ~AndroidFrameGenRenderer() override;

    void synchronize(QQuickFramebufferObject *item) override;
    void render() override;
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override;

private:
    bool ensureGlPipeline(const QSize &targetSize, QOpenGLFunctions *gl);
    void destroyGlPipeline();
    void renderPassthrough(QOpenGLFramebufferObject *targetFbo, bool nonBlocking);
    void runOpticalFlowPasses(QOpenGLFunctions *gl, const QSize &flowSize);
    void renderWarpedFrame(QOpenGLFunctions *gl, QOpenGLFramebufferObject *targetFbo, float alpha);
    void blitTexture(QOpenGLFunctions *gl, QOpenGLFramebufferObject *targetFbo, GLuint texId);
    void drawFullscreenQuad(QOpenGLFunctions *gl);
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

    // GL resources
    bool m_glInitAttempted = false;
    bool m_glReady = false;
    QSize m_pipelineSize;
    QSize m_srcSize;
    QSize m_flowSize;

    std::unique_ptr<QOpenGLFramebufferObject> m_srcFbo[2];
    std::unique_ptr<QOpenGLFramebufferObject> m_midFbo;
    std::unique_ptr<QOpenGLFramebufferObject> m_lumaFbo[2];
    std::unique_ptr<QOpenGLFramebufferObject> m_flowFbo;
    std::unique_ptr<QOpenGLFramebufferObject> m_flowSmoothFbo;

    std::unique_ptr<QOpenGLShaderProgram> m_lumaProg;
    std::unique_ptr<QOpenGLShaderProgram> m_flowProg;
    std::unique_ptr<QOpenGLShaderProgram> m_smoothProg;
    std::unique_ptr<QOpenGLShaderProgram> m_warpProg;
    std::unique_ptr<QOpenGLShaderProgram> m_blitProg;

    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};

    // Frame pair & pacing state
    int m_currIdx = 0;
    bool m_hasCurr = false;
    bool m_hasPrev = false;
    bool m_pairValid = false;
    bool m_midValid = false;
    QElapsedTimer m_frameTimer;
    QElapsedTimer m_mpvUpdateTimer;
    double m_estIntervalMs = 41.67;

    // Live diagnostics
    QString m_glStatus = QStringLiteral("Init");
    QString m_bypassReason;
    QElapsedTimer m_statTimer;
    int m_statOutFrames = 0;
    int m_statMpvFrames = 0;
    int m_statWarpedFrames = 0;
};

#endif // Q_OS_ANDROID
