#include "ProProcessor.h"
#include "ProEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto pct = juce::AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ProProcessor::kCleanup, 1 }, "Clean",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), FatboardCurve::fullAt, pct));   // default = exactly the EQ preset
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ProProcessor::kAir, 1 }, "Air",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f, pct));                    // Air is off until you want it

    // fine tuning: the four parts of the voice curve. Defaults = the preset.
    auto hzAttr = juce::AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " k" : juce::String (juce::roundToInt (v)) + " Hz"; });
    juce::NormalisableRange<float> lowRange (20.0f, 250.0f, 1.0f);  lowRange.setSkewForCentre (FatboardCurve::hpHz);
    juce::NormalisableRange<float> topRange (5000.0f, 20000.0f, 10.0f); topRange.setSkewForCentre (FatboardCurve::lpHz);
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ProProcessor::kLowCut, 1 }, "Low Cut", lowRange, FatboardCurve::hpHz, hzAttr));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ProProcessor::kMud, 1 }, "Mud",
        juce::NormalisableRange<float> (0.0f, 2.0f, 0.01f), 1.0f, pct));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ProProcessor::kHarsh, 1 }, "Harsh",
        juce::NormalisableRange<float> (0.0f, 2.0f, 0.01f), 1.0f, pct));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ProProcessor::kTop, 1 }, "Top", topRange, FatboardCurve::lpHz, hzAttr));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { ProProcessor::kPresence, 1 }, "Presence",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f, pct));                    // off until you want it
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ProProcessor::kActive, 1 }, "In", true));
    return layout;
}

ProProcessor::ProProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ScrubPro", makeLayout())
{
    cleanupParam = apvts.getRawParameterValue (kCleanup);
    airParam     = apvts.getRawParameterValue (kAir);
    lowCutParam  = apvts.getRawParameterValue (kLowCut);
    mudParam     = apvts.getRawParameterValue (kMud);
    harshParam   = apvts.getRawParameterValue (kHarsh);
    topParam     = apvts.getRawParameterValue (kTop);
    activeParam  = apvts.getRawParameterValue (kActive);
    presenceParam = apvts.getRawParameterValue (kPresence);
}

bool ProProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void ProProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const int ch = getMainBusNumOutputChannels();
    engine.prepare (sampleRate, samplesPerBlock, ch);
    licenseGate.prepare (sampleRate);
    curve.prepare (sampleRate, ch);
    air.prepare (sampleRate, ch);
    engine.setAmount (cleanupParam->load());
    sr = sampleRate; presNow = presenceParam->load(); setPresence (presNow); pz1[0] = pz1[1] = pz2[0] = pz2[1] = 0.0f;
}

void ProProcessor::setPresence (float amount)
{
    const float A = std::pow (10.0f, presenceMaxDb * juce::jlimit (0.0f, 1.0f, amount) / 40.0f), w = juce::MathConstants<float>::twoPi * presenceHz / (float) sr;
    const float c = std::cos (w), al = std::sin (w) / (2.0f * presenceQ), a0 = 1.0f + al / A;
    pb0 = (1.0f + al * A) / a0; pb1 = -2.0f * c / a0; pb2 = (1.0f - al * A) / a0; pa1 = -2.0f * c / a0; pa2 = (1.0f - al / A) / a0;
}

void ProProcessor::processMain (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    auto& main = buffer;

    if (activeParam->load() < 0.5f) return;

    const float knob = cleanupParam->load();
    // VOICE: curve (high-pass + cuts) → automatic cleanup → air → curve low-pass
    curve.setShape (getShape());
    curve.setAmount (FatboardCurve::fromKnob (knob), main.getNumSamples());
    curve.processPre (main);
    engine.setAmount (knob);
    engine.process (main);
    air.process (main, airParam->load());
    curve.processLowPass (main);
    {   // Presence: up to +6 dB around 3 kHz, where the words are. The amount glides in small steps so turning never zips.
        const float want = presenceParam->load(); const int n = main.getNumSamples(), chs = juce::jmin (2, main.getNumChannels());
        for (int start = 0; start < n; start += 32)
        {
            presNow += juce::jlimit (-0.02f, 0.02f, want - presNow); setPresence (presNow);
            const int len = juce::jmin (32, n - start);
            if (presNow > 0.0005f || std::abs (pz1[0]) > 1.0e-9f)
                for (int ch = 0; ch < chs; ++ch) { auto* d = main.getWritePointer (ch, start); float z1 = pz1[ch], z2 = pz2[ch]; for (int i = 0; i < len; ++i) { const float x = d[i], y = pb0 * x + z1; z1 = pb1 * x - pa1 * y + z2; z2 = pb2 * x - pa2 * y; d[i] = y; } pz1[ch] = z1; pz2[ch] = z2; }
        }
    }
    licenseGate.process (main, license.isLicensed());
}

juce::AudioProcessorEditor* ProProcessor::createEditor() { return new FatboardZoomEditor (*this, new ProEditor (*this), JucePlugin_Name); }

void ProProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void ProProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ProProcessor(); }
