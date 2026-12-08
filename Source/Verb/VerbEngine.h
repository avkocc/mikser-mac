// ============================================================================
//  Verb – a reverb made for vocals                                       v0.2
//
//  What a vocal needs from a reverb, and what a general one does not give you:
//   - Pre-delay, so the word is finished before the room answers and the lyric stays readable.
//   - Duck: while the voice is there the reverb steps back, in the gaps it blooms. Space without mud.
//   - The room is filtered inside (Low Cut, High Cut): no rumble from plosives, no hissing S tail.
//   - A dense, smooth tail without metallic ringing: eight delay lines feeding each other through a
//     Householder mix, four all-pass diffusers in front, and a slow drift on the lines.
//   - Voiced for a voice (0.2): the tail keeps its top (it was dark and boxy in 0.1), the 300-500 Hz "wooden box"
//     range is dipped inside the reverb, and Low Cut / High Cut are real 12 dB filters with a flat range between.
//   - Three rooms: Plate (dense and bright, the classic vocal sound), Room (short, close), Hall (long, wide).
//
//  Plain C++, no JUCE.   g++ -O2 -std=c++17 -ISource/Verb Tests/VerbTest.cpp
// ============================================================================
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

class VerbEngine
{
public:
    enum Type { Plate = 0, Room, Hall, numTypes };
    static constexpr int lines = 8;
    static constexpr float maxPreDelayMs = 250.0f;
    static constexpr float duckAttackMs = 12.0f, duckReleaseMs = 260.0f, duckThreshold = 0.03f;   // about -30 dBFS
    static constexpr float driftHz = 0.37f, driftMs = 0.35f;

    void prepare (double sampleRate)
    {
        sr = sampleRate; const double scale = sr / 48000.0;
        pre.assign ((size_t) (maxPreDelayMs * 0.001 * sr) + 8, 0.0f); preR = pre;
        // longest line: Hall at Size 1 → about 120 ms
        for (int i = 0; i < lines; ++i) { line[i].assign ((size_t) (0.14 * sr) + 16, 0.0f); }
        static const int apLen[4] = { 142, 107, 379, 277 };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 4; ++i) ap[c][i].assign ((size_t) ((apLen[i] + c * 23) * scale) + 2, 0.0f);
        aDuckA = coef (duckAttackMs); aDuckR = coef (duckReleaseMs); aSmooth = coef (40.0f);
        setParams (Plate, 1.6f, 0.5f, 20.0f, 0.35f, 250.0f, 12000.0f, 0.4f, 1.0f, 0.25f); snap(); reset();
    }
    void reset()
    {
        std::fill (pre.begin(), pre.end(), 0.0f); std::fill (preR.begin(), preR.end(), 0.0f); for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& c : ap) for (auto& a : c) std::fill (a.begin(), a.end(), 0.0f);
        for (auto& v : damp) v = 0.0f; for (auto& v : lowState) v = 0.0f; for (auto& v : apPos) for (auto& p : v) p = 0; for (auto& f : outF) f = {};
        wPre = 0; wLine = 0; duckEnv = 0.0f; duckGain = 1.0f; phase = 0.0;
    }
    /** decaySeconds 0.2..10 (time for the tail to fall 60 dB), size 0..1, preDelayMs 0..250, damping 0..1 (how fast the top dies),
        lowCutHz / highCutHz on the reverb only, duck 0..1, width 0..1.5, mix 0..1. */
    void setParams (Type t, float decaySeconds, float size, float preDelayMs, float damping, float lowCutHz, float highCutHz, float duckAmount, float width, float mixAmount)
    {
        type = t; decay = std::clamp (decaySeconds, 0.1f, 12.0f); sizeSet = std::clamp (size, 0.0f, 1.0f); preSet = std::clamp (preDelayMs, 0.0f, maxPreDelayMs) * 0.001f * (float) sr;
        dampSet = std::clamp (damping, 0.0f, 1.0f); duck = std::clamp (duckAmount, 0.0f, 1.0f); widthSet = std::clamp (width, 0.0f, 1.5f); mix = std::clamp (mixAmount, 0.0f, 1.0f);
        const float lc = std::clamp (lowCutHz, 20.0f, 1000.0f), hc = std::clamp (highCutHz, 1000.0f, 20000.0f);
        setSvf (hpC, lc); setSvf (lpC, std::min (hc, 0.45f * (float) sr));
        update();
    }
    void snap() { preSm = preSet; mixSm = mix; widthSm = widthSet; for (int i = 0; i < lines; ++i) lenSm[i] = len[i]; }

    void process (float* const* io, int numCh, int n)
    {
        const bool stereo = numCh > 1; float pkIn = 0.0f, pkOut = 0.0f, pkWet = 0.0f;
        const int preSize = (int) pre.size(), lineSize = (int) line[0].size();
        for (int i = 0; i < n; ++i)
        {
            const float inL = io[0][i], inR = stereo ? io[1][i] : inL; pkIn = std::max (pkIn, std::max (std::abs (inL), std::abs (inR)));
            preSm += (preSet - preSm) * aSmooth; mixSm += (mix - mixSm) * aSmooth; widthSm += (widthSet - widthSm) * aSmooth;
            // pre-delay
            pre[(size_t) wPre] = inL; preR[(size_t) wPre] = inR;
            float xL = readFrac (pre, wPre, preSm, preSize), xR = readFrac (preR, wPre, preSm, preSize); wPre = (wPre + 1) % preSize;
            // diffusion: smear every transient into a short cloud before it enters the room
            for (int k = 0; k < 4; ++k) { xL = allPass (xL, 0, k); xR = allPass (xR, 1, k); }
            // the room: read the eight lines, mix them (Householder: every line feeds every other), damp, write back
            phase += driftHz / sr; if (phase >= 1.0) phase -= 1.0;
            float out[lines], sum = 0.0f;
            for (int k = 0; k < lines; ++k)
            {
                lenSm[k] += (len[k] - lenSm[k]) * 0.0004f;                                                   // size changes glide (a soft pitch bend, no clicks)
                const float drift = driftSamples * (float) std::sin (6.283185307 * (phase + (double) k / lines));
                out[k] = readFrac (line[k], wLine, lenSm[k] + drift, lineSize); sum += out[k];
            }
            sum *= 2.0f / (float) lines;
            for (int k = 0; k < lines; ++k)
            {
                float v = (out[k] - sum) * fb[k];
                damp[k] += (v - damp[k]) * aDamp; v = damp[k];                                               // the top dies faster than the body
                lowState[k] += (v - lowState[k]) * aLoopLow; v -= lowState[k];                               // no build-up of rumble in the loop
                line[k][(size_t) wLine] = v + ((k & 1) ? xR : xL) * 0.5f;
            }
            wLine = (wLine + 1) % lineSize;
            float wetL = 0.0f, wetR = 0.0f;
            for (int k = 0; k < lines; ++k) { const float s = (k & 2) ? -1.0f : 1.0f; if (k & 1) wetR += out[k] * s; else wetL += out[k] * s; }
            wetL *= wetGain; wetR *= wetGain;
            // filters on the reverb only
            wetL = filt (wetL, outF[0]); wetR = filt (wetR, outF[1]);
            // width
            const float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * widthSm; wetL = mid + side; wetR = mid - side;
            // duck under the dry voice
            const float dry = std::max (std::abs (inL), std::abs (inR)); duckEnv += (dry - duckEnv) * (dry > duckEnv ? aDuckA : aDuckR);
            const float over = std::clamp ((duckEnv - duckThreshold) / (duckThreshold * 6.0f), 0.0f, 1.0f); const float target = 1.0f - duck * 0.85f * over;
            duckGain += (target - duckGain) * 0.002f; wetL *= duckGain; wetR *= duckGain;
            pkWet = std::max (pkWet, std::max (std::abs (wetL), std::abs (wetR)));
            const float dryG = std::min (1.0f, 2.0f * (1.0f - mixSm));                          // up to Mix 50 % the voice keeps its full level; only above that it makes room
            io[0][i] = inL * dryG + (stereo ? wetL : 0.5f * (wetL + wetR)) * mixSm; if (stereo) io[1][i] = inR * dryG + wetR * mixSm;
            pkOut = std::max (pkOut, std::abs (io[0][i]));
        }
        uiIn.store (pkIn); uiOut.store (pkOut); uiWet.store (pkWet); uiDuck.store (duckGain);
    }
    float getInputPeak() const { return uiIn.load(); }   float getOutputPeak() const { return uiOut.load(); }
    float getWetPeak() const { return uiWet.load(); }    float getDuckGain() const { return uiDuck.load(); }

private:
    void update()
    {
        // line lengths in ms at Size 1; mutually prime-ish so the echoes never line up
        static const float base[numTypes][lines] = { { 23.1f, 27.7f, 31.9f, 36.7f, 41.3f, 46.1f, 52.3f, 58.9f },       // Plate: short and dense
                                                     { 13.7f, 17.3f, 21.1f, 25.9f, 29.3f, 33.7f, 38.3f, 43.1f },       // Room: small
                                                     { 41.9f, 50.3f, 59.9f, 68.3f, 79.1f, 89.9f, 101.3f, 113.9f } };   // Hall: long
        static const float bright[numTypes] = { 1.0f, 0.9f, 0.75f };
        const float sz = 0.45f + 0.55f * sizeSet; double total = 0.0;
        for (int k = 0; k < lines; ++k) { len[k] = base[type][k] * sz * 0.001f * (float) sr; fb[k] = std::pow (10.0f, -3.0f * len[k] / (decay * 1.22f * (float) sr));   /* 1.22: the damping and filters shorten what you hear; this makes the knob honest */ total += len[k]; }
        // damping: the top of the tail falls roughly twice (Damp 0) to eight times (Damp 1) as fast as the body
        const float dampHz = 19000.0f * bright[type] * std::pow (0.16f, dampSet);                    // Damp 50 %: about 7.5 kHz for the plate (0.1 had 4.8 kHz: too dark)
        aDamp = 1.0f - std::exp (-6.2831853f * dampHz / (float) sr); aLoopLow = 1.0f - std::exp (-6.2831853f * 35.0f / (float) sr);
        driftSamples = driftMs * 0.001f * (float) sr;
        // voicing per room: how much of the box range comes out, how much air goes back in
        static const float dip[numTypes] = { 0.42f, 0.50f, 0.36f }, lift[numTypes] = { 0.55f, 0.35f, 0.45f };
        { const float g = std::tan (3.14159265f * 380.0f / (float) sr); boxK = 1.0f / 0.8f; boxA1 = 1.0f / (1.0f + g * (g + boxK)); boxA2 = g * boxA1; boxA3 = g * boxA2; }
        boxDip = dip[type]; airLift = lift[type]; aAir = 1.0f - std::exp (-6.2831853f * 5000.0f / (float) sr);
        apGain = type == Room ? 0.55f : 0.68f;
        // level: a longer tail piles up more energy; keep the loudness of the reverb about the same across Decay
        wetGain = 0.55f / std::sqrt (std::max (0.25f, decay / 1.6f)) * (type == Room ? 1.25f : 1.0f);
    }
    float allPass (float x, int c, int k)
    {
        auto& b = ap[c][k]; int& p = apPos[c][k]; const float d = b[(size_t) p], y = d - apGain * x; b[(size_t) p] = x + apGain * y; p = (p + 1) % (int) b.size(); return y;
    }
    static float readFrac (const std::vector<float>& b, int w, float delay, int size)
    {
        const float d = std::clamp (delay, 1.0f, (float) size - 3.0f), pos = (float) w - d; const float fl = std::floor (pos); const float fr = pos - fl; int i0 = (int) fl % size; if (i0 < 0) i0 += size; const int i1 = (i0 + 1) % size;
        return b[(size_t) i0] + (b[(size_t) i1] - b[(size_t) i0]) * fr;
    }
    // Filters on the reverb only: 12 dB low cut and high cut (flat in between), a broad dip where a voice sounds like
    // a wooden box (around 380 Hz), and a little lift of the air above 5 kHz to give back what the room swallows.
    struct Svf { float g = 0, a1 = 0, a2 = 0, a3 = 0; };
    void setSvf (Svf& c, float hz) const { c.g = std::tan (3.14159265f * hz / (float) sr); c.a1 = 1.0f / (1.0f + c.g * (c.g + 1.41421356f)); c.a2 = c.g * c.a1; c.a3 = c.g * c.a2; }
    struct OutF { float h1 = 0, h2 = 0, l1 = 0, l2 = 0, b1 = 0, b2 = 0, air = 0; };
    float filt (float x, OutF& f) const
    {
        { const float v3 = x - f.h2, v1 = hpC.a1 * f.h1 + hpC.a2 * v3, v2 = f.h2 + hpC.a2 * f.h1 + hpC.a3 * v3; f.h1 = 2.0f * v1 - f.h1; f.h2 = 2.0f * v2 - f.h2; x = x - 1.41421356f * v1 - v2; }      // low cut
        { const float v3 = x - f.l2, v1 = lpC.a1 * f.l1 + lpC.a2 * v3, v2 = f.l2 + lpC.a2 * f.l1 + lpC.a3 * v3; f.l1 = 2.0f * v1 - f.l1; f.l2 = 2.0f * v2 - f.l2; x = v2; }                           // high cut
        { const float v3 = x - f.b2, v1 = boxA1 * f.b1 + boxA2 * v3, v2 = f.b2 + boxA2 * f.b1 + boxA3 * v3; f.b1 = 2.0f * v1 - f.b1; f.b2 = 2.0f * v2 - f.b2; x -= boxDip * boxK * v1; }              // the box dip
        f.air += (x - f.air) * aAir; return x + (x - f.air) * airLift;                                                                                                                              // air
    }
    float coef (float ms) const { return 1.0f - std::exp (-1.0f / (ms * 0.001f * (float) sr)); }

    double sr = 48000.0, phase = 0.0; Type type = Plate;
    std::vector<float> pre, preR, line[lines], ap[2][4]; int apPos[2][4] {}, wPre = 0, wLine = 0;
    float len[lines] {}, lenSm[lines] {}, fb[lines] {}, damp[lines] {}, lowState[lines] {}; OutF outF[2];
    float decay = 1.6f, sizeSet = 0.5f, preSet = 0, preSm = 0, dampSet = 0.5f, duck = 0.4f, widthSet = 1, widthSm = 1, mix = 0.25f, mixSm = 0.25f;
    Svf hpC, lpC; float boxK = 1.25f, boxA1 = 0, boxA2 = 0, boxA3 = 0, boxDip = 0.4f, airLift = 0.5f, aAir = 0.5f;
    float aDamp = 1, aLoopLow = 0, aDuckA = 0, aDuckR = 0, aSmooth = 0, duckEnv = 0, duckGain = 1, driftSamples = 0, apGain = 0.68f, wetGain = 0.5f;
    std::atomic<float> uiIn { 0.0f }, uiOut { 0.0f }, uiWet { 0.0f }, uiDuck { 1.0f };
};
