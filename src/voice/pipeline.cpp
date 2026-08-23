#include "pipeline.h"
#include "rvc_engine.h"
#include "audio/audio_engine.h"
#include "dsp/dsp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace voice {

// Debug: when env VV_DUMP is set, append raw float32 of the actual live
// input (16k, fed to the engine) and output (48k, emitted) to .pcm files.
static FILE* g_dumpIn = nullptr;
static FILE* g_dumpOut = nullptr;
static bool  g_dumpInit = false;
static void dumpInit() {
    if (g_dumpInit) return;
    g_dumpInit = true;
    if (const char* d = std::getenv("VV_DUMP")) {
        (void)d;
        g_dumpIn  = fopen("C:\\Users\\jhaus\\voicechanger\\models\\_live_in16.pcm", "wb");
        g_dumpOut = fopen("C:\\Users\\jhaus\\voicechanger\\models\\_live_out48.pcm", "wb");
    }
}

Pipeline::Pipeline(audio::AudioEngine& engine, RvcEngine& rvc)
    : engine_(engine), rvc_(rvc) {}

Pipeline::~Pipeline() { stop(); }

void Pipeline::start() {
    if (running_) return;
    running_ = true;
    thread_ = std::thread(&Pipeline::run, this);
}

void Pipeline::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}

// Timing model (all exact, no drift):
//   1 feature frame  = 320 samples @16k  (ContentVec, 50 fps)
//   1 pitch frame    = 160 samples @16k  (100 fps, features repeated x2)
//   generator output = T2 * 400 samples @40k = T2 * 480 samples @48k
// We consume input in multiples of 960 @48k (= 320 @16k = 1 feature frame),
// so for every quantum consumed the generator covers exactly one quantum of
// output. The encoder loses a fixed ~1 frame at the window tail; because the
// analysis window length is constant, that loss is a constant lag, not drift.
void Pipeline::run() {
    using namespace std::chrono;
    const uint32_t SR = audio::kSampleRate;    // 48000
    const double   R  = (double)rvc_.modelSampleRate / 16000.0;  // 16k -> model SR (set per-loop)

    // Centered-emit design: keep a sliding 16k input buffer and emit each block
    // from the MIDDLE of a [past | block | lookahead] window so the generator
    // has context on both sides (no window-edge artifacts). Mirrors the
    // reference skip_head/return_length approach.
    std::vector<float> buf16;                   // sliding input @16k
    size_t base16 = 0;                          // absolute index of buf16[0]
    size_t emitAbs = 0;                          // absolute index of next block
    std::vector<float> in48, in16, audio40, blk48, prevTail;
    float gate = 0.0f;                           // smoothed per-block gain

    auto reset = [&]() { buf16.clear(); base16 = 0; emitAbs = 0; prevTail.clear(); gate = 0.0f; };

    while (running_) {
        int chunkMsV = std::max(chunkMs.load(), 160);
        int ctxMsV   = std::max(contextMs.load(), 80);
        size_t chunk16 = (size_t)chunkMsV * 16 / 320 * 320;
        size_t ctx16   = (size_t)ctxMsV   * 16 / 320 * 320;
        size_t look16  = ctx16;                  // symmetric lookahead
        size_t xf48    = (size_t)std::max(crossfadeMs.load(), 5) * 48;
        double modelSR = (double)rvc_.modelSampleRate;
        double ratio   = modelSR / 16000.0;

        if (!engine_.processing() || !rvc_.ready()) {
            std::this_thread::sleep_for(milliseconds(15));
            reset();
            continue;
        }

        // 1) drain whatever input is available (48k) -> append to buf16
        size_t avail48 = engine_.inputRing().availableRead();
        if (avail48 >= 960) {
            size_t take = avail48 - (avail48 % 960);
            in48.resize(take);
            engine_.inputRing().read(in48.data(), take);
            dsp::resample(in48.data(), in48.size(), SR, in16, 16000.0);
            dumpInit();
            if (g_dumpIn) { fwrite(in16.data(), sizeof(float), in16.size(), g_dumpIn); fflush(g_dumpIn); }
            buf16.insert(buf16.end(), in16.begin(), in16.end());
        }

        // 2) emit any blocks that now have full lookahead available
        bool didWork = false;
        while (base16 + buf16.size() >= emitAbs + chunk16 + look16) {
            auto t0 = steady_clock::now();
            size_t wStart = (emitAbs > ctx16) ? emitAbs - ctx16 : 0;
            size_t wEnd   = emitAbs + chunk16 + look16;
            std::vector<float> win(buf16.begin() + (wStart - base16),
                                   buf16.begin() + (wEnd - base16));
            if (!rvc_.process(win.data(), win.size(), audio40)) { emitAbs += chunk16; continue; }
            lastInferMs_ = rvc_.lastInferMs();

            size_t blockOffIn = emitAbs - wStart;               // past ctx actually present
            size_t o0 = (size_t)(blockOffIn * ratio);
            size_t o1 = (size_t)((blockOffIn + chunk16) * ratio);
            if (o1 > audio40.size()) o1 = audio40.size();
            if (o0 >= o1) { emitAbs += chunk16; continue; }

            // block RMS -> smoothed gentle gain (per-block, no per-sample chatter)
            float sum = 0; for (size_t i = o0; i < o1; i++) sum += audio40[i] * audio40[i];
            float rms = std::sqrt(sum / (float)(o1 - o0));
            float target = (rms > 0.006f) ? 1.0f : (rms > 0.002f ? (rms - 0.002f) / 0.004f : 0.0f);
            float g0 = gate; gate = gate * 0.5f + target * 0.5f; float g1 = gate;

            // block @model SR -> 48k
            std::vector<float> emit40(audio40.begin() + o0, audio40.begin() + o1);
            dsp::resample(emit40.data(), emit40.size(), modelSR, blk48, (double)SR);

            // apply smoothed gain across the block + soft limiter
            size_t N = blk48.size();
            for (size_t i = 0; i < N; i++) {
                float g = g0 + (g1 - g0) * ((float)i / (float)N);
                blk48[i] = std::tanh(blk48[i] * g * 1.05f) * 0.97f;
            }
            // tiny seam crossfade with previous block tail
            size_t xf = std::min(xf48, std::min(prevTail.size(), N));
            for (size_t i = 0; i < xf; i++) {
                float t = 0.5f - 0.5f * std::cos(3.14159265f * (float)i / (float)xf);
                blk48[i] = prevTail[i] * (1.0f - t) + blk48[i] * t;
            }
            if (N >= xf48) prevTail.assign(blk48.end() - xf48, blk48.end());

            if (g_dumpOut) { fwrite(blk48.data(), sizeof(float), blk48.size(), g_dumpOut); fflush(g_dumpOut); }
            engine_.outputRing().write(blk48.data(), blk48.size());

            emitAbs += chunk16;
            didWork = true;
            lastChunkMs_ = duration<double, std::milli>(steady_clock::now() - t0).count();
        }

        // 3) trim consumed input, keep ctx16 of past for the next window
        size_t keepFrom = (emitAbs > ctx16) ? emitAbs - ctx16 : 0;
        if (keepFrom > base16) {
            buf16.erase(buf16.begin(), buf16.begin() + (keepFrom - base16));
            base16 = keepFrom;
        }

        if (!didWork) std::this_thread::sleep_for(milliseconds(3));
    }
    (void)R;
}

} // namespace voice
