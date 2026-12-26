// Rummelo offline: synthetic drum loops with a known pattern -> it hears kick, snare, hats, swing and the 808 right,
// and what it writes stays in the key, inside the loop, on the kick, and is not one of the worn-out chord loops.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Harmony -ISource/Rummelo Tests/RummeloTest.cpp -o RummeloTest
#include "RummeloBrain.h"
#include <cstdio>
#include <random>
#include <set>
using namespace Rummelo;
static int fails = 0;
static void check (bool ok, const std::string& what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (! ok) ++fails; }
static const double sr = 48000.0;

struct Loop { std::vector<float> x; double bpm; int bars; std::set<int> kick, snare, hat; };
/** steps: sixteenth positions inside one bar (hats may be x.5 for a roll). swing: share of a sixteenth the off-steps come late. bass808: midi notes per kick (0 = none). */
static Loop drums (double bpm, int bars, std::vector<double> kick, std::vector<double> snare, std::vector<double> hat, double swing = 0.0, int bassNote = 0, unsigned seed = 1)
{
    Loop L; L.bpm = bpm; L.bars = bars; const double step = 60.0 / bpm / 4.0; L.x.assign ((size_t) ((bars * 16 + 2) * step * sr), 0.0f); std::mt19937 rng (seed); std::normal_distribution<float> nz (0.0f, 1.0f);
    auto at = [&] (int bar, double s) { const bool off = std::abs (s - std::floor (s)) < 1.0e-9 && ((int) s & 1); return (int) (((bar * 16 + s) + (off ? swing : 0.0)) * step * sr); };
    for (int b = 0; b < bars; ++b)
    {
        for (double s : kick)
        {
            const int p = at (b, s); L.kick.insert (b * 16 + (int) s); double ph = 0;
            for (int i = 0; i < (int) (0.16 * sr) && p + i < (int) L.x.size(); ++i) { const double t = i / sr, f = 48.0 + 90.0 * std::exp (-t / 0.02); ph += 6.2831853 * f / sr; L.x[(size_t) (p + i)] += (float) (0.9 * std::sin (ph) * std::exp (-t / 0.06) + (i < 96 ? 0.2 * nz (rng) * (1.0 - i / 96.0) : 0.0)); }
        }
        if (bassNote > 0) for (size_t k = 0; k < kick.size(); ++k)          // an 808 on every kick, one note at a time: the next kick cuts it
        {
            const int p = at (b, kick[k]), stop = k + 1 < kick.size() ? at (b, kick[k + 1]) : at (b + 1, kick[0]); const double f = 440.0 * std::pow (2.0, ((b % 4 == 2 ? bassNote + 3 : bassNote) - 69) / 12.0);
            const double len = std::min (0.5, (stop - p) / sr);
            for (int i = 0; i < (int) (len * sr) && p + i < (int) L.x.size(); ++i) { const double t = i / sr; L.x[(size_t) (p + i)] += (float) (0.5 * std::tanh (2.0 * std::sin (6.2831853 * f * t)) * std::min (1.0, t / 0.01) * std::min (1.0, (len - t) / 0.01)); }
        }
        for (double s : snare)
        {
            const int p = at (b, s); L.snare.insert (b * 16 + (int) s); float lp = 0;
            for (int i = 0; i < (int) (0.14 * sr) && p + i < (int) L.x.size(); ++i) { const double t = i / sr; const float w = nz (rng); lp += (w - lp) * 0.35f; L.x[(size_t) (p + i)] += (float) ((0.55 * lp + 0.25 * w) * std::exp (-t / 0.05) + 0.3 * std::sin (6.2831853 * 210.0 * t) * std::exp (-t / 0.03)); }
        }
        for (double s : hat)
        {
            const int p = at (b, s); if (s - std::floor (s) < 1.0e-9) L.hat.insert (b * 16 + (int) s); float last = 0;
            for (int i = 0; i < (int) (0.03 * sr) && p + i < (int) L.x.size(); ++i) { const float w = nz (rng), h = w - last; last = w; L.x[(size_t) (p + i)] += 0.22f * h * (float) std::exp (-(i / sr) / 0.008); }
        }
    }
    return L;
}
static std::set<int> heard (const Groove& g, int d, float thr) { std::set<int> s; for (int i = 0; i < g.steps(); ++i) if (g.at (d, i) >= thr) s.insert (i); return s; }
static std::string roots (const Result& R) { std::string s; for (const auto& c : R.chords) s += c.name + " "; return s; }

static void writeWav (const char* path, const std::vector<float>& x)
{
    FILE* f = std::fopen (path, "wb"); if (f == nullptr) return; const unsigned n = (unsigned) x.size(), rate = (unsigned) sr; auto u32 = [&] (unsigned v) { std::fwrite (&v, 4, 1, f); }; auto u16 = [&] (unsigned short v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + n * 2); std::fwrite ("WAVEfmt ", 1, 8, f); u32 (16); u16 (1); u16 (1); u32 (rate); u32 (rate * 2); u16 (2); u16 (16); std::fwrite ("data", 1, 4, f); u32 (n * 2);
    for (float v : x) { const short q = (short) std::lround (std::clamp (v * 0.6f, -1.0f, 1.0f) * 32767.0f); std::fwrite (&q, 2, 1, f); }
    std::fclose (f);
}
int main (int argc, char** argv)
{
    if (argc > 1) { const auto L = drums (140, 4, { 0, 6, 10 }, { 8 }, { 0, 2, 4, 6, 8, 10, 12, 13, 13.5, 14, 14.5, 15 }, 0.0, 29); writeWav (argv[1], L.x); std::printf ("wrote %s: trap loop, 140 bpm, 4 bars, 808 on F\n", argv[1]); return 0; }
    struct Case { const char* name; Loop L; bool half, floor, rolls; float swing; int bass; int mood; };
    std::vector<Case> cases;
    cases.push_back ({ "trap, half-time, hat rolls, 808 on F", drums (140, 4, { 0, 6, 10 }, { 8 }, { 0, 2, 4, 6, 8, 10, 12, 13, 13.5, 14, 14.5, 15 }, 0.0, 29), true, false, true, 0.0f, 5, Hard });
    cases.push_back ({ "dark and empty, half-time", drums (130, 4, { 0, 11 }, { 8 }, { 0, 4, 8, 12 }), true, false, false, 0.0f, -1, Dark });
    cases.push_back ({ "boom bap with swing", drums (90, 4, { 0, 7, 10 }, { 4, 12 }, { 0, 2, 4, 6, 8, 10, 12, 14, 3, 11 }, 0.3), false, false, false, 0.3f, -1, Soul });
    cases.push_back ({ "four on the floor", drums (124, 4, { 0, 4, 8, 12 }, { 4, 12 }, { 2, 6, 10, 14 }), false, true, false, 0.0f, -1, Bounce });
    cases.push_back ({ "8 bars, kick before the bar line, 808 on A", drums (150, 8, { 0, 3, 14 }, { 8 }, { 0, 2, 4, 6, 8, 10, 12, 14 }, 0.0, 33), true, false, false, 0.0f, 9, -1 });
    for (auto& c : cases)
    {
        const auto g = hearDrums (c.L.x.data(), (int) c.L.x.size(), sr, c.L.bpm, c.L.bars); const auto R = make (g, {});
        std::printf ("\n%s\n   %s\n   %s\n", c.name, R.story.c_str(), roots (R).c_str());
        check (heard (g, Kick, 0.3f) == c.L.kick, "every kick on its step, none invented");
        check (heard (g, Snare, 0.3f) == c.L.snare, "every snare on its step, none invented");
        { const auto h = heard (g, Hat, 0.2f); bool none = true, all = true; for (int q : h) none = none && c.L.hat.count (q) > 0; for (int q : c.L.hat) if (! c.L.kick.count (q) && ! c.L.snare.count (q)) all = all && h.count (q) > 0;
          check (none && all, "every hat that stands alone on its step, none invented"); }
        check (g.halfTime == c.half && g.fourOnFloor == c.floor && g.rolls == c.rolls, "half-time / four on the floor / rolls recognised");
        check (std::abs (g.swing - c.swing) < 0.08f, "swing measured: " + std::to_string (g.swing));
        check (c.bass < 0 ? ! g.bassHeard : (g.bassHeard && g.bassNote == c.bass && R.centre == c.bass && R.keyFromBass), "808: " + std::string (g.bassHeard ? noteNames[g.bassNote] : "none"));
        if (c.mood >= 0) check (R.mood == c.mood, std::string ("mood from the drums: ") + moodNames[R.mood]);
        check (R.valid && (int) R.chords.size() == c.L.bars, "a chord for every bar");
        bool inLoop = true, onKick = true, sane = true; const double end = c.L.bars * 4.0;
        for (const auto* v : { &R.chordNotes, &R.bass, &R.melody }) for (const auto& n : *v) { inLoop = inLoop && n.start >= -1.0e-9 && n.start + n.length <= end + 1.0e-6 && n.length > 0.0; sane = sane && n.pitch >= 24 && n.pitch <= 100 && n.vel > 0.0f && n.vel <= 1.0f; }
        for (const auto& n : R.bass) onKick = onKick && c.L.kick.count ((int) std::lround (n.start * 4.0)) > 0;
        check (inLoop && sane, "all notes inside the loop, playable pitches");
        check (onKick && R.bass.size() == c.L.kick.size(), "the 808 sits on every kick and nowhere else");
        bool bassFits = true; for (const auto& n : R.bass) { const Chord* ch = &R.chords.front(); for (const auto& q : R.chords) if (n.start >= q.start - 1.0e-9) ch = &q; const int iv = mod12 (n.pitch - ch->root); bassFits = bassFits && (iv == 0 || iv == 7); }
        check (bassFits, "808 notes are the root (or fifth) of the chord that sounds");
        bool melodyFits = true, room = true; for (const auto& n : R.melody) { const Chord* ch = &R.chords.front(); for (const auto& q : R.chords) if (n.start >= q.start - 1.0e-9) ch = &q; if (n.length >= 0.8) for (int t : ch->tones) if (mod12 (n.pitch - t) == 1 && std::find (ch->tones.begin(), ch->tones.end(), mod12 (n.pitch)) == ch->tones.end()) melodyFits = false; room = room && c.L.snare.count ((int) std::lround (n.start * 4.0)) == 0; }
        check (melodyFits && ! R.melody.empty(), "no long melody note a semitone above a chord note");
        check (room, "the melody stays off the snare");
        const auto again = make (g, {}); Ask other; other.variation = 1; const auto R2 = make (g, other);
        check (roots (again) == roots (R) && again.melody.size() == R.melody.size(), "the same drums give the same idea");
        bool differs = roots (R2) != roots (R); for (size_t i = 0; ! differs && i < std::min (R.melody.size(), R2.melody.size()); ++i) differs = R.melody[i].pitch != R2.melody[i].pitch || R.melody[i].start != R2.melody[i].start;
        check (differs, "another idea is another idea: " + roots (R2));
    }
    {   // pushed chords: a kick on the "4-and" with no kick on the 1 pulls the next chord forward
        const auto L = drums (150, 4, { 4, 10, 14 }, { 8 }, { 0, 2, 4, 6, 8, 10, 12, 14 }); const auto g = hearDrums (L.x.data(), (int) L.x.size(), sr, L.bpm, L.bars); const auto R = make (g, {}); int pushed = 0, changes = 0;
        for (size_t i = 1; i < R.chords.size(); ++i) { changes += R.chords[i].def != R.chords[i - 1].def; pushed += R.chords[i].pushed && std::abs (R.chords[i].start - ((double) i * 4.0 - 0.5)) < 1.0e-9; }
        std::printf ("\n   %s\n", R.story.c_str());
        check (changes > 0 && pushed == changes, "chords change with the kick before the bar line: " + std::to_string (pushed) + " of " + std::to_string (changes));
        bool whole = true; double sum = 0; for (const auto& c : R.chords) { sum += c.length; whole = whole && c.length > 0.0; } check (whole && std::abs (sum - 16.0) < 1.0e-9, "and still fill the loop without a gap");
        const auto& L8 = cases[4].L; const auto g8 = hearDrums (L8.x.data(), (int) L8.x.size(), sr, L8.bpm, L8.bars); const auto R8 = make (g8, {});
        check (R8.chords[4].def == R8.chords[0].def && R8.chords[5].def == R8.chords[1].def, "8 bars: the second half starts like the first");
    }
    {   // the description
        const auto a = understand ("düster, weit, wenig, Spannung am Ende, F# moll"); check (a.mood == Dark && a.wide > 0 && a.busy < 0 && a.tension > 0 && a.key == 6, "German words are understood");
        const auto b = understand ("jazzy and busy in Eb major, bright"); check (b.mood == Soul && b.busy > 0 && b.key == 0 && b.high > 0, "English words, a major key becomes its minor twin");
        const auto e = understand ("a nice beat for the evening"); check (e.mood == -1 && e.key == -1, "ordinary words change nothing");
        const auto& L = cases[1].L; const auto g = hearDrums (L.x.data(), (int) L.x.size(), sr, L.bpm, L.bars); const auto R = make (g, a);
        check (R.centre == 6 && R.mood == Dark && ! R.stabs, "and they steer the idea: " + R.story);
        std::set<std::string> seen; int worn = 0;
        for (int mood = 0; mood < numMoods; ++mood) for (int v = 0; v < 12; ++v)
        {
            Ask q; q.mood = mood; q.variation = v; const auto Q = make (g, q); seen.insert (roots (Q));
            static const int wornLoops[][4] = { { 0, 8, 3, 10 }, { 0, 10, 8, 10 }, { 0, 8, 10, 0 }, { 0, 5, 8, 7 } };
            for (const auto& w : wornLoops) { bool same = true; for (int k = 0; k < 4; ++k) same = same && mod12 (Q.chords[(size_t) k].root - Q.centre) == w[k] && Q.chords[(size_t) k].tones.size() <= 3; worn += same; }
        }
        check (seen.size() >= 60, std::to_string (seen.size()) + " different chord runs out of 72 tries");
        check (worn == 0, "none of them is one of the worn-out loops with plain triads");
    }
    {   const Groove none; check (! make (none, {}).valid, "no drums: no result, no crash");
        std::vector<float> silence (48000 * 8, 0.0f); const auto g = hearDrums (silence.data(), (int) silence.size(), sr, 120, 4); check (g.empty() && ! make (g, {}).valid, "silence: it hears nothing"); }
    std::printf (fails == 0 ? "\nALL OK\n" : "\n%d FAILED\n", fails);
    return fails;
}
