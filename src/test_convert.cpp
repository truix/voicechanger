// Offline validation harness: runs the real RvcEngine on a wav and writes output.
// Usage: test_convert <encoder.onnx> <model.onnx> <rmvpe.onnx> <index.feat|-> <in16k.wav> <out.wav> <pitch> <indexRate>
#include "voice/rvc_engine.h"
#include "dsp/dsp.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

static std::wstring w(const char* s) { return std::wstring(s, s + strlen(s)); }

// Minimal WAV reader: 16-bit or float PCM, returns mono float @ its sample rate.
static bool readWav(const char* path, std::vector<float>& out, int& sr) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char riff[4]; f.read(riff, 4);
    f.ignore(4);
    char wave[4]; f.read(wave, 4);
    uint16_t fmt = 1, ch = 1, bits = 16; uint32_t rate = 16000;
    while (f) {
        char id[4]; f.read(id, 4); if (!f) break;
        uint32_t sz; f.read((char*)&sz, 4);
        if (!memcmp(id, "fmt ", 4)) {
            f.read((char*)&fmt, 2); f.read((char*)&ch, 2);
            f.read((char*)&rate, 4); f.ignore(6); f.read((char*)&bits, 2);
            if (sz > 16) f.ignore(sz - 16);
        } else if (!memcmp(id, "data", 4)) {
            size_t nsamp = sz / (bits / 8);
            std::vector<char> raw(sz); f.read(raw.data(), sz);
            out.clear();
            for (size_t i = 0; i < nsamp; i += ch) {
                float v = 0;
                if (bits == 16) v = ((int16_t*)raw.data())[i] / 32768.0f;
                else if (bits == 32 && fmt == 3) v = ((float*)raw.data())[i];
                else if (bits == 32) v = ((int32_t*)raw.data())[i] / 2147483648.0f;
                out.push_back(v);
            }
            sr = rate; return true;
        } else f.ignore(sz);
    }
    return false;
}

static void writeWav(const char* path, const std::vector<float>& x, int sr) {
    std::ofstream f(path, std::ios::binary);
    uint32_t dataSz = (uint32_t)(x.size() * 2), ch = 1, byteRate = sr * 2;
    uint16_t blockAlign = 2, bits = 16, fmt = 1;
    uint32_t riffSz = 36 + dataSz;
    f.write("RIFF", 4); f.write((char*)&riffSz, 4); f.write("WAVE", 4);
    f.write("fmt ", 4); uint32_t sz16 = 16; f.write((char*)&sz16, 4);
    f.write((char*)&fmt, 2); f.write((char*)&ch, 2); f.write((char*)&sr, 4);
    f.write((char*)&byteRate, 4); f.write((char*)&blockAlign, 2); f.write((char*)&bits, 2);
    f.write("data", 4); f.write((char*)&dataSz, 4);
    for (float v : x) {
        int s = (int)(v * 32767.0f);
        if (s > 32767) s = 32767; if (s < -32768) s = -32768;
        int16_t o = (int16_t)s; f.write((char*)&o, 2);
    }
}

int main(int argc, char** argv) {
    if (argc < 9) { printf("args: enc model rmvpe index in out pitch idxrate\n"); return 1; }
    voice::RvcEngine eng;
    eng.useGpu = true;
    if (!eng.loadEncoder(w(argv[1]))) { printf("enc fail: %s\n", eng.lastError().c_str()); return 1; }
    if (!eng.loadModel(w(argv[2])))   { printf("model fail: %s\n", eng.lastError().c_str()); return 1; }
    if (!eng.loadRmvpe(w(argv[3])))   { printf("rmvpe fail: %s\n", eng.lastError().c_str()); return 1; }
    if (strcmp(argv[4], "-") != 0) {
        if (!eng.loadIndex(w(argv[4]))) printf("index fail: %s\n", eng.lastError().c_str());
        else printf("index loaded\n");
    }
    eng.pitchSemitones = atoi(argv[7]);
    eng.indexRate = (float)atof(argv[8]);

    std::vector<float> in; int sr = 0;
    if (!readWav(argv[5], in, sr)) { printf("read wav fail\n"); return 1; }
    printf("input %zu samples @ %d Hz\n", in.size(), sr);
    std::vector<float> in16;
    if (sr != 16000) { dsp::resample(in.data(), in.size(), sr, in16, 16000.0); }
    else in16 = in;

    bool rt = (argc >= 10 && strcmp(argv[9], "rt") == 0);
    if (!rt) {
        std::vector<float> out40;
        if (!eng.process(in16.data(), in16.size(), out40)) { printf("process fail: %s\n", eng.lastError().c_str()); return 1; }
        printf("output %zu samples @ %d Hz, infer %.0f ms\n", out40.size(), eng.modelSampleRate, eng.lastInferMs());
        writeWav(argv[6], out40, eng.modelSampleRate);
        printf("wrote %s\n", argv[6]);
        return 0;
    }

    // ---- real-time pipeline SIMULATION (mirrors pipeline.cpp at model SR) ----
    int SRm = eng.modelSampleRate;
    int chunkMs = (argc >= 11) ? atoi(argv[10]) : 320;
    int ctxMs   = (argc >= 12) ? atoi(argv[11]) : 400;
    size_t chunk16 = (size_t)(chunkMs * 16), ctx16 = (size_t)(ctxMs * 16);
    chunk16 = chunk16 / 320 * 320; ctx16 = ctx16 / 320 * 320;
    printf("[chunk %d ms, ctx %d ms]\n", chunkMs, ctxMs);
    size_t chunkM = (size_t)((size_t)chunkMs * SRm / 1000);   // emit length @model SR
    size_t xfM    = (size_t)(40 * SRm / 1000);                // 40ms crossfade
    // centered-emit: window = [past ctx | block | future lookahead], emit the
    // block from the middle so it has context on BOTH sides (no edge artifact).
    size_t look16 = ctx16;                         // future lookahead = context
    double ratio = (double)SRm / 16000.0;          // input16 sample -> output sample
    std::vector<float> outAll;
    double maxChunkMs = 0;
    int nchunks = 0;
    for (size_t ep = 0; ep + chunk16 <= in16.size(); ep += chunk16) {
        size_t wStart = (ep > ctx16) ? ep - ctx16 : 0;
        size_t wEnd = std::min(ep + chunk16 + look16, in16.size());
        std::vector<float> win(in16.begin() + wStart, in16.begin() + wEnd);
        std::vector<float> a;
        auto t0 = std::chrono::steady_clock::now();
        if (!eng.process(win.data(), win.size(), a)) { outAll.insert(outAll.end(), chunkM, 0.0f); continue; }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (ms > maxChunkMs) maxChunkMs = ms;
        nchunks++;
        // block position inside the window, mapped to output samples
        size_t blockOffIn = ep - wStart;                       // samples of past ctx actually present
        size_t o0 = (size_t)(blockOffIn * ratio);
        size_t o1 = (size_t)((blockOffIn + chunk16) * ratio);
        if (o1 > a.size()) o1 = a.size();
        if (o0 >= o1) { outAll.insert(outAll.end(), chunkM, 0.0f); continue; }
        outAll.insert(outAll.end(), a.begin() + o0, a.begin() + o1);
    }
    printf("RT-sim: %d chunks, max chunk time %.0f ms (budget %d ms), out %zu samples\n",
           nchunks, maxChunkMs, chunkMs, outAll.size());
    writeWav(argv[6], outAll, SRm);
    printf("wrote %s\n", argv[6]);
    return 0;
}
