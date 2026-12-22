// Mikser Reverb 2 – an algorithmic reverb in the spirit of Logic's ChromaVerb. Plain C++ (no JUCE):
//   g++ -O2 -std=c++17 -ISource/Verb Tests/SpaceTest.cpp
//
// Pre-delay -> input diffusion (4 all-passes) -> early reflections (room shaped taps)
//           -> late field: 8-line feedback delay network, Householder mixing, slowly modulated lines,
//              three-band decay per line (Bass / Mid / Damp) so lows die sooner than mids and highs roll off naturally
//           -> wet EQ (Low Cut / High Cut), width, ducking under the voice, freeze.
// Made to stay clear: the low end of the tail is cut and decays faster by default, so the room never muds the beat.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#ifndef M_PI   // MSVC only has it with _USE_MATH_DEFINES
 #define M_PI 3.14159265358979323846
#endif

class SpaceEngine
{
public:
    enum Type { room, chamber, hall, plate, vocalPlate, ambience, darkHall, numTypes };

    struct Params
    {
        Type type = vocalPlate;
        float decay = 1.6f;        // seconds (RT60 in the mids)
        float size = 0.5f;         // 0..1
        float preDelayMs = 25.0f;
        float damping = 0.35f;     // 0..1: how much faster the highs die
        float bass = 0.7f;         // low decay multiplier 0.3..1.5
        float lowCut = 250.0f, highCut = 12000.0f;
        float duck = 0.4f, width = 1.0f, mix = 0.2f;
        float mod = 0.4f, diffusion = 0.75f;
        bool freeze = false, active = true;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const int maxPre = (int) (0.5 * sr) + 8;
        for (auto& d : pre) d.assign ((size_t) maxPre, 0.0f);
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) diff[c][k].buf.assign ((size_t) (0.03 * sr) + 8, 0.0f);
        for (auto& e : erBuf) e.assign ((size_t) (0.12 * sr) + 8, 0.0f);
        for (auto& l : lines) l.buf.assign ((size_t) (0.25 * sr * 1.7) + 64, 0.0f);
        reset(); fresh = true;
    }

    void reset()
    {
        for (auto& d : pre) std::fill (d.begin(), d.end(), 0.0f);
        for (auto& c : diff) for (auto& a : c) { std::fill (a.buf.begin(), a.buf.end(), 0.0f); a.pos = 0; }
        for (auto& e : erBuf) std::fill (e.begin(), e.end(), 0.0f);
        for (auto& l : lines) { std::fill (l.buf.begin(), l.buf.end(), 0.0f); l.pos = 0; l.lp1 = l.lp2 = 0.0; }
        prePos = erPos = 0; for (auto& s : eq) s = {}; duckEnv = 0.0; lfoPhase = 0.0;
    }

    void setParams (const Params& np)
    {
        p = np; updateDesign();
        if (fresh) { fresh = false; mixNow = p.active ? p.mix : 0.0f; sizeNow = targetSize; }
    }

    void process (float* const* io, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        const double smooth = 1.0 - std::exp (-1.0 / (0.03 * sr));
        const double mixT = p.active ? p.mix : 0.0;
        const int preLen = (int) pre[0].size(); const int preD = std::clamp ((int) (p.preDelayMs * 0.001 * sr), 0, preLen - 2);
        const double inGain = p.freeze ? 0.0 : 1.0;
        const double duckAtk = 1.0 - std::exp (-1.0 / (0.005 * sr)), duckRel = 1.0 - std::exp (-1.0 / (0.25 * sr));
        const double lfoInc = 2.0 * M_PI * (0.25 + 0.6 * p.mod) / sr;
        float wetPk = 0.0f, inPk = 0.0f, outPk = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const double xl = io[0][i], xr = numCh > 1 ? io[1][i] : xl;
            inPk = std::max (inPk, (float) std::max (std::abs (xl), std::abs (xr)));

            // pre-delay
            pre[0][(size_t) prePos] = (float) (xl * inGain); pre[1][(size_t) prePos] = (float) (xr * inGain);
            const int rp = (prePos - preD + preLen) % preLen; prePos = (prePos + 1) % preLen;
            double a = pre[0][(size_t) rp], b = pre[1][(size_t) rp];

            // input diffusion: smears the attack into a dense cloud (no flutter)
            for (int k = 0; k < 4; ++k) { a = diff[0][k].run (a, diffLen[0][k], diffGain); b = diff[1][k].run (b, diffLen[1][k], diffGain); }

            // early reflections from the diffused input
            const int erLen = (int) erBuf[0].size(); erBuf[0][(size_t) erPos] = (float) a; erBuf[1][(size_t) erPos] = (float) b;
            double erL = 0.0, erR = 0.0;
            for (int k = 0; k < numTaps; ++k)
            {
                erL += erGain[k] * erBuf[(k & 1)][(size_t) ((erPos - erTapL[k] + erLen) % erLen)];
                erR += erGain[k] * erBuf[((k + 1) & 1)][(size_t) ((erPos - erTapR[k] + erLen) % erLen)];
            }
            erPos = (erPos + 1) % erLen;

            // late field: 8 lines, Householder feedback
            sizeNow += (targetSize - sizeNow) * smooth * 0.2;
            lfoPhase += lfoInc; if (lfoPhase > 2.0 * M_PI) lfoPhase -= 2.0 * M_PI;
            std::array<double, numLines> o {};
            double sum = 0.0;
            for (int k = 0; k < numLines; ++k)
            {
                auto& L = lines[(size_t) k];
                const double mod = modDepth * std::sin (lfoPhase * (1.0 + 0.13 * k) + k * 0.9);
                const double d = std::max (4.0, baseLen[k] * sizeNow + mod);
                o[(size_t) k] = L.read (d);
                sum += o[(size_t) k];
            }
            const double h = 2.0 / numLines * sum;
            for (int k = 0; k < numLines; ++k)
            {
                auto& L = lines[(size_t) k];
                double v = o[(size_t) k] - h;                                   // Householder
                v = L.absorb (v, lowCoef, highCoef, gLow[k], gMid[k], gHigh[k]); // three-band decay of this line
                const double inject = (k & 1) ? (b + erR * 0.3) : (a + erL * 0.3);
                L.write (v + inject * inScale);
            }

            double wl = 0.0, wr = 0.0;
            for (int k = 0; k < numLines; ++k) { wl += o[(size_t) k] * outL[k]; wr += o[(size_t) k] * outR[k]; }
            wl = wl * lateLevel + erL * erLevel; wr = wr * lateLevel + erR * erLevel;

            // wet EQ: low cut and high cut (12 dB/oct each)
            wl = eq[2].run (eqHi, eq[0].run (eqLo, wl)); wr = eq[3].run (eqHi, eq[1].run (eqLo, wr));

            // width
            const double mid = 0.5 * (wl + wr), side = 0.5 * (wl - wr) * p.width;
            wl = mid + side; wr = mid - side;

            // ducking: the room steps back while the voice is there
            const double lvl = std::max (std::abs (xl), std::abs (xr));
            duckEnv += (lvl - duckEnv) * (lvl > duckEnv ? duckAtk : duckRel);
            const double duckDb = -p.duck * 12.0 * std::min (1.0, duckEnv / 0.25);
            const double dg = std::pow (10.0, duckDb / 20.0); duckGainNow = (float) dg;
            wl *= dg; wr *= dg;
            wetPk = std::max (wetPk, (float) std::max (std::abs (wl), std::abs (wr)));

            mixNow += (mixT - mixNow) * smooth;
            // equal-power-ish blend: dry stays full up to 50 %, then goes down; wet rises
            const double dryG = mixNow <= 0.5 ? 1.0 : std::cos ((mixNow - 0.5) * M_PI), wetG = std::sin (mixNow * M_PI * 0.5) * 1.65;
            const double yl = xl * dryG + wl * wetG, yr = xr * dryG + wr * wetG;
            io[0][i] = (float) yl; if (numCh > 1) io[1][i] = (float) yr;
            outPk = std::max (outPk, (float) std::max (std::abs (yl), std::abs (yr)));
        }
        for (auto& L : lines) { if (std::abs (L.lp1) < 1e-25) L.lp1 = 0.0; if (std::abs (L.lp2) < 1e-25) L.lp2 = 0.0; }
        wetPeak.store (wetPk); inPeak.store (inPk); outPeak.store (outPk); duckGain.store (duckGainNow);
    }

    float getWetPeak() const { return wetPeak.load(); }
    float getInputPeak() const { return inPeak.load(); }
    float getOutputPeak() const { return outPeak.load(); }
    float getDuckGain() const { return duckGain.load(); }
    const Params& getParams() const { return p; }

    /** Decay time of the tail (seconds to -60 dB) at a frequency, after Bass and Damp: for the display. */
    static float decayAt (const Params& p, float hz)
    {
        const float lowT = p.decay * p.bass, highT = p.decay * (1.0f - 0.85f * p.damping);
        const float dampHz = dampFreq (p);
        if (hz < 250.0f) { const float t = std::clamp (std::log2 (hz / 60.0f) / std::log2 (250.0f / 60.0f), 0.0f, 1.0f); return lowT + (p.decay - lowT) * t; }
        if (hz < dampHz) return p.decay;
        const float t = std::clamp (std::log2 (hz / dampHz) / 2.0f, 0.0f, 1.0f); return p.decay + (highT - p.decay) * t;
    }
    static float dampFreq (const Params& p) { return 9000.0f * std::pow (0.25f, p.damping) * (p.type == darkHall ? 0.5f : p.type == plate || p.type == vocalPlate ? 1.6f : 1.0f); }

private:
    static constexpr int numLines = 8, numTaps = 8;

    struct Allpass
    {
        std::vector<float> buf; int pos = 0;
        double run (double x, int len, double g)
        {
            const int sz = (int) buf.size(); const int rp = (pos - len + sz) % sz;
            const double d = buf[(size_t) rp], w = x + g * d; buf[(size_t) pos] = (float) w; pos = (pos + 1) % sz;
            return d - g * w;
        }
    };
    struct Line
    {
        std::vector<float> buf; int pos = 0; double lp1 = 0.0, lp2 = 0.0;
        double read (double delay) const
        {
            const int sz = (int) buf.size(); const double rp = (double) pos - delay; const double f = std::floor (rp); const double frac = rp - f;
            const int i0 = ((int) f % sz + sz) % sz, i1 = (i0 + 1) % sz;
            return buf[(size_t) i0] + (buf[(size_t) i1] - buf[(size_t) i0]) * frac;
        }
        void write (double v) { buf[(size_t) pos] = (float) v; pos = (pos + 1) % (int) buf.size(); }
        double absorb (double x, double lowC, double highC, double gl, double gm, double gh)
        {
            lp1 += (x - lp1) * lowC;  const double low = lp1;               // below ~250 Hz
            lp2 += (x - lp2) * highC; const double upToHigh = lp2;          // below the damping frequency
            return gl * low + gm * (upToHigh - low) + gh * (x - upToHigh);
        }
    };
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct Sec { double z1 = 0, z2 = 0; double run (const Biquad& q, double x) { const double y = q.b0 * x + z1; z1 = q.b1 * x - q.a1 * y + z2; z2 = q.b2 * x - q.a2 * y; return y; } };

    Params p; double sr = 48000.0; bool fresh = true;
    std::array<std::vector<float>, 2> pre; int prePos = 0;
    Allpass diff[2][4]; int diffLen[2][4] {}; double diffGain = 0.7;
    std::array<std::vector<float>, 2> erBuf; int erPos = 0; int erTapL[numTaps] {}, erTapR[numTaps] {}; double erGain[numTaps] {}; double erLevel = 0.3, lateLevel = 1.0;
    std::array<Line, numLines> lines;
    double baseLen[numLines] {}, gLow[numLines] {}, gMid[numLines] {}, gHigh[numLines] {}, outL[numLines] {}, outR[numLines] {};
    double lowCoef = 0.03, highCoef = 0.5, modDepth = 2.0, inScale = 0.35, targetSize = 1.0, sizeNow = 1.0, lfoPhase = 0.0, duckEnv = 0.0, mixNow = 0.0;
    float duckGainNow = 1.0f;
    Biquad eqLo, eqHi; std::array<Sec, 4> eq {};
    std::atomic<float> wetPeak { 0 }, inPeak { 0 }, outPeak { 0 }, duckGain { 1 };

    void updateDesign()
    {
        struct Shape { float sizeScale, diffusion, er, late, mod, erSpread; };
        static const Shape shapes[numTypes] = {
            { 0.55f, 0.70f, 0.55f, 0.85f, 0.6f, 0.35f },   // room
            { 0.75f, 0.75f, 0.40f, 0.95f, 0.7f, 0.55f },   // chamber
            { 1.25f, 0.72f, 0.28f, 1.00f, 1.0f, 1.00f },   // hall
            { 0.80f, 0.85f, 0.05f, 1.05f, 0.8f, 0.20f },   // plate: no early reflections, instant density
            { 0.70f, 0.82f, 0.08f, 1.00f, 0.6f, 0.20f },   // vocal plate: tight, dense, bright
            { 0.35f, 0.62f, 0.85f, 0.55f, 0.4f, 0.25f },   // ambience: mostly early, short
            { 1.40f, 0.70f, 0.25f, 1.00f, 1.1f, 1.00f } }; // dark hall
        const auto& sh = shapes[std::clamp ((int) p.type, 0, numTypes - 1)];
        const double scale = sr / 48000.0;

        targetSize = sh.sizeScale * (0.55 + 1.0 * p.size);
        static const double lens[numLines] = { 1031, 1327, 1523, 1871, 2137, 2423, 2797, 3089 };
        for (int k = 0; k < numLines; ++k) baseLen[k] = lens[k] * scale;

        // decay: gain per pass so each line reaches -60 dB after T seconds (per band)
        const double T = p.freeze ? 1.0e6 : std::max (0.1f, p.decay);
        const double Tl = p.freeze ? 1.0e6 : std::max (0.08, T * p.bass), Th = p.freeze ? 1.0e6 : std::max (0.05, T * (1.0 - 0.85 * p.damping));
        for (int k = 0; k < numLines; ++k)
        {
            const double secs = baseLen[k] * targetSize / sr;
            gMid[k] = std::pow (10.0, -3.0 * secs / T); gLow[k] = std::pow (10.0, -3.0 * secs / Tl); gHigh[k] = std::pow (10.0, -3.0 * secs / Th);
        }
        lowCoef = 1.0 - std::exp (-2.0 * M_PI * 250.0 / sr);
        highCoef = 1.0 - std::exp (-2.0 * M_PI * std::min ((double) dampFreq (p), sr * 0.45) / sr);

        // output: orthogonal sign patterns for L and R, so the tail is wide but mono-safe
        static const int sL[numLines] = { 1, -1, 1, -1, 1, 1, -1, -1 }, sR[numLines] = { 1, 1, -1, -1, -1, 1, 1, -1 };
        for (int k = 0; k < numLines; ++k) { outL[k] = sL[k] * 0.35; outR[k] = sR[k] * 0.35; }

        diffGain = 0.45 + 0.3 * p.diffusion * sh.diffusion / 0.75;
        static const double dl[4] = { 0.0047, 0.0036, 0.0127, 0.0093 };
        for (int k = 0; k < 4; ++k) { diffLen[0][k] = (int) (dl[k] * sr); diffLen[1][k] = (int) (dl[k] * sr * 1.07); }

        // early reflections: a room-shaped spread of taps inside 10..100 ms
        static const double tapT[numTaps] = { 0.011, 0.017, 0.023, 0.031, 0.043, 0.057, 0.071, 0.089 };
        for (int k = 0; k < numTaps; ++k)
        {
            const double t = tapT[k] * (0.4 + 0.6 * sh.erSpread) * (0.7 + 0.6 * p.size);
            erTapL[k] = std::clamp ((int) (t * sr), 1, (int) (0.11 * sr)); erTapR[k] = std::clamp ((int) (t * sr * 1.09), 1, (int) (0.11 * sr));
            erGain[k] = (k % 2 ? -1.0 : 1.0) * std::pow (0.82, k) * 0.45;
        }
        erLevel = sh.er; lateLevel = sh.late;
        modDepth = (1.0 + 6.0 * p.mod * sh.mod) * scale;
        inScale = 0.32;

        // wet EQ
        auto hp = [this] (double f) { const double w = 2 * M_PI * std::min (f, sr * 0.45) / sr, cw = std::cos (w), al = std::sin (w) / (2 * 0.7071), a0 = 1 + al;
                                      return Biquad { (1 + cw) / 2 / a0, -(1 + cw) / a0, (1 + cw) / 2 / a0, -2 * cw / a0, (1 - al) / a0 }; };
        auto lp = [this] (double f) { const double w = 2 * M_PI * std::min (f, sr * 0.45) / sr, cw = std::cos (w), al = std::sin (w) / (2 * 0.7071), a0 = 1 + al;
                                      return Biquad { (1 - cw) / 2 / a0, (1 - cw) / a0, (1 - cw) / 2 / a0, -2 * cw / a0, (1 - al) / a0 }; };
        eqLo = hp (std::max (20.0f, p.lowCut)); eqHi = lp (std::max (1000.0f, p.highCut));
    }
};
