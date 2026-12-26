#pragma once
// ============================================================================
//  Rummelo – the brain: drums in, music out                               v0.1
//
//  It listens to a drum loop and writes chords, an 808 line and a melody for it,
//  on its own initiative. Plain C++ (no JUCE): Tests/RummeloTest.cpp.
//
//  What it takes from the drums:
//    - where kick, snare and hats hit (sixteenth grid), how hard, how late the
//      off-beats are (swing), hat rolls, half-time or backbeat, four on the floor
//    - an 808 or bass inside the loop: its notes give the key
//  What it makes of it:
//    - a mood (dark, hard, sad, dreamy, soul, bounce) unless you name one
//    - chords from a palette that belongs to the mood (colours like b6, bII, 9, 11,
//      maj7#11 - not the four standard loops; those are thrown away and re-rolled)
//    - chord changes that push with the kick (a kick on the "4-and" pulls the next
//      chord forward), chord hits where the kick is and the snare is not
//    - an 808 that sits on the kick, a melody that plays in the gaps the drums leave
//  The same drums give the same idea; "another idea" rolls the dice again.
// ============================================================================
#include "HarmonyBrain.h"
#include <cstdint>
#include <cctype>

namespace Rummelo
{
using Harmony::Note; using Harmony::mod12; using Harmony::noteNames; using Harmony::inWindow;

// ---------------------------------------------------------------- hearing the drums
enum Drum { Kick = 0, Snare, Hat, numDrums };
struct Groove
{
    int bars = 0;
    std::vector<float> hit[numDrums];        // per sixteenth step (bars * 16): 0 = nothing, up to 1 = the hardest hit
    float swing = 0;                         // how late the off-sixteenths are, as a share of a sixteenth (0 .. 0.5)
    float hatsPerBeat = 0, kicksPerBar = 0;
    bool rolls = false, halfTime = false, fourOnFloor = false;
    std::vector<Harmony::Sung> low;          // held low notes (808, bass), in beats
    bool bassHeard = false; int bassNote = -1;       // its most common note (pitch class)
    int steps() const { return bars * 16; }
    bool empty() const { for (int d = 0; d < numDrums; ++d) for (float v : hit[d]) if (v > 0) return false; return true; }
    float at (int drum, int step) const { return step >= 0 && step < (int) hit[drum].size() ? hit[drum][(size_t) step] : 0.0f; }
    uint32_t fingerprint() const
    {
        uint32_t h = 2166136261u;
        for (int d = 0; d < 2; ++d) for (float v : hit[d]) { h ^= v > 0.3f ? 1u : 0u; h *= 16777619u; }
        return h;
    }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    static Biquad make (double fs, double f, bool high, double q = 0.707)
    {
        const double w = 6.283185307179586 * std::min (f, fs * 0.45) / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q), a0 = 1.0 + al; Biquad b;
        if (high) { b.b0 = (1 + c) / 2 / a0; b.b1 = -(1 + c) / a0; b.b2 = b.b0; } else { b.b0 = (1 - c) / 2 / a0; b.b1 = (1 - c) / a0; b.b2 = b.b0; }
        b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0; return b;
    }
    float run (float x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
};

/** Held low notes (808, bass): pitch between about 30 and 130 Hz. Times in seconds. */
inline std::vector<Harmony::Sung> hearLow (const float* x, int n, double sr)
{
    const int dec = std::max (1, (int) std::floor (sr / 4000.0)); const double fs = sr / dec; const int m = n / dec; Harmony::Track tr; if (m < 1000) return {};
    std::vector<float> y ((size_t) m); auto lp1 = Biquad::make (sr, 220.0, false), lp2 = Biquad::make (sr, 220.0, false), hp = Biquad::make (sr, 28.0, true);
    for (int i = 0; i < m; ++i) { float s = 0; for (int k = 0; k < dec; ++k) s = hp.run (lp2.run (lp1.run (x[i * dec + k]))); y[(size_t) i] = s; }
    const int W = (int) (fs * 0.09), tauMin = (int) (fs / 135.0), tauMax = (int) (fs / 29.0), hop = (int) (fs / 100.0); tr.hop = hop / fs; tr.t0 = 0.0;
    std::vector<float> d ((size_t) tauMax + 2);
    for (int pos = 0; pos + W + tauMax + 1 < m; pos += hop)
    {
        Harmony::Frame f; double e = 0; for (int j = 0; j < W; ++j) e += (double) y[(size_t) (pos + j)] * y[(size_t) (pos + j)]; f.rms = (float) std::sqrt (e / W);
        if (f.rms > 1.0e-4f)
        {
            double run = 0; d[0] = 1.0f;
            for (int tau = 1; tau <= tauMax + 1; ++tau) { double s = 0; for (int j = 0; j < W; ++j) { const float v = y[(size_t) (pos + j)] - y[(size_t) (pos + j + tau)]; s += (double) v * v; } run += s; d[(size_t) tau] = run > 0 ? (float) (s * tau / run) : 1.0f; }
            int best = -1;
            for (int tau = tauMin; tau <= tauMax; ++tau) if (d[(size_t) tau] < 0.15f) { while (tau + 1 <= tauMax && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau; best = tau; break; }
            if (best > 0) { const float y0 = d[(size_t) best - 1], y1 = d[(size_t) best], y2 = d[(size_t) best + 1], den = y0 - 2.0f * y1 + y2; const double tau = best + (std::abs (den) > 1.0e-9f ? 0.5 * (y0 - y2) / den : 0.0); f.midi = (float) (69.0 + 12.0 * std::log2 (fs / tau / 440.0)); }
        }
        tr.frames.push_back (f);
    }
    auto notes = Harmony::toNotes (tr, nullptr, 0.14); std::vector<Harmony::Sung> out;
    for (const auto& s : notes) if (s.w > 0.25f) out.push_back (s);
    return out;
}

/** x: the drum loop, starting on the 1, `bars` bars long at `bpm`. */
inline Groove hearDrums (const float* x, int n, double sr, double bpm, int bars)
{
    Groove g; g.bars = bars; for (auto& h : g.hit) h.assign ((size_t) (bars * 16), 0.0f); if (n < 1000 || bars <= 0) return g;
    const int hop = std::max (1, (int) (sr / 400.0)), frames = n / hop; const double beatsPerFrame = hop / sr * bpm / 60.0, stepFrames = 0.25 / beatsPerFrame;
    Biquad lo[2] = { Biquad::make (sr, 110.0, false), Biquad::make (sr, 110.0, false) }, miH = Biquad::make (sr, 300.0, true), miL = Biquad::make (sr, 3000.0, false), hi[2] = { Biquad::make (sr, 6500.0, true), Biquad::make (sr, 6500.0, true) }, knH = Biquad::make (sr, 120.0, true), knL = Biquad::make (sr, 600.0, false);
    std::vector<float> env[4], on[4]; for (auto& e : env) e.assign ((size_t) frames, 0.0f);
    for (int i = 0; i < frames; ++i)
    {
        double a = 0, b = 0, c = 0, d = 0;
        for (int k = 0; k < hop; ++k) { const float s = x[i * hop + k]; a += std::abs (lo[1].run (lo[0].run (s))); b += std::abs (miL.run (miH.run (s))); c += std::abs (hi[1].run (hi[0].run (s))); d += std::abs (knL.run (knH.run (s))); }
        env[0][(size_t) i] = (float) (a / hop); env[1][(size_t) i] = (float) (b / hop); env[2][(size_t) i] = (float) (c / hop); env[3][(size_t) i] = (float) (d / hop);
    }
    float envMax[4] = { 0, 0, 0, 0 }, onMax[4] = { 0, 0, 0, 0 };
    for (int b = 0; b < 4; ++b)
    {
        on[b].assign ((size_t) frames, 0.0f);
        auto before = [&] (int i) { return i >= 0 ? env[b][(size_t) i] : 0.0f; };          // before the loop there is silence: a hit on the very first sample is a hit
        for (int i = 0; i < frames; ++i) { on[b][(size_t) i] = std::max (0.0f, env[b][(size_t) i] - std::max (before (i - 2), before (i - 3))); onMax[b] = std::max (onMax[b], on[b][(size_t) i]); envMax[b] = std::max (envMax[b], env[b][(size_t) i]); }
    }
    struct Peak { int frame; float s; };
    auto peaks = [&] (int b, float thr, double gapSteps)
    {
        std::vector<Peak> p; if (onMax[b] <= 1.0e-7f) return p; const int gap = std::max (2, (int) (gapSteps * stepFrames));
        for (int i = 0; i < frames; ++i)
        {
            const float v = on[b][(size_t) i];
            if (v < thr * onMax[b]) continue;
            bool top = true;
            for (int k = std::max (0, i - gap); k <= std::min (frames - 1, i + gap) && top; ++k) if (on[b][(size_t) k] > v || (k < i && on[b][(size_t) k] >= v)) top = false;
            if (top) p.push_back ({ i, v / onMax[b] });
        }
        return p;
    };
    auto body = [&] (int b, int frame) { const int a = frame + (int) (0.02 * sr / hop), e = std::min (frames, frame + (int) (0.08 * sr / hop)); double s = 0; int c = 0; for (int i = a; i < e; ++i) { s += env[b][(size_t) i]; ++c; } return c > 0 && envMax[b] > 0 ? (float) (s / c / envMax[b]) : 0.0f; };
    // band levels tell which instruments exist at all (a loop without hats must not turn noise into hats)
    const float loud = std::max (envMax[0], std::max (envMax[1], envMax[2]));
    const auto pn = peaks (3, 0.2f, 0.8), ps = peaks (1, 0.25f, 0.8), ph = peaks (2, 0.18f, 0.4);
    const int near = std::max (2, (int) (0.014 * sr / hop)); double devSum = 0; int devN = 0, fast = 0, lastHat = -100000;
    auto put = [&] (int drum, int frame, float s, bool forSwing)
    {
        const double pos = frame * beatsPerFrame * 4.0; const int step = (int) std::lround (pos);
        if (step < 0 || step >= g.steps()) return;
        auto& v = g.hit[drum][(size_t) step]; v = std::max (v, s);
        if (forSwing && (step & 1)) { devSum += pos - step; ++devN; }
    };
    auto level = [&] (int b, int a, int e) { double v = 0; int c = 0; for (int i = std::max (0, a); i < std::min (frames, e); ++i) { v += env[b][(size_t) i]; ++c; } return c > 0 ? (float) (v / c) : 0.0f; };
    auto fr = [&] (double seconds) { return std::max (1, (int) (seconds * sr / hop)); };
    auto isNear = [&] (const std::vector<int>& list, int frame) { for (int f : list) if (std::abs (f - frame) <= near) return true; return false; };
    // do the lows step up here? (a kick does that; a snare over a ringing 808 does not)
    auto lowsStepUp = [&] (int frame) { const float after = level (0, frame + fr (0.01), frame + fr (0.045)); return after > 0.12f * envMax[0] && after > 1.5f * level (0, frame - fr (0.045), frame - fr (0.01)); };
    // snare / clap: a hit in the middle with a noisy tail (the tail is what a kick's click and an 808's overtones do not have)
    std::vector<int> snareFrames, kickFrames;
    if (envMax[1] > 0.06f * loud) for (const auto& p : ps)
        if (body (1, p.frame) >= (lowsStepUp (p.frame) ? 0.22f : 0.12f) && body (2, p.frame) >= 0.08f) { put (Snare, p.frame, p.s, false); snareFrames.push_back (p.frame); }
    // kick: its knock (120-600 Hz). Hats have nothing there, and a held 808 does not move there - only in the deep lows, which
    // swell and beat under a kick and would be taken for more kicks. With a snare on the same spot, only a step up in the lows counts
    if (envMax[0] > 0.06f * loud) for (const auto& p : pn)
    {
        const bool withSnare = isNear (snareFrames, p.frame); float hatRise = 0; for (const auto& h : ph) if (std::abs (h.frame - p.frame) <= near) hatRise = std::max (hatRise, h.s * onMax[2]);
        if (withSnare ? ! lowsStepUp (p.frame) : level (0, p.frame, p.frame + fr (0.045)) < 0.12f * envMax[0]) continue;
        if (p.s * onMax[3] < 0.3f * hatRise && ! lowsStepUp (p.frame)) continue;          // only the little a hat has down there, on top of a ringing 808
        put (Kick, p.frame, p.s, true); kickFrames.push_back (p.frame);
    }
    if (envMax[2] > 0.03f * loud) for (const auto& p : ph)
    {
        if (isNear (snareFrames, p.frame) || (isNear (kickFrames, p.frame) && p.s < 0.45f)) continue;          // the top end of a snare or of a kick's click is not a hat
        put (Hat, p.frame, p.s, true);
        if (p.frame - lastHat < 0.7 * stepFrames) ++fast;
        lastHat = p.frame;
    }
    g.swing = devN >= 4 ? (float) std::clamp (devSum / devN, 0.0, 0.5) : 0.0f; if (g.swing < 0.06f) g.swing = 0.0f;
    g.rolls = fast >= 3;
    float kicks = 0, hats = 0, s8 = 0, s412 = 0; int floorBars = 0;
    for (int b = 0; b < bars; ++b)
    {
        int four = 0;
        for (int s = 0; s < 16; ++s) { kicks += g.at (Kick, b * 16 + s) > 0.3f; hats += g.at (Hat, b * 16 + s) > 0.2f; }
        for (int s : { 0, 4, 8, 12 }) four += g.at (Kick, b * 16 + s) > 0.3f;
        floorBars += four == 4; s8 += g.at (Snare, b * 16 + 8); s412 += 0.5f * (g.at (Snare, b * 16 + 4) + g.at (Snare, b * 16 + 12));
    }
    g.kicksPerBar = kicks / (float) bars; g.hatsPerBeat = hats / (float) (bars * 4); g.fourOnFloor = floorBars * 4 >= bars * 3; g.halfTime = s8 > 0 && s8 > 1.3f * s412;
    g.low = Harmony::toBeats (hearLow (x, n, sr), bpm);
    double total = 0; float byPc[12] {}; for (const auto& s : g.low) { total += s.b - s.a; byPc[mod12 (s.midi)] += (float) (s.b - s.a); }
    g.bassHeard = total >= 2.0; if (g.bassHeard) g.bassNote = (int) (std::max_element (byPc, byPc + 12) - byPc);
    return g;
}

// ---------------------------------------------------------------- what is wanted
enum Mood { Dark = 0, Hard, Sad, Dreamy, Soul, Bounce, numMoods };
static const char* const moodNames[numMoods] = { "Dark", "Hard", "Sad", "Dreamy", "Soul", "Bounce" };
struct Ask
{
    int mood = -1;        // -1: decide from the drums
    int key = -1;         // -1: decide (808 if there is one), else the minor tonic 0..11
    int variation = 0;    // "another idea"
    float wide = 0, busy = 0, tension = 0, high = 0;       // -1 .. 1, from the description
};
/** A few words in English or German ("dark, wide, tension at the end, f# minor") steer the idea. Unknown words are ignored. */
inline Ask understand (const std::string& text, Ask a = {})
{
    std::string t; for (char ch : text) t += (char) std::tolower ((unsigned char) ch);
    auto has = [&] (std::initializer_list<const char*> words) { for (const char* w : words) if (t.find (w) != std::string::npos) return true; return false; };
    if (has ({ "dark", "düster", "duester", "dunkel", "evil", "böse", "boese", "grusel", "horror", "finster", "unheimlich" })) a.mood = Dark;
    if (has ({ "hard", "hart", "aggress", "drill", "brutal", "wütend", "wuetend", "angry", "krieg" })) a.mood = Hard;
    if (has ({ "sad", "traurig", "emotional", "melanchol", "pain", "schmerz", "gefühl", "gefuehl", "herz", "cry" })) a.mood = Sad;
    if (has ({ "dream", "träum", "traeum", "traum", "space", "ambient", "soft", "weich", "cloud", "wolke", "schweb", "float", "ether" })) a.mood = Dreamy;
    if (has ({ "soul", "jazz", "rnb", "r&b", "warm", "smooth", "lofi", "lo-fi", "neo" })) a.mood = Soul;
    if (has ({ "bounc", "happy", "fröhlich", "froehlich", "funk", "club", "party", "dance", "tanz", "hüpf", "huepf" })) a.mood = Bounce;
    if (has ({ "wide", "weit", "breit", "open", "offen", "groß", "gross", "big" })) a.wide = 1;
    if (has ({ "tight", "eng", "close", "klein", "small" })) a.wide = -1;
    if (has ({ "simple", "einfach", "minimal", "wenig", "ruhig", "calm", "sparse", "leer", "space" })) a.busy = -1;
    if (has ({ "busy", "viel", "voll", "komplex", "complex", "bewegung", "movement", "lebendig", "wild" })) a.busy = 1;
    if (has ({ "spannung", "tension", "suspense", "cliff", "offenes ende", "open end", "frage" })) a.tension = 1;
    if (has ({ "hoch", "high", "hell", "bright" })) a.high = 1;
    if (has ({ "tief", "low", "deep" })) a.high = -1;
    // a key: "f# minor", "fm", "c moll", "a dur", "eb major"
    std::vector<std::string> tok; std::string cur; for (char ch : t + " ") { if (std::isalnum ((unsigned char) ch) || ch == '#') cur += ch; else { if (! cur.empty()) tok.push_back (cur); cur.clear(); } }
    for (size_t i = 0; i < tok.size(); ++i)
    {
        const auto& w = tok[i];
        if (w.empty() || w[0] < 'a' || w[0] > 'h') continue;
        static const int base[8] = { 9, 11, 0, 2, 4, 5, 7, 11 }; int pc = base[w[0] - 'a']; size_t p = 1;
        if (p < w.size() && w[p] == '#') { ++pc; ++p; } else if (w.compare (p, 2, "is") == 0 && w.size() > 2) { ++pc; p += 2; } else if (p < w.size() && w[p] == 'b' && w.size() <= 3) { --pc; ++p; }
        const std::string rest = w.substr (p), next = i + 1 < tok.size() ? tok[i + 1] : "";
        const bool minorWord = rest == "m" || rest == "min" || rest == "minor" || rest == "moll" || (rest.empty() && (next == "m" || next == "min" || next == "minor" || next == "moll"));
        const bool majorWord = rest == "maj" || rest == "major" || rest == "dur" || (rest.empty() && (next == "maj" || next == "major" || next == "dur"));
        if (minorWord) a.key = mod12 (pc); else if (majorWord) a.key = mod12 (pc + 9);
    }
    return a;
}

// ---------------------------------------------------------------- the idea
struct ChordDef { int root; std::vector<int> iv; const char* suffix; float weight; int role; };     // role: 0 home, 1 away, 2 tension
inline const std::vector<ChordDef>& palette (int mood)
{
    static const std::vector<ChordDef> p[numMoods] = {
        /* Dark   */ { { 0, { 0, 3, 7, 14 }, "m(add9)", 1.0f, 0 }, { 0, { 0, 3, 7, 8 }, "m(b6)", 0.7f, 0 }, { 1, { 0, 4, 7, 11 }, "maj7", 0.75f, 2 }, { 5, { 0, 3, 7, 9 }, "m6", 0.7f, 1 }, { 7, { 0, 3, 7, 10 }, "m7", 0.55f, 1 }, { 8, { 0, 4, 7, 11 }, "maj7", 0.65f, 1 }, { 10, { 0, 3, 7 }, "m", 0.5f, 1 }, { 7, { 0, 4, 10, 13 }, "7(b9)", 0.4f, 2 } },
        /* Hard   */ { { 0, { 0, 7, 12 }, "5", 1.0f, 0 }, { 0, { 0, 3, 7 }, "m", 0.8f, 0 }, { 8, { 0, 4, 7 }, "", 0.7f, 1 }, { 10, { 0, 7, 12 }, "5", 0.6f, 1 }, { 5, { 0, 3, 7 }, "m", 0.6f, 1 }, { 1, { 0, 4, 7 }, "", 0.65f, 2 }, { 7, { 0, 4, 7 }, "", 0.45f, 2 }, { 3, { 0, 7, 12 }, "5", 0.4f, 1 } },
        /* Sad    */ { { 0, { 0, 3, 7, 10, 14 }, "m9", 1.0f, 0 }, { 8, { 0, 4, 7, 11, 14 }, "maj9", 0.9f, 1 }, { 3, { 0, 4, 7, 11 }, "maj7", 0.7f, 1 }, { 10, { 0, 4, 7, 14 }, "add9", 0.7f, 1 }, { 5, { 0, 3, 7, 10, 14 }, "m9", 0.65f, 1 }, { 7, { 0, 3, 7, 10 }, "m7", 0.5f, 2 }, { 8, { 0, 4, 7, 9, 14 }, "6/9", 0.5f, 1 }, { 2, { 0, 3, 6, 10 }, "m7b5", 0.35f, 2 } },
        /* Dreamy */ { { 0, { 0, 3, 7, 10, 17 }, "m11", 1.0f, 0 }, { 5, { 0, 4, 7, 10, 14 }, "9", 0.8f, 1 }, { 10, { 0, 4, 7, 11 }, "maj7", 0.8f, 1 }, { 3, { 0, 4, 7, 11, 18 }, "maj7#11", 0.75f, 1 }, { 2, { 0, 3, 7, 10 }, "m7", 0.55f, 1 }, { 8, { 0, 4, 7, 11, 14 }, "maj9", 0.5f, 2 }, { 7, { 0, 5, 7, 10 }, "7sus4", 0.5f, 2 } },
        /* Soul   */ { { 0, { 0, 3, 7, 10, 14 }, "m9", 1.0f, 0 }, { 5, { 0, 4, 7, 10, 14 }, "9", 0.85f, 1 }, { 2, { 0, 3, 7, 10 }, "m7", 0.65f, 1 }, { 3, { 0, 4, 7, 11, 14 }, "maj9", 0.7f, 1 }, { 7, { 0, 3, 7, 10, 14 }, "m9", 0.55f, 1 }, { 10, { 0, 4, 10, 14, 21 }, "13", 0.55f, 1 }, { 7, { 0, 4, 10, 15 }, "7#9", 0.45f, 2 }, { 8, { 0, 4, 7, 11 }, "maj7", 0.45f, 1 } },
        /* Bounce */ { { 0, { 0, 3, 7, 10 }, "m7", 1.0f, 0 }, { 10, { 0, 4, 7 }, "", 0.8f, 1 }, { 3, { 0, 4, 7 }, "", 0.7f, 1 }, { 5, { 0, 3, 7, 10 }, "m7", 0.7f, 1 }, { 8, { 0, 4, 7 }, "", 0.6f, 1 }, { 7, { 0, 3, 7 }, "m", 0.5f, 2 }, { 5, { 0, 4, 7, 10 }, "7", 0.4f, 1 } } };
    return p[std::clamp (mood, 0, (int) numMoods - 1)];
}
struct Chord { double start = 0, length = 4; int root = 0, def = 0; std::vector<int> tones; std::string name; bool pushed = false; };
struct Result
{
    bool valid = false; int bars = 0, centre = 0, mood = 0; bool keyFromBass = false, moodFromDrums = true, stabs = false; Groove groove;
    std::vector<Chord> chords; std::vector<Note> chordNotes, bass, melody; std::string story;
    double beats() const { return bars * 4.0; }
};
inline float dice (uint32_t seed, uint32_t a, uint32_t b = 0)          // 0 .. 1, always the same for the same numbers
{
    uint32_t h = seed * 2654435761u ^ (a + 0x9e3779b9u + (seed << 6) + (seed >> 2)); h ^= b * 40503u + 0x85ebca6bu; h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return (float) (h & 0xffffff) / 16777216.0f;
}
inline int moodOf (const Groove& g)
{
    if (g.fourOnFloor) return Bounce;
    if (g.swing >= 0.12f && ! g.rolls) return Soul;
    if (g.halfTime) return (g.rolls || g.hatsPerBeat >= 3.5f) ? Hard : (g.kicksPerBar <= 2.0f ? Dark : Sad);
    return g.kicksPerBar >= 3.0f ? Bounce : (g.hatsPerBeat <= 1.2f ? Dreamy : Sad);
}

inline Result make (const Groove& g, const Ask& ask)
{
    Result R; R.groove = g; R.bars = g.bars; if (g.bars <= 0 || g.empty()) return R;
    const uint32_t seed = g.fingerprint() + 7919u * (uint32_t) ask.variation;
    R.moodFromDrums = ask.mood < 0; R.mood = ask.mood >= 0 ? std::min (ask.mood, (int) numMoods - 1) : moodOf (g);
    static const int likedKeys[12] = { 5, 7, 0, 2, 9, 4, 10, 3, 8, 1, 6, 11 };
    R.keyFromBass = ask.key < 0 && g.bassHeard; R.centre = ask.key >= 0 ? mod12 (ask.key) : (g.bassHeard ? g.bassNote : likedKeys[g.fingerprint() % 12]);
    const auto& P = palette (R.mood); const int c = R.centre, n = g.bars, nc = (int) P.size();
    const bool dorian = R.mood == Dreamy || R.mood == Soul;

    // ---- which chord in which bar: the palette, the phrase (home at the start, away at the end), the 808 if there is one, and the dice
    std::vector<std::array<float, 12>> lowIn ((size_t) n); for (auto& h : lowIn) h.fill (0);
    for (const auto& s : g.low) for (int b = 0; b < n; ++b) lowIn[(size_t) b][(size_t) mod12 (s.midi)] += (float) std::max (0.0, std::min (s.b, (b + 1) * 4.0) - std::max (s.a, b * 4.0));
    auto pcs = [&] (int d) { std::vector<int> t; for (int iv : P[(size_t) d].iv) { const int p = mod12 (c + P[(size_t) d].root + iv); if (std::find (t.begin(), t.end(), p) == t.end()) t.push_back (p); } return t; };
    std::vector<int> path;
    for (int attempt = 0; attempt < 6; ++attempt)
    {
        std::vector<std::vector<float>> U ((size_t) n, std::vector<float> ((size_t) nc, 0.0f));
        for (int b = 0; b < n; ++b) for (int d = 0; d < nc; ++d)
        {
            const auto& cd = P[(size_t) d]; const int ph = b % 4; float u = -cd.weight;
            if (ph == 0) u += cd.role == 0 ? -(b % 8 == 0 ? 0.9f : 0.45f) : 0.35f;
            if (ph == 3 || b == n - 1) u += cd.role == 0 ? 0.6f : (cd.role == 2 ? -0.25f - 0.6f * ask.tension : -0.1f);
            if (ph == 2) u += cd.role == 0 ? 0.3f : 0.0f;
            if (b >= 4 && b % 4 < 2 && ! path.empty()) u += 0.0f;
            u += 0.75f * -std::log (-std::log (std::clamp (dice (seed + (uint32_t) attempt * 101u, (uint32_t) b, (uint32_t) d), 1.0e-6f, 0.999999f))) * -1.0f * 0.6f;      // Gumbel noise: the dice
            float sum = 0; for (float v : lowIn[(size_t) b]) sum += v;
            if (sum > 0.3f) { const auto t = pcs (d); float rootShare = lowIn[(size_t) b][(size_t) mod12 (c + cd.root)] / sum, in = 0; for (int p : t) in += lowIn[(size_t) b][(size_t) p] / sum; u += -1.6f * rootShare - 0.5f * (in - rootShare) + 1.6f * (1.0f - in); }
            U[(size_t) b][(size_t) d] = u;
        }
        auto T = [&] (int i, int j) { if (i == j) return 0.9f; if (P[(size_t) i].root == P[(size_t) j].root) return 0.35f; static const float mv[12] = { 0, -0.2f, -0.12f, -0.15f, -0.15f, -0.2f, 0.1f, -0.15f, -0.15f, -0.15f, -0.12f, -0.2f }; return mv[mod12 (P[(size_t) j].root - P[(size_t) i].root)]; };
        float best = 1.0e9f; std::vector<int> bp;
        for (int s0 = 0; s0 < nc; ++s0)
        {
            std::vector<float> cost ((size_t) nc, 1.0e9f); cost[(size_t) s0] = U[0][(size_t) s0]; std::vector<std::vector<int>> from;
            for (int b = 1; b < n; ++b)
            {
                std::vector<float> nx ((size_t) nc); std::vector<int> fr ((size_t) nc, 0);
                for (int j = 0; j < nc; ++j) { float m = 1.0e9f; for (int i = 0; i < nc; ++i) { float v = cost[(size_t) i] + T (i, j); if (b >= 4 && b % 4 < 2) v += 0.0f; if (v < m) { m = v; fr[(size_t) j] = i; } } nx[(size_t) j] = m + U[(size_t) b][(size_t) j]; }
                cost = nx; from.push_back (fr);
            }
            int e = 0; float m = 1.0e9f; for (int i = 0; i < nc; ++i) { const float v = cost[(size_t) i] + (n > 1 ? T (i, s0) : 0.0f); if (v < m) { m = v; e = i; } }
            if (m < best) { best = m; bp.assign ((size_t) n, 0); int cur = e; for (int b = n - 1; b >= 0; --b) { bp[(size_t) b] = cur; if (b > 0) cur = from[(size_t) b - 1][(size_t) cur]; } }
        }
        path = bp;
        // 8 bars: the second half starts like the first (a form the ear can follow), its end goes its own way
        if (n >= 8) for (int b = 4; b < std::min (n, 6); ++b) path[(size_t) b] = path[(size_t) b - 4];
        // one of the loops everybody uses? roll again
        static const int worn[][4] = { { 0, 8, 3, 10 }, { 0, 10, 8, 10 }, { 0, 8, 10, 0 }, { 0, 5, 8, 7 }, { 0, 3, 10, 5 }, { 0, 10, 8, 7 }, { 8, 10, 0, 0 }, { 0, 0, 8, 10 } };
        bool isWorn = false; if (n >= 4) for (const auto& w : worn) { bool same = true; for (int k = 0; k < 4; ++k) same = same && P[(size_t) path[(size_t) k]].root == w[k] && P[(size_t) path[(size_t) k]].iv.size() <= 3; isWorn = isWorn || same; }
        if (! isWorn || g.bassHeard) break;
    }

    // ---- when the chords change: on the bar line, or pulled forward by a kick just before it
    for (int b = 0; b < n; ++b)
    {
        Chord ch; ch.def = path[(size_t) b]; const auto& cd = P[(size_t) ch.def]; ch.root = mod12 (c + cd.root); ch.tones = pcs (ch.def); ch.name = std::string (noteNames[ch.root]) + cd.suffix; ch.start = b * 4.0;
        if (b > 0 && g.at (Kick, b * 16) < 0.3f && path[(size_t) b] != path[(size_t) b - 1])
        {
            if (g.at (Kick, b * 16 - 2) >= 0.4f) { ch.start -= 0.5; ch.pushed = true; } else if (g.at (Kick, b * 16 - 1) >= 0.4f) { ch.start -= 0.25; ch.pushed = true; }
        }
        R.chords.push_back (ch);
    }
    for (size_t i = 0; i < R.chords.size(); ++i) R.chords[i].length = (i + 1 < R.chords.size() ? R.chords[i + 1].start : n * 4.0) - R.chords[i].start;
    auto chordAt = [&] (double beat) -> const Chord& { const Chord* r = &R.chords.front(); for (const auto& ch : R.chords) if (beat >= ch.start - 1.0e-9) r = &ch; return *r; };

    // ---- chords: voices stay where they are when the next chord has the same note; hits follow the kick and leave the snare alone
    R.stabs = ask.busy > 0 || (! (ask.busy < 0) && (R.mood == Soul || R.mood == Bounce || (R.mood == Hard && g.kicksPerBar >= 2.5f)));
    const int lowWin = 48 + (ask.high > 0 ? 12 : 0), midWin = 55 + (ask.high > 0 ? 12 : (ask.high < 0 ? -5 : 0));
    auto voicing = [&] (const Chord& ch)
    {
        const auto& cd = P[(size_t) ch.def]; std::vector<int> v { inWindow (ch.root, lowWin) }; int k = 0;
        for (int iv : cd.iv)
        {
            if (iv == 0) continue;
            const int pc = mod12 (ch.root + iv); int p = inWindow (pc, iv >= 12 ? midWin + 7 : midWin);
            if (ask.wide > 0 && (k++ & 1)) p += 12;
            if (ask.wide < 0 && iv >= 12) p -= 12;
            if (std::find (v.begin(), v.end(), p) == v.end()) v.push_back (p);
        }
        std::sort (v.begin(), v.end()); return v;
    };
    for (const auto& ch : R.chords)
    {
        const auto v = voicing (ch); std::vector<std::pair<double, float>> hits { { ch.start, 0.72f } };
        if (R.stabs)
        {
            const int s0 = (int) std::lround (ch.start * 4.0), s1 = (int) std::lround ((ch.start + ch.length) * 4.0); int last = s0, count = 1;
            for (int s = s0 + 1; s < s1 && count < 4 * std::max (1, (int) std::lround (ch.length / 4.0)); ++s)
                if (g.at (Kick, s) >= 0.35f && g.at (Snare, s) < 0.3f && s - last >= 2) { hits.push_back ({ s * 0.25, 0.5f + 0.25f * g.at (Kick, s) }); last = s; ++count; }
        }
        for (size_t i = 0; i < hits.size(); ++i)
        {
            const double end = i + 1 < hits.size() ? hits[i + 1].first : ch.start + ch.length; double len = end - hits[i].first;
            if (R.stabs) len = (R.mood == Bounce || R.mood == Hard) ? std::min (len * 0.9, 0.5) : len * 0.85;
            for (size_t k = 0; k < v.size(); ++k) R.chordNotes.push_back ({ hits[i].first, std::max (0.2, len), v[k], hits[i].second * (k == 0 ? 1.0f : 0.9f) });
        }
    }

    // ---- 808: on every kick, the root of the chord that sounds there; now and then the last kick of a bar jumps
    std::vector<int> kickSteps; for (int s = 0; s < g.steps(); ++s) if (g.at (Kick, s) >= 0.3f) kickSteps.push_back (s);
    if (kickSteps.empty()) for (const auto& ch : R.chords) R.bass.push_back ({ ch.start, ch.length * 0.95, inWindow (ch.root, 29), 0.85f });
    for (size_t i = 0; i < kickSteps.size(); ++i)
    {
        const int s = kickSteps[i]; const double at = s * 0.25, next = i + 1 < kickSteps.size() ? kickSteps[i + 1] * 0.25 : n * 4.0; const auto& ch = chordAt (at); int p = inWindow (ch.root, 29);
        const bool lastOfBar = i + 1 >= kickSteps.size() || kickSteps[i + 1] / 16 != s / 16;
        if (lastOfBar && s % 16 >= 8 && dice (seed, 500u + (uint32_t) (s / 16)) < 0.4f) { const float d = dice (seed, 600u + (uint32_t) (s / 16)); p += d < 0.5f ? 12 : 7; if (p > 43) p -= 12; }
        R.bass.push_back ({ at, std::clamp ((next - at) * 0.95, 0.24, 2.0), p, 0.6f + 0.3f * g.at (Kick, s) });
    }

    // ---- melody: it plays where the drums leave room; a two-bar figure that comes back, pitches follow the chord of the moment
    static const int aeolian[7] = { 0, 2, 3, 5, 7, 8, 10 }, dor[7] = { 0, 2, 3, 5, 7, 9, 10 }, penta[5] = { 0, 3, 5, 7, 10 };
    std::vector<int> scale; if (R.mood == Hard || R.mood == Bounce) for (int s : penta) scale.push_back (mod12 (c + s)); else for (int s : (dorian ? dor : aeolian)) scale.push_back (mod12 (c + s));
    const int want = std::clamp ((R.mood == Dark || R.mood == Dreamy ? 3 : (R.mood == Sad ? 4 : 5)) + (int) std::lround (ask.busy * 1.5f), 2, 7); const int top = 76 + (ask.high > 0 ? 7 : (ask.high < 0 ? -7 : 0));
    std::vector<std::vector<int>> figure (2);
    for (int m = 0; m < 2; ++m)
    {
        std::vector<std::pair<float, int>> cand;
        for (int s = 0; s < 16; ++s)
        {
            float room = 1.0f, hat = 0; int count = 0;
            for (int b = m; b < n; b += 2) { room -= 0.6f * g.at (Kick, b * 16 + s) + 0.8f * g.at (Snare, b * 16 + s); hat += g.at (Hat, b * 16 + s); ++count; }
            float w = std::max (0.05f, room / 1.0f) * (0.5f + hat / (float) std::max (1, count)) * ((s & 1) ? 0.6f : 1.0f) * (s == 0 ? 1.6f : 1.0f);
            cand.push_back ({ w * (0.4f + dice (seed, 900u + (uint32_t) m, (uint32_t) s)), s });
        }
        std::sort (cand.begin(), cand.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& cnd : cand) { bool ok = (int) figure[(size_t) m].size() < want; for (int s : figure[(size_t) m]) if (std::abs (s - cnd.second) < 2) ok = false; if (ok) figure[(size_t) m].push_back (cnd.second); }
        std::sort (figure[(size_t) m].begin(), figure[(size_t) m].end());
    }
    int prev = -1;
    for (int b = 0; b < n; ++b)
    {
        auto steps = figure[(size_t) (b & 1)]; if (b == n - 1 && steps.size() > 2) steps.pop_back();          // the last bar breathes
        for (size_t i = 0; i < steps.size(); ++i)
        {
            const double at = b * 4.0 + steps[i] * 0.25, next = i + 1 < steps.size() ? b * 4.0 + steps[i + 1] * 0.25 : (b + 1) * 4.0; const auto& ch = chordAt (at);
            const double len = std::min (next - at, (R.mood == Dreamy || R.mood == Dark || R.mood == Sad) ? 2.0 : 1.0) * 0.92; const bool strong = i == 0 || len >= 0.9;
            const uint32_t k = (uint32_t) ((b & 1) * 16 + (int) i);          // the same dice for bar 1 and 3, 2 and 4: the figure returns
            int best = -1; float bestCost = 1.0e9f;
            for (int p = top - 9; p <= top + 9; ++p)
            {
                const int pc = mod12 (p); const bool tone = std::find (ch.tones.begin(), ch.tones.end(), pc) != ch.tones.end(), inScale = std::find (scale.begin(), scale.end(), pc) != scale.end();
                if (! tone && ! inScale) continue;
                bool rub = false; for (int t : ch.tones) if (mod12 (pc - t) == 1) rub = true;
                float cost = (tone ? 0.0f : (strong ? 1.4f : 0.35f)) + (rub && ! tone ? 1.5f : 0.0f) + 1.1f * dice (seed, 1000u + k, (uint32_t) p);
                if (prev >= 0) { const int d = std::abs (p - prev); cost += d == 0 ? 0.5f : (d <= 2 ? 0.0f : (d <= 5 ? 0.25f : 0.25f + 0.12f * (float) (d - 5))); } else cost += 0.05f * (float) std::abs (p - top);
                cost += 0.03f * (float) std::abs (p - top);
                if (cost < bestCost) { bestCost = cost; best = p; }
            }
            if (best < 0) continue;
            prev = best; R.melody.push_back ({ at, std::max (0.2, len), best, strong ? 0.78f : 0.62f });
        }
    }

    // ---- what it heard and what it made of it, in one line
    std::string s = g.fourOnFloor ? "Four on the floor" : (g.halfTime ? "Half-time groove" : "Backbeat groove");
    s += ", " + std::to_string ((int) std::lround (g.kicksPerBar)) + (std::lround (g.kicksPerBar) == 1 ? " kick" : " kicks") + " a bar";
    s += g.hatsPerBeat < 0.3f ? ", no hats" : (g.hatsPerBeat >= 3.0f ? ", hats in sixteenths" : (g.hatsPerBeat >= 1.5f ? ", hats in eighths" : ", few hats")); if (g.rolls) s += " with rolls";
    if (g.swing > 0) s += ", swing " + std::to_string ((int) std::lround (g.swing * 100.0f)) + " %";
    s += ". "; s += R.keyFromBass ? std::string ("Your 808 sits on ") + noteNames[c] + ": " + noteNames[c] + " minor. " : (ask.key >= 0 ? std::string (noteNames[c]) + " minor as you said. " : std::string ("No bass in there, so I picked ") + noteNames[c] + " minor. ");
    s += std::string (R.moodFromDrums ? "It feels " : "You asked for ") + moodNames[R.mood] + ".";
    int pushed = 0; for (const auto& ch : R.chords) pushed += ch.pushed; if (pushed > 0) s += " " + std::to_string (pushed) + (pushed == 1 ? " chord comes early with the kick." : " chords come early with the kick.");
    R.story = s; R.valid = true; return R;
}
}
