#pragma once
#include <atomic>
#include <thread>
#include <vector>

namespace audio { class AudioEngine; }

namespace voice {

class RvcEngine;

// Real-time conversion pipeline: pulls 48 kHz input chunks from the audio
// engine, runs them through RVC (with pre-context for encoder quality and
// SOLA crossfading between chunks), and pushes 48 kHz output back.
class Pipeline {
public:
    Pipeline(audio::AudioEngine& engine, RvcEngine& rvc);
    ~Pipeline();

    void start();
    void stop();
    bool running() const { return running_; }

    // chunk length in milliseconds (bigger = safer real-time, more latency)
    std::atomic<int> chunkMs{640};
    // past-context = future-lookahead each side of the emitted block (ms)
    std::atomic<int> contextMs{80};
    // seam crossfade between consecutive chunks (ms)
    std::atomic<int> crossfadeMs{40};

    double lastInferMs() const { return lastInferMs_; }
    double lastChunkMs() const { return lastChunkMs_; }

private:
    void run();

    audio::AudioEngine& engine_;
    RvcEngine& rvc_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<double> lastInferMs_{0.0};
    std::atomic<double> lastChunkMs_{0.0};
};

} // namespace voice
