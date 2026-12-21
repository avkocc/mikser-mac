#pragma once
#include "FatboardWidgets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "PlatzEngine.h"

// Platz (PRIVATE tool for now): goes on the beat bus, the vocal on the sidechain.
class PlatzProcessor : public juce::AudioProcessor, public FatboardMetered
{
public:
    PlatzProcessor();
    ~PlatzProcessor() override = default;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { meterTap.pre (b); processMain (b, m); meterTap.post (b); }
    void processMain (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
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
    const PlatzEngine& getEngine() const { return engine; }
    bool sidechainConnected() const { return scConnected.load (std::memory_order_relaxed); }
    static constexpr const char* kSpace  = "space";
    static constexpr const char* kFocus  = "focus";
    static constexpr const char* kSpeed  = "speed";
    static constexpr const char* kListen = "listen";
    static constexpr const char* kActive = "active";
private:
    PlatzEngine engine;
    std::atomic<float>* pSpace = nullptr; std::atomic<float>* pFocus = nullptr; std::atomic<float>* pSpeed = nullptr;
    std::atomic<float>* pListen = nullptr; std::atomic<float>* pActive = nullptr;
    std::atomic<bool> scConnected { false };
    bool wasActive = true;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlatzProcessor)
};
