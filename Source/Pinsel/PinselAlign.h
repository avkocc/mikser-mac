// ============================================================================
//  Pinsel – where does a vocal file sit in the song?
//
//  The file's outline (its loudest sample per slice) is slid along the outline of what just came
//  through the track. Where the two shapes match, that is where the file starts. Works on levels only,
//  so a compressor or EQ before the plugin does not disturb it.
//
//  Plain C++, no JUCE.
// ============================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace PinselAlign
{
    struct Result { bool found = false; double startBeat = 0.0; float score = 0.0f, runnerUp = 0.0f; };

    // TUNE
    static constexpr int   finePerCol   = 4;       // the file is outlined four times finer than the song, so it can sit between columns
    static constexpr float minScore     = 0.85f;   // how alike the two shapes must be (1 = identical)
    static constexpr float minLead      = 0.05f;   // and how much better than the next best place (a repeated hook has two places: then nothing is decided)
    static constexpr float minLevel     = 0.01f;   // below -40 dBFS there is nothing to compare
    static constexpr float activeShare  = 0.2f;    // at least this share of the window must carry signal
    static constexpr float sameSpotBeats = 0.5f;   // places closer than this count as the same place

    /** live: numLive levels, one per column; the first is song column c0 (colsPerBeat columns per quarter note).
        fine: the file's levels from its first sample, finePerCol per column. */
    inline Result find (const float* live, int numLive, int c0, const std::vector<float>& fine, int colsPerBeat)
    {
        Result res; const int W = numLive, nFine = (int) fine.size();
        if (W < colsPerBeat * 2 || nFine < finePerCol * colsPerBeat) return res;

        float top = 0.0f; for (int j = 0; j < W; ++j) top = std::max (top, live[j]);
        if (top < minLevel) return res;
        std::vector<float> a ((size_t) W); int active = 0; double sa = 0.0, saa = 0.0;
        for (int j = 0; j < W; ++j) { a[(size_t) j] = std::sqrt (std::max (0.0f, live[j]) / top); active += live[j] > 0.15f * top ? 1 : 0; sa += a[(size_t) j]; saa += (double) a[(size_t) j] * a[(size_t) j]; }
        const double va = saa - sa * sa / (double) W;
        if ((float) active < activeShare * (float) W || va < 1.0e-6) return res;

        float fileTop = 0.0f; for (float v : fine) fileTop = std::max (fileTop, v);
        if (fileTop <= 0.0f) return res;
        // the file at song resolution, once for every quarter-column shift
        std::vector<float> coarse[finePerCol]; int cols[finePerCol];
        for (int p = 0; p < finePerCol; ++p)
        {
            cols[p] = (nFine - p) / finePerCol; coarse[p].resize ((size_t) std::max (0, cols[p]));
            for (int k = 0; k < cols[p]; ++k) { float m = 0.0f; for (int s = 0; s < finePerCol; ++s) m = std::max (m, fine[(size_t) (k * finePerCol + p + s)]); coarse[p][(size_t) k] = std::sqrt (m / fileTop); }
        }

        // candidate f (in fine steps): window column j looks at file column q + j, with f = q * finePerCol + p
        const int overlap = std::min (W, colsPerBeat * 2), qMin = -(W - overlap), fMin = qMin * finePerCol;
        std::vector<float> score ((size_t) ((nFine / finePerCol - qMin + 2) * finePerCol), -2.0f);
        for (int p = 0; p < finePerCol; ++p)
            for (int q = qMin; q <= cols[p] - overlap; ++q)
            {
                const int j0 = std::max (0, -q), j1 = std::min (W, cols[p] - q); if (j1 - j0 < overlap) continue;
                const float* b = coarse[p].data() + q; double sb = 0.0, sbb = 0.0, sab = 0.0;
                for (int j = j0; j < j1; ++j) { const double v = b[j]; sb += v; sbb += v * v; sab += v * (double) a[(size_t) j]; }
                const double vb = sbb - sb * sb / (double) W; if (vb < 1.0e-6) continue;
                const size_t at = (size_t) (q * finePerCol + p - fMin); if (at < score.size()) score[at] = (float) ((sab - sa * sb / (double) W) / std::sqrt (va * vb));
            }

        int best = -1; for (int i = 0; i < (int) score.size(); ++i) if (best < 0 || score[(size_t) i] > score[(size_t) best]) best = i;
        if (best < 0 || score[(size_t) best] < -1.5f) return res;
        const int apart = (int) (sameSpotBeats * (float) (colsPerBeat * finePerCol)); float second = -1.0f;
        for (int i = 0; i < (int) score.size(); ++i) if (std::abs (i - best) > apart) second = std::max (second, score[(size_t) i]);
        res.score = score[(size_t) best]; res.runnerUp = second;
        res.startBeat = ((double) c0 * finePerCol - (double) (best + fMin)) / (double) (colsPerBeat * finePerCol);
        res.found = res.score >= minScore && res.score - second >= minLead;
        return res;
    }
}
