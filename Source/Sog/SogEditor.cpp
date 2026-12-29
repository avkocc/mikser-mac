#include "SogEditor.h"

using namespace FatboardColours;

// ---------------------------------------------------------------- SwellView
void SwellView::setSwell (const juce::AudioBuffer<float>& b, bool startsOnWord)
{
    peaks.clear(); after = startsOnWord;
    const int n = b.getNumSamples(), cols = 220;
    if (n >= cols)
        for (int c = 0; c < cols; ++c)
        {
            const int a = (int) ((juce::int64) c * n / cols), z = (int) ((juce::int64) (c + 1) * n / cols);
            float p = 0.0f; for (int ch = 0; ch < b.getNumChannels(); ++ch) p = juce::jmax (p, b.getMagnitude (ch, a, z - a));
            peaks.push_back (p);
        }
    repaint();
}

void SwellView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const auto accent = FatboardLookAndFeel::accentOf (*this);
    FatboardLookAndFeel::drawInlay (g, r, 12.0f);
    auto in = r.reduced (16.0f, 14.0f);
    auto text = in.removeFromBottom (22.0f);
    if (peaks.empty())
    {
        // input meter while waiting, so you see that sound is arriving
        g.setColour (line); g.fillRoundedRectangle (in.withSizeKeepingCentre (in.getWidth() * 0.6f, 6.0f), 3.0f);
        g.setColour (accent); g.fillRoundedRectangle (in.withSizeKeepingCentre (in.getWidth() * 0.6f, 6.0f).withWidth (in.getWidth() * 0.6f * juce::jlimit (0.0f, 1.0f, meter * 1.5f)), 3.0f);
    }
    else
    {
        const float w = in.getWidth() / (float) peaks.size(), mid = in.getCentreY();
        float mx = 1.0e-4f; for (float p : peaks) mx = juce::jmax (mx, p);
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const float h = juce::jmax (1.5f, in.getHeight() * 0.5f * std::sqrt (peaks[i] / mx));
            const float prog = (float) i / (float) peaks.size();
            g.setColour (accent.withAlpha (0.35f + 0.65f * (after ? 1.0f - prog : prog)));
            g.fillRect (juce::Rectangle<float> (in.getX() + (float) i * w, mid - h, juce::jmax (1.0f, w - 1.0f), h * 2.0f));
        }
        // where the word lands
        g.setColour (bone); g.fillRect (juce::Rectangle<float> (after ? in.getX() : in.getRight() - 2.0f, in.getY(), 2.0f, in.getHeight()));
    }
    g.setColour (peaks.empty() ? grey : bone.withAlpha (0.9f));
    g.setFont (FatboardLookAndFeel::body (12.5f));
    g.drawText (status, text, juce::Justification::centred, false);
}

void SwellView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStarted || peaks.empty() || ! makeFile || e.getDistanceFromDragStart() < 8) return;
    dragStarted = true;
    const auto f = makeFile();
    if (f.existsAsFile() && juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this) && onDragged) onDragged();
}

// ---------------------------------------------------------------- the pads
static const juce::Colour swellAmber { 0xFFFFB02E }, swellSky { 0xFF5AA9FF };
void HoldPad::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); const auto accent = FatboardLookAndFeel::accentOf (*this);
    FatboardLookAndFeel::drawInlay (g, r, 14.0f);
    const auto face = r.reduced (5.0f);
    g.setColour (accent.withAlpha (holding ? 0.92f : 0.16f)); g.fillRoundedRectangle (face, 10.0f);
    g.setColour (accent.withAlpha (holding ? 1.0f : 0.6f)); g.drawRoundedRectangle (face.reduced (0.75f), 10.0f, 1.5f);
    auto in = face.reduced (14.0f, 12.0f);
    // what is coming in right now, so it is plain that there is something to catch
    auto bar = in.removeFromBottom (5.0f); g.setColour ((holding ? black : bone).withAlpha (0.25f)); g.fillRoundedRectangle (bar, 2.5f);
    g.setColour (holding ? black : accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, level * 1.5f)), 2.5f);
    in.removeFromBottom (8.0f);
    const auto text = holding ? black : bone;
    g.setColour (text); g.setFont (FatboardLookAndFeel::display (26.0f));
    g.drawText (holding ? "CATCHING" : "HOLD", in.removeFromTop (in.getHeight() * 0.5f), juce::Justification::centredBottom, false);
    g.setFont (FatboardLookAndFeel::body (12.5f)); g.setColour (text.withAlpha (0.85f));
    g.drawFittedText (holding ? "let go when the part is over"
                      : has ? "to catch another part\ngot " + juce::String (seconds, 1) + " s"
                            : "while the word or the phrase plays", in.toNearestInt(), juce::Justification::centredTop, 2);
}

void MovePad::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    FatboardLookAndFeel::drawInlay (g, r, 11.0f);
    const auto face = r.reduced (4.0f);
    g.setColour (colour.withAlpha (chosen ? 0.92f : 0.13f)); g.fillRoundedRectangle (face, 8.0f);
    g.setColour (colour.withAlpha (chosen ? 1.0f : 0.55f)); g.drawRoundedRectangle (face.reduced (0.75f), 8.0f, 1.5f);
    auto in = face.reduced (8.0f, 7.0f); const auto text = chosen ? black : bone;
    g.setColour (text); g.setFont (FatboardLookAndFeel::display (15.5f)); g.drawText (name, in.removeFromTop (in.getHeight() * 0.58f), juce::Justification::centredBottom, false);
    g.setColour (text.withAlpha (0.7f)); g.setFont (FatboardLookAndFeel::body (11.0f)); g.drawText (where, in, juce::Justification::centredTop, false);
}

// ---------------------------------------------------------------- SogEditor
SogEditor::SogEditor (SogProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);
    addChildComponent (licenseBar); licenseBar.setVisible (proc.license.isEnabled());
    header.power.setVisible (false);                 // the track always passes through
    for (auto* c : std::initializer_list<juce::Component*> { &header, &holdPad, &view, &previewButton, &autoButton, &softKnob, &levelKnob, &footer }) addAndMakeVisible (c);

    // the moves, in the order they are most likely wanted
    struct Move { int type; const char* name; const char* where; juce::Colour colour; const char* tip; };
    const Move moves[8] = {
        { SogRenderer::Repeat,  "Repeat",         "after the word",      swellAmber,   "The phrase answers itself: every answer quieter, darker and further back in the room" },
        { SogRenderer::Reverb,  "Reverse Reverb", "into the word",       mint,    "The swell that pulls into the word" },
        { SogRenderer::Echo,    "Reverse Delay",  "into the word",       swellSky,     "Echoes that come closer and louder until the word lands" },
        { SogRenderer::Stutter, "Stutter",        "into the word",       yellow,  "The start of the word, again and again, rounded and growing into the word" },
        { SogRenderer::Tape,    "Tape Stop",      "instead of the word", ember,   "The word winds down to a standstill and gets dark as it slows" },
        { SogRenderer::Spin,    "DJ Spin",        "into the word",       magenta, "The record is spun back and lands on the word" },
        { SogRenderer::Demon,   "Demon",          "under the word",      violet,  "The same words an octave down, dark and wide, as a shadow under the voice" },
        { SogRenderer::Freeze,  "Freeze",         "after the word",      ice,     "The vowel of the word, held as a soft pad that hangs in the air" } };
    for (int i = 0; i < 8; ++i)
    {
        auto* pad = pads.add (new MovePad (moves[i].name, moves[i].where, moves[i].colour)); padType[(size_t) i] = moves[i].type; pad->setTooltip (moves[i].tip);
        pad->onClick = [this, type = moves[i].type] { proc.applyMove (type); listenNext = true; };
        addAndMakeVisible (pad);
    }
    length = std::make_unique<PillGroup> (*proc.apvts.getParameter (SogProcessor::kLength), "Length in bars"); addAndMakeVisible (*length);
    softAtt  = std::make_unique<SliderAtt> (proc.apvts, SogProcessor::kSoft, softKnob.slider);   softKnob.slider.setDoubleClickReturnValue (true, 0.6);
    levelAtt = std::make_unique<SliderAtt> (proc.apvts, SogProcessor::kLevel, levelKnob.slider); levelKnob.slider.setDoubleClickReturnValue (true, 0.7);
    autoButton.setClickingTogglesState (true);
    autoButton.setTooltip ("Swell plays the clip itself at the spot in the song where it was caught. No dragging.");
    autoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, SogProcessor::kAuto, autoButton);
    previewButton.setTooltip ("Plays the clip together with the caught part, right now");
    previewButton.onClick = [this] { proc.preview(); };
    holdPad.setTooltip ("Hold this down while the word or the phrase plays. Let go when it is over.");
    holdPad.onHold = [this] (bool down) { if (down) { proc.holdDown(); listenNext = true; } else proc.holdUp(); };
    view.makeFile = [this] { return proc.writeWav(); };
    view.onDragged = [this]
    {
        if (proc.apvts.getRawParameterValue (SogProcessor::kAuto)->load() < 0.5f) return;
        proc.setAuto (false); note = "It is in your playlist now. Auto is off, so it does not play twice."; noteUntil = juce::Time::getMillisecondCounter() + 9000u;
    };

    setSize (760, 644);
    startTimerHz (20);
    timerCallback();
}

SogEditor::~SogEditor() { proc.holdUp(); setLookAndFeel (nullptr); }

void SogEditor::timerCallback()
{
    const auto s = proc.getState(); const bool ready = s == SogProcessor::State::Ready;
    if (proc.getRenderCount() != shownRender && ready)
    {
        shownRender = proc.getRenderCount(); view.setSwell (proc.getSwell(), proc.isAfter());
        if (listenNext && ! proc.isSongPlaying()) proc.preview();            // the song stands still: let it be heard at once. While it runs, Auto plays it in its place.
        listenNext = false;
    }
    if (! ready && shownState == SogProcessor::State::Ready) view.setSwell ({});
    shownState = s;
    const bool autoOn = proc.apvts.getRawParameterValue (SogProcessor::kAuto)->load() > 0.5f;
    juce::String status;
    if (proc.isHolding())  status = "Catching. Let go when the part is over.";
    else if (! ready)      status = "Hold the big pad while the word or the phrase plays.";
    else if (note.isNotEmpty() && juce::Time::getMillisecondCounter() < noteUntil) status = note;
    else if (autoOn && proc.knowsPosition()) status = proc.isAutoPlaying() ? juce::String ("Playing it now.")
                                                     : "It plays by itself in bar " + juce::String (proc.getWordBar(), 1) + ". To keep it as audio, drag it from here into the playlist.";
    else if (! proc.license.isLicensed())    status = "Demo: Listen works. Log in to drag the clip into your project.";
    else status = juce::String (proc.replacesWord() ? "Drag this into the playlist. Put its START on the word and cut the word out there."
                                : proc.isAfter() ? "Drag this into the playlist. Put its START on the word." : "Drag this into the playlist. Put its END on the word.")
                  + (autoOn ? "  (Auto needs a catch made while the song runs.)" : "");
    view.setStatus (status, proc.getInputLevel());
    holdPad.set (proc.isHolding(), ready, proc.getInputLevel(), proc.getCaptureSeconds());
    previewButton.setEnabled (ready);
    const int move = proc.getMove(); for (int i = 0; i < pads.size(); ++i) pads[i]->setChosen (padType[(size_t) i] == move);
    auto txt = [this] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
    softKnob.setLabel ("Soft " + txt (SogProcessor::kSoft)); levelKnob.setLabel ("Level " + txt (SogProcessor::kLevel));
}

void SogEditor::paint (juce::Graphics& g)
{
    FatboardLookAndFeel::paintBoard (g, getLocalBounds());
    auto r = getLocalBounds().reduced (28);
    r.removeFromTop (56);
    r.removeFromBottom (28);
    auto claim = r.removeFromTop (74);
    auto left = claim.removeFromLeft (claim.getWidth() * 2 / 5);
    g.setColour (ink);
    g.setFont (FatboardLookAndFeel::display (30.0f));
    g.drawText ("CATCH A WORD.", left.removeFromTop (37), juce::Justification::centredLeft, false);
    g.setColour (lnf.accentInk);
    g.drawText ("MAKE IT MOVE.", left, juce::Justification::centredLeft, false);
    g.setColour (inkSoft);
    g.setFont (FatboardLookAndFeel::body (12.5f));
    g.drawFittedText ("Let the song run and hold the pad while a word or a phrase plays. Pick what should happen to it. It plays by itself in the song, and when you like it you drag it into the playlist as audio.",
                      claim.reduced (0, 8), juce::Justification::centredLeft, 3);
    g.drawText ("Soft rounds everything off. Length is how long the move lasts.", r.removeFromBottom (24), juce::Justification::centred, false);
}

void SogEditor::resized()
{
    licenseBar.setBounds (28, 3, getWidth() - 56, 24);
    auto r = getLocalBounds().reduced (28);
    header.setBounds (r.removeFromTop (56));
    footer.setBounds (r.removeFromBottom (28));
    r.removeFromTop (74);
    r.removeFromBottom (24);

    auto top = r.removeFromTop (150);
    holdPad.setBounds (top.removeFromLeft (220)); top.removeFromLeft (12);
    view.setBounds (top);
    r.removeFromTop (12);
    for (int row = 0; row < 2; ++row)
    {
        auto line = r.removeFromTop (62); const int w = line.getWidth() / 4;
        for (int i = 0; i < 4; ++i) pads[row * 4 + i]->setBounds (line.removeFromLeft (w).reduced (3, 0));
        r.removeFromTop (8);
    }
    r.removeFromTop (4);
    auto bottom = r;
    length->setBounds (bottom.removeFromLeft (330).withSizeKeepingCentre (330, juce::jmin (62, bottom.getHeight())));
    autoButton.setBounds (bottom.removeFromRight (84).withSizeKeepingCentre (84, 40)); bottom.removeFromRight (8);
    previewButton.setBounds (bottom.removeFromRight (96).withSizeKeepingCentre (96, 40));
    const int k = juce::jmin (bottom.getWidth() / 2, bottom.getHeight());
    softKnob.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2).withSizeKeepingCentre (k, k)); levelKnob.setBounds (bottom.withSizeKeepingCentre (k, k));
}
