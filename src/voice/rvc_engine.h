#pragma once
#include <memory>
#include <string>
#include <vector>

namespace voice {

// RVC v2 ONNX inference: ContentVec encoder + RVC generator.
// Expects models exported the w-okada / RVC-project way:
//   encoder:  input  [1, N] or [1, 1, N] float32 @16 kHz
//             output [1, T, C] (C = 256 v1 / 768 v2)
//   model:    inputs phone [1,T,C], phone_lengths [1], pitch [1,T] i64,
//             pitchf [1,T] f32, ds [1] i64, rnd [1,192,T] f32
//             output [1, 1, samples] (or [1, samples]) @ modelSampleRate
class RvcEngine {
public:
    RvcEngine();
    ~RvcEngine();

    bool loadEncoder(const std::wstring& path);
    bool loadModel(const std::wstring& path);
    bool loadRmvpe(const std::wstring& path);
    bool loadIndex(const std::wstring& featPath);   // .feat blob (N x dim float32)
    void clearIndex();
    void unloadModel();

    bool ready() const { return encoderLoaded_ && modelLoaded_ && rmvpeLoaded_; }
    bool encoderLoaded() const { return encoderLoaded_; }
    bool modelLoaded() const { return modelLoaded_; }
    bool rmvpeLoaded() const { return rmvpeLoaded_; }
    bool indexLoaded() const { return indexLoaded_; }

    // Settings
    int   pitchSemitones = 0;      // transpose applied to detected f0
    int   modelSampleRate = 40000; // output rate of the generator
    int   speakerId = 0;
    float indexRate = 0.75f;       // 0..1 blend toward target training features
    bool  useGpu = true;           // DirectML EP (falls back to CPU on failure)

    // Convert one mono chunk at 16 kHz. Output is at modelSampleRate.
    // Returns false on inference error (see lastError()).
    bool process(const float* audio16k, size_t n, std::vector<float>& out);

    // Run a dummy inference to trigger DirectML shader compilation so the
    // first real chunk doesn't stall. Safe to call once models are loaded.
    void warmup();

    const std::string& lastError() const { return lastError_; }
    const std::string& info() const { return info_; }
    double lastInferMs() const { return lastInferMs_; }

    struct Impl;   // defined in rvc_engine.cpp (public so internal helpers can reference)

private:
    std::unique_ptr<Impl> impl_;
    bool encoderLoaded_ = false;
    bool modelLoaded_ = false;
    bool rmvpeLoaded_ = false;
    bool indexLoaded_ = false;
    std::string lastError_;
    std::string info_;
    double lastInferMs_ = 0.0;
};

} // namespace voice
