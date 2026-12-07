#pragma once

#include <QString>

#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct OrtApi;
struct OrtEnv;
struct OrtSession;
struct OrtMemoryInfo;
struct OrtAllocator;

/// Dynamically loads onnxruntime.dll + DirectML.dll at runtime via the pure C API
/// and runs ONNX frame-generation (RIFE C=7, distilDRBA C=14) and upscaling (C=3) models on GPU.
/// All input and output buffers are tightly packed 4-byte RGBA8 (alpha ignored on input, 255 on output).
class OnnxDirectMlEngine
{
public:
    enum class ModelKind {
        Unknown = 0,
        Upscaler, // [1, 3, H, W] -> [1, 3, H*s, W*s]
        Rife,     // [1, 7, H, W] -> [1, 3, H, W]
        Drba,     // [1, 14, H, W] -> [1, 3, H, W]
    };

    OnnxDirectMlEngine();
    ~OnnxDirectMlEngine();

    static bool isRuntimeAvailable();

    bool loadModel(const QString &modelPath, QString *errOut = nullptr);
    void unload();

    bool isLoaded() const { return m_session != nullptr; }
    ModelKind kind() const { return m_kind; }
    bool isFp16() const { return m_inputFp16; }
    int inputChannels() const { return m_inputChannels; }
    int scaleFactor() const { return m_scaleFactor; }
    QString loadedPath() const { return m_loadedPath; }
    QString backendTag() const { return m_backendTag; }
    double lastRunMs() const { return m_lastRunMs; }

    /// Runs single-frame upscaler/restorer [1, 3, H, W] -> [1, 3, outW, outH].
    bool runUpscale(const uint8_t *srcRgba, int w, int h,
                    std::vector<uint8_t> &outRgba, int &outW, int &outH,
                    QString *errOut = nullptr);

    /// Runs RIFE frame interpolation [1, 7, H, W] for one or more timesteps in (0, 1).
    bool runRifeBatch(const uint8_t *frameA, const uint8_t *frameB, int w, int h,
                      const std::vector<float> &timesteps,
                      std::vector<std::vector<uint8_t>> &outFrames,
                      QString *errOut = nullptr);

    /// Runs distilDRBA frame interpolation [1, 14, H, W] for one or more timesteps in (0, 1).
    bool runDrbaBatch(const uint8_t *f0, const uint8_t *f1, const uint8_t *f2, const uint8_t *f3,
                      int w, int h, const std::vector<float> &timesteps,
                      std::vector<std::vector<uint8_t>> &outFrames,
                      QString *errOut = nullptr);

private:
    bool ensureRuntimeLoaded(QString *errOut);
    bool loadModelInternal(const QString &modelPath, bool allowGraphCapture, QString *errOut);
    bool runInferenceBatch(const std::vector<const uint8_t *> &rgbaFrames,
                           const std::vector<float> &timesteps,
                           bool appendScalePlaceholder,
                           int w, int h,
                           std::vector<std::vector<uint8_t>> &outFrames,
                           int &outW, int &outH,
                           QString *errOut);
    void parallelForRows(int totalRows, const std::function<void(int, int)> &fn);
    void ensurePoolStarted();
    void stopPool();

    const OrtApi *m_api = nullptr;
    OrtEnv *m_env = nullptr;
    OrtSession *m_session = nullptr;
    OrtMemoryInfo *m_memInfo = nullptr;
    OrtAllocator *m_allocator = nullptr;

    std::string m_inputName;
    std::string m_outputName;
    QString m_loadedPath;
    QString m_backendTag = QStringLiteral("DML");

    ModelKind m_kind = ModelKind::Unknown;
    int m_inputChannels = 0;
    bool m_inputFp16 = false;
    bool m_outputFp16 = false;
    bool m_graphCaptureActive = false;
    int m_scaleFactor = 1;
    int m_padMultiple = 1;
    double m_lastRunMs = 0.0;

    std::vector<uint16_t> m_inBuf16;
    std::vector<float> m_inBuf32;

    // Persistent worker pool for parallel RGBA <-> tensor plane conversion
    std::vector<std::thread> m_poolWorkers;
    std::mutex m_poolMu;
    std::condition_variable m_poolCv;
    std::condition_variable m_poolDoneCv;
    bool m_poolStop = false;
    uint64_t m_poolGen = 0;
    int m_poolRemaining = 0;
    int m_poolActiveThreads = 0;
    int m_poolTotalRows = 0;
    const std::function<void(int, int)> *m_poolFn = nullptr;
};

#endif // JELLYFIN_TV_HAS_ONNXRUNTIME
