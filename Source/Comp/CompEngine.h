// Mikser Comp – one compressor, four characters (in the spirit of Logic's Compressor with its circuit types).
// Plain C++ (no JUCE):   g++ -O2 -std=c++17 -ISource/Comp Tests/CompTest.cpp
//
//   Clean  – modern VCA: feed-forward, peak detector, does exactly what the numbers say.
//   Punch  – FET ("76"-style): feedback detector, fast, a little odd-harmonic bite when pushed.
//   Opto   – optical leveller: RMS detector, very soft knee, release that remembers how long it was working.
//   Glue   – bus VCA: RMS detector, program-dependent release, made to hold a mix or a beat together.
// Zero latency. Stereo linked. Sidechain high-pass so kick and 808 don't pump the vocal or the beat.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#ifndef M_PI   // MSVC only has it with _USE_MATH_DEFINES
 #define M_PI 3.14159265358979323846
#endif

class CompEngine
{
public:
    enum Model { clean, punch, opto, glue, numModels };

    struct Params
    {
        Model model = clean;
        float thresholdDb = -18.0f, ratio = 4.0f, kneeDb = 6.0f, attackMs = 10.0f, releaseMs = 120.0f;
        bool autoRelease = false, autoGain = true;
        float makeupDb = 0.0f, mix = 1.0f, scHighPassHz = 0.0f, color = 0.3f;
        bool active = true;
    };

    void prepare (double sampleRate) { sr = sampleRate; reset(); updateFilters(); }
    void reset() { grDb = grFast = grSlow = 0.0; rms = 0.0; fbLevel = 0.0; optoMemory = 0.0; hp1 = {}; hp2 = {}; for (auto& c : colorState) c = 0.0; fresh = true; }
    void setParams (const Params& np)
    {
        const bool hpChanged = np.scHighPassHz != p.scHighPassHz; p = np; if (hpChanged) updateFilters();
        if (fresh) { fresh = false; mixNow = p.active ? p.mix : 0.0; makeupNow = std::pow (10.0, (p.makeupDb + (p.autoGain ? autoMakeupDb() : 0.0f)) / 20.0); }
    }

    /** The static curve: how many dB come off at this input level (no time behaviour). Used by the display too. */
    static float gainReductionDb (float inDb, float thresholdDb, float ratio, float kneeDb)
    {
        const float slope = ratio >= 30.0f ? 1.0f : 1.0f - 1.0f / std::max (1.0f, ratio);
        const float over = inDb - thresholdDb;
        if (kneeDb > 0.01f && std::abs (over) < kneeDb * 0.5f) { const float x = over + kneeDb * 0.5f; return slope * x * x / (2.0f * kneeDb); }
        return over > 0.0f ? slope * over : 0.0f;
    }

    float effectiveKnee() const { return p.model == opto ? std::max (p.kneeDb, 14.0f) : p.model == glue ? std::max (p.kneeDb, 2.0f) : p.kneeDb; }

    /** Make-up the Auto Gain adds: about what a loud signal (−6 dBFS) loses, so A/B with bypass stays fair-ish. */
    float autoMakeupDb() const { return 0.6f * gainReductionDb (-6.0f, p.thresholdDb, p.ratio, effectiveKnee()); }

    void process (float* const* io, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        const double atk = coef (p.model == punch ? std::max (0.02f, p.attackMs * 0.5f) : p.model == opto ? std::max (p.attackMs, 8.0f) : p.attackMs);
        const double rel = coef (p.releaseMs);
        // dual release (Auto, and always on Glue): a fast one for single peaks, a slow one that only charges when it keeps working
        const double relFast = coef (p.autoRelease ? std::max (20.0f, p.releaseMs * 0.35f) : p.releaseMs), relSlow = coef (std::max (300.0f, p.releaseMs * 6.0f)), slowAtk = coef (120.0f);
        const double rmsCoef = coef (p.model == opto ? 12.0f : 6.0f);
        const float knee = effectiveKnee();
        const double makeupTarget = std::pow (10.0, (p.makeupDb + (p.autoGain ? autoMakeupDb() : 0.0f)) / 20.0);
        const double mixTarget = p.active ? p.mix : 0.0;
        const double smooth = 1.0 - std::exp (-1.0 / (0.02 * sr));
        float maxGr = 0.0f, inPk = 0.0f, outPk = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const double l = io[0][i], r = numCh > 1 ? io[1][i] : l;
            inPk = std::max (inPk, (float) std::max (std::abs (l), std::abs (r)));

            // detector input: sidechain high-pass on the mono-ish sum, or (Punch) the output it produced last time
            double det = scFilter (0.5 * (l + r), std::max (std::abs (l), std::abs (r)));
            double levelDb;
            if (p.model == punch)
            {
                const double x = std::max (std::abs (det), fbLevel);          // feedback: looks at what came out
                levelDb = 20.0 * std::log10 (x + 1.0e-9);
            }
            else if (p.model == opto || p.model == glue)
            {
                rms += (det * det - rms) * rmsCoef;
                levelDb = 10.0 * std::log10 (rms + 1.0e-18) + 3.01;            // so a sine reads like its peak
            }
            else levelDb = 20.0 * std::log10 (std::abs (det) + 1.0e-9);

            const double want = gainReductionDb ((float) levelDb, p.thresholdDb, p.ratio, knee);

            if (p.model == opto)
            {
                // release that remembers: the longer it has been holding, the slower it lets go
                optoMemory += ((want > 1.0 ? 1.0 : 0.0) - optoMemory) * coef (1500.0f);
                const double r1 = coef ((float) (p.releaseMs * (0.4 + 4.0 * optoMemory)));
                grDb += (want - grDb) * (want > grDb ? atk : r1);
            }
            else if (p.autoRelease || p.model == glue)
            {
                grFast += (want - grFast) * (want > grFast ? atk : relFast);
                grSlow += (want - grSlow) * (want > grSlow ? slowAtk : relSlow);
                grDb = std::max (grFast, grSlow);
            }
            else grDb += (want - grDb) * (want > grDb ? atk : rel);

            const double g = std::pow (10.0, -grDb / 20.0);
            makeupNow += (makeupTarget - makeupNow) * smooth; mixNow += (mixTarget - mixNow) * smooth;

            double outL = l * g, outR = r * g;
            fbLevel = std::max (std::abs (outL), std::abs (outR));
            outL = colour (outL * makeupNow, 0); outR = colour (outR * makeupNow, 1);
            outL = l + mixNow * (outL - l); outR = r + mixNow * (outR - r);

            io[0][i] = (float) outL; if (numCh > 1) io[1][i] = (float) outR;
            maxGr = std::max (maxGr, (float) grDb);
            outPk = std::max (outPk, (float) std::max (std::abs (outL), std::abs (outR)));
        }
        if (std::abs (rms) < 1.0e-20) rms = 0.0;
        reduction.store (p.active ? maxGr : 0.0f); inPeak.store (inPk); outPeak.store (outPk);
    }

    float getReductionDb() const { return reduction.load(); }
    float getInputPeak() const { return inPeak.load(); }
    float getOutputPeak() const { return outPeak.load(); }

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };

    Params p;
    double sr = 48000.0, grDb = 0.0, grFast = 0.0, grSlow = 0.0, rms = 0.0, fbLevel = 0.0, optoMemory = 0.0, mixNow = 1.0, makeupNow = 1.0;
    Biquad hp1, hp2; bool hpOn = false, fresh = true;
    double colorState[2] = { 0.0, 0.0 };
    std::atomic<float> reduction { 0.0f }, inPeak { 0.0f }, outPeak { 0.0f };

    double coef (float ms) const { return 1.0 - std::exp (-1.0 / (std::max (0.01f, ms) * 0.001 * sr)); }

    void updateFilters()
    {
        hpOn = p.scHighPassHz >= 20.0f;
        if (! hpOn) return;
        const double w = 2.0 * M_PI * std::min ((double) p.scHighPassHz, sr * 0.45) / sr, cw = std::cos (w), al = std::sin (w) / (2.0 * 0.7071);
        const double a0 = 1 + al; Biquad b; b.b0 = (1 + cw) / 2 / a0; b.b1 = -(1 + cw) / a0; b.b2 = (1 + cw) / 2 / a0; b.a1 = -2 * cw / a0; b.a2 = (1 - al) / a0;
        hp1.b0 = hp2.b0 = b.b0; hp1.b1 = hp2.b1 = b.b1; hp1.b2 = hp2.b2 = b.b2; hp1.a1 = hp2.a1 = b.a1; hp1.a2 = hp2.a2 = b.a2;
    }
    /** Detector signal: without the sidechain filter the louder channel (true stereo link), with it the filtered sum. */
    double scFilter (double sum, double peak)
    {
        if (! hpOn) return peak;
        return hp2.run (hp1.run (sum)) * 1.41;
    }

    /** Character of each model, only when Color is up. Level-neutral at low levels. */
    double colour (double x, int ch)
    {
        const double c = p.color;
        if (c <= 0.001) return x;
        switch (p.model)
        {
            case punch: { const double d = 1.0 + 3.0 * c; return x + c * (std::tanh (x * d) / d - x) * 1.6; }                          // odd harmonics, bite
            case opto:  { const double y = x + 0.12 * c * (x * x - colorState[ch]); colorState[ch] += (x * x - colorState[ch]) * 0.0005; return y; }   // 2nd harmonic, no DC
            case glue:  { const double d = 1.0 + 1.5 * c; return x + c * (std::tanh (x * d) / d - x) * 0.8; }
            default:    { const double d = 1.0 + 0.8 * c; return x + c * (std::tanh (x * d) / d - x) * 0.5; }
        }
    }
};
