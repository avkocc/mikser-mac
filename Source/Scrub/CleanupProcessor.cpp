#include "CleanupProcessor.h"
#include "CleanupEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { CleanupProcessor::kAmount, 1 }, "Amount",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), FatboardCurve::fullAt,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; })));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { CleanupProcessor::kActive, 1 }, "In", true));
    return layout;
}

CleanupProcessor::CleanupProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Scrub", makeLayout())
{
    amountParam = apvts.getRawParameterValue (kAmount);
    activeParam = apvts.getRawParameterValue (kActive);
}

bool CleanupProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void CleanupProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    engine.setAmount (amountParam->load());
    curve.prepare (sampleRate, getTotalNumOutputChannels());
}

void CleanupProcessor::processMain (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    if (activeParam->load() < 0.5f) return;

    // v0.6: the voice curve (Kevin's standard EQ) is the base, the automatic cleanup works inside it
    const float knob = amountParam->load();
    curve.setAmount (FatboardCurve::fromKnob (knob), buffer.getNumSamples());
    curve.processPre (buffer);
    engine.setAmount (knob);
    engine.process (buffer);
    curve.processLowPass (buffer);
}

juce::AudioProcessorEditor* CleanupProcessor::createEditor() { return new FatboardZoomEditor (*this, new CleanupEditor (*this), JucePlugin_Name); }

void CleanupProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void CleanupProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CleanupProcessor(); }
