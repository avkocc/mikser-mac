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

// ---------------------------------------------------------------- the board
void FatboardLookAndFeel::paintBoard (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    // The face: light anodised aluminium (Assets/Aluminium.jpg, made for Fatboard), shown 1:1 from its top left corner.
    if (bounds.isEmpty()) return;
    const auto metal = juce::ImageCache::getFromMemory (FatboardAssets::Aluminium_jpg, FatboardAssets::Aluminium_jpgSize);
    const int faceH = bounds.getHeight() - edgeHeight;
    if (metal.isValid())
    {
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (bounds.withHeight (faceH));
        if (bounds.getWidth() <= metal.getWidth() && faceH <= metal.getHeight()) g.drawImageAt (metal, bounds.getX(), bounds.getY());
        else g.drawImage (metal, bounds.withHeight (faceH).toFloat(), juce::RectanglePlacement::fillDestination);
    }
    else { g.setGradientFill (juce::ColourGradient (walnut, 0.0f, 0.0f, walnutLow, 0.0f, (float) faceH, false)); g.fillRect (bounds.withHeight (faceH)); }
    // the polished chamfer at the top, and the edge along the bottom: a band of darker metal with a bright line where it turns
    g.setColour (juce::Colours::white.withAlpha (0.85f)); g.fillRect (bounds.withHeight (1));
    auto edge = bounds.withTop (bounds.getY() + faceH).toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xFFB9BBC2), 0.0f, edge.getY(), juce::Colour (0xFF7E8088), 0.0f, edge.getBottom(), false)); g.fillRect (edge);
    g.setColour (juce::Colours::white.withAlpha (0.9f)); g.fillRect (edge.withHeight (1.0f));
    g.setColour (juce::Colours::black.withAlpha (0.18f)); g.fillRect (edge.withHeight (1.0f).translated (0.0f, 1.0f));
}

void FatboardLookAndFeel::drawInlay (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    // A pane of black glass let into the metal: a bright lower lip, a dark upper one, the glass, and a soft reflection across its top half.
    radius = juce::jmin (radius * 1.7f, r.getHeight() * 0.5f, r.getWidth() * 0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.90f)); g.fillRoundedRectangle (r.translated (0.0f, 1.0f).expanded (0.6f), radius + 0.6f);
    g.setColour (juce::Colours::black.withAlpha (0.28f)); g.fillRoundedRectangle (r.translated (0.0f, -0.8f).expanded (0.6f), radius + 0.6f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xFF1B1B1E), 0.0f, r.getY(), juce::Colour (0xFF09090B), 0.0f, r.getBottom(), false)); g.fillRoundedRectangle (r, radius);
    juce::Graphics::ScopedSaveState save (g); juce::Path clip; clip.addRoundedRectangle (r, radius); g.reduceClipRegion (clip);
    juce::Path gloss; gloss.startNewSubPath (r.getX(), r.getY()); gloss.lineTo (r.getRight(), r.getY()); gloss.lineTo (r.getRight(), r.getY() + r.getHeight() * 0.18f);
    gloss.quadraticTo (r.getCentreX(), r.getY() + r.getHeight() * 0.55f, r.getX(), r.getY() + r.getHeight() * 0.42f); gloss.closeSubPath();
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.085f), 0.0f, r.getY(), juce::Colours::white.withAlpha (0.015f), 0.0f, r.getY() + r.getHeight() * 0.5f, false)); g.fillPath (gloss);
}

void FatboardLookAndFeel::glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float amount)
{
    using S = juce::PathStrokeType;
    if (amount > 0.01f)
        for (auto [extra, alpha] : { std::pair<float, float> { 9.0f, 0.10f }, { 3.5f, 0.24f } })
        { g.setColour (c.withAlpha (alpha * amount)); g.strokePath (p, S (width + extra * (0.6f + width * 0.07f), S::curved, S::rounded)); }
    g.setColour (c); g.strokePath (p, S (width, S::curved, S::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.22f * amount)); g.strokePath (p, S (juce::jmax (1.0f, width * 0.28f), S::curved, S::rounded));    // the hot core of the light
}

FatboardLookAndFeel::FatboardLookAndFeel (juce::Colour accentColour) : accent (accentColour), accentInk (inkFor (accentColour))
{
    loadTypefaces();
    setColour (juce::ResizableWindow::backgroundColourId, walnutLow);
    setColour (juce::Slider::rotarySliderFillColourId, accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, ring);
    setColour (juce::Slider::thumbColourId, accent);
    setColour (juce::Label::textColourId, bone);
    setColour (juce::TextButton::buttonColourId, panel);
    setColour (juce::TextButton::buttonOnColourId, accentInk);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::TooltipWindow::backgroundColourId, panel);
    setColour (juce::TooltipWindow::textColourId, bone);
    setColour (juce::ComboBox::backgroundColourId, panel);
    setColour (juce::ComboBox::textColourId, bone);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::arrowColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, bone);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accentInk);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

void FatboardLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) width, (float) height).reduced (1.0f);
    const float radius = r.getHeight() * 0.5f;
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
    g.fillRoundedRectangle (0, 0, (float) width, (float) height, 12.0f);
    g.setColour (line);
    g.drawRoundedRectangle (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f, 12.0f, 1.0f);
}

void FatboardLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                             bool isHighlighted, bool isTicked, bool, const juce::String& text,
                                             const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator) { g.setColour (line); g.fillRect (area.reduced (10, 0).withHeight (1).withY (area.getCentreY())); return; }
    auto r = area.toFloat().reduced (6.0f, 1.0f);
    if (isHighlighted && isActive) { g.setColour (accent); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); }
    g.setColour (isHighlighted && isActive ? black : (isActive ? bone : grey));
    g.setFont (isTicked ? bodyBold (15.0f) : body (15.0f));
    g.drawText (text, r.reduced (12.0f, 0.0f), juce::Justification::centredLeft, false);
    if (isTicked) { g.setColour (isHighlighted ? black : accent); g.fillEllipse (r.getRight() - 18.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f); }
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
    const float size = (float) px - 6.0f; const juce::Point<float> centre ((float) px * 0.5f, (float) px * 0.5f); const float angle = 0.0f;
    const float ringW = juce::jmax (3.0f, size * 0.034f), ringR = size * 0.5f - ringW * 0.5f - juce::jmax (4.0f, size * 0.04f);
    const float bodyR = ringR - ringW * 0.5f - juce::jmax (5.0f, size * 0.06f);
    auto polar = [&] (float a, float r) { return juce::Point<float> (centre.x + std::sin (a) * r, centre.y - std::cos (a) * r); };
    // a soft, wide shadow under the knob
    for (int i = 9; i >= 1; --i)
    {
        const float grow = (float) i * size * 0.011f;
        g.setColour (juce::Colours::black.withAlpha (0.030f));
        g.fillEllipse (juce::Rectangle<float> ((bodyR + grow) * 2.0f, (bodyR + grow) * 2.0f).withCentre ({ centre.x, centre.y + size * 0.055f }));
    }

    // rim: knurled aluminium
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xFFFDFDFE), centre.x, body.getY(), juce::Colour (0xFF8D9098), centre.x, body.getBottom(), false)); g.fillEllipse (body);
    const int teeth = juce::jlimit (36, 120, (int) (bodyR * 1.5f));
    for (int i = 0; i < teeth; ++i)
    {
        const float a = angle + juce::MathConstants<float>::twoPi * (float) i / (float) teeth;
        g.setColour ((i & 1) ? juce::Colours::black.withAlpha (0.20f) : juce::Colours::white.withAlpha (0.55f)); g.drawLine ({ polar (a, bodyR * 0.88f), polar (a, bodyR - 0.6f) }, juce::jmax (0.8f, bodyR * 0.02f));
    }
    g.setColour (juce::Colours::black.withAlpha (0.22f)); g.drawEllipse (body, 1.0f);

    // cap: polished, with the faint cone of reflections a lathe leaves
    const float capR = bodyR * 0.86f; const auto cap = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xFFF7F7F9), centre.x, cap.getY(), juce::Colour (0xFFC3C5CB), centre.x, cap.getBottom(), false)); g.fillEllipse (cap);
    {
        juce::Graphics::ScopedSaveState save (g); juce::Path clip; clip.addEllipse (cap); g.reduceClipRegion (clip);
        const int wedges = 144;
        for (int i = 0; i < wedges; ++i)
        {
            const float a0 = juce::MathConstants<float>::twoPi * (float) i / (float) wedges, a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) wedges + 0.02f;
            const float v = std::cos (2.0f * (a0 - 0.75f));
            juce::Path wedge; wedge.startNewSubPath (centre); wedge.lineTo (polar (a0, capR * 1.1f)); wedge.lineTo (polar (a1, capR * 1.1f)); wedge.closeSubPath();
            g.setColour (v > 0.0f ? juce::Colours::white.withAlpha (0.60f * std::pow (v, 1.8f)) : juce::Colours::black.withAlpha (0.13f * std::pow (-v, 1.8f))); g.fillPath (wedge);
        }
    }
    g.setColour (juce::Colours::black.withAlpha (0.20f)); g.drawEllipse (cap, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.85f)); g.drawEllipse (cap.reduced (1.2f), 0.9f);
    if (! on) { g.setColour (juce::Colours::white.withAlpha (0.35f)); g.fillEllipse (body); }

    return knobCache.emplace (key, std::move (img)).first->second;
}

void FatboardLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                                            float startAngle, float endAngle, juce::Slider& s)
{
    // Turned aluminium, like a watch crown seen from the front: a ring of light around it, a finely knurled rim,
    // a flat polished cap and a small coloured mark as pointer.
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const bool on = s.isEnabled(); const auto lit = on ? accentInk : juce::Colour (0xFFA9ABB2);
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const float ringW = juce::jmax (3.0f, size * 0.034f), ringR = size * 0.5f - ringW * 0.5f - juce::jmax (4.0f, size * 0.04f);
    const float bodyR = ringR - ringW * 0.5f - juce::jmax (5.0f, size * 0.06f);
    auto polar = [&] (float a, float r) { return juce::Point<float> (centre.x + std::sin (a) * r, centre.y - std::cos (a) * r); };

    // the ring: a groove milled into the panel, filled with light up to the value
    juce::Path track; track.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, endAngle, true);
    g.setColour (juce::Colours::white.withAlpha (0.9f)); g.strokePath (track, juce::PathStrokeType (ringW + 1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (0.0f, 0.9f));
    g.setColour (juce::Colour (0xFFB3B5BC)); g.strokePath (track, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (sliderPos > 0.001f)
    {
        juce::Path val; val.addCentredArc (centre.x, centre.y, ringR, ringR, 0.0f, startAngle, angle, true);
        if (on) for (auto [extra, alpha] : { std::pair<float, float> { 9.0f, 0.07f }, { 5.0f, 0.12f }, { 2.5f, 0.18f } }) { g.setColour (accent.withAlpha (alpha)); g.strokePath (val, juce::PathStrokeType (ringW + extra, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        g.setColour (lit); g.strokePath (val, juce::PathStrokeType (ringW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colours::white.withAlpha (0.35f)); g.strokePath (val, juce::PathStrokeType (juce::jmax (1.0f, ringW * 0.28f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (0.0f, -ringW * 0.18f));
    }

    // shadow, rim and cap never change while you turn: they come from a picture drawn once per size
    {
        const int px = juce::roundToInt (size + 6.0f);
        g.setOpacity (1.0f);                                           // a picture is drawn with the opacity of the last colour set
        g.drawImageAt (knobBody (px, on), juce::roundToInt (centre.x - (float) px * 0.5f), juce::roundToInt (centre.y - (float) px * 0.5f));
    }
    const float capR = bodyR * 0.86f;

    // pointer: a short coloured mark near the rim
    const float pw = juce::jmax (2.4f, size * 0.026f);
    juce::Path ptr; ptr.startNewSubPath (polar (angle, capR * 0.52f)); ptr.lineTo (polar (angle, capR * 0.86f));
    g.setColour (lit); g.strokePath (ptr, juce::PathStrokeType (pw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void FatboardLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                                bool over, bool down)
{
    // A glossy capsule. Off: white glass on the metal. On: filled with the plugin's colour.
    auto r = b.getLocalBounds().toFloat().reduced (1.5f, 2.5f);
    const float radius = r.getHeight() * 0.5f;
    g.setColour (juce::Colours::black.withAlpha (0.10f)); g.fillRoundedRectangle (r.translated (0.0f, 1.6f).expanded (0.5f), radius + 0.5f);          // soft shadow
    if (b.getToggleState())
    {
        const auto c = down ? accentInk.darker (0.12f) : accentInk;
        g.setColour (accent.withAlpha (0.22f)); g.fillRoundedRectangle (r.expanded (2.0f), radius + 2.0f);
        g.setGradientFill (juce::ColourGradient (c.brighter (0.28f), 0.0f, r.getY(), c, 0.0f, r.getBottom(), false)); g.fillRoundedRectangle (r, radius);
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xFFFFFFFF), 0.0f, r.getY(), juce::Colour (down ? 0xFFD9DADF : 0xFFE9EAEE), 0.0f, r.getBottom(), false)); g.fillRoundedRectangle (r, radius);
        if (over && ! down) { g.setColour (juce::Colours::white.withAlpha (0.5f)); g.fillRoundedRectangle (r, radius); }
        g.setColour (juce::Colours::black.withAlpha (0.16f)); g.drawRoundedRectangle (r, radius, 1.0f);
    }
    // the gloss: a bright band across the upper half
    auto top = r.reduced (2.0f, 1.5f).withHeight (r.getHeight() * 0.46f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (b.getToggleState() ? 0.38f : 0.75f), 0.0f, top.getY(), juce::Colours::white.withAlpha (0.0f), 0.0f, top.getBottom(), false)); g.fillRoundedRectangle (top, top.getHeight() * 0.5f);
}

void FatboardLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.getToggleState() ? juce::Colours::white : (b.isEnabled() ? ink : inkSoft.withAlpha (0.6f)));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (8, 0), juce::Justification::centred, 1);
}
