#pragma once
#include <map>
#include <juce_gui_basics/juce_gui_basics.h>

// ============================================================================
//  Fatboard look 2 – the name taken literally: every plugin is a thick board of dark walnut.
//  You look down on the face (grain, drawn once and cached), the bottom shows the edge of the
//  board with its layers. Controls are modern black parts set into / standing on the wood,
//  lit in one accent colour per plugin. Palette and fonts in one place.
// ============================================================================
namespace FatboardColours
{
    const juce::Colour ink     { 0xFF1D1D1F };   // text on the aluminium
    const juce::Colour inkSoft { 0xFF5C5C62 };   // labels on the aluminium
    const juce::Colour black   { 0xFF0B0A09 };   // knob bodies, text on the accent colour
    const juce::Colour panel   { 0xFF111113 };   // black inlays set into the wood (displays, switches)
    const juce::Colour line    { 0xFF2C2C30 };   // hairlines inside inlays
    const juce::Colour ring    { 0x33000000 };   // the unlit part of a knob's ring: a groove in the wood
    const juce::Colour walnut  { 0xFFECEDF1 };   // the face of the board, top
    const juce::Colour walnutLow { 0xFFD3D5DB }; // ... and bottom
    const juce::Colour yellow  { 0xFFF5E100 };   // Scrub / brand
    const juce::Colour ember   { 0xFFFF5A1F };   // Harun
    const juce::Colour ice     { 0xFF4FD8FF };   // free (was Korrent)
    const juce::Colour lime    { 0xFFC8FF00 };   // free (was Spit)
    const juce::Colour magenta { 0xFFFF3DA6 };   // Smash
    const juce::Colour mint    { 0xFF2EE6A6 };   // Sog (reverse reverb)
    const juce::Colour violet  { 0xFFA98BFF };   // Samt (optical leveller)
    const juce::Colour bone    { 0xFFF5F5F7 };   // main text: warm white
    const juce::Colour grey    { 0xFFB4B4BA };   // labels printed on the wood (light tan, readable on walnut and on inlays)
    const juce::Colour dim     { 0xFF6E6E74 };   // switched off
}

class FatboardLookAndFeel : public juce::LookAndFeel_V4
{
public:
    explicit FatboardLookAndFeel (juce::Colour accentColour = FatboardColours::yellow);
    juce::Colour accent;      // the light: bright, for glows and everything on the black glass
    juce::Colour accentInk;   // the same colour as it reads on the aluminium (deeper)
    /** The still part of a knob (shadow, rim, cap), drawn once per size and kept: turning a knob then only redraws the ring and the pointer. */
    const juce::Image& knobBody (int size, bool enabled);
    std::map<int, juce::Image> knobCache;

    static juce::Font display (float height);   // Inter SemiBold: clean and neutral – names, claims, numbers
    static juce::Font displayBold (float height); // Inter SemiBold, small and slightly spaced: labels
    static juce::Font body (float height);      // Inter Medium
    static juce::Font bodyBold (float height);  // Inter SemiBold

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton, bool isButtonDown) override;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon,
                            const juce::Colour* textColour) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getLabelFont (juce::Label&) override;

    /** The board itself: walnut face with grain, and the layered edge along the bottom. Fills the whole editor. */
    static void paintBoard (juce::Graphics&, juce::Rectangle<int> bounds);
    static constexpr int edgeHeight = 14;
    /** A black part set into the wood: fill, a shadow under its upper lip, a light catch on the lower one. */
    static void drawInlay (juce::Graphics&, juce::Rectangle<float> area, float cornerRadius);
    /** A lit line: the path stroked in the colour with a soft halo around it. amount 0..1. */
    static void glowStroke (juce::Graphics&, const juce::Path&, juce::Colour, float width, float amount = 1.0f);

    /** Draws the three-bar mark into the given bounds. activity 0..1 lights the bars up. */
    static void drawMark (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour colour, float activity = 1.0f);

    /** Accent of the LookAndFeel a component is using (falls back to brand yellow). */
    /** The accent as it reads on light metal: the same hue, deeper. Yellow turns to gold, mint to a clear green. */
    static juce::Colour inkFor (juce::Colour accentColour)
    {
        float h, sat, v; accentColour.getHSB (h, sat, v);
        if (h > 0.11f && h < 0.20f) { h = 0.105f; return juce::Colour::fromHSV (h, juce::jmax (sat, 0.95f), 0.86f, 1.0f); }      // yellow: gold, not olive
        const float lum = 0.2126f * accentColour.getFloatRed() + 0.7152f * accentColour.getFloatGreen() + 0.0722f * accentColour.getFloatBlue();
        return juce::Colour::fromHSV (h, juce::jmin (1.0f, juce::jmax (sat, 0.78f)), juce::jlimit (0.42f, 0.92f, v * (lum > 0.5f ? 0.50f / lum : 1.0f) + 0.12f), 1.0f);
    }
    static juce::Colour inkOf (const juce::Component& c) { return inkFor (accentOf (c)); }
    static juce::Colour accentOf (const juce::Component& c)
    {
        if (auto* l = dynamic_cast<const FatboardLookAndFeel*> (&c.getLookAndFeel())) return l->accent;
        return FatboardColours::yellow;
    }

private:
    static juce::Typeface::Ptr interMedium, interSemiBold;
    static void loadTypefaces();
};
