#include "FatboardLookAndFeel.h"
#include "BinaryData.h"

using namespace FatboardColours;

juce::Typeface::Ptr FatboardLookAndFeel::interMedium;
juce::Typeface::Ptr FatboardLookAndFeel::interSemiBold;

void FatboardLookAndFeel::loadTypefaces()
{
    if (interMedium != nullptr) return;
    interMedium   = juce::Typeface::createSystemTypefaceFor (FatboardAssets::InterMedium_ttf,   FatboardAssets::InterMedium_ttfSize);
    interSemiBold = juce::Typeface::createSystemTypefaceFor (FatboardAssets::InterSemiBold_ttf, FatboardAssets::InterSemiBold_ttfSize);
}

static juce::Font fontFor (juce::Typeface::Ptr tf, float height, float kerning = 0.0f)
{
    if (tf == nullptr) return juce::Font (juce::FontOptions (height));
    return juce::Font (juce::FontOptions (tf).withHeight (height)).withExtraKerningFactor (kerning);
}

// One family for everything, like a system font: big and tight for names and numbers, small and open for labels
juce::Font FatboardLookAndFeel::display (float h)     { loadTypefaces(); return fontFor (interSemiBold, h * 1.08f, -0.025f); }
juce::Font FatboardLookAndFeel::displayBold (float h) { loadTypefaces(); return fontFor (interSemiBold, h * 0.98f, 0.06f); }
juce::Font FatboardLookAndFeel::body (float h)        { loadTypefaces(); return fontFor (interMedium, h); }
juce::Font FatboardLookAndFeel::bodyBold (float h)    { loadTypefaces(); return fontFor (interSemiBold, h); }

// ---------------------------------------------------------------- the panel
void FatboardLookAndFeel::paintBoard (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    // Flat slate, a touch lighter at the top. Along the bottom a slim darker strip closes the window.
    if (bounds.isEmpty()) return;
    const int faceH = bounds.getHeight() - edgeHeight; const auto face = bounds.withHeight (faceH).toFloat();
    g.setGradientFill (juce::ColourGradient (walnut, 0.0f, face.getY(), walnutLow, 0.0f, face.getBottom(), false)); g.fillRect (face);
    g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillRect (bounds.withHeight (1));
    auto edge = bounds.withTop (bounds.getY() + faceH).toFloat();
    g.setColour (juce::Colour (0xFF1E2227)); g.fillRect (edge);
    g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (edge.withHeight (1.0f));
}

void FatboardLookAndFeel::drawInlay (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    // A display: darker than the panel, flat, with a fine dark outline and the faintest light line under it.
    radius = juce::jmin (radius, 8.0f, r.getHeight() * 0.5f, r.getWidth() * 0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xFF191C21), 0.0f, r.getY(), juce::Colour (0xFF131619), 0.0f, r.getBottom(), false)); g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

void FatboardLookAndFeel::glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float amount)
{
    using S = juce::PathStrokeType;
    if (amount > 0.01f)
        for (auto [extra, alpha] : { std::pair<float, float> { 7.0f, 0.06f }, { 3.0f, 0.16f } })
        { g.setColour (c.withAlpha (alpha * amount)); g.strokePath (p, S (width + extra * (0.6f + width * 0.07f), S::curved, S::rounded)); }
    g.setColour (c); g.strokePath (p, S (width, S::curved, S::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.14f * amount)); g.strokePath (p, S (juce::jmax (1.0f, width * 0.28f), S::curved, S::rounded));    // a lighter core
}

FatboardLookAndFeel::FatboardLookAndFeel (juce::Colour accentColour) : accent (accentColour), accentInk (inkFor (accentColour))
{
    loadTypefaces();
    setColour (juce::ResizableWindow::backgroundColourId, walnutLow);
    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, ring);
    setColour (juce::Slider::thumbColourId, accent);
    setColour (juce::Label::textColourId, bone);
    setColour (juce::TextButton::buttonColourId, raised);
    setColour (juce::TextButton::buttonOnColourId, accentInk);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, textOn (accentInk));
    setColour (juce::TooltipWindow::backgroundColourId, panel);
    setColour (juce::TooltipWindow::textColourId, bone);
    setColour (juce::ComboBox::backgroundColourId, panel);
    setColour (juce::ComboBox::textColourId, bone);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::arrowColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, bone);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accentInk);
    setColour (juce::PopupMenu::highlightedTextColourId, textOn (accentInk));
}

void FatboardLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) width, (float) height).reduced (1.0f);
    const float radius = juce::jmin (7.0f, r.getHeight() * 0.5f);
    drawInlay (g, r, radius);
    if (box.hasKeyboardFocus (true)) { g.setColour (accent); g.drawRoundedRectangle (r, radius, 1.5f); }
    // arrow
    juce::Path p;
    const float cx = r.getRight() - 18.0f, cy = r.getCentreY();
    p.addTriangle (cx - 5.0f, cy - 2.5f, cx + 5.0f, cy - 2.5f, cx, cy + 3.5f);
    g.setColour (accent);
    g.fillPath (p);
}

juce::Font FatboardLookAndFeel::getComboBoxFont (juce::ComboBox&) { return bodyBold (15.0f); }

void FatboardLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (14, 1, box.getWidth() - 40, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setJustificationType (juce::Justification::centredLeft);
}

void FatboardLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.setColour (panel);
    g.fillRoundedRectangle (0, 0, (float) width, (float) height, 8.0f);
    g.setColour (rim);
    g.drawRoundedRectangle (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f, 8.0f, 1.0f);
}

void FatboardLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                             bool isHighlighted, bool isTicked, bool, const juce::String& text,
                                             const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator) { g.setColour (line); g.fillRect (area.reduced (10, 0).withHeight (1).withY (area.getCentreY())); return; }
    auto r = area.toFloat().reduced (6.0f, 1.0f);
    if (isHighlighted && isActive) { g.setColour (accentInk); g.fillRoundedRectangle (r, 5.0f); }
    g.setColour (isHighlighted && isActive ? textOn (accentInk) : (isActive ? bone : grey));
    g.setFont (isTicked ? bodyBold (15.0f) : body (15.0f));
    g.drawText (text, r.reduced (12.0f, 0.0f), juce::Justification::centredLeft, false);
    if (isTicked) { g.setColour (isHighlighted ? textOn (accentInk) : accent); g.fillEllipse (r.getRight() - 18.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f); }
}

juce::Font FatboardLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return bodyBold (juce::jmin (15.0f, buttonHeight * 0.45f));
}

juce::Font FatboardLookAndFeel::getLabelFont (juce::Label& l)
{
    return l.getFont();
}

void FatboardLookAndFeel::drawMark (juce::Graphics& g, juce::Rectangle<float> b, juce::Colour colour, float activity)
{
    // three bars: thin, medium, fat – proportions from the brand mark (36-unit grid)
    const float u = b.getHeight() / 36.0f;
    const float x = b.getX() + 4.0f * u;
    const float w = 28.0f * u;
    const float heights[3] = { 4.0f, 7.0f, 10.0f };
    const float ys[3]      = { 5.0f, 12.0f, 22.0f };
    for (int i = 0; i < 3; ++i)
    {
        // activity lights bars progressively: thin bar lights first, fat bar last
        const float threshold = (float) i / 3.0f;
        const float lit = juce::jlimit (0.0f, 1.0f, (activity - threshold) * 3.0f);
        g.setColour (dim.interpolatedWith (colour, lit));
        g.fillRoundedRectangle (x, b.getY() + ys[i] * u, w, heights[i] * u, heights[i] * u * 0.5f);
    }
}

const juce::Image& FatboardLookAndFeel::knobBody (int px, bool on)
{
    const int key = px * 2 + (on ? 1 : 0); auto it = knobCache.find (key); if (it != knobCache.end()) return it->second;
    juce::Image img (juce::Image::ARGB, px, px, true); juce::Graphics g (img);
    const float size = (float) px - 6.0f; const juce::Point<float> centre ((float) px * 0.5f, (float) px * 0.5f);
    const float ringW = juce::jmax (3.0f, size * 0.05f), ringR = size * 0.5f - ringW * 0.5f - juce::jmax (2.0f, size * 0.02f);
    const float bodyR = ringR - ringW * 0.5f - juce::jmax (5.0f, size * 0.07f);
    // a short, soft shadow: the knob stands a little above the panel
    for (int i = 4; i >= 1; --i)
    {
        const float grow = (float) i * size * 0.012f;
        g.setColour (juce::Colours::black.withAlpha (0.07f));
        g.fillEllipse (juce::Rectangle<float> ((bodyR + grow) * 2.0f, (bodyR + grow) * 2.0f).withCentre ({ centre.x, centre.y + size * 0.03f }));
    }
    // the body: one flat disc, a touch lighter at the top, a fine dark outline and a hair of light on its upper edge
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xFF4B535E) : juce::Colour (0xFF3A4048), centre.x, body.getY(), on ? juce::Colour (0xFF373D45) : juce::Colour (0xFF30353C), centre.x, body.getBottom(), false)); g.fillEllipse (body);
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawEllipse (body, 1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (on ? 0.16f : 0.07f), centre.x, body.getY(), juce::Colours::white.withAlpha (0.0f), centre.x, body.getCentreY(), false)); g.drawEllipse (body.reduced (1.2f), 1.0f);
    return knobCache.emplace (key, std::move (img)).first->second;
}

void FatboardLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                                            float startAngle, float endAngle, juce::Slider& s)
{
    // A flat knob: a dark disc with a light pointer, and around it a ring that fills with the plugin's colour up to the value.
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const bool on = s.isEnabled(); const auto lit = on ? accentInk : dim;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const float ringW = juce::jmax (3.0f, size * 0.05f), ringR = size * 0.5f - ringW * 0.5f - juce::jmax (2.0f, size * 0.02f);
    const float bodyR = ringR - ringW * 0.5f - juce::jmax (5.0f, size * 0.07f);
    auto polar = [&] (float a, float r) { return juce::Point<float> (centre.x + std::sin (a) * r, centre.y - std::cos (a) * r); };
    using S = juce::PathStrokeType;

    juce::Path track; track.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, endAngle, true);
    g.setColour (ring); g.strokePath (track, S (ringW, S::curved, S::rounded));
    if (sliderPos > 0.001f)
    {
        juce::Path val; val.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, angle, true);
        if (on) { g.setColour (accent.withAlpha (0.10f)); g.strokePath (val, S (ringW + 5.0f, S::curved, S::rounded)); }
        g.setColour (lit); g.strokePath (val, S (ringW, S::curved, S::rounded));
    }

    // shadow and body never change while you turn: they come from a picture drawn once per size
    {
        const int px = juce::roundToInt (size + 6.0f);
        g.setOpacity (1.0f);                                           // a picture is drawn with the opacity of the last colour set
        g.drawImageAt (knobBody (px, on), juce::roundToInt (centre.x - (float) px * 0.5f), juce::roundToInt (centre.y - (float) px * 0.5f));
    }

    // pointer: a light line from the middle towards the edge
    juce::Path ptr; ptr.startNewSubPath (polar (angle, bodyR * 0.34f)); ptr.lineTo (polar (angle, bodyR * 0.80f));
    g.setColour (on ? ink : dim); g.strokePath (ptr, S (juce::jmax (2.2f, size * 0.030f), S::curved, S::rounded));
}

void FatboardLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                                bool over, bool down)
{
    // A flat switch with soft corners. Off: a raised part of the panel. On: filled with the plugin's colour.
    auto r = b.getLocalBounds().toFloat().reduced (1.5f, 2.5f);
    const float radius = juce::jmin (7.0f, r.getHeight() * 0.5f);
    if (b.getToggleState())
    {
        g.setColour (down ? accentInk.darker (0.15f) : over ? accentInk.brighter (0.10f) : accentInk); g.fillRoundedRectangle (r, radius);
    }
    else
    {
        g.setColour (down ? raised.darker (0.20f) : over ? raised.brighter (0.12f) : raised); g.fillRoundedRectangle (r, radius);
        g.setColour (rim.withAlpha (b.isEnabled() ? 1.0f : 0.5f)); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }
}

void FatboardLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.getToggleState() ? textOn (accentInk) : (b.isEnabled() ? ink : inkSoft.withAlpha (0.6f)));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (8, 0), juce::Justification::centred, 1);
}
