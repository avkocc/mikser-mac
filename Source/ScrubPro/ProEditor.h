#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "ProProcessor.h"
#include "FatboardLookAndFeel.h"
#include "FatboardWidgets.h"
#include "LicenseBar.h"

class ProEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ProEditor (ProProcessor&);
    ~ProEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshFineLabels();

    ProProcessor& proc;
    FatboardLookAndFeel lnf;

    FatboardHeader header { "Clean Pro" };
    LicenseBar licenseBar { proc.license };
    CurveView curveView;
    BigKnob scrubKnob { "Clean" };
    BigKnob airKnob { "Air" };
    BigKnob fine[5] { BigKnob { "Low Cut" }, BigKnob { "Mud" }, BigKnob { "Presence" }, BigKnob { "Harsh" }, BigKnob { "Top" } };
    ActivityMark activity;
    FatboardFooter footer { JucePlugin_VersionString };

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAtt> scrubAtt, airAtt, fineAtt[5];
    std::unique_ptr<ButtonAtt> activeAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProEditor)
};
