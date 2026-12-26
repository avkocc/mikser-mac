#pragma once
// ============================================================================
//  Harmony – the musical brain                                            v0.1
//
//  You sing, it answers with chords, an 808 line and harmony voices that fit.
//  Plain C++ (no JUCE) so it can be tested offline: Tests/HarmonyTest.cpp.
//
//  How it thinks:
//    1. listens: pitch of the voice (YIN), turned into notes; glides between two
//       notes count less than notes that are held
//    2. key: which scales hold what was sung, with a confidence. A voice that sings
//       only a few notes fits several scales - then it says so instead of guessing
//    3. chords, bar by bar: every chord is checked against the notes sung in that bar.
//       A sung note a semitone next to a chord note is friction and is avoided; where the
//       third would rub it takes an open chord (sus2 / sus4). The order of the chords
//       follows the phrase: home on bars 1-2, movement on bars 3-4
//    4. voices: chords with held common notes, 808 on the roots, harmony voices
//       a third / sixth around the sung line, and the sung line itself, cleaned up
// ============================================================================
#include <vector>
#include <array>
#include <string>
#include <cmath>
#include <algorithm>
#include <numeric>
#include <complex>

namespace Harmony
{
static const char* const noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
inline int mod12 (int v) { return ((v % 12) + 12) % 12; }

struct Note { double start = 0, length = 0; int pitch = 60; float vel = 0.7f; };          // beats
struct Sung { double a = 0, b = 0; int midi = 60; float w = 1.0f; };                       // beats (or seconds before toBeats), w = how much it counts

// ---------------------------------------------------------------- 1. listening
struct Frame { float midi = -1.0f, rms = 0.0f; };          // midi < 0: no pitch here
struct Track { std::vector<Frame> frames; double hop = 0.0116, t0 = 0.016; };

/** Pitch of a single voice, about 86 readings per second (YIN on a 16 kHz copy). */
inline Track trackPitch (const float* x, int n, double sr, float sure = 0.2f, float maybe = 0.45f)
{
    Track tr; if (n <= 0 || sr < 8000.0) return tr;
    const int dec = std::max (1, (int) std::floor (sr / 16000.0)); const double fs = sr / dec; const int m = n / dec;
    std::vector<float> y ((size_t) m); float hp = 0.0f; const float a = 1.0f - std::exp (-6.2831853f * 60.0f / (float) fs);
    for (int i = 0; i < m; ++i) { float s = 0; for (int k = 0; k < dec; ++k) s += x[i * dec + k]; s /= (float) dec; hp += (s - hp) * a; y[(size_t) i] = s - hp; }
    const int W = (int) (fs * 0.032), tauMin = std::max (2, (int) (fs / 1000.0)), tauMax = (int) (fs / 75.0), hop = std::max (1, (int) (fs / 86.0));
    tr.hop = hop / fs; tr.t0 = 0.5 * W / fs;
    std::vector<float> d ((size_t) tauMax + 2);
    for (int pos = 0; pos + W + tauMax + 1 < m; pos += hop)
    {
        Frame f; double e = 0; for (int j = 0; j < W; ++j) e += (double) y[(size_t) (pos + j)] * y[(size_t) (pos + j)]; f.rms = (float) std::sqrt (e / W);
        if (f.rms > 1.0e-4f)
        {
            double run = 0; d[0] = 1.0f;
            for (int tau = 1; tau <= tauMax + 1; ++tau)
            {
                double s = 0; const float* p = y.data() + pos; const float* q = p + tau;
                for (int j = 0; j < W; ++j) { const float v = p[j] - q[j]; s += (double) v * v; }
                run += s; d[(size_t) tau] = run > 0 ? (float) (s * tau / run) : 1.0f;
            }
            int best = -1;
            for (int tau = tauMin; tau <= tauMax; ++tau) if (d[(size_t) tau] < sure) { while (tau + 1 <= tauMax && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau; best = tau; break; }
            if (best < 0) { best = tauMin; for (int tau = tauMin; tau <= tauMax; ++tau) if (d[(size_t) tau] < d[(size_t) best]) best = tau; if (d[(size_t) best] > maybe) best = -1; }
            if (best > 0)
            {
                const float y0 = d[(size_t) best - 1], y1 = d[(size_t) best], y2 = d[(size_t) best + 1]; const float den = y0 - 2.0f * y1 + y2;
                const double tau = best + (std::abs (den) > 1.0e-9f ? 0.5 * (y0 - y2) / den : 0.0);
                f.midi = (float) (69.0 + 12.0 * std::log2 (fs / tau / 440.0));
            }
        }
        tr.frames.push_back (f);
    }
    return tr;
}

/** Readings -> notes (times in seconds). tuneCents: how far the singer sits from 440 Hz tuning. */
inline std::vector<Sung> toNotes (const Track& tr, float* tuneCents = nullptr, double minLen = 0.09)
{
    std::vector<Sung> out; const int n = (int) tr.frames.size(); if (n < 10) return out;
    std::vector<float> lv; lv.reserve ((size_t) n); for (const auto& f : tr.frames) lv.push_back (f.rms);
    std::nth_element (lv.begin(), lv.begin() + (n * 98) / 100, lv.end()); const float gate = 0.04f * lv[(size_t) ((n * 98) / 100)];
    std::complex<double> z (0, 0); int voiced = 0;
    for (const auto& f : tr.frames) if (f.midi > 0 && f.rms > gate) { z += std::polar (1.0, 6.283185307179586 * f.midi); ++voiced; }
    if (voiced < 10) return out;
    const double tune = std::arg (z) / 6.283185307179586; if (tuneCents != nullptr) *tuneCents = (float) (tune * 100.0);
    std::vector<int> q ((size_t) n, -1), qf;
    for (int i = 0; i < n; ++i) if (tr.frames[(size_t) i].midi > 0 && tr.frames[(size_t) i].rms > gate) q[(size_t) i] = (int) std::lround (tr.frames[(size_t) i].midi - tune);
    qf = q;
    for (int i = 0; i < n; ++i)            // the most common reading of the 7 around it: single wrong readings go
    {
        if (q[(size_t) i] < 0) continue;
        int bestV = q[(size_t) i], bestC = 0;
        for (int a = std::max (0, i - 3); a <= std::min (n - 1, i + 3); ++a)
        {
            if (q[(size_t) a] < 0) continue;
            int c = 0;
            for (int b = std::max (0, i - 3); b <= std::min (n - 1, i + 3); ++b) if (q[(size_t) b] == q[(size_t) a]) ++c;
            if (c > bestC || (c == bestC && q[(size_t) a] < bestV)) { bestC = c; bestV = q[(size_t) a]; }
        }
        qf[(size_t) i] = bestV;
    }
    struct Raw { double a, b; int midi; float amp, stab; }; std::vector<Raw> raw;
    for (int i = 0; i < n;)
    {
        if (qf[(size_t) i] < 0) { ++i; continue; }
        int j = i; while (j < n && qf[(size_t) j] == qf[(size_t) i]) ++j;
        if ((j - i) * tr.hop >= minLen)
        {
            double amp = 0, dev = 0; int c = 0; float first = 0, last = 0;
            for (int k = i; k < j; ++k)
            {
                amp += tr.frames[(size_t) k].rms;
                if (tr.frames[(size_t) k].midi > 0) { const float v = (float) (tr.frames[(size_t) k].midi - tune); if (c == 0) first = v; last = v; dev += std::abs (v - (float) qf[(size_t) i]); ++c; }
            }
            const float meanDev = c > 0 ? (float) (dev / c) : 0.5f;
            const float stab = std::max (0.1f, 1.0f - 2.2f * meanDev) * (c > 1 && std::abs (last - first) > 0.7f ? 0.5f : 1.0f);
            raw.push_back ({ tr.t0 + i * tr.hop, tr.t0 + j * tr.hop, qf[(size_t) i], (float) (amp / (j - i)), stab });
        }
        i = j;
    }
    if (raw.empty()) return out;
    std::vector<float> amps; for (const auto& r : raw) amps.push_back (r.amp);
    std::nth_element (amps.begin(), amps.begin() + (long) amps.size() / 2, amps.end()); const float med = std::max (1.0e-6f, amps[amps.size() / 2]);
    // a short note more than an octave-ish away from where the voice is: the reading slipped an octave, fold it back
    std::vector<int> ps; for (const auto& r : raw) ps.push_back (r.midi);
    std::nth_element (ps.begin(), ps.begin() + (long) ps.size() / 2, ps.end()); const int centre = ps[ps.size() / 2];
    for (auto& r : raw) if (r.b - r.a < 0.3) { while (r.midi - centre > 9) r.midi -= 12; while (centre - r.midi > 9) r.midi += 12; }
    for (const auto& r : raw) out.push_back ({ r.a, r.b, r.midi, (r.amp / med) * r.stab * r.stab });
    return out;
}
inline std::vector<Sung> toBeats (std::vector<Sung> notes, double bpm, double oneSeconds = 0.0)
{
    const double B = 60.0 / bpm; for (auto& s : notes) { s.a = (s.a - oneSeconds) / B; s.b = (s.b - oneSeconds) / B; } return notes;
}

// ---------------------------------------------------------------- 2. key
struct Scale { float p = 0; int majorTonic = 0; int minorTonic() const { return mod12 (majorTonic + 9); }
               std::string name() const { return std::string (noteNames[minorTonic()]) + " Minor / " + noteNames[majorTonic] + " Major"; } };
struct KeyInfo { std::array<float, 12> hist {}; std::vector<Scale> scales; std::vector<int> fits; bool enough = false; };     // scales: most likely first; fits: major tonics of every scale that holds the sung notes

inline std::array<float, 12> pcHist (const std::vector<Sung>& nb)
{
    std::array<float, 12> h {}; float sum = 0;
    for (const auto& s : nb) { const float g = (float) (s.b - s.a) * std::sqrt (std::max (0.0f, s.w)); h[(size_t) mod12 (s.midi)] += g; sum += g; }
    if (sum > 0) for (auto& v : h) v /= sum;
    return h;
}
inline KeyInfo findKey (const std::vector<Sung>& nb)
{
    static const float kk[2][12] = { { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f }, { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f } };
    static const int sc[2][7] = { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 } };
    KeyInfo k; k.hist = pcHist (nb); const auto& h = k.hist;
    double total = 0; for (const auto& s : nb) total += s.b - s.a; k.enough = total >= 4.0;
    float score[24]; float best = -1.0e9f; const float hm = 1.0f / 12.0f;
    for (int t = 0; t < 12; ++t) for (int mo = 0; mo < 2; ++mo)
    {
        double pm = 0; for (int i = 0; i < 12; ++i) pm += kk[mo][i]; pm /= 12.0;
        double num = 0, da = 0, db = 0; for (int i = 0; i < 12; ++i) { const double a = kk[mo][mod12 (i - t)] - pm, b = h[(size_t) i] - hm; num += a * b; da += a * a; db += b * b; }
        const float r = (da > 0 && db > 0) ? (float) (num / std::sqrt (da * db)) : 0.0f;
        float in = 0; for (int i = 0; i < 7; ++i) in += h[(size_t) mod12 (t + sc[mo][i])];
        score[t * 2 + mo] = r + 4.0f * (in - 1.0f); best = std::max (best, score[t * 2 + mo]);
    }
    float sum = 0, p[24]; for (int i = 0; i < 24; ++i) { p[i] = std::exp ((score[i] - best) / 0.2f); sum += p[i]; }
    float byMajor[12] {}; for (int t = 0; t < 12; ++t) { byMajor[t] += p[t * 2] / sum; byMajor[mod12 (t + 3)] += p[t * 2 + 1] / sum; }
    for (int t = 0; t < 12; ++t) k.scales.push_back ({ byMajor[t], t });
    std::stable_sort (k.scales.begin(), k.scales.end(), [] (const Scale& a, const Scale& b) { return a.p > b.p; });
    float in[12], mx = 0; for (int t = 0; t < 12; ++t) { in[t] = 0; for (int i = 0; i < 7; ++i) in[t] += h[(size_t) mod12 (t + sc[0][i])]; mx = std::max (mx, in[t]); }
    for (const auto& s : k.scales) if (in[s.majorTonic] >= mx - 0.04f) k.fits.push_back (s.majorTonic);
    return k;
}

// ---------------------------------------------------------------- 3. chords
enum Style { Dark = 0, Emotional, Simple, numStyles };
enum { numDeg = 8, numVar = 3 };                                           // variants: triad, sus2, sus4
struct Deg { const char* roman; int root; bool minor; };
static const Deg degs[numDeg] = { { "i", 0, true }, { "iv", 5, true }, { "v", 7, true }, { "VI", 8, false }, { "VII", 10, false }, { "III", 3, false }, { "bII", 1, false }, { "V", 7, false } };
struct StyleDef
{
    float colour[numDeg];            // how much the style likes each chord (below -9: not used)
    float same, move, sus; int barsPerChord; float first[numDeg], last[numDeg]; bool extensions;
    std::vector<std::pair<double, double>> bass;      // 808 hits inside a bar: start, length (beats)
};
inline const StyleDef& styleDef (int s)
{
    static const StyleDef defs[numStyles] = {
        { { 0.9f, 0.55f, 0.5f, 0.5f, 0.3f, 0.2f, 0.15f, -99 }, 0.15f, 0.45f, 0.12f, 1, { 0.4f, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0.15f, 0.2f, 0, 0.15f, 0, 0, 0 }, false, { { 0, 1.25 }, { 1.5, 0.75 }, { 2.5, 1.0 } } },
        { { 0.6f, 0.45f, 0.3f, 1.0f, 0.8f, 0.85f, -99, 0.15f }, 0.6f, 0.0f, 0.3f, 1, { 0.2f, 0, 0, 0.25f, 0, 0, 0, 0 }, { 0, 0, 0.15f, 0, 0.25f, 0, 0, 0.2f }, true, { { 0, 1.5 }, { 2.5, 1.25 } } },
        { { 0.9f, 0.4f, 0.3f, 0.6f, 0.45f, 0.2f, -99, -99 }, 0.35f, 0.3f, 0.12f, 2, { 0.4f, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 0 }, false, { { 0, 2.5 }, { 3, 0.75 } } } };
    return defs[std::clamp (s, 0, (int) numStyles - 1)];
}
inline std::array<int, 3> chordTones (int centre, int deg, int var)
{
    const int r = mod12 (centre + degs[deg].root); const int third = var == 1 ? 2 : (var == 2 ? 5 : (degs[deg].minor ? 3 : 4));
    return { r, mod12 (r + third), mod12 (r + 7) };
}
inline std::string chordName (int centre, int deg, int var)
{
    return std::string (noteNames[mod12 (centre + degs[deg].root)]) + (var == 1 ? "sus2" : (var == 2 ? "sus4" : (degs[deg].minor ? "m" : "")));
}
inline bool inMinor (int centre, int pc) { static const int sc[7] = { 0, 2, 3, 5, 7, 8, 10 }; const int d = mod12 (pc - centre); for (int s : sc) if (s == d) return true; return false; }

/** What was sung in each bar: weight per pitch class. Long notes and notes on the beat count more. */
inline std::vector<std::array<float, 12>> barHist (const std::vector<Sung>& nb, int bars)
{
    std::vector<std::array<float, 12>> H ((size_t) bars); for (auto& h : H) h.fill (0.0f);
    for (const auto& s : nb)
    {
        double x = s.a; bool first = true;
        while (x < s.b - 1.0e-6)
        {
            const int k = (int) std::floor (x / 4.0); const double e = std::min (s.b, (k + 1) * 4.0);
            if (k >= 0 && k < bars)
            {
                float g = (float) (e - x) * std::sqrt (std::max (0.0f, s.w));
                if (s.b - s.a >= 1.0) g *= 1.4f;
                if (first && std::abs (s.a - std::round (s.a)) < 0.13) g *= 1.25f;
                H[(size_t) k][(size_t) mod12 (s.midi)] += g;
            }
            x = e; first = false;
        }
    }
    return H;
}
/** friction: 0 = nothing rubs, 1 = everything sung sits a semitone above a chord note. cover: share of the singing that is a chord note. */
inline void fit (const std::array<float, 12>& h, const std::array<int, 3>& tn, float& friction, float& cover)
{
    static const float clash[12] = { 0, 1.0f, 0.12f, 0, 0, 0, 0.35f, 0, 0, 0, 0.12f, 0.7f };
    float sum = 0, f = 0, c = 0;
    for (int p = 0; p < 12; ++p)
    {
        const float v = h[(size_t) p]; if (v <= 0) continue; sum += v;
        if (p == tn[0] || p == tn[1] || p == tn[2]) { c += v; continue; }
        float worst = 0; for (int t : tn) worst = std::max (worst, clash[mod12 (p - t)]); f += v * worst;
    }
    friction = sum > 0 ? f / sum : 0.0f; cover = sum > 0 ? c / sum : 0.0f;
}

struct Chord
{
    int bar = 0, bars = 1, deg = 0, var = 0; std::array<int, 3> tones {}; std::string name; int extension = -1;      // extension: extra pitch class (7th / 9th) or -1
    float friction = 0, cover = 0; bool sung = false; std::array<float, 12> h {};
    std::vector<int> alternatives;                 // other chords that fit this bar, best first (deg * numVar + var)
};
/** How many beats of singing each bar holds. */
inline std::vector<float> barSung (const std::vector<Sung>& nb, int bars)
{
    std::vector<float> d ((size_t) bars, 0.0f);
    for (const auto& s : nb) for (int k = 0; k < bars; ++k) d[(size_t) k] += (float) std::max (0.0, std::min (s.b, (k + 1) * 4.0) - std::max (s.a, k * 4.0));
    return d;
}
/** picks: per chord slot -1 (decide yourself) or deg * numVar + var (the user wants this one). sungBeats: from barSung(). */
inline std::vector<Chord> progression (const std::vector<std::array<float, 12>>& H, int centre, int style, const std::vector<int>& picks = {}, const std::vector<float>& sungBeats = {})
{
    const auto& S = styleDef (style); const int per = S.barsPerChord, n = ((int) H.size() + per - 1) / per; std::vector<Chord> out; if (n <= 0) return out;
    std::vector<std::array<float, 12>> Hs ((size_t) n); std::vector<float> vol ((size_t) n, 0.0f); float volMax = 0;
    for (int b = 0; b < n; ++b) { Hs[(size_t) b].fill (0); for (int k = b * per; k < std::min ((int) H.size(), (b + 1) * per); ++k) for (int p = 0; p < 12; ++p) Hs[(size_t) b][(size_t) p] += H[(size_t) k][(size_t) p]; for (float v : Hs[(size_t) b]) vol[(size_t) b] += v; volMax = std::max (volMax, vol[(size_t) b]); }
    auto active = [&] (int b) { if (sungBeats.empty()) return vol[(size_t) b] > 0.15f * std::max (volMax, 1.0e-9f); float d = 0; for (int k = b * per; k < std::min ((int) sungBeats.size(), (b + 1) * per); ++k) d += sungBeats[(size_t) k]; return d >= 0.35f && vol[(size_t) b] > 0.0f; };
    const float big = 1.0e6f;
    std::vector<std::array<float, numDeg>> U ((size_t) n); std::vector<std::array<int, numDeg>> V ((size_t) n); std::vector<std::vector<std::pair<float, int>>> ranked ((size_t) n);
    for (int b = 0; b < n; ++b)
    {
        const bool act = active (b); const int pos = b * per, ph = pos % 4; const int forced = b < (int) picks.size() ? picks[(size_t) b] : -1;
        for (int d = 0; d < numDeg; ++d)
        {
            U[(size_t) b][(size_t) d] = big; V[(size_t) b][(size_t) d] = 0; if (S.colour[d] < -9.0f) continue;
            float pos0 = -S.colour[d];
            if (ph == 0) pos0 -= S.first[d] * (pos % 8 == 0 ? 1.0f : 0.6f);
            if (d == 0 && ph == 2) pos0 += S.move * 0.55f;
            if (d == 0 && ph == 3) pos0 += S.move;
            if (b == n - 1) pos0 -= S.last[d];
            for (int v = 0; v < numVar; ++v)
            {
                const auto tn = chordTones (centre, d, v); if (v > 0 && ! inMinor (centre, tn[1])) continue;
                float f = 0, c = 0; if (act) fit (Hs[(size_t) b], tn, f, c);
                if (! act && v > 0) continue;
                const float e = (act ? 2.6f * f - c + (v > 0 ? S.sus : 0.0f) : 0.0f) + pos0;
                ranked[(size_t) b].push_back ({ e, d * numVar + v });
                if (forced >= 0) { if (forced == d * numVar + v) { U[(size_t) b][(size_t) d] = e - 100.0f; V[(size_t) b][(size_t) d] = v; } continue; }
                if (e < U[(size_t) b][(size_t) d]) { U[(size_t) b][(size_t) d] = e; V[(size_t) b][(size_t) d] = v; }
            }
        }
        std::sort (ranked[(size_t) b].begin(), ranked[(size_t) b].end());
    }
    auto T = [&] (int i, int j) { if (i == j) return S.same; static const float mv[12] = { 0, -0.02f, -0.12f, -0.15f, -0.15f, -0.25f, 0.3f, -0.2f, -0.15f, -0.15f, -0.12f, -0.02f }; return mv[mod12 (degs[j].root - degs[i].root)]; };
    float bestCost = 1.0e9f; std::vector<int> bestPath;
    for (int s0 = 0; s0 < numDeg; ++s0)
    {
        if (U[0][(size_t) s0] >= big) continue;
        std::array<float, numDeg> c; c.fill (1.0e9f); c[(size_t) s0] = U[0][(size_t) s0]; std::vector<std::array<int, numDeg>> bp;
        for (int b = 1; b < n; ++b)
        {
            std::array<float, numDeg> nc; std::array<int, numDeg> from {};
            for (int j = 0; j < numDeg; ++j) { float m = 1.0e9f; int arg = 0; for (int i = 0; i < numDeg; ++i) { const float v = c[(size_t) i] + T (i, j); if (v < m) { m = v; arg = i; } } nc[(size_t) j] = m + U[(size_t) b][(size_t) j]; from[(size_t) j] = arg; }
            c = nc; bp.push_back (from);
        }
        int e = 0; float m = 1.0e9f; for (int i = 0; i < numDeg; ++i) { const float v = c[(size_t) i] + (n > 1 ? T (i, s0) : 0.0f); if (v < m) { m = v; e = i; } }
        if (m < bestCost) { bestCost = m; bestPath.assign ((size_t) n, 0); int cur = e; for (int b = n - 1; b >= 0; --b) { bestPath[(size_t) b] = cur; if (b > 0) cur = bp[(size_t) b - 1][(size_t) cur]; } }
    }
    if (bestPath.empty()) return out;
    for (int b = 0; b < n; ++b)
    {
        Chord c; c.bar = b * per; c.bars = std::min (per, (int) H.size() - b * per); c.deg = bestPath[(size_t) b]; c.var = V[(size_t) b][(size_t) c.deg];
        c.tones = chordTones (centre, c.deg, c.var); c.name = chordName (centre, c.deg, c.var); c.h = Hs[(size_t) b];
        c.sung = active (b); if (c.sung) fit (c.h, c.tones, c.friction, c.cover);
        for (const auto& r : ranked[(size_t) b]) if ((int) c.alternatives.size() < 5) c.alternatives.push_back (r.second);
        out.push_back (c);
    }
    return out;
}

// ---------------------------------------------------------------- 4. voices
struct Result
{
    bool valid = false; int bars = 0, centre = 0, style = 0; KeyInfo key; int scaleIndex = 0; float tuneCents = 0;
    std::vector<Chord> chords; std::vector<Note> chordNotes, bass, harmony, melody;
    double beats() const { return bars * 4.0; }
    float friction() const { float s = 0; int n = 0; for (const auto& c : chords) if (c.sung) { s += c.friction; ++n; } return n > 0 ? s / (float) n : 0.0f; }
};
inline int inWindow (int pc, int lo) { return lo + mod12 (pc - lo); }       // the one note of this pitch class in [lo, lo + 11]

/** nb: what was sung, in beats from the 1 of the first bar. scalePick: 0 = most likely scale, 1 = next ... */
inline Result think (const std::vector<Sung>& nb, int bars, int style, int scalePick = 0, const std::vector<int>& picks = {})
{
    Result R; R.bars = bars; R.style = style; R.key = findKey (nb); if (nb.empty() || bars <= 0) return R;
    R.scaleIndex = std::clamp (scalePick, 0, (int) R.key.scales.size() - 1); R.centre = R.key.scales[(size_t) R.scaleIndex].minorTonic();
    const auto& S = styleDef (style); const int c = R.centre;
    R.chords = progression (barHist (nb, bars), c, style, picks, barSung (nb, bars)); if (R.chords.empty()) return R;
    auto chordAt = [&] (double beat) -> const Chord& { for (const auto& ch : R.chords) if (beat >= ch.bar * 4.0 && beat < (ch.bar + ch.bars) * 4.0) return ch; return R.chords.back(); };
    for (auto& ch : R.chords)
    {
        const double t0 = ch.bar * 4.0, len = ch.bars * 4.0; std::vector<int> v { inWindow (ch.tones[0], 41) };
        std::array<int, 3> up { inWindow (ch.tones[0], 56), inWindow (ch.tones[1], 56), inWindow (ch.tones[2], 56) }; std::sort (up.begin(), up.end()); for (int p : up) v.push_back (p);
        const int third = mod12 (ch.tones[1] - ch.tones[0]);
        if (S.extensions && (third == 3 || third == 4))
        {
            float sum = 0; for (float x : ch.h) sum += x; const int opts[2] = { third == 4 ? 11 : 10, 2 };
            for (int iv : opts)
            {
                const int x = mod12 (ch.tones[0] + iv); if (! inMinor (c, x)) continue;
                if (sum > 0 && (ch.h[(size_t) mod12 (x + 1)] / sum >= 0.12f || ch.h[(size_t) mod12 (x + 11)] / sum >= 0.12f)) continue;
                v.push_back (inWindow (x, 64)); ch.extension = x; ch.name += iv == 11 ? "maj7" : (iv == 10 ? "7" : "add9"); break;
            }
        }
        for (size_t i = 0; i < v.size(); ++i) R.chordNotes.push_back ({ t0, len, v[i], i == 0 ? 0.66f : 0.58f });
        for (int k = 0; k < ch.bars; ++k) for (const auto& hit : S.bass) R.bass.push_back ({ t0 + k * 4.0 + hit.first, hit.second, inWindow (ch.tones[0], 29), hit.first < 1.0e-9 ? 0.85f : 0.76f });
    }
    // the sung line, cleaned: on the sixteenth grid, in the key, one note at a time
    const double end = bars * 4.0;
    for (const auto& s : nb)
    {
        double a = std::round (s.a * 4.0) / 4.0, b = std::max (std::round (s.b * 4.0) / 4.0, a + 0.25);
        if (b <= 0.0 || a >= end || (s.b - s.a < 0.2 && s.w < 0.5f)) continue;
        a = std::max (0.0, a); b = std::min (end, b); int m = s.midi;
        if (! inMinor (c, m)) { const auto& ch = chordAt (a); const bool dn = inMinor (c, m - 1), up = inMinor (c, m + 1); auto isTone = [&] (int p) { p = mod12 (p); return p == ch.tones[0] || p == ch.tones[1] || p == ch.tones[2]; };
                                m = (up && (! dn || (isTone (m + 1) && ! isTone (m - 1)))) ? m + 1 : m - 1; }
        if (! R.melody.empty() && R.melody.back().start + R.melody.back().length > a) R.melody.back().length = std::max (0.0, a - R.melody.back().start);
        if (! R.melody.empty() && R.melody.back().length <= 0.0) R.melody.pop_back();
        if (! R.melody.empty() && R.melody.back().pitch == m && std::abs (R.melody.back().start + R.melody.back().length - a) < 1.0e-6) R.melody.back().length += b - a;
        else R.melody.push_back ({ a, b - a, m, 0.75f });
    }
    // harmony voices around that line: one below (third / sixth), one above (third), each on a chord note where it can.
    // Only the notes that are really held get company - short syllables and slips in between would make the voices restless.
    // A voice holds on through those until the next held note (not across a real pause)
    std::vector<const Note*> held; for (const auto& n : R.melody) if (n.length >= 0.5) held.push_back (&n);
    for (size_t i = 0; i < held.size(); ++i)
    {
        const auto& n = *held[i]; const auto& ch = chordAt (n.start); double len = n.length;
        if (i + 1 < held.size() && held[i + 1]->start - (n.start + n.length) <= 0.75) len = held[i + 1]->start - n.start;
        auto isTone = [&] (int p) { p = mod12 (p); return p == ch.tones[0] || p == ch.tones[1] || p == ch.tones[2]; };
        auto choose = [&] (std::initializer_list<int> offs) { int best = 0, bestRank = 99, k = 0; for (int o : offs) { const int p = n.pitch + o; if (inMinor (c, p)) { const int rank = (isTone (p) ? 0 : 10) + k; if (rank < bestRank) { bestRank = rank; best = p; } } ++k; } return bestRank < 99 ? best : -1; };
        const int low = choose ({ -3, -4, -8, -9, -5 }), high = choose ({ 3, 4, 8, 9, 5 });
        for (int voice = 0; voice < 2; ++voice)
        {
            const int p = voice == 0 ? low : high; if (p < 0) continue;
            Note* last = nullptr; for (auto it = R.harmony.rbegin(); it != R.harmony.rend(); ++it) if ((it->pitch < n.pitch) == (voice == 0) && std::abs (it->start + it->length - n.start) < 1.0e-6) { last = &*it; break; }
            if (last != nullptr && last->pitch == p) last->length += len;          // the same note again: hold it instead of hitting it twice
            else R.harmony.push_back ({ n.start, len, p, voice == 0 ? 0.62f : 0.5f });
        }
    }
    R.valid = true; return R;
}

/** One line per chord: why it is there. */
inline std::string explain (const Chord& ch)
{
    static const char* role[12] = { "root", "b9", "2nd", "minor 3rd", "major 3rd", "4th", "tritone", "5th", "minor 6th", "6th", "7th", "major 7th" };
    if (! ch.sung) return ch.name + ": no singing here, it leads on";
    float sum = 0; for (float v : ch.h) sum += v; std::string s = ch.name + ": you sing ";
    int idx[12]; std::iota (idx, idx + 12, 0); std::sort (idx, idx + 12, [&] (int a, int b) { return ch.h[(size_t) a] > ch.h[(size_t) b]; });
    for (int k = 0; k < 2; ++k) if (ch.h[(size_t) idx[k]] / sum > 0.15f) s += std::string (k ? ", " : "") + noteNames[idx[k]] + " (" + role[mod12 (idx[k] - ch.tones[0])] + ")";
    return s;
}
}
