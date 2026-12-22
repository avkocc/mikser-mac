// Mikser Multiband – four band compressor for the master or a beat, in the spirit of Logic's Multipressor.
// Plain C++ (no JUCE):   g++ -O2 -std=c++17 -ISource/Multi Tests/MultiTest.cpp
//
// Split: Linkwitz-Riley 24 dB/oct crossovers with phase compensation (all-passes), so with every band
// at 0 dB the four bands add back up to a flat line. Each band: its own compressor (soft knee, RMS-ish),
// make-up, solo and bypass. Zero latency.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#ifndef M_PI   // MSVC only has it with _USE_MATH_DEFINES
 #define M_PI 3.14159265358979323846
#endif

class MultiEngine
{
public:
    static constexpr int numBands = 4;
    struct Band { float thresholdDb = -18.0f, ratio = 2.0f, gainDb = 0.0f, attackMs = 20.0f, releaseMs = 150.0f; bool solo = false, bypass = false; };
    struct Params { std::array<float, 3> xover { 120.0f, 800.0f, 5000.0f }; std::array<Band, numBands> band {}; float outputDb = 0.0f; bool active = true; };

    void prepare (double sampleRate) { sr = sampleRate; fresh = true; design(); reset(); }
    void reset() { for (auto& c : ch) c = {}; for (auto& g : gr) g = 0.0; for (auto& e : env) e = 0.0; }
    void setParams (const Params& np)
    {
        std::array<float, 3> x = np.xover; std::sort (x.begin(), x.end());
        x[1] = std::max (x[1], x[0] * 1.25f); x[2] = std::max (x[2], x[1] * 1.25f);       // keep the bands apart
        const bool changed = x != p.xover; p = np; p.xover = x; if (changed) design();
        if (fresh) { fresh = false; for (int b = 0; b < numBands; ++b) gainNow[b] = target (b); outNow = std::pow (10.0, (p.active ? p.outputDb : 0.0) / 20.0); }
    }

    static float curveDb (float inDb, float thr, float ratio, float knee = 6.0f)
    {
        const float slope = 1.0f - 1.0f / std::max (1.0f, ratio), over = inDb - thr;
        if (std::abs (over) < knee * 0.5f) { const float x = over + knee * 0.5f; return slope * x * x / (2.0f * knee); }
        return over > 0.0f ? slope * over : 0.0f;
    }

    void process (float* const* io, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        bool anySolo = false; for (auto& b : p.band) anySolo = anySolo || b.solo;
        std::array<double, numBands> atk {}, rel {}, gT {};
        for (int b = 0; b < numBands; ++b) { atk[(size_t) b] = coef (p.band[(size_t) b].attackMs); rel[(size_t) b] = coef (p.band[(size_t) b].releaseMs); gT[(size_t) b] = target (b); }
        const double rmsC = coef (5.0f), smooth = coef (20.0f), outT = std::pow (10.0, (p.active ? p.outputDb : 0.0) / 20.0);
        std::array<float, numBands> maxGr {}, lvl {};

        for (int i = 0; i < n; ++i)
        {
            double split[2][numBands];
            for (int c = 0; c < numCh; ++c) splitSample (ch[(size_t) c], io[c][i], split[c]);

            double out[2] = { 0.0, 0.0 };
            for (int b = 0; b < numBands; ++b)
            {
                const auto& bp = p.band[(size_t) b];
                double pk = 0.0; for (int c = 0; c < numCh; ++c) pk = std::max (pk, std::abs (split[c][b]));
                env[b] += (pk * pk - env[b]) * rmsC;
                const double levelDb = 10.0 * std::log10 (env[b] + 1.0e-18) + 3.01;
                const double want = (p.active && ! bp.bypass) ? curveDb ((float) levelDb, bp.thresholdDb, bp.ratio) : 0.0;
                gr[b] += (want - gr[b]) * (want > gr[b] ? atk[(size_t) b] : rel[(size_t) b]);
                gainNow[b] += (gT[(size_t) b] - gainNow[b]) * smooth;
                const double g = std::pow (10.0, -gr[b] / 20.0) * gainNow[b];
                const bool audible = ! anySolo || bp.solo || ! p.active;
                for (int c = 0; c < numCh; ++c) if (audible) out[c] += split[c][b] * g;
                maxGr[(size_t) b] = std::max (maxGr[(size_t) b], (float) gr[b]);
                lvl[(size_t) b] = std::max (lvl[(size_t) b], (float) pk);
            }
            outNow += (outT - outNow) * smooth;
            for (int c = 0; c < numCh; ++c) io[c][i] = (float) (out[c] * outNow);
        }
        for (auto& e : env) if (e < 1.0e-20) e = 0.0;
        for (int b = 0; b < numBands; ++b) { reduction[b].store (maxGr[(size_t) b]); level[b].store (lvl[(size_t) b]); }
    }

    float getReductionDb (int b) const { return reduction[b].load(); }
    float getBandLevel (int b) const { return level[b].load(); }
    const Params& getParams() const { return p; }

    /** The split alone, for tests: the four bands of one sample of one channel. */
    void splitForTest (double x, double out[numBands]) { splitSample (ch[0], x, out); }

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct Sec { double z1 = 0, z2 = 0; double run (const Biquad& q, double x) { const double y = q.b0 * x + z1; z1 = q.b1 * x - q.a1 * y + z2; z2 = q.b2 * x - q.a2 * y; return y; } };
    // per channel: for each crossover LP (2 sections) and HP (2 sections); all-passes for phase alignment
    struct Chan { Sec lp[3][2], hp[3][2], apLow, apHigh; };

    Params p; double sr = 48000.0; bool fresh = true;
    Biquad lpC[3], hpC[3], apC[3];
    std::array<Chan, 2> ch {};
    double gr[numBands] {}, env[numBands] {}, gainNow[numBands] { 1, 1, 1, 1 }, outNow = 1.0;
    std::atomic<float> reduction[numBands] {}, level[numBands] {};

    double coef (float ms) const { return 1.0 - std::exp (-1.0 / (std::max (0.05f, ms) * 0.001 * sr)); }
    double target (int b) const { return (p.active && ! p.band[(size_t) b].bypass) ? std::pow (10.0, p.band[(size_t) b].gainDb / 20.0) : 1.0; }

    void design()
    {
        for (int k = 0; k < 3; ++k)
        {
            const double w = 2.0 * M_PI * std::min ((double) p.xover[(size_t) k], sr * 0.45) / sr, cw = std::cos (w), al = std::sin (w) / (2.0 * 0.70710678);
            const double a0 = 1.0 + al;
            lpC[k] = { (1 - cw) / 2 / a0, (1 - cw) / a0, (1 - cw) / 2 / a0, -2 * cw / a0, (1 - al) / a0 };
            hpC[k] = { (1 + cw) / 2 / a0, -(1 + cw) / a0, (1 + cw) / 2 / a0, -2 * cw / a0, (1 - al) / a0 };
            apC[k] = { (1 - al) / a0, -2 * cw / a0, 1.0, -2 * cw / a0, (1 - al) / a0 };
        }
    }

    // tree: split at the middle crossover, then each half again; each half gets the other half's all-pass
    void splitSample (Chan& c, double x, double* out)
    {
        double lo = c.lp[1][1].run (lpC[1], c.lp[1][0].run (lpC[1], x));
        double hi = c.hp[1][1].run (hpC[1], c.hp[1][0].run (hpC[1], x));
        lo = c.apLow.run (apC[2], lo);          // low half: phase of the top crossover
        hi = c.apHigh.run (apC[0], hi);         // high half: phase of the bottom crossover
        out[0] = c.lp[0][1].run (lpC[0], c.lp[0][0].run (lpC[0], lo));
        out[1] = c.hp[0][1].run (hpC[0], c.hp[0][0].run (hpC[0], lo));
        out[2] = c.lp[2][1].run (lpC[2], c.lp[2][0].run (lpC[2], hi));
        out[3] = c.hp[2][1].run (hpC[2], c.hp[2][0].run (hpC[2], hi));
    }
};
