// Biss – fast FET-style compressor. Engine: BissEngine.h. Processor and editor in one file.
#include "FatboardKit.h"
#include "BissEngine.h"
#include <juce_dsp/juce_dsp.h>

class BissProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kInput = "input"; static constexpr const char* kOutput = "output"; static constexpr const char* kRatio = "ratio";
    static constexpr const char* kLowCut = "scLowCut"; static constexpr const char* kColour = "colour"; static constexpr const char* kAuto = "autoLevel";
    static constexpr const char* kAttack = "attack"; static constexpr const char* kRelease = "release"; static constexpr const char* kMix = "mix";
    BissProcessor() : FatboardProcessorBase ("Biss", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, kInput, "Input", -12.0f, 36.0f, 0.0f, db);
        addFloat (l, kOutput, "Output", -30.0f, 12.0f, 0.0f, db);
        addChoice (l, kRatio, "Ratio", { "4", "8", "12", "20", "All" }, 0);
        addFloat (l, kAttack, "Attack", 0.0f, 1.0f, 0.45f, [] (float v) { return ms (BissEngine::attackMs (v)); });
        addFloat (l, kRelease, "Release", 0.0f, 1.0f, 0.7f, [] (float v) { return ms (BissEngine::releaseMs (v)); });
        addFloat (l, kMix, "Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, kLowCut, "SC Low Cut", 20.0f, 400.0f, 80.0f, [] (float v) { return v < 20.5f ? juce::String ("off") : hz (v); }, 110.0f);
        addFloat (l, kColour, "Colour", 0.0f, 1.0f, 0.5f, pct);
        addBool (l, kAuto, "Auto Level", true);
        addBool (l, kActive, "In", true);
        return l;
    }
    // Runs at twice the project rate: an attack this fast bends the wave itself, and that makes overtones the project rate cannot hold.
    void prepareToPlay (double sr, int block) override
    {
        const int ch = juce::jmax (1, getMainBusNumOutputChannels());
        os = std::make_unique<juce::dsp::Oversampling<float>> ((size_t) ch, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os->initProcessing ((size_t) block); setLatencySamples ((int) std::lround (os->getLatencyInSamples()));
        engine.prepare (sr * 2.0, ch);
    }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        if (! os) return;
        juce::dsp::AudioBlock<float> block (b.getArrayOfWritePointers(), (size_t) juce::jmin (2, b.getNumChannels()), (size_t) b.getNumSamples());
        auto up = os->processSamplesUp (block);                                    // always running: bypass keeps the same (tiny) delay and never clicks
        if (isOn (kActive))
        {
            wasOn = true;
            engine.setExtras (value (kLowCut), value (kColour), isOn (kAuto));
            engine.setParams (value (kInput), value (kOutput), (BissEngine::Ratio) juce::jlimit (0, 4, (int) value (kRatio)), value (kAttack), value (kRelease), value (kMix));
            float* ch[2] = { up.getChannelPointer (0), up.getNumChannels() > 1 ? up.getChannelPointer (1) : nullptr };
            engine.process (ch, (int) up.getNumChannels(), (int) up.getNumSamples());
        }
        else { if (wasOn) engine.reset(); wasOn = false; }
        os->processSamplesDown (block);
    }
    juce::AudioProcessorEditor* createEditor() override;
    BissEngine engine;
private:
    bool wasOn = true; std::unique_ptr<juce::dsp::Oversampling<float>> os;
};

class BissEditor : public FatboardEditorBase
{
public:
    explicit BissEditor (BissProcessor& p)
        : FatboardEditorBase (p, FatboardColours::lime, "Fast Comp", "GRABS FAST.", "LETS GO.", "Turn Input until the needle swings 3 to 7 dB on the loud words. Auto Level keeps the volume where it was. Double-click resets."),
          proc (p), input (addKnob (BissProcessor::kInput, "Input")), output (addKnob (BissProcessor::kOutput, "Output")), attack (addKnob (BissProcessor::kAttack, "Attack")),
          release (addKnob (BissProcessor::kRelease, "Release")), mix (addKnob (BissProcessor::kMix, "Mix")), lowCut (addKnob (BissProcessor::kLowCut, "SC Low Cut")), colour (addKnob (BissProcessor::kColour, "Colour")),
          ratio (addPills (BissProcessor::kRatio, "Ratio")), autoLevel (addToggle (BissProcessor::kAuto, "Auto Level", "Output follows Input and Ratio, so the volume stays where it was"))
    { addAndMakeVisible (vu); addAndMakeVisible (scope); addAndMakeVisible (bars); setPresets ({ { "Catch Peaks", { { "input", 6.0f }, { "ratio", 0.0f }, { "attack", 0.45f }, { "release", 0.7f }, { "colour", 0.4f } } },
                      { "Rap Aggressive", { { "input", 12.0f }, { "ratio", 1.0f }, { "attack", 0.6f }, { "release", 0.8f }, { "colour", 0.6f }, { "scLowCut", 120.0f } } },
                      { "Parallel Smash", { { "input", 24.0f }, { "ratio", 4.0f }, { "attack", 0.9f }, { "release", 0.9f }, { "mix", 0.35f }, { "colour", 0.8f } } },
                      { "After Smooth Comp", { { "input", 4.0f }, { "ratio", 0.0f }, { "attack", 0.3f }, { "release", 0.6f }, { "colour", 0.3f } } },
                      { "Adlibs Crush", { { "input", 18.0f }, { "ratio", 3.0f }, { "attack", 0.7f }, { "release", 0.85f }, { "colour", 0.7f } } } });
        start (800, 800); }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (160); vu.setBounds (top.removeFromLeft (230)); top.removeFromLeft (10); bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10); scope.setBounds (top);
        r.removeFromTop (8);
        auto low = r.removeFromBottom (62); autoLevel.setBounds (low.removeFromRight (150).withTrimmedTop (18).withHeight (38)); low.removeFromRight (20); ratio.setBounds (low); r.removeFromBottom (6);
        auto left = r.removeFromLeft (r.getHeight()); r.removeFromLeft (10);
        const int big = juce::jmin (left.getWidth(), left.getHeight()); input.setBounds (left.withSizeKeepingCentre (big, big));
        grid (r, { &attack, &release, &output, &lowCut, &colour, &mix }, 3);
    }
    void tick() override
    {
        const bool on = active(); const float gr = on ? proc.engine.getReductionDb() : 0.0f; scope.push (gr);
        vu.set (gr, on ? proc.engine.getOutPeak() : 0.0f); bars.set (on ? proc.engine.getInPeak() : 0.0f, on ? proc.engine.getOutPeak() : 0.0f);
        const bool au = proc.apvts.getRawParameterValue (BissProcessor::kAuto)->load() > 0.5f;
        setStatus (! on ? "Bypassed." : gr < 0.3f ? "Nothing held back yet. Turn Input up until the needle swings on the loud words." : gr > 14.0f ? "Working very hard. That is a sound, but try less Input for a lead vocal."
                   : au ? "Holding the loud words back. Auto Level gives " + juce::String (proc.engine.getAutoDb(), 1) + " dB" + "." : "Holding the loud words back.", gr < 0.3f && on);
    }
    BissProcessor& proc; BigKnob& input; BigKnob& output; BigKnob& attack; BigKnob& release; BigKnob& mix; BigKnob& lowCut; BigKnob& colour; PillGroup& ratio; juce::TextButton& autoLevel;
    VuMeter vu; LevelBars bars; HistoryScope scope { "last 6 seconds", 20.0f, "dB" };
};
juce::AudioProcessorEditor* BissProcessor::createEditor() { return new BissEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BissProcessor(); }
