// align check on a made-up rap vocal: found at the right spot, also after compression, also from a short window; unrelated audio = not found
#include "PinselAlign.h"
#include <cstdio>
#include <cstdint>
static const double sr = 48000.0, bpm = 96.0, spb = sr * 60.0 / bpm; static const int cpb = 32;
static std::vector<float> vocal (double beats, uint32_t seed)
{
    std::vector<float> x ((size_t) (beats * spb)); uint32_t s = seed; auto rnd = [&] { s = s * 1664525u + 1013904223u; return (float) (s >> 8) / 16777216.0f; };
    size_t i = 0; double ph = 0;
    while (i < x.size())
    {
        const bool rest = rnd() < 0.18f; const size_t len = (size_t) (spb * (rest ? 0.5 + rnd() * 1.5 : 0.18 + rnd() * 0.35)); const float lvl = 0.15f + 0.5f * rnd(), f0 = 110.0f + 80.0f * rnd();
        for (size_t k = 0; k < len && i < x.size(); ++k, ++i) { const float e = rest ? 0.0f : std::sin (3.14159f * std::min (1.0f, (float) k / (float) len * 1.2f)); ph += f0 / sr; float v = 0; for (int h = 1; h < 8; ++h) v += std::sin (6.2831853f * (float) ph * h) / h; x[i] = lvl * e * v * 0.5f; }
    }
    return x;
}
static std::vector<float> fineOf (const std::vector<float>& x) { const double per = spb / (cpb * PinselAlign::finePerCol); std::vector<float> f ((size_t) std::ceil (x.size() / per), 0.0f); for (size_t i = 0; i < x.size(); ++i) { auto& v = f[(size_t) (i / per)]; v = std::max (v, std::abs (x[i])); } return f; }
// what the track carries: the file starting at `start` beats, squashed a little
static std::vector<float> liveCols (const std::vector<float>& x, double start, int c0, int n, bool squash)
{
    std::vector<float> c ((size_t) n, 0.0f); const double per = spb / cpb;
    for (int j = 0; j < n; ++j) for (int k = 0; k < (int) per; ++k) { const double pos = ((double) (c0 + j)) * per + k - start * spb; if (pos < 0 || pos >= (double) x.size()) continue; float v = std::abs (x[(size_t) pos]) * 0.6f; if (squash) v = std::tanh (3.0f * v) / 3.0f * 1.4f; c[(size_t) j] = std::max (c[(size_t) j], v); }
    return c;
}
int main()
{
    int fails = 0; auto check = [&] (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; };
    const auto x = vocal (160.0, 99); const auto fine = fineOf (x);
    for (double start : { 6.37, 0.0, 33.013, 70.5 })
        for (int beats : { 8, 3 })
            for (bool squash : { false, true })
            {
                const int c0 = (int) ((start + 41.0) * cpb), n = beats * cpb; const auto live = liveCols (x, start, c0, n, squash);
                const auto r = PinselAlign::find (live.data(), n, c0, fine, cpb);
                std::printf ("start %.3f, window %d beats%s: found %d at %.4f (score %.3f, next best %.3f)\n", start, beats, squash ? ", squashed" : "", (int) r.found, r.startBeat, r.score, r.runnerUp);
                if (beats == 8) check (r.found && std::abs (r.startBeat - start) < 0.012, "found within 1/100 beat");
                else check (! r.found || std::abs (r.startBeat - start) < 0.012, "a short window is right or says nothing");
            }
    {   // the window begins before the file does
        const double start = 20.0; const int c0 = (int) (16.0 * cpb), n = 8 * cpb; const auto live = liveCols (x, start, c0, n, true); const auto r = PinselAlign::find (live.data(), n, c0, fine, cpb);
        std::printf ("play pressed 4 beats before the vocal: found %d at %.4f (score %.3f, next %.3f)\n", (int) r.found, r.startBeat, r.score, r.runnerUp); check (r.found && std::abs (r.startBeat - start) < 0.012, "found");
    }
    {   // another take on the track
        const auto other = vocal (60.0, 4242); const int n = 8 * cpb; const auto live = liveCols (other, 0.0, 10 * cpb, n, false); const auto r = PinselAlign::find (live.data(), n, 10 * cpb, fine, cpb);
        std::printf ("a different vocal on the track: found %d (score %.3f, next %.3f)\n", (int) r.found, r.score, r.runnerUp); check (! r.found, "not placed on a guess");
    }
    {   // a file that holds the same 16 beats twice (copied hook)
        auto twice = std::vector<float> (x.begin(), x.begin() + (long) (16 * spb)); twice.insert (twice.end(), x.begin(), x.begin() + (long) (16 * spb)); const auto f2 = fineOf (twice);
        const int n = 8 * cpb, c0 = 4 * cpb; const auto live = liveCols (twice, 0.0, c0, n, false); const auto r = PinselAlign::find (live.data(), n, c0, f2, cpb);
        std::printf ("copied hook, two possible places: found %d (score %.3f, next %.3f)\n", (int) r.found, r.score, r.runnerUp); check (! r.found, "undecided rather than wrong");
    }
    std::printf (fails == 0 ? "align: all checks passed\n" : "align: %d FAILED\n", fails); return fails;
}
