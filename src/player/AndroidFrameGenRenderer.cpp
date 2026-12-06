#include "AndroidFrameGenRenderer.hpp"

#ifdef Q_OS_ANDROID

#include "MpvPlayerItem.hpp"

#include <QOpenGLContext>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>

namespace {

void *getProcAddressMpv(void *, const char *name)
{
    QOpenGLContext *glctx = QOpenGLContext::currentContext();
    if (!glctx) return nullptr;
    return reinterpret_cast<void *>(glctx->getProcAddress(QByteArray(name)));
}

} // namespace

void AndroidFrameGenRenderer::onMpvUpdate(void *ctx)
{
    auto *cb = static_cast<CallbackCtx *>(ctx);
    if (!cb || !cb->alive.load(std::memory_order_acquire) || !cb->item) {
        return;
    }
    QMetaObject::invokeMethod(cb->item, &MpvPlayerItem::onMpvFrameNeedsRender, Qt::QueuedConnection);
}

AndroidFrameGenRenderer::AndroidFrameGenRenderer(MpvPlayerItem *item, mpv_handle *mpv)
    : m_item(item)
    , m_mpv(mpv)
    , m_cbCtx(std::make_shared<CallbackCtx>())
{
    m_cbCtx->item = item;
    if (m_item && m_item->window()) {
        m_item->window()->setPersistentSceneGraph(true);
    }
}

AndroidFrameGenRenderer::~AndroidFrameGenRenderer()
{
    if (m_cbCtx) {
        m_cbCtx->alive.store(false, std::memory_order_release);
    }
    if (m_item) {
        m_item->setFrameGenLoopActive(false);
    }
    if (m_mpvGl) {
        mpv_render_context_set_update_callback(m_mpvGl, nullptr, nullptr);
        mpv_render_context_free(m_mpvGl);
        m_mpvGl = nullptr;
    }
}

void AndroidFrameGenRenderer::renderPassthrough(QOpenGLFramebufferObject *targetFbo, bool nonBlocking)
{
    mpv_opengl_fbo mpfbo{
        static_cast<int>(targetFbo->handle()),
        targetFbo->width(),
        targetFbo->height(),
        0,
    };
    int flipY = 0;
    int blockForTarget = nonBlocking ? 0 : 1;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {nonBlocking ? MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME : MPV_RENDER_PARAM_INVALID,
         nonBlocking ? &blockForTarget : nullptr},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    mpv_render_context_render(m_mpvGl, params);
}

void AndroidFrameGenRenderer::synchronize(QQuickFramebufferObject *item)
{
    auto *pItem = qobject_cast<MpvPlayerItem *>(item);
    if (!pItem) return;
    m_mode = pItem->frameGenMode();
    m_paused = pItem->paused();
    m_mediaLoaded = pItem->mediaLoaded();
    m_containerFps = pItem->containerFps();
    m_screenHz = pItem->displayRefreshHz();
}

void AndroidFrameGenRenderer::publishStats()
{
    if (!m_item) return;
    if (!m_statTimer.isValid()) {
        m_statTimer.start();
        return;
    }
    const qint64 elapsedMs = m_statTimer.elapsed();
    if (elapsedMs < 500) return;

    const double secs = static_cast<double>(elapsedMs) / 1000.0;
    const int outFps = qRound(m_statOutFrames / secs);
    const int mpvFps = qRound(m_statMpvFrames / secs);

    m_statOutFrames = 0;
    m_statMpvFrames = 0;
    m_statTimer.restart();

    const QString summary = (m_mode == QStringLiteral("off"))
                                ? QStringLiteral("Off | %1Hz").arg(qRound(m_screenHz))
                                : QStringLiteral("%1 | %2Hz | Vid %3 | Out %4 (mpv %5)")
                                      .arg(m_mode)
                                      .arg(qRound(m_screenHz))
                                      .arg(m_containerFps > 0.0 ? QString::number(m_containerFps, 'f', 1) : QStringLiteral("?"))
                                      .arg(outFps)
                                      .arg(mpvFps);

    QPointer<MpvPlayerItem> safeItem = m_item;
    if (safeItem) {
        QMetaObject::invokeMethod(safeItem, [safeItem, summary]() {
            if (safeItem) safeItem->setFrameGenStats(summary);
        }, Qt::QueuedConnection);
    }
}

void AndroidFrameGenRenderer::render()
{
    if (!m_mpvGl) return;
    QOpenGLFramebufferObject *targetFbo = framebufferObject();
    if (!targetFbo) return;

    const bool useTscale = m_mode.startsWith(QStringLiteral("tscale-"));
    const uint64_t updateFlags = mpv_render_context_update(m_mpvGl);
    if (updateFlags & MPV_RENDER_UPDATE_FRAME) {
        m_statMpvFrames++;
    }
    m_statOutFrames++;

    if (m_item) {
        m_item->setFrameGenLoopActive(useTscale && !m_paused && m_mediaLoaded);
    }

    renderPassthrough(targetFbo, useTscale);
    if (useTscale) {
        mpv_render_context_report_swap(m_mpvGl);
    }

    publishStats();
    QQuickOpenGLUtils::resetOpenGLState();
}

QOpenGLFramebufferObject *AndroidFrameGenRenderer::createFramebufferObject(const QSize &size)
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
        mpv_render_context_set_update_callback(m_mpvGl, &AndroidFrameGenRenderer::onMpvUpdate, m_cbCtx.get());
        QPointer<MpvPlayerItem> safeItem = m_item;
        if (safeItem) {
            QMetaObject::invokeMethod(safeItem, &MpvPlayerItem::onRendererReady, Qt::QueuedConnection);
        }
    }
    return QQuickFramebufferObject::Renderer::createFramebufferObject(size);
}

#endif // Q_OS_ANDROID
