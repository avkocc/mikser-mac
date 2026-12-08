#pragma once
#include <atomic>
#include <cmath>
#include <vector>
#include <algorithm>

// ============================================================================
//  Ton – pitch correction in real time                                   v0.3
//
//    Key + Scale   the notes that are allowed
//    Speed         how fast the voice is pulled onto the note. 0 ms = hard, the well-known effect.
//                  20-60 ms = tight but still a voice. 150 ms and up = only long notes get helped.
//    Amount        how much of the correction is applied
//
//  0.3, the fine controls (setAdvanced):
//    Transition    how fast it moves when the note CHANGES (Speed is how tightly it holds a note once it is there)
//    Tolerance     cents: how far the voice must lean towards the next note before the target changes
//                  time: how long it must stay there. Higher = short slips and scoops do not flip the note.
//    Vibrato       how much of the singer's own vibrato is kept: the correction then follows the average of the
//                  last moment instead of every wobble, so the centre is right and the wobble stays.
//    Range         the voice type. A narrower search range means fewer wrong octaves.
//    Reference     where A4 sits (440 Hz normally).
//    Notes         instead of key + scale: any set of the 12 notes.
//    Meters        input level, output level.
//
//  How it works:
//    1. Listening: the voice is filtered, thinned out to about 16 kHz and compared with itself
//       shifted in time (McLeod's method). The shift where it matches best is one cycle.
//       Looking at several cycles at once makes the reading accurate to about a cent.
//    2. Deciding: the nearest allowed note, with a little stickiness so it doesn't flip
//       between two notes when the singer sits in the middle.
//    3. Moving: the voice is read back slightly faster or slower. Whenever the read point
//       has drifted by one cycle, it hops exactly one cycle (with a short crossfade),
//       which is inaudible because one cycle looks like the next.
//
//  Breath, S sounds and silence have no pitch: they pass untouched.
//
//  0.2 is about being clean:
//    - the voice is delayed by 20 ms so the correction sits exactly under the moment it was measured for
//      (the host shifts the track back, so in a mix nothing is late). No more guessing ahead.
//    - at the end of a word the correction is HELD, it does not slide back: no pitch droop on word endings
//    - a note only counts once two readings in a row agree, and the target only changes once the new note has stayed
//    - the correction never moves in steps, even at Speed 0 (4 ms glide)
//    - the voice is read with an 8-point interpolator instead of a 4-point one: the top end stays open
//    - hops are a full cycle long, crossfaded over a whole cycle, at the best matching spot
//  Latency: 20 ms (reported to the host). One voice at a time, 70 Hz to 1000 Hz.
//  Corrections are small (under a semitone or two), so the character of the voice stays.
//  All TUNE values are constants here.
// ============================================================================
class TonEngine
{
public:
    enum Scale { Chromatic = 0, Major, Minor, MajorPenta, MinorPenta, numScales };
    // TUNE
    static constexpr float minHz = 70.0f, maxHz = 1000.0f;
    static constexpr float detectRate = 16000.0f;          // listening happens at about this rate
    static constexpr float hopMs = 4.0f;                   // a new reading this often
    static constexpr float longWindowMs = 46.0f;           // when searching; while tracking: 4.5 cycles, but never under 24 ms (steadier readings)
    static constexpr float trackWindowMs = 24.0f;
    static constexpr float clarityOn = 0.80f, clarityOff = 0.62f;   // how periodic the sound must be to count as a note
    static constexpr float gateDb = -56.0f;
    static constexpr float stickiness = 0.18f;             // semitones the voice must pass the midpoint before the note changes ...
    static constexpr float settleMs = 70.0f;               // ... but not while a note is still scooping in: for this long the target follows freely
    static constexpr float baseDelayMs = 18.0f;            // the voice is held back this long, so the correction lines up with its reading
    static constexpr float reportedLatencyMs = 20.0f;
    static constexpr float fadeMs = 12.0f;                 // longest crossfade at a hop (normally one cycle)
    static constexpr float minGlideMs = 4.0f;              // the correction never moves faster than this, so it cannot step
    static constexpr float holdMs = 150.0f;                // after a note ends the correction stays put this long ...
    static constexpr float releaseMs = 250.0f;             // ... then lets go this slowly (in breath or silence, where it cannot be heard)
    static constexpr float targetHoldMs = 12.0f;           // a new note must stay this long before it becomes the target
    static constexpr float maxCorrectionCents = 250.0f;
    static constexpr float vibratoAverageMs = 150.0f;      // "the average of the last moment" for Vibrato keep
    enum Range { Generic = 0, Bass, Baritone, Tenor, Alto, Soprano, numRanges };
    static void rangeHz (Range r, float& lo, float& hi)
    {
        static const float t[numRanges][2] = { { minHz, maxHz }, { 70.0f, 350.0f }, { 85.0f, 440.0f }, { 110.0f, 580.0f }, { 150.0f, 780.0f }, { 200.0f, 1000.0f } };
        lo = t[r][0]; hi = t[r][1];
    }
    static int scaleMask (int key, Scale s) { int m = 0; for (int pc = 0; pc < 12; ++pc) if (inScale (pc, key, s)) m |= 1 << pc; return m; }     // bit n = pitch class n (0 = C)

    static bool inScale (int pitchClass, int key, Scale s)
    {
        static const int masks[numScales] = { 0xFFF, 0xAB5, 0x5AD, 0x295, 0x4A9 };     // bit n = n semitones above the key
        return (masks[s] >> (((pitchClass - key) % 12 + 12) % 12)) & 1;
    }

    void prepare (double sampleRate, int channels)
    {
        sr = sampleRate; nCh = std::clamp (channels, 1, 2);
        size = 1; while (size < (int) (sr * 0.12)) size <<= 1; mask = size - 1;
        for (auto& b : buf) b.assign ((size_t) size, 0.0f);
        dec = std::max (1, (int) std::lround (sr / detectRate)); dRate = (float) sr / (float) dec;
        maxLag = (int) (dRate / minHz) + 2; minLag = std::max (2, (int) (dRate / maxHz));
        nLong = std::max ((int) (longWindowMs * 0.001f * dRate), 2 * maxLag + 8);
        det.assign ((size_t) nLong, 0.0f); frame.assign ((size_t) nLong, 0.0f); nsdf.assign ((size_t) maxLag + 4, 0.0f);
        hop = std::max (1, (int) (hopMs * 0.001f * dRate));
        const float pi = 3.14159265f, k = 1.41421356f;
        const float gl = std::tan (pi * 3400.0f / (float) sr), gh = std::tan (pi * 60.0f / (float) sr);
        lA1 = 1.0f / (1.0f + gl * (gl + k)); lA2 = gl * lA1; lA3 = gl * lA2; hA1 = 1.0f / (1.0f + gh * (gh + k)); hA2 = gh * hA1; hA3 = gh * hA2;
        baseDelay = baseDelayMs * 0.001f * (float) sr; fadeMax = std::max (8, (int) (fadeMs * 0.001f * (float) sr));
        aRel = 1.0f - std::exp (-1.0f / (releaseMs * 0.001f * (float) sr)); aAmt = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));
        aMinGlide = 1.0f - std::exp (-1.0f / (minGlideMs * 0.001f * (float) sr)); holdSamples = (int) (holdMs * 0.001f * (float) sr); targetHoldHops = std::max (1, (int) std::lround (targetHoldMs / hopMs));
        aVib = 1.0f - std::exp (-hopMs / vibratoAverageMs); aMeter = std::exp (-1.0f / (0.25f * (float) sr));
        buildSinc(); applyAdvanced();
        reset();
    }
    int getLatencySamples() const { return (int) std::lround (reportedLatencyMs * 0.001 * sr); }

    void reset()
    {
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
        std::fill (det.begin(), det.end(), 0.0f);
        w = 0; detW = 0; decCount = 0; hopCount = 0; l1 = l2 = l3 = l4 = h1 = h2 = 0.0f;
        voiced = false; period = 0.005f * (float) sr; periodDet = 0.0f; hist[0] = hist[1] = hist[2] = 0.0f; histN = 0; target = -1; unvoicedHops = 99;
        sinceVoiced = 0; pendingTarget = -1; pendingHops = 0; onsetNote = -1000.0f; octaveFixes = 0; noteHops = 0;
        shift = 0.0f; want = 0.0f; slowNote = -1.0f; transLeft = 0; meterIn = meterOut = 0.0f; delay = getLatencySamples(); delayOld = delay; fade = 0; fadeLen = 1; amountSm = amount;
        uiNote.store (-1.0f); uiTarget.store (-1.0f); uiShift.store (0.0f);
    }

    void setParams (int keyIn, Scale scaleIn, float speedMs, float amountIn)
    {
        key = ((keyIn % 12) + 12) % 12; scale = scaleIn; amount = std::clamp (amountIn, 0.0f, 1.0f);
        aSpeed = std::min (aMinGlide, speedMs <= 0.05f ? 1.0f : 1.0f - std::exp (-1.0f / (speedMs * 0.001f * (float) sr)));
        if (! advancedSet) aTrans = aSpeed;                                    // without the fine controls a note change moves at Speed, as before
        noteMask = customMask != 0 ? customMask : scaleMask (key, scale);
    }
    /** The fine controls. customNotes: 12 bits (bit 0 = C), 0 = use key + scale. */
    void setAdvanced (float transitionMs, float toleranceCents, float toleranceMs, float vibratoKeep, Range range, float referenceHz, int customNotes)
    {
        advancedSet = true; transMs = std::max (0.0f, transitionMs); tolSemis = std::clamp (toleranceCents, 0.0f, 50.0f) * 0.01f; tolMs = std::clamp (toleranceMs, 0.0f, 400.0f);
        vibKeep = std::clamp (vibratoKeep, 0.0f, 1.0f); voiceRange = range; refHz = std::clamp (referenceHz, 400.0f, 480.0f); customMask = customNotes & 0xFFF;
        noteMask = customMask != 0 ? customMask : scaleMask (key, scale);
        applyAdvanced();
    }
    float getInputPeak() const { return uiIn.load(); }
    float getOutputPeak() const { return uiOut.load(); }

    void process (float* const* io, int numCh, int n)
    {
        const int chs = std::min (nCh, numCh); if (chs < 1 || n < 1 || size < 64) return;
        for (int i = 0; i < n; ++i)
        {
            const float inL = io[0][i], inR = chs > 1 ? io[1][i] : inL;
            buf[0][(size_t) w] = inL; buf[1][(size_t) w] = inR;
            meterIn = std::max (std::abs (inL), meterIn * aMeter);

            // ---- listening path ---------------------------------------------------
            const float m = 0.5f * (inL + inR);
            float v3 = m - h2, v1 = hA1 * h1 + hA2 * v3, v2 = h2 + hA2 * h1 + hA3 * v3; h1 = 2.0f * v1 - h1; h2 = 2.0f * v2 - h2; float x = m - 1.41421356f * v1 - v2;   // no rumble
            v3 = x - l2; v1 = lA1 * l1 + lA2 * v3; v2 = l2 + lA2 * l1 + lA3 * v3; l1 = 2.0f * v1 - l1; l2 = 2.0f * v2 - l2; x = v2;
            v3 = x - l4; v1 = lA1 * l3 + lA2 * v3; v2 = l4 + lA2 * l3 + lA3 * v3; l3 = 2.0f * v1 - l3; l4 = 2.0f * v2 - l4; x = v2;                                    // nothing above 3.4 kHz
            if (++decCount >= dec) { decCount = 0; det[(size_t) detW] = x; if (++detW >= nLong) detW = 0; if (++hopCount >= hop) { hopCount = 0; analyse(); } }

            // ---- how far to move: glide towards what is wanted ---------------------
            amountSm += (amount - amountSm) * aAmt;
            const float goal = want * amountSm;
            if (voiced) { shift += (goal - shift) * (transLeft > 0 ? aTrans : aSpeed); if (transLeft > 0) --transLeft; sinceVoiced = 0; }
            else if (++sinceVoiced > holdSamples) shift += (0.0f - shift) * aRel;       // word over: hold, then let go where nobody hears it
            const float rate = std::pow (2.0f, shift / 1200.0f);

            // ---- moving: read faster / slower, hop one cycle when drifted ------------
            delay += 1.0f - rate;
            if (fade <= 0)
            {
                if (delay < baseDelay) startHop (+1); else if (delay > baseDelay + period + 1.0f) startHop (-1);
            }
            float outL, outR;
            if (fade > 0)
            {
                delayOld += 1.0f - rate;
                const float t = 1.0f - (float) fade / (float) fadeLen, gN = t * t * (3.0f - 2.0f * t);
                outL = read (0, delay) * gN + read (0, std::max (1.0f, delayOld)) * (1.0f - gN);
                outR = chs > 1 ? read (1, delay) * gN + read (1, std::max (1.0f, delayOld)) * (1.0f - gN) : outL;
                --fade;
            }
            else { outL = read (0, delay); outR = chs > 1 ? read (1, delay) : outL; }
            w = (w + 1) & mask;
            io[0][i] = outL; if (chs > 1) io[1][i] = outR;
            meterOut = std::max (std::abs (outL), meterOut * aMeter);
        }
        uiShift.store (shift); uiIn.store (meterIn); uiOut.store (meterOut);
    }

    // ---- UI (any thread) ---------------------------------------------------
    /** The note being sung as a MIDI number with fraction (69 = A4), or -1 when there is no note. */
    float getSungNote() const { return uiNote.load(); }
    /** The note it is being pulled to (MIDI number), or -1. */
    float getTargetNote() const { return uiTarget.load(); }
    float getShiftCents() const { return uiShift.load(); }

private:
    // 8-point windowed-sinc read: flat to the top of the band, unlike a 4-point curve
    static constexpr int sincTaps = 8, sincPhases = 128;
    void buildSinc()
    {
        for (int p = 0; p <= sincPhases; ++p)
        {
            const double frac = (double) p / sincPhases; double sum = 0.0;
            for (int t = 0; t < sincTaps; ++t)
            {
                const double x = (double) (t - sincTaps / 2 + 1) - frac, wpos = (x + sincTaps / 2) / sincTaps;      // window position 0..1
                const double win = 0.42 - 0.5 * std::cos (6.283185307179586 * wpos) + 0.08 * std::cos (12.566370614359172 * wpos);
                const double v = (std::abs (x) < 1.0e-9 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x)) * std::max (0.0, win);
                sinc[p][t] = (float) v; sum += v;
            }
            for (int t = 0; t < sincTaps; ++t) sinc[p][t] = (float) (sinc[p][t] / sum);
        }
    }
    float read (int c, float d) const
    {
        float pos = (float) w - d; if (pos < 0.0f) pos += (float) size;
        const int i1 = (int) pos; const float ph = (pos - (float) i1) * (float) sincPhases; const int p0 = (int) ph; const float pf = ph - (float) p0;
        const float* a = sinc[p0]; const float* b2 = sinc[p0 + 1]; const auto& b = buf[c]; float y = 0.0f;
        for (int t = 0; t < sincTaps; ++t) y += b[(size_t) ((i1 + t - sincTaps / 2 + 1) & mask)] * (a[t] + (b2[t] - a[t]) * pf);
        return y;
    }

    /** Hop one cycle back (+1) or forward (-1); nudge by a few samples to where the wave matches best. */
    void startHop (int dir)
    {
        const float jump = period * (float) dir;
        const int cmp = std::clamp ((int) (period * 1.5f), 64, 640), hereI = (int) delay, span = std::max (3, (int) (period * 0.10f));
        float best = -2.0f; int bestOff = 0;
        for (int off = -span; off <= span; ++off)
        {
            const int cand = (int) (delay + jump) + off;
            if (cand < sincTaps || cand + cmp >= size - 8) continue;
            float ab = 0.0f, aa = 1.0e-12f, bb = 1.0e-12f;
            for (int j = 0; j < cmp; ++j) { const float a = buf[0][(size_t) ((w - hereI - j) & mask)], b = buf[0][(size_t) ((w - cand - j) & mask)]; ab += a * b; aa += a * a; bb += b * b; }
            const float c = ab / std::sqrt (aa * bb) - 0.02f * std::abs ((float) off) / (float) span;      // when two spots match equally well, prefer the one closest to exactly one cycle
            if (c > best) { best = c; bestOff = off; }
        }
        delayOld = delay; delay = (float) ((int) (delay + jump) + bestOff) + (delay - std::floor (delay));
        if (delay < (float) sincTaps) delay = delayOld + std::abs (jump);
        fadeLen = std::clamp ((int) period, 16, fadeMax); fade = fadeLen;
    }

    /** A new pitch reading from the last few cycles. */
    void analyse()
    {
        // window: long while searching, 3.5 cycles while tracking (less lag behind the voice)
        int N = nLong, lagTop = maxLagR;
        if (voiced && periodDet > 0.0f) { N = std::clamp ((int) (periodDet * 4.5f) + 4, (int) (trackWindowMs * 0.001f * dRate), nLong); lagTop = std::min (maxLagR, (int) (periodDet * 2.3f) + 3); if (lagTop * 2 > N) N = std::min (nLong, lagTop * 2 + 2); }
        for (int j = 0; j < N; ++j) { int idx = detW - N + j; if (idx < 0) idx += nLong; frame[(size_t) j] = det[(size_t) idx]; }
        double energy = 0.0; for (int j = 0; j < N; ++j) energy += (double) frame[(size_t) j] * frame[(size_t) j];
        const float levelDb = 10.0f * std::log10 ((float) (energy / N) + 1.0e-12f);

        bool found = false; float tau = 0.0f, clarity = 0.0f;
        if (levelDb > gateDb)
        {
            double mSum = 2.0 * energy; nsdf[0] = 1.0f;
            for (int t = 1; t <= lagTop; ++t)
            {
                mSum -= (double) frame[(size_t) (t - 1)] * frame[(size_t) (t - 1)] + (double) frame[(size_t) (N - t)] * frame[(size_t) (N - t)];
                float r = 0.0f; const float* a = frame.data(); const float* b = frame.data() + t; const int len = N - t;
                for (int j = 0; j < len; ++j) r += a[j] * b[j];
                nsdf[(size_t) t] = mSum > 1.0e-12 ? (float) (2.0 * r / mSum) : 0.0f;
            }
            // highest point of every positive stretch after the first dip below zero; take the first one that is nearly as high as the best
            float bestAll = 0.0f; int t = 1; while (t <= lagTop && nsdf[(size_t) t] > 0.0f) ++t;
            int peaks[24]; float vals[24]; int np = 0;
            while (t < lagTop && np < 24)
            {
                while (t < lagTop && nsdf[(size_t) t] <= 0.0f) ++t;
                int bi = t; while (t < lagTop && nsdf[(size_t) t] > 0.0f) { if (nsdf[(size_t) t] > nsdf[(size_t) bi]) bi = t; ++t; }
                if (bi >= minLagR && bi < lagTop && nsdf[(size_t) bi] > 0.0f && nsdf[(size_t) bi] >= nsdf[(size_t) bi - 1] && nsdf[(size_t) bi] >= nsdf[(size_t) bi + 1]) { peaks[np] = bi; vals[np] = nsdf[(size_t) bi]; bestAll = std::max (bestAll, vals[np]); ++np; }
            }
            for (int p = 0; p < np; ++p)
                if (vals[p] >= 0.9f * bestAll)
                {
                    tau = refine (peaks[p], clarity);
                    // several cycles at once: the same peak k cycles later pins the length k times finer
                    for (int kMul = std::min (6, (int) ((float) (lagTop - 2) / tau)); kMul >= 2; --kMul)
                    {
                        const int c = (int) std::lround (tau * (float) kMul); int bi = c;
                        for (int q = c - 2; q <= c + 2; ++q) if (q > 1 && q < lagTop && nsdf[(size_t) q] > nsdf[(size_t) bi]) bi = q;
                        if (bi > 1 && bi < lagTop && nsdf[(size_t) bi] > 0.85f * clarity && nsdf[(size_t) bi] >= nsdf[(size_t) bi - 1] && nsdf[(size_t) bi] >= nsdf[(size_t) bi + 1]) { float dummy; tau = refine (bi, dummy) / (float) kMul; break; }
                    }
                    found = clarity > (voiced ? clarityOff : clarityOn);
                    break;
                }
        }

        // a note starts only when two readings in a row agree (within 80 cents): one lucky match in a consonant is not a note
        if (found && ! voiced)
        {
            const float n0 = 69.0f + 12.0f * std::log2 (dRate / tau / refHz);
            if (std::abs (n0 - onsetNote) > 0.8f) { onsetNote = n0; found = false; }
        }
        if (found)
        {
            float note = 69.0f + 12.0f * std::log2 (dRate / tau / refHz);
            // a reading exactly an octave (or a fifth above the octave) away from where the voice just was is the listener locking onto
            // an overtone or half the rate, not the singer jumping: put it back. Only for a short while, then a real jump is believed.
            if (histN >= 2)
            {
                const float jump = note - hist[0];
                for (float wrong : { 12.0f, -12.0f, 19.02f, -19.02f })
                    if (std::abs (jump - wrong) < 0.45f && octaveFixes < 40) { note -= wrong; tau *= std::pow (2.0f, wrong / 12.0f); ++octaveFixes; break; }
                if (std::abs (note - hist[0]) < 0.45f && std::abs (jump) < 0.45f) octaveFixes = 0;
            }
            hist[2] = hist[1]; hist[1] = hist[0]; hist[0] = note; histN = std::min (3, histN + 1);
            float med = note;                                                   // middle of the last three: one wild reading is ignored
            if (histN == 3) med = std::max (std::min (hist[0], hist[1]), std::min (std::max (hist[0], hist[1]), hist[2]));
            periodDet = tau; period = std::clamp (dRate / (refHz * std::pow (2.0f, (med - 69.0f) / 12.0f)) * (float) dec, 8.0f, 0.02f * (float) sr);
            voiced = true; unvoicedHops = 0; ++noteHops;
            const int before = target;
            chooseTarget (med);
            // Vibrato keep: correct the average of the last moment, so the singer's own wobble around it survives
            if (slowNote < 0.0f || std::abs (med - slowNote) > 1.5f) slowNote = med; else slowNote += (med - slowNote) * aVib;
            const float from = med + (slowNote - med) * vibKeep;
            if (target != before && before >= 0) transLeft = transSamples;      // the note changed: this stretch moves at Transition speed
            want = std::clamp (((float) target - from) * 100.0f, -maxCorrectionCents, maxCorrectionCents);
            uiNote.store (med); uiTarget.store ((float) target);
        }
        else if (! voiced) { if (levelDb <= gateDb) onsetNote = -1000.0f; }
        else if (++unvoicedHops > 3)
        {
            voiced = false; histN = 0; periodDet = 0.0f; target = -1; pendingTarget = -1; pendingHops = 0; onsetNote = -1000.0f; noteHops = 0; slowNote = -1.0f; transLeft = 0; uiNote.store (-1.0f); uiTarget.store (-1.0f);
        }
    }
    float refine (int i, float& value) const
    {
        const float a = nsdf[(size_t) i - 1], b = nsdf[(size_t) i], c = nsdf[(size_t) i + 1], d = a - 2.0f * b + c;
        const float off = std::abs (d) > 1.0e-9f ? 0.5f * (a - c) / d : 0.0f;
        value = b - 0.25f * (a - c) * off; return (float) i + std::clamp (off, -1.0f, 1.0f);
    }
    bool allowed (int n) const { return (noteMask >> (((n % 12) + 12) % 12)) & 1; }
    void applyAdvanced()
    {
        float lo, hi; rangeHz (voiceRange, lo, hi);
        maxLagR = std::clamp ((int) (dRate / lo) + 2, 4, maxLag); minLagR = std::clamp ((int) (dRate / hi), minLag, maxLagR - 2);
        targetHoldHops = std::max (1, (int) std::lround (tolMs / hopMs));
        if (advancedSet) aTrans = std::min (aMinGlide, transMs <= 0.05f ? 1.0f : 1.0f - std::exp (-1.0f / (transMs * 0.001f * (float) sr)));
        transSamples = (int) ((std::max (transMs, minGlideMs) * 4.0f + 20.0f) * 0.001f * (float) sr);          // long enough to arrive
    }
    void chooseTarget (float note)
    {
        const int centre = (int) std::lround (note); int best = centre; float bestDist = 99.0f;
        for (int n = centre - 6; n <= centre + 6; ++n) if (allowed (n)) { const float d = std::abs (note - (float) n); if (d < bestDist) { bestDist = d; best = n; } }
        if (target < 0 || ! allowed (target)) { target = best; pendingTarget = -1; pendingHops = 0; return; }                         // first note, or the notes changed: take it at once
        const float stick = (float) noteHops * hopMs < settleMs ? std::min (0.03f, tolSemis) : tolSemis;
        if (best == target || bestDist + stick > std::abs (note - (float) target)) { pendingTarget = -1; pendingHops = 0; return; }   // stay
        if (best != pendingTarget) { pendingTarget = best; pendingHops = 1; } else ++pendingHops;
        if (pendingHops >= targetHoldHops) { target = best; pendingTarget = -1; pendingHops = 0; }                                       // it stayed: move
    }

    double sr = 48000.0; int nCh = 2, size = 0, mask = 0, w = 0;
    std::vector<float> buf[2], det, frame, nsdf;
    int dec = 3, maxLag = 230, minLag = 16, nLong = 736, hop = 96, detW = 0, decCount = 0, hopCount = 0; float dRate = 16000.0f;
    float l1 = 0, l2 = 0, l3 = 0, l4 = 0, h1 = 0, h2 = 0, lA1 = 0, lA2 = 0, lA3 = 0, hA1 = 0, hA2 = 0, hA3 = 0;
    bool voiced = false; float period = 240.0f, periodDet = 0.0f, hist[3] {}; int histN = 0, target = -1, unvoicedHops = 99;
    int noteHops = 0, octaveFixes = 0, sinceVoiced = 0, holdSamples = 7200, pendingTarget = -1, pendingHops = 0, targetHoldHops = 3; float onsetNote = -1000.0f, aMinGlide = 0.01f;
    float sinc[sincPhases + 2][sincTaps] {};
    int key = 0; Scale scale = Chromatic; float amount = 1.0f, amountSm = 1.0f, aSpeed = 1.0f, aRel = 0.001f, aAmt = 0.001f;
    float shift = 0.0f, want = 0.0f, delay = 240.0f, delayOld = 240.0f, baseDelay = 120.0f; int fade = 0, fadeLen = 1, fadeMax = 192;
    // fine controls
    bool advancedSet = false; float transMs = 25.0f, tolSemis = stickiness, tolMs = targetHoldMs, vibKeep = 0.0f, refHz = 440.0f, aTrans = 1.0f, aVib = 0.03f, slowNote = -1.0f;
    Range voiceRange = Generic; int customMask = 0, noteMask = 0xFFF, maxLagR = 230, minLagR = 16, transLeft = 0, transSamples = 4800;
    float meterIn = 0.0f, meterOut = 0.0f, aMeter = 0.999f;
    std::atomic<float> uiNote { -1.0f }, uiTarget { -1.0f }, uiShift { 0.0f }, uiIn { 0.0f }, uiOut { 0.0f };
};
