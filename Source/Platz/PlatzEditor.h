#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PlatzProcessor.h"
#include "FatboardLookAndFeel.h"
#include "FatboardWidgets.h"

class PlatzEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PlatzEditor (PlatzProcessor&);
    ~PlatzEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    PlatzProcessor& proc;
    FatboardLookAndFeel lnf { FatboardColours::ice };
    FatboardHeader header { "Duck" };
    CurveView curveView;
    BigKnob spaceKnob { "Space" }, focusKnob { "Focus" };
    std::unique_ptr<PillGroup> speed;
    juce::TextButton listen { "Listen" };
    ActivityMark activity;
    FatboardFooter footer { JucePlugin_VersionString };
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAtt> spaceAtt, focusAtt;
    std::unique_ptr<ButtonAtt> listenAtt, activeAtt;
    int status = -1;       // 0 no sidechain, 1 linked + silent, 2 making room, 3 listening
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlatzEditor)
};
