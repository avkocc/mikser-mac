#pragma once
#include <map>
#include <juce_gui_basics/juce_gui_basics.h>

// ============================================================================
//  Mikser look 4 (0.21) – dark and flat, at home in a DAW. A slate panel, darker displays let into it, flat knobs with
//  a ring of light in the plugin's colour, square-ish switches. No metal, no gloss, no knurling: what you see is the
//  setting. (The names "walnut" and "board" are from look 2, when every plugin was a board of wood; they stayed.)
//  Palette and fonts in one place.
// ============================================================================
namespace FatboardColours
{
    const juce::Colour ink     { 0xFFE9ECF0 };   // text on the panel
    const juce::Colour inkSoft { 0xFF98A2AE };   // labels on the panel
    const juce::Colour black   { 0xFF0B0A09 };   // text on the accent colour
    const juce::Colour panel   { 0xFF16191D };   // displays and inlays
    const juce::Colour line    { 0xFF30363D };   // hairlines inside displays
    const juce::Colour ring    { 0xFF1A1D22 };   // the unlit part of a knob's ring, empty bars
    const juce::Colour walnut  { 0xFF2F353D };   // the panel, top
    const juce::Colour walnutLow { 0xFF282D34 }; // ... and bottom
    const juce::Colour raised  { 0xFF3B424B };   // parts that stand on the panel: switches, knob bodies
    const juce::Colour rim     { 0xFF4C5560 };   // their outline
    const juce::Colour groove  { 0x59000000 };   // an empty track on the panel (meters)
    const juce::Colour yellow  { 0xFFF5E100 };   // Scrub / brand
    const juce::Colour ember   { 0xFFFF5A1F };   // Harun
    const juce::Colour ice     { 0xFF4FD8FF };   // free (was Korrent)
    const juce::Colour lime    { 0xFFC8FF00 };   // free (was Spit)
    const juce::Colour magenta { 0xFFFF3DA6 };   // Smash
    const juce::Colour mint    { 0xFF2EE6A6 };   // Sog (reverse reverb)
    const juce::Colour violet  { 0xFFA98BFF };   // Samt (optical leveller)
    const juce::Colour bone    { 0xFFF5F5F7 };   // main text in displays
    const juce::Colour grey    { 0xFFB4B4BA };   // labels in displays
    const juce::Colour dim     { 0xFF646D78 };   // switched off
}

class FatboardLookAndFeel : public juce::LookAndFeel_V4
{
public:
    explicit FatboardLookAndFeel (juce::Colour accentColour = FatboardColours::yellow);
    juce::Colour accent;      // the plugin's colour, for curves and everything in the displays
    juce::Colour accentInk;   // the same colour as it reads on the panel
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

    /** The panel: flat slate, a slim darker strip along the bottom. Fills the whole editor. */
    static void paintBoard (juce::Graphics&, juce::Rectangle<int> bounds);
    static constexpr int edgeHeight = 14;
    /** A display let into the panel: dark, flat, a fine outline. */
    static void drawInlay (juce::Graphics&, juce::Rectangle<float> area, float cornerRadius);
    /** A lit line: the path stroked in the colour with a soft halo around it. amount 0..1. */
    static void glowStroke (juce::Graphics&, const juce::Path&, juce::Colour, float width, float amount = 1.0f);

    /** Draws the three-bar mark into the given bounds. activity 0..1 lights the bars up. */
    static void drawMark (juce::Graphics&, juce::Rectangle<float> bounds, juce::Colour colour, float activity = 1.0f);

    /** The accent as it reads on the dark panel: the same hue, kept bright (a deep colour would sink into the slate). */
    static juce::Colour inkFor (juce::Colour accentColour)
    {
        float h, sat, v; accentColour.getHSB (h, sat, v);
        return juce::Colour::fromHSV (h, juce::jmin (sat, 0.88f), juce::jmax (v, 0.86f), 1.0f);
    }
    /** Text on a part filled with that colour: dark on a bright colour, white on a deep one. */
    static juce::Colour textOn (juce::Colour fill) { return fill.getPerceivedBrightness() > 0.62f ? FatboardColours::black : juce::Colours::white; }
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
