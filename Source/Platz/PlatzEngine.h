#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>

// ============================================================================
//  Platz – the beat steps aside exactly where the voice is, exactly when it is
//
//  Goes on the BEAT bus, the vocal comes in on the sidechain. Zero latency.
//
//  How it works:
//    1. The vocal and the beat are both split into 24 bands (150 Hz – 12 kHz).
//    2. Per band: is the vocal there right now, and is the beat covering it?
//       Only then that band of the beat is turned down – as far as needed to
//       uncover the voice, never more than the knob allows.
//    3. The cuts are smoothed across neighbouring bands (no narrow notches) and
//       in time (fast in, slow out, so the beat doesn't pump between syllables).
//    4. 24 bells in series do the work. Their gains are ramped every sample, so
//       there is no zipper noise, and with no vocal they are exactly flat.
//    5. Focus: the cut lands mostly in the centre of the beat (where the voice
//       sits); the sides keep their width.
//
//  Below 150 Hz nothing ever moves: kick and 808 stay where they are.
//  All TUNE values below.
// ============================================================================

class PlatzEngine
{
public:
    static constexpr int numBands = 24;
    enum class Speed { Smooth = 0, Natural = 1, Tight = 2 };

    struct Settings
    {
        float loHz = 150.0f, hiHz = 12000.0f;   // TUNE – band centres run from here to here
        float bellQ = 3.2f;                     // TUNE – width of one bell (neighbours overlap)
        float detQ = 4.0f;                      // TUNE – width of the listening bands
        // how hard it works over the knob (0..1)
        float offsetAt0 = -3.0f, offsetAt1 = 10.0f;   // TUNE – dB the beat may sit above (-) / must sit below (+) the voice per band
        float slope = 0.75f;                    // TUNE – dB of cut per dB the beat covers the voice
        float maxCutDb = 12.0f;                 // TUNE – deepest cut at knob = 100 %
        float maxCutCurve = 0.85f;              // TUNE – < 1: the first half of the knob already does something
        // which bands matter to this voice right now
        float relevantBelowPeakDb = 24.0f;      // TUNE – bands this far under the voice's loudest band are ignored
        float relevantKneeDb = 10.0f;
        float gateDb = -58.0f;                  // TUNE – below this the sidechain counts as silence
        float gateKneeDb = 10.0f;
        // level followers
        float vocalAttackMs = 4.0f, vocalReleaseMs = 90.0f;   // TUNE
        float beatAttackMs = 15.0f, beatReleaseMs = 120.0f;   // TUNE
        // how fast the cut moves: { attack, release } ms for Smooth / Natural / Tight
        float speedMs[3][2] = { { 28.0f, 340.0f }, { 12.0f, 180.0f }, { 5.0f, 95.0f } };   // TUNE
        float tailDbPerSec = 1.5f;              // TUNE – on top of the release: a steady glide, so the cut really ends instead of fading forever
        float controlHz = 3000.0f;              // how often the cuts are recalculated
    };
    Settings settings;

    /** How much each part of the spectrum matters for understanding a voice (0..1). TUNE */
    static float importance (float hz)
    {
        static const float pts[][2] = { { 150.0f, 0.0f }, { 220.0f, 0.40f }, { 350.0f, 0.65f }, { 700.0f, 0.80f }, { 1500.0f, 1.0f },
                                        { 4500.0f, 1.0f }, { 7000.0f, 0.70f }, { 12000.0f, 0.35f } };
        const int n = (int) (sizeof (pts) / sizeof (pts[0]));
        if (hz <= pts[0][0]) return pts[0][1];
        for (int i = 1; i < n; ++i)
            if (hz <= pts[i][0]) { const float t = std::log (hz / pts[i - 1][0]) / std::log (pts[i][0] / pts[i - 1][0]); return pts[i - 1][1] + t * (pts[i][1] - pts[i - 1][1]); }
        return pts[n - 1][1];
    }

    /** Analog bell response in dB (gain g dB at f0, quality q), evaluated at hz. Same shape the engine uses. */
    static float bellDb (float hz, float f0, float q, float g)
    {
        if (std::abs (g) < 0.005f) return 0.0f;
        const float A = std::pow (10.0f, g / 40.0f), w = hz / f0, w2 = w * w;
        const float num = (1.0f - w2) * (1.0f - w2) + (A * w / q) * (A * w / q);
        const float den = (1.0f - w2) * (1.0f - w2) + (w / (A * q)) * (w / (A * q));
        return 10.0f * std::log10 (num / den);
    }

    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate; channels = std::clamp (numChannels, 1, 2);
        const float pi = 3.14159265358979f;
        const float top = std::min (settings.hiHz, (float) sr * 0.42f);
        for (int b = 0; b < numBands; ++b)
        {
            hz[b] = settings.loHz * std::pow (top / settings.loHz, (float) b / (float) (numBands - 1));
            weight[b] = importance (hz[b]);
            g[b] = std::tan (pi * hz[b] / (float) sr);
            // listening bands (band-pass, unity gain at the centre)
            const float kd = 1.0f / settings.detQ;
            dA1[b] = 1.0f / (1.0f + g[b] * (g[b] + kd)); dA2[b] = g[b] * dA1[b]; dA3[b] = g[b] * dA2[b];
            // level followers; low bands need longer than a few cycles or the cut would wobble
            const float minMs = 2500.0f / hz[b];
            vAtt[b] = coefSamples (std::max (settings.vocalAttackMs, minMs)); vRel[b] = coefSamples (settings.vocalReleaseMs);
            bAtt[b] = coefSamples (std::max (settings.beatAttackMs, minMs));  bRel[b] = coefSamples (settings.beatReleaseMs);
        }
        // how much a 1 dB bell at band j shows up at the centre of band i (the bells overlap, so the wanted curve has to be un-mixed)
        for (int i = 0; i < numBands; ++i)
            for (int j = 0; j < numBands; ++j)
                overlap[i][j] = bellDb (hz[i], hz[j], settings.bellQ, -3.0f) / -3.0f;
        ctrlN = std::max (4, (int) std::lround (sr / settings.controlHz));
        reset();
    }

    void reset()
    {
        for (int b = 0; b < numBands; ++b)
        {
            vS1[b] = vS2[b] = bS1[b] = bS2[b] = 0.0f; vEnv[b] = bEnv[b] = 0.0f;
            cutDb[b] = 0.0f;
            for (int c = 0; c < 2; ++c) { s1[c][b] = s2[c][b] = 0.0f; A[c][b] = 1.0f; dAmp[c][b] = 0.0f; ramping[c][b] = false; }
            setCoeffs (b);
            shownCut[(size_t) b].store (0.0f, std::memory_order_relaxed);
        }
        phase = 0; moving = false; listenMix = listen ? 1.0f : 0.0f;
        voiceNow.store (false, std::memory_order_relaxed); activity.store (0.0f, std::memory_order_relaxed);
    }

    void setParams (float amountIn, float focusIn, Speed s, bool listenIn, bool sidechain)
    {
        amount = std::clamp (amountIn, 0.0f, 1.0f); focus = std::clamp (focusIn, 0.0f, 1.0f);
        speed = s; listen = listenIn; hasSidechain = sidechain;
    }

    /** io: the beat (1 or 2 channels, processed in place). sc: the vocal (0, 1 or 2 channels), may be nullptr. */
    void process (float* const* io, int numCh, const float* const* sc, int scCh, int n)
    {
        const int nCh = std::min (channels, numCh);
        if (nCh < 1 || n <= 0) return;
        const bool useSc = hasSidechain && sc != nullptr && scCh > 0;
        const float listenTarget = listen ? 1.0f : 0.0f, listenStep = 1.0f / (0.012f * (float) sr);

        for (int i = 0; i < n; ++i)
        {
            if (phase == 0) control (useSc);
            if (++phase >= ctrlN) phase = 0;

            // ---- listen: the beat's centre and the vocal, band by band ------------
            const float inL = io[0][i], inR = nCh > 1 ? io[1][i] : inL;
            const float mid = 0.5f * (inL + inR), side = 0.5f * (inL - inR);
            float v = 0.0f;
            if (useSc) { v = sc[0][i]; if (scCh > 1) v = 0.5f * (v + sc[1][i]); }
            for (int b = 0; b < numBands; ++b)
            {
                // vocal band
                float v3 = v - vS2[b], v1 = dA1[b] * vS1[b] + dA2[b] * v3, v2 = vS2[b] + dA2[b] * vS1[b] + dA3[b] * v3;
                vS1[b] = 2.0f * v1 - vS1[b]; vS2[b] = 2.0f * v2 - vS2[b];
                float p = v1 * v1; vEnv[b] += (p - vEnv[b]) * (p > vEnv[b] ? vAtt[b] : vRel[b]);
                // beat band
                v3 = mid - bS2[b]; v1 = dA1[b] * bS1[b] + dA2[b] * v3; v2 = bS2[b] + dA2[b] * bS1[b] + dA3[b] * v3;
                bS1[b] = 2.0f * v1 - bS1[b]; bS2[b] = 2.0f * v2 - bS2[b];
                p = v1 * v1; bEnv[b] += (p - bEnv[b]) * (p > bEnv[b] ? bAtt[b] : bRel[b]);
            }

            // ---- the bells: gains glide every sample ------------------------------
            if (moving)
                for (int c = 0; c < 2; ++c)
                    for (int b = 0; b < numBands; ++b)
                    {
                        A[c][b] += dAmp[c][b];
                        const float k = invQ / A[c][b];
                        const float a1 = 1.0f / (1.0f + g[b] * (g[b] + k));
                        cK[c][b] = k; cA1[c][b] = a1; cA2[c][b] = g[b] * a1; cA3[c][b] = g[b] * g[b] * a1; cM1[c][b] = k * (A[c][b] * A[c][b] - 1.0f);
                    }
            float m = mid, s = side;
            for (int b = 0; b < numBands; ++b)
            {
                float v3 = m - s2[0][b], v1 = cA1[0][b] * s1[0][b] + cA2[0][b] * v3, v2 = s2[0][b] + cA2[0][b] * s1[0][b] + cA3[0][b] * v3;
                s1[0][b] = 2.0f * v1 - s1[0][b]; s2[0][b] = 2.0f * v2 - s2[0][b];
                m += cM1[0][b] * v1;
            }
            if (nCh > 1)
                for (int b = 0; b < numBands; ++b)
                {
                    float v3 = s - s2[1][b], v1 = cA1[1][b] * s1[1][b] + cA2[1][b] * v3, v2 = s2[1][b] + cA2[1][b] * s1[1][b] + cA3[1][b] * v3;
                    s1[1][b] = 2.0f * v1 - s1[1][b]; s2[1][b] = 2.0f * v2 - s2[1][b];
                    s += cM1[1][b] * v1;
                }

            float outL = nCh > 1 ? m + s : m, outR = m - s;
            // listen = hear only what is being taken out
            if (listenMix < listenTarget) listenMix = std::min (listenTarget, listenMix + listenStep); else if (listenMix > listenTarget) listenMix = std::max (listenTarget, listenMix - listenStep);
            if (listenMix > 0.0f) { outL += ((inL - outL) - outL) * listenMix; outR += ((inR - outR) - outR) * listenMix; }
            io[0][i] = outL; if (nCh > 1) io[1][i] = outR;
        }
    }

    // ---- UI (any thread) ---------------------------------------------------
    float getBandHz (int b) const { return hz[std::clamp (b, 0, numBands - 1)]; }
    /** Gain of bell b on the centre of the beat right now, dB (<= 0). */
    float getBellDb (int b) const { return shownCut[(size_t) std::clamp (b, 0, numBands - 1)].load (std::memory_order_relaxed); }
    /** What the plugin is doing to the centre of the beat at this frequency right now, dB. */
    float responseDb (float f) const { float d = 0.0f; for (int b = 0; b < numBands; ++b) d += bellDb (f, hz[b], settings.bellQ, getBellDb (b)); return d; }
    /** The curve the engine is aiming for at band centre b, dB (<= 0). For tests; audio thread only. */
    float getTargetDb (int b) const { return -cutDb[std::clamp (b, 0, numBands - 1)]; }
    bool  usingSidechain() const { return hasSidechain; }
    bool  voicePresent() const { return voiceNow.load (std::memory_order_relaxed); }
    float getActivity() const { return activity.load (std::memory_order_relaxed); }

private:
    float coefSamples (float ms) const { return 1.0f - std::exp (-1.0f / (ms * 0.001f * (float) sr)); }
    static float toDb (float power) { return 10.0f * std::log10 (power + 1.0e-12f); }

    void setCoeffs (int b)
    {
        invQ = 1.0f / settings.bellQ;
        for (int c = 0; c < 2; ++c)
        {
            const float k = invQ / A[c][b], a1 = 1.0f / (1.0f + g[b] * (g[b] + k));
            cK[c][b] = k; cA1[c][b] = a1; cA2[c][b] = g[b] * a1; cA3[c][b] = g[b] * g[b] * a1; cM1[c][b] = k * (A[c][b] * A[c][b] - 1.0f);
        }
    }

    /** Runs a few thousand times a second: decide the cut per band, then aim the bells at it. */
    void control (bool useSc)
    {
        const auto& st = settings;
        float want[numBands];
        bool voice = false;
        if (useSc && amount > 0.0005f)
        {
            float vDb[numBands], total = 0.0f, peak = -200.0f;
            for (int b = 0; b < numBands; ++b) { total += vEnv[b]; vDb[b] = toDb (vEnv[b]); peak = std::max (peak, vDb[b]); }
            const float gate = std::clamp ((toDb (total) - st.gateDb) / st.gateKneeDb, 0.0f, 1.0f);
            voice = gate > 0.5f;
            const float offset = st.offsetAt0 + (st.offsetAt1 - st.offsetAt0) * amount;
            const float maxCut = st.maxCutDb * std::pow (amount, st.maxCutCurve);
            for (int b = 0; b < numBands; ++b)
            {
                const float relevant = std::clamp ((vDb[b] - (peak - st.relevantBelowPeakDb)) / st.relevantKneeDb, 0.0f, 1.0f);
                const float covered = toDb (bEnv[b]) - vDb[b] + offset;           // > 0: the beat is in the way here
                want[b] = std::min (maxCut, std::max (0.0f, covered) * st.slope) * weight[b] * relevant * gate;
            }
        }
        else for (auto& w : want) w = 0.0f;

        // no narrow notches: blend with the neighbours
        float smooth[numBands];
        for (int b = 0; b < numBands; ++b)
        {
            const float lo = want[std::max (0, b - 1)], hi = want[std::min (numBands - 1, b + 1)];
            smooth[b] = 0.25f * lo + 0.5f * want[b] + 0.25f * hi;
        }
        // fast in, slow out
        const float tickMs = 1000.0f * (float) ctrlN / (float) sr;
        const float att = 1.0f - std::exp (-tickMs / st.speedMs[(int) speed][0]), rel = 1.0f - std::exp (-tickMs / st.speedMs[(int) speed][1]);
        const float tail = st.tailDbPerSec * tickMs * 0.001f;
        float sum = 0.0f; bool any = false;
        for (int b = 0; b < numBands; ++b)
        {
            if (smooth[b] > cutDb[b]) cutDb[b] += (smooth[b] - cutDb[b]) * att;
            else                      cutDb[b] = std::max (smooth[b], cutDb[b] + (smooth[b] - cutDb[b]) * rel - tail);   // ends at exactly flat
            sum += cutDb[b]; any |= cutDb[b] > 0.0f;
        }

        // the bells overlap: find the bell gains whose sum gives the wanted curve
        float bell[numBands];
        if (any)
        {
            for (int b = 0; b < numBands; ++b) { float row = 0.0f; for (int j = 0; j < numBands; ++j) row += overlap[b][j]; bell[b] = cutDb[b] / row; }
            for (int it = 0; it < 4; ++it)
                for (int b = 0; b < numBands; ++b)
                {
                    float got = 0.0f; for (int j = 0; j < numBands; ++j) got += overlap[b][j] * bell[j];
                    bell[b] = std::clamp (bell[b] + 0.7f * (cutDb[b] - got), 0.0f, st.maxCutDb);
                }
        }
        else for (auto& x : bell) x = 0.0f;

        const float sideShare = 1.0f - focus;
        bool nowMoving = false;
        for (int b = 0; b < numBands; ++b)
        {
            const float target[2] = { std::pow (10.0f, -bell[b] / 40.0f), std::pow (10.0f, -bell[b] * sideShare / 40.0f) };
            for (int c = 0; c < 2; ++c)
            {
                const float d = (target[c] - A[c][b]) / (float) ctrlN;
                if (std::abs (d) >= 1.0e-9f) { dAmp[c][b] = d; ramping[c][b] = true; nowMoving = true; }
                else if (ramping[c][b]) { A[c][b] = target[c]; dAmp[c][b] = 0.0f; ramping[c][b] = false; setCoeffs (b); }   // arrived: sit exactly on the target
            }
            shownCut[(size_t) b].store (-bell[b], std::memory_order_relaxed);
        }
        moving = nowMoving;
        voiceNow.store (voice, std::memory_order_relaxed);
        activity.store (std::clamp (sum / (float) numBands / 4.0f, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    double sr = 48000.0; int channels = 2, ctrlN = 16, phase = 0;
    float amount = 0.5f, focus = 0.6f; Speed speed = Speed::Natural; bool listen = false, hasSidechain = false, moving = false;
    float listenMix = 0.0f, invQ = 1.0f / 3.2f;

    float hz[numBands] {}, weight[numBands] {}, g[numBands] {};
    float dA1[numBands] {}, dA2[numBands] {}, dA3[numBands] {};                 // listening band-passes
    float vS1[numBands] {}, vS2[numBands] {}, bS1[numBands] {}, bS2[numBands] {};
    float vEnv[numBands] {}, bEnv[numBands] {}, vAtt[numBands] {}, vRel[numBands] {}, bAtt[numBands] {}, bRel[numBands] {};
    float cutDb[numBands] {};                                                    // wanted curve at the band centres (positive = cut)
    float overlap[numBands][numBands] {};
    // bells: [0] = centre (or mono), [1] = sides
    float A[2][numBands] {}, dAmp[2][numBands] {}, s1[2][numBands] {}, s2[2][numBands] {};
    bool ramping[2][numBands] {};
    float cK[2][numBands] {}, cA1[2][numBands] {}, cA2[2][numBands] {}, cA3[2][numBands] {}, cM1[2][numBands] {};
    std::array<std::atomic<float>, numBands> shownCut {};
    std::atomic<bool> voiceNow { false }; std::atomic<float> activity { 0.0f };
};
