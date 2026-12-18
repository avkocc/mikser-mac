// Pinsel ("Mikser Paint") – the processor: follows the song position, records the waveform for the display,
// hands the painted regions to the engine. Engine: PinselEngine.h.
#pragma once
#include "FatboardKit.h"
#include "PinselEngine.h"
#include <memory>

class PinselProcessor : public FatboardProcessorBase
{
public:
    using Region = PinselEngine::Region;
    static constexpr int colsPerBeat = 32, maxBeats = 2048, numCols = colsPerBeat * maxBeats;   // the picture of the vocal: 32 columns per quarter note
    static constexpr int maxRegions = 256;
    static const char* mixId (int fx) { static const char* ids[PinselEngine::numFx] = { "throw", "delay", "reverb", "stutter", "tape", "demon", "spin" }; return ids[fx]; }

    PinselProcessor() : FatboardProcessorBase ("Pinsel", makeLayout()), peaks (new std::atomic<float>[(size_t) numCols])
    { for (int i = 0; i < numCols; ++i) peaks[(size_t) i].store (0.0f); }

    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, "throw",   "Throw Mix",   0.0f, 1.0f, 0.6f, pct);
        addFloat (l, "delay",   "Delay Mix",   0.0f, 1.0f, 0.5f, pct);
        addFloat (l, "reverb",  "Reverb Mix",  0.0f, 1.0f, 0.6f, pct);
        addFloat (l, "stutter", "Stutter Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, "tape",    "Tape Stop Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, "demon",   "Demon Mix",   0.0f, 1.0f, 1.0f, pct);
        addFloat (l, "spin",    "DJ Spin Mix", 0.0f, 1.0f, 1.0f, pct);
        addBool (l, kActive, "In", true);
        return l;
    }

    void prepareToPlay (double sampleRate, int) override { sr = sampleRate; engine.prepare (sr); curCol = -1; curMax = 0.0f; }
    double getTailLengthSeconds() const override { return 10.0; }

    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        const int n = b.getNumSamples(), ch = juce::jmin (2, b.getNumChannels()); if (n < 1 || ch < 1) return;
        double tempo = bpm.load(), ppq = 0.0; bool play = false, known = false;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                if (auto t = pos->getBpm()) tempo = *t;
                if (auto q = pos->getPpqPosition()) { ppq = *q; known = true; }
                if (auto ts = pos->getTimeSignature()) if (ts->numerator > 0 && ts->denominator > 0) beatsPerBar.store ((float) ts->numerator * 4.0f / (float) ts->denominator);
                play = pos->getIsPlaying() && known;
            }
        tempo = juce::jlimit (30.0, 300.0, tempo); bpm.store (tempo); playing.store (play);
        const double bps = tempo / 60.0 / sr;

        if (dirty.exchange (false))
        {
            const juce::SpinLock::ScopedTryLockType l (lock);
            if (l.isLocked()) { audioCount = juce::jmin (maxRegions, (int) regions.size()); for (int i = 0; i < audioCount; ++i) audioRegs[(size_t) i] = regions[(size_t) i]; }
            else dirty.store (true);
        }
        if (play) record (b, ch, n, ppq, bps);

        engine.setTempo (tempo);
        for (int f = 0; f < PinselEngine::numFx; ++f) engine.setMix (f, value (mixId (f)));
        engine.process (b.getArrayOfWritePointers(), ch, n, ppq, bps, play && isOn (kActive), audioRegs.data(), audioCount);
        if (play) beatNow.store (ppq + (double) n * bps);
    }

    // ---- for the editor (message thread) ----
    std::vector<Region> getRegions() const { const juce::SpinLock::ScopedLockType l (lock); return regions; }
    void setRegions (std::vector<Region> r)
    {
        if ((int) r.size() > maxRegions) r.resize ((size_t) maxRegions);
        { const juce::SpinLock::ScopedLockType l (lock); regions = std::move (r); }
        dirty.store (true); updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true));
    }
    float peak (int col) const   { return col >= 0 && col < numCols ? peaks[(size_t) col].load (std::memory_order_relaxed) : 0.0f; }
    int   getLastCol() const     { return lastCol.load(); }
    float getLoudest() const     { return loudest.load(); }
    double getBeat() const       { return beatNow.load(); }
    bool  isPlaying() const      { return playing.load(); }
    double getBpm() const        { return bpm.load(); }
    float getBeatsPerBar() const { return beatsPerBar.load(); }
    void clearWave() { for (int i = 0; i < numCols; ++i) peaks[(size_t) i].store (0.0f); lastCol.store (-1); loudest.store (0.0f); }

    /** What the editor wants to find again when it is reopened. */
    struct View { double start = 0.0, length = 16.0; bool snap = true, follow = true; int brush = 0; } view;

    void getStateInformation (juce::MemoryBlock& d) override
    {
        auto state = apvts.copyState();
        state.removeChild (state.getChildWithName ("Regions"), nullptr);
        juce::ValueTree rs ("Regions");
        for (const auto& r : getRegions()) { juce::ValueTree c ("R"); c.setProperty ("s", r.start, nullptr); c.setProperty ("e", r.end, nullptr); c.setProperty ("f", r.fx, nullptr); rs.appendChild (c, nullptr); }
        state.appendChild (rs, nullptr);
        const int cols = juce::jlimit (0, numCols, lastCol.load() + 1); juce::MemoryBlock wave ((size_t) cols);
        for (int i = 0; i < cols; ++i) static_cast<juce::uint8*> (wave.getData())[i] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (std::sqrt (juce::jlimit (0.0f, 1.0f, peak (i))) * 255.0f));
        state.setProperty ("wave", wave.toBase64Encoding(), nullptr);
        state.setProperty ("viewStart", view.start, nullptr); state.setProperty ("viewLength", view.length, nullptr);
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
        auto state = juce::ValueTree::fromXml (*xml);
        std::vector<Region> rs;
        for (const auto& c : state.getChildWithName ("Regions"))
        {
            Region r; r.start = (double) c.getProperty ("s", 0.0); r.end = (double) c.getProperty ("e", 0.0); r.fx = juce::jlimit (0, PinselEngine::numFx - 1, (int) c.getProperty ("f", 0));
            if (std::isfinite (r.start) && std::isfinite (r.end) && r.end > r.start && r.start >= 0.0) rs.push_back (r);
        }
        clearWave(); juce::MemoryBlock wave;
        if (wave.fromBase64Encoding (state.getProperty ("wave").toString()))
        {
            const int cols = juce::jmin (numCols, (int) wave.getSize()); float most = 0.0f;
            for (int i = 0; i < cols; ++i) { const float v = (float) static_cast<const juce::uint8*> (wave.getData())[i] / 255.0f; peaks[(size_t) i].store (v * v); most = juce::jmax (most, v * v); }
            lastCol.store (cols - 1); loudest.store (most);
        }
        view.start = juce::jmax (0.0, (double) state.getProperty ("viewStart", 0.0)); view.length = juce::jlimit (1.0, 512.0, (double) state.getProperty ("viewLength", 16.0));
        state.removeProperty ("wave", nullptr); state.removeChild (state.getChildWithName ("Regions"), nullptr);
        apvts.replaceState (state);
        { const juce::SpinLock::ScopedLockType l (lock); regions = std::move (rs); }
        dirty.store (true); stateStamp.fetch_add (1);
    }
    int getStateStamp() const { return stateStamp.load(); }

    juce::AudioProcessorEditor* createEditor() override;
    PinselEngine engine;

private:
    /** The picture of the vocal: the loudest sample of every 1/32 of a beat, written where the song is. */
    void record (const juce::AudioBuffer<float>& b, int ch, int n, double ppq, double bps)
    {
        const float* l = b.getReadPointer (0); const float* r = ch > 1 ? b.getReadPointer (1) : l;
        float most = loudest.load();
        for (int i = 0; i < n; ++i)
        {
            const double beat = ppq + (double) i * bps; if (beat < 0.0) continue;
            const int col = (int) (beat * (double) colsPerBeat); if (col >= numCols) break;
            if (col != curCol) { if (curCol >= 0) { peaks[(size_t) curCol].store (curMax, std::memory_order_relaxed); most = juce::jmax (most, curMax); } curCol = col; curMax = 0.0f; }
            curMax = juce::jmax (curMax, std::abs (l[i]), std::abs (r[i]));
        }
        if (curCol >= 0) { peaks[(size_t) curCol].store (curMax, std::memory_order_relaxed); most = juce::jmax (most, curMax); if (curCol > lastCol.load()) lastCol.store (curCol); }
        loudest.store (most);
    }

    double sr = 48000.0;
    std::unique_ptr<std::atomic<float>[]> peaks;
    std::atomic<int> lastCol { -1 }, stateStamp { 0 }; std::atomic<float> loudest { 0.0f }, beatsPerBar { 4.0f };
    std::atomic<double> bpm { 120.0 }, beatNow { 0.0 }; std::atomic<bool> playing { false }, dirty { false };
    int curCol = -1; float curMax = 0.0f;

    mutable juce::SpinLock lock;
    std::vector<Region> regions;                                   // the painted regions (guarded by lock)
    std::array<Region, (size_t) maxRegions> audioRegs {}; int audioCount = 0;   // the audio thread's own copy
};
