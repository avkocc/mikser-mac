#pragma once
#include <atomic>
#include <cmath>
#include <algorithm>

// ============================================================================
//  Glut – saturation with a focus                                        v0.2
//
//    Drive   how hard the signal hits the circuit. The level is held roughly constant,
//            so more Drive means more colour, not more volume.
//    Type    Tube        soft, uneven on purpose: mostly 2nd harmonic. Warm, thick.
//            Transistor  even-handed and harder: 3rd and 5th harmonic. Forward, gritty.
//            Tape        the softest knee, and loud highs get squeezed. Round, smooth.
//    Focus   WHERE it saturates. Left = the lows and low mids break up first,
//            right = the presence and air. The tone is tilted before the circuit and
//            tilted back by exactly the same amount after it, so Focus changes which
//            part distorts. The driven part gets denser, so the tone leans that way a little.
//    Mix     parallel blend.    Output  trim.
//
//  Made to be gentle (0.2): the first half of Drive is a glow, not a crunch. Two things keep it smooth:
//    - S sounds and air are held back before the circuit and given back after it, so they are not what distorts
//    - the overtones the circuit adds are rounded off above about 6 kHz; the voice itself keeps its top
//
//  The engine is meant to run oversampled (the plugin runs it at 4x), because bending
//  a wave creates overtones above what the project sample rate can hold.
//  Drive 0 = clean, bit for bit. All TUNE values are constants here.
// ============================================================================
class GlutEngine
{
public:
    enum Type { Tube = 0, Transistor, Tape };
    // TUNE
    static constexpr float maxDriveDb = 20.0f;               // at Drive = 100 %
    static constexpr float driveTaper = 1.6f;                // > 1: the lower half of the knob stays subtle
    static constexpr float airGuardDb = 11.0f, airGuardHz = 3200.0f;   // highs are turned down by this much on the way into the circuit
    static constexpr float smoothHz = 5000.0f;               // added overtones are rounded off above this
    static constexpr float focusDb = 9.0f;                   // tilt at Focus fully left / right
    static constexpr float focusLowHz = 280.0f, focusHighHz = 2800.0f;
    static constexpr float tubeBias = 0.24f;                 // unevenness of the tube curve at full Drive (it grows with Drive)
    static constexpr float referenceLevel = 0.22f;           // about -13 dBFS: the level the loudness matching is done for
    static constexpr float tapeHfHz = 3500.0f;

    void prepare (double processingRate, int channels) { toneSet = 0.0f; toneGain = 1.0f; sr = processingRate; nCh = std::clamp (channels, 1, 2); aPar = 1.0f - std::exp (-1.0f / (0.02f * (float) sr)); update(); reset(); }
    void reset() { for (auto& s : st) s = {}; driveSm = drive; mixSm = mix; outSm = outGain; }
    void setParams (float driveAmount, Type t, float focusAmount, float mixAmount, float outputDb)
    {
        drive = std::clamp (driveAmount, 0.0f, 1.0f); type = t; focus = std::clamp (focusAmount, -1.0f, 1.0f); mix = std::clamp (mixAmount, 0.0f, 1.0f); outGain = std::pow (10.0f, outputDb / 20.0f);
        update();
    }
    /** 0.3 extras. tone -1..+1: tilts the result darker / brighter (up to 6 dB at the ends, turning around 1.2 kHz).
        cleanLowsHz: everything below goes around the circuit untouched, so the bottom stays tight (20 = off). */
    void setExtras (float tone, float cleanLowsHz)
    {
        const float t = std::clamp (tone, -1.0f, 1.0f), hz = std::clamp (cleanLowsHz, 20.0f, 400.0f);
        if (t != toneSet) { toneSet = t; toneShelf.set (sr, 1200.0f, 12.0f * t, true); toneGain = std::pow (10.0f, -6.0f * t / 20.0f); }
        aLow = hz <= 20.5f ? 0.0f : 1.0f - std::exp (-6.2831853f * hz / (float) sr);
    }
    float getOutputPeak() const { return outPeak.load(); }

    /** The bare curve of a type at a given drive (linear in, linear out, not level matched). */
    static float shape (float x, Type t, float driveAmount = 1.0f)
    {
        switch (t)
        {
            case Tube:       { const float b = tubeBias * (0.15f + 0.85f * driveAmount), tb = std::tanh (b); return (std::tanh (x + b) - tb) / (1.0f - tb * tb); }       // offset curve, slope 1 at zero
            case Transistor: { const float a = std::abs (x); return x / std::pow (1.0f + a * a * std::sqrt (a), 0.4f); }      // even-handed, a rounded shoulder (no corner)
            case Tape:
            default:         return x / std::sqrt (1.0f + x * x);                                                             // the most gradual of the three
        }
    }

    /** For the display: what comes out for a level going in, at this Drive, level matched like the engine does it. */
    static float curveAt (float x, Type t, float driveAmount)
    {
        if (driveAmount <= 0.0f) return x;
        const float pre = preGain (driveAmount); double e = 0;
        for (int j = 0; j < 64; ++j) { const float v = referenceLevel * std::sin (6.2831853f * ((float) j + 0.5f) / 64.0f); const float y = shape (v * pre, t, driveAmount) / pre; e += (double) y * y; }
        return shape (x * pre, t, driveAmount) / pre * referenceLevel * 0.70710678f / (float) std::sqrt (e / 64.0 + 1e-20);
    }

    void process (float* const* io, int numCh, int n)
    {
        const int chs = std::min (nCh, numCh); if (chs < 1 || n < 1) return;
        float act = 0.0f, in = 0.0f, outPk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            driveSm += (drive - driveSm) * aPar; mixSm += (mix - mixSm) * aPar; outSm += (outGain - outSm) * aPar;
            const bool clean = drive <= 0.0f && driveSm < 1.0e-4f;
            const float pre = preGain (driveSm), comp = matchGain (driveSm), blend = std::min (1.0f, driveSm * 12.0f);
            for (int c = 0; c < chs; ++c)
            {
                const float dry = io[c][i]; auto& s = st[c]; in = std::max (in, std::abs (dry));
                if (clean) { io[c][i] = dry * outSm; outPk = std::max (outPk, std::abs (io[c][i])); continue; }
                s.low += (dry - s.low) * aLow; const float low = aLow > 0.0f ? s.low : 0.0f;      // the bottom that goes around the circuit
                float x = tiltIn.run (dry - low, s.t1);                                  // focus: tilt before …
                x = guardIn.run (x, s.g1);                                         // S sounds and air step back before the circuit …
                float y = x * pre;
                if (type == Tape) { const float hf = y - s.tapeLp; s.tapeLp += hf * aTape; y = s.tapeLp + hf / (1.0f + 0.5f * driveSm * std::abs (hf)); }   // loud highs get squeezed first
                y = shape (y, type, driveSm) / pre * comp;
                // what the circuit added (everything that is not simply the signal itself) loses its fizz
                const float lin = x * comp, added = y - lin; s.smooth += (added - s.smooth) * aSmooth; y = lin + s.smooth;
                y = guardOut.run (y, s.g2);                                        // … and come back after it
                y = tiltOut.run (y, s.t2);                                         // focus: the exact opposite tilt
                const float dc = y - s.dcX + 0.9997f * s.dcY; s.dcX = y; s.dcY = dc; y = dc;
                if (toneSet != 0.0f) y = toneShelf.run (y, s.tone) * toneGain;         // Tone: only what went through the circuit
                y += low;
                y = dry + (y - dry) * blend;                                       // the first bit of Drive fades the circuit in
                y = (dry + (y - dry) * mixSm) * outSm;
                act = std::max (act, std::abs (y - dry));
                io[c][i] = y; outPk = std::max (outPk, std::abs (y));
            }
        }
        activity.store (act); inPeak.store (in); outPeak.store (outPk);
    }
    float getColourPeak() const { return activity.load(); }
    float getInputPeak() const { return inPeak.load(); }

private:
    struct Shelf   // first-order tilt: gain g below / above a corner; its inverse is the same filter with 1/g
    {
        float b0 = 1, b1 = 0, a1 = 0;
        void set (double sr, float hz, float gainDb, bool high)
        {
            const float A = std::pow (10.0f, gainDb / 20.0f), k = std::tan (3.14159265f * hz / (float) sr);
            if (high) { const float n = 1.0f / (k + 1.0f); b0 = (k + A) * n; b1 = (k - A) * n; a1 = (k - 1.0f) * n; }
            else      { const float n = 1.0f / (k + 1.0f); b0 = (A * k + 1.0f) * n; b1 = (A * k - 1.0f) * n; a1 = (k - 1.0f) * n; }
        }
        void invertOf (const Shelf& o) { b0 = 1.0f / o.b0; b1 = o.a1 / o.b0; a1 = o.b1 / o.b0; }
        float run (float x, float& z) const { const float y = b0 * x + z; z = b1 * x - a1 * y; return y; }
    };
    struct State { float t1 = 0, t2 = 0, g1 = 0, g2 = 0, smooth = 0, tapeLp = 0, dcX = 0, dcY = 0, low = 0, tone = 0; };
    static float preGain (float d) { return std::pow (10.0f, maxDriveDb * std::pow (std::clamp (d, 0.0f, 1.0f), driveTaper) / 20.0f); }

    void update()
    {
        if (focus >= 0.0f) tiltIn.set (sr, focusHighHz, focusDb * focus, true); else tiltIn.set (sr, focusLowHz, focusDb * -focus, false);
        tiltOut.invertOf (tiltIn);
        guardIn.set (sr, airGuardHz, -airGuardDb, true); guardOut.invertOf (guardIn);
        aSmooth = 1.0f - std::exp (-6.2831853f * smoothHz / (float) sr);
        aTape = 1.0f - std::exp (-6.2831853f * tapeHfHz / (float) sr);
        // loudness matching: gain that keeps a sine at the reference level at the same RMS, for 9 drive steps
        for (int k = 0; k <= 8; ++k)
        {
            const float pre = preGain ((float) k / 8.0f); double e = 0;
            for (int j = 0; j < 64; ++j) { const float x = referenceLevel * std::sin (6.2831853f * ((float) j + 0.5f) / 64.0f); const float y = shape (x * pre, type, (float) k / 8.0f) / pre; e += (double) y * y; }
            match[k] = referenceLevel * 0.70710678f / (float) std::sqrt (e / 64.0 + 1e-20);
        }
    }
    float matchGain (float d) const { const float p = std::clamp (d, 0.0f, 1.0f) * 8.0f; const int k = std::min (7, (int) p); return match[k] + (match[k + 1] - match[k]) * (p - (float) k); }

    double sr = 192000.0; int nCh = 2;
    float drive = 0.3f, focus = 0.0f, mix = 1.0f, outGain = 1.0f; Type type = Tube;
    float driveSm = 0.3f, mixSm = 1.0f, outSm = 1.0f, aPar = 0.001f, aTape = 0.1f, aSmooth = 0.2f, match[9] {};
    Shelf tiltIn, tiltOut, guardIn, guardOut; State st[2];
    Shelf toneShelf; float toneSet = 0.0f, toneGain = 1.0f, aLow = 0.0f;
    std::atomic<float> activity { 0.0f }, inPeak { 0.0f }, outPeak { 0.0f };
};
