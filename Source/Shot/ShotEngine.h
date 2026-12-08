// ============================================================================
//  One-Shot – pull one clean note out of a sample and play it on the keys        v0.1
//
//  You like the instrument in a sample but not its melody. ShotFinder listens through the audio and looks for the
//  moments where ONE note rings on its own: a clear, steady pitch, loud enough, with no new note starting inside it.
//  It returns the best few of those, each with its start and end, the note it is (so the keyboard is in tune), and
//  – when the note is held long enough – a loop that lets you hold a key for as long as you like.
//  ShotSampler then plays the chosen piece across the keyboard.
//
//  What it cannot do: take a single instrument out of a full mix. If drums or bass play under every note, they stay
//  in the one-shot. It finds the cleanest moment that exists; it does not create one.
//
//  Plain C++, no JUCE.   g++ -O2 -std=c++17 -ISource/Shot Tests/ShotTest.cpp
// ============================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

struct ShotCandidate
{
    int start = 0, end = 0;            // samples in the source
    float rootNote = 60.0f;            // MIDI note with fraction: 60.12 = C4, 12 cents sharp
    bool canLoop = false; int loopStart = 0, loopEnd = 0;
    float score = 0.0f, clarity = 0.0f, seconds = 0.0f;
};

class ShotFinder
{
public:
    static constexpr float hopMs = 10.0f;
    static constexpr int frame = 2048;                       // at 44.1k: 46 ms, enough for notes down to about 55 Hz
    static constexpr float minHz = 55.0f, maxHz = 2000.0f;
    static constexpr float clearEnough = 0.80f;              // how periodic a frame must be to count as "one note"
    static constexpr float steadyCents = 35.0f;              // the pitch may wander this much inside one note
    static constexpr float minSeconds = 0.09f, floorDb = -38.0f;
    static constexpr float loopFromSeconds = 0.30f;

    /** mono: the sample folded to one channel. Returns up to maxCount candidates, best first, not overlapping. */
    static std::vector<ShotCandidate> find (const std::vector<float>& mono, double sr, int maxCount = 5)
    {
        std::vector<ShotCandidate> out; const int n = (int) mono.size(); if (n < frame * 2) return out;
        const int hop = std::max (1, (int) std::lround (hopMs * 0.001 * sr)), frames = (n - frame) / hop;
        std::vector<float> note ((size_t) frames, -1.0f), clear ((size_t) frames, 0.0f), level ((size_t) frames, 0.0f);
        std::vector<std::complex<float>> buf ((size_t) frame * 2);
        const int lagMin = std::max (2, (int) (sr / maxHz)), lagMax = std::min (frame - 2, (int) (sr / minHz));
        float top = 0.0f;
        for (int f = 0; f < frames; ++f)
        {
            const float* x = mono.data() + (size_t) f * hop; double e = 0; for (int i = 0; i < frame; ++i) e += (double) x[i] * x[i];
            level[(size_t) f] = (float) std::sqrt (e / frame); top = std::max (top, level[(size_t) f]);
            if (e < 1e-9) continue;
            // autocorrelation through the FFT, then McLeod's normalisation: 1 = perfectly periodic
            for (int i = 0; i < frame; ++i) buf[(size_t) i] = x[i]; for (int i = frame; i < frame * 2; ++i) buf[(size_t) i] = 0.0f;
            fft (buf, false); for (auto& c : buf) c = std::norm (c); fft (buf, true);
            double m = 2.0 * e; float best = 0.0f; int bestLag = -1; bool below = false; float prev2 = 1.0f, prev1 = 1.0f; float firstPeak = 0.0f; int firstLag = -1;
            std::vector<float>& nsdf = scratch(); nsdf.assign ((size_t) lagMax + 2, 0.0f);
            for (int lag = 1; lag <= lagMax + 1; ++lag) { m -= (double) x[lag - 1] * x[lag - 1] + (double) x[frame - lag] * x[frame - lag]; nsdf[(size_t) lag] = m > 1e-12 ? (float) (2.0 * buf[(size_t) lag].real() / (float) (frame * 2) / m) : 0.0f; }
            for (int lag = 2; lag <= lagMax; ++lag) best = std::max (best, lag >= lagMin ? nsdf[(size_t) lag] : 0.0f);
            // the first peak that comes close to the highest one is the period (not a multiple of it)
            for (int lag = 2; lag <= lagMax; ++lag)
            {
                if (nsdf[(size_t) lag] < 0.0f) below = true;
                if (below && lag >= lagMin && nsdf[(size_t) lag] > nsdf[(size_t) lag - 1] && nsdf[(size_t) lag] >= nsdf[(size_t) lag + 1] && nsdf[(size_t) lag] >= 0.9f * best) { firstPeak = nsdf[(size_t) lag]; firstLag = lag; break; }
            }
            (void) prev1; (void) prev2; (void) bestLag;
            if (firstLag < 0) continue;
            const float a = nsdf[(size_t) firstLag - 1], b = nsdf[(size_t) firstLag], c = nsdf[(size_t) firstLag + 1], d = a - 2.0f * b + c, shift = std::abs (d) > 1e-9f ? 0.5f * (a - c) / d : 0.0f;
            const float period = (float) firstLag + std::clamp (shift, -1.0f, 1.0f);
            clear[(size_t) f] = firstPeak; note[(size_t) f] = 69.0f + 12.0f * std::log2 ((float) sr / period / 440.0f);
        }
        if (top <= 0.0f) return out;
        const float floorLin = top * std::pow (10.0f, floorDb / 20.0f);
        // runs of frames that are clear, loud enough and stay on one pitch
        std::vector<ShotCandidate> all; int f = 0;
        while (f < frames)
        {
            if (clear[(size_t) f] < clearEnough || level[(size_t) f] < floorLin) { ++f; continue; }
            int g = f; double sum = 0; std::vector<float> ns;
            while (g < frames && clear[(size_t) g] >= clearEnough && level[(size_t) g] >= floorLin)
            {
                ns.push_back (note[(size_t) g]); auto sorted = ns; std::nth_element (sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
                if (std::abs (note[(size_t) g] - sorted[sorted.size() / 2]) * 100.0f > steadyCents) { ns.pop_back(); break; }      // a new note begins
                if (g > f + 3 && level[(size_t) g] > level[(size_t) g - 2] * 1.8f) { ns.pop_back(); break; }                          // a new attack inside: stop before it
                sum += clear[(size_t) g]; ++g;
            }
            const int count = g - f; const float secs = (float) (count * hop + frame * 0.5) / (float) sr;
            if (count >= 3 && secs >= minSeconds)
            {
                ShotCandidate c; auto sorted = ns; std::sort (sorted.begin(), sorted.end()); c.rootNote = sorted[sorted.size() / 2]; c.clarity = (float) (sum / count);
                // start: walk back to where this note's attack begins (up to 60 ms), so the pluck is in the one-shot
                int s = f * hop; const int back = std::max (0, s - (int) (0.06 * sr)); float quiet = 1e9f; int at = s;
                for (int i = s; i >= back; i -= 16) { float e2 = 0; for (int k = 0; k < 64 && i + k < n; ++k) e2 += mono[(size_t) (i + k)] * mono[(size_t) (i + k)]; if (e2 < quiet) { quiet = e2; at = i; } }
                c.start = zeroNear (mono, at, 64); c.end = std::min (n, (g - 1) * hop + frame * 3 / 4); c.seconds = (float) (c.end - c.start) / (float) sr;
                double lv = 0; for (int k = f; k < g; ++k) lv += level[(size_t) k]; lv /= count;
                // score: clear first, then long enough to be useful (more than a second adds nothing), then loud
                c.score = c.clarity * c.clarity * std::min (1.0f, c.seconds / 0.6f + 0.25f) * (0.5f + 0.5f * (float) std::min (1.0, lv / top));
                makeLoop (mono, sr, c, f * hop, (g - 1) * hop + frame / 2);
                all.push_back (c);
            }
            f = std::max (g, f + 1);
        }
        std::sort (all.begin(), all.end(), [] (const ShotCandidate& a, const ShotCandidate& b) { return a.score > b.score; });
        for (const auto& c : all) { if ((int) out.size() >= maxCount) break; out.push_back (c); }
        return out;
    }

private:
    static std::vector<float>& scratch() { static thread_local std::vector<float> s; return s; }
    static int zeroNear (const std::vector<float>& x, int at, int reach)
    {
        const int n = (int) x.size(); for (int d = 0; d < reach; ++d) for (int sgn : { -1, 1 }) { const int i = at + sgn * d; if (i > 0 && i < n && x[(size_t) i - 1] <= 0.0f && x[(size_t) i] > 0.0f) return i; } return std::clamp (at, 0, n - 1);
    }
    /** A loop inside the steady part: a whole number of periods long, with the end chosen where the wave matches the start best. */
    static void makeLoop (const std::vector<float>& x, double sr, ShotCandidate& c, int steadyFrom, int steadyTo)
    {
        const float period = (float) sr / (440.0f * std::pow (2.0f, (c.rootNote - 69.0f) / 12.0f));
        const int from = steadyFrom + (int) ((steadyTo - steadyFrom) * 0.35f), room = steadyTo - from;
        if ((float) (steadyTo - steadyFrom) / (float) sr < loopFromSeconds || room < (int) (period * 6.0f)) return;
        const int want = std::min (room - (int) period * 2, (int) (0.25 * sr)), cycles = std::max (2, (int) ((float) want / period));
        const int ls = zeroNear (x, from, (int) period + 2), guess = ls + (int) std::lround ((float) cycles * period), win = std::max (16, (int) (period * 2.0f));
        if (guess + win + (int) period >= (int) x.size()) return;
        double bestErr = 1e30; int best = guess;
        for (int e = guess - (int) (period * 0.5f); e <= guess + (int) (period * 0.5f); ++e)
        { double err = 0, en = 0; for (int k = 0; k < win; ++k) { const double d = (double) x[(size_t) (ls + k)] - x[(size_t) (e + k)]; err += d * d; en += (double) x[(size_t) (ls + k)] * x[(size_t) (ls + k)]; } err /= en + 1e-12; if (err < bestErr) { bestErr = err; best = e; } }
        if (bestErr > 0.25) return;                                       // the tone changes too much to loop without a bump
        c.canLoop = true; c.loopStart = ls; c.loopEnd = best;
    }
    static void fft (std::vector<std::complex<float>>& a, bool inverse)
    {
        const size_t n = a.size(); for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[i], a[j]); }
        for (size_t len = 2; len <= n; len <<= 1) { const float ang = (inverse ? 2.0f : -2.0f) * 3.14159265358979f / (float) len; const std::complex<float> wl (std::cos (ang), std::sin (ang)); for (size_t i = 0; i < n; i += len) { std::complex<float> w (1.0f, 0.0f); for (size_t k = 0; k < len / 2; ++k) { const auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; } } }
    }
};

/** The cut piece, ready to play: its own copy of the audio (stereo), its note and its loop. */
struct ShotSound
{
    std::vector<float> l, r; double sr = 44100.0; float rootNote = 60.0f; bool canLoop = false; int loopStart = 0, loopEnd = 0;
    static ShotSound cut (const std::vector<float>& left, const std::vector<float>& right, double sourceRate, const ShotCandidate& c)
    {
        ShotSound s; s.sr = sourceRate; s.rootNote = c.rootNote; const int a = std::max (0, c.start), b = std::min ((int) left.size(), c.end); if (b <= a) return s;
        s.l.assign (left.begin() + a, left.begin() + b); s.r.assign (right.begin() + a, right.begin() + b);
        const int fade = std::min ((int) s.l.size() / 4, (int) (0.012 * sourceRate));                      // the cut end never clicks
        for (int i = 0; i < fade; ++i) { const float g = (float) i / (float) fade; s.l[s.l.size() - 1 - (size_t) i] *= g; s.r[s.r.size() - 1 - (size_t) i] *= g; }
        s.canLoop = c.canLoop && c.loopStart - a > 0 && c.loopEnd - a < (int) s.l.size() - 2; s.loopStart = c.loopStart - a; s.loopEnd = c.loopEnd - a;
        float pk = 0; for (float v : s.l) pk = std::max (pk, std::abs (v)); for (float v : s.r) pk = std::max (pk, std::abs (v));
        if (pk > 1e-6f) { const float g = 0.7f / pk; for (auto& v : s.l) v *= g; for (auto& v : s.r) v *= g; }   // every one-shot comes out at the same healthy level
        return s;
    }
};

class ShotSampler
{
public:
    static constexpr int voices = 16;
    void prepare (double sampleRate) { sr = sampleRate; for (auto& v : voice) v = {}; }
    /** attack / release in ms, tune in semitones (with fraction), loop: hold the note for as long as the key is down. */
    void setParams (float attackMs, float releaseMs, float tuneSemis, bool loopOn, float gainDb)
    {
        aAtt = 1.0f / std::max (1.0f, attackMs * 0.001f * (float) sr); aRel = 1.0f / std::max (1.0f, releaseMs * 0.001f * (float) sr); tune = tuneSemis; loop = loopOn; gain = std::pow (10.0f, gainDb / 20.0f);
    }
    void noteOn (const ShotSound& s, int midiNote, float velocity)
    {
        if (s.l.size() < 8) return; int pick = 0; float lowest = 2.0f;
        for (int i = 0; i < voices; ++i) { if (! voice[i].on) { pick = i; lowest = -1.0f; break; } if (voice[i].amp < lowest) { lowest = voice[i].amp; pick = i; } }
        auto& v = voice[pick]; v = {}; v.on = true; v.held = true; v.note = midiNote; v.vel = 0.25f + 0.75f * velocity;
        v.rate = std::pow (2.0, ((double) midiNote - s.rootNote + tune) / 12.0) * s.sr / sr;
    }
    void noteOff (int midiNote) { for (auto& v : voice) if (v.on && v.held && v.note == midiNote) v.held = false; }
    void allOff() { for (auto& v : voice) v.held = false; }

    void render (const ShotSound& s, float* outL, float* outR, int n)
    {
        const int len = (int) s.l.size(); if (len < 8) return;
        const bool doLoop = loop && s.canLoop; const int ls = s.loopStart, le = s.loopEnd, xf = std::max (8, std::min ((le - ls) / 4, (int) (0.02 * s.sr)));
        for (auto& v : voice)
        {
            if (! v.on) continue;
            for (int i = 0; i < n; ++i)
            {
                if (v.held) v.amp = std::min (1.0f, v.amp + aAtt); else { v.amp -= aRel; if (v.amp <= 0.0f) { v.on = false; break; } }
                if (doLoop && v.pos >= (double) le) v.pos -= (double) (le - ls);
                if (v.pos >= (double) (len - 2)) { v.on = false; break; }
                float a = read (s.l, v.pos), b = read (s.r, v.pos);
                if (doLoop && v.pos > (double) (le - xf))
                {   // the last stretch before the loop end fades into what comes just before the loop start: no bump at the seam
                    const float t = (float) ((v.pos - (double) (le - xf)) / (double) xf); const double q = v.pos - (double) (le - ls);
                    if (q >= 1.0) { a = a * (1.0f - t) + read (s.l, q) * t; b = b * (1.0f - t) + read (s.r, q) * t; }
                }
                const float g = v.amp * v.amp * v.vel * gain; outL[i] += a * g; outR[i] += b * g;
                v.pos += v.rate;
            }
        }
    }
    bool anyPlaying() const { for (const auto& v : voice) if (v.on) return true; return false; }

private:
    struct Voice { bool on = false, held = false; int note = 60; double pos = 0.0, rate = 1.0; float amp = 0.0f, vel = 1.0f; };
    static float read (const std::vector<float>& x, double pos)
    {   // 4-point Hermite: clean when a note is played far from where it was recorded
        const int i = (int) pos, n = (int) x.size(); const float t = (float) (pos - (double) i);
        const float xm = x[(size_t) std::max (0, i - 1)], x0 = x[(size_t) i], x1 = x[(size_t) std::min (n - 1, i + 1)], x2 = x[(size_t) std::min (n - 1, i + 2)];
        const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }
    double sr = 48000.0; Voice voice[voices]; float aAtt = 0.01f, aRel = 0.001f, tune = 0.0f, gain = 1.0f; bool loop = true;
};
