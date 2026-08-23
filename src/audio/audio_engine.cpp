#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "miniaudio.h"

#include "audio_engine.h"
#include <cmath>
#include <cstring>

namespace audio {

static_assert(sizeof(ma_device_id) <= sizeof(DeviceInfo::id), "DeviceInfo::id too small");

// ---------------- Ring ----------------

void Ring::resize(size_t n) {
    buf_.assign(n + 1, 0.0f);
    head_ = tail_ = 0;
}

size_t Ring::availableRead() const {
    size_t h = head_.load(std::memory_order_acquire);
    size_t t = tail_.load(std::memory_order_acquire);
    return (h + buf_.size() - t) % buf_.size();
}

size_t Ring::availableWrite() const {
    return buf_.size() - 1 - availableRead();
}

size_t Ring::write(const float* src, size_t n) {
    size_t can = availableWrite();
    if (n > can) n = can;
    size_t h = head_.load(std::memory_order_relaxed);
    for (size_t i = 0; i < n; i++) {
        buf_[h] = src[i];
        h = (h + 1) % buf_.size();
    }
    head_.store(h, std::memory_order_release);
    return n;
}

size_t Ring::read(float* dst, size_t n) {
    size_t can = availableRead();
    if (n > can) n = can;
    size_t t = tail_.load(std::memory_order_relaxed);
    for (size_t i = 0; i < n; i++) {
        dst[i] = buf_[t];
        t = (t + 1) % buf_.size();
    }
    tail_.store(t, std::memory_order_release);
    return n;
}

void Ring::clear() {
    tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release);
}

// ---------------- AudioEngine ----------------

static void deviceCallback(ma_device* dev, void* out, const void* in, ma_uint32 frames) {
    auto* self = (AudioEngine*)dev->pUserData;
    self->onAudio((const float*)in, (float*)out, frames);
}

bool AudioEngine::init() {
    ctx_ = new ma_context();
    if (ma_context_init(nullptr, 0, nullptr, ctx_) != MA_SUCCESS) {
        lastError_ = "Failed to initialize audio context";
        delete ctx_; ctx_ = nullptr;
        return false;
    }
    inRing_.resize(kSampleRate * 8);
    outRing_.resize(kSampleRate * 8);
    waveBuf_.assign(1024, 0.0f);
    refreshDevices();
    return true;
}

void AudioEngine::shutdown() {
    stop();
    if (ctx_) { ma_context_uninit(ctx_); delete ctx_; ctx_ = nullptr; }
}

void AudioEngine::refreshDevices() {
    capture_.clear();
    playback_.clear();
    if (!ctx_) return;

    ma_device_info* pPlayback = nullptr; ma_uint32 nPlayback = 0;
    ma_device_info* pCapture = nullptr;  ma_uint32 nCapture = 0;
    if (ma_context_get_devices(ctx_, &pPlayback, &nPlayback, &pCapture, &nCapture) != MA_SUCCESS)
        return;

    for (ma_uint32 i = 0; i < nCapture; i++) {
        DeviceInfo d;
        d.name = pCapture[i].name;
        d.isDefault = pCapture[i].isDefault;
        std::memcpy(d.id, &pCapture[i].id, sizeof(ma_device_id));
        capture_.push_back(std::move(d));
    }
    for (ma_uint32 i = 0; i < nPlayback; i++) {
        DeviceInfo d;
        d.name = pPlayback[i].name;
        d.isDefault = pPlayback[i].isDefault;
        std::memcpy(d.id, &pPlayback[i].id, sizeof(ma_device_id));
        playback_.push_back(std::move(d));
    }
}

bool AudioEngine::start(int captureIdx, int playbackIdx) {
    stop();
    if (!ctx_) return false;

    ma_device_config cfg = ma_device_config_init(ma_device_type_duplex);
    cfg.sampleRate        = kSampleRate;
    cfg.capture.format    = ma_format_f32;
    cfg.capture.channels  = 1;
    cfg.playback.format   = ma_format_f32;
    cfg.playback.channels = 1;
    cfg.periodSizeInMilliseconds = 10;
    cfg.dataCallback      = deviceCallback;
    cfg.pUserData         = this;

    if (captureIdx >= 0 && captureIdx < (int)capture_.size())
        cfg.capture.pDeviceID = (const ma_device_id*)capture_[captureIdx].id;
    if (playbackIdx >= 0 && playbackIdx < (int)playback_.size())
        cfg.playback.pDeviceID = (const ma_device_id*)playback_[playbackIdx].id;

    dev_ = new ma_device();
    if (ma_device_init(ctx_, &cfg, dev_) != MA_SUCCESS) {
        lastError_ = "Failed to open audio device";
        delete dev_; dev_ = nullptr;
        return false;
    }
    inRing_.clear();
    outRing_.clear();
    if (ma_device_start(dev_) != MA_SUCCESS) {
        lastError_ = "Failed to start audio device";
        ma_device_uninit(dev_);
        delete dev_; dev_ = nullptr;
        return false;
    }
    running_ = true;
    return true;
}

void AudioEngine::stop() {
    if (dev_) {
        ma_device_uninit(dev_);
        delete dev_; dev_ = nullptr;
    }
    running_ = false;
    inLevel_ = inPeak_ = outLevel_ = outPeak_ = 0.0f;
}

void AudioEngine::setProcessing(bool on) {
    if (on) { inRing_.clear(); outRing_.clear(); }
    processing_ = on;
}

static void meter(const float* x, uint32_t n, std::atomic<float>& level, std::atomic<float>& peak) {
    float sum = 0, pk = 0;
    for (uint32_t i = 0; i < n; i++) {
        float v = fabsf(x[i]);
        sum += x[i] * x[i];
        if (v > pk) pk = v;
    }
    float rms = sqrtf(sum / (n ? n : 1));
    // map to a perceptual-ish 0..1 (about -48 dB floor)
    auto toUi = [](float v) {
        float db = 20.0f * log10f(v + 1e-6f);
        return fminf(fmaxf((db + 48.0f) / 48.0f, 0.0f), 1.0f);
    };
    float l = toUi(rms * 1.6f);
    if (l > level.load(std::memory_order_relaxed))
        level.store(l, std::memory_order_relaxed);
    else
        level.store(level.load(std::memory_order_relaxed) * 0.86f + l * 0.14f, std::memory_order_relaxed);
    float p = toUi(pk);
    if (p > peak.load(std::memory_order_relaxed))
        peak.store(p, std::memory_order_relaxed);
    else
        peak.store(peak.load(std::memory_order_relaxed) * 0.985f, std::memory_order_relaxed);
}

void AudioEngine::onAudio(const float* in, float* out, uint32_t frames) {
    meter(in, frames, inLevel_, inPeak_);

    // waveform snapshot
    {
        std::unique_lock<std::mutex> lk(waveMutex_, std::try_to_lock);
        if (lk.owns_lock()) {
            for (uint32_t i = 0; i < frames; i++) {
                waveBuf_[wavePos_] = in[i];
                wavePos_ = (wavePos_ + 1) % waveBuf_.size();
            }
        }
    }

    if (processing_.load(std::memory_order_relaxed)) {
        inRing_.write(in, frames);
        size_t got = outRing_.read(out, frames);
        if (got < frames) {
            std::memset(out + got, 0, (frames - got) * sizeof(float));
            if (got == 0) underruns.fetch_add(1, std::memory_order_relaxed);
        }
    } else {
        std::memcpy(out, in, frames * sizeof(float));
    }

    float g = outputGain;
    for (uint32_t i = 0; i < frames; i++) out[i] *= g;
    meter(out, frames, outLevel_, outPeak_);
}

void AudioEngine::snapshotWaveform(float* dst, int n) {
    std::lock_guard<std::mutex> lk(waveMutex_);
    int N = (int)waveBuf_.size();
    if (n > N) n = N;
    size_t start = (wavePos_ + N - n) % N;
    for (int i = 0; i < n; i++)
        dst[i] = waveBuf_[(start + i) % N];
}

} // namespace audio
