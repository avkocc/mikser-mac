// Mikser EQ – an eight band channel EQ in the spirit of Logic's Channel EQ.
// Plain C++ (no JUCE), so it can be tested on its own:   g++ -O2 -std=c++17 -ISource/Eq Tests/EqTest.cpp
//
// Bands: 1 high pass, 2 low shelf, 3-6 bell, 7 high shelf, 8 low pass.
// The filters are "matched" second order sections (after M. Vicanek, 2016): the poles come straight from the
// analog prototype and the zeros are chosen so the digital curve meets the analog one at 0 Hz, at the band
// frequency and at Nyquist. Unlike the usual bilinear (RBJ) filters, a bell or shelf high up does not get
// squeezed towards Nyquist – a 12 kHz air shelf at 44.1 kHz sounds like it says. Zero latency.
//
// 0.20: the shelves and bells (2-7) can be dynamic. "Dynamic -6 dB" means: the band sits where you put it and goes up to
// 6 dB lower while its frequency range sticks out (+6: up to 6 dB higher). What "sticks out" means is the threshold:
//   by hand - the level of the band itself (0 dB = a full scale sine at the band frequency), or
//   auto    - the band's share of the whole signal against its own usual share over the last seconds. That needs no
//             setting, does not care how loud the track is, and leaves a steady sound alone.
// The detector listens to the EQ's input, so the bands do not fight each other. Still zero latency.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>
#ifndef M_PI   // MSVC only has it with _USE_MATH_DEFINES
 #define M_PI 3.14159265358979323846
#endif

class EqEngine
{
public:
    enum Type { highPass, lowShelf, bell, highShelf, lowPass };
    static constexpr int numBands = 8;
    static constexpr int maxSections = 4;                       // 48 dB/oct = four second order sections
    static constexpr int numSlopes = 6;
    static constexpr int slopeDb[numSlopes] = { 6, 12, 18, 24, 36, 48 };

    static Type typeOf (int band) { return band == 0 ? highPass : band == 1 ? lowShelf : band == 6 ? highShelf : band == 7 ? lowPass : bell; }

    static bool hasDynamics (int band) { return band > 0 && band < numBands - 1; }

    struct BandParams { bool on = false; double freq = 1000.0, gainDb = 0.0, q = 0.71; int slope = 1; double dynDb = 0.0, thrDb = -30.0; bool autoThr = true; };

    // how the dynamic bands move (fixed on purpose: one knob for how much, one for when)
    static constexpr double maxTotalDb   = 30.0;     // gain + dynamic never leaves this
    static constexpr double dynAttackSec = 0.008, dynReleaseSec = 0.140;
    static constexpr double dynKneeDb    = 4.0;      // soft start around the threshold
    static constexpr double dynSpanDb    = 10.0;     // by hand: this far over the threshold the full amount is reached
    // auto: full amount 6 dB over "1.5 dB above the usual share". The usual share follows a drop within 2 s and a rise only
    // within 5 s, so the moments that stick out do not pull it up with them. Calibrated on voice-like test signals
    // (syllables with a +9 dB edge around 3 kHz: about two thirds of the amount; ordinary syllables: about a sixth).
    static constexpr double autoSpanDb   = 6.0, autoMarginDb = 1.5, autoRefUpSec = 5.0, autoRefDownSec = 2.0, autoListenSec = 0.2;
    static constexpr double gateDb       = -70.0, gateBelowLoudDb = 24.0;

    //==============================================================================
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        /** |H(e^jw)|^2 */
        double mag2 (double w) const
        {
            const double c1 = std::cos (w), c2 = std::cos (2.0 * w), s1 = std::sin (w), s2 = std::sin (2.0 * w);
            const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
            const double dr = 1.0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
            return (nr * nr + ni * ni) / std::max (1.0e-300, dr * dr + di * di);
        }
    };

    static bool isFinite (const Biquad& c) { return std::isfinite (c.b0) && std::isfinite (c.b1) && std::isfinite (c.b2) && std::isfinite (c.a1) && std::isfinite (c.a2); }
    static bool isFinite (const std::array<Biquad, maxSections>& s, int n) { for (int i = 0; i < n; ++i) if (! isFinite (s[(size_t) i])) return false; return true; }

    /** The analog prototype's |H(j f)|^2 for one section. f and f0 in Hz. */
    struct Analog
    {
        // H(s) = (n2 s^2 + n1 s + n0) / (s^2 + d1 s + d0), s normalised to f0
        double n2 = 0, n1 = 0, n0 = 1, d1 = 1.4142, d0 = 1;
        double mag2 (double ratio) const   // ratio = f / f0
        {
            const double w2 = ratio * ratio;
            const double nr = n0 - n2 * w2, ni = n1 * ratio, dr = d0 - w2, di = d1 * ratio;
            return (nr * nr + ni * ni) / std::max (1.0e-300, dr * dr + di * di);
        }
    };

    /** Matched second order section: poles from the analog poles (impulse invariance), zeros matched in magnitude
        at DC, at fMatch and at Nyquist. A prototype with only first order behaviour is handled by firstOrder(). */
    static Biquad matched (const Analog& p, double f0, double sr, double fMatch)
    {
        Biquad c;
        const double w0 = 2.0 * M_PI * f0 / sr;
        // analog poles: s^2 + d1 s + d0 (normalised) -> natural frequency wp = sqrt(d0), damping zeta = d1 / (2 wp)
        const double wp = std::sqrt (std::max (1.0e-12, p.d0)) * w0, zeta = p.d1 / (2.0 * std::sqrt (std::max (1.0e-12, p.d0)));
        if (zeta <= 1.0) { c.a1 = -2.0 * std::exp (-zeta * wp) * std::cos (std::sqrt (std::max (0.0, 1.0 - zeta * zeta)) * wp); }
        else             { c.a1 = -2.0 * std::exp (-zeta * wp) * std::cosh (std::sqrt (std::max (0.0, zeta * zeta - 1.0)) * wp); }
        c.a2 = std::exp (-2.0 * zeta * wp);

        const double A0 = (1.0 + c.a1 + c.a2) * (1.0 + c.a1 + c.a2), A1 = (1.0 - c.a1 + c.a2) * (1.0 - c.a1 + c.a2), A2 = -4.0 * c.a2;
        auto phis = [] (double w, double& p0, double& p1, double& p2) { const double s = std::sin (w * 0.5); p1 = s * s; p0 = 1.0 - p1; p2 = 4.0 * p0 * p1; };

        const double h0 = p.mag2 (0.0), hN = p.mag2 ((sr * 0.5) / f0);
        const double B0 = A0 * h0, B1 = A1 * hN;
        const double wm = 2.0 * M_PI * fMatch / sr; double q0, q1, q2; phis (wm, q0, q1, q2);
        const double hm = p.mag2 (fMatch / f0);
        double B2 = (hm * (A0 * q0 + A1 * q1 + A2 * q2) - B0 * q0 - B1 * q1) / std::max (1.0e-300, q2);

        const double W0 = std::sqrt (std::max (0.0, B0)), W1 = std::sqrt (std::max (0.0, B1));
        const double S = 0.5 * (W0 + W1);
        // Keep the roots real. The max() under the root is not decoration: processors that multiply and add in one
        // step (every Apple Silicon Mac) get a hair below zero here when B2 sits on its limit, and the root of that
        // is "not a number" - which then runs through the whole mixer. Found on a Mac in 0.19, never seen on Intel.
        B2 = std::max (B2, -S * S);
        c.b0 = 0.5 * (S + std::sqrt (std::max (0.0, S * S + B2)));
        c.b1 = 0.5 * (W0 - W1);
        c.b2 = c.b0 != 0.0 ? -B2 / (4.0 * c.b0) : 0.0;
        return c;
    }

    /** First order low or high pass, matched at DC and Nyquist. */
    static Biquad firstOrder (bool high, double f0, double sr)
    {
        Biquad c; const double p = std::exp (-2.0 * M_PI * f0 / sr), rN = (sr * 0.5) / f0;
        const double hN = high ? rN / std::sqrt (1.0 + rN * rN) : 1.0 / std::sqrt (1.0 + rN * rN);
        c.a1 = -p; c.a2 = 0.0;
        const double sum = high ? 0.0 : (1.0 - p), diff = (1.0 + p) * hN;   // b0 + b1, b0 - b1
        c.b0 = 0.5 * (sum + diff); c.b1 = 0.5 * (sum - diff); c.b2 = 0.0;
        return c;
    }

    /** The classic bilinear (RBJ cookbook) section – used only where it fits the analog curve better (rare: a shelf or bell
        right up against Nyquist, where the matched design has nothing left to match). */
    static Biquad rbj (Type t, double f0, double A, double q, double sr)
    {
        const double w = 2.0 * M_PI * f0 / sr, cw = std::cos (w), al = std::sin (w) / (2.0 * q), sa = std::sqrt (A);
        double b0, b1, b2, a0, a1, a2;
        if (t == bell)          { b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A; }
        else if (t == lowShelf) { b0 = A * ((A + 1) - (A - 1) * cw + 2 * sa * al); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - 2 * sa * al);
                                  a0 = (A + 1) + (A - 1) * cw + 2 * sa * al; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - 2 * sa * al; }
        else                    { b0 = A * ((A + 1) + (A - 1) * cw + 2 * sa * al); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - 2 * sa * al);
                                  a0 = (A + 1) - (A - 1) * cw + 2 * sa * al; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - 2 * sa * al; }
        Biquad c; c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0; return c;
    }

    /** Matched at the band frequency, matched a little lower, or bilinear: whichever follows the analog curve
        closest over the audible range. Almost always the first; the others only near Nyquist. */
    static constexpr int numVariants = 7;
    static Biquad variantOf (int v, const Analog& p, Type t, double f0, double A, double q, double sr)
    {
        static constexpr double m[6] = { 1.0, 0.75, 0.5, 0.35, 1.4, 2.0 };
        if (v >= 6) return rbj (t, f0, A, q, sr);
        return matched (p, f0, sr, v <= 0 ? f0 : std::min (f0 * m[v], std::min (20000.0, sr * 0.45)));
    }

    /** variant (optional): which of the designs won (for variantOf). */
    static Biquad best (const Analog& p, Type t, double f0, double A, double q, double sr, int* variant = nullptr)
    {
        if (variant != nullptr) *variant = 0;
        const double top = std::min (20000.0, sr * 0.45);
        auto error = [&] (const Biquad& c)
        {
            double e = 0.0;
            for (int i = 0; i < 24; ++i)
            {
                const double hz = 20.0 * std::pow (top / 20.0, i / 23.0);
                e = std::max (e, std::abs (10.0 * std::log10 (c.mag2 (2.0 * M_PI * hz / sr) / p.mag2 (hz / f0))));
            }
            return e;
        };
        Biquad bestC = matched (p, f0, sr, f0); double bestE = error (bestC);
        if (bestE < 0.1) return bestC;
        int v = 0;
        for (double m : { 0.75, 0.5, 0.35, 1.4, 2.0 })
        {
            ++v; const auto c = matched (p, f0, sr, std::min (f0 * m, top)); const double e = error (c);
            if (e < bestE) { bestE = e; bestC = c; if (variant != nullptr) *variant = v; }
        }
        const auto c = rbj (t, f0, A, q, sr); if (error (c) < bestE) { bestC = c; if (variant != nullptr) *variant = 6; }
        return bestC;
    }

    /** Sections of one band (count returned). variant/reuse: a shelf or bell whose gain is moving keeps the kind of design
        that won the last full search (reuse = true) instead of searching again. */
    static int design (Type t, double f0, double gainDb, double q, int slope, double sr, std::array<Biquad, maxSections>& out, int* variant = nullptr, bool reuse = false)
    {
        auto pick = [&] (const Analog& p, double A)
        {
            if (reuse && variant != nullptr) { const auto c = variantOf (std::clamp (*variant, 0, numVariants - 1), p, t, f0, A, q, sr); if (isFinite (c)) return c; }
            return best (p, t, f0, A, q, sr, variant);
        };
        f0 = std::clamp (f0, 10.0, sr * 0.49);
        q = std::clamp (q, 0.1, 40.0);
        const double G = std::pow (10.0, gainDb / 20.0), A = std::sqrt (G);    // A: amplitude per RBJ (peak gain = A^2 = G)

        switch (t)
        {
            case bell:
            {
                Analog p; p.n2 = 1; p.n1 = A / q; p.n0 = 1; p.d1 = 1.0 / (A * q); p.d0 = 1;
                out[0] = pick (p, A); return 1;
            }
            case lowShelf:
            {
                // RBJ analog low shelf: H(s) = A (s^2 + sqrt(A)/Q s + A) / (A s^2 + sqrt(A)/Q s + 1), normalised so the s^2 term below is 1
                const double sa = std::sqrt (A);
                Analog p; p.n2 = 1.0; p.n1 = sa / q; p.n0 = A; p.d1 = sa / (q * A); p.d0 = 1.0 / A;
                out[0] = pick (p, A); return 1;
            }
            case highShelf:
            {
                // H(s) = A (A s^2 + sqrt(A)/Q s + 1) / (s^2 + sqrt(A)/Q s + A)
                const double sa = std::sqrt (A);
                Analog p; p.n2 = A * A; p.n1 = A * sa / q; p.n0 = A; p.d1 = sa / q; p.d0 = A;
                out[0] = pick (p, A); return 1;
            }
            case highPass:
            case lowPass:
            {
                const bool high = t == highPass;
                const int order = slopeDb[std::clamp (slope, 0, numSlopes - 1)] / 6;
                int n = 0;
                if (order % 2 == 1) out[(size_t) n++] = firstOrder (high, f0, sr);
                const int pairs = order / 2;
                for (int k = 1; k <= pairs; ++k)
                {
                    // Butterworth pole pairs; with 12 dB/oct the Q knob sets the resonance
                    double sq = 1.0 / (2.0 * std::cos ((2.0 * k - 1.0) * M_PI / (2.0 * (order % 2 == 1 ? order : order))));
                    if (order % 2 == 1) sq = 1.0 / (2.0 * std::cos (k * M_PI / order));
                    if (order == 2) sq = q;
                    Analog p; p.d1 = 1.0 / sq; p.d0 = 1.0;
                    if (high) { p.n2 = 1; p.n1 = 0; p.n0 = 0; } else { p.n2 = 0; p.n1 = 0; p.n0 = 1; }
                    out[(size_t) n++] = matched (p, f0, sr, f0);
                }
                return n;
            }
        }
        return 0;
    }

    /** dB of one band at hz (digital, exactly what you hear). */
    static double bandDb (int band, const BandParams& b, double sr, double hz)
    {
        if (! b.on) return 0.0;
        std::array<Biquad, maxSections> s; const int n = design (typeOf (band), b.freq, b.gainDb, b.q, b.slope, sr, s);
        const double w = 2.0 * M_PI * std::min (hz, sr * 0.4999) / sr; double m = 1.0;
        for (int i = 0; i < n; ++i) m *= s[(size_t) i].mag2 (w);
        return 10.0 * std::log10 (std::max (1.0e-30, m));
    }

    /** One band's curve for drawing: designed once, asked as often as you like. extraGainDb: where a dynamic band is right now. */
    struct Curve
    {
        std::array<Biquad, maxSections> s {}; int n = 0; double sr = 48000.0;
        double db (double hz) const
        {
            if (n == 0) return 0.0;
            const double w = 2.0 * M_PI * std::min (hz, sr * 0.4999) / sr; double m = 1.0;
            for (int i = 0; i < n; ++i) m *= s[(size_t) i].mag2 (w);
            return 10.0 * std::log10 (std::max (1.0e-30, m));
        }
    };
    static Curve curveOf (int band, const BandParams& b, double sr, double extraGainDb = 0.0)
    {
        Curve c; c.sr = sr; if (! b.on) return c;
        const double g = hasDynamics (band) ? std::clamp (b.gainDb + extraGainDb, -maxTotalDb, maxTotalDb) : b.gainDb;
        c.n = design (typeOf (band), b.freq, g, b.q, b.slope, sr, c.s); if (! isFinite (c.s, c.n)) c.n = 0;
        return c;
    }

    /** The filter the detector of a dynamic band listens through: a band pass for a bell, the low or high part for a shelf. */
    static Biquad detector (Type t, double f0, double q, double sr)
    {
        const double w = 2.0 * M_PI * std::clamp (f0, 10.0, sr * 0.45) / sr, cw = std::cos (w), sw = std::sin (w);
        Biquad c; double b0, b1, b2, al;
        if (t == lowShelf)       { al = sw / (2.0 * 0.7071); b0 = (1.0 - cw) * 0.5; b1 = 1.0 - cw; b2 = b0; }
        else if (t == highShelf) { al = sw / (2.0 * 0.7071); b0 = (1.0 + cw) * 0.5; b1 = -(1.0 + cw); b2 = b0; }
        else                     { al = sw / (2.0 * std::clamp (q, 0.5, 6.0)); b0 = al; b1 = 0.0; b2 = -al; }
        const double a0 = 1.0 + al; c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = -2.0 * cw / a0; c.a2 = (1.0 - al) / a0; return c;
    }

    //==============================================================================
    void prepare (double sampleRate, int maxChannels)
    {
        sr = sampleRate; channels = std::max (1, maxChannels);
        for (auto& b : state) b.z.assign ((size_t) channels * maxSections * 2, 0.0);
        smoothCoef = 1.0 - std::exp (-1.0 / (0.020 * sr / (double) chunk));   // about 20 ms per step of 32 samples
        snap();
    }

    void setBand (int i, bool on, double freq, double gainDb, double q, int slope)
    {
        if (i < 0 || i >= numBands) return;
        if (! (std::isfinite (freq) && std::isfinite (gainDb) && std::isfinite (q))) return;      // a broken value from outside changes nothing
        auto& t = target[(size_t) i]; t.on = on; t.freq = freq; t.gainDb = gainDb; t.q = q; t.slope = slope;
    }
    /** dynDb: how far the band moves while it sticks out (0 = a plain band). thrDb: level of the band from which it moves; autoThr: no level to set. */
    void setDynamics (int i, double dynDb, double thrDb, bool autoThr)
    {
        if (! hasDynamics (i) || ! (std::isfinite (dynDb) && std::isfinite (thrDb))) return;
        auto& t = target[(size_t) i]; t.dynDb = std::clamp (dynDb, -24.0, 24.0); t.thrDb = std::clamp (thrDb, -90.0, 6.0); t.autoThr = autoThr;
    }
    /** For the display (any thread): where a dynamic band is right now, relative to its own gain. */
    float getDynamicDb (int i) const { return i >= 0 && i < numBands ? uiDyn[(size_t) i].load (std::memory_order_relaxed) : 0.0f; }
    /** For the display: the level the detector of band i sees (0 dB = full scale sine in the band), -120 when it is not listening. */
    float getDetectorDb (int i) const { return i >= 0 && i < numBands ? uiLevel[(size_t) i].load (std::memory_order_relaxed) : -120.0f; }

    void setOutput (double db) { if (std::isfinite (db)) outTarget = std::pow (10.0, std::clamp (db, -120.0, 48.0) / 20.0); }

    /** Jump straight to the targets (after loading a preset or at start). */
    void snap()
    {
        for (int i = 0; i < numBands; ++i)
        {
            auto& s = state[(size_t) i]; const auto& t = target[(size_t) i];
            s.logF = std::log (t.freq); s.gain = t.gainDb; s.logQ = std::log (t.q); s.mix = t.on ? 1.0 : 0.0; s.slope = t.slope; s.dirty = true;
            s.dyn = {}; uiDyn[(size_t) i].store (0.0f); uiLevel[(size_t) i].store (-120.0f);
        }
        outGain = outTarget; wide = {};
    }
    void reset()
    {
        for (auto& b : state) { std::fill (b.z.begin(), b.z.end(), 0.0); b.dyn = {}; b.dirty = true; }
        wide = {};
    }

    void process (float* const* io, int numCh, int numSamples)
    {
        numCh = std::min (numCh, channels);
        for (int start = 0; start < numSamples; start += chunk)
        {
            const int n = std::min (chunk, numSamples - start);
            detect (io, numCh, start, n);
            step();
            const double g0 = outGain; outGain += (outTarget - outGain) * smoothCoef; const double g1 = outGain;

            for (int i = 0; i < numBands; ++i)
            {
                auto& s = state[(size_t) i];
                if (s.mix <= 0.0 && s.mixPrev <= 0.0) continue;
                // a filter that changed in this step glides there sample by sample (no stair steps every 32 samples -
                // that matters now that a dynamic band moves all the time). Between two stable filters every step is stable.
                std::array<Biquad, maxSections> inc {};
                if (s.ramp)
                    for (int sec = 0; sec < s.n; ++sec)
                    {
                        const auto& a = s.cPrev[(size_t) sec]; const auto& b = s.c[(size_t) sec]; auto& d = inc[(size_t) sec]; const double r = 1.0 / (double) n;
                        d.b0 = (b.b0 - a.b0) * r; d.b1 = (b.b1 - a.b1) * r; d.b2 = (b.b2 - a.b2) * r; d.a1 = (b.a1 - a.a1) * r; d.a2 = (b.a2 - a.a2) * r;
                    }
                for (int c = 0; c < numCh; ++c)
                {
                    float* x = io[c] + start; double* z = s.z.data() + (size_t) c * maxSections * 2;
                    if (s.ramp)
                    {
                        auto run = s.cPrev;
                        for (int k = 0; k < n; ++k)
                        {
                            const double in = x[k]; double y = in;
                            for (int sec = 0; sec < s.n; ++sec)
                            {
                                auto& q = run[(size_t) sec]; const auto& d = inc[(size_t) sec]; double* zz = z + sec * 2;
                                q.b0 += d.b0; q.b1 += d.b1; q.b2 += d.b2; q.a1 += d.a1; q.a2 += d.a2;
                                const double out = q.b0 * y + zz[0];
                                zz[0] = q.b1 * y - q.a1 * out + zz[1];
                                zz[1] = q.b2 * y - q.a2 * out;
                                y = out;
                            }
                            const double m = s.mixPrev + (s.mix - s.mixPrev) * (double) (k + 1) / (double) n;
                            x[k] = (float) (in + m * (y - in));
                        }
                        continue;
                    }
                    for (int k = 0; k < n; ++k)
                    {
                        const double in = x[k]; double y = in;
                        for (int sec = 0; sec < s.n; ++sec)
                        {
                            const auto& q = s.c[(size_t) sec]; double* zz = z + sec * 2;
                            const double out = q.b0 * y + zz[0];                 // transposed direct form II
                            zz[0] = q.b1 * y - q.a1 * out + zz[1];
                            zz[1] = q.b2 * y - q.a2 * out;
                            y = out;
                        }
                        const double m = s.mixPrev + (s.mix - s.mixPrev) * (double) (k + 1) / (double) n;
                        x[k] = (float) (in + m * (y - in));
                    }
                }
                if (s.mix <= 0.0) std::fill (s.z.begin(), s.z.end(), 0.0);     // fully off: start clean next time
            }

            for (int c = 0; c < numCh; ++c)
            {
                float* x = io[c] + start;
                for (int k = 0; k < n; ++k) x[k] = (float) (x[k] * (g0 + (g1 - g0) * (double) (k + 1) / (double) n));
            }
        }
        // keep denormals away from the filter states - and never keep something that is not a number: one such value
        // (from here or from a plugin in front) would otherwise sit in the filter for good and silence the track
        bool broken = false;
        for (auto& b : state) for (auto& v : b.z) { if (! std::isfinite (v)) { v = 0.0; broken = true; } else if (std::abs (v) < 1.0e-30) v = 0.0; }
        for (auto& b : state) { auto& d = b.dyn; if (! (std::isfinite (d.z1) && std::isfinite (d.z2) && std::isfinite (d.msq) && std::isfinite (d.wmsq) && std::isfinite (d.now) && std::isfinite (d.ref))) d = {}; }
        if (! (std::isfinite (wide.msq) && std::isfinite (wide.loud))) wide = {};
        if (! std::isfinite (outGain)) { outGain = outTarget = 1.0; broken = true; }
        if (broken)
            for (int c = 0; c < numCh; ++c) for (int k = 0; k < numSamples; ++k) if (! std::isfinite (io[c][k])) io[c][k] = 0.0f;
    }

    double getSampleRate() const { return sr; }

private:
    struct State
    {
        double logF = std::log (1000.0), gain = 0, logQ = std::log (0.71), mix = 0, mixPrev = 0; int slope = 1;
        std::array<Biquad, maxSections> c {}, cPrev {}; int n = 0; bool dirty = true, ramp = false;
        std::vector<double> z;
        struct Dyn
        {
            Biquad det; bool detValid = false; double detLogF = 0, detLogQ = 0;
            double z1 = 0, z2 = 0, msq = 0, wmsq = 0;   // detector filter, the mean square behind it, and the whole signal measured the same way
            double ref = 0, refAge = 0; bool refValid = false;   // auto: the band's usual share of the whole signal (dB), and for how long it has been listening
            double now = 0;                          // where the band is right now, dB relative to its gain
            double designedFor = 0, fullSearchAt = 1.0e9; int variant = 0;
        } dyn;
    };
    struct Wide { double msq = 0, loud = 0; } wide;      // the whole signal: mean square, and how loud it has been lately
    std::array<std::atomic<float>, numBands> uiDyn {}, uiLevel {};
    static constexpr int chunk = 32;
    double sr = 48000.0, smoothCoef = 0.2, outGain = 1.0, outTarget = 1.0; int channels = 2;
    std::array<BandParams, numBands> target {};
    std::array<State, numBands> state {};

    /** Listens to the input of this step (before any band has touched it) and moves the dynamic bands. */
    void detect (float* const* io, int numCh, int start, int n)
    {
        if (numCh <= 0 || n <= 0) return;
        bool any = false;
        for (int i = 1; i < numBands - 1; ++i)
        {
            auto& d = state[(size_t) i].dyn; const auto& t = target[(size_t) i];
            if (t.on && std::abs (t.dynDb) > 0.05) { any = true; continue; }
            // not dynamic (any more): let go softly, forget what was heard
            if (d.now != 0.0) { d.now *= std::exp (-(double) n / (dynReleaseSec * sr)); if (std::abs (d.now) < 0.01) d.now = 0.0; }
            d.z1 = d.z2 = d.msq = d.wmsq = 0.0; d.refValid = false; d.refAge = 0.0;
            uiDyn[(size_t) i].store ((float) d.now, std::memory_order_relaxed); uiLevel[(size_t) i].store (-120.0f, std::memory_order_relaxed);
        }
        if (! any) { wide = {}; return; }

        const double inv = 1.0 / (double) numCh, dt = (double) n / sr;
        // the whole signal
        {
            const double a = 1.0 - std::exp (-1.0 / (0.008 * sr)); double m = wide.msq;
            for (int k = 0; k < n; ++k) { double x = 0.0; for (int c = 0; c < numCh; ++c) x += io[c][start + k]; x *= inv; m += (x * x - m) * a; }
            wide.msq = m; wide.loud += (m - wide.loud) * (1.0 - std::exp (-dt / (m > wide.loud ? 0.2 : 3.0)));
        }
        const double wideDb = 10.0 * std::log10 (std::max (1.0e-12, 2.0 * wide.msq)), loudDb = 10.0 * std::log10 (std::max (1.0e-12, 2.0 * wide.loud));
        const bool open = wideDb > gateDb && wideDb > loudDb - gateBelowLoudDb;      // something is playing, and it is not just the tail of it

        for (int i = 1; i < numBands - 1; ++i)
        {
            auto& s = state[(size_t) i]; auto& d = s.dyn; const auto& t = target[(size_t) i];
            if (! (t.on && std::abs (t.dynDb) > 0.05)) continue;
            if (! d.detValid || std::abs (s.logF - d.detLogF) > 1.0e-4 || std::abs (s.logQ - d.detLogQ) > 1.0e-4)
            { d.det = detector (typeOf (i), std::exp (s.logF), std::exp (s.logQ), sr); d.detLogF = s.logF; d.detLogQ = s.logQ; d.detValid = true; }

            const double f = std::exp (s.logF), a = 1.0 - std::exp (-1.0 / (std::clamp (2.0 / f, 0.004, 0.030) * sr));
            double z1 = d.z1, z2 = d.z2, m = d.msq, wm = d.wmsq; const auto q = d.det;
            for (int k = 0; k < n; ++k)
            {
                double x = 0.0; for (int c = 0; c < numCh; ++c) x += io[c][start + k]; x *= inv;
                const double y = q.b0 * x + z1; z1 = q.b1 * x - q.a1 * y + z2; z2 = q.b2 * x - q.a2 * y;
                m += (y * y - m) * a; wm += (x * x - wm) * a;       // band and whole signal measured with the same slowness, so their ratio is fair
            }
            d.z1 = z1; d.z2 = z2; d.msq = m; d.wmsq = wm;
            const double level = 10.0 * std::log10 (std::max (1.0e-12, 2.0 * m));

            double over = -100.0, span = dynSpanDb;
            if (t.autoThr)
            {
                span = autoSpanDb;
                if (open)
                {
                    // the usual share: at first a plain average of everything heard so far (it learns within a moment),
                    // later the last few seconds. Nothing moves until it has listened for a fifth of a second.
                    const double share = level - 10.0 * std::log10 (std::max (1.0e-12, 2.0 * wm));
                    d.refAge += dt;
                    if (! d.refValid) { d.ref = share; d.refValid = true; } else d.ref += (share - d.ref) * (1.0 - std::exp (-dt / std::clamp (d.refAge, 0.02, share > d.ref ? autoRefUpSec : autoRefDownSec)));
                    if (d.refAge > autoListenSec) over = share - (d.ref + autoMarginDb);
                }
            }
            else over = level - t.thrDb;

            // soft knee, then: full amount at "span" dB over
            const double h = dynKneeDb * 0.5;
            const double eff = over <= -h ? 0.0 : over >= h ? over : (over + h) * (over + h) / (2.0 * dynKneeDb);
            const double want = t.dynDb * std::clamp (eff / span, 0.0, 1.0);
            d.now += (want - d.now) * (1.0 - std::exp (-dt / (std::abs (want) > std::abs (d.now) ? dynAttackSec : dynReleaseSec)));
            if (want == 0.0 && std::abs (d.now) < 0.005) d.now = 0.0;
            uiDyn[(size_t) i].store ((float) d.now, std::memory_order_relaxed); uiLevel[(size_t) i].store ((float) level, std::memory_order_relaxed);
        }
    }

    void step()
    {
        for (int i = 0; i < numBands; ++i)
        {
            auto& s = state[(size_t) i]; const auto& t = target[(size_t) i];
            const double lf = std::log (std::clamp (t.freq, 10.0, sr * 0.49)), lq = std::log (std::clamp (t.q, 0.1, 40.0));
            const double dF = lf - s.logF, dG = t.gainDb - s.gain, dQ = lq - s.logQ;
            const bool moved = std::abs (dF) > 1.0e-5 || std::abs (dG) > 1.0e-4 || std::abs (dQ) > 1.0e-5 || s.slope != t.slope || s.dirty;
            const bool dynMoved = hasDynamics (i) && std::abs (s.dyn.now - s.dyn.designedFor) > 0.01;
            s.ramp = false;
            if (moved || dynMoved)
            {
                bool glide = ! s.dirty && s.n > 0;
                if (moved)
                {
                    s.logF += std::abs (dF) < 1.0e-4 ? dF : dF * smoothCoef;
                    s.gain += std::abs (dG) < 1.0e-3 ? dG : dG * smoothCoef;
                    s.logQ += std::abs (dQ) < 1.0e-4 ? dQ : dQ * smoothCoef;
                    if (s.slope != t.slope) { s.slope = t.slope; std::fill (s.z.begin(), s.z.end(), 0.0); glide = false; }
                }
                const double eff = hasDynamics (i) ? std::clamp (s.gain + s.dyn.now, -maxTotalDb, maxTotalDb) : s.gain;
                // a gain that only breathes keeps the kind of design that won the last full search; a full search again
                // when something else moved or the gain has gone a dB from where the search was made
                const bool reuse = ! moved && std::abs (eff - s.dyn.fullSearchAt) < 1.0;
                // second line of defence: a design that is not a finite number never reaches the sound - the band keeps
                // the filter it had (or stays out of the way if it never had one)
                std::array<Biquad, maxSections> fresh {}; const int n = design (typeOf (i), std::exp (s.logF), eff, std::exp (s.logQ), s.slope, sr, fresh, &s.dyn.variant, reuse);
                if (! reuse) s.dyn.fullSearchAt = eff;
                if (isFinite (fresh, n)) { if (glide && n == s.n) { s.cPrev = s.c; s.ramp = true; } s.c = fresh; s.n = n; }
                else if (! isFinite (s.c, s.n)) { s.c = {}; s.n = 0; }
                s.dyn.designedFor = s.dyn.now;
                s.dirty = false;
            }
            s.mixPrev = s.mix;
            const double mt = t.on ? 1.0 : 0.0;
            s.mix = std::abs (mt - s.mix) < 0.002 ? mt : s.mix + (mt - s.mix) * std::min (1.0, smoothCoef * 2.0);
        }
    }
};
