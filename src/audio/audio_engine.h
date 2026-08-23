#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// Forward-declare miniaudio types (implementation lives in audio_engine.cpp)
struct ma_context;
struct ma_device;

namespace audio {

inline constexpr uint32_t kSampleRate = 48000;   // device I/O rate (mono float32)

struct DeviceInfo {
    std::string name;
    bool isDefault = false;
    // opaque copy of ma_device_id
    alignas(8) unsigned char id[256] = {};
};

// Single-producer single-consumer float ring buffer.
class Ring {
public:
    void  resize(size_t n);
    size_t availableRead() const;
    size_t availableWrite() const;
    size_t write(const float* src, size_t n);   // returns frames written
    size_t read(float* dst, size_t n);          // returns frames read
    void  clear();
private:
    std::vector<float> buf_;
    std::atomic<size_t> head_{0}, tail_{0};
};

class AudioEngine {
public:
    bool init();
    void shutdown();

    void refreshDevices();
    const std::vector<DeviceInfo>& captureDevices()  const { return capture_; }
    const std::vector<DeviceInfo>& playbackDevices() const { return playback_; }

    // Start duplex stream on selected device indices (-1 = system default).
    bool start(int captureIdx, int playbackIdx);
    void stop();
    bool running() const { return running_; }

    // When false the callback passes input straight to output (bypass);
    // when true the pipeline thread is expected to consume input and produce output.
    void setProcessing(bool on);
    bool processing() const { return processing_; }

    // Pipeline-facing ring access
    Ring& inputRing()  { return inRing_; }
    Ring& outputRing() { return outRing_; }

    // UI metering (linear 0..1)
    float inputLevel()  const { return inLevel_.load(std::memory_order_relaxed); }
    float inputPeak()   const { return inPeak_.load(std::memory_order_relaxed); }
    float outputLevel() const { return outLevel_.load(std::memory_order_relaxed); }
    float outputPeak()  const { return outPeak_.load(std::memory_order_relaxed); }

    // Copies the most recent input samples for the UI waveform.
    void snapshotWaveform(float* dst, int n);

    float outputGain = 1.0f;      // applied in callback
    std::atomic<int> underruns{0};

    const std::string& lastError() const { return lastError_; }

    // internal (device callback)
    void onAudio(const float* in, float* out, uint32_t frames);

private:
    ma_context* ctx_ = nullptr;
    ma_device*  dev_ = nullptr;
    std::vector<DeviceInfo> capture_, playback_;
    Ring inRing_, outRing_;
    std::atomic<bool> processing_{false};
    bool running_ = false;
    std::string lastError_;

    std::atomic<float> inLevel_{0}, inPeak_{0}, outLevel_{0}, outPeak_{0};
    std::mutex waveMutex_;
    std::vector<float> waveBuf_;
    size_t wavePos_ = 0;
};

} // namespace audio
