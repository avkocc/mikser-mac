#pragma once
#include <atomic>
#include <cmath>
#include <algorithm>

// ============================================================================
//  Biss – fast FET-style compressor (the "76" kind)                    v0.1
//
//  Our own take on the classic FET limiting amplifier. Not a copy of any product:
//  it follows how that circuit behaves, with our own numbers.
//
//    Like the hardware there is no threshold knob:
//      Input   pushes the signal into a fixed threshold (more = more compression)
//      Output  brings the level back
//
//    What makes it "FET":
//      - the detector listens to the OUTPUT (feedback). So the harder it works,
//        the faster it grabs, and it never sounds like it "switches on".
//      - attack in fractions of a millisecond, release 50 ms to 1.1 s
//      - release remembers: a short peak lets go quickly, a long loud stretch slowly
//      - a little transistor colour that grows with the reduction
//
//    Ratio 4 / 8 / 12 / 20, and All: every button in. Slower grab, faster let-go,
//    more dirt: the explosive drum-room / shouted-vocal sound.
//
//  Input at the neutral point, Output 0, Mix 100 and a quiet signal = clean.
//  The plugin runs this engine at twice the project rate (a few samples of delay, reported to the host).
//  The feedback loop is solved per sample (no one-sample delay), so it is stable at any ratio.
//  All TUNE values are constants here.
// ============================================================================
class BissEngine
{
public:
    enum Ratio { R4 = 0, R8, R12, R20, All };

    // TUNE
    static constexpr float thresholdDb = -18.0f;                 // fixed, like the hardware; Input moves the signal against it
    static constexpr float ratios[5] = { 4.0f, 8.0f, 12.0f, 20.0f, 16.0f };
    static constexpr float knees[5]  = { 3.0f, 1.5f, 1.0f, 0.6f, 2.0f };     // dB at the detector (it hears the output, so a small knee here is a wide one at the input)
    static constexpr float attackMinMs = 0.02f, attackMaxMs = 0.8f;
    static constexpr float releaseMinMs = 50.0f, releaseMaxMs = 1100.0f;
    static constexpr float allAttackTimes = 3.0f, allReleaseTimes = 0.45f;   // All: slower in, faster out
    static constexpr float memorySeconds = 0.6f;                 // how long loud passages slow the release down
    static constexpr float colour = 0.10f, allColour = 0.45f;    // transistor dirt at 10 dB of reduction
    static constexpr float maxReductionDb = 36.0f;

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate; nCh = std::clamp (channels, 1, 2);
        aMem = coef (memorySeconds); reset();
    }
    void reset() { smReady = false; scState[0] = scState[1] = 0.0f; g = 0.0f; memory = 0.0f; dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.0f; grNow.store (0.0f); inPeak.store (0.0f); outPeak.store (0.0f); }

    /** attack / release 0..1 (0 = slowest, 1 = fastest, like turning the hardware knobs to 7). */
    void setParams (float inputDb, float outputDb, Ratio r, float attack, float release, float mixAmount)
    {
        inGain = dbToGain (inputDb); outGain = dbToGain (outputDb); ratio = r; mix = std::clamp (mixAmount, 0.0f, 1.0f);
        const float a = std::clamp (attack, 0.0f, 1.0f), rl = std::clamp (release, 0.0f, 1.0f);
        float attMs = attackMaxMs * std::pow (attackMinMs / attackMaxMs, a), relMs = releaseMaxMs * std::pow (releaseMinMs / releaseMaxMs, rl);
        if (r == All) { attMs *= allAttackTimes; relMs *= allReleaseTimes; }
        aAtt = coef (attMs * 0.001f); relSeconds = relMs * 0.001f; inDb = inputDb; updateAuto();
    }
    /** 0.2 extras. scLowCutHz: the compressor does not react below this (plosives, 808 bleed; 20 = off).
        colourAmount 0..1: how much transistor dirt comes with the work (0.5 = as before).
        autoLevel: Output is corrected so a voice at about -12 dBFS comes out as loud as it went in, whatever Input and Ratio are. */
    void setExtras (float scLowCutHz, float colourAmount, bool autoLevel)
    {
        const float hz = std::clamp (scLowCutHz, 20.0f, 500.0f); aSc = hz <= 20.5f ? 0.0f : 1.0f - std::exp (-6.2831853f * hz / (float) sr);
        colourScale = 2.0f * std::clamp (colourAmount, 0.0f, 1.0f); autoOn = autoLevel; updateAuto();
    }
    float getAutoDb() const { return autoDb; }
    static float attackMs (float knob)  { return attackMaxMs * std::pow (attackMinMs / attackMaxMs, std::clamp (knob, 0.0f, 1.0f)); }
    static float releaseMs (float knob) { return releaseMaxMs * std::pow (releaseMinMs / releaseMaxMs, std::clamp (knob, 0.0f, 1.0f)); }

    /** Static curve: reduction in dB for a level (dBFS, after Input) once everything has settled. */
    static float curveDb (float levelDb, Ratio r)
    {
        // feedback: reduction G solves G = (R-1) * knee (level - G - threshold)
        float G = 0.0f;
        for (int i = 0; i < 40; ++i) { const float f = G - (ratios[r] - 1.0f) * kneeFn (levelDb - G - thresholdDb, knees[r]); const float d = 1.0f + (ratios[r] - 1.0f) * kneeSlope (levelDb - G - thresholdDb, knees[r]); G -= f / d; }
        return std::clamp (G, 0.0f, maxReductionDb);
    }

    void process (float* const* io, int numCh, int n)
    {
        const int chs = std::min (nCh, numCh);
        if (chs < 1 || n < 1) return;
        const float R1 = ratios[ratio] - 1.0f, knee = knees[ratio], dirt = (ratio == All ? allColour : colour) * colourScale, outTarget = outGain * autoGain;
        // Input, Output and Mix glide to a new setting over about 15 ms, so turning a knob never zips or clicks
        const float aP = 1.0f - std::exp (-1.0f / (0.015f * (float) sr)); if (! smReady) { inSm = inGain; outSm = outTarget; mixSm = mix; smReady = true; }
        float pkIn = 0.0f, pkOut = 0.0f, grMax = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            inSm += (inGain - inSm) * aP; outSm += (outTarget - outSm) * aP; mixSm += (mix - mixSm) * aP;
            float peak = 0.0f, x[2] = { 0.0f, 0.0f };
            for (int c = 0; c < chs; ++c) { x[c] = io[c][i] * inSm; scState[c] += (x[c] - scState[c]) * aSc; peak = std::max (peak, std::abs (x[c] - scState[c])); pkIn = std::max (pkIn, std::abs (io[c][i])); }
            const float lvl = 20.0f * std::log10 (peak + 1.0e-9f) - thresholdDb;      // dB over the threshold, before reduction

            // feedback loop, solved for this sample: gNew = g + a * ( (R-1) * knee(lvl - gNew) - gNew )
            const float wanted = R1 * kneeFn (lvl - g, knee);
            const bool attacking = wanted > g;
            const float a = attacking ? aAtt : coef (relSeconds * (0.30f + 0.70f * memory));
            float gn = g;
            for (int it = 0; it < 3; ++it)
            {
                const float d = lvl - gn, f = gn - g - a * (R1 * kneeFn (d, knee) - gn), fp = 1.0f + a * (1.0f + R1 * kneeSlope (d, knee));
                gn -= f / fp;
            }
            g = std::clamp (gn, 0.0f, maxReductionDb);
            memory += (std::clamp (g / 12.0f, 0.0f, 1.0f) - memory) * aMem;
            grMax = std::max (grMax, g);

            const float gain = dbToGain (-g);
            const float k = dirt * std::min (1.0f, g / 10.0f);                         // colour grows with the work
            for (int c = 0; c < chs; ++c)
            {
                float y = x[c] * gain;
                if (k > 1.0e-4f)
                {
                    // bent curve around a small offset: even + odd harmonics; unity for quiet signals, offset removed again
                    const float drive = 1.0f + 1.5f * k, bias = 0.25f * k, tb = std::tanh (bias), unity = 1.0f / (drive * (1.0f - tb * tb));
                    y = (std::tanh (y * drive + bias) - tb) * unity;
                }
                const float hp = y - dcX[c] + 0.9995f * dcY[c]; dcX[c] = y; dcY[c] = hp;       // always running, so switching colour never clicks
                y = (k > 1.0e-4f ? hp : y) * outSm;
                const float dry = io[c][i];
                y = dry + (y - dry) * mixSm;
                io[c][i] = y; pkOut = std::max (pkOut, std::abs (y));
            }
        }
        grNow.store (grMax); inPeak.store (pkIn); outPeak.store (pkOut);
    }

    static constexpr float autoReferenceDb = -12.0f;
    void updateAuto() { autoDb = autoOn ? curveDb (autoReferenceDb + inDb, ratio) - inDb : 0.0f; autoGain = dbToGain (autoDb); }
    float aSc = 0.0f, scState[2] {}, colourScale = 1.0f, inDb = 0.0f, autoDb = 0.0f, autoGain = 1.0f; bool autoOn = false;
    float getReductionDb() const { return grNow.load(); }
    float getInPeak() const { return inPeak.load(); }
    float getOutPeak() const { return outPeak.load(); }

private:
    static float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
    // soft knee: 0 below, a parabola through the knee, then a straight line
    static float kneeFn (float d, float knee) { if (d <= -knee * 0.5f) return 0.0f; if (d >= knee * 0.5f) return d; const float t = d + knee * 0.5f; return t * t / (2.0f * knee); }
    static float kneeSlope (float d, float knee) { if (d <= -knee * 0.5f) return 0.0f; if (d >= knee * 0.5f) return 1.0f; return (d + knee * 0.5f) / knee; }
    float coef (float seconds) const { return 1.0f - std::exp (-1.0f / (std::max (1.0e-6f, seconds) * (float) sr)); }

    double sr = 48000.0; int nCh = 2;
    float inGain = 1.0f, outGain = 1.0f, mix = 1.0f, inSm = 1.0f, outSm = 1.0f, mixSm = 1.0f; bool smReady = false; Ratio ratio = R4;
    float aAtt = 0.5f, relSeconds = 0.2f, aMem = 0.0f;
    float g = 0.0f, memory = 0.0f, dcX[2] {}, dcY[2] {};
    std::atomic<float> grNow { 0.0f }, inPeak { 0.0f }, outPeak { 0.0f };
};
