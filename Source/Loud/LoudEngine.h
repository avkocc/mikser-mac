// Mikser Loudness – loudness meter after ITU-R BS.1770-4 / EBU R128, in the spirit of Logic's Loudness Meter.
// Plain C++ (no JUCE):   g++ -O2 -std=c++17 -ISource/Loud Tests/LoudTest.cpp
//
//   Momentary  – last 400 ms        Short-term – last 3 s
//   Integrated – the whole song, gated (-70 LUFS absolute, -10 LU relative)
//   Range (LRA) – spread of the short-term loudness (10th to 95th percentile, -20 LU relative gate)
//   True Peak  – 4x oversampled peak, what a converter or an MP3/AAC encoder will see
// Audio passes untouched.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#ifndef M_PI   // MSVC only has it with _USE_MATH_DEFINES
 #define M_PI 3.14159265358979323846
#endif

class LoudEngine
{
public:
    static constexpr int historySize = 600;   // short-term values, one per 100 ms = the last 60 seconds

    LoudEngine() { reset(); }

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate; numCh = std::clamp (channels, 1, 2);
        blockLen = (int) std::lround (sr * 0.1);
        designKWeighting(); designTruePeak();
        reset();
    }

    void reset()
    {
        for (auto& c : kState) c = {};
        for (auto& t : tpHist) t.fill (0.0f);
        tpPos = 0; blockAcc = 0.0; blockCount = 0; blocks.fill (0.0); blockIdx = 0; blocksSeen = 0;
        intHist.fill (0); lraHist.fill (0); intTotal = 0; lraTotal = 0; intEnergySum.fill (0.0);
        maxTruePeak = 0.0f; momentary.store (-200.0f); shortTerm.store (-200.0f); integrated.store (-200.0f); range.store (0.0f); truePeak.store (-200.0f);
        maxMomentary.store (-200.0f); maxShortTerm.store (-200.0f);
        for (auto& h : history) h.store (-200.0f);
        historyPos.store (0);
    }

    void process (const float* const* in, int channels, int n)
    {
        channels = std::min (channels, numCh);
        for (int i = 0; i < n; ++i)
        {
            double sum = 0.0;
            for (int c = 0; c < channels; ++c)
            {
                const double x = in[c][i];
                const double y = kState[c].b.run (kb, kState[c].a.run (ka, x));
                sum += y * y;                                   // both front channels weigh 1.0
                trackTruePeak (c, (float) x);
            }
            blockAcc += sum;
            if (++blockCount >= blockLen) finishBlock();
        }
        truePeak.store (maxTruePeak > 0.0f ? 20.0f * std::log10 (maxTruePeak) : -200.0f);
    }

    static float toLufs (double meanSquare) { return meanSquare > 0.0 ? (float) (-0.691 + 10.0 * std::log10 (meanSquare)) : -200.0f; }

    std::atomic<float> momentary { -200.0f }, shortTerm { -200.0f }, integrated { -200.0f }, range { 0.0f }, truePeak { -200.0f }, maxMomentary { -200.0f }, maxShortTerm { -200.0f };
    std::array<std::atomic<float>, historySize> history {};
    std::atomic<int> historyPos { 0 };

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct Sec { double z1 = 0, z2 = 0; double run (const Biquad& q, double x) { const double y = q.b0 * x + z1; z1 = q.b1 * x - q.a1 * y + z2; z2 = q.b2 * x - q.a2 * y; return y; } };
    struct KState { Sec a, b; };

    double sr = 48000.0; int numCh = 2, blockLen = 4800;
    Biquad ka, kb; std::array<KState, 2> kState {};
    double blockAcc = 0.0; int blockCount = 0;
    std::array<double, 30> blocks {}; int blockIdx = 0; long blocksSeen = 0;     // the last 3 s as 100 ms pieces

    // gating by histogram: 0.1 LU bins from -70 to +10 LUFS (so integrated and LRA cost nothing over a long song)
    static constexpr int histBins = 800;
    static constexpr float histLow = -70.0f;
    std::array<long, histBins> intHist {}, lraHist {}; long intTotal = 0, lraTotal = 0;
    std::array<double, histBins> intEnergySum {};

    // true peak: 4x polyphase interpolation
    static constexpr int tpTaps = 12;   // per phase
    std::array<std::array<float, tpTaps>, 4> tpCoef {};
    std::array<std::array<float, tpTaps>, 2> tpHist {}; int tpPos = 0; float maxTruePeak = 0.0f;

    void designKWeighting()
    {
        // pre-filter (high shelf) and RLB weighting (high pass) for any sample rate (same derivation as libebur128);
        // at 48 kHz this gives exactly the coefficients printed in BS.1770
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (M_PI * f0 / sr), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            ka = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan (M_PI * f0 / sr), a0 = 1.0 + K / Q + K * K;
            kb = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        }
    }

    void designTruePeak()
    {
        // windowed sinc, 48 taps, cut-off a little under the original Nyquist
        const int N = tpTaps * 4; std::array<double, tpTaps * 4> h {};
        for (int k = 0; k < N; ++k)
        {
            const double t = (k - (N - 1) * 0.5) / 4.0;
            const double sinc = std::abs (t) < 1e-9 ? 1.0 : std::sin (M_PI * t * 0.95) / (M_PI * t * 0.95);
            const double win = 0.42 - 0.5 * std::cos (2 * M_PI * k / (N - 1)) + 0.08 * std::cos (4 * M_PI * k / (N - 1));
            h[(size_t) k] = sinc * win * 0.95;
        }
        for (int ph = 0; ph < 4; ++ph)
        {
            double sum = 0.0; for (int k = 0; k < tpTaps; ++k) sum += h[(size_t) (k * 4 + ph)];
            for (int k = 0; k < tpTaps; ++k) tpCoef[(size_t) ph][(size_t) k] = (float) (h[(size_t) (k * 4 + ph)] / sum);    // each phase passes DC at unity
        }
    }

    void trackTruePeak (int c, float x)
    {
        auto& h = tpHist[(size_t) c];
        if (c == 0) tpPos = (tpPos + 1) % tpTaps;
        h[(size_t) tpPos] = x;
        float m = std::abs (x);
        for (int ph = 0; ph < 4; ++ph)
        {
            float acc = 0.0f;
            for (int k = 0; k < tpTaps; ++k) acc += tpCoef[(size_t) ph][(size_t) k] * h[(size_t) ((tpPos - k + tpTaps) % tpTaps)];
            m = std::max (m, std::abs (acc));
        }
        maxTruePeak = std::max (maxTruePeak, m);
    }

    static int binOf (float lufs) { return std::clamp ((int) std::floor ((lufs - histLow) * 10.0f), 0, histBins - 1); }
    static float lufsOfBin (int b) { return histLow + ((float) b + 0.5f) * 0.1f; }

    void finishBlock()
    {
        blocks[(size_t) blockIdx] = blockAcc / (double) blockLen; blockIdx = (blockIdx + 1) % (int) blocks.size(); ++blocksSeen;
        blockAcc = 0.0; blockCount = 0;

        auto meanOf = [this] (int count) { double s = 0.0; const int have = (int) std::min<long> (count, blocksSeen); for (int k = 1; k <= have; ++k) s += blocks[(size_t) ((blockIdx - k + (int) blocks.size()) % (int) blocks.size())]; return have > 0 ? s / count : 0.0; };
        const double ms400 = meanOf (4), ms3s = meanOf (30);
        const float m = blocksSeen >= 4 ? toLufs (ms400) : -200.0f, s = blocksSeen >= 30 ? toLufs (ms3s) : -200.0f;
        momentary.store (m); if (m > maxMomentary.load()) maxMomentary.store (m);
        if (blocksSeen >= 30) { shortTerm.store (s); if (s > maxShortTerm.load()) maxShortTerm.store (s); }
        else shortTerm.store (blocksSeen >= 4 ? toLufs (meanOf ((int) blocksSeen)) : -200.0f);

        const int hp = historyPos.load(); history[(size_t) hp].store (blocksSeen >= 30 ? s : m); historyPos.store ((hp + 1) % historySize);

        // integrated: every 400 ms block (75 % overlap), gated
        if (blocksSeen >= 4 && m > histLow) { const int b = binOf (m); ++intHist[(size_t) b]; intEnergySum[(size_t) b] += ms400; ++intTotal; }
        if (intTotal > 0)
        {
            double sum = 0.0; long cnt = 0; for (int b = 0; b < histBins; ++b) { sum += intEnergySum[(size_t) b]; cnt += intHist[(size_t) b]; }
            const float rel = toLufs (sum / (double) cnt) - 10.0f;
            double s2 = 0.0; long c2 = 0; for (int b = 0; b < histBins; ++b) if (lufsOfBin (b) >= rel) { s2 += intEnergySum[(size_t) b]; c2 += intHist[(size_t) b]; }
            integrated.store (c2 > 0 ? toLufs (s2 / (double) c2) : -200.0f);
        }

        // loudness range: short-term values every 100 ms, gated -70 absolute and -20 LU relative
        if (blocksSeen >= 30 && s > histLow) { ++lraHist[(size_t) binOf (s)]; ++lraTotal; }
        if (lraTotal > 1)
        {
            double e = 0.0; for (int b = 0; b < histBins; ++b) e += (double) lraHist[(size_t) b] * std::pow (10.0, (lufsOfBin (b) + 0.691) / 10.0);
            const float rel = toLufs (e / (double) lraTotal) - 20.0f;
            long n = 0; for (int b = binOf (rel); b < histBins; ++b) n += lraHist[(size_t) b];
            if (n > 1)
            {
                auto pct = [&] (double q) { const long want = (long) std::ceil (q * (double) n); long acc = 0; for (int b = binOf (rel); b < histBins; ++b) { acc += lraHist[(size_t) b]; if (acc >= want) return lufsOfBin (b); } return lufsOfBin (histBins - 1); };
                range.store (std::max (0.0f, pct (0.95) - pct (0.10)));
            }
        }
    }
};
