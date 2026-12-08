#pragma once
#include <atomic>
#include <cmath>
#include <vector>
#include <algorithm>

// ============================================================================
//  Echo – one delay for vocals, from clean to worn tape                 v0.1
//
//    Time      in milliseconds, or locked to the song tempo (the plugin does the maths)
//    Feedback  up to 110 %: it builds, but a soft limiter in the loop keeps it from exploding
//    Low Cut / High Cut   sit INSIDE the loop: every repeat gets a little thinner and darker
//    Tape      0 = clean digital.  Up = the repeats saturate, lose top end and start to wobble (wow + flutter)
//    Ping Pong the repeats jump left / right
//    Duck      the echoes step back while the voice is there and come up in the gaps
//    Mix       dry / wet
//
//  Changing the time glides like a tape machine changing speed: no clicks.
//  No latency. All TUNE values are constants here.
// ============================================================================
class EchoEngine
{
public:
    // TUNE
    static constexpr float maxDelaySeconds = 2.6f;
    static constexpr float glideMs = 140.0f;                    // how fast a new time is reached
    static constexpr float wowHz = 0.55f, flutterHz = 6.3f;
    static constexpr float wowMs = 1.2f, flutterMs = 0.05f;     // at Tape = 100 %
    static constexpr float tapeDriveDb = 12.0f;                 // into the saturation at Tape = 100 %
    static constexpr float tapeTopLoss = 0.65f;                 // High Cut comes down by this share at Tape = 100 %
    static constexpr float duckDepthDb = 14.0f;                 // at Duck = 100 %
    static constexpr float duckAttackMs = 8.0f, duckReleaseMs = 260.0f;

    void prepare (double sampleRate)
    {
        sr = sampleRate; size = (int) (sr * maxDelaySeconds) + 8;
        for (auto& b : buf) b.assign ((size_t) size, 0.0f);
        aGlide = coef (glideMs); aDuckAtt = coef (duckAttackMs); aDuckRel = coef (duckReleaseMs); aRef = coef (3000.0f); aPar = coef (30.0f);
        targetDelay = delaySamples();
        reset();
    }
    void reset()
    {
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
        w = 0; delaySm = targetDelay; wowPh = flutPh = 0.0; env = ref = 0.0f; duckGain = 1.0f;
        for (auto& f : filt) f = {};
        fbSm = feedback; mixSm = mix; pingSm = pingPong ? 1.0f : 0.0f; tapeSm = tape;
    }

    void setParams (float timeMs, float feedbackAmount, float lowCutHz, float highCutHz, float tapeAmount, bool ping, float duckAmount, float mixAmount)
    {
        timeMsSet = timeMs; if (size > 700) targetDelay = delaySamples();
        feedback = std::clamp (feedbackAmount, 0.0f, 1.1f); tape = std::clamp (tapeAmount, 0.0f, 1.0f);
        pingPong = ping; duck = std::clamp (duckAmount, 0.0f, 1.0f); mix = std::clamp (mixAmount, 0.0f, 1.0f);
        loHz = std::clamp (lowCutHz, 20.0f, 2000.0f); hiHz = std::clamp (highCutHz, 500.0f, 20000.0f);
    }

    /** 0.2 extras. offsetMs: the right side comes this much later than the left (0..40) – a wide echo without ping pong.
        modAmount 0..1: the repeats drift slightly in pitch, left against right (a soft chorus on the echo).
        loFi: the repeats lose their top and get grainy, like an old sampler. */
    void setExtras (float offsetMs, float modAmount, bool loFiOn)
    { offset = std::clamp (offsetMs, 0.0f, 40.0f) * 0.001f * (float) sr; mod = std::clamp (modAmount, 0.0f, 1.0f); loFi = loFiOn; }
    float getInputPeak() const { return uiIn.load(); }
    float getOutputPeak() const { return uiOut.load(); }

    /** Jump straight to the current settings (after loading a project), instead of gliding there. */
    void snap() { delaySm = targetDelay; fbSm = feedback; mixSm = mix; tapeSm = tape; pingSm = pingPong ? 1.0f : 0.0f; }

    /** Note length in ms: index 0..6 = 1/2, 1/4, 1/4 dotted, 1/8, 1/8 dotted, 1/8 triplet, 1/16. */
    static float noteMs (int index, double bpm)
    {
        static const float beats[7] = { 2.0f, 1.0f, 1.5f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f };
        return beats[std::clamp (index, 0, 6)] * 60000.0f / (float) std::clamp (bpm, 30.0, 300.0);
    }

    void process (float* const* io, int numCh, int n)
    {
        if (numCh < 1 || n < 1 || size < 16) return;
        const bool stereo = numCh > 1;
        // loop filters (recomputed per block; Tape pulls the top down)
        const float hi = hiHz * (1.0f - tapeTopLoss * tapeSm);
        const float gHp = std::tan (3.14159265f * std::min (loHz, 0.45f * (float) sr) / (float) sr), gLp = std::tan (3.14159265f * std::min (hi, 0.45f * (float) sr) / (float) sr);
        const float k = 1.41421356f, hA1 = 1.0f / (1.0f + gHp * (gHp + k)), hA2 = gHp * hA1, hA3 = gHp * hA2, lA1 = 1.0f / (1.0f + gLp * (gLp + k)), lA2 = gLp * lA1, lA3 = gLp * lA2;
        const float duckFloor = std::pow (10.0f, -duckDepthDb * duck / 20.0f);
        float act = 0.0f, pkIn = 0.0f, pkOut = 0.0f; const float aOff = coef (60.0f), modDepth = 0.0018f * (float) sr * mod;
        const int holdN = std::max (1, (int) std::lround (sr / 11025.0));

        for (int i = 0; i < n; ++i)
        {
            fbSm += (feedback - fbSm) * aPar; mixSm += (mix - mixSm) * aPar; tapeSm += (tape - tapeSm) * aPar; pingSm += ((pingPong ? 1.0f : 0.0f) - pingSm) * aPar;
            delaySm += (targetDelay - delaySm) * aGlide;
            wowPh += wowHz / sr; if (wowPh >= 1.0) wowPh -= 1.0; flutPh += flutterHz / sr; if (flutPh >= 1.0) flutPh -= 1.0;
            const float wobble = tapeSm * (wowMs * (float) std::sin (6.283185307 * wowPh) + flutterMs * (float) std::sin (6.283185307 * flutPh)) * 0.001f * (float) sr;
            const float d = std::clamp (delaySm + wobble + wowMs * 0.001f * (float) sr * tapeSm, 2.0f, (float) size - 4.0f);   // offset keeps the wobble from reading the future

            const float inL = io[0][i], inR = stereo ? io[1][i] : inL; pkIn = std::max (pkIn, std::max (std::abs (inL), std::abs (inR)));
            offSm += (offset - offSm) * aOff; modPh += 0.7 / sr; if (modPh >= 1.0) modPh -= 1.0;
            const float m = modDepth * (float) std::sin (6.283185307 * modPh), top = (float) size - 4.0f;
            float rd[2] = { read (0, std::clamp (d + modDepth + m, 2.0f, top)), read (1, std::clamp (d + offSm + modDepth - m, 2.0f, top)) };

            // inside the loop: low cut, high cut, tape saturation, soft limit
            for (int c = 0; c < 2; ++c)
            {
                auto& f = filt[c];
                float v3 = rd[c] - f.h2, v1 = hA1 * f.h1 + hA2 * v3, v2 = f.h2 + hA2 * f.h1 + hA3 * v3; f.h1 = 2.0f * v1 - f.h1; f.h2 = 2.0f * v2 - f.h2;
                float y = rd[c] - k * v1 - v2;                                  // high-pass
                v3 = y - f.l2; v1 = lA1 * f.l1 + lA2 * v3; v2 = f.l2 + lA2 * f.l1 + lA3 * v3; f.l1 = 2.0f * v1 - f.l1; f.l2 = 2.0f * v2 - f.l2;
                y = v2;                                                         // low-pass
                if (tapeSm > 0.001f) { const float dr = std::pow (10.0f, tapeDriveDb * tapeSm / 20.0f); y = std::tanh (y * dr) / dr * (1.0f + 0.25f * tapeSm); }
                if (loFi) { if (holdCount[c] <= 0) { held[c] = std::round (y * 256.0f) / 256.0f; holdCount[c] = holdN; } --holdCount[c]; y = held[c]; }   // about 11 kHz, 9 bits
                rd[c] = softLimit (y);
            }

            // write: straight = each side feeds itself; ping pong = mono in on the left, sides feed each other
            const float mono = 0.5f * (inL + inR);
            const float straightL = inL + fbSm * rd[0], straightR = inR + fbSm * rd[1];
            const float pingL = mono + fbSm * rd[1], pingR = rd[0];
            buf[0][(size_t) w] = softLimit (straightL + (pingL - straightL) * pingSm);
            buf[1][(size_t) w] = softLimit (straightR + (pingR - straightR) * pingSm);
            if (++w >= size) w = 0;

            // duck: follow the dry voice, relative to how loud it usually is
            const float a = std::max (std::abs (inL), std::abs (inR));
            env += (a - env) * (a > env ? aDuckAtt : aDuckRel);
            ref = std::max (env, ref + (env - ref) * aRef);
            const float present = ref > 1.0e-5f ? std::clamp ((env / ref - 0.12f) / 0.5f, 0.0f, 1.0f) : 0.0f;
            const float want = 1.0f + (duckFloor - 1.0f) * present;
            duckGain += (want - duckGain) * (want < duckGain ? aDuckAtt : aDuckRel);

            const float wetL = rd[0] * duckGain, wetR = rd[1] * duckGain;
            act = std::max (act, std::max (std::abs (wetL), std::abs (wetR)));
            const float dryG = std::min (1.0f, 2.0f * (1.0f - mixSm));                          // up to Mix 50 % the voice keeps its full level
            io[0][i] = inL * dryG + wetL * mixSm;
            if (stereo) io[1][i] = inR * dryG + wetR * mixSm;
            else        io[0][i] = inL * dryG + 0.5f * (wetL + wetR) * mixSm;
            pkOut = std::max (pkOut, std::abs (io[0][i]));
        }
        activity.store (act); duckNow.store (duckGain); uiIn.store (pkIn); uiOut.store (pkOut);
    }

    float getWetPeak() const { return activity.load(); }
    float getDuckGain() const { return duckNow.load(); }

private:
    struct Filt { float h1 = 0, h2 = 0, l1 = 0, l2 = 0; };
    float offset = 0.0f, offSm = 0.0f, mod = 0.0f, held[2] {}; int holdCount[2] {}; bool loFi = false; double modPh = 0.0; std::atomic<float> uiIn { 0.0f }, uiOut { 0.0f };
    float delaySamples() const { return std::clamp (timeMsSet * 0.001f * (float) sr, 4.0f, (float) size - 600.0f); }
    float coef (float ms) const { return 1.0f - std::exp (-1.0f / (ms * 0.001f * (float) sr)); }
    // clean up to 0.8, then bends towards 1.0: only ever touches a feedback loop that is running away
    static float softLimit (float x) { const float a = std::abs (x); if (a <= 0.8f) return x; const float y = 0.8f + 0.2f * std::tanh ((a - 0.8f) / 0.2f); return x < 0 ? -y : y; }
    float read (int c, float delay) const
    {
        float pos = (float) w - delay; while (pos < 0.0f) pos += (float) size;
        const int i1 = (int) pos; const float t = pos - (float) i1;
        const auto& b = buf[c]; const int i0 = (i1 + size - 1) % size, i2 = (i1 + 1) % size, i3 = (i1 + 2) % size;
        const float y0 = b[(size_t) i0], y1 = b[(size_t) (i1 % size)], y2 = b[(size_t) i2], y3 = b[(size_t) i3];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;                               // cubic: no zipper when the time moves
    }

    double sr = 48000.0; int size = 0, w = 0;
    std::vector<float> buf[2];
    float timeMsSet = 250.0f, targetDelay = 12000.0f, delaySm = 12000.0f, feedback = 0.35f, tape = 0.3f, duck = 0.0f, mix = 0.25f, loHz = 120.0f, hiHz = 6000.0f; bool pingPong = false;
    float fbSm = 0.35f, mixSm = 0.25f, tapeSm = 0.3f, pingSm = 0.0f;
    float aGlide = 0, aDuckAtt = 0, aDuckRel = 0, aRef = 0, aPar = 0;
    double wowPh = 0, flutPh = 0; float env = 0, ref = 0, duckGain = 1.0f;
    Filt filt[2];
    std::atomic<float> activity { 0.0f }, duckNow { 1.0f };
};
