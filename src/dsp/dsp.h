#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace dsp {

// One-pole-cascade (2nd order) lowpass, applied in-place. Cheap anti-alias
// prefilter for downsampling. cutoffHz relative to sampleRate.
inline void lowpass(std::vector<float>& x, double sampleRate, double cutoffHz) {
    if (x.empty()) return;
    double dt = 1.0 / sampleRate;
    double rc = 1.0 / (2.0 * 3.14159265358979 * cutoffHz);
    float a = (float)(dt / (rc + dt));
    // forward two-pole
    float y1 = x[0], y2 = x[0];
    for (size_t i = 0; i < x.size(); i++) {
        y1 += a * (x[i] - y1);
        y2 += a * (y1 - y2);
        x[i] = y2;
    }
}

// Cubic Hermite resampler (good quality for speech, cheap, stateless per chunk).
// When downsampling, applies an anti-aliasing lowpass at ~0.45*outRate first.
inline void resample(const float* in, size_t inN, double inRate, std::vector<float>& out, double outRate) {
    if (inN == 0) { out.clear(); return; }
    // anti-alias prefilter for downsampling
    std::vector<float> pre;
    if (outRate < inRate) {
        pre.assign(in, in + inN);
        lowpass(pre, inRate, 0.45 * outRate);
        in = pre.data();
    }
    double ratio = inRate / outRate;
    size_t outN = (size_t)std::floor((double)inN / ratio);
    out.resize(outN);
    for (size_t i = 0; i < outN; i++) {
        double srcPos = i * ratio;
        long   i1 = (long)srcPos;
        double t  = srcPos - i1;
        long i0 = i1 - 1, i2 = i1 + 1, i3 = i1 + 2;
        auto S = [&](long idx) -> float {
            if (idx < 0) idx = 0;
            if (idx >= (long)inN) idx = (long)inN - 1;
            return in[idx];
        };
        float y0 = S(i0), y1 = S(i1), y2 = S(i2), y3 = S(i3);
        float a = (float)(-0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3);
        float b = (float)(y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3);
        float c = (float)(-0.5 * y0 + 0.5 * y2);
        out[i] = (float)(((a * t + b) * t + c) * t + y1);
    }
}

// YIN pitch detection. Returns f0 in Hz per hop (0 = unvoiced).
// sr is the input sample rate (use 16000), hop the analysis step.
inline void yinPitch(const float* x, size_t n, int sr, int hop, int frameLen,
                     float fmin, float fmax, float threshold, std::vector<float>& f0out) {
    int tauMax = (int)(sr / fmin);
    int tauMin = (int)(sr / fmax);
    if (tauMax >= frameLen) tauMax = frameLen - 1;
    size_t numFrames = (n >= (size_t)frameLen) ? (n - frameLen) / hop + 1 : 0;
    f0out.assign(numFrames, 0.0f);

    std::vector<float> d(tauMax + 1), cmnd(tauMax + 1);
    for (size_t f = 0; f < numFrames; f++) {
        const float* w = x + f * hop;
        d[0] = 0;
        for (int tau = 1; tau <= tauMax; tau++) {
            float sum = 0;
            int lim = frameLen - tau;
            for (int j = 0; j < lim; j++) {
                float diff = w[j] - w[j + tau];
                sum += diff * diff;
            }
            d[tau] = sum;
        }
        // cumulative mean normalized difference
        cmnd[0] = 1.0f;
        float running = 0;
        for (int tau = 1; tau <= tauMax; tau++) {
            running += d[tau];
            cmnd[tau] = (running > 1e-12f) ? d[tau] * tau / running : 1.0f;
        }
        int tauEst = -1;
        for (int tau = tauMin; tau <= tauMax; tau++) {
            if (cmnd[tau] < threshold) {
                while (tau + 1 <= tauMax && cmnd[tau + 1] < cmnd[tau]) tau++;
                tauEst = tau;
                break;
            }
        }
        if (tauEst < 0) {
            // fall back to global min if it is reasonably periodic
            float best = 1e9f; int bestTau = -1;
            for (int tau = tauMin; tau <= tauMax; tau++)
                if (cmnd[tau] < best) { best = cmnd[tau]; bestTau = tau; }
            if (best < 0.35f) tauEst = bestTau;
        }
        if (tauEst > 0) {
            // parabolic interpolation around tauEst
            float betterTau = (float)tauEst;
            if (tauEst > 1 && tauEst < tauMax) {
                float s0 = cmnd[tauEst - 1], s1 = cmnd[tauEst], s2 = cmnd[tauEst + 1];
                float denom = 2.0f * (2.0f * s1 - s2 - s0);
                if (std::fabs(denom) > 1e-12f)
                    betterTau += (s2 - s0) / denom;
            }
            f0out[f] = (float)sr / betterTau;
        }
    }
}

// Median-ish smoothing for f0 tracks (3-point).
inline void smoothF0(std::vector<float>& f0) {
    if (f0.size() < 3) return;
    std::vector<float> c = f0;
    for (size_t i = 1; i + 1 < c.size(); i++) {
        float a = c[i - 1], b = c[i], d = c[i + 1];
        // median of 3
        float m = (a > b) ? ((b > d) ? b : ((a > d) ? d : a))
                          : ((a > d) ? a : ((b > d) ? d : b));
        f0[i] = m;
    }
}

} // namespace dsp
