#include "OnnxDirectMlEngine.hpp"

#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

#include <onnxruntime_c_api.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

// Minimal mirror of dml_provider_factory.h ABI so MinGW GCC needs no MSVC DirectML SDK headers.
enum DmlPerfPref : int {
    DmlPrefDefault = 0,
    DmlPrefHighPerformance = 1,
};

struct DmlDeviceOptions {
    DmlPerfPref Preference;
    uint32_t Filter; // 1 = GPU
};

struct DmlProviderApi {
    OrtStatus *(ORT_API_CALL *SessionOptionsAppendExecutionProvider_DML)(OrtSessionOptions *options, int device_id);
    void *SessionOptionsAppendExecutionProvider_DML1;
    void *CreateGPUAllocationFromD3DResource;
    void *FreeGPUAllocation;
    void *GetD3D12ResourceFromAllocation;
    OrtStatus *(ORT_API_CALL *SessionOptionsAppendExecutionProvider_DML2)(OrtSessionOptions *options, DmlDeviceOptions *device_opts);
};

using FnOrtGetApiBase = const OrtApiBase *(ORT_API_CALL *)(void);
using FnAppendDml = OrtStatus *(ORT_API_CALL *)(OrtSessionOptions *, int);

struct RuntimeGlobals {
    std::mutex mu;
    HMODULE hDml = nullptr;
    HMODULE hShared = nullptr;
    HMODULE hOrt = nullptr;
    const OrtApi *api = nullptr;
    OrtEnv *env = nullptr;
    QString initError;
};

RuntimeGlobals g_rt;

QString appDirNative()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
}

uint16_t floatToHalfBits(float val)
{
    uint32_t f = 0;
    std::memcpy(&f, &val, sizeof(f));
    const uint32_t sign = (f >> 16) & 0x8000u;
    const int32_t exp = static_cast<int32_t>((f >> 23) & 0xFFu) - 127 + 15;
    const uint32_t mant = f & 0x7FFFFFu;
    if (exp <= 0) {
        if (exp < -10) return static_cast<uint16_t>(sign);
        const uint32_t m = (mant | 0x800000u) >> (1 - exp + 13);
        return static_cast<uint16_t>(sign | m);
    }
    if (exp >= 31) {
        return static_cast<uint16_t>(sign | 0x7C00u);
    }
    return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exp) << 10) | (mant >> 13));
}

float halfBitsToFloat(uint16_t h)
{
    const uint32_t sign = static_cast<uint32_t>(h & 0x8000u) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t mant = h & 0x03FFu;
    uint32_t f = 0;
    if (exp == 0) {
        if (mant == 0) {
            f = sign;
        } else {
            float v = std::ldexp(static_cast<float>(mant), -24);
            return (h & 0x8000u) ? -v : v;
        }
    } else if (exp == 31) {
        f = sign | 0x7F800000u | (mant << 13);
    } else {
        f = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float out = 0.0f;
    std::memcpy(&out, &f, sizeof(out));
    return out;
}

struct ConversionTables {
    uint16_t u8ToFp16[256];
    float u8ToF32[256];
    uint8_t fp16ToU8[65536];

    ConversionTables()
    {
        for (int i = 0; i < 256; ++i) {
            const float norm = static_cast<float>(i) / 255.0f;
            u8ToF32[i] = norm;
            u8ToFp16[i] = floatToHalfBits(norm);
        }
        for (int h = 0; h < 65536; ++h) {
            const float f = halfBitsToFloat(static_cast<uint16_t>(h));
            const float clamped = std::clamp(f, 0.0f, 1.0f);
            fp16ToU8[h] = static_cast<uint8_t>(std::lround(clamped * 255.0f));
        }
    }
};

const ConversionTables &tables()
{
    static const ConversionTables t;
    return t;
}

QString consumeOrtStatus(const OrtApi *api, OrtStatus *st)
{
    if (!st) return {};
    const char *msg = api ? api->GetErrorMessage(st) : nullptr;
    const QString out = msg ? QString::fromUtf8(msg) : QStringLiteral("Unknown ONNX Runtime error");
    if (api) api->ReleaseStatus(st);
    return out;
}

} // namespace

OnnxDirectMlEngine::OnnxDirectMlEngine() = default;

OnnxDirectMlEngine::~OnnxDirectMlEngine()
{
    unload();
    stopPool();
}

void OnnxDirectMlEngine::ensurePoolStarted()
{
    if (!m_poolWorkers.empty()) return;
    const int nThreads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 4);
    const int workerCount = std::max(0, nThreads - 1);
    m_poolStop = false;
    for (int i = 0; i < workerCount; ++i) {
        const int tid = i + 1;
        m_poolWorkers.emplace_back([this, tid]() {
            uint64_t seenGen = 0;
            while (true) {
                const std::function<void(int, int)> *fn = nullptr;
                int y0 = 0, y1 = 0;
                {
                    std::unique_lock<std::mutex> lk(m_poolMu);
                    m_poolCv.wait(lk, [&]() {
                        return m_poolStop || m_poolGen != seenGen;
                    });
                    if (m_poolStop) break;
                    seenGen = m_poolGen;
                    if (tid < m_poolActiveThreads && m_poolFn) {
                        const int step = (m_poolTotalRows + m_poolActiveThreads - 1) / m_poolActiveThreads;
                        y0 = tid * step;
                        y1 = std::min(m_poolTotalRows, y0 + step);
                        fn = m_poolFn;
                    }
                }
                if (fn && y0 < y1) {
                    (*fn)(y0, y1);
                }
                {
                    std::lock_guard<std::mutex> lk(m_poolMu);
                    if (--m_poolRemaining == 0) {
                        m_poolDoneCv.notify_one();
                    }
                }
            }
        });
    }
}

void OnnxDirectMlEngine::stopPool()
{
    if (m_poolWorkers.empty()) return;
    {
        std::lock_guard<std::mutex> lk(m_poolMu);
        m_poolStop = true;
    }
    m_poolCv.notify_all();
    for (auto &w : m_poolWorkers) {
        if (w.joinable()) w.join();
    }
    m_poolWorkers.clear();
}

void OnnxDirectMlEngine::parallelForRows(int totalRows, const std::function<void(int, int)> &fn)
{
    if (totalRows <= 0) return;
    if (totalRows < 256) {
        fn(0, totalRows);
        return;
    }
    ensurePoolStarted();
    const int nThreads = static_cast<int>(m_poolWorkers.size()) + 1;
    if (nThreads <= 1) {
        fn(0, totalRows);
        return;
    }

    {
        std::lock_guard<std::mutex> lk(m_poolMu);
        m_poolFn = &fn;
        m_poolTotalRows = totalRows;
        m_poolActiveThreads = nThreads;
        m_poolRemaining = static_cast<int>(m_poolWorkers.size());
        ++m_poolGen;
    }
    m_poolCv.notify_all();

    const int step = (totalRows + nThreads - 1) / nThreads;
    fn(0, std::min(totalRows, step));

    {
        std::unique_lock<std::mutex> lk(m_poolMu);
        m_poolDoneCv.wait(lk, [&]() { return m_poolRemaining == 0; });
        m_poolFn = nullptr;
    }
}

bool OnnxDirectMlEngine::isRuntimeAvailable()
{
    const QString dir = appDirNative();
    return QFileInfo::exists(dir + QStringLiteral("\\onnxruntime.dll"))
           && QFileInfo::exists(dir + QStringLiteral("\\DirectML.dll"));
}

bool OnnxDirectMlEngine::ensureRuntimeLoaded(QString *errOut)
{
    std::lock_guard<std::mutex> lock(g_rt.mu);
    if (g_rt.api && g_rt.env) {
        m_api = g_rt.api;
        m_env = g_rt.env;
        return true;
    }

    const QString dir = appDirNative();
    const std::wstring wDir = dir.toStdWString();
    const std::wstring ortPath = (dir + QStringLiteral("\\onnxruntime.dll")).toStdWString();
    const std::wstring dmlPath = (dir + QStringLiteral("\\DirectML.dll")).toStdWString();
    const std::wstring sharedPath = (dir + QStringLiteral("\\onnxruntime_providers_shared.dll")).toStdWString();

    auto formatWinErr = [](DWORD code) -> QString {
        wchar_t *buf = nullptr;
        const DWORD len = FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
        QString msg = len > 0 && buf ? QString::fromWCharArray(buf, static_cast<int>(len)).simplified() : QString();
        if (buf) LocalFree(buf);
        return msg.isEmpty() ? QStringLiteral("err=%1").arg(code) : QStringLiteral("err=%1 (%2)").arg(code).arg(msg);
    };

    SetDllDirectoryW(wDir.c_str());

    if (!g_rt.hDml) {
        g_rt.hDml = LoadLibraryExW(dmlPath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!g_rt.hDml) g_rt.hDml = LoadLibraryW(dmlPath.c_str());
    }
    if (!g_rt.hShared && QFileInfo::exists(QString::fromStdWString(sharedPath))) {
        g_rt.hShared = LoadLibraryExW(sharedPath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!g_rt.hShared) g_rt.hShared = LoadLibraryW(sharedPath.c_str());
    }
    if (!g_rt.hOrt) {
        g_rt.hOrt = LoadLibraryExW(ortPath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!g_rt.hOrt) {
            const DWORD code = GetLastError();
            g_rt.hOrt = LoadLibraryW(ortPath.c_str());
            if (!g_rt.hOrt) {
                const DWORD code2 = GetLastError();
                g_rt.initError = QStringLiteral("Failed to load onnxruntime.dll (%1)").arg(formatWinErr(code2 ? code2 : code));
                SetDllDirectoryW(nullptr);
                if (errOut) *errOut = g_rt.initError;
                return false;
            }
        }
    }
    SetDllDirectoryW(nullptr);

    auto getBase = reinterpret_cast<FnOrtGetApiBase>(GetProcAddress(g_rt.hOrt, "OrtGetApiBase"));
    if (!getBase) {
        g_rt.initError = QStringLiteral("OrtGetApiBase export missing");
        if (errOut) *errOut = g_rt.initError;
        return false;
    }
    const OrtApiBase *base = getBase();
    const OrtApi *api = nullptr;
    for (uint32_t ver = ORT_API_VERSION; ver >= 18; --ver) {
        api = base->GetApi(ver);
        if (api) break;
    }
    if (!api) {
        g_rt.initError = QStringLiteral("Incompatible ORT API version");
        if (errOut) *errOut = g_rt.initError;
        return false;
    }

    OrtEnv *env = nullptr;
    OrtStatus *st = api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "jellyfin-tv", &env);
    if (st || !env) {
        g_rt.initError = consumeOrtStatus(api, st);
        if (errOut) *errOut = g_rt.initError;
        return false;
    }

    g_rt.api = api;
    g_rt.env = env;
    m_api = api;
    m_env = env;
    return true;
}

void OnnxDirectMlEngine::unload()
{
    if (m_api) {
        if (m_session) {
            m_api->ReleaseSession(m_session);
            m_session = nullptr;
        }
        if (m_memInfo) {
            m_api->ReleaseMemoryInfo(m_memInfo);
            m_memInfo = nullptr;
        }
    }
    m_allocator = nullptr;
    m_inputName.clear();
    m_outputName.clear();
    m_loadedPath.clear();
    m_kind = ModelKind::Unknown;
    m_inputChannels = 0;
    m_scaleFactor = 1;
    m_graphCaptureActive = false;
    m_lastRunMs = 0.0;
}

bool OnnxDirectMlEngine::loadModel(const QString &modelPath, QString *errOut)
{
    if (loadModelInternal(modelPath, true, errOut)) {
        return true;
    }
    return loadModelInternal(modelPath, false, errOut);
}

bool OnnxDirectMlEngine::loadModelInternal(const QString &modelPath, bool allowGraphCapture, QString *errOut)
{
    unload();
    if (!ensureRuntimeLoaded(errOut)) {
        return false;
    }
    if (!QFileInfo::exists(modelPath)) {
        if (errOut) *errOut = QStringLiteral("Model file not found");
        return false;
    }

    OrtSessionOptions *opts = nullptr;
    OrtStatus *st = m_api->CreateSessionOptions(&opts);
    if (st || !opts) {
        if (errOut) *errOut = consumeOrtStatus(m_api, st);
        return false;
    }

    m_api->SetIntraOpNumThreads(opts, 1);
    m_api->SetSessionExecutionMode(opts, ORT_SEQUENTIAL);
    m_api->DisableMemPattern(opts);
    m_api->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL);
    if (m_api->AddSessionConfigEntry) {
        OrtStatus *cfgSt = m_api->AddSessionConfigEntry(opts, "session.set_denormal_as_zero", "1");
        if (cfgSt) consumeOrtStatus(m_api, cfgSt);
        if (allowGraphCapture) {
            OrtStatus *gcSt = m_api->AddSessionConfigEntry(opts, "ep.dml.enable_graph_capture", "1");
            if (gcSt) {
                consumeOrtStatus(m_api, gcSt);
            } else {
                m_graphCaptureActive = true;
            }
        }
    }

    bool dmlAttached = false;
    const DmlProviderApi *dmlApi = nullptr;
    OrtStatus *epQuerySt = m_api->GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void **>(&dmlApi));
    if (!epQuerySt && dmlApi) {
        if (dmlApi->SessionOptionsAppendExecutionProvider_DML2) {
            DmlDeviceOptions devOpts{DmlPrefHighPerformance, 1u};
            OrtStatus *dmlSt = dmlApi->SessionOptionsAppendExecutionProvider_DML2(opts, &devOpts);
            if (!dmlSt) {
                dmlAttached = true;
                m_backendTag = QStringLiteral("DML-HP");
            } else {
                consumeOrtStatus(m_api, dmlSt);
            }
        }
        if (!dmlAttached && dmlApi->SessionOptionsAppendExecutionProvider_DML) {
            OrtStatus *dmlSt = dmlApi->SessionOptionsAppendExecutionProvider_DML(opts, 0);
            if (!dmlSt) {
                dmlAttached = true;
                m_backendTag = QStringLiteral("DML");
            } else {
                consumeOrtStatus(m_api, dmlSt);
            }
        }
    } else if (epQuerySt) {
        consumeOrtStatus(m_api, epQuerySt);
    }

    if (!dmlAttached && g_rt.hOrt) {
        auto appendDml = reinterpret_cast<FnAppendDml>(GetProcAddress(g_rt.hOrt, "OrtSessionOptionsAppendExecutionProvider_DML"));
        if (appendDml) {
            OrtStatus *dmlSt = appendDml(opts, 0);
            if (!dmlSt) {
                dmlAttached = true;
                m_backendTag = QStringLiteral("DML");
            } else {
                consumeOrtStatus(m_api, dmlSt);
            }
        }
    }

    if (!dmlAttached) {
        m_api->ReleaseSessionOptions(opts);
        if (errOut) *errOut = QStringLiteral("DirectML EP unavailable");
        return false;
    }

    const std::wstring wPath = QDir::toNativeSeparators(modelPath).toStdWString();
    OrtSession *session = nullptr;
    st = m_api->CreateSession(m_env, wPath.c_str(), opts, &session);
    m_api->ReleaseSessionOptions(opts);
    if (st || !session) {
        if (errOut) *errOut = consumeOrtStatus(m_api, st);
        return false;
    }

    OrtAllocator *alloc = nullptr;
    st = m_api->GetAllocatorWithDefaultOptions(&alloc);
    if (st || !alloc) {
        m_api->ReleaseSession(session);
        if (errOut) *errOut = consumeOrtStatus(m_api, st);
        return false;
    }

    size_t inCount = 0;
    size_t outCount = 0;
    m_api->SessionGetInputCount(session, &inCount);
    m_api->SessionGetOutputCount(session, &outCount);
    if (inCount < 1 || outCount < 1) {
        m_api->ReleaseSession(session);
        if (errOut) *errOut = QStringLiteral("Model has no I/O tensors");
        return false;
    }

    char *inNamePtr = nullptr;
    char *outNamePtr = nullptr;
    m_api->SessionGetInputName(session, 0, alloc, &inNamePtr);
    m_api->SessionGetOutputName(session, 0, alloc, &outNamePtr);
    std::string inName = inNamePtr ? inNamePtr : "input";
    std::string outName = outNamePtr ? outNamePtr : "output";
    if (inNamePtr) alloc->Free(alloc, inNamePtr);
    if (outNamePtr) alloc->Free(alloc, outNamePtr);

    OrtTypeInfo *inTypeInfo = nullptr;
    OrtTypeInfo *outTypeInfo = nullptr;
    m_api->SessionGetInputTypeInfo(session, 0, &inTypeInfo);
    m_api->SessionGetOutputTypeInfo(session, 0, &outTypeInfo);

    const OrtTensorTypeAndShapeInfo *inTensorInfo = nullptr;
    const OrtTensorTypeAndShapeInfo *outTensorInfo = nullptr;
    if (inTypeInfo) m_api->CastTypeInfoToTensorInfo(inTypeInfo, &inTensorInfo);
    if (outTypeInfo) m_api->CastTypeInfoToTensorInfo(outTypeInfo, &outTensorInfo);

    ONNXTensorElementDataType inElemType = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
    ONNXTensorElementDataType outElemType = ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
    int64_t channels = 0;
    if (inTensorInfo) {
        m_api->GetTensorElementType(inTensorInfo, &inElemType);
        size_t ndims = 0;
        m_api->GetDimensionsCount(inTensorInfo, &ndims);
        if (ndims == 4) {
            int64_t dims[4] = {};
            m_api->GetDimensions(inTensorInfo, dims, 4);
            channels = dims[1];
        }
    }
    if (outTensorInfo) {
        m_api->GetTensorElementType(outTensorInfo, &outElemType);
    }

    if (inTypeInfo) m_api->ReleaseTypeInfo(inTypeInfo);
    if (outTypeInfo) m_api->ReleaseTypeInfo(outTypeInfo);

    ModelKind kind = ModelKind::Unknown;
    if (channels == 3) kind = ModelKind::Upscaler;
    else if (channels == 7) kind = ModelKind::Rife;
    else if (channels == 14) kind = ModelKind::Drba;
    else {
        m_api->ReleaseSession(session);
        if (errOut) *errOut = QStringLiteral("Unsupported input channels (%1)").arg(channels);
        return false;
    }

    OrtMemoryInfo *memInfo = nullptr;
    st = m_api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memInfo);
    if (st || !memInfo) {
        m_api->ReleaseSession(session);
        if (errOut) *errOut = consumeOrtStatus(m_api, st);
        return false;
    }

    m_session = session;
    m_memInfo = memInfo;
    m_allocator = alloc;
    m_inputName = std::move(inName);
    m_outputName = std::move(outName);
    m_loadedPath = modelPath;
    m_kind = kind;
    m_inputChannels = static_cast<int>(channels);
    m_inputFp16 = (inElemType == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16);
    m_outputFp16 = (outElemType == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16);

    const QString lowPath = modelPath.toLower();
    if (kind == ModelKind::Upscaler) {
        m_padMultiple = 32;
        if (lowPath.contains(QStringLiteral("_x4"))) m_scaleFactor = 4;
        else if (lowPath.contains(QStringLiteral("_x1")) || lowPath.contains(QStringLiteral("1080fixer"))) m_scaleFactor = 1;
        else m_scaleFactor = 2;
    } else if (kind == ModelKind::Rife) {
        m_scaleFactor = 1;
        m_padMultiple = (lowPath.contains(QStringLiteral("rife_v2")) || lowPath.contains(QStringLiteral("_ap")))
                            ? 1
                            : (lowPath.contains(QStringLiteral("lite")) ? 128 : 64);
    } else {
        m_scaleFactor = 1;
        if (lowPath.contains(QStringLiteral("_ap"))) m_padMultiple = 1;
        else if (lowPath.contains(QStringLiteral("_scale"))) m_padMultiple = 128;
        else m_padMultiple = 64;
    }

    return true;
}

bool OnnxDirectMlEngine::runUpscale(const uint8_t *srcRgba, int w, int h,
                                    std::vector<uint8_t> &outRgba, int &outW, int &outH,
                                    QString *errOut)
{
    if (!m_session || m_kind != ModelKind::Upscaler || !srcRgba) return false;
    std::vector<std::vector<uint8_t>> outs;
    if (!runInferenceBatch({srcRgba}, {}, false, w, h, outs, outW, outH, errOut) || outs.empty()) {
        return false;
    }
    outRgba = std::move(outs.front());
    return true;
}

bool OnnxDirectMlEngine::runRifeBatch(const uint8_t *frameA, const uint8_t *frameB, int w, int h,
                                      const std::vector<float> &timesteps,
                                      std::vector<std::vector<uint8_t>> &outFrames,
                                      QString *errOut)
{
    if (!m_session || m_kind != ModelKind::Rife || !frameA || !frameB || timesteps.empty()) return false;
    int outW = 0, outH = 0;
    return runInferenceBatch({frameA, frameB}, timesteps, false, w, h, outFrames, outW, outH, errOut);
}

bool OnnxDirectMlEngine::runDrbaBatch(const uint8_t *f0, const uint8_t *f1, const uint8_t *f2, const uint8_t *f3,
                                      int w, int h, const std::vector<float> &timesteps,
                                      std::vector<std::vector<uint8_t>> &outFrames,
                                      QString *errOut)
{
    if (!m_session || m_kind != ModelKind::Drba || !f0 || !f1 || !f2 || !f3 || timesteps.empty()) return false;
    int outW = 0, outH = 0;
    // vsmlrt DRBAMerge contract: channel 13 is always a constant 1.0 placeholder
    return runInferenceBatch({f0, f1, f2, f3}, timesteps, true, w, h, outFrames, outW, outH, errOut);
}

bool OnnxDirectMlEngine::runInferenceBatch(const std::vector<const uint8_t *> &rgbaFrames,
                                           const std::vector<float> &timesteps,
                                           bool appendScalePlaceholder,
                                           int w, int h,
                                           std::vector<std::vector<uint8_t>> &outFrames,
                                           int &outW, int &outH,
                                           QString *errOut)
{
    if (w <= 0 || h <= 0) return false;
    const ConversionTables &lut = tables();

    auto tryMultiple = [&](int mult, QString *attemptErr) -> bool {
        const int padW = (mult > 1) ? ((w + mult - 1) / mult) * mult : w;
        const int padH = (mult > 1) ? ((h + mult - 1) / mult) * mult : h;
        const size_t planePixels = static_cast<size_t>(padW) * static_cast<size_t>(padH);
        const size_t totalElems = static_cast<size_t>(m_inputChannels) * planePixels;
        const int64_t inDims[4] = {1, m_inputChannels, padH, padW};

        size_t tChanOffset = rgbaFrames.size() * 3;
        if (m_inputFp16) {
            m_inBuf16.resize(totalElems);
            uint16_t *dstBase = m_inBuf16.data();
            const uint16_t *u8To16 = lut.u8ToFp16;
            size_t chOffset = 0;
            const uint8_t *prevRgba = nullptr;
            for (const uint8_t *rgba : rgbaFrames) {
                uint16_t *dstR = dstBase + chOffset * planePixels;
                if (rgba == prevRgba && chOffset >= 3) {
                    std::memcpy(dstR, dstBase + (chOffset - 3) * planePixels, planePixels * 3 * sizeof(uint16_t));
                } else {
                    uint16_t *dstG = dstR + planePixels;
                    uint16_t *dstB = dstG + planePixels;
                    parallelForRows(padH, [&](int y0, int y1) {
                        for (int y = y0; y < y1; ++y) {
                            const int sy = (y < h) ? y : (h - 1);
                            const uint8_t *srcRow = rgba + static_cast<size_t>(sy) * w * 4;
                            const size_t rowOff = static_cast<size_t>(y) * padW;
                            uint16_t *rRow = dstR + rowOff;
                            uint16_t *gRow = dstG + rowOff;
                            uint16_t *bRow = dstB + rowOff;
                            if (padW == w) {
                                for (int x = 0; x < w; ++x) {
                                    const uint8_t *px = srcRow + x * 4;
                                    rRow[x] = u8To16[px[0]];
                                    gRow[x] = u8To16[px[1]];
                                    bRow[x] = u8To16[px[2]];
                                }
                            } else {
                                for (int x = 0; x < padW; ++x) {
                                    const int sx = (x < w) ? x : (w - 1);
                                    const uint8_t *px = srcRow + sx * 4;
                                    rRow[x] = u8To16[px[0]];
                                    gRow[x] = u8To16[px[1]];
                                    bRow[x] = u8To16[px[2]];
                                }
                            }
                        }
                    });
                }
                prevRgba = rgba;
                chOffset += 3;
            }
            if (appendScalePlaceholder && (tChanOffset + 1) < static_cast<size_t>(m_inputChannels)) {
                std::fill_n(dstBase + (tChanOffset + 1) * planePixels, planePixels, floatToHalfBits(1.0f));
            }
        } else {
            m_inBuf32.resize(totalElems);
            float *dstBase = m_inBuf32.data();
            const float *u8To32 = lut.u8ToF32;
            size_t chOffset = 0;
            const uint8_t *prevRgba = nullptr;
            for (const uint8_t *rgba : rgbaFrames) {
                float *dstR = dstBase + chOffset * planePixels;
                if (rgba == prevRgba && chOffset >= 3) {
                    std::memcpy(dstR, dstBase + (chOffset - 3) * planePixels, planePixels * 3 * sizeof(float));
                } else {
                    float *dstG = dstR + planePixels;
                    float *dstB = dstG + planePixels;
                    parallelForRows(padH, [&](int y0, int y1) {
                        for (int y = y0; y < y1; ++y) {
                            const int sy = (y < h) ? y : (h - 1);
                            const uint8_t *srcRow = rgba + static_cast<size_t>(sy) * w * 4;
                            const size_t rowOff = static_cast<size_t>(y) * padW;
                            float *rRow = dstR + rowOff;
                            float *gRow = dstG + rowOff;
                            float *bRow = dstB + rowOff;
                            for (int x = 0; x < padW; ++x) {
                                const int sx = (x < w) ? x : (w - 1);
                                const uint8_t *px = srcRow + sx * 4;
                                rRow[x] = u8To32[px[0]];
                                gRow[x] = u8To32[px[1]];
                                bRow[x] = u8To32[px[2]];
                            }
                        }
                    });
                }
                prevRgba = rgba;
                chOffset += 3;
            }
            if (appendScalePlaceholder && (tChanOffset + 1) < static_cast<size_t>(m_inputChannels)) {
                std::fill_n(dstBase + (tChanOffset + 1) * planePixels, planePixels, 1.0f);
            }
        }

        const int passCount = timesteps.empty() ? 1 : static_cast<int>(timesteps.size());
        std::vector<std::vector<uint8_t>> batchOut;
        batchOut.reserve(passCount);
        double totalRunMs = 0.0;

        for (int p = 0; p < passCount; ++p) {
            if (!timesteps.empty() && tChanOffset < static_cast<size_t>(m_inputChannels)) {
                const float tVal = timesteps[p];
                if (m_inputFp16) {
                    std::fill_n(m_inBuf16.data() + tChanOffset * planePixels, planePixels, floatToHalfBits(tVal));
                } else {
                    std::fill_n(m_inBuf32.data() + tChanOffset * planePixels, planePixels, tVal);
                }
            }

            OrtValue *inTensor = nullptr;
            OrtStatus *st = m_inputFp16
                                ? m_api->CreateTensorWithDataAsOrtValue(
                                      m_memInfo, m_inBuf16.data(), totalElems * sizeof(uint16_t),
                                      inDims, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16, &inTensor)
                                : m_api->CreateTensorWithDataAsOrtValue(
                                      m_memInfo, m_inBuf32.data(), totalElems * sizeof(float),
                                      inDims, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inTensor);
            if (st || !inTensor) {
                if (attemptErr) *attemptErr = consumeOrtStatus(m_api, st);
                return false;
            }

            const char *inNames[1] = {m_inputName.c_str()};
            const char *outNames[1] = {m_outputName.c_str()};
            OrtValue *outTensor = nullptr;
            QElapsedTimer runTimer;
            runTimer.start();
            st = m_api->Run(m_session, nullptr, inNames, &inTensor, 1, outNames, 1, &outTensor);
            totalRunMs += static_cast<double>(runTimer.nsecsElapsed()) / 1e6;
            m_api->ReleaseValue(inTensor);
            if (st || !outTensor) {
                if (attemptErr) *attemptErr = consumeOrtStatus(m_api, st);
                if (outTensor) m_api->ReleaseValue(outTensor);
                return false;
            }

            OrtTensorTypeAndShapeInfo *outInfo = nullptr;
            m_api->GetTensorTypeAndShape(outTensor, &outInfo);
            int64_t outDims[4] = {1, 3, padH * m_scaleFactor, padW * m_scaleFactor};
            ONNXTensorElementDataType actualOutType = m_outputFp16
                                                          ? ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16
                                                          : ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
            if (outInfo) {
                m_api->GetTensorElementType(outInfo, &actualOutType);
                size_t ndims = 0;
                m_api->GetDimensionsCount(outInfo, &ndims);
                if (ndims == 4) {
                    m_api->GetDimensions(outInfo, outDims, 4);
                }
                m_api->ReleaseTensorTypeAndShapeInfo(outInfo);
            }

            const int fullOutH = static_cast<int>(outDims[2]);
            const int fullOutW = static_cast<int>(outDims[3]);
            const int actualScale = std::max(1, fullOutW / std::max(1, padW));
            m_scaleFactor = actualScale;
            outW = w * actualScale;
            outH = h * actualScale;
            const size_t outPlane = static_cast<size_t>(fullOutW) * static_cast<size_t>(fullOutH);

            void *rawOut = nullptr;
            m_api->GetTensorMutableData(outTensor, &rawOut);
            if (!rawOut || fullOutW < outW || fullOutH < outH) {
                m_api->ReleaseValue(outTensor);
                if (attemptErr) *attemptErr = QStringLiteral("Invalid output tensor shape");
                return false;
            }

            std::vector<uint8_t> outRgba(static_cast<size_t>(outW) * static_cast<size_t>(outH) * 4);
            if (actualOutType == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16) {
                const uint16_t *srcR = static_cast<const uint16_t *>(rawOut);
                const uint16_t *srcG = srcR + outPlane;
                const uint16_t *srcB = srcG + outPlane;
                const uint8_t *fp16ToU8 = lut.fp16ToU8;
                parallelForRows(outH, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y) {
                        const size_t srcOff = static_cast<size_t>(y) * fullOutW;
                        const uint16_t *rRow = srcR + srcOff;
                        const uint16_t *gRow = srcG + srcOff;
                        const uint16_t *bRow = srcB + srcOff;
                        auto *dst32 = reinterpret_cast<uint32_t *>(outRgba.data() + static_cast<size_t>(y) * outW * 4);
                        for (int x = 0; x < outW; ++x) {
                            const uint32_t r = fp16ToU8[rRow[x]];
                            const uint32_t g = fp16ToU8[gRow[x]];
                            const uint32_t b = fp16ToU8[bRow[x]];
                            dst32[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
                        }
                    }
                });
            } else {
                const float *srcR = static_cast<const float *>(rawOut);
                const float *srcG = srcR + outPlane;
                const float *srcB = srcG + outPlane;
                parallelForRows(outH, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y) {
                        const size_t srcOff = static_cast<size_t>(y) * fullOutW;
                        uint8_t *dstRow = outRgba.data() + static_cast<size_t>(y) * outW * 4;
                        for (int x = 0; x < outW; ++x) {
                            dstRow[x * 4 + 0] = static_cast<uint8_t>(std::lround(std::clamp(srcR[srcOff + x], 0.0f, 1.0f) * 255.0f));
                            dstRow[x * 4 + 1] = static_cast<uint8_t>(std::lround(std::clamp(srcG[srcOff + x], 0.0f, 1.0f) * 255.0f));
                            dstRow[x * 4 + 2] = static_cast<uint8_t>(std::lround(std::clamp(srcB[srcOff + x], 0.0f, 1.0f) * 255.0f));
                            dstRow[x * 4 + 3] = 255;
                        }
                    }
                });
            }

            m_api->ReleaseValue(outTensor);
            batchOut.push_back(std::move(outRgba));
        }

        m_lastRunMs = totalRunMs;
        outFrames = std::move(batchOut);
        return true;
    };

    QString attemptErr;
    if (tryMultiple(m_padMultiple, &attemptErr)) {
        return true;
    }

    // Some models require stricter alignment padding (32 -> 64 -> 128); probe cleanly on failure.
    const int fallbacks[] = {32, 64, 128};
    for (int cand : fallbacks) {
        if (cand <= m_padMultiple) continue;
        QString retryErr;
        if (tryMultiple(cand, &retryErr)) {
            m_padMultiple = cand;
            return true;
        }
        attemptErr = retryErr;
    }

    // If DML graph capture failed on this dynamic-shape model, reload once without capture.
    if (m_graphCaptureActive && !m_loadedPath.isEmpty()) {
        const QString savedPath = m_loadedPath;
        QString reloadErr;
        if (loadModelInternal(savedPath, false, &reloadErr)) {
            if (tryMultiple(m_padMultiple, &attemptErr)) {
                return true;
            }
            for (int cand : fallbacks) {
                if (cand <= m_padMultiple) continue;
                QString retryErr;
                if (tryMultiple(cand, &retryErr)) {
                    m_padMultiple = cand;
                    return true;
                }
                attemptErr = retryErr;
            }
        }
    }

    if (errOut) *errOut = attemptErr;
    return false;
}

#endif // JELLYFIN_TV_HAS_ONNXRUNTIME
