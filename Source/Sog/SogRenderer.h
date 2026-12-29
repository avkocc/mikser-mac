#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>

// ============================================================================
//  Sog – the move in front of, behind, under or instead of a word        v0.5
//
//  Eight moves, each one render from the captured sound:
//    Reverb   the classic: reverse → reverb → reverse again. The swell that pulls into the word.
//    Echo     the same trick with a ping-pong echo: repeats that come closer and louder.
//    Stutter  the first slice of the word, again and again, right up to the word.
//    Spin     the DJ move: the record spins back into the word / winds down after it.
//    Freeze   the vowel of the word, held as a soft pad that swells into the word (or hangs after it).
//    Repeat   the phrase answers itself: each answer quieter, darker and further back in the room.   (after the word)
//    Tape     tape stop: the word winds down to a standstill, the top end goes with the speed.        (instead of the word)
//    Demon    the shadow voice: the same words an octave down, dark and close.                         (under the word)
//
//  New in 0.5 (Kevin: "everything sounds very hard, it takes you out of the vibe"): Repeat, Tape and Demon, and the
//  Stutter got rounded slices, a softened source and a little room that glues the slices together.
//
//  New in 0.4: Soft. 0 = the old, hard-edged move. Up: consonants and clicks in the captured sound are smoothed before
//  they reach the hall, the hall is darker, the level arrives in a rounded curve instead of a ramp that stops dead, and
//  the clip tucks itself under the word instead of ending on a wall.
//
//  New in 0.3:
//    - its own hall (16 delay lines feeding each other, gently moving) instead of the stock reverb:
//      dense and smooth instead of metallic, and its length follows the clip
//    - Sweep: a filter that opens towards the word (Before) or closes after it (After)
//    - Rise:  the pitch climbs into the word (Before) or sinks away after it (After), up to an octave
//
//  Two directions:
//    Before   the clip ENDS where the word begins (riser).   Put its END on the word.
//    After    the clip STARTS with the word (throw / tail).  Put its START on the word.
//
//  The clip is exactly as long as the Length you picked at the song tempo.
//  Pure function, no state: same input + same settings = same file.
//  All TUNE values are in Params defaults and the constants below.
// ============================================================================

struct SogParams
{
    double bpm = 140.0;
    float  bars = 1.0f;           // 0.125 / 0.25 / 0.5 / 1 / 2 / 4
    float  size = 0.5f;           // 0 = late, steep pull · 1 = long wash   (Echo: how many repeats · Spin: how far)
    float  tone = 0.5f;           // 0 dark · 1 bright
    float  width = 0.6f;          // 0 mono · 1 wide
    float  tremolo = 0.0f;        // depth 0..1
    int    tremDiv = 0;           // "Rate": 0 off, 1 = 1/8, 2 = 1/16, 3 = 1/32  (Echo: repeat time · Stutter: slice)
    bool   lowCut = true;
    float  level = 0.7f;          // 0..1 → peak of the clip
    int    type = 0;              // SogRenderer::Type
    int    dir = 0;               // SogRenderer::Dir
    float  drive = 0.0f;          // 0 clean · 1 pushed hard: denser, louder at the same peak
    float  sweep = 0.0f;          // 0 off · 1 the filter starts almost shut and opens into the word (After: closes)
    float  rise = 0.0f;           // 0 off · 1 a whole octave of pitch climb into the word (After: sinks)
    float  soft = 0.6f;           // 0 hard edges · 1 everything rounded: smoothed source, darker hall, rounded arrival
};

namespace SogRenderer
{
    enum Type { Reverb = 0, Echo, Stutter, Spin, Freeze, Repeat, Tape, Demon, numTypes };
    enum Dir  { Before = 0, After };     // Before: the clip ENDS on the word (riser). After: it STARTS on the word (throw).

    // TUNE
    static constexpr float sourceSeconds = 0.9f;     // how much of the captured sound feeds the reverse reverb / echo
    static constexpr float lowCutHz = 180.0f;
    static constexpr float peakAtFull = 0.89f;       // -1 dB at Level 100 %
    static constexpr float echoGlue = 0.22f;         // a little room on the echoes so they are not naked
    static constexpr float stutterGate = 0.82f;      // part of each slice that sounds
    static constexpr float spinCurve = 2.2f;         // Spin before the word: how late the speed-up comes
    static constexpr float sweepLowHz = 260.0f;      // where the filter starts at Sweep = 100 %
    static constexpr float riseSemitones = 12.0f;    // at Rise = 100 %
    static constexpr float riseCurve = 1.6f;         // > 1: most of the climb happens late, close to the word
    static constexpr float freezeGrainMs = 90.0f;    // Freeze: length of one grain of the vowel
    static constexpr float softEndMs = 85.0f;        // Soft 100 %: the clip fades over this long just before the word
    static constexpr float softDarken = 0.55f;       // Soft 100 %: the hall's top end comes down by this share
    static constexpr float hallModSamples = 5.0f;    // how far the hall's delays wander (kills the metallic ring)
    static constexpr float repeatFarStart = 0.2f;    // Repeat: share of the first answer that goes into the room ...
    static constexpr float repeatFarStep = 0.17f;    // ... and how much more with every answer (up to 85 %)
    static constexpr float repeatRoomGain = 2.4f;    // level of the room against the direct answers
    static constexpr float repeatMakeUp = 1.3f;      // so the first answer sits about 6 dB under the phrase
    static constexpr float tapeLowHz = 250.0f;       // Tape: where the top end has arrived when the tape stands still
    static constexpr float demonWindowMs = 85.0f;    // Demon: length of one reading window
    static constexpr float demonSemis = -12.0f, demonSpreadCents = 7.0f;

    inline double lengthSeconds (const SogParams& p) { return (double) p.bars * 4.0 * 60.0 / juce::jlimit (40.0, 300.0, p.bpm); }
    inline double beatSamples (const SogParams& p, double sr) { return 60.0 / juce::jlimit (40.0, 300.0, p.bpm) * sr; }
    /** Rate as samples; `fallback` is used when Rate is Off (1 = 1/8, 2 = 1/16, 3 = 1/32). */
    inline int rateSamples (const SogParams& p, double sr, int fallback)
    {
        const int d = p.tremDiv > 0 ? p.tremDiv : fallback;
        return juce::jmax (32, (int) std::round (beatSamples (p, sr) * (d == 1 ? 0.5 : d == 2 ? 0.25 : 0.125)));
    }
    /** True when the clip is meant to replace the word instead of sitting next to it. */
    inline bool replacesWord (const SogParams& p) { return p.type == Tape || (p.type == Spin && p.dir == After); }
    /** True when the clip always starts with the word, whatever Direction says. */
    inline bool alwaysAfter (int type) { return type == Repeat || type == Tape || type == Demon; }
    inline float smooth01 (float t) { t = juce::jlimit (0.0f, 1.0f, t); return t * t * (3.0f - 2.0f * t); }

    namespace detail
    {
        /** The hall: 4 smearing stages per side, then 16 delay lines that feed each other (every line into every other, energy kept),
            each a little darker per round trip and slowly changing length. rt60 = seconds until the tail is 60 dB down. */
        inline void hall (juce::AudioBuffer<float>& b, double sr, float rt60, float tone, float size)
        {
            constexpr int N = 16; const int n = b.getNumSamples();
            static const float lineMs[N] = { 29.7f, 34.1f, 37.9f, 41.3f, 44.9f, 48.7f, 52.3f, 56.1f, 59.9f, 63.7f, 67.9f, 71.3f, 75.7f, 79.9f, 84.1f, 89.3f };
            static const float apMs[4] = { 4.7f, 3.6f, 12.7f, 9.3f };
            const float scale = 0.75f + 0.6f * size;
            std::vector<float> line[N]; int len[N], w[N]; float lp[N], gain[N], modPh[N], modInc[N];
            const float dampHz = 1800.0f * std::pow (6.0f, tone), aDamp = 1.0f - std::exp (-6.2831853f * juce::jmin (dampHz, (float) sr * 0.45f) / (float) sr);
            for (int k = 0; k < N; ++k)
            {
                len[k] = juce::jmax (64, (int) (lineMs[k] * scale * 0.001f * (float) sr)) | 1;
                line[k].assign ((size_t) (len[k] + 16), 0.0f); w[k] = 0; lp[k] = 0.0f;
                gain[k] = std::pow (10.0f, -3.0f * (float) len[k] / (juce::jmax (0.2f, rt60) * (float) sr));
                modPh[k] = (float) k / (float) N; modInc[k] = (0.19f + 0.043f * (float) k) / (float) sr;
            }
            std::vector<float> ap[2][4]; int apLen[2][4], apW[2][4];
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) { apLen[c][k] = juce::jmax (8, (int) (apMs[k] * (c ? 1.07f : 1.0f) * 0.001f * (float) sr)); ap[c][k].assign ((size_t) apLen[c][k], 0.0f); apW[c][k] = 0; }
            float* L = b.getWritePointer (0); float* R = b.getWritePointer (1); float out[N];
            for (int i = 0; i < n; ++i)
            {
                float in[2] = { L[i], R[i] };
                for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k)
                { auto& d = ap[c][k]; const float z = d[(size_t) apW[c][k]], y = z - 0.6f * in[c]; d[(size_t) apW[c][k]] = in[c] + 0.6f * y; if (++apW[c][k] >= apLen[c][k]) apW[c][k] = 0; in[c] = y; }
                float sum = 0.0f;
                for (int k = 0; k < N; ++k)
                {
                    modPh[k] += modInc[k]; if (modPh[k] >= 1.0f) modPh[k] -= 1.0f;
                    const float tot = (float) len[k] + 16.0f; float pos = (float) w[k] - ((float) len[k] - 2.0f - hallModSamples * (1.0f + std::sin (6.2831853f * modPh[k]))); while (pos < 0.0f) pos += tot;
                    const int i0 = (int) pos, i1 = i0 + 1 >= (int) tot ? 0 : i0 + 1; const float f = pos - (float) i0;
                    const float d = line[k][(size_t) i0] + (line[k][(size_t) i1] - line[k][(size_t) i0]) * f;
                    lp[k] += (d - lp[k]) * aDamp; out[k] = lp[k] * gain[k]; sum += out[k];
                }
                sum *= 2.0f / (float) N;
                for (int k = 0; k < N; ++k) { line[k][(size_t) w[k]] = out[k] - sum + in[k & 1] * 0.5f; if (++w[k] >= len[k] + 16) w[k] = 0; }
                float l = 0.0f, r = 0.0f;
                for (int k = 0; k < N; k += 2) { const float sg = (k & 2) ? -1.0f : 1.0f; l += out[k] * sg; r += out[k + 1] * sg; }
                L[i] = l * 0.5f; R[i] = r * 0.5f;
            }
        }

        inline void reverbWet (juce::AudioBuffer<float>& b, double sr, const SogParams& p, float mix)
        {
            // long enough to fill the clip: half a clip at Size 0, one and a half at Size 100 %, never under a second
            const float rt60 = juce::jmax (1.0f, (float) lengthSeconds (p) * (0.5f + 1.0f * p.size));
            const float tone = p.tone * (1.0f - softDarken * p.soft);
            if (mix >= 1.0f) { hall (b, sr, rt60, tone, p.size); return; }
            juce::AudioBuffer<float> w; w.makeCopyOf (b);
            hall (w, sr, rt60, tone, p.size);
            for (int ch = 0; ch < 2; ++ch) b.addFrom (ch, 0, w, ch, 0, b.getNumSamples(), mix);
        }

        /** Takes the edge off: wherever the sound jumps up faster than a voice swells (consonants, clicks, hits), it is held back for a moment. */
        inline void soften (juce::AudioBuffer<float>& b, double sr, float amount)
        {
            if (amount <= 0.001f) return;
            const int n = b.getNumSamples(); const float aFast = 1.0f - std::exp (-1.0f / (0.001f * (float) sr)), aSlow = 1.0f - std::exp (-1.0f / (0.030f * (float) sr)), aRel = 1.0f - std::exp (-1.0f / (0.060f * (float) sr));
            float fast = 0.0f, slow = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float v = juce::jmax (std::abs (b.getSample (0, i)), std::abs (b.getSample (1, i)));
                fast += (v - fast) * (v > fast ? aFast : aRel); slow += (v - slow) * (v > slow ? aSlow : aRel);
                const float g = fast > 1.0e-6f ? juce::jmin (1.0f, slow / fast) : 1.0f, gain = 1.0f + (g - 1.0f) * amount;
                b.setSample (0, i, b.getSample (0, i) * gain); b.setSample (1, i, b.getSample (1, i) * gain);
            }
        }

        /** Freeze: a cloud of overlapping grains from the loudest, steadiest stretch of the sound (the vowel). */
        inline void grainCloud (juce::AudioBuffer<float>& dest, const juce::AudioBuffer<float>& source, double sr)
        {
            const int n = dest.getNumSamples(), sLen = source.getNumSamples(), grain = juce::jmin (sLen / 2, (int) (freezeGrainMs * 0.001f * sr));
            if (grain < 64) return;
            // the vowel: the 2-grain window with the most energy in the first 0.6 s
            const int span = juce::jmin (sLen - grain, (int) (0.6 * sr)), winN = juce::jmin (grain * 2, sLen - 1); int best = 0; double bestE = -1.0, e = 0.0;
            const float* s0 = source.getReadPointer (0);
            for (int i = 0; i < winN; ++i) e += (double) s0[i] * s0[i];
            for (int a = 0; a + winN < juce::jmin (sLen, span + winN); ++a) { if (e > bestE) { bestE = e; best = a; } e += (double) s0[a + winN] * s0[a + winN] - (double) s0[a] * s0[a]; }
            juce::Random rng (20261201); const int hop = grain / 4; dest.clear();
            for (int start = -grain; start < n; start += hop)
            {
                const int from = juce::jlimit (0, sLen - grain - 1, best + rng.nextInt (juce::jmax (1, winN - grain + 1)));
                const float pan = rng.nextFloat(), gl = std::cos (1.5707963f * pan), gr = std::sin (1.5707963f * pan);
                for (int i = 0; i < grain; ++i)
                {
                    const int t = start + i; if (t < 0 || t >= n) continue;
                    const float wv = 0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) grain);
                    const float v = 0.5f * (source.getSample (0, from + i) + source.getSample (juce::jmin (1, source.getNumChannels() - 1), from + i)) * wv;
                    dest.addSample (0, t, v * gl); dest.addSample (1, t, v * gr);
                }
            }
        }

        /** Ping-pong echo, wet only: repeat 1 left, 2 right, ... each one quieter and a bit darker. */
        inline void echoWet (juce::AudioBuffer<float>& b, int delay, const SogParams& p)
        {
            const int n = b.getNumSamples();
            const float g = 0.50f + 0.42f * p.size;                    // level of each repeat against the one before
            const float a = 0.30f + 0.65f * p.tone;                    // one-pole damping in the loop
            std::vector<float> dl[2] { std::vector<float> ((size_t) delay, 0.0f), std::vector<float> ((size_t) delay, 0.0f) };
            float lp[2] { 0.0f, 0.0f }; int idx = 0;
            float* l = b.getWritePointer (0); float* r = b.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                const float in = 0.5f * (l[i] + r[i]);
                const float d0 = dl[0][(size_t) idx], d1 = dl[1][(size_t) idx];
                lp[0] += (d0 - lp[0]) * a; lp[1] += (d1 - lp[1]) * a;
                dl[0][(size_t) idx] = in + g * lp[1];
                dl[1][(size_t) idx] = g * lp[0];
                l[i] = d0; r[i] = d1;
                if (++idx >= delay) idx = 0;
            }
        }

        inline float readLin (const float* s, int len, double pos)
        {
            if (pos < 0.0 || pos >= (double) (len - 1)) return 0.0f;
            const int i = (int) pos; const float f = (float) (pos - (double) i);
            return s[i] + (s[i + 1] - s[i]) * f;
        }
    }

    /** source: the captured sound from its first moment on (1 or 2 channels). Returns a stereo clip, exactly Length long. */
    inline juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& source, double sr, const SogParams& p)
    {
        const int outLen = juce::jmax (64, (int) std::round (lengthSeconds (p) * sr));
        juce::AudioBuffer<float> out (2, outLen); out.clear();
        const int fullLen = source.getNumSamples();
        const int srcLen = juce::jmin (fullLen, (int) (sourceSeconds * sr));
        if (srcLen < 32) return out;
        const int type = juce::jlimit (0, (int) numTypes - 1, p.type);
        const bool before = p.dir != After && ! alwaysAfter (type);
        auto src = [&] (int ch) { return source.getReadPointer (juce::jmin (ch, source.getNumChannels() - 1)); };

        // ---- 1. the body of the clip ----
        if (before && (type == Reverb || type == Echo))
        {
            // reversed source, then silence for the tail we are going to keep
            const int total = srcLen + outLen;
            juce::AudioBuffer<float> work (2, total); work.clear();
            const int fade = juce::jmin (srcLen / 2, (int) (0.03 * sr));
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* s = src (ch);
                float* w = work.getWritePointer (ch);
                for (int i = 0; i < srcLen; ++i)
                {
                    float g = 1.0f;
                    if (i < fade) g = (float) i / (float) fade;                       // the cut end of the source fades in (reversed: it comes first)
                    w[i] = s[srcLen - 1 - i] * g;
                }
            }
            if (type == Reverb) { detail::soften (work, sr, p.soft); detail::reverbWet (work, sr, p, 1.0f); }
            else              { detail::echoWet (work, rateSamples (p, sr, 1), p); detail::reverbWet (work, sr, p, echoGlue + 0.25f * p.soft); }

            // reverse again and keep only what now sits BEFORE the sound: the tail, rising
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* w = work.getReadPointer (ch); float* o = out.getWritePointer (ch);
                for (int i = 0; i < outLen; ++i) o[i] = w[total - 1 - i];
            }
        }
        else if (type == Reverb || type == Echo)
        {
            // After: the whole captured sound goes in, only the wet comes out, starting with the word
            const int n = juce::jmin (fullLen, outLen);
            for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, 0, src (ch), n);
            if (type == Reverb) { detail::soften (out, sr, p.soft); detail::reverbWet (out, sr, p, 1.0f); }
            else              { detail::echoWet (out, rateSamples (p, sr, 1), p); detail::reverbWet (out, sr, p, echoGlue + 0.25f * p.soft); }
        }
        else if (type == Freeze)
        {
            // the vowel as a pad: grains, then the hall on top. Runs a little past the clip so the hall is already full at the start.
            const int lead = (int) (0.4 * sr);
            juce::AudioBuffer<float> work (2, outLen + lead);
            detail::grainCloud (work, source, sr);
            juce::AudioBuffer<float> wet; wet.makeCopyOf (work);
            detail::hall (wet, sr, juce::jmax (1.5f, (float) lengthSeconds (p) * (0.8f + 1.2f * p.size)), p.tone * (1.0f - softDarken * p.soft), p.size);
            for (int ch = 0; ch < 2; ++ch) { out.copyFrom (ch, 0, wet, ch, lead, outLen); out.addFrom (ch, 0, work, ch, lead, outLen, 0.35f); }
        }
        else if (type == Stutter)
        {
            // the first slice of the sound, again and again. Before: the last repeat ends on the word.
            // After: the first repeat starts one slice after the word began (the word itself is slice 0).
            const int d = rateSamples (p, sr, 2), slice = juce::jmin (d, fullLen);
            const int gate = juce::jmax (16, (int) ((float) slice * stutterGate)), fin = juce::jmax (8, juce::jmin (gate / 3, (int) ((0.004 + 0.016 * p.soft) * sr))), fout = juce::jmax (8, (int) ((float) gate * (0.25f + 0.25f * p.soft)));
            juce::AudioBuffer<float> first (2, gate); for (int ch = 0; ch < 2; ++ch) first.copyFrom (ch, 0, src (ch), juce::jmin (gate, fullLen));
            detail::soften (first, sr, p.soft);                                              // the consonant at the front would hammer on every repeat
            for (int k = 1; k < 4096; ++k)
            {
                const int start = before ? outLen - k * d : k * d;
                if (start + gate <= 0 || start >= outLen) break;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* s = first.getReadPointer (ch); float* o = out.getWritePointer (ch);
                    for (int i = 0; i < gate; ++i)
                    {
                        const int t = start + i; if (t < 0 || t >= outLen) continue;
                        o[t] = s[i] * smooth01 ((float) i / (float) fin) * smooth01 ((float) (gate - 1 - i) / (float) fout);
                    }
                }
            }
            detail::reverbWet (out, sr, p, 0.10f + 0.22f * p.soft);                          // a little room between the slices, so they read as one gesture
        }
        else if (type == Repeat)
        {
            // The phrase answers itself. The answers come on the beat grid, as far apart as the phrase is long, so they never talk over each other.
            // Every answer has been round the tape once more (darker, thinner), is quieter, and more of it comes from the room than from the front.
            const double beat = beatSamples (p, sr); double every = beat; while (every < (double) fullLen * 0.9 && every < beat * 8.0) every *= 2.0;
            const int d = (int) std::round (every), sLen = juce::jmin (fullLen, d + (int) (0.25 * sr));
            juce::AudioBuffer<float> cur (2, sLen); for (int ch = 0; ch < 2; ++ch) cur.copyFrom (ch, 0, src (ch), sLen);
            detail::soften (cur, sr, 0.4f + 0.6f * p.soft);
            const int fin = juce::jmin (sLen / 4, (int) (0.012 * sr)), fout = juce::jmin (sLen / 3, (int) (0.08 * sr));
            for (int ch = 0; ch < 2; ++ch) { float* c = cur.getWritePointer (ch); for (int i = 0; i < sLen; ++i) c[i] *= smooth01 ((float) i / (float) juce::jmax (1, fin)) * smooth01 ((float) (sLen - 1 - i) / (float) juce::jmax (1, fout)); }
            juce::AudioBuffer<float> room (2, outLen); room.clear();
            const float fall = 0.60f + 0.25f * p.size;                                                       // each answer against the one before: -4.4 ... -1.4 dB (it also gets darker and moves into the room, so it falls back faster than that)
            const float aLp = 1.0f - std::exp (-6.2831853f * (2500.0f * std::pow (3.0f, p.tone)) / (float) sr), aHp = 1.0f - std::exp (-6.2831853f * 120.0f / (float) sr);
            float g = 1.0f;
            for (int k = 1; (juce::int64) k * d < outLen && g > 0.02f; ++k)
            {
                g *= fall;
                for (int ch = 0; ch < 2; ++ch) { float* c = cur.getWritePointer (ch); float lp = 0.0f, hp = 0.0f; for (int i = 0; i < sLen; ++i) { lp += (c[i] - lp) * aLp; hp += (lp - hp) * aHp; c[i] = lp - hp; } }
                const float far = juce::jmin (0.85f, repeatFarStart + repeatFarStep * (float) (k - 1)), lean = 0.5f * juce::jlimit (0.0f, 1.0f, p.width);
                const float gl = (k & 1) ? 1.0f : 1.0f - lean, gr = (k & 1) ? 1.0f - lean : 1.0f;      // answers lean left, right, left ...
                const float* c0 = cur.getReadPointer (0); const float* c1 = cur.getReadPointer (1);
                for (int i = 0; i < sLen; ++i)
                {
                    const int t = k * d + i; if (t >= outLen) break;
                    out.getWritePointer (0)[t] += c0[i] * g * (1.0f - far) * gl; out.getWritePointer (1)[t] += c1[i] * g * (1.0f - far) * gr;
                    room.getWritePointer (0)[t] += c0[i] * g * far;               room.getWritePointer (1)[t] += c1[i] * g * far;
                }
            }
            detail::hall (room, sr, juce::jmax (1.2f, (float) lengthSeconds (p) * 0.6f), p.tone * (1.0f - softDarken * p.soft), p.size);
            for (int ch = 0; ch < 2; ++ch) out.addFrom (ch, 0, room, ch, 0, outLen, repeatRoomGain);
        }
        else if (type == Tape)
        {
            // Tape stop. The word starts at normal speed and winds down to a standstill; the top end goes with the speed, as on a real machine,
            // so the stop gets dark and soft instead of grinding. Stands in for the word.
            const double c = 2.0 - 1.5 * (double) p.size;                                        // small = long, lazy stop
            const float top = juce::jmin (16000.0f, (float) sr * 0.45f);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* s = src (ch); float* o = out.getWritePointer (ch); float l1 = 0.0f, l2 = 0.0f;
                for (int i = 0; i < outLen; ++i)
                {
                    const double x = (double) i / (double) (outLen - 1), pos = (double) outLen * (1.0 - std::pow (1.0 - x, c + 1.0)) / (c + 1.0);
                    const float speed = (float) std::pow (1.0 - x, c), a = 1.0f - std::exp (-6.2831853f * (tapeLowHz + (top - tapeLowHz) * std::pow (speed, 1.2f)) / (float) sr);
                    l1 += (detail::readLin (s, fullLen, pos) - l1) * a; l2 += (l1 - l2) * a; o[i] = l2;
                }
            }
        }
        else if (type == Demon)
        {
            // The shadow voice. Two windows read the sound at half speed and hand over to each other under a rounded curve, so there is no seam;
            // two such voices a few cents apart, one leaning left and one right, make it wide and calm instead of robotic. Sits under the word.
            const int n = juce::jmin (outLen, fullLen + (int) (0.1 * sr)); const double win = demonWindowMs * 0.001 * sr;
            for (int v = 0; v < 2; ++v)
            {
                const double ratio = std::pow (2.0, ((double) demonSemis + (v == 0 ? -1.0 : 1.0) * demonSpreadCents * 0.01) / 12.0), inc = (1.0 - ratio) / win;
                double ph = v == 0 ? 0.0 : 0.25;
                const float lean = 0.6f * juce::jlimit (0.0f, 1.0f, p.width), gl = v == 0 ? 1.0f : 1.0f - lean, gr = v == 0 ? 1.0f - lean : 1.0f;
                for (int i = 0; i < n; ++i)
                {
                    float y[2] = { 0.0f, 0.0f };
                    for (int tap = 0; tap < 2; ++tap)
                    {
                        double q = ph + 0.5 * tap; q -= std::floor (q);
                        const float w = 0.5f - 0.5f * std::cos (6.2831853f * (float) q);
                        for (int ch = 0; ch < 2; ++ch) y[ch] += w * detail::readLin (src (ch), fullLen, (double) i - q * win);
                    }
                    out.getWritePointer (0)[i] += 0.6f * y[0] * gl; out.getWritePointer (1)[i] += 0.6f * y[1] * gr;
                    ph += inc; if (ph >= 1.0) ph -= 1.0;
                }
            }
            detail::reverbWet (out, sr, p, 0.08f + 0.14f * p.soft);
        }
        else
        {
            // Spin. Before: the sound runs backwards and speeds up into the word (the record is spun to its start).
            //       After:  the sound starts at normal speed and winds down to a stop (tape stop). It replaces the word.
            const double c = 2.0 - 1.5 * (double) p.size;                                        // After: small = long, lazy stop
            const double reach = juce::jmin ((double) (fullLen - 2), (double) outLen * (0.5 + (double) p.size));
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* s = src (ch); float* o = out.getWritePointer (ch);
                for (int i = 0; i < outLen; ++i)
                {
                    const double x = (double) i / (double) (outLen - 1);
                    const double pos = before ? reach * (1.0 - std::pow (x, (double) spinCurve))
                                              : (double) outLen * (1.0 - std::pow (1.0 - x, c + 1.0)) / (c + 1.0);
                    o[i] = detail::readLin (s, fullLen, pos);
                }
            }
        }

        // ---- 2. tone + low cut ----
        using C = juce::dsp::IIR::Coefficients<float>;
        const float lpHz = juce::jmin (2200.0f * std::pow (8.0f, p.tone), (float) sr * 0.45f);          // 2.2 k … 17.6 k
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::dsp::IIR::Filter<float> lp, hp[2];
            lp.coefficients = C::makeLowPass (sr, lpHz, 0.707f);
            hp[0].coefficients = hp[1].coefficients = C::makeHighPass (sr, p.lowCut ? lowCutHz : 30.0f, 0.707f);
            float* o = out.getWritePointer (ch);
            for (int i = 0; i < outLen; ++i) o[i] = hp[1].processSample (hp[0].processSample (lp.processSample (o[i])));
        }

        // ---- 3. width (mid/side) ----
        {
            float* l = out.getWritePointer (0); float* r = out.getWritePointer (1);
            const float sGain = juce::jlimit (0.0f, 1.2f, p.width * 1.2f);
            for (int i = 0; i < outLen; ++i) { const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * sGain; l[i] = m + s; r[i] = m - s; }
        }

        // ---- 3b. Rise: the clip is read slower at the far end and reaches normal speed at the word, so the pitch climbs into it.
        //      The end that touches the word stays exactly where it is.
        if (p.rise > 0.001f)
        {
            const double semis = (double) riseSemitones * (double) p.rise;
            std::vector<double> pos ((size_t) outLen);
            if (before) { double q = (double) (outLen - 1); for (int i = outLen - 1; i >= 0; --i) { pos[(size_t) i] = q; const double far = 1.0 - (double) i / (double) (outLen - 1); q -= std::pow (2.0, -semis * std::pow (far, 1.0 / (double) riseCurve) / 12.0); } }
            else        { double q = 0.0; for (int i = 0; i < outLen; ++i) { pos[(size_t) i] = q; const double far = (double) i / (double) (outLen - 1); q += std::pow (2.0, -semis * std::pow (far, (double) riseCurve) / 12.0); } }
            for (int ch = 0; ch < 2; ++ch)
            {
                std::vector<float> copy (out.getReadPointer (ch), out.getReadPointer (ch) + outLen); float* o = out.getWritePointer (ch);
                for (int i = 0; i < outLen; ++i) o[i] = detail::readLin (copy.data(), outLen, juce::jmin (pos[(size_t) i], (double) outLen - 1.001));
            }
        }

        // ---- 3c. Sweep: a low-pass that opens towards the word (Before) or closes after it (After)
        if (p.sweep > 0.001f)
        {
            const float top = juce::jmin (18000.0f, (float) sr * 0.45f), low = top * std::pow (sweepLowHz / top, p.sweep);
            for (int ch = 0; ch < 2; ++ch)
            {
                float s1 = 0.0f, s2 = 0.0f; float* o = out.getWritePointer (ch);
                for (int i = 0; i < outLen; ++i)
                {
                    const float x = (float) i / (float) (outLen - 1), open = before ? std::pow (x, 1.4f) : std::pow (1.0f - x, 1.4f);
                    const float g = std::tan (juce::MathConstants<float>::pi * low * std::pow (top / low, open) / (float) sr), k = 1.2f, a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
                    const float v3 = o[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2; o[i] = v2;
                }
            }
        }

        // ---- 4. shape. Reverse reverb: our own rise, so the swell always fills the length, whatever the reverb did.
        //    Size small = stays quiet, then pulls hard at the end. Size big = long wash.
        const float steepBase = 6.5f - 5.0f * p.size;
        const float steep = (type == Reverb || type == Freeze) ? steepBase : type == Stutter ? steepBase * 0.6f : type == Spin ? steepBase * 0.5f : 0.0f;
        const double beat = beatSamples (p, sr);
        const bool tremOn = (type == Reverb || type == Spin || type == Freeze) && p.tremolo > 0.0f && p.tremDiv > 0;       // Echo and Stutter use Rate as their time
        const double tremLen = ! tremOn ? 0.0 : p.tremDiv == 1 ? beat * 0.5 : p.tremDiv == 2 ? beat * 0.25 : beat * 0.125;
        if (before && type == Reverb)
        {
            // level out the reverb's own decay (it rises towards the end already): estimate with a slow envelope
            for (int ch = 0; ch < 2; ++ch)
            {
                float* o = out.getWritePointer (ch);
                float env = 0.0f; std::vector<float> e ((size_t) outLen);
                const float c = 1.0f - std::exp (-1.0f / (0.05f * (float) sr));
                for (int i = outLen - 1; i >= 0; --i) { env += (std::abs (o[i]) - env) * c; e[(size_t) i] = env; }
                float eMax = 1.0e-6f; for (float v : e) eMax = juce::jmax (eMax, v);
                const float cap = 20.0f - 14.0f * p.soft;                                    // Soft: the quiet far end is not dragged up as hard (less grain)
                for (int i = 0; i < outLen; ++i) o[i] *= juce::jmin (cap, eMax / (e[(size_t) i] + eMax * 0.05f));
            }
        }

        // Drive: push the clip into a soft ceiling. Done before the shape, so the rise stays a rise.
        if (p.drive > 0.001f)
        {
            const float pk = juce::jmax (out.getMagnitude (0, 0, outLen), out.getMagnitude (1, 0, outLen));
            if (pk > 1.0e-6f)
            {
                const float g = 1.0f + 5.0f * p.drive * p.drive + 2.0f * p.drive, norm = 1.0f / std::tanh (g);
                for (int ch = 0; ch < 2; ++ch) { float* o = out.getWritePointer (ch); for (int i = 0; i < outLen; ++i) o[i] = std::tanh (o[i] / pk * g) * norm; }
            }
        }

        if (before)
        {
            const int inFade = juce::jmin (outLen / 4, (int) ((0.02 + 0.10 * p.soft) * sr));
            const int endFade = juce::jmin (outLen / 4, (int) ((0.004 + softEndMs * 0.001 * p.soft) * sr));
            const float endFloor = 0.25f * (1.0f - p.soft) * (1.0f - p.soft) * (1.0f - p.soft);                                                   // hard: stops on a wall at a quarter level. soft: goes under the word
            for (int i = 0; i < outLen; ++i)
            {
                const float x = (float) i / (float) (outLen - 1);
                // hard: a ramp that is steepest at the very end. soft: a rounded curve that arrives level.
                const float ramp = std::exp (-steep * (1.0f - x)), round = std::pow (0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * x), 1.0f + steep * 0.45f);
                float g = ramp + (round - ramp) * p.soft;
                if (i < inFade) { const float t = (float) i / (float) inFade; g *= t * t * (3.0f - 2.0f * t); }
                if (i >= outLen - endFade) { const float t = (float) (outLen - 1 - i) / (float) endFade; g *= endFloor + (1.0f - endFloor) * t * t * (3.0f - 2.0f * t); }    // no click when the word lands
                if (tremLen > 0.0)
                {
                    // counted from the END, so the last pulse always lands on the word
                    const double ph = std::fmod ((double) (outLen - 1 - i), tremLen) / tremLen;
                    const float t = 0.5f + 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * ph);
                    g *= 1.0f - p.tremolo * (1.0f - t);
                }
                out.getWritePointer (0)[i] *= g; out.getWritePointer (1)[i] *= g;
            }
        }
        else
        {
            // After: starts with the word, has to be gone when the clip ends
            const int inFade = juce::jmin (outLen / 8, (int) ((replacesWord (p) ? 0.002 : 0.003 + 0.045 * p.soft) * sr)), endFade = juce::jmax (1, (int) ((float) outLen * (0.2f + 0.25f * p.soft)));
            const float fall = type == Stutter ? steepBase * 0.6f : type == Freeze ? steepBase * 0.5f : 0.0f;
            for (int i = 0; i < outLen; ++i)
            {
                const float x = (float) i / (float) (outLen - 1);
                float g = std::exp (-fall * x);
                if (i < inFade) g *= (float) i / (float) inFade;
                if (i >= outLen - endFade) g *= smooth01 ((float) (outLen - 1 - i) / (float) endFade);
                if (tremLen > 0.0)
                {
                    const double ph = std::fmod ((double) i, tremLen) / tremLen;                              // counted from the word
                    const float t = 0.5f + 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * ph);
                    g *= 1.0f - p.tremolo * (1.0f - t);
                }
                out.getWritePointer (0)[i] *= g; out.getWritePointer (1)[i] *= g;
            }
        }

        // ---- 5. level: the peak lands where Level says. A clip that stands in for the word, sits under it or answers it keeps the word's own level
        //      (Level 70 % = exactly as loud as it was captured), so it fits without touching anything.
        const float peak = juce::jmax (out.getMagnitude (0, 0, outLen), out.getMagnitude (1, 0, outLen));
        if (replacesWord (p) || type == Demon || type == Repeat) out.applyGain (juce::jlimit (0.0f, 1.0f, p.level) / 0.7f * (type == Repeat ? repeatMakeUp : 1.0f));
        else if (peak > 1.0e-6f) out.applyGain (peakAtFull * juce::jlimit (0.0f, 1.0f, p.level) / peak);
        return out;
    }
}
