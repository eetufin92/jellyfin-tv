#pragma once

#include <QtGlobal>

#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME

#include "OnnxDirectMlEngine.hpp"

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
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

class MpvPlayerItem;

/// Desktop Windows x64 renderer supporting stock passthrough when AI is disabled,
/// and async ONNX Runtime + DirectML frame generation (RIFE / distilDRBA) and/or
/// AI upscaling (AnimeJaNai / Ani4Kv2 / UAI) when enabled.
class WinAiRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit WinAiRenderer(MpvPlayerItem *item, mpv_handle *mpv);
    ~WinAiRenderer() override;

    void synchronize(QQuickFramebufferObject *item) override;
    void render() override;
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override;

private:
    struct CapturedFrame {
        std::vector<uint8_t> rgba;
        int width = 0;
        int height = 0;
        uint64_t seq = 0;
        double dtMs = 41.67;
        QString fgModel;
        int fgMult = 2;
        QString upModel;
    };

    struct ProcessedGroup {
        uint64_t seq = 0;
        int width = 0;
        int height = 0;
        double dtMs = 41.67;
        double infMs = 0.0;
        double gpuMs = 0.0;
        float midDiffPct = 0.0f;
        bool sceneCut = false;
        std::vector<std::vector<uint8_t>> frames;
    };

    struct CallbackCtx {
        QPointer<MpvPlayerItem> item;
        std::atomic<bool> alive{true};
    };
    static void onMpvUpdate(void *ctx);

    void startWorker();
    void stopWorker();
    void workerLoop();
    void enqueueCapturedFrame(std::vector<uint8_t> &&rgba, int w, int h, double dtMs);

    bool ensureGlResources(const QSize &capSize, QOpenGLFunctions *gl);
    void destroyGlResources(QOpenGLFunctions *gl);
    void renderPassthrough(QOpenGLFramebufferObject *targetFbo);
    void drawTextureFit(QOpenGLFunctions *gl, QOpenGLFramebufferObject *targetFbo,
                        GLuint texId, int texW, int texH);
    void publishStats(int outW, int outH, int srcW, int srcH);

    QPointer<MpvPlayerItem> m_item;
    mpv_handle *m_mpv = nullptr;
    mpv_render_context *m_mpvGl = nullptr;
    std::shared_ptr<CallbackCtx> m_cbCtx;

    // Synced state
    bool m_paused = false;
    bool m_mediaLoaded = false;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    double m_containerFps = 0.0;
    double m_displayHz = 60.0;
    QString m_fgModel;
    int m_fgMult = 2;
    QString m_upModel;

    // GL state
    std::unique_ptr<QOpenGLFramebufferObject> m_captureFbo;
    QSize m_captureSize;
    std::unique_ptr<QOpenGLShaderProgram> m_blitProg;
    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};
    GLuint m_tex[4] = {0, 0, 0, 0};
    int m_slotAllocW[4] = {0, 0, 0, 0};
    int m_slotAllocH[4] = {0, 0, 0, 0};
    int m_texW = 0;
    int m_texH = 0;
    int m_uploadedCount = 0;
    bool m_uploadedCut = false;
    uint64_t m_uploadedSeq = 0;
    std::vector<uint8_t> m_readBuf;

    // Async Dual-PBO readback
    GLuint m_pbo[2] = {0, 0};
    bool m_pboValid[2] = {false, false};
    int m_pboIdx = 0;
    size_t m_pboBytes = 0;
    QSize m_pboSize;
    double m_pboDtMs[2] = {41.67, 41.67};
    bool m_pboFailed = false;

    // Timing & capture tracking
    QElapsedTimer m_mpvTimer;
    QElapsedTimer m_displayTimer;
    QElapsedTimer m_statTimer;
    QElapsedTimer m_renderExitTimer;
    uint64_t m_captureSeq = 0;
    double m_estIntervalMs = 41.67;
    int m_statOutFrames = 0;
    int m_statMpvFrames = 0;
    int m_statTicks = 0;
    int m_statSwaps = 0;
    int64_t m_statRendNs = 0;
    int64_t m_statGapNs = 0;
    int m_statGapCount = 0;

    // Worker communication
    std::thread m_worker;
    std::atomic<bool> m_workerStop{false};
    std::mutex m_inMu;
    std::condition_variable m_inCv;
    std::deque<CapturedFrame> m_inQueue;

    std::mutex m_outMu;
    ProcessedGroup m_latestGroup;
    QString m_workerError;
    QString m_workerBackend;
    double m_lastInfMs = 0.0;
    double m_lastGpuMs = 0.0;
    float m_lastMidDiffPct = 0.0f;
};

#endif // JELLYFIN_TV_HAS_ONNXRUNTIME
