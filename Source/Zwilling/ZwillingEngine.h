#pragma once
#include <atomic>
#include <cmath>
#include <vector>
#include <algorithm>
#include <cstdint>

// ============================================================================
//  Zwilling – makes the double you did not record                        v0.1
//
//  One take in, the take plus two (or four) "second takes" out, spread left / right.
//  Each twin is the voice again, a little later and a few cents off, the way a real
//  second take would be.
//
//    Amount   how loud the twins are
//    Detune   how far off pitch they are (left goes down, right goes up)
//    Delay    how late they are
//    Drift    how much timing and pitch wander. 0 = machine, up = human
//    Width    how far left / right they sit
//    Voices   2 or 4
//    Direct   off = twins only (for a send)
//
//  How the pitch is done: each twin reads the voice from a short buffer slightly too
//  fast or too slow. When it runs out of buffer it jumps back, and it jumps to a spot
//  where the wave looks the same (found by comparing), with a short crossfade. That is
//  why there is no flanging and no click.
//  The twins are filtered a little (no rumble, no fizz) so the real take stays in front.
//  The dry voice passes with no latency. All TUNE values are constants here.
// ============================================================================
class ZwillingEngine
{
public:
    static constexpr int maxVoices = 4;
    // TUNE: per twin: direction and share of Detune, share of Delay, position (-1 left .. +1 right), level
    struct Voice { float detune, delay, pan, level; };
    static constexpr Voice voices[maxVoices] = { { -1.00f, 1.00f, -1.0f, 1.0f }, { +1.00f, 1.35f, +1.0f, 1.0f }, { +0.55f, 1.90f, -0.55f, 0.7f }, { -0.60f, 1.60f, +0.55f, 0.7f } };
    static constexpr float windowMs = 30.0f;        // how far a twin may run before it has to jump (its distance wanders by this much around Delay)
    static constexpr float fadeMs = 7.0f;           // crossfade at the jump
    static constexpr float searchMs = 13.0f;        // at the far end of the window it looks this far for a matching spot (one cycle of a low voice)
    static constexpr float driftCents = 5.0f, driftMs = 3.5f;   // at Drift = 100 %
    static constexpr float lowCutHz = 260.0f, highCutHz = 14000.0f;   // the twins carry air, not body: stacked low mids are what makes a doubled voice sound like a wooden box (0.1 had 160 / 9000)

    void prepare (double sampleRate)
    {
        sr = sampleRate; size = 1; while (size < (int) (sr * 0.35)) size <<= 1; mask = size - 1;
        buf.assign ((size_t) size, 0.0f);
        win = (float) (windowMs * 0.001 * sr); fadeN = std::max (8, (int) (fadeMs * 0.001 * sr)); searchN = (int) (searchMs * 0.001 * sr);
        aPar = 1.0f - std::exp (-1.0f / (0.03f * (float) sr)); aDrift = 1.0f - std::exp (-1.0f / (0.9f * (float) sr));
        const float pi = 3.14159265f; const float k = 1.41421356f;
        const float gh = std::tan (pi * lowCutHz / (float) sr), gl = std::tan (pi * std::min (highCutHz, 0.45f * (float) sr) / (float) sr);
        hA1 = 1.0f / (1.0f + gh * (gh + k)); hA2 = gh * hA1; hA3 = gh * hA2; lA1 = 1.0f / (1.0f + gl * (gl + k)); lA2 = gl * lA1; lA3 = gl * lA2;
        reset();
    }
    void reset()
    {
        std::fill (buf.begin(), buf.end(), 0.0f); w = 0; seed = 0x1234567u;
        for (int v = 0; v < maxVoices; ++v) { auto& s = st[v]; s = {}; s.offset = 0.5f * win; s.driftT = s.driftP = 0.0f; s.tgtT = s.tgtP = 0.0f; s.count = v * 977; }
        amountSm = amount; widthSm = width; directSm = direct ? 1.0f : 0.0f; delaySm = delayMs; fourSm = four ? 1.0f : 0.0f;
    }
    void setParams (float amountDb, float detuneCents, float delayMsIn, float driftAmount, float widthAmount, bool fourVoices, bool directOn)
    {
        amount = amountDb <= -59.5f ? 0.0f : std::pow (10.0f, amountDb / 20.0f); detune = std::clamp (detuneCents, 0.0f, 50.0f);
        delayMs = std::clamp (delayMsIn, 1.0f, 60.0f); drift = std::clamp (driftAmount, 0.0f, 1.0f); width = std::clamp (widthAmount, 0.0f, 1.0f); four = fourVoices; direct = directOn;
    }

    void process (float* const* io, int numCh, int n)
    {
        if (numCh < 1 || n < 1 || size < 64) return;
        const bool stereo = numCh > 1; float act = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            amountSm += (amount - amountSm) * aPar; widthSm += (width - widthSm) * aPar; directSm += ((direct ? 1.0f : 0.0f) - directSm) * aPar;
            delaySm += (delayMs - delaySm) * aPar * 0.2f; fourSm += ((four ? 1.0f : 0.0f) - fourSm) * aPar;
            const float inL = io[0][i], inR = stereo ? io[1][i] : inL;
            buf[(size_t) w] = 0.5f * (inL + inR);

            float outL = 0.0f, outR = 0.0f;
            for (int v = 0; v < maxVoices; ++v)
            {
                if (v >= 2 && fourSm < 0.0005f) break;
                auto& s = st[v]; const auto& def = voices[v];
                // slow random wander, new target about once a second
                if (--s.count <= 0) { s.count = (int) (sr * (0.6 + 0.8 * rnd01())); s.tgtP = (float) (rnd01() * 2.0 - 1.0); s.tgtT = (float) (rnd01() * 2.0 - 1.0); }
                s.driftP += (s.tgtP - s.driftP) * aDrift; s.driftT += (s.tgtT - s.driftT) * aDrift;
                const float cents = def.detune * detune + s.driftP * driftCents * drift;
                const float rate = std::pow (2.0f, cents / 1200.0f) - 1.0f;                         // > 0: reads faster = higher
                const float base = std::max (0.001f * (float) sr, (def.delay * delaySm + s.driftT * driftMs * drift) * 0.001f * (float) sr - 0.5f * win);   // Delay = the middle of the window

                // the read point runs inside a window behind "base"; offset shrinks when reading faster
                s.offset -= rate;
                if (s.fade <= 0 && (s.offset < 2.0f || s.offset > win - 2.0f)) startJump (s, base, rate > 0.0f);
                float y;
                if (s.fade > 0)
                {
                    s.offsetOld -= rate;
                    const float t = 1.0f - (float) s.fade / (float) fadeN, gNew = t * t * (3.0f - 2.0f * t);
                    y = read (base + s.offset) * gNew + read (base + s.offsetOld) * (1.0f - gNew);
                    --s.fade;
                }
                else y = read (base + s.offset);

                // tone: the twin stays behind the real take
                float v3 = y - s.h2, v1 = hA1 * s.h1 + hA2 * v3, v2 = s.h2 + hA2 * s.h1 + hA3 * v3; s.h1 = 2.0f * v1 - s.h1; s.h2 = 2.0f * v2 - s.h2; y = y - 1.41421356f * v1 - v2;
                v3 = y - s.l2; v1 = lA1 * s.l1 + lA2 * v3; v2 = s.l2 + lA2 * s.l1 + lA3 * v3; s.l1 = 2.0f * v1 - s.l1; s.l2 = 2.0f * v2 - s.l2; y = v2;

                const float pan = def.pan * widthSm, a = 0.78539816f * (pan + 1.0f);          // constant power
                const float gv = def.level * (v >= 2 ? fourSm : 1.0f);
                outL += y * std::cos (a) * gv; outR += y * std::sin (a) * gv;
            }
            w = (w + 1) & mask;
            outL *= amountSm; outR *= amountSm; act = std::max (act, std::max (std::abs (outL), std::abs (outR)));
            if (stereo) { io[0][i] = inL * directSm + outL; io[1][i] = inR * directSm + outR; }
            else io[0][i] = inL * directSm + 0.70710678f * (outL + outR);
        }
        activity.store (act);
    }
    float getTwinPeak() const { return activity.load(); }

private:
    struct State { float offset = 0, offsetOld = 0; int fade = 0, count = 0; float driftP = 0, driftT = 0, tgtP = 0, tgtT = 0, h1 = 0, h2 = 0, l1 = 0, l2 = 0; };
    double rnd01() { seed = seed * 1664525u + 1013904223u; return (double) (seed >> 8) / 16777216.0; }
    float read (float delay) const
    {
        float pos = (float) w - delay; if (pos < 0.0f) pos += (float) size;
        const int i1 = (int) pos; const float t = pos - (float) i1;
        const float y0 = buf[(size_t) ((i1 - 1) & mask)], y1 = buf[(size_t) (i1 & mask)], y2 = buf[(size_t) ((i1 + 1) & mask)], y3 = buf[(size_t) ((i1 + 2) & mask)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
    /** Out of window: jump to the other end, to the spot there where the wave matches best. */
    void startJump (State& s, float base, bool readingFast)
    {
        // candidates: a stretch of searchN samples at the far end, never near where we are now
        const float from = readingFast ? win - 4.0f - (float) searchN : 4.0f;
        const int cmp = std::min (fadeN * 2, 512);
        const float here = base + s.offset, frac = here - std::floor (here);
        const int hereI = (int) here;
        float best = -2.0f; int bestK = searchN / 2;
        for (int k = 0; k <= searchN; ++k)
        {
            const int cand = (int) (base + from) + k;
            float ab = 0.0f, aa = 1.0e-9f, bb = 1.0e-9f;
            for (int j = 0; j < cmp; j += 2) { const float a = buf[(size_t) ((w - hereI + j - cmp / 2) & mask)], b = buf[(size_t) ((w - cand + j - cmp / 2) & mask)]; ab += a * b; aa += a * a; bb += b * b; }
            const float c = ab / std::sqrt (aa * bb);
            if (c > best) { best = c; bestK = k; }
        }
        s.offsetOld = s.offset; s.offset = (float) ((int) (base + from) + bestK) + frac - base; s.fade = fadeN;
    }

    double sr = 48000.0; int size = 0, mask = 0, w = 0, fadeN = 256, searchN = 600; float win = 1000.0f;
    std::vector<float> buf; State st[maxVoices]; uint32_t seed = 1;
    float amount = 0.5f, detune = 9.0f, delayMs = 18.0f, drift = 0.4f, width = 1.0f; bool four = false, direct = true;
    float amountSm = 0.5f, widthSm = 1.0f, directSm = 1.0f, delaySm = 18.0f, fourSm = 0.0f, aPar = 0, aDrift = 0;
    float hA1 = 0, hA2 = 0, hA3 = 0, lA1 = 0, lA2 = 0, lA3 = 0;
    std::atomic<float> activity { 0.0f };
};
