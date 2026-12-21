// Mikser Loudness – loudness meter (LUFS, range, true peak) for the end of the master chain, like Logic's Loudness Meter. Engine: LoudEngine.h
#include "FatboardKit.h"
#include "LoudEngine.h"

class LoudProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kTarget = "target";
    static constexpr float targets[5] = { -14.0f, -14.0f, -16.0f, -9.0f, -23.0f };
    static constexpr const char* targetNames[5] = { "Spotify", "YouTube", "Apple Music", "Club / Loud Rap", "Broadcast (R128)" };

    LoudProcessor() : FatboardProcessorBase ("MikserLoud", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kTarget, "Target", { "Spotify -14", "YouTube -14", "Apple -16", "Loud -9", "R128 -23" }, 0);
        addBool (l, kActive, "In", true);
        return l;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr, juce::jmax (1, getMainBusNumInputChannels())); }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        if (resetRequested.exchange (false)) engine.reset();
        // measure only while the song plays (or always, if the host has no transport, e.g. stand-alone)
        bool playing = true;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) playing = pos->getIsPlaying() || ! pos->getTimeInSamples().hasValue();
        if (playing && isOn (kActive)) engine.process (b.getArrayOfReadPointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
        peak.store (b.getMagnitude (0, b.getNumSamples()));
    }
    float target() const { return targets[juce::jlimit (0, 4, (int) value (kTarget))]; }
    juce::AudioProcessorEditor* createEditor() override;
    LoudEngine engine; std::atomic<bool> resetRequested { false }; std::atomic<float> peak { 0 };
};

//==============================================================================
/** One number, big, with its name and unit. Turns warm when it is over the target. */
class Readout : public juce::Component
{
public:
    Readout (juce::String n, juce::String u, bool big) : name (std::move (n)), unit (std::move (u)), large (big) {}
    void set (float v, juce::Colour c) { if (std::abs (v - value) > 0.04f || c != colour) { value = v; colour = c; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f); auto in = r.reduced (14.0f, 10.0f);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (9.5f)); g.drawText (name.toUpperCase(), in.removeFromTop (14.0f), juce::Justification::centredLeft, false);
        g.setColour (dim); g.drawText (unit, in.removeFromBottom (14.0f), juce::Justification::centredRight, false);
        g.setColour (colour); g.setFont (FatboardLookAndFeel::display (large ? 54.0f : 28.0f));
        g.drawText (value < -150.0f ? juce::String::fromUTF8 ("\xe2\x80\x93") : juce::String (value, 1), in, juce::Justification::centredRight, false);
    }
private:
    juce::String name, unit; bool large; float value = -200.0f; juce::Colour colour { FatboardColours::bone };
};

/** The last minute of short-term loudness, with the target as a line. */
class LoudHistory : public juce::Component
{
public:
    explicit LoudHistory (LoudProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f); const auto acc = FatboardLookAndFeel::accentOf (*this);
        auto in = r.reduced (16.0f, 12.0f); auto cap = in.removeFromTop (14.0f);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (9.5f)); g.drawText ("SHORT-TERM, LAST 60 SECONDS", cap, juce::Justification::centredLeft, false);
        in = in.withTrimmedLeft (28.0f); const float top = 0.0f, bottom = -36.0f;
        auto yOf = [&] (float l) { return in.getY() + in.getHeight() * (top - juce::jlimit (bottom, top, l)) / (top - bottom); };
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (float l = -6.0f; l > bottom; l -= 6.0f) { g.setColour (line); g.fillRect (in.getX(), yOf (l), in.getWidth(), 1.0f); g.setColour (grey.withAlpha (0.7f)); g.drawText (juce::String ((int) l), juce::Rectangle<float> (in.getX() - 30.0f, yOf (l) - 6.0f, 26.0f, 12.0f), juce::Justification::centredRight, false); }
        const float t = proc.target(); g.setColour (acc.withAlpha (0.7f)); g.fillRect (in.getX(), yOf (t) - 0.5f, in.getWidth(), 1.5f);
        g.setColour (acc); g.drawText ("TARGET " + juce::String ((int) t), juce::Rectangle<float> (in.getRight() - 90.0f, yOf (t) - 14.0f, 88.0f, 12.0f), juce::Justification::centredRight, false);
        juce::Path p, fill; bool started = false; const int n = LoudEngine::historySize, pos = proc.engine.historyPos.load();
        for (int i = 0; i < n; ++i)
        {
            const float v = proc.engine.history[(size_t) ((pos + i) % n)].load(); const float x = in.getX() + in.getWidth() * (float) i / (float) (n - 1);
            if (v < -150.0f) { started = false; continue; }
            const float y = yOf (v);
            if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
        }
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (in.toNearestInt());
        FatboardLookAndFeel::glowStroke (g, p, bone, 1.8f, 0.5f);
    }
private:
    LoudProcessor& proc;
};

class LoudEditor : public FatboardEditorBase
{
public:
    explicit LoudEditor (LoudProcessor& p)
        : FatboardEditorBase (p, FatboardColours::ice, "Loudness", "HOW LOUD.", "REALLY.", "Last plugin on the master. Play the whole song once, then read Integrated. Reset before a new pass."),
          proc (p), history (p), target (addPills (LoudProcessor::kTarget, "Target"))
    {
        for (auto* c : std::initializer_list<juce::Component*> { &integrated, &shortTerm, &momentary, &range, &truePeak, &history, &resetButton }) addAndMakeVisible (c);
        resetButton.setTooltip ("Start measuring again"); resetButton.onClick = [this] { proc.resetRequested.store (true); };
        start (900, 840);
    }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (150); integrated.setBounds (top.removeFromLeft (top.getWidth() * 45 / 100)); top.removeFromLeft (10);
        const int w = (top.getWidth() - 20) / 3; shortTerm.setBounds (top.removeFromLeft (w)); top.removeFromLeft (10); momentary.setBounds (top.removeFromLeft (w)); top.removeFromLeft (10);
        auto col = top; range.setBounds (col.removeFromTop (70)); col.removeFromTop (10); truePeak.setBounds (col);
        r.removeFromTop (12);
        auto bottom = r.removeFromBottom (62); resetButton.setBounds (bottom.removeFromRight (120).withTrimmedTop (18).withHeight (38)); bottom.removeFromRight (16); target.setBounds (bottom);
        r.removeFromBottom (12); history.setBounds (r);
    }
    void tick() override
    {
        using namespace FatboardColours;
        const auto& e = proc.engine; const float t = proc.target(), in = e.integrated.load(), tp = e.truePeak.load();
        auto col = [&] (float v) { return v < -150.0f ? dim : v > t + 1.0f ? juce::Colour (0xFFFF8A5B) : v < t - 3.0f ? grey : bone; };
        integrated.set (in, col (in)); shortTerm.set (e.shortTerm.load(), col (e.shortTerm.load())); momentary.set (e.momentary.load(), col (e.momentary.load()));
        range.set (e.range.load(), bone); truePeak.set (tp, tp > -1.0f ? juce::Colour (0xFFFF5A5A) : bone);
        history.repaint();
        if (in < -150.0f) { setStatus ("Play the song. Integrated needs a few seconds."); return; }
        const float d = in - t; const auto name = juce::String (LoudProcessor::targetNames[juce::jlimit (0, 4, (int) proc.apvts.getRawParameterValue (LoudProcessor::kTarget)->load())]);
        juce::String s = std::abs (d) < 1.0f ? "Right on target for " + name + "."
                       : d > 0 ? juce::String (d, 1) + " LU louder than " + name + " plays it: it will be turned down by that much."
                               : juce::String (-d, 1) + " LU quieter than " + name + ": it will play quieter than other songs.";
        if (tp > -1.0f) s << " True peak over -1 dBTP: risk of distortion after MP3/AAC.";
        setStatus (s, tp > -1.0f || d > 3.0f);
    }
    LoudProcessor& proc;
    Readout integrated { "Integrated", "LUFS", true }, shortTerm { "Short-term", "LUFS", false }, momentary { "Momentary", "LUFS", false }, range { "Range", "LU", false }, truePeak { "True Peak", "dBTP", false };
    LoudHistory history; PillGroup& target; juce::TextButton resetButton { "Reset" };
};

juce::AudioProcessorEditor* LoudProcessor::createEditor() { return new LoudEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LoudProcessor(); }
