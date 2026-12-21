#include "PlatzProcessor.h"
#include "PlatzEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto pct = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    using Float = juce::AudioParameterFloat;
    layout.add (std::make_unique<Float> (juce::ParameterID { PlatzProcessor::kSpace, 1 }, "Space", juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.5f, pct));
    layout.add (std::make_unique<Float> (juce::ParameterID { PlatzProcessor::kFocus, 1 }, "Focus", juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.6f, pct));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { PlatzProcessor::kSpeed, 1 }, "Speed", juce::StringArray { "Smooth", "Natural", "Tight" }, 1));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { PlatzProcessor::kListen, 1 }, "Listen", false));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { PlatzProcessor::kActive, 1 }, "In", true));
    return layout;
}

PlatzProcessor::PlatzProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                        .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)),    // the vocal
      apvts (*this, nullptr, "Platz", makeLayout())
{
    pSpace = apvts.getRawParameterValue (kSpace); pFocus = apvts.getRawParameterValue (kFocus); pSpeed = apvts.getRawParameterValue (kSpeed);
    pListen = apvts.getRawParameterValue (kListen); pActive = apvts.getRawParameterValue (kActive);
}

bool PlatzProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (layouts.getMainInputChannelSet() != out) return false;
    const auto& sc = layouts.getChannelSet (true, 1);
    return sc.isDisabled() || sc == juce::AudioChannelSet::mono() || sc == juce::AudioChannelSet::stereo();
}

void PlatzProcessor::prepareToPlay (double sampleRate, int) { engine.prepare (sampleRate, getMainBusNumOutputChannels()); wasActive = true; }

void PlatzProcessor::processMain (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer (buffer, true, 0);
    const bool scOn = getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled() && getBusBuffer (buffer, true, 1).getNumChannels() > 0;
    scConnected.store (scOn, std::memory_order_relaxed);
    const bool active = pActive->load() > 0.5f;
    if (! active) { wasActive = false; return; }
    if (! wasActive) { engine.reset(); wasActive = true; }                       // coming back from bypass: start flat, no stale filters
    juce::AudioBuffer<float> sc; if (scOn) sc = getBusBuffer (buffer, true, 1);
    engine.setParams (pSpace->load(), pFocus->load(), (PlatzEngine::Speed) juce::jlimit (0, 2, (int) pSpeed->load()), pListen->load() > 0.5f, scOn);
    engine.process (main.getArrayOfWritePointers(), main.getNumChannels(), scOn ? sc.getArrayOfReadPointers() : nullptr, scOn ? sc.getNumChannels() : 0, main.getNumSamples());
}

juce::AudioProcessorEditor* PlatzProcessor::createEditor() { return new FatboardZoomEditor (*this, new PlatzEditor (*this), JucePlugin_Name); }
void PlatzProcessor::getStateInformation (juce::MemoryBlock& d) { if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, d); }
void PlatzProcessor::setStateInformation (const void* data, int size) { if (auto xml = getXmlFromBinary (data, size)) if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml)); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PlatzProcessor(); }
