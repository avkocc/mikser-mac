// ============================================================================
//  De-Ess – a gentle de-esser for vocals                                 v0.1
//
//  What makes it gentle:
//   - It listens to how much of the sound is "S" compared with the whole voice, not to how loud it is.
//     So it works the same on a quiet and on a loud take, and it leaves bright vowels alone.
//   - It only turns down the part above the frequency you set (a shelf that dips), never the whole voice,
//     unless you choose Wide.
//   - Soft knee, a ceiling on how much it may take (Range), and it starts turning down a moment before the
//     S arrives (1.5 ms look-ahead) and lets go slowly – nothing snaps.
//
//  Plain C++, no JUCE.   g++ -O2 -std=c++17 -ISource/DeEss Tests/DeEssTest.cpp
// ============================================================================
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

class DeEssEngine
{
public:
    static constexpr float lookAheadMs = 1.5f;
    static constexpr float attackMs = 1.0f, releaseMs = 70.0f;       // of the gain itself
    static constexpr float kneeDb = 8.0f;                            // wide: the dip comes in gradually
    static constexpr float gateDb = -62.0f;                          // below this the top is just noise floor: hands off
    // Amount 0..1 moves the threshold on "how much of the sound is S": -4 dB (almost nothing counts) .. -26 dB (acts early)
    static constexpr float thrAtZero = -4.0f, thrAtFull = -26.0f;

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate; nCh = std::clamp (channels, 1, 2);
        look = std::max (1, (int) std::lround (lookAheadMs * 0.001 * sr)); size = look + 8;
        for (auto& d : delay) d.assign ((size_t) size, 0.0f);
        aEnvA = coef (4.0f); aAtt = coef (attackMs); aRel = coef (releaseMs);
        setParams (0.5f, 6500.0f, 6.0f, false, false); reset();
    }
    void reset() { for (auto& d : delay) std::fill (d.begin(), d.end(), 0.0f); w = 0; envH = envF = 0.0f; gr = 0.0f; for (auto& f : det) f = {}; for (auto& f : band) f = {}; }
    int getLatencySamples() const { return look; }

    /** amount 0..1, frequencyHz 3000..12000, rangeDb 0..14 (the most it may take), wide = turn the whole voice down, listen = hear only what is taken out. */
    void setParams (float amount, float frequencyHz, float rangeDb, bool wideBand, bool listenToRemoved)
    {
        thr = thrAtZero + (thrAtFull - thrAtZero) * std::clamp (amount, 0.0f, 1.0f); off = amount <= 0.0005f;
        range = std::clamp (rangeDb, 0.0f, 14.0f); wide = wideBand; listen = listenToRemoved;
        const float hz = std::clamp (frequencyHz, 2000.0f, 14000.0f);
        if (hz != freq) { freq = hz; g = std::tan (3.14159265f * hz / (float) sr); a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    }

    void process (float* const* io, int numCh, int n)
    {
        const int chs = std::min (nCh, numCh); if (chs < 1) return;
        float most = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            // listen: the top of the voice against all of it
            // (by energy, not by peaks: the sharp edge of every vocal-cord pulse has top in it, but very little energy)
            float hi = 0.0f, full = 0.0f;
            for (int c = 0; c < chs; ++c) { const float x = io[c][i], h = highPass (x, det[c]); hi = std::max (hi, h * h); full = std::max (full, x * x); }
            envH += (hi - envH) * aEnvA; envF += (full - envF) * aEnvA;                 // a true average over about 4 ms, the same up and down
            const float hDb = 10.0f * std::log10 (envH + 1.0e-18f), share = hDb - 10.0f * std::log10 (envF + 1.0e-18f);   // 0 dB = it is all S
            float want = 0.0f;
            if (! off && hDb > gateDb)
            {
                const float over = share - thr;                                         // how far past the threshold
                const float soft = over <= -kneeDb * 0.5f ? 0.0f : (over >= kneeDb * 0.5f ? over : (over + kneeDb * 0.5f) * (over + kneeDb * 0.5f) / (2.0f * kneeDb));
                want = std::min (range, soft * 1.5f);
            }
            gr += (want - gr) * (want > gr ? aAtt : aRel); most = std::max (most, gr);
            const float keep = std::pow (10.0f, -gr / 20.0f);
            // act on the audio from 1.5 ms ago, so the dip is already there when the S starts
            const int r = (w - look + size) % size;
            for (int c = 0; c < chs; ++c)
            {
                delay[c][(size_t) w] = io[c][i]; const float x = delay[c][(size_t) r];
                const float top = wide ? x : highPass (x, band[c]), cut = top * (1.0f - keep);
                io[c][i] = listen ? cut : x - cut;
            }
            w = (w + 1) % size;
        }
        uiGr.store (most);
    }
    float getReductionDb() const { return uiGr.load(); }

private:
    struct SVF { float s1 = 0, s2 = 0; };
    float highPass (float x, SVF& f) const { const float v3 = x - f.s2, v1 = a1 * f.s1 + a2 * v3, v2 = f.s2 + a2 * f.s1 + a3 * v3; f.s1 = 2.0f * v1 - f.s1; f.s2 = 2.0f * v2 - f.s2; return x - k * v1 - v2; }
    float coef (float ms) const { return 1.0f - std::exp (-1.0f / (ms * 0.001f * (float) sr)); }
    static constexpr float k = 1.41421356f;
    double sr = 48000.0; int nCh = 2, look = 72, size = 80, w = 0;
    std::vector<float> delay[2]; SVF det[2], band[2];
    float thr = -15.0f, range = 6.0f, freq = 0.0f, g = 0, a1 = 0, a2 = 0, a3 = 0, envH = 0, envF = 0, gr = 0, aEnvA = 0, aAtt = 0, aRel = 0;
    bool wide = false, listen = false, off = false; std::atomic<float> uiGr { 0.0f };
};
