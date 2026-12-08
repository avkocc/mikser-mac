// ============================================================================
//  Limit – a clean brickwall limiter for the master or a vocal bus        v0.1
//
//  Nothing gets past the Ceiling. The limiter looks 3 ms ahead, so the gain is already down when a peak arrives
//  (no clipping, no click), and comes back up at a speed that follows the music: fast after a single peak,
//  slower when it has been working for a while (so the bass does not pump or distort).
//
//    Gain      pushes the mix into the limiter: louder
//    Ceiling   the highest level that can come out. -1 dB leaves room for the peaks between samples that
//              appear when the song is turned into MP3 or played on a phone.
//    Release   how fast the level comes back
//
//  Plain C++, no JUCE.   g++ -O2 -std=c++17 -ISource/Limit Tests/LimitTest.cpp
// ============================================================================
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

class LimitEngine
{
public:
    static constexpr float lookAheadMs = 3.0f;
    static constexpr float slowShare = 0.5f, slowMs = 400.0f;       // the part of the release that follows how long it has been working

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate; nCh = std::clamp (channels, 1, 2);
        L = std::max (8, (int) std::lround (lookAheadMs * 0.001 * sr)); size = L + 4;
        for (auto& d : delay) d.assign ((size_t) size, 0.0f);
        ring.assign ((size_t) L, 1.0f); box.assign ((size_t) L, 1.0f); dq.assign ((size_t) L + 2, 0); dqVal.assign ((size_t) L + 2, 1.0f);
        aSlow = 1.0f - std::exp (-1.0f / (slowMs * 0.001f * (float) sr)); aSlowDown = 1.0f - std::exp (-1.0f / (0.08f * (float) sr)); aParam = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));
        setParams (0.0f, -1.0f, 120.0f); reset();
    }
    void reset()
    {
        for (auto& d : delay) std::fill (d.begin(), d.end(), 0.0f); std::fill (ring.begin(), ring.end(), 1.0f); std::fill (box.begin(), box.end(), 1.0f);
        w = 0; n = 0; head = tail = 0; env = 1.0f; slow = 1.0f; boxSum = (double) L; boxPos = 0; gainSm = gain; ceilSm = ceiling; uiGr.store (0.0f);
    }
    int getLatencySamples() const { return L; }
    /** gainDb 0..24, ceilingDb -12..0, releaseMs 10..1000 */
    void setParams (float gainDb, float ceilingDb, float releaseMs)
    {
        gain = std::pow (10.0f, std::clamp (gainDb, -12.0f, 24.0f) / 20.0f); ceiling = std::pow (10.0f, std::clamp (ceilingDb, -24.0f, 0.0f) / 20.0f);
        aRel = 1.0f - std::exp (-1.0f / (std::clamp (releaseMs, 5.0f, 2000.0f) * 0.001f * (float) sr));
    }

    void process (float* const* io, int numCh, int count)
    {
        const int chs = std::min (nCh, numCh); if (chs < 1) return;
        float most = 0.0f, pkIn = 0.0f, pkOut = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            gainSm += (gain - gainSm) * aParam; ceilSm += (ceiling - ceilSm) * aParam;
            float peak = 0.0f, x[2] = { 0.0f, 0.0f };
            for (int c = 0; c < chs; ++c) { pkIn = std::max (pkIn, std::abs (io[c][i])); x[c] = io[c][i] * gainSm; peak = std::max (peak, std::abs (x[c])); }
            // 1. the gain this sample needs
            const float need = peak > ceilSm ? ceilSm / peak : 1.0f;
            // 2. release: down at once, up at the Release speed; the slow part remembers how hard it has been working
            slow += (need - slow) * (need < slow ? aSlowDown : aSlow);          // one short peak hardly moves it; steady work does
            const float target = std::min (need, 1.0f);
            const float up = env + (std::min (1.0f, slow + (1.0f - slow) * (1.0f - slowShare)) - env) * aRel;
            env = std::min (target, std::max (env, up));
            // 3. look-ahead: the lowest value of the last L samples (sliding minimum) ...
            while (tail != head && dqVal[(size_t) ((tail + (int) dq.size() - 1) % (int) dq.size())] >= env) tail = (tail + (int) dq.size() - 1) % (int) dq.size();
            dq[(size_t) tail] = n; dqVal[(size_t) tail] = env; tail = (tail + 1) % (int) dq.size();
            if (dq[(size_t) head] <= n - L) head = (head + 1) % (int) dq.size();
            const float held = dqVal[(size_t) head];
            // 4. ... smoothed by an average over the same length, so the gain moves in a ramp and is fully down when the peak comes out
            boxSum += (double) held - (double) box[(size_t) boxPos]; box[(size_t) boxPos] = held; boxPos = (boxPos + 1) % L;
            const float g = (float) (boxSum / (double) L);
            // 5. the audio from L samples ago gets that gain
            most = std::max (most, 1.0f - g);
            for (int c = 0; c < chs; ++c)
            {
                const float y = delay[c][(size_t) w] * g; delay[c][(size_t) w] = x[c];
                io[c][i] = std::clamp (y, -ceilSm, ceilSm); pkOut = std::max (pkOut, std::abs (io[c][i]));       // the clamp is only a safety net; it should never act
            }
            w = (w + 1) % L; ++n;
            if ((n & 0xFFFFF) == 0) boxSum = recount();                                                     // keep the running sum exact over hours
        }
        uiGr.store (most > 1.0e-6f ? -20.0f * std::log10 (1.0f - most) : 0.0f); uiIn.store (pkIn); uiOut.store (pkOut);
    }
    float getReductionDb() const { return uiGr.load(); }  float getInputPeak() const { return uiIn.load(); }  float getOutputPeak() const { return uiOut.load(); }

private:
    double recount() const { double s = 0; for (float v : box) s += v; return s; }
    double sr = 48000.0, boxSum = 0.0; int nCh = 2, L = 144, size = 148, w = 0, head = 0, tail = 0, boxPos = 0; long long n = 0;
    std::vector<float> delay[2], ring, box, dqVal; std::vector<long long> dq;
    float gain = 1.0f, ceiling = 0.891f, gainSm = 1.0f, ceilSm = 0.891f, aRel = 0.001f, aSlow = 0.0001f, aSlowDown = 0.001f, aParam = 0.001f, env = 1.0f, slow = 1.0f;
    std::atomic<float> uiGr { 0.0f }, uiIn { 0.0f }, uiOut { 0.0f };
};
