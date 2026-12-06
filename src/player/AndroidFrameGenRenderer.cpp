#include "AndroidFrameGenRenderer.hpp"

#ifdef Q_OS_ANDROID

#include "MpvPlayerItem.hpp"

#include <QOpenGLContext>
#include <QOpenGLFramebufferObjectFormat>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QVector2D>

#include <algorithm>
#include <cmath>

#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace {

void *getProcAddressMpv(void *, const char *name)
{
    QOpenGLContext *glctx = QOpenGLContext::currentContext();
    if (!glctx) return nullptr;
    return reinterpret_cast<void *>(glctx->getProcAddress(QByteArray(name)));
}

QString shaderPrefix()
{
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    if (ctx && ctx->isOpenGLES()) {
        return QStringLiteral("#version 300 es\nprecision highp float;\n");
    }
    return QStringLiteral("#version 150\n");
}

const char *kVertSrc = R"(
in vec2 aPos;
in vec2 aUv;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

// Pass 1: Fast 5-tap pre-filtered luminance + centered gradients
const char *kLumaFragSrc = R"(
uniform sampler2D uTex;
uniform vec2 uTexel;
in vec2 vUv;
out vec4 fragColor;

float lum(vec2 uv) {
    return dot(texture(uTex, clamp(uv, 0.0, 1.0)).rgb, vec3(0.299, 0.587, 0.114));
}

void main() {
    float c = lum(vUv);
    float l = lum(vUv - vec2(uTexel.x, 0.0));
    float r = lum(vUv + vec2(uTexel.x, 0.0));
    float d = lum(vUv - vec2(0.0, uTexel.y));
    float u = lum(vUv + vec2(0.0, uTexel.y));
    float avg = (c + l + r + d + u) * 0.2;
    float gx = r - l;
    float gy = u - d;
    fragColor = vec4(avg, clamp(gx * 0.5 + 0.5, 0.0, 1.0), clamp(gy * 0.5 + 0.5, 0.0, 1.0), 1.0);
}
)";

// Pass 2: Fast symmetric diamond/hierarchical block matching (+/-5 flow texels, half-texel precision)
const char *kFlowFragSrc = R"(
uniform sampler2D uPrevLuma;
uniform sampler2D uCurrLuma;
uniform vec2 uFlowTexel;
uniform vec2 uMaxFlowUv;
in vec2 vUv;
out vec4 fragColor;

float patchCost(vec2 offsetTexels) {
    vec2 halfDu = 0.5 * offsetTexels * uFlowTexel;
    vec3 p0 = texture(uPrevLuma, clamp(vUv - halfDu, 0.0, 1.0)).rgb;
    vec3 c0 = texture(uCurrLuma, clamp(vUv + halfDu, 0.0, 1.0)).rgb;
    vec3 d0 = abs(p0 - c0);
    float cost = (d0.r + 0.4 * (d0.g + d0.b)) * 1.4;

    vec2 taps[4] = vec2[4](
        vec2(uFlowTexel.x, 0.0),
        vec2(-uFlowTexel.x, 0.0),
        vec2(0.0, uFlowTexel.y),
        vec2(0.0, -uFlowTexel.y)
    );
    for (int i = 0; i < 4; ++i) {
        vec3 p = texture(uPrevLuma, clamp(vUv + taps[i] - halfDu, 0.0, 1.0)).rgb;
        vec3 c = texture(uCurrLuma, clamp(vUv + taps[i] + halfDu, 0.0, 1.0)).rgb;
        vec3 d = abs(p - c);
        cost += d.r + 0.4 * (d.g + d.b);
    }
    return cost / 5.4 + 0.0005 * length(offsetTexels);
}

void main() {
    float zeroCost = patchCost(vec2(0.0, 0.0));
    float bestCost = zeroCost;
    vec2 bestOff = vec2(0.0, 0.0);

    // Stage 1: 3x3 at step 2 (+/-2) + 4 axial at step 4 (+/-4) -> full [-5..+5] coverage
    for (int y = -2; y <= 2; y += 2) {
        for (int x = -2; x <= 2; x += 2) {
            if (x == 0 && y == 0) continue;
            vec2 cand = vec2(float(x), float(y));
            float c = patchCost(cand);
            if (c < bestCost) {
                bestCost = c;
                bestOff = cand;
            }
        }
    }
    vec2 outer[4] = vec2[4](
        vec2(4.0, 0.0), vec2(-4.0, 0.0), vec2(0.0, 4.0), vec2(0.0, -4.0)
    );
    for (int i = 0; i < 4; ++i) {
        float c = patchCost(outer[i]);
        if (c < bestCost) {
            bestCost = c;
            bestOff = outer[i];
        }
    }

    // Stage 2: 3x3 step-1 refinement
    vec2 base1 = bestOff;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            if (x == 0 && y == 0) continue;
            vec2 cand = base1 + vec2(float(x), float(y));
            float c = patchCost(cand);
            if (c < bestCost) {
                bestCost = c;
                bestOff = cand;
            }
        }
    }

    // Stage 3: Half-texel refinement
    vec2 base2 = bestOff;
    vec2 halfTaps[4] = vec2[4](
        vec2(0.5, 0.0), vec2(-0.5, 0.0), vec2(0.0, 0.5), vec2(0.0, -0.5)
    );
    for (int i = 0; i < 4; ++i) {
        vec2 cand = base2 + halfTaps[i];
        float c = patchCost(cand);
        if (c < bestCost) {
            bestCost = c;
            bestOff = cand;
        }
    }

    if (!(bestCost + 0.004 < zeroCost && bestCost < zeroCost * 0.85)) {
        bestOff = vec2(0.0, 0.0);
        bestCost = zeroCost;
    }

    vec2 flowUv = bestOff * uFlowTexel;
    float relImprove = clamp((zeroCost - bestCost) / max(zeroCost, 0.015), 0.0, 1.0);
    float absQuality = clamp(1.0 - bestCost * 4.5, 0.0, 1.0);
    float conf = (bestOff == vec2(0.0, 0.0)) ? 0.0 : (relImprove * absQuality);
    vec2 enc = clamp(flowUv / (2.0 * uMaxFlowUv) + 0.5, 0.0, 1.0);
    fragColor = vec4(enc, conf, 1.0);
}
)";

// Pass 3: Edge-preserving bilateral spatial filter on midpoint motion field
const char *kSmoothFragSrc = R"(
uniform sampler2D uFlowTex;
uniform sampler2D uPrevLuma;
uniform sampler2D uCurrLuma;
uniform vec2 uFlowTexel;
in vec2 vUv;
out vec4 fragColor;

float midLuma(vec2 uv) {
    return 0.5 * (texture(uPrevLuma, uv).r + texture(uCurrLuma, uv).r);
}

void main() {
    float lumaC = midLuma(vUv);
    vec2 accFlow = vec2(0.0);
    float accConf = 0.0;
    float accW = 0.0;

    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 uv = clamp(vUv + vec2(float(x), float(y)) * uFlowTexel, 0.0, 1.0);
            vec3 f = texture(uFlowTex, uv).rgb;
            float lumaN = midLuma(uv);
            float spatialW = (x == 0 && y == 0) ? 1.5 : 1.0;
            float edgeW = exp(-abs(lumaC - lumaN) * 16.0);
            float w = spatialW * edgeW * (0.15 + 0.85 * f.b);
            accFlow += f.rg * w;
            accConf += f.b * (spatialW * edgeW);
            accW += w;
        }
    }

    vec2 outUv = (accW > 0.0001) ? (accFlow / accW) : texture(uFlowTex, vUv).rg;
    float outConf = clamp(accConf / 9.5, 0.0, 1.0);
    fragColor = vec4(outUv, outConf, 1.0);
}
)";

// Pass 4: Bidirectional motion-compensated warp + strict occlusion/scene-cut protection
const char *kWarpFragSrc = R"(
uniform sampler2D uPrevTex;
uniform sampler2D uCurrTex;
uniform sampler2D uFlowTex;
uniform vec2 uMaxFlowUv;
uniform float uAlpha;
in vec2 vUv;
out vec4 fragColor;

void main() {
    vec3 flowSample = texture(uFlowTex, vUv).rgb;
    vec2 flowUv = (flowSample.rg - 0.5) * (2.0 * uMaxFlowUv);
    float conf = flowSample.b;

    vec2 uvP = clamp(vUv - uAlpha * flowUv, 0.0, 1.0);
    vec2 uvC = clamp(vUv + (1.0 - uAlpha) * flowUv, 0.0, 1.0);

    vec3 warpP = texture(uPrevTex, uvP).rgb;
    vec3 warpC = texture(uCurrTex, uvC).rgb;
    vec3 origP = texture(uPrevTex, vUv).rgb;
    vec3 origC = texture(uCurrTex, vUv).rgb;

    float origDiff = length(origP - origC);
    float warpDiff = length(warpP - warpC);

    // Scene cut / large occlusion: avoid ghosting or smearing across cut
    if (origDiff > 0.55 && warpDiff > 0.32) {
        fragColor = vec4((uAlpha < 0.5) ? origP : origC, 1.0);
        return;
    }

    // Only warp pixels where tracking actually improved or cleanly matched alignment
    float improvement = clamp((origDiff - warpDiff + 0.03) / max(origDiff, 0.06), 0.0, 1.0);
    float warpQuality = conf * smoothstep(0.26, 0.04, warpDiff) * improvement;

    vec3 warpedBlend = mix(warpP, warpC, uAlpha);
    vec3 sharpOrig = (uAlpha < 0.5) ? origP : origC;
    vec3 fallback = mix(sharpOrig, mix(origP, origC, uAlpha), 0.25);

    fragColor = vec4(mix(fallback, warpedBlend, warpQuality), 1.0);
}
)";

// Simple texture blit shader
const char *kBlitFragSrc = R"(
uniform sampler2D uTex;
in vec2 vUv;
out vec4 fragColor;
void main() {
    fragColor = texture(uTex, vUv);
}
)";

std::unique_ptr<QOpenGLFramebufferObject> makeFbo(QOpenGLFunctions *gl, const QSize &sz, GLenum internalFmt)
{
    QOpenGLFramebufferObjectFormat fmt;
    fmt.setAttachment(QOpenGLFramebufferObject::NoAttachment);
    fmt.setTextureTarget(GL_TEXTURE_2D);
    fmt.setInternalTextureFormat(internalFmt);
    auto fbo = std::make_unique<QOpenGLFramebufferObject>(sz, fmt);
    if (fbo->isValid()) {
        gl->glBindTexture(GL_TEXTURE_2D, fbo->texture());
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl->glBindTexture(GL_TEXTURE_2D, 0);
    }
    return fbo;
}

std::unique_ptr<QOpenGLShaderProgram> compileProgram(const QString &prefix, const char *fragBody, QString *errOut)
{
    auto prog = std::make_unique<QOpenGLShaderProgram>();
    if (!prog->addShaderFromSourceCode(QOpenGLShader::Vertex, prefix + QLatin1String(kVertSrc))) {
        if (errOut) *errOut = prog->log();
        return nullptr;
    }
    if (!prog->addShaderFromSourceCode(QOpenGLShader::Fragment, prefix + QLatin1String(fragBody))) {
        if (errOut) *errOut = prog->log();
        return nullptr;
    }
    prog->bindAttributeLocation("aPos", 0);
    prog->bindAttributeLocation("aUv", 1);
    if (!prog->link()) {
        if (errOut) *errOut = prog->log();
        return nullptr;
    }
    return prog;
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
    destroyGlPipeline();
}

void AndroidFrameGenRenderer::destroyGlPipeline()
{
    m_srcFbo[0].reset();
    m_srcFbo[1].reset();
    m_midFbo.reset();
    m_lumaFbo[0].reset();
    m_lumaFbo[1].reset();
    m_flowFbo.reset();
    m_flowSmoothFbo.reset();
    m_lumaProg.reset();
    m_flowProg.reset();
    m_smoothProg.reset();
    m_warpProg.reset();
    m_blitProg.reset();
    if (m_vao.isCreated()) m_vao.destroy();
    if (m_vbo.isCreated()) m_vbo.destroy();
    m_glReady = false;
    m_glInitAttempted = false;
    m_pipelineSize = QSize();
    m_srcSize = QSize();
    m_hasCurr = false;
    m_hasPrev = false;
    m_pairValid = false;
    m_midValid = false;
}

bool AndroidFrameGenRenderer::ensureGlPipeline(const QSize &targetSize, QOpenGLFunctions *gl)
{
    if (m_glReady && m_pipelineSize == targetSize) {
        return true;
    }
    if (m_glInitAttempted && !m_glReady && m_pipelineSize == targetSize) {
        return false;
    }

    destroyGlPipeline();
    m_glInitAttempted = true;
    m_pipelineSize = targetSize;

    m_srcSize = targetSize;
    if (m_srcSize.width() > 1920 || m_srcSize.height() > 1080) {
        m_srcSize = m_srcSize.scaled(1920, 1080, Qt::KeepAspectRatio);
    }

    const int fw = std::clamp(m_srcSize.width() / 10, 128, 176);
    const int fh = std::clamp(m_srcSize.height() / 10, 72, 100);
    m_flowSize = QSize(fw, fh);

    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    const bool hasHalfFloat = ctx && (ctx->hasExtension(QByteArrayLiteral("GL_EXT_color_buffer_half_float"))
                                      || ctx->hasExtension(QByteArrayLiteral("GL_EXT_color_buffer_float")));
    bool usedHalfFloat = hasHalfFloat;

    m_srcFbo[0] = makeFbo(gl, m_srcSize, GL_RGBA8);
    m_srcFbo[1] = makeFbo(gl, m_srcSize, GL_RGBA8);
    m_midFbo = makeFbo(gl, m_srcSize, GL_RGBA8);
    m_lumaFbo[0] = makeFbo(gl, m_flowSize, GL_RGBA8);
    m_lumaFbo[1] = makeFbo(gl, m_flowSize, GL_RGBA8);
    m_flowFbo = makeFbo(gl, m_flowSize, hasHalfFloat ? GL_RGBA16F : GL_RGBA8);
    m_flowSmoothFbo = makeFbo(gl, m_flowSize, hasHalfFloat ? GL_RGBA16F : GL_RGBA8);

    if (hasHalfFloat && (!m_flowFbo->isValid() || !m_flowSmoothFbo->isValid())) {
        usedHalfFloat = false;
        m_flowFbo = makeFbo(gl, m_flowSize, GL_RGBA8);
        m_flowSmoothFbo = makeFbo(gl, m_flowSize, GL_RGBA8);
    }

    if (!m_srcFbo[0]->isValid() || !m_srcFbo[1]->isValid() || !m_midFbo->isValid() ||
        !m_lumaFbo[0]->isValid() || !m_lumaFbo[1]->isValid() ||
        !m_flowFbo->isValid() || !m_flowSmoothFbo->isValid()) {
        m_glStatus = QStringLiteral("FAIL: FBO (%1x%2)").arg(m_srcSize.width()).arg(m_srcSize.height());
        destroyGlPipeline();
        m_glInitAttempted = true;
        m_pipelineSize = targetSize;
        return false;
    }

    const QString prefix = shaderPrefix();
    QString errLog;
    m_lumaProg = compileProgram(prefix, kLumaFragSrc, &errLog);
    if (m_lumaProg) m_flowProg = compileProgram(prefix, kFlowFragSrc, &errLog);
    if (m_flowProg) m_smoothProg = compileProgram(prefix, kSmoothFragSrc, &errLog);
    if (m_smoothProg) m_warpProg = compileProgram(prefix, kWarpFragSrc, &errLog);
    if (m_warpProg) m_blitProg = compileProgram(prefix, kBlitFragSrc, &errLog);

    if (!m_lumaProg || !m_flowProg || !m_smoothProg || !m_warpProg || !m_blitProg) {
        m_glStatus = QStringLiteral("FAIL: Shader (%1)").arg(errLog.simplified().left(80));
        destroyGlPipeline();
        m_glInitAttempted = true;
        m_pipelineSize = targetSize;
        return false;
    }

    const char *glVerRaw = reinterpret_cast<const char *>(gl->glGetString(GL_VERSION));
    const QString glVer = glVerRaw ? QString::fromLatin1(glVerRaw).left(18) : QStringLiteral("GL");
    m_glStatus = QStringLiteral("%1 %2x%3 %4").arg(glVer).arg(fw).arg(fh).arg(usedHalfFloat ? QStringLiteral("F16") : QStringLiteral("U8"));

    static const float kQuadVerts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
    };
    if (m_vao.create()) {
        m_vao.bind();
    }
    m_vbo.create();
    m_vbo.bind();
    m_vbo.allocate(kQuadVerts, sizeof(kQuadVerts));
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(0));
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(2 * sizeof(float)));
    m_vbo.release();
    if (m_vao.isCreated()) {
        m_vao.release();
    }

    m_glReady = true;
    return true;
}

void AndroidFrameGenRenderer::drawFullscreenQuad(QOpenGLFunctions *gl)
{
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
    if (m_vao.isCreated()) {
        m_vao.release();
    } else {
        m_vbo.release();
    }
}

void AndroidFrameGenRenderer::runOpticalFlowPasses(QOpenGLFunctions *gl, const QSize &flowSize)
{
    const int prevIdx = 1 - m_currIdx;

    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_SCISSOR_TEST);
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_CULL_FACE);
    gl->glViewport(0, 0, flowSize.width(), flowSize.height());

    // Pass 1: Luma+gradient for newly arrived frame
    m_lumaFbo[m_currIdx]->bind();
    m_lumaProg->bind();
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, m_srcFbo[m_currIdx]->texture());
    m_lumaProg->setUniformValue("uTex", 0);
    m_lumaProg->setUniformValue("uTexel", QVector2D(0.45f / flowSize.width(), 0.45f / flowSize.height()));
    drawFullscreenQuad(gl);
    m_lumaProg->release();

    if (!m_hasPrev) {
        gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }

    // Pass 2: Coarse-to-fine symmetric block matching
    m_flowFbo->bind();
    m_flowProg->bind();
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, m_lumaFbo[prevIdx]->texture());
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, m_lumaFbo[m_currIdx]->texture());
    m_flowProg->setUniformValue("uPrevLuma", 0);
    m_flowProg->setUniformValue("uCurrLuma", 1);
    m_flowProg->setUniformValue("uFlowTexel", QVector2D(1.0f / flowSize.width(), 1.0f / flowSize.height()));
    m_flowProg->setUniformValue("uMaxFlowUv", QVector2D(5.5f / flowSize.width(), 5.5f / flowSize.height()));
    drawFullscreenQuad(gl);
    m_flowProg->release();

    // Pass 3: Edge-aware spatial filter
    m_flowSmoothFbo->bind();
    m_smoothProg->bind();
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, m_flowFbo->texture());
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, m_lumaFbo[prevIdx]->texture());
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, m_lumaFbo[m_currIdx]->texture());
    m_smoothProg->setUniformValue("uFlowTex", 0);
    m_smoothProg->setUniformValue("uPrevLuma", 1);
    m_smoothProg->setUniformValue("uCurrLuma", 2);
    m_smoothProg->setUniformValue("uFlowTexel", QVector2D(1.0f / flowSize.width(), 1.0f / flowSize.height()));
    drawFullscreenQuad(gl);
    m_smoothProg->release();

    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
}

void AndroidFrameGenRenderer::renderWarpedFrame(QOpenGLFunctions *gl, QOpenGLFramebufferObject *targetFbo, float alpha)
{
    const int prevIdx = 1 - m_currIdx;
    targetFbo->bind();
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_SCISSOR_TEST);
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_CULL_FACE);
    gl->glViewport(0, 0, targetFbo->width(), targetFbo->height());

    m_warpProg->bind();
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, m_srcFbo[prevIdx]->texture());
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, m_srcFbo[m_currIdx]->texture());
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, m_flowSmoothFbo->texture());
    m_warpProg->setUniformValue("uPrevTex", 0);
    m_warpProg->setUniformValue("uCurrTex", 1);
    m_warpProg->setUniformValue("uFlowTex", 2);
    m_warpProg->setUniformValue("uMaxFlowUv", QVector2D(5.5f / m_flowSize.width(), 5.5f / m_flowSize.height()));
    m_warpProg->setUniformValue("uAlpha", alpha);
    drawFullscreenQuad(gl);
    m_warpProg->release();

    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
}

void AndroidFrameGenRenderer::blitTexture(QOpenGLFunctions *gl, QOpenGLFramebufferObject *targetFbo, GLuint texId)
{
    targetFbo->bind();
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_SCISSOR_TEST);
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_CULL_FACE);
    gl->glViewport(0, 0, targetFbo->width(), targetFbo->height());

    m_blitProg->bind();
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, texId);
    m_blitProg->setUniformValue("uTex", 0);
    drawFullscreenQuad(gl);
    m_blitProg->release();
    gl->glBindTexture(GL_TEXTURE_2D, 0);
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
    const int warpFps = qRound(m_statWarpedFrames / secs);

    m_statOutFrames = 0;
    m_statMpvFrames = 0;
    m_statWarpedFrames = 0;
    m_statTimer.restart();

    QString summary;
    if (m_mode == QStringLiteral("off")) {
        summary = QStringLiteral("Off | %1Hz").arg(qRound(m_screenHz));
    } else if (m_mode.startsWith(QStringLiteral("tscale-"))) {
        summary = QStringLiteral("%1 | %2Hz | Vid %3 | Out %4 (mpv %5)")
                      .arg(m_mode)
                      .arg(qRound(m_screenHz))
                      .arg(m_containerFps > 0.0 ? QString::number(m_containerFps, 'f', 1) : QStringLiteral("?"))
                      .arg(outFps)
                      .arg(mpvFps);
    } else {
        const QString tail = m_bypassReason.isEmpty() ? m_glStatus : m_bypassReason;
        summary = QStringLiteral("%1 | %2Hz | Vid %3 | Out %4 (mpv %5, warp %6) | %7")
                      .arg(m_mode)
                      .arg(qRound(m_screenHz))
                      .arg(m_containerFps > 0.0 ? QString::number(m_containerFps, 'f', 1) : QStringLiteral("?"))
                      .arg(outFps)
                      .arg(mpvFps)
                      .arg(warpFps)
                      .arg(tail);
    }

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
    const bool useGpuFlow = (m_mode == QStringLiteral("gpu-2x") || m_mode == QStringLiteral("gpu-smooth"));
    const uint64_t updateFlags = mpv_render_context_update(m_mpvGl);
    const bool newMpvFrame = (updateFlags & MPV_RENDER_UPDATE_FRAME) != 0;

    m_statOutFrames++;
    if (newMpvFrame && !useGpuFlow) {
        m_statMpvFrames++;
    }

    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    QOpenGLFunctions *gl = ctx ? ctx->functions() : nullptr;

    if (!useGpuFlow) {
        m_hasPrev = false;
        m_pairValid = false;
        m_midValid = false;
        m_bypassReason.clear();
        if (m_item) {
            m_item->setFrameGenLoopActive(useTscale && !m_paused && m_mediaLoaded);
        }
        renderPassthrough(targetFbo, useTscale);
        if (useTscale) {
            mpv_render_context_report_swap(m_mpvGl);
        }
        publishStats();
        QQuickOpenGLUtils::resetOpenGLState();
        return;
    }

    if (!m_mediaLoaded || !gl || !ensureGlPipeline(targetFbo->size(), gl)) {
        m_hasPrev = false;
        m_pairValid = false;
        m_midValid = false;
        m_bypassReason = !m_mediaLoaded ? QStringLiteral("loading")
                                        : (!gl ? QStringLiteral("no GL") : QStringLiteral("GL failed"));
        if (m_item) m_item->setFrameGenLoopActive(false);
        renderPassthrough(targetFbo, false);
        publishStats();
        QQuickOpenGLUtils::resetOpenGLState();
        return;
    }

    if (newMpvFrame) {
        const double sinceLastMpvMs = m_mpvUpdateTimer.isValid() ? (static_cast<double>(m_mpvUpdateTimer.nsecsElapsed()) / 1e6) : 100.0;
        const bool isDistinctVideoFrame = !m_hasCurr || sinceLastMpvMs >= 8.0;

        if (isDistinctVideoFrame) {
            m_mpvUpdateTimer.restart();
            m_statMpvFrames++;
            if (m_hasCurr) {
                m_hasPrev = true;
            }
            m_currIdx = 1 - m_currIdx;
        }

        mpv_opengl_fbo mpfbo{
            static_cast<int>(m_srcFbo[m_currIdx]->handle()),
            m_srcFbo[m_currIdx]->width(),
            m_srcFbo[m_currIdx]->height(),
            0,
        };
        int flipY = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
            {MPV_RENDER_PARAM_FLIP_Y, &flipY},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(m_mpvGl, params);
        m_hasCurr = true;
        m_midValid = false;

        if (isDistinctVideoFrame) {
            const double dtMs = m_frameTimer.isValid() ? (static_cast<double>(m_frameTimer.nsecsElapsed()) / 1e6) : 0.0;
            m_frameTimer.restart();

            const bool fpsTooHigh = (m_containerFps > 0.0 && m_screenHz > 1.0 && m_containerFps >= m_screenHz * 0.92);
            if (!m_hasPrev || m_paused || fpsTooHigh || dtMs > 250.0) {
                m_pairValid = false;
                m_bypassReason = fpsTooHigh ? QStringLiteral("vid>=screen") : (m_paused ? QStringLiteral("paused") : QStringLiteral("warmup"));
            } else {
                const double clampedDt = std::clamp(dtMs, 11.0, 65.0);
                m_estIntervalMs = 0.70 * m_estIntervalMs + 0.30 * clampedDt;
                m_pairValid = true;
                m_bypassReason.clear();
            }
        }

        if (m_pairValid && m_hasPrev) {
            runOpticalFlowPasses(gl, m_flowSize);
            if (m_mode == QStringLiteral("gpu-2x")) {
                renderWarpedFrame(gl, m_midFbo.get(), 0.5f);
                m_midValid = true;
            }
        }
    }

    if (!m_hasCurr) {
        renderPassthrough(targetFbo, false);
        publishStats();
        QQuickOpenGLUtils::resetOpenGLState();
        return;
    }

    if (m_paused || !m_pairValid || !m_hasPrev) {
        if (m_item) m_item->setFrameGenLoopActive(false);
        blitTexture(gl, targetFbo, m_srcFbo[m_currIdx]->texture());
        publishStats();
        QQuickOpenGLUtils::resetOpenGLState();
        return;
    }

    if (m_item) {
        m_item->setFrameGenLoopActive(!m_paused && m_mediaLoaded);
    }

    const double elapsedMs = m_frameTimer.isValid() ? (static_cast<double>(m_frameTimer.nsecsElapsed()) / 1e6) : 0.0;
    const int prevIdx = 1 - m_currIdx;

    if (m_mode == QStringLiteral("gpu-2x")) {
        if (elapsedMs < m_estIntervalMs * 0.48 || !m_midValid) {
            blitTexture(gl, targetFbo, m_srcFbo[prevIdx]->texture());
        } else {
            blitTexture(gl, targetFbo, m_midFbo->texture());
            m_statWarpedFrames++;
        }
    } else {
        // gpu-smooth: continuous intermediate frames across display VSyncs
        const float alpha = static_cast<float>(std::clamp(elapsedMs / std::max(m_estIntervalMs, 11.0), 0.0, 0.96));
        renderWarpedFrame(gl, targetFbo, alpha);
        m_statWarpedFrames++;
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
