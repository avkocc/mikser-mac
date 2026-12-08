#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <cmath>

// ============================================================================
//  Samt – optical levelling for vocals (stereo, linked)          v0.2
//
//  Our own take on the classic electro-optical leveller. Not a copy of any product:
//  it follows how a light cell behaves, with our own numbers.
//
//    One knob does the work:
//      Peak Reduction  how deep the voice is pushed into the cell. The level it takes away from the loud
//                      words is given back automatically, so what you hear while turning it is the quiet
//                      words coming up to the loud ones, not the whole thing getting quieter.
//      Gain            a trim on top of that
//
//    What makes it "optical":
//      - slow-ish attack (about 10 ms): consonants get through, the body is held
//      - release in two parts: about half is back in 60 ms, the rest takes
//        0.5 to 5 seconds, and the longer and harder it worked, the longer it takes.
//        That is why it sounds like a hand on the fader and not like a pump.
//      - no fixed ratio: just over the threshold it is gentle (about 2:1), the louder it gets the firmer
//        it holds (up to about 10:1). That is what pulls quiet and loud words together.
//
//    Compress  gentle to firm, as above: everyday vocal levelling
//    Limit     firm almost at once (up to about 30:1): holds a wild take in place
//
//    Warmth    a touch of tube colour after the cell (even harmonics). 0 = clean.
//    Mix       parallel blend. No latency, so dry and wet stay in phase.
//
//    The detector listens to both channels together (linked), so the stereo picture does not move,
//    and it ignores everything below 90 Hz, so pops and rumble do not duck the voice.
//
//  Peak Reduction 0 + Warmth 0 + Gain 0 + Mix 100 = bit-identical to the input.
//  All TUNE values are constants here.
// ============================================================================
class SamtEngine
{
public:
    enum Mode { Compress = 0, Limit };

    // TUNE
    static constexpr float thresholdPerUnit = -50.0f;   // Peak Reduction 100 % puts the threshold here (dBFS)
    static constexpr float slopeCompress = 0.90f, bendCompress = 5.0f;    // final slope (0.90 = 10:1) and how many dB over the threshold it takes to get there
    static constexpr float slopeLimit = 0.967f,  bendLimit = 3.0f;        // 30:1, reached quickly
    static constexpr float autoGainLevelDb = -12.0f;    // a word at this level comes out about as loud as it went in ...
    static constexpr float autoGainShare = 0.85f;       // ... this share of its reduction is given back
    static constexpr float attackMs = 10.0f;
    static constexpr float fastReleaseMs = 60.0f;       // the quick half
    static constexpr float slowAttackMs = 70.0f;        // the cell needs light for a while before the slow half builds
    static constexpr float slowReleaseMin = 0.25f, slowReleaseMax = 2.0f;  // seconds
    static constexpr float memorySeconds = 2.0f;        // how long the cell "remembers" being lit
    static constexpr float slowShare = 0.35f;           // part of the reduction that releases slowly (more = a quiet word after a loud one stays down longer)
    static constexpr float detectorHighPassHz = 90.0f;
    static constexpr float maxReductionDb = 30.0f;

    void prepare (double sampleRate, int /*blockSize*/, int channels)
    {
        sr = sampleRate; nCh = juce::jlimit (1, 2, channels);
        setDetector (detectorHighPassHz, 0.0f);
        aAtt = coef (attackMs * 0.001f); aFastRel = coef (fastReleaseMs * 0.001f); aSlowAtt = coef (slowAttackMs * 0.001f);
        aMem = coef (memorySeconds);
        reset();
    }
    void reset()
    { smReady = false;
        fast = slow = memory = 0.0f; for (auto& f : sc) f = {}; dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.0f;
        grNow.store (0.0f); inPeak.store (0.0f); outPeak.store (0.0f);
    }
    void setParams (float peakReduction, float gainDb, Mode m, float warmthAmount, float mixAmount)
    {
        pr = juce::jlimit (0.0f, 1.0f, peakReduction); mode = m;
        makeup = juce::Decibels::decibelsToGain (gainDb + autoGainDb (pr, m));
        warmth = juce::jlimit (0.0f, 1.0f, warmthAmount); mix = juce::jlimit (0.0f, 1.0f, mixAmount);
    }

    /** What the cell listens to. lowCutHz: below this it does not react (plosives, rumble, 808 bleed).
        emphasis 0..1: it reacts more to the sharp top of the voice (S, T, presence), up to +12 dB above 3 kHz. */
    void setDetector (float lowCutHz, float emphasis)
    {
        const float hz = juce::jlimit (20.0f, 500.0f, lowCutHz), e = juce::jlimit (0.0f, 1.0f, emphasis);
        if (hz == scHz && e == scEmph) return; scHz = hz; scEmph = e;
        const float g = std::tan (juce::MathConstants<float>::pi * hz / (float) sr), k = 1.41421356f;                 // 12 dB per octave, as before
        hpA1 = 1.0f / (1.0f + g * (g + k)); hpA2 = g * hpA1; hpA3 = g * hpA2;
        aEmph = 1.0f - std::exp (-6.2831853f * 3000.0f / (float) sr); emphGain = std::pow (10.0f, 12.0f * e / 20.0f) - 1.0f;
    }
    /** What is given back automatically at this setting, dB. */
    static float autoGainDb (float peakReduction, Mode m) { return autoGainShare * curveDb (autoGainLevelDb, peakReduction, m); }

    /** Static curve: reduction in dB (positive) for a detector level in dBFS. */
    static float curveDb (float levelDb, float peakReduction, Mode m)
    {
        if (peakReduction <= 0.0001f) return 0.0f;
        const float thr = thresholdPerUnit * peakReduction, top = m == Limit ? slopeLimit : slopeCompress, bend = m == Limit ? bendLimit : bendCompress;
        const float over = levelDb - thr;
        if (over <= 0.0f) return 0.0f;
        // slope starts at zero and bends towards `top`: gentle just over the threshold, firm far above it
        const float g = top * (over - bend * (1.0f - std::exp (-over / bend)));
        return juce::jmin (maxReductionDb, g);
    }

    void process (juce::AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples(), chs = juce::jmin (nCh, buffer.getNumChannels());
        if (chs < 1 || n < 1) return;
        // Gain and Mix glide to a new setting over about 15 ms, so turning a knob never zips or clicks
        const float aP = 1.0f - std::exp (-1.0f / (0.015f * (float) sr)); if (! smReady) { makeupSm = makeup; mixSm = mix; smReady = true; }
        const bool clean = pr <= 0.0001f && warmth <= 0.0001f && std::abs (makeup - 1.0f) < 1.0e-6f && std::abs (makeupSm - 1.0f) < 1.0e-5f;
        float pkIn = 0.0f, pkOut = 0.0f, grMax = 0.0f;
        // tube stage: a bent curve around a small offset gives even harmonics; scaled so quiet signals pass at unity
        const float drive = 1.0f + 1.6f * warmth, bias = 0.22f * warmth, tb = std::tanh (bias), unity = 1.0f / (drive * (1.0f - tb * tb));
        float* d[2] = { buffer.getWritePointer (0), chs > 1 ? buffer.getWritePointer (1) : nullptr };
        for (int i = 0; i < n; ++i)
        {
            makeupSm += (makeup - makeupSm) * aP; mixSm += (mix - mixSm) * aP;
            float det = 0.0f;
            for (int ch = 0; ch < chs; ++ch) { pkIn = juce::jmax (pkIn, std::abs (d[ch][i])); det = juce::jmax (det, std::abs (listen (d[ch][i], sc[ch]))); }
            const float target = curveDb (juce::Decibels::gainToDecibels (det, -120.0f), pr, mode);

            // the slow half: charges only while there is light for a while, lets go depending on the cell's memory
            const float slowTarget = target * slowShare;
            if (slowTarget > slow) slow += (slowTarget - slow) * aSlowAtt;
            else                   slow += (slowTarget - slow) * coef (slowReleaseMin + (slowReleaseMax - slowReleaseMin) * memory);
            // the fast half takes whatever the slow one has not got yet
            const float fastTarget = juce::jmax (0.0f, target - slow);
            fast += (fastTarget - fast) * (fastTarget > fast ? aAtt : aFastRel);
            const float gr = fast + slow;
            memory += (juce::jlimit (0.0f, 1.0f, gr / 10.0f) - memory) * aMem;
            grMax = juce::jmax (grMax, gr);
            if (clean) { for (int ch = 0; ch < chs; ++ch) pkOut = juce::jmax (pkOut, std::abs (d[ch][i])); continue; }      // nothing to do: leave the samples alone

            const float g = juce::Decibels::decibelsToGain (-gr);
            for (int ch = 0; ch < chs; ++ch)
            {
                const float dry = d[ch][i];
                float y = dry * g;
                if (warmth > 0.0001f)
                {
                    y = (std::tanh (y * drive + bias) - tb) * unity;
                    const float out = y - dcX[ch] + 0.9995f * dcY[ch]; dcX[ch] = y; dcY[ch] = out; y = out;                  // the offset must not reach the output
                }
                y *= makeupSm;
                y = dry + (y - dry) * mixSm;
                d[ch][i] = y; pkOut = juce::jmax (pkOut, std::abs (y));
            }
        }
        grNow.store (grMax); inPeak.store (pkIn); outPeak.store (pkOut);
    }

    float getReductionDb() const { return grNow.load(); }      // positive dB, biggest value of the last block
    float getInPeak() const  { return inPeak.load(); }
    float getOutPeak() const { return outPeak.load(); }

private:
    float coef (float seconds) const { return 1.0f - std::exp (-1.0f / (juce::jmax (1.0e-4f, seconds) * (float) sr)); }
    double sr = 48000.0; int nCh = 2;
    float pr = 0.0f, makeup = 1.0f, warmth = 0.0f, mix = 1.0f, makeupSm = 1.0f, mixSm = 1.0f; bool smReady = false; Mode mode = Compress;
    float aAtt = 0, aFastRel = 0, aSlowAtt = 0, aMem = 0;
    float fast = 0, slow = 0, memory = 0, dcX[2] {}, dcY[2] {};
    struct Listen { float s1 = 0, s2 = 0, lp = 0; };
    float listen (float x, Listen& f) const
    {
        const float v3 = x - f.s2, v1 = hpA1 * f.s1 + hpA2 * v3, v2 = f.s2 + hpA2 * f.s1 + hpA3 * v3; f.s1 = 2.0f * v1 - f.s1; f.s2 = 2.0f * v2 - f.s2;
        const float hp = x - 1.41421356f * v1 - v2; f.lp += (hp - f.lp) * aEmph; return hp + (hp - f.lp) * emphGain;
    }
    Listen sc[2]; float scHz = -1.0f, scEmph = -1.0f, hpA1 = 0, hpA2 = 0, hpA3 = 0, aEmph = 0.3f, emphGain = 0.0f;
    std::atomic<float> grNow { 0.0f }, inPeak { 0.0f }, outPeak { 0.0f };
};
