#include "WinAiRenderer.hpp"

#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME

#include "MpvPlayerItem.hpp"

#include <QFileInfo>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObjectFormat>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QSurfaceFormat>

#include <algorithm>
#include <cmath>
#include <cstring>

#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_PACK_ALIGNMENT
#define GL_PACK_ALIGNMENT 0x0D05
#endif
#ifndef GL_UNPACK_ALIGNMENT
#define GL_UNPACK_ALIGNMENT 0x0CF5
#endif
#ifndef GL_PIXEL_PACK_BUFFER
#define GL_PIXEL_PACK_BUFFER 0x88EB
#endif
#ifndef GL_STREAM_READ
#define GL_STREAM_READ 0x88E1
#endif
#ifndef GL_MAP_READ_BIT
#define GL_MAP_READ_BIT 0x0001
#endif

namespace {

void *getProcAddressMpv(void *, const char *name)
{
    QOpenGLContext *glctx = QOpenGLContext::currentContext();
    if (!glctx) return nullptr;
    return reinterpret_cast<void *>(glctx->getProcAddress(QByteArray(name)));
}

const char *kQuadVert150 = R"(#version 150
in vec2 aPos;
in vec2 aUv;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

const char *kQuadFrag150 = R"(#version 150
uniform sampler2D uTex;
in vec2 vUv;
out vec4 fragColor;
void main() {
    fragColor = texture(uTex, vUv);
}
)";

const char *kQuadVert120 = R"(#version 120
attribute vec2 aPos;
attribute vec2 aUv;
varying vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

const char *kQuadFrag120 = R"(#version 120
uniform sampler2D uTex;
varying vec2 vUv;
void main() {
    gl_FragColor = texture2D(uTex, vUv);
}
)";

float computeStridedMad(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, int w, int h)
{
    if (a.size() != b.size() || a.size() < static_cast<size_t>(w) * h * 4) return 0.0f;
    uint64_t sum = 0;
    uint64_t count = 0;
    for (int y = 0; y < h; y += 8) {
        const size_t rowOff = static_cast<size_t>(y) * w * 4;
        for (int x = 0; x < w; x += 8) {
            const size_t idx = rowOff + static_cast<size_t>(x) * 4;
            sum += static_cast<uint64_t>(std::abs(static_cast<int>(a[idx]) - static_cast<int>(b[idx])));
            sum += static_cast<uint64_t>(std::abs(static_cast<int>(a[idx + 1]) - static_cast<int>(b[idx + 1])));
            sum += static_cast<uint64_t>(std::abs(static_cast<int>(a[idx + 2]) - static_cast<int>(b[idx + 2])));
            count += 3;
        }
    }
    return count > 0 ? (static_cast<float>(sum) / (static_cast<float>(count) * 255.0f)) : 0.0f;
}

} // namespace

void WinAiRenderer::onMpvUpdate(void *ctx)
{
    auto *cb = static_cast<CallbackCtx *>(ctx);
    if (!cb || !cb->alive.load(std::memory_order_acquire) || !cb->item) {
        return;
    }
    QMetaObject::invokeMethod(cb->item, &MpvPlayerItem::onMpvFrameNeedsRender, Qt::QueuedConnection);
}

WinAiRenderer::WinAiRenderer(MpvPlayerItem *item, mpv_handle *mpv)
    : m_item(item)
    , m_mpv(mpv)
    , m_cbCtx(std::make_shared<CallbackCtx>())
{
    m_cbCtx->item = item;
    startWorker();
}

WinAiRenderer::~WinAiRenderer()
{
    if (m_cbCtx) {
        m_cbCtx->alive.store(false, std::memory_order_release);
    }
    stopWorker();
    if (m_mpvGl) {
        mpv_render_context_set_update_callback(m_mpvGl, nullptr, nullptr);
        mpv_render_context_free(m_mpvGl);
        m_mpvGl = nullptr;
    }
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    destroyGlResources(ctx ? ctx->functions() : nullptr);
}

void WinAiRenderer::startWorker()
{
    if (m_worker.joinable()) return;
    m_workerStop.store(false, std::memory_order_release);
    m_worker = std::thread(&WinAiRenderer::workerLoop, this);
}

void WinAiRenderer::stopWorker()
{
    m_workerStop.store(true, std::memory_order_release);
    m_inCv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void WinAiRenderer::enqueueCapturedFrame(std::vector<uint8_t> &&rgba, int w, int h, double dtMs)
{
    CapturedFrame cf;
    cf.rgba = std::move(rgba);
    cf.width = w;
    cf.height = h;
    cf.seq = ++m_captureSeq;
    cf.dtMs = std::clamp(dtMs, 11.0, 65.0);
    cf.fgModel = m_fgModel;
    cf.fgMult = m_fgMult;
    cf.upModel = m_upModel;

    {
        std::lock_guard<std::mutex> ilk(m_inMu);
        while (m_inQueue.size() >= 2) {
            m_inQueue.pop_front();
        }
        m_inQueue.push_back(std::move(cf));
    }
    m_inCv.notify_one();
}

void WinAiRenderer::workerLoop()
{
    OnnxDirectMlEngine fgEngine;
    OnnxDirectMlEngine upEngine;
    QString lastFailedFgModel;
    QString lastFailedUpModel;
    std::deque<CapturedFrame> ring;

    while (!m_workerStop.load(std::memory_order_acquire)) {
        CapturedFrame cap;
        {
            std::unique_lock<std::mutex> lk(m_inMu);
            m_inCv.wait(lk, [&]() {
                return m_workerStop.load(std::memory_order_acquire) || !m_inQueue.empty();
            });
            if (m_workerStop.load(std::memory_order_acquire)) break;
            cap = std::move(m_inQueue.front());
            m_inQueue.pop_front();
        }

        QString err;
        if (cap.fgModel.isEmpty()) {
            if (fgEngine.isLoaded()) fgEngine.unload();
            lastFailedFgModel.clear();
        } else if (fgEngine.loadedPath() != cap.fgModel && lastFailedFgModel != cap.fgModel) {
            if (!fgEngine.loadModel(cap.fgModel, &err)) {
                lastFailedFgModel = cap.fgModel;
                std::lock_guard<std::mutex> olk(m_outMu);
                m_workerError = err;
            } else {
                lastFailedFgModel.clear();
                std::lock_guard<std::mutex> olk(m_outMu);
                m_workerError.clear();
                m_workerBackend = fgEngine.backendTag();
            }
        }

        if (cap.upModel.isEmpty()) {
            if (upEngine.isLoaded()) upEngine.unload();
            lastFailedUpModel.clear();
        } else if (upEngine.loadedPath() != cap.upModel && lastFailedUpModel != cap.upModel) {
            if (!upEngine.loadModel(cap.upModel, &err)) {
                lastFailedUpModel = cap.upModel;
                std::lock_guard<std::mutex> olk(m_outMu);
                m_workerError = err;
            } else {
                lastFailedUpModel.clear();
                std::lock_guard<std::mutex> olk(m_outMu);
                m_workerError.clear();
                m_workerBackend = upEngine.backendTag();
            }
        }

        if (!ring.empty() && (ring.back().width != cap.width || ring.back().height != cap.height)) {
            ring.clear();
        }
        ring.push_back(std::move(cap));
        if (ring.size() > 4) {
            ring.pop_front();
        }

        const CapturedFrame &latest = ring.back();
        const int srcW = latest.width;
        const int srcH = latest.height;

        QElapsedTimer infTimer;
        infTimer.start();

        ProcessedGroup group;
        group.seq = latest.seq;
        group.dtMs = latest.dtMs;
        group.width = srcW;
        group.height = srcH;

        const bool runFg = fgEngine.isLoaded();
        const bool runUp = upEngine.isLoaded();

        if (!runFg && !runUp) {
            group.frames.push_back(latest.rgba);
        } else if (!runFg && runUp) {
            std::vector<uint8_t> upOut;
            int outW = srcW, outH = srcH;
            if (upEngine.runUpscale(latest.rgba.data(), srcW, srcH, upOut, outW, outH, &err)) {
                group.gpuMs += upEngine.lastRunMs();
                group.width = outW;
                group.height = outH;
                group.frames.push_back(std::move(upOut));
            } else {
                group.frames.push_back(latest.rgba);
                std::lock_guard<std::mutex> olk(m_outMu);
                m_workerError = err;
            }
        } else {
            // Frame generation active (RIFE C=7 or distilDRBA C=14)
            if (ring.size() < 2) {
                if (runUp) {
                    std::vector<uint8_t> upOut;
                    int outW = srcW, outH = srcH;
                    if (upEngine.runUpscale(latest.rgba.data(), srcW, srcH, upOut, outW, outH, &err)) {
                        group.gpuMs += upEngine.lastRunMs();
                        group.width = outW;
                        group.height = outH;
                        group.frames.push_back(std::move(upOut));
                    } else {
                        group.frames.push_back(latest.rgba);
                    }
                } else {
                    group.frames.push_back(latest.rgba);
                }
            } else {
                const bool hasLookahead = (ring.size() >= 4 && fgEngine.kind() == OnnxDirectMlEngine::ModelKind::Drba);
                const CapturedFrame &prevPrevF = hasLookahead
                                                     ? ring[ring.size() - 4]
                                                     : ((ring.size() >= 3) ? ring[ring.size() - 3] : ring[ring.size() - 2]);
                const CapturedFrame &prevF = hasLookahead ? ring[ring.size() - 3] : ring[ring.size() - 2];
                const CapturedFrame &currF = hasLookahead ? ring[ring.size() - 2] : ring[ring.size() - 1];
                const CapturedFrame &nextF = ring[ring.size() - 1];
                const float mad = computeStridedMad(prevF.rgba, currF.rgba, srcW, srcH);
                const bool isCut = (mad > 0.22f);
                group.sceneCut = isCut;

                std::vector<std::vector<uint8_t>> stageFrames;
                stageFrames.push_back(prevF.rgba);

                if (!isCut) {
                    const int mult = std::clamp(currF.fgMult, 2, 4);
                    std::vector<float> ts;
                    ts.reserve(mult - 1);
                    for (int k = 1; k < mult; ++k) {
                        ts.push_back(static_cast<float>(k) / static_cast<float>(mult));
                    }
                    std::vector<std::vector<uint8_t>> mids;
                    bool ok = false;
                    if (fgEngine.kind() == OnnxDirectMlEngine::ModelKind::Drba) {
                        ok = fgEngine.runDrbaBatch(prevPrevF.rgba.data(), prevF.rgba.data(),
                                                   currF.rgba.data(), nextF.rgba.data(),
                                                   srcW, srcH, ts, mids, &err);
                    } else {
                        ok = fgEngine.runRifeBatch(prevF.rgba.data(), currF.rgba.data(),
                                                   srcW, srcH, ts, mids, &err);
                    }
                    if (ok && !mids.empty()) {
                        group.gpuMs += fgEngine.lastRunMs();
                        group.midDiffPct = computeStridedMad(prevF.rgba, mids.front(), srcW, srcH) * 100.0f;
                        for (auto &m : mids) {
                            stageFrames.push_back(std::move(m));
                        }
                    } else if (!err.isEmpty()) {
                        std::lock_guard<std::mutex> olk(m_outMu);
                        m_workerError = err;
                    }
                }

                if (runUp) {
                    for (auto &sf : stageFrames) {
                        std::vector<uint8_t> upOut;
                        int outW = srcW, outH = srcH;
                        if (upEngine.runUpscale(sf.data(), srcW, srcH, upOut, outW, outH, &err)) {
                            group.gpuMs += upEngine.lastRunMs();
                            group.width = outW;
                            group.height = outH;
                            group.frames.push_back(std::move(upOut));
                        } else {
                            group.frames.push_back(std::move(sf));
                            if (!err.isEmpty()) {
                                std::lock_guard<std::mutex> olk(m_outMu);
                                m_workerError = err;
                            }
                        }
                    }
                } else {
                    group.frames = std::move(stageFrames);
                }
            }
        }

        group.infMs = static_cast<double>(infTimer.nsecsElapsed()) / 1e6;

        {
            std::lock_guard<std::mutex> olk(m_outMu);
            m_lastInfMs = group.infMs;
            m_lastGpuMs = group.gpuMs;
            m_lastMidDiffPct = group.midDiffPct;
            m_latestGroup = std::move(group);
        }
        if (m_item) {
            QMetaObject::invokeMethod(m_item, &MpvPlayerItem::onMpvFrameNeedsRender, Qt::QueuedConnection);
        }
    }
}

bool WinAiRenderer::ensureGlResources(const QSize &capSize, QOpenGLFunctions *gl)
{
    if (!gl) return false;
    if (!m_captureFbo || m_captureSize != capSize) {
        QOpenGLFramebufferObjectFormat fmt;
        fmt.setAttachment(QOpenGLFramebufferObject::NoAttachment);
        fmt.setTextureTarget(GL_TEXTURE_2D);
        fmt.setInternalTextureFormat(GL_RGBA8);
        m_captureFbo = std::make_unique<QOpenGLFramebufferObject>(capSize, fmt);
        m_captureSize = capSize;
        if (!m_captureFbo->isValid()) {
            m_captureFbo.reset();
            return false;
        }
    }

    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    QOpenGLExtraFunctions *glx = ctx ? ctx->extraFunctions() : nullptr;
    const bool pboSupported = !m_pboFailed && glx && (!ctx->isOpenGLES() || ctx->format().majorVersion() >= 3);
    if (pboSupported && (m_pbo[0] == 0 || m_pboSize != capSize)) {
        while (gl->glGetError() != GL_NO_ERROR) {}
        if (m_pbo[0] == 0) {
            glx->glGenBuffers(2, m_pbo);
        }
        m_pboSize = capSize;
        m_pboBytes = static_cast<size_t>(capSize.width()) * static_cast<size_t>(capSize.height()) * 4;
        for (int i = 0; i < 2; ++i) {
            glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[i]);
            glx->glBufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(m_pboBytes), nullptr, GL_STREAM_READ);
            m_pboValid[i] = false;
        }
        glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        m_pboIdx = 0;
        if (gl->glGetError() != GL_NO_ERROR) {
            glx->glDeleteBuffers(2, m_pbo);
            m_pbo[0] = m_pbo[1] = 0;
            m_pboFailed = true;
        }
    }

    if (!m_blitProg) {
        const bool gl3 = !ctx || ctx->format().majorVersion() >= 3;
        auto prog = std::make_unique<QOpenGLShaderProgram>();
        const char *vSrc = gl3 ? kQuadVert150 : kQuadVert120;
        const char *fSrc = gl3 ? kQuadFrag150 : kQuadFrag120;
        if (!prog->addShaderFromSourceCode(QOpenGLShader::Vertex, vSrc)
            || !prog->addShaderFromSourceCode(QOpenGLShader::Fragment, fSrc)) {
            return false;
        }
        prog->bindAttributeLocation("aPos", 0);
        prog->bindAttributeLocation("aUv", 1);
        if (!prog->link()) {
            return false;
        }
        m_blitProg = std::move(prog);
    }

    if (!m_vbo.isCreated()) {
        static const float kVerts[] = {
            -1.0f, -1.0f, 0.0f, 0.0f,
             1.0f, -1.0f, 1.0f, 0.0f,
            -1.0f,  1.0f, 0.0f, 1.0f,
             1.0f,  1.0f, 1.0f, 1.0f,
        };
        if (m_vao.create()) m_vao.bind();
        m_vbo.create();
        m_vbo.bind();
        m_vbo.allocate(kVerts, sizeof(kVerts));
        gl->glEnableVertexAttribArray(0);
        gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(0));
        gl->glEnableVertexAttribArray(1);
        gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(2 * sizeof(float)));
        m_vbo.release();
        if (m_vao.isCreated()) m_vao.release();
    }

    if (m_tex[0] == 0) {
        gl->glGenTextures(4, m_tex);
        for (int i = 0; i < 4; ++i) {
            gl->glBindTexture(GL_TEXTURE_2D, m_tex[i]);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        gl->glBindTexture(GL_TEXTURE_2D, 0);
    }

    return true;
}

void WinAiRenderer::destroyGlResources(QOpenGLFunctions *gl)
{
    m_captureFbo.reset();
    m_blitProg.reset();
    if (m_vao.isCreated()) m_vao.destroy();
    if (m_vbo.isCreated()) m_vbo.destroy();
    if (gl && m_tex[0] != 0) {
        gl->glDeleteTextures(4, m_tex);
    }
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    QOpenGLExtraFunctions *glx = ctx ? ctx->extraFunctions() : nullptr;
    if (glx && m_pbo[0] != 0) {
        glx->glDeleteBuffers(2, m_pbo);
    }
    for (int i = 0; i < 4; ++i) {
        m_tex[i] = 0;
        m_slotAllocW[i] = 0;
        m_slotAllocH[i] = 0;
    }
    m_pbo[0] = m_pbo[1] = 0;
    m_pboValid[0] = m_pboValid[1] = false;
    m_pboBytes = 0;
    m_pboSize = QSize();
    m_texW = 0;
    m_texH = 0;
    m_uploadedCount = 0;
    m_uploadedSeq = 0;
}

void WinAiRenderer::renderPassthrough(QOpenGLFramebufferObject *targetFbo)
{
    mpv_opengl_fbo mpfbo{
        static_cast<int>(targetFbo->handle()),
        targetFbo->width(),
        targetFbo->height(),
        0,
    };
    int flipY = 0;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    mpv_render_context_render(m_mpvGl, params);
}

void WinAiRenderer::drawTextureFit(QOpenGLFunctions *gl, QOpenGLFramebufferObject *targetFbo,
                                   GLuint texId, int texW, int texH)
{
    targetFbo->bind();
    const int winW = targetFbo->width();
    const int winH = targetFbo->height();

    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_SCISSOR_TEST);
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_CULL_FACE);
    gl->glViewport(0, 0, winW, winH);
    gl->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    gl->glClear(GL_COLOR_BUFFER_BIT);

    if (texW > 0 && texH > 0) {
        const QSize fitted = QSize(texW, texH).scaled(winW, winH, Qt::KeepAspectRatio);
        const int vx = (winW - fitted.width()) / 2;
        const int vy = (winH - fitted.height()) / 2;
        gl->glViewport(vx, vy, fitted.width(), fitted.height());
    }

    m_blitProg->bind();
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, texId);
    m_blitProg->setUniformValue("uTex", 0);
    if (m_vao.isCreated()) {
        m_vao.bind();
    } else {
        m_vbo.bind();
        gl->glEnableVertexAttribArray(0);
        gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(0));
        gl->glEnableVertexAttribArray(1);
        gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(2 * sizeof(float)));
    }
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    if (m_vao.isCreated()) m_vao.release();
    else m_vbo.release();
    m_blitProg->release();
    gl->glBindTexture(GL_TEXTURE_2D, 0);
}

void WinAiRenderer::publishStats(int outW, int outH, int srcW, int srcH)
{
    if (!m_item) return;
    if (!m_statTimer.isValid()) {
        m_statTimer.start();
        return;
    }
    const qint64 elapsed = m_statTimer.elapsed();
    if (elapsed < 500) return;

    const double secs = static_cast<double>(elapsed) / 1000.0;
    const int outFps = qRound(m_statOutFrames / secs);
    const int mpvFps = qRound(m_statMpvFrames / secs);
    const int tickFps = qRound(m_statTicks / secs);
    const int swapFps = qRound(m_statSwaps / secs);
    const double avgRendMs = (m_statOutFrames > 0) ? (static_cast<double>(m_statRendNs) / 1e6 / m_statOutFrames) : 0.0;
    const double avgGapMs = (m_statGapCount > 0) ? (static_cast<double>(m_statGapNs) / 1e6 / m_statGapCount) : 0.0;
    m_statOutFrames = 0;
    m_statMpvFrames = 0;
    m_statTicks = 0;
    m_statSwaps = 0;
    m_statRendNs = 0;
    m_statGapNs = 0;
    m_statGapCount = 0;
    m_statTimer.restart();

    QString errCopy;
    QString tagCopy;
    double infMs = 0.0;
    double gpuMs = 0.0;
    float midDiffPct = 0.0f;
    {
        std::lock_guard<std::mutex> olk(m_outMu);
        errCopy = m_workerError;
        tagCopy = m_workerBackend;
        infMs = m_lastInfMs;
        gpuMs = m_lastGpuMs;
        midDiffPct = m_lastMidDiffPct;
    }

    QStringList parts;
    if (!m_fgModel.isEmpty()) {
        parts.append(QStringLiteral("%1 (%2x)").arg(QFileInfo(m_fgModel).completeBaseName()).arg(m_fgMult));
    }
    if (!m_upModel.isEmpty()) {
        parts.append(QFileInfo(m_upModel).completeBaseName());
    }
    const int hzRounded = qRound(m_displayHz);
    QString summary = QStringLiteral("AI [%1]: %2 | %3x%4 -> %5x%6 | Out %7/%8Hz (mpv %9, tick %10, swp %11, r %12/g %13ms) | %14ms (GPU %15ms, diff %16%)")
                          .arg(tagCopy.isEmpty() ? QStringLiteral("DML") : tagCopy,
                               parts.join(QStringLiteral(" + ")))
                          .arg(srcW)
                          .arg(srcH)
                          .arg(outW)
                          .arg(outH)
                          .arg(outFps)
                          .arg(hzRounded)
                          .arg(mpvFps)
                          .arg(tickFps)
                          .arg(swapFps)
                          .arg(avgRendMs, 0, 'f', 1)
                          .arg(avgGapMs, 0, 'f', 1)
                          .arg(infMs, 0, 'f', 1)
                          .arg(gpuMs, 0, 'f', 1)
                          .arg(midDiffPct, 0, 'f', 1);
    if (!errCopy.isEmpty()) {
        summary += QStringLiteral(" | ERR: %1").arg(errCopy.left(70));
    }

    QPointer<MpvPlayerItem> safeItem = m_item;
    if (safeItem) {
        QMetaObject::invokeMethod(safeItem, [safeItem, summary]() {
            if (safeItem) safeItem->setWinAiStats(summary);
        }, Qt::QueuedConnection);
    }
}

void WinAiRenderer::synchronize(QQuickFramebufferObject *item)
{
    auto *pItem = qobject_cast<MpvPlayerItem *>(item);
    if (!pItem) return;
    m_paused = pItem->paused();
    m_mediaLoaded = pItem->mediaLoaded();
    m_videoWidth = pItem->videoWidth();
    m_videoHeight = pItem->videoHeight();
    m_containerFps = pItem->containerFps();
    m_fgModel = pItem->aiFrameGenModel();
    m_fgMult = pItem->aiFrameGenMultiplier();
    m_upModel = pItem->aiUpscaleModel();
    pItem->refreshDisplayHz();
    m_displayHz = pItem->displayRefreshHz();

    const bool aiWanted = !m_fgModel.isEmpty() || !m_upModel.isEmpty();
    pItem->setFrameGenLoopActive(aiWanted && m_mediaLoaded && !m_paused);
    m_statTicks += pItem->takeTickCount();
    m_statSwaps += pItem->takeSwapCount();
}

void WinAiRenderer::render()
{
    if (!m_mpvGl) return;
    QOpenGLFramebufferObject *targetFbo = framebufferObject();
    if (!targetFbo) return;

    if (m_renderExitTimer.isValid()) {
        m_statGapNs += m_renderExitTimer.nsecsElapsed();
        m_statGapCount++;
    }
    QElapsedTimer rendTimer;
    rendTimer.start();

    const bool aiWanted = !m_fgModel.isEmpty() || !m_upModel.isEmpty();
    const uint64_t updateFlags = mpv_render_context_update(m_mpvGl);
    const bool newMpvFrame = (updateFlags & MPV_RENDER_UPDATE_FRAME) != 0;

    if (!aiWanted || !m_mediaLoaded) {
        if (!aiWanted) {
            std::lock_guard<std::mutex> ilk(m_inMu);
            m_inQueue.clear();
            m_pboValid[0] = m_pboValid[1] = false;
        }
        renderPassthrough(targetFbo);
        QQuickOpenGLUtils::resetOpenGLState();
        m_renderExitTimer.restart();
        return;
    }

    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    QOpenGLFunctions *gl = ctx ? ctx->functions() : nullptr;

    QSize capSize(m_videoWidth > 0 ? m_videoWidth : targetFbo->width(),
                  m_videoHeight > 0 ? m_videoHeight : targetFbo->height());
    if (capSize.width() > 1920 || capSize.height() > 1080) {
        capSize = capSize.scaled(1920, 1080, Qt::KeepAspectRatio);
    }
    capSize = capSize.expandedTo(QSize(64, 64));

    if (!ensureGlResources(capSize, gl)) {
        renderPassthrough(targetFbo);
        QQuickOpenGLUtils::resetOpenGLState();
        m_renderExitTimer.restart();
        return;
    }

    m_statOutFrames++;

    if (newMpvFrame) {
        mpv_opengl_fbo mpfbo{
            static_cast<int>(m_captureFbo->handle()),
            m_captureFbo->width(),
            m_captureFbo->height(),
            0,
        };
        int flipY = 0;
        int noBlock = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
            {MPV_RENDER_PARAM_FLIP_Y, &flipY},
            {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &noBlock},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(m_mpvGl, params);

        const double dtMs = m_mpvTimer.isValid() ? (static_cast<double>(m_mpvTimer.nsecsElapsed()) / 1e6) : 41.67;
        const bool isDistinct = (m_captureSeq == 0 || dtMs >= 8.0);
        if (isDistinct) {
            m_mpvTimer.restart();
            m_statMpvFrames++;

            const int cw = m_captureFbo->width();
            const int ch = m_captureFbo->height();
            QOpenGLExtraFunctions *glx = ctx ? ctx->extraFunctions() : nullptr;
            const bool usePbo = !m_pboFailed && glx && m_pbo[0] != 0 && m_pboSize == capSize;

            if (usePbo) {
                const int readIdx = 1 - m_pboIdx;
                if (m_pboValid[readIdx]) {
                    glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[readIdx]);
                    const void *mapped = glx->glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
                                                               static_cast<GLsizeiptr>(m_pboBytes),
                                                               GL_MAP_READ_BIT);
                    if (mapped) {
                        std::vector<uint8_t> rgba(m_pboBytes);
                        std::memcpy(rgba.data(), mapped, m_pboBytes);
                        glx->glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
                        glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                        enqueueCapturedFrame(std::move(rgba), cw, ch, m_pboDtMs[readIdx]);
                    } else {
                        glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                        m_pboFailed = true;
                    }
                    m_pboValid[readIdx] = false;
                }

                m_captureFbo->bind();
                glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, m_pbo[m_pboIdx]);
                gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
                gl->glReadPixels(0, 0, cw, ch, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
                glx->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                m_pboDtMs[m_pboIdx] = std::clamp(dtMs, 11.0, 65.0);
                m_pboValid[m_pboIdx] = true;
                m_pboIdx = 1 - m_pboIdx;
            } else {
                const size_t bytes = static_cast<size_t>(cw) * static_cast<size_t>(ch) * 4;
                m_readBuf.resize(bytes);
                m_captureFbo->bind();
                gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
                gl->glReadPixels(0, 0, cw, ch, GL_RGBA, GL_UNSIGNED_BYTE, m_readBuf.data());
                std::vector<uint8_t> copyBuf = m_readBuf;
                enqueueCapturedFrame(std::move(copyBuf), cw, ch, dtMs);
            }
        }
    }

    // Pull latest completed AI output group if newer
    ProcessedGroup fresh;
    bool gotFresh = false;
    {
        std::lock_guard<std::mutex> olk(m_outMu);
        if (m_latestGroup.seq != 0 && m_latestGroup.seq != m_uploadedSeq && !m_latestGroup.frames.empty()) {
            fresh = std::move(m_latestGroup);
            m_latestGroup.seq = 0;
            gotFresh = true;
        }
    }

    if (gotFresh) {
        const int count = std::min(static_cast<int>(fresh.frames.size()), 4);
        m_texW = fresh.width;
        m_texH = fresh.height;
        m_uploadedCount = count;
        m_uploadedCut = fresh.sceneCut;
        m_uploadedSeq = fresh.seq;
        m_estIntervalMs = 0.7 * m_estIntervalMs + 0.3 * fresh.dtMs;
        m_displayTimer.restart();

        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        for (int i = 0; i < count; ++i) {
            gl->glBindTexture(GL_TEXTURE_2D, m_tex[i]);
            if (m_slotAllocW[i] != m_texW || m_slotAllocH[i] != m_texH) {
                gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_texW, m_texH, 0,
                                 GL_RGBA, GL_UNSIGNED_BYTE, fresh.frames[i].data());
                m_slotAllocW[i] = m_texW;
                m_slotAllocH[i] = m_texH;
            } else {
                gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_texW, m_texH,
                                    GL_RGBA, GL_UNSIGNED_BYTE, fresh.frames[i].data());
            }
        }
        gl->glBindTexture(GL_TEXTURE_2D, 0);
    }

    if (m_uploadedCount > 0 && m_texW > 0 && m_texH > 0) {
        int slot = 0;
        if (m_uploadedCount > 1 && !m_paused && !m_uploadedCut && m_displayTimer.isValid()) {
            const double elapsedMs = static_cast<double>(m_displayTimer.nsecsElapsed()) / 1e6;
            const double phase = elapsedMs / std::max(m_estIntervalMs, 11.0);
            slot = std::clamp(static_cast<int>(phase * m_uploadedCount), 0, m_uploadedCount - 1);
        }
        drawTextureFit(gl, targetFbo, m_tex[slot], m_texW, m_texH);
        m_statRendNs += rendTimer.nsecsElapsed();
        m_renderExitTimer.restart();
        publishStats(m_texW, m_texH, capSize.width(), capSize.height());
    } else {
        drawTextureFit(gl, targetFbo, m_captureFbo->texture(), capSize.width(), capSize.height());
        m_statRendNs += rendTimer.nsecsElapsed();
        m_renderExitTimer.restart();
        publishStats(capSize.width(), capSize.height(), capSize.width(), capSize.height());
    }

    QQuickOpenGLUtils::resetOpenGLState();
}

QOpenGLFramebufferObject *WinAiRenderer::createFramebufferObject(const QSize &size)
{
    if (!m_mpvGl && m_mpv) {
        mpv_opengl_init_params glInit{getProcAddressMpv, nullptr};
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
            {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        const int res = mpv_render_context_create(&m_mpvGl, m_mpv, params);
        if (res < 0) {
            qFatal("failed to initialize mpv GL context");
        }
        mpv_render_context_set_update_callback(m_mpvGl, &WinAiRenderer::onMpvUpdate, m_cbCtx.get());
        QPointer<MpvPlayerItem> safeItem = m_item;
        if (safeItem) {
            QMetaObject::invokeMethod(safeItem, &MpvPlayerItem::onRendererReady, Qt::QueuedConnection);
        }
    }
    return QQuickFramebufferObject::Renderer::createFramebufferObject(size);
}

#endif // JELLYFIN_TV_HAS_ONNXRUNTIME
