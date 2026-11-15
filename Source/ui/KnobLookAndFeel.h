#pragma once

#include "Theme.h"

namespace lucky
{

/** Lucky Reverb's own controls on top of the shared Lucky look: arc knobs (with an OFF state for the cuts and a grey
    arc for the part of Decay or Damping not yet heard) and the round ‹ › buttons beside the program name.
    Set on those controls only; everything else uses the shared LuckyLookAndFeel. */
class KnobLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    KnobLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOver, bool isButtonDown) override;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
};

} // namespace lucky
