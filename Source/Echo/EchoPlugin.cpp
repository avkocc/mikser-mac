// Echo – one delay for vocals, from clean to worn tape. Engine: EchoEngine.h.
#include "FatboardKit.h"
#include "EchoEngine.h"

class EchoProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kOffset = "offset"; static constexpr const char* kMod = "mod"; static constexpr const char* kLoFi = "loFi";
    static constexpr const char* kTime = "time"; static constexpr const char* kSync = "sync"; static constexpr const char* kNote = "note"; static constexpr const char* kFeedback = "feedback";
    static constexpr const char* kLowCut = "lowcut"; static constexpr const char* kHighCut = "highcut"; static constexpr const char* kTape = "tape"; static constexpr const char* kPing = "pingpong";
    static constexpr const char* kDuck = "duck"; static constexpr const char* kMix = "mix";
    EchoProcessor() : FatboardProcessorBase ("Echo", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, kTime, "Time", 10.0f, 2000.0f, 250.0f, ms, 300.0f);
        addBool (l, kSync, "Sync", true);
        addChoice (l, kNote, "Note", { "1/2", "1/4", "1/4 D", "1/8", "1/8 D", "1/8 T", "1/16" }, 3);
        addFloat (l, kFeedback, "Feedback", 0.0f, 1.1f, 0.3f, pct);
        addFloat (l, kLowCut, "Low Cut", 20.0f, 1000.0f, 300.0f, hz, 200.0f);
        addFloat (l, kHighCut, "High Cut", 1000.0f, 20000.0f, 9500.0f, hz, 5000.0f);
        addFloat (l, kTape, "Tape", 0.0f, 1.0f, 0.2f, pct);
        addBool (l, kPing, "Ping Pong", false);
        addFloat (l, kDuck, "Duck", 0.0f, 1.0f, 0.4f, pct);
        addFloat (l, kMix, "Mix", 0.0f, 1.0f, 0.2f, pct);
        addFloat (l, kOffset, "Width", 0.0f, 40.0f, 0.0f, [] (float v) { return v < 0.25f ? juce::String ("mono") : "R +" + juce::String (juce::roundToInt (v)) + " ms"; });
        addFloat (l, kMod, "Mod", 0.0f, 1.0f, 0.0f, pct);
        addBool (l, kLoFi, "Lo-Fi", false);
        addBool (l, kActive, "In", true);
        return l;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr); push(); engine.snap(); }
    void stateLoaded() override { snapNext = true; }
    double getTailLengthSeconds() const override { return 8.0; }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto t = pos->getBpm()) bpm = *t;
        if (! isOn (kActive)) { if (wasOn) engine.reset(); wasOn = false; return; }
        wasOn = true; push(); if (snapNext) { engine.snap(); snapNext = false; }
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    float currentMs() const { return isOn (kSync) ? EchoEngine::noteMs ((int) value (kNote), bpm) : value (kTime); }
    double currentBpm() const { return bpm; }
    juce::AudioProcessorEditor* createEditor() override;
    EchoEngine engine;
private:
    void push() { engine.setExtras (value (kOffset), value (kMod), isOn (kLoFi)); engine.setParams (currentMs(), value (kFeedback), value (kLowCut), value (kHighCut), value (kTape), isOn (kPing), value (kDuck), value (kMix)); }
    std::atomic<double> bpm { 120.0 }; bool wasOn = true, snapNext = false;
};

/** The repeats laid out in time: each bar is one repeat, its height how loud it still is. Ping Pong puts them above (left) and below (right). */
class RepeatView : public juce::Component
{
public:
    void set (float timeMs, float feedback, float mix, bool ping, bool sync, double bpm, float wetPeak, float duckGain, bool on)
    {
        live += (juce::jlimit (0.0f, 1.0f, wetPeak * 6.0f) - live) * 0.35f;
        if (std::abs (timeMs - ms) > 0.5f || std::abs (feedback - fb) > 0.002f || std::abs (mix - mx) > 0.002f || ping != pp || sync != sy || std::abs (bpm - tempo) > 0.05 || std::abs (live - shownLive) > 0.02f || std::abs (duckGain - duck) > 0.01f || on != isOn)
        { ms = timeMs; fb = feedback; mx = mix; pp = ping; sy = sync; tempo = bpm; shownLive = live; duck = duckGain; isOn = on; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (16.0f, 10.0f);
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        const float spanMs = sy ? (float) (4.0 * 60000.0 / juce::jmax (30.0, tempo)) : 2000.0f;          // one bar, or two seconds
        g.setColour (grey); g.drawText ("REPEATS", cap, juce::Justification::centredLeft, false);
        g.setColour (duck < 0.9f ? acc : dim); g.drawText (duck < 0.9f ? "DUCKED WHILE YOU RAP" : (sy ? "ONE BAR" : "2 SECONDS"), cap, juce::Justification::centredRight, false);
        in.removeFromTop (4.0f); const float midY = pp ? in.getCentreY() : in.getBottom() - 1.0f, full = pp ? in.getHeight() * 0.5f - 2.0f : in.getHeight() - 2.0f;
        g.setColour (line); g.fillRect (in.getX(), midY, in.getWidth(), 1.0f);
        const int ticks = sy ? 4 : 4; for (int i = 0; i <= ticks; ++i) g.fillRect (in.getX() + in.getWidth() * (float) i / (float) ticks - (i == ticks ? 1.0f : 0.0f), in.getY(), 1.0f, in.getHeight());
        // the word itself, at the left edge
        g.setColour (bone); g.fillRoundedRectangle (in.getX(), midY - (pp ? full * 0.5f : full), 5.0f, pp ? full : full, 2.0f);
        if (! isOn || mx < 0.005f) return;
        const float barW = juce::jlimit (3.0f, 9.0f, ms / spanMs * in.getWidth() * 0.45f); float level = 1.0f;
        for (int k = 1; k <= 64; ++k)
        {
            const float x = in.getX() + (float) k * ms / spanMs * in.getWidth(); if (x > in.getRight() - barW) break;
            if (level < 0.012f) break;
            const float h = full * std::sqrt (level), a = (0.30f + 0.70f * level) * (0.55f + 0.45f * duck);
            const bool up = ! pp || (k % 2 == 1); const auto bar = juce::Rectangle<float> (x, up ? midY - h : midY + 1.0f, barW, h);
            if (k == 1 && shownLive > 0.03f) { g.setColour (acc.withAlpha (0.22f * shownLive)); g.fillRoundedRectangle (bar.expanded (4.0f), 4.0f); }
            g.setColour (acc.withAlpha (a)); g.fillRoundedRectangle (bar, 2.0f);
            level *= juce::jmin (1.0f, fb);
            if (fb <= 0.001f) break;
        }
        if (pp) { g.setColour (dim); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText ("L", in.removeFromRight (12.0f).removeFromTop (12.0f), juce::Justification::centred, false); g.drawText ("R", juce::Rectangle<float> (in.getRight(), r.getBottom() - 24.0f, 12.0f, 12.0f), juce::Justification::centred, false); }
    }
private:
    float ms = 0, fb = 0, mx = 0, live = 0, shownLive = 0, duck = 1; bool pp = false, sy = true, isOn = true; double tempo = 120.0;
};

class EchoEditor : public FatboardEditorBase
{
public:
    explicit EchoEditor (EchoProcessor& p)
        : FatboardEditorBase (p, FatboardColours::amber, "Delay", "SAYS IT.", "AGAIN.", "Sync on: the note buttons set the time. Sync off: the Time knob does. On a send, set Mix to 100 %."),
          proc (p), time (addKnob (EchoProcessor::kTime, "Time")), feedback (addKnob (EchoProcessor::kFeedback, "Feedback")), mix (addKnob (EchoProcessor::kMix, "Mix")), tape (addKnob (EchoProcessor::kTape, "Tape")),
          duck (addKnob (EchoProcessor::kDuck, "Duck")), width (addKnob (EchoProcessor::kOffset, "Width")), modK (addKnob (EchoProcessor::kMod, "Mod")), lowCut (addKnob (EchoProcessor::kLowCut, "Low Cut")), highCut (addKnob (EchoProcessor::kHighCut, "High Cut")),
          note (addPills (EchoProcessor::kNote, "Note (when Sync is on)")), sync (addToggle (EchoProcessor::kSync, "Sync", "Lock the time to the song tempo")), ping (addToggle (EchoProcessor::kPing, "Ping Pong", "Repeats jump left and right")), loFi (addToggle (EchoProcessor::kLoFi, "Lo-Fi", "Repeats lose their top and get grainy, like an old sampler"))
    { addAndMakeVisible (view); addAndMakeVisible (bars); setPresets ({ { "Rap Throw 1/4", { { "sync", 1.0f }, { "note", 1.0f }, { "feedback", 0.25f }, { "lowcut", 320.0f }, { "highcut", 7500.0f }, { "tape", 0.3f }, { "duck", 0.6f }, { "mix", 0.2f } } },
                      { "Slap", { { "sync", 0.0f }, { "time", 110.0f }, { "feedback", 0.05f }, { "lowcut", 280.0f }, { "highcut", 9000.0f }, { "duck", 0.2f }, { "mix", 0.18f }, { "offset", 12.0f } } },
                      { "Wide 1/8", { { "sync", 1.0f }, { "note", 3.0f }, { "feedback", 0.3f }, { "offset", 20.0f }, { "mod", 0.3f }, { "duck", 0.5f }, { "mix", 0.18f } } },
                      { "Ping Pong Dotted", { { "sync", 1.0f }, { "note", 4.0f }, { "pingpong", 1.0f }, { "feedback", 0.4f }, { "duck", 0.5f }, { "mix", 0.2f } } },
                      { "Old Sampler", { { "sync", 1.0f }, { "note", 3.0f }, { "loFi", 1.0f }, { "tape", 0.6f }, { "feedback", 0.35f }, { "highcut", 3000.0f }, { "mix", 0.22f } } },
                      { "Send 100 %", { { "sync", 1.0f }, { "note", 1.0f }, { "feedback", 0.3f }, { "duck", 0.5f }, { "mix", 1.0f } } } });
        start (800, 880); }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (110); bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10); view.setBounds (top); r.removeFromTop (6);
        note.setBounds (r.removeFromBottom (62)); r.removeFromBottom (8);
        auto row = r.removeFromBottom (38); sync.setBounds (row.removeFromLeft (120)); row.removeFromLeft (10); ping.setBounds (row.removeFromLeft (150)); row.removeFromLeft (10); loFi.setBounds (row.removeFromLeft (120)); r.removeFromBottom (10);
        grid (r.removeFromBottom (150), { &tape, &duck, &width, &modK, &lowCut, &highCut }, 6); r.removeFromBottom (4);
        auto right = r.removeFromRight (r.getWidth() / 2); r.removeFromRight (10);
        const int big = juce::jmin (r.getWidth(), r.getHeight()); time.setBounds (r.withSizeKeepingCentre (big, big));
        grid (right, { &feedback, &mix }, 2);
    }
    void tick() override
    {
        const bool s = proc.apvts.getRawParameterValue (EchoProcessor::kSync)->load() > 0.5f;
        bars.set (proc.engine.getInputPeak(), proc.engine.getOutputPeak());
        time.setAlpha (s ? 0.35f : 1.0f); note.setAlpha (s ? 1.0f : 0.35f);
        auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        view.set ((float) proc.currentMs(), raw (EchoProcessor::kFeedback), raw (EchoProcessor::kMix), raw (EchoProcessor::kPing) > 0.5f, s, proc.currentBpm(), active() ? proc.engine.getWetPeak() : 0.0f, active() ? proc.engine.getDuckGain() : 1.0f, active());
        setStatus (! active() ? "Bypassed." : juce::String (juce::roundToInt (proc.currentMs())) + " ms" + (s ? juce::String (" at ") + juce::String (proc.currentBpm(), 1) + " BPM" : juce::String (" (free)")));
    }
    EchoProcessor& proc; BigKnob& time; BigKnob& feedback; BigKnob& mix; BigKnob& tape; BigKnob& duck; BigKnob& width; BigKnob& modK; BigKnob& lowCut; BigKnob& highCut; PillGroup& note; juce::TextButton& sync; juce::TextButton& ping; juce::TextButton& loFi; RepeatView view; LevelBars bars;
};
juce::AudioProcessorEditor* EchoProcessor::createEditor() { return new EchoEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EchoProcessor(); }
