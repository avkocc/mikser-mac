#pragma once
#include "FatboardWidgets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "LicenseClient.h"
#include "CleanupEngine.h"
#include "VoiceCurve.h"
#include "AirEngine.h"

class ProProcessor : public juce::AudioProcessor, public FatboardMetered
{
public:
    ProProcessor();
    ~ProProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { meterTap.pre (b); processMain (b, m); meterTap.post (b); }
    void processMain (juce::AudioBuffer<float>&, juce::MidiBuffer&);

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    LicenseClient license { "scrub-pro", JucePlugin_VersionString };   // plugin <-> fat-board.com account
    const CleanupEngine& getEngine() const { return engine; }
    const AirEngine& getAir() const { return air; }

    static constexpr const char* kCleanup = "cleanup";
    static constexpr const char* kAir     = "air";
    static constexpr const char* kLowCut  = "lowCut";
    static constexpr const char* kMud     = "mud";
    static constexpr const char* kHarsh   = "harsh";
    static constexpr const char* kTop     = "top";
    static constexpr const char* kPresence = "presence";
    static constexpr float presenceHz = 3000.0f, presenceMaxDb = 6.0f, presenceQ = 0.8f;   // where a voice is understood

    FatboardCurve::Shape getShape() const
    {
        FatboardCurve::Shape s;
        s.lowCutHz = lowCutParam->load(); s.mud = mudParam->load(); s.harsh = harshParam->load(); s.topHz = topParam->load();
        return s;
    }
    static constexpr const char* kActive  = "active";

private:
    LicenseGate licenseGate;
    CleanupEngine engine;
    VoiceCurve curve;
    AirEngine air;
    std::atomic<float>* cleanupParam = nullptr;
    std::atomic<float>* airParam = nullptr;
    std::atomic<float>* lowCutParam = nullptr;
    std::atomic<float>* mudParam = nullptr;
    std::atomic<float>* harshParam = nullptr;
    std::atomic<float>* topParam = nullptr;
    std::atomic<float>* activeParam = nullptr;
    std::atomic<float>* presenceParam = nullptr;
    // Presence: one broad bell. b/a are recalculated when the knob moves (it glides), z is the filter memory per channel
    double sr = 48000.0; float presNow = 0.0f, pb0 = 1, pb1 = 0, pb2 = 0, pa1 = 0, pa2 = 0, pz1[2] {}, pz2[2] {};
    void setPresence (float amount);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProProcessor)
};
