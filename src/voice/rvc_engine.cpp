#include "rvc_engine.h"
#include "dsp/dsp.h"

#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <thread>

namespace voice {

struct SessionBundle {
    std::unique_ptr<Ort::Session> session;
    std::vector<std::string> inNames, outNames;
    std::vector<std::vector<int64_t>> inShapes;

    void introspect() {
        Ort::AllocatorWithDefaultOptions alloc;
        inNames.clear(); outNames.clear(); inShapes.clear();
        for (size_t i = 0; i < session->GetInputCount(); i++) {
            inNames.emplace_back(session->GetInputNameAllocated(i, alloc).get());
            inShapes.push_back(session->GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetShape());
        }
        for (size_t i = 0; i < session->GetOutputCount(); i++)
            outNames.emplace_back(session->GetOutputNameAllocated(i, alloc).get());
    }
};

struct RvcEngine::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "verdantvoice"};
    SessionBundle encoder, model, rmvpe;
    std::mt19937 rng{0x5eed};

    // index feature bank (target training features)
    std::vector<float> bigNpy;      // N * dim, row-major
    std::vector<float> bigNorm;     // |v|^2 per row
    int idxN = 0, idxDim = 0;

    // rolling pitch cache (like reference cache_pitch/cache_pitchf), 1024 frames
    std::vector<int64_t> cachePitch;
    std::vector<float>   cachePitchf;

    // RMVPE cents mapping (padded 4,4 -> 368)
    std::vector<float> cents;
    Impl() {
        cents.resize(368);
        for (int i = 0; i < 360; i++) cents[i + 4] = 20.0f * i + 1997.3794084376191f;
        cachePitch.assign(1024, 0);
        cachePitchf.assign(1024, 0.0f);
    }

    Ort::SessionOptions makeOptions(bool useGpu, std::string& warn) {
        Ort::SessionOptions so;
        so.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        so.SetIntraOpNumThreads(2);
        if (useGpu) {
            so.DisableMemPattern();
            so.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
            OrtStatus* st = OrtSessionOptionsAppendExecutionProvider_DML(so, 0);
            if (st) { warn = std::string("DirectML unavailable, CPU: ") + Ort::GetApi().GetErrorMessage(st);
                      Ort::GetApi().ReleaseStatus(st); }
        }
        return so;
    }
};

RvcEngine::RvcEngine() : impl_(new Impl()) {}
RvcEngine::~RvcEngine() = default;

static bool loadSession(RvcEngine::Impl* impl, SessionBundle& b, const std::wstring& path,
                        bool useGpu, std::string& info, std::string& err) {
    try {
        std::string warn;
        auto so = impl->makeOptions(useGpu, warn);
        b.session = std::make_unique<Ort::Session>(impl->env, path.c_str(), so);
        b.introspect();
        if (!warn.empty()) info += " | " + warn;
        return true;
    } catch (const std::exception& e) { err = e.what(); return false; }
}

bool RvcEngine::loadEncoder(const std::wstring& path) {
    std::string err;
    if (loadSession(impl_.get(), impl_->encoder, path, useGpu, info_, err)) {
        encoderLoaded_ = true; info_ = "Encoder loaded" + info_; return true;
    }
    lastError_ = "Encoder load failed: " + err; encoderLoaded_ = false; return false;
}

bool RvcEngine::loadRmvpe(const std::wstring& path) {
    std::string err;
    if (loadSession(impl_.get(), impl_->rmvpe, path, useGpu, info_, err)) {
        rmvpeLoaded_ = true; return true;
    }
    lastError_ = "RMVPE load failed: " + err; rmvpeLoaded_ = false; return false;
}

bool RvcEngine::loadModel(const std::wstring& path) {
    std::string err;
    if (!loadSession(impl_.get(), impl_->model, path, useGpu, info_, err)) {
        lastError_ = "Model load failed: " + err; modelLoaded_ = false; return false;
    }
    modelLoaded_ = true;
    try {
        Ort::AllocatorWithDefaultOptions alloc;
        auto meta = impl_->model.session->GetModelMetadata();
        for (auto& k : meta.GetCustomMetadataMapKeysAllocated(alloc)) {
            std::string key = k.get();
            if (key == "sr" || key == "sample_rate") {
                auto v = meta.LookupCustomMetadataMapAllocated(key.c_str(), alloc);
                if (v) { int sr = std::atoi(v.get()); if (sr >= 16000 && sr <= 96000) modelSampleRate = sr; }
            }
        }
    } catch (...) {}
    std::string names;
    for (auto& n : impl_->model.inNames) names += n + " ";
    info_ = "Model loaded | inputs: " + names;
    return true;
}

void RvcEngine::unloadModel() { impl_->model.session.reset(); modelLoaded_ = false; }

bool RvcEngine::loadIndex(const std::wstring& featPath) {
    std::ifstream f(featPath, std::ios::binary);
    if (!f) { lastError_ = "index .feat not found"; indexLoaded_ = false; return false; }
    int32_t hdr[2];
    f.read((char*)hdr, sizeof(hdr));
    if (!f || hdr[0] <= 0 || hdr[1] <= 0) { lastError_ = "bad .feat header"; indexLoaded_ = false; return false; }
    impl_->idxN = hdr[0]; impl_->idxDim = hdr[1];
    size_t total = (size_t)impl_->idxN * impl_->idxDim;
    impl_->bigNpy.resize(total);
    f.read((char*)impl_->bigNpy.data(), total * sizeof(float));
    if (!f) { lastError_ = "truncated .feat"; indexLoaded_ = false; return false; }
    // precompute squared norms
    impl_->bigNorm.resize(impl_->idxN);
    for (int i = 0; i < impl_->idxN; i++) {
        const float* v = &impl_->bigNpy[(size_t)i * impl_->idxDim];
        float s = 0; for (int d = 0; d < impl_->idxDim; d++) s += v[d] * v[d];
        impl_->bigNorm[i] = s;
    }
    indexLoaded_ = true;
    return true;
}

void RvcEngine::clearIndex() { impl_->bigNpy.clear(); impl_->bigNorm.clear(); impl_->idxN = 0; indexLoaded_ = false; }

void RvcEngine::warmup() {
    if (!ready()) return;
    std::vector<float> dummy(12800, 0.0f), out;   // ~800 ms @16k
    std::mt19937 r(1);
    std::normal_distribution<float> d(0.0f, 0.01f);
    for (auto& v : dummy) v = d(r);
    process(dummy.data(), dummy.size(), out);
}

// ---- RMVPE decode: hidden [T,360] -> f0[T] (to_local_average_cents) ----
static void rmvpeDecode(const float* hidden, int T, const std::vector<float>& cents,
                        float thred, std::vector<float>& f0) {
    f0.resize(T);
    for (int t = 0; t < T; t++) {
        const float* row = hidden + (size_t)t * 360;
        int center = 0; float mx = row[0];
        for (int i = 1; i < 360; i++) if (row[i] > mx) { mx = row[i]; center = i; }
        // window ±4 in padded space (center+4 shifts); padded sal[i+4]=row[i]
        int cp = center + 4;
        float ps = 0, ws = 0;
        for (int k = cp - 4; k <= cp + 4; k++) {
            float sal = (k - 4 >= 0 && k - 4 < 360) ? row[k - 4] : 0.0f;
            ps += sal * cents[k];
            ws += sal;
        }
        float dv = (ws > 0) ? ps / ws : 0.0f;
        if (mx <= thred || dv <= 0) f0[t] = 0.0f;
        else f0[t] = 10.0f * std::pow(2.0f, dv / 1200.0f);
    }
}

static int64_t f0ToCoarse(float f0) {
    const float f0_min = 50.0f, f0_max = 1100.0f;
    const float mel_min = 1127.0f * std::log(1.0f + f0_min / 700.0f);
    const float mel_max = 1127.0f * std::log(1.0f + f0_max / 700.0f);
    if (f0 <= 0.0f) return 1;
    float mel = 1127.0f * std::log(1.0f + f0 / 700.0f);
    float c = (mel - mel_min) * 254.0f / (mel_max - mel_min) + 1.0f;
    c = std::clamp(c, 1.0f, 255.0f);
    return (int64_t)std::lround(c);
}

// k=8 nearest-neighbour blend of one 768-d feature frame with the target bank.
static void indexBlendFrame(RvcEngine::Impl* impl, float* feat, int dim, float rate) {
    const int K = 8;
    int bestIdx[K]; float bestDist[K];
    for (int k = 0; k < K; k++) { bestIdx[k] = -1; bestDist[k] = 1e30f; }
    // |q|^2
    float qn = 0; for (int d = 0; d < dim; d++) qn += feat[d] * feat[d];
    const float* bank = impl->bigNpy.data();
    for (int i = 0; i < impl->idxN; i++) {
        const float* v = bank + (size_t)i * dim;
        float dot = 0;
        for (int d = 0; d < dim; d++) dot += feat[d] * v[d];
        float dist = qn + impl->bigNorm[i] - 2.0f * dot;   // L2^2
        if (dist < bestDist[K - 1]) {
            int p = K - 1;
            while (p > 0 && bestDist[p - 1] > dist) { bestDist[p] = bestDist[p - 1]; bestIdx[p] = bestIdx[p - 1]; p--; }
            bestDist[p] = dist; bestIdx[p] = i;
        }
    }
    if (bestIdx[K - 1] < 0) return;   // fewer than K vectors
    // weight = square(1/score); score = distance (faiss returns L2^2)
    float w[K], wsum = 0;
    for (int k = 0; k < K; k++) { float s = std::max(bestDist[k], 1e-8f); w[k] = 1.0f / (s * s); wsum += w[k]; }
    for (int k = 0; k < K; k++) w[k] /= wsum;
    for (int d = 0; d < dim; d++) {
        float acc = 0;
        for (int k = 0; k < K; k++) acc += impl->bigNpy[(size_t)bestIdx[k] * dim + d] * w[k];
        feat[d] = acc * rate + (1.0f - rate) * feat[d];
    }
}

bool RvcEngine::process(const float* audio16k, size_t n, std::vector<float>& out) {
    if (!ready() || n == 0) return false;
    auto t0 = std::chrono::steady_clock::now();
    try {
        Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

        // ---------- 1) ContentVec features ----------
        std::vector<float> audio(audio16k, audio16k + n);
        SessionBundle& enc = impl_->encoder;
        bool rank3 = !enc.inShapes.empty() && enc.inShapes[0].size() == 3;
        std::vector<int64_t> ashape = rank3 ? std::vector<int64_t>{1, 1, (int64_t)n}
                                            : std::vector<int64_t>{1, (int64_t)n};
        Ort::Value audioT = Ort::Value::CreateTensor<float>(mem, audio.data(), audio.size(),
                                                            ashape.data(), ashape.size());
        const char* encIn[1]  = { enc.inNames[0].c_str() };
        const char* encOut[1] = { enc.outNames[0].c_str() };
        auto _tA = std::chrono::steady_clock::now();
        auto encRes = enc.session->Run(Ort::RunOptions{nullptr}, encIn, &audioT, 1, encOut, 1);
        auto fs = encRes[0].GetTensorTypeAndShapeInfo().GetShape();
        if (fs.size() != 3) { lastError_ = "bad encoder output"; return false; }
        int64_t T = fs[1], C = fs[2];
        const float* feats = encRes[0].GetTensorData<float>();

        // ---------- 2) duplicate last frame (reference: cat(feats, feats[-1])) ----------
        int64_t Tc = T + 1;
        std::vector<float> fbuf((size_t)Tc * C);
        std::memcpy(fbuf.data(), feats, (size_t)T * C * sizeof(float));
        std::memcpy(&fbuf[(size_t)T * C], &feats[(size_t)(T - 1) * C], (size_t)C * sizeof(float));

        auto _tEnc = std::chrono::steady_clock::now();
        // ---------- 3) index retrieval blend (per pre-upsample frame) ----------
        if (indexLoaded_ && indexRate > 0.0f && C == impl_->idxDim) {
            int nth = std::max(1u, std::thread::hardware_concurrency());
            nth = std::min(nth, (int)Tc);
            std::vector<std::thread> pool;
            auto worker = [&](int lo, int hi) {
                for (int t = lo; t < hi; t++)
                    indexBlendFrame(impl_.get(), &fbuf[(size_t)t * C], (int)C, indexRate);
            };
            int per = ((int)Tc + nth - 1) / nth;
            for (int s = 0; s < (int)Tc; s += per) pool.emplace_back(worker, s, std::min(s + per, (int)Tc));
            for (auto& th : pool) th.join();
        }

        // ---------- 4) upsample x2 (nearest), trim to p_len ----------
        int64_t p_len = (int64_t)(n / 160);
        int64_t T2 = Tc * 2;
        int64_t pl = std::min(p_len, T2);
        std::vector<float> phone((size_t)pl * C);
        for (int64_t t = 0; t < pl; t++)
            std::memcpy(&phone[(size_t)t * C], &fbuf[(size_t)(t / 2) * C], (size_t)C * sizeof(float));

        auto _tIdx = std::chrono::steady_clock::now();
        // ---------- 5) RMVPE pitch ----------
        // pad audio to N = 5120*k - 160 so mel frames are a multiple of 32
        size_t Nr = n;
        {
            size_t need = 5120 * ((n + 800 - 1) / 5120 + 1) - 160;
            Nr = need;
        }
        std::vector<float> rmAudio(Nr, 0.0f);
        std::memcpy(rmAudio.data(), audio.data(), n * sizeof(float));   // gained audio
        SessionBundle& rm = impl_->rmvpe;
        std::vector<int64_t> rshape{1, (int64_t)Nr};
        Ort::Value rmT = Ort::Value::CreateTensor<float>(mem, rmAudio.data(), rmAudio.size(),
                                                         rshape.data(), 2);
        const char* rmIn[1]  = { rm.inNames[0].c_str() };
        const char* rmOut[1] = { rm.outNames[0].c_str() };
        auto rmRes = rm.session->Run(Ort::RunOptions{nullptr}, rmIn, &rmT, 1, rmOut, 1);
        auto hs = rmRes[0].GetTensorTypeAndShapeInfo().GetShape();
        int Th = (int)hs[1];
        const float* hidden = rmRes[0].GetTensorData<float>();
        std::vector<float> f0;
        rmvpeDecode(hidden, Th, impl_->cents, 0.03f, f0);

        float shift = std::pow(2.0f, (float)pitchSemitones / 12.0f);
        std::vector<int64_t> pitch((size_t)pl);
        std::vector<float>   pitchf((size_t)pl);
        for (int64_t t = 0; t < pl; t++) {
            float v = (t < (int64_t)f0.size()) ? f0[(size_t)t] : 0.0f;
            if (v > 0) v *= shift; else v = 0.0f;
            pitchf[(size_t)t] = v;
            pitch[(size_t)t]  = f0ToCoarse(v);
        }

        auto _tRm = std::chrono::steady_clock::now();
        // ---------- 6) generator ----------
        SessionBundle& mdl = impl_->model;
        std::vector<Ort::Value> inputs;
        std::vector<const char*> inNames;
        std::vector<int64_t> phoneShape{1, pl, C}, lenShape{1}, pitchShape{1, pl};
        int64_t plen = pl, sid = speakerId;
        std::vector<float> rnd;
        for (auto& name : mdl.inNames) {
            inNames.push_back(name.c_str());
            if (name == "phone" || name == "feats")
                inputs.emplace_back(Ort::Value::CreateTensor<float>(mem, phone.data(), phone.size(), phoneShape.data(), 3));
            else if (name == "phone_lengths" || name == "p_len")
                inputs.emplace_back(Ort::Value::CreateTensor<int64_t>(mem, &plen, 1, lenShape.data(), 1));
            else if (name == "pitch")
                inputs.emplace_back(Ort::Value::CreateTensor<int64_t>(mem, pitch.data(), pitch.size(), pitchShape.data(), 2));
            else if (name == "pitchf" || name == "nsff0")
                inputs.emplace_back(Ort::Value::CreateTensor<float>(mem, pitchf.data(), pitchf.size(), pitchShape.data(), 2));
            else if (name == "ds" || name == "sid")
                inputs.emplace_back(Ort::Value::CreateTensor<int64_t>(mem, &sid, 1, lenShape.data(), 1));
            else if (name == "rnd") {
                rnd.resize((size_t)(192 * pl));
                std::normal_distribution<float> dist(0.0f, 1.0f);
                for (auto& v : rnd) v = dist(impl_->rng);
                std::vector<int64_t> rndShape{1, 192, pl};
                inputs.emplace_back(Ort::Value::CreateTensor<float>(mem, rnd.data(), rnd.size(), rndShape.data(), 3));
            } else { lastError_ = "unknown model input: " + name; return false; }
        }
        const char* mOut[1] = { mdl.outNames[0].c_str() };
        auto res = mdl.session->Run(Ort::RunOptions{nullptr}, inNames.data(), inputs.data(), inputs.size(), mOut, 1);
        auto os = res[0].GetTensorTypeAndShapeInfo().GetShape();
        size_t total = 1; for (auto d : os) total *= (size_t)std::max<int64_t>(d, 1);
        const float* ao = res[0].GetTensorData<float>();
        out.assign(ao, ao + total);

        auto _tGen = std::chrono::steady_clock::now();
#ifdef VV_PROFILE
        fprintf(stderr, "  enc %.0f | idx %.0f (Tc=%lld N=%d) | rmvpe %.0f | gen %.0f ms\n",
            std::chrono::duration<double,std::milli>(_tEnc-_tA).count(),
            std::chrono::duration<double,std::milli>(_tIdx-_tEnc).count(), (long long)Tc, impl_->idxN,
            std::chrono::duration<double,std::milli>(_tRm-_tIdx).count(),
            std::chrono::duration<double,std::milli>(_tGen-_tRm).count());
#endif
        lastInferMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return true;
    } catch (const std::exception& e) {
        lastError_ = std::string("Inference failed: ") + e.what();
        return false;
    }
}

} // namespace voice
