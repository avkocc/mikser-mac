// De-Ess – a gentle de-esser for vocals. Engine: DeEssEngine.h
#include "FatboardKit.h"
#include "DeEssEngine.h"

class DeEssProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kAmount = "amount"; static constexpr const char* kFreq = "frequency"; static constexpr const char* kRange = "range";
    static constexpr const char* kWide = "wide"; static constexpr const char* kListen = "listen";
    DeEssProcessor() : FatboardProcessorBase ("DeEss", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, kAmount, "Amount", 0.0f, 1.0f, 0.5f, pct);
        addFloat (l, kFreq, "Frequency", 3000.0f, 12000.0f, 6500.0f, hz, 6000.0f);
        addFloat (l, kRange, "Range", 0.0f, 14.0f, 6.0f, [] (float v) { return "max " + juce::String (v, 1) + " dB"; });
        addBool (l, kWide, "Wide", false);
        addBool (l, kListen, "Listen", false);
        addBool (l, kActive, "In", true);
        return l;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr, juce::jmax (1, getMainBusNumOutputChannels())); setLatencySamples (engine.getLatencySamples()); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        // bypass = Amount 0: the audio keeps running through the same 1.5 ms, so nothing jumps in time
        engine.setParams (isOn (kActive) ? value (kAmount) : 0.0f, value (kFreq), value (kRange), isOn (kWide), isOn (kListen) && isOn (kActive));
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override;
    DeEssEngine engine;
};

class DeEssEditor : public FatboardEditorBase
{
public:
    explicit DeEssEditor (DeEssProcessor& p)
        : FatboardEditorBase (p, FatboardColours::mint, "De-Ess", "SHARP IN.", "SMOOTH OUT.", "Turn Amount until the needle moves on S, T and Z only. Range is the most it may ever take. Listen plays what is being removed."),
          proc (p), amount (addKnob (DeEssProcessor::kAmount, "Amount")), freq (addKnob (DeEssProcessor::kFreq, "Frequency")), range (addKnob (DeEssProcessor::kRange, "Range")),
          wide (addToggle (DeEssProcessor::kWide, "Wide", "Turns the whole voice down on an S instead of only its top. Stronger, less transparent.")),
          listen (addToggle (DeEssProcessor::kListen, "Listen", "Hear only what is being taken out. You should hear S sounds, not words."))
    {
        addAndMakeVisible (vu); addAndMakeVisible (scope);
        setPresets ({ { "Gentle", { { "amount", 0.4f }, { "frequency", 6500.0f }, { "range", 4.0f } } },
                      { "Rap Vocal", { { "amount", 0.55f }, { "frequency", 6000.0f }, { "range", 6.0f } } },
                      { "Bright Mic", { { "amount", 0.6f }, { "frequency", 7500.0f }, { "range", 8.0f } } },
                      { "Female / High Voice", { { "amount", 0.5f }, { "frequency", 8000.0f }, { "range", 6.0f } } },
                      { "Heavy Lisp", { { "amount", 0.75f }, { "frequency", 5500.0f }, { "range", 10.0f } } } }, juce::StringArray { "listen" });
        start (720, 760);
    }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (160); vu.setBounds (top.removeFromLeft (230)); top.removeFromLeft (10); scope.setBounds (top); r.removeFromTop (8);
        auto low = r.removeFromBottom (38); wide.setBounds (low.removeFromLeft (130)); low.removeFromLeft (10); listen.setBounds (low.removeFromLeft (130)); r.removeFromBottom (10);
        auto left = r.removeFromLeft (r.getHeight()); r.removeFromLeft (10);
        const int big = juce::jmin (left.getWidth(), left.getHeight()); amount.setBounds (left.withSizeKeepingCentre (big, big));
        grid (r, { &freq, &range }, 2);
    }
    void tick() override
    {
        const bool on = active(); const float gr = on ? proc.engine.getReductionDb() : 0.0f; vu.set (gr, 0.0f); scope.push (gr);
        const bool li = proc.apvts.getRawParameterValue (DeEssProcessor::kListen)->load() > 0.5f;
        setStatus (! on ? "Bypassed." : li ? "Listen is on: you hear only what is taken out. Switch it off when you are done." : gr < 0.2f ? "Waiting for an S." : "Smoothing the S.", li && on);
    }
    DeEssProcessor& proc; BigKnob& amount; BigKnob& freq; BigKnob& range; juce::TextButton& wide; juce::TextButton& listen;
    VuMeter vu; HistoryScope scope { "last 6 seconds", 12.0f, "dB" };
};
juce::AudioProcessorEditor* DeEssProcessor::createEditor() { return new DeEssEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DeEssProcessor(); }
