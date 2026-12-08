#include "PlatzEditor.h"
using namespace FatboardColours;

PlatzEditor::PlatzEditor (PlatzProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    for (auto* c : std::initializer_list<juce::Component*> { &header, &curveView, &spaceKnob, &focusKnob, &listen, &activity, &footer }) addAndMakeVisible (c);
    speed = std::make_unique<PillGroup> (*proc.apvts.getParameter (PlatzProcessor::kSpeed), "Speed");
    addAndMakeVisible (*speed);
    listen.setClickingTogglesState (true);
    listen.setTooltip ("Hear only what is being taken out of the beat");
    spaceAtt  = std::make_unique<SliderAtt> (proc.apvts, PlatzProcessor::kSpace, spaceKnob.slider);
    focusAtt  = std::make_unique<SliderAtt> (proc.apvts, PlatzProcessor::kFocus, focusKnob.slider);
    listenAtt = std::make_unique<ButtonAtt> (proc.apvts, PlatzProcessor::kListen, listen);
    activeAtt = std::make_unique<ButtonAtt> (proc.apvts, PlatzProcessor::kActive, header.power);
    header.attachPresets (proc.apvts, "Mikser Duck", { { "Gentle", { { "space", 0.3f }, { "focus", 0.6f }, { "speed", 0.0f } } },
                           { "Standard", { { "space", 0.5f }, { "focus", 0.6f }, { "speed", 1.0f } } },
                           { "Vocal Up Front", { { "space", 0.75f }, { "focus", 0.7f }, { "speed", 2.0f } } } }, juce::StringArray { "listen" });
    spaceKnob.slider.setDoubleClickReturnValue (true, 0.5); focusKnob.slider.setDoubleClickReturnValue (true, 0.6);
    setSize (640, 720);
    startTimerHz (30);
}
PlatzEditor::~PlatzEditor() { setLookAndFeel (nullptr); }

void PlatzEditor::timerCallback()
{
    const auto& e = proc.getEngine();
    const bool on = proc.apvts.getRawParameterValue (PlatzProcessor::kActive)->load() > 0.5f;
    activity.setActivity (on ? e.getActivity() : 0.0f);
    if (on) curveView.update ([&e] (float hz) { return e.responseDb (hz); });
    else    curveView.update ([] (float) { return 0.0f; });

    auto val = [this] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
    spaceKnob.setLabel ("Space " + val (PlatzProcessor::kSpace)); focusKnob.setLabel ("Focus " + val (PlatzProcessor::kFocus));

    const bool listening = proc.apvts.getRawParameterValue (PlatzProcessor::kListen)->load() > 0.5f;
    const int s = ! proc.sidechainConnected() ? 0 : (! e.voicePresent() ? 1 : (listening ? 3 : 2));
    if (s != status) { status = s; repaint(); }
}

void PlatzEditor::paint (juce::Graphics& g)
{
    FatboardLookAndFeel::paintBoard (g, getLocalBounds());
    auto r = getLocalBounds().reduced (28);
    r.removeFromTop (56); r.removeFromBottom (28);
    auto claim = r.removeFromTop (74);
    auto left = claim.removeFromLeft (claim.getWidth() / 2);
    g.setColour (ink); g.setFont (FatboardLookAndFeel::display (30.0f));
    g.drawText ("BEAT MOVES.", left.removeFromTop (37), juce::Justification::centredLeft, false);
    g.setColour (lnf.accentInk); g.drawText ("VOICE SITS.", left, juce::Justification::centredLeft, false);

    static const char* lines[4] = { "No vocal on the sidechain yet. Put me on the beat bus and send the vocal to my sidechain.",
                                    "Vocal linked. Waiting for the voice.",
                                    "Vocal linked. The line shows where the beat steps back right now.",
                                    "Listening to what is taken out of the beat. Switch Listen off when you are done." };
    g.setColour (status == 0 || status == 3 ? lnf.accentInk : inkSoft); g.setFont (FatboardLookAndFeel::body (12.5f));
    g.drawFittedText (lines[juce::jlimit (0, 3, status)], claim.reduced (0, 8), juce::Justification::centredRight, 3);

    g.setColour (inkSoft);
    g.drawText ("Kick and 808 never move. Space: how much room. Focus: centre only, the sides stay wide. Double-click resets.", r.removeFromBottom (24), juce::Justification::centred, false);
}

void PlatzEditor::resized()
{
    auto r = getLocalBounds().reduced (28);
    header.setBounds (r.removeFromTop (56));
    footer.setBounds (r.removeFromBottom (28));
    r.removeFromTop (74);          // claim
    r.removeFromBottom (24);       // hint
    curveView.setBounds (r.removeFromTop (130));
    r.removeFromTop (10);

    auto low = r.removeFromBottom (62);                         // speed pills + listen + mark
    speed->setBounds (low.removeFromLeft (330));
    activity.setBounds (low.removeFromRight (40).withTrimmedTop (18).withSizeKeepingCentre (30, 30));
    low.removeFromRight (14);
    listen.setBounds (low.removeFromRight (110).withTrimmedTop (18).withHeight (38));
    r.removeFromBottom (10);

    auto rightCol = r.removeFromRight (200);
    r.removeFromRight (16);
    const int big = juce::jmin (r.getWidth(), r.getHeight());
    spaceKnob.setBounds (r.withSizeKeepingCentre (big, big));
    const int small = juce::jmin (180, rightCol.getHeight());
    focusKnob.setBounds (rightCol.withSizeKeepingCentre (small, small));
}
