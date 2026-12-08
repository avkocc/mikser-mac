// Limit – a clean brickwall limiter for the master or a vocal bus. Engine: LimitEngine.h
#include "FatboardKit.h"
#include "LimitEngine.h"

class LimitProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kGain = "gain"; static constexpr const char* kCeiling = "ceiling"; static constexpr const char* kRelease = "release";
    LimitProcessor() : FatboardProcessorBase ("Limit", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, kGain, "Gain", 0.0f, 24.0f, 0.0f, db);
        addFloat (l, kCeiling, "Ceiling", -12.0f, 0.0f, -1.0f, db);
        addFloat (l, kRelease, "Release", 10.0f, 1000.0f, 120.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, 150.0f);
        addBool (l, kActive, "In", true);
        return l;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr, juce::jmax (1, getMainBusNumOutputChannels())); setLatencySamples (engine.getLatencySamples()); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        // bypass = no gain and a ceiling at full scale: the audio keeps running through the same 3 ms, so nothing jumps in time
        if (isOn (kActive)) engine.setParams (value (kGain), value (kCeiling), value (kRelease)); else engine.setParams (0.0f, 0.0f, value (kRelease));
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override;
    LimitEngine engine;
};

class LimitEditor : public FatboardEditorBase
{
public:
    explicit LimitEditor (LimitProcessor& p)
        : FatboardEditorBase (p, FatboardColours::ember, "Limit", "LOUD.", "NEVER OVER.", "Last plugin on the master. Turn Gain until it is loud enough. Keep the needle mostly under 4 dB."),
          proc (p), gain (addKnob (LimitProcessor::kGain, "Gain")), ceiling (addKnob (LimitProcessor::kCeiling, "Ceiling")), release (addKnob (LimitProcessor::kRelease, "Release"))
    {
        addAndMakeVisible (vu); addAndMakeVisible (scope); addAndMakeVisible (bars);
        setPresets ({ { "Safety Only", { { "gain", 0.0f }, { "ceiling", -1.0f }, { "release", 120.0f } } },
                      { "Streaming Loud", { { "gain", 4.0f }, { "ceiling", -1.0f }, { "release", 150.0f } } },
                      { "Rap Master Hot", { { "gain", 7.0f }, { "ceiling", -1.0f }, { "release", 90.0f } } },
                      { "Vocal Bus Catch", { { "gain", 0.0f }, { "ceiling", -3.0f }, { "release", 60.0f } } },
                      { "Slow And Open", { { "gain", 3.0f }, { "ceiling", -1.0f }, { "release", 400.0f } } } });
        start (720, 760);
    }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (160); vu.setBounds (top.removeFromLeft (230)); top.removeFromLeft (10); bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10); scope.setBounds (top); r.removeFromTop (8);
        auto left = r.removeFromLeft (r.getHeight()); r.removeFromLeft (10);
        const int big = juce::jmin (left.getWidth(), left.getHeight()); gain.setBounds (left.withSizeKeepingCentre (big, big));
        grid (r, { &ceiling, &release }, 2);
    }
    void tick() override
    {
        const bool on = active(); const float gr = on ? proc.engine.getReductionDb() : 0.0f; vu.set (gr, proc.engine.getOutputPeak()); scope.push (gr); bars.set (proc.engine.getInputPeak(), proc.engine.getOutputPeak());
        hot = gr > 6.0f ? 30 : juce::jmax (0, hot - 1);
        setStatus (! on ? "Bypassed." : hot > 0 ? "Working hard: more than 6 dB. It gets loud, but the punch goes. Try less Gain." : gr < 0.1f ? "Nothing over the ceiling. Watching." : "Catching the peaks.", hot > 0 && on);
    }
    LimitProcessor& proc; BigKnob& gain; BigKnob& ceiling; BigKnob& release; int hot = 0;
    VuMeter vu; LevelBars bars; HistoryScope scope { "last 6 seconds", 12.0f, "dB" };
};
juce::AudioProcessorEditor* LimitProcessor::createEditor() { return new LimitEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LimitProcessor(); }
