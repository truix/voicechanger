// Drives the REAL AudioEngine + Pipeline (not a reimplementation) by pumping a
// 48k wav through the actual ring buffers, so any bug in pipeline.cpp /
// audio_engine.cpp ring/resample/gate code shows up.
// Usage: test_live <enc> <model> <rmvpe> <index|-> <in.wav> <out48.wav> <pitch> <idxrate>
#include "audio/audio_engine.h"
#include "voice/rvc_engine.h"
#include "voice/pipeline.h"
#include "dsp/dsp.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

static std::wstring w(const char* s) { return std::wstring(s, s + strlen(s)); }

static bool readWav(const char* path, std::vector<float>& out, int& sr) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    char t[4]; f.read(t, 4); f.ignore(4); f.read(t, 4);
    uint16_t fmt = 1, ch = 1, bits = 16; uint32_t rate = 16000;
    while (f) {
        char id[4]; f.read(id, 4); if (!f) break;
        uint32_t sz; f.read((char*)&sz, 4);
        if (!memcmp(id, "fmt ", 4)) { f.read((char*)&fmt,2); f.read((char*)&ch,2); f.read((char*)&rate,4); f.ignore(6); f.read((char*)&bits,2); if (sz>16) f.ignore(sz-16); }
        else if (!memcmp(id, "data", 4)) {
            size_t ns = sz / (bits/8); std::vector<char> raw(sz); f.read(raw.data(), sz); out.clear();
            for (size_t i = 0; i < ns; i += ch) {
                float v = 0;
                if (bits==16) v = ((int16_t*)raw.data())[i]/32768.0f;
                else if (bits==32 && fmt==3) v = ((float*)raw.data())[i];
                else if (bits==32) v = ((int32_t*)raw.data())[i]/2147483648.0f;
                out.push_back(v);
            }
            sr = rate; return true;
        } else f.ignore(sz);
    }
    return false;
}
static void writeWav(const char* path, const std::vector<float>& x, int sr) {
    std::ofstream f(path, std::ios::binary);
    uint32_t dataSz = (uint32_t)(x.size()*2); uint16_t bits=16, fmt=1, ch=1, ba=2; uint32_t br=sr*2, riff=36+dataSz, s16=16;
    f.write("RIFF",4); f.write((char*)&riff,4); f.write("WAVE",4); f.write("fmt ",4); f.write((char*)&s16,4);
    f.write((char*)&fmt,2); f.write((char*)&ch,2); f.write((char*)&sr,4); f.write((char*)&br,4); f.write((char*)&ba,2); f.write((char*)&bits,2);
    f.write("data",4); f.write((char*)&dataSz,4);
    for (float v : x) { int s=(int)(v*32767.0f); if(s>32767)s=32767; if(s<-32768)s=-32768; int16_t o=(int16_t)s; f.write((char*)&o,2); }
}

int main(int argc, char** argv) {
    if (argc < 9) { printf("args: enc model rmvpe index in out pitch idxrate\n"); return 1; }
    audio::AudioEngine eng;
    if (!eng.init()) { printf("audio init fail\n"); return 1; }
    voice::RvcEngine rvc; rvc.useGpu = true;
    if (!rvc.loadEncoder(w(argv[1]))) { printf("enc: %s\n", rvc.lastError().c_str()); return 1; }
    if (!rvc.loadModel(w(argv[2])))   { printf("model: %s\n", rvc.lastError().c_str()); return 1; }
    if (!rvc.loadRmvpe(w(argv[3])))   { printf("rmvpe: %s\n", rvc.lastError().c_str()); return 1; }
    if (strcmp(argv[4], "-") && !rvc.loadIndex(w(argv[4]))) printf("index: %s\n", rvc.lastError().c_str());
    rvc.pitchSemitones = atoi(argv[7]); rvc.indexRate = (float)atof(argv[8]);
    rvc.warmup();

    voice::Pipeline pipe(eng, rvc);

    std::vector<float> in; int sr = 0;
    if (!readWav(argv[5], in, sr)) { printf("read fail\n"); return 1; }
    std::vector<float> in48;
    if (sr != 48000) dsp::resample(in.data(), in.size(), sr, in48, 48000.0);
    else in48 = in;
    printf("input %zu samples @48k\n", in48.size());

    eng.setProcessing(true);
    pipe.start();

    std::vector<float> out;
    size_t pos = 0; float buf[4096];
    int idleRounds = 0;
    while (idleRounds < 60) {
        size_t canW = eng.inputRing().availableWrite();
        size_t wr = std::min(canW, in48.size() - pos);
        if (wr) { eng.inputRing().write(in48.data() + pos, wr); pos += wr; }
        size_t got = 0, r;
        while ((r = eng.outputRing().read(buf, 4096)) > 0) { out.insert(out.end(), buf, buf + r); got += r; }
        if (pos >= in48.size() && got == 0) idleRounds++; else idleRounds = 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    pipe.stop();
    // drain remainder
    size_t r; while ((r = eng.outputRing().read(buf, 4096)) > 0) out.insert(out.end(), buf, buf + r);

    printf("output %zu samples @48k (%.1f s)\n", out.size(), out.size() / 48000.0);
    writeWav(argv[6], out, 48000);
    printf("wrote %s\n", argv[6]);
    eng.shutdown();
    return 0;
}
