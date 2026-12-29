#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "SogProcessor.h"
#include "FatboardLookAndFeel.h"
#include "FatboardWidgets.h"
#include "LicenseBar.h"

/** Shows the rendered clip and is the thing you drag into the playlist. */
class SwellView : public juce::Component
{
public:
    std::function<juce::File()> makeFile;
    std::function<void()> onDragged;
    void setSwell (const juce::AudioBuffer<float>& b, bool startsOnWord = false);
    void setStatus (const juce::String& s, float level) { if (s != status || std::abs (level - meter) > 0.01f) { status = s; meter = level; repaint(); } }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragStarted = false; }
private:
    std::vector<float> peaks; juce::String status; float meter = 0.0f; bool dragStarted = false, after = false;
};

/** The big pad: held down while the part plays = that part is caught. */
class HoldPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    HoldPad() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void (bool)> onHold;
    void set (bool holdingNow, bool hasNow, float levelNow, double secondsNow)
    { if (holdingNow != holding || hasNow != has || std::abs (levelNow - level) > 0.01f || std::abs (secondsNow - seconds) > 0.01) { holding = holdingNow; has = hasNow; level = levelNow; seconds = secondsNow; repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu() && onHold) onHold (true); }
    void mouseUp (const juce::MouseEvent&) override     { if (onHold) onHold (false); }
    void paint (juce::Graphics&) override;
private:
    bool holding = false, has = false; float level = 0.0f; double seconds = 0.0;
};

/** One of the eight moves. */
class MovePad : public juce::Component, public juce::SettableTooltipClient
{
public:
    MovePad (const juce::String& n, const juce::String& w, juce::Colour c) : name (n), where (w), colour (c) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void()> onClick;
    void setChosen (bool on) { if (on != chosen) { chosen = on; repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu() && onClick) onClick(); }
    void paint (juce::Graphics&) override;
private:
    juce::String name, where; juce::Colour colour; bool chosen = false;
};

class SogEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SogEditor (SogProcessor&);
    ~SogEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;

    SogProcessor& proc;
    FatboardLookAndFeel lnf { FatboardColours::mint };
    FatboardHeader header { "Swell" };
    LicenseBar licenseBar { proc.license };
    HoldPad holdPad; SwellView view;
    juce::OwnedArray<MovePad> pads; std::array<int, 8> padType {};
    juce::TextButton previewButton { "Listen" }, autoButton { "Auto" };
    std::unique_ptr<PillGroup> length;
    BigKnob softKnob { "Soft" }, levelKnob { "Level" };
    FatboardFooter footer { JucePlugin_VersionString };

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SliderAtt> softAtt, levelAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAtt;
    int shownRender = -1; bool shownAfter = false, listenNext = false; SogProcessor::State shownState = SogProcessor::State::Empty;
    juce::String note; juce::uint32 noteUntil = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SogEditor)
};
