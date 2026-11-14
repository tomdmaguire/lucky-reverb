#include "KnobLookAndFeel.h"

namespace lucky
{

KnobLookAndFeel::KnobLookAndFeel()
{
    setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::buttonOnColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::textColourOffId, theme::textDim);
    setColour (juce::TextButton::textColourOnId, theme::text);
}

void KnobLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                         float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const auto radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto cut = slider.getProperties()["cut"].toString();
    const auto fillsFromEnd = cut == "high";
    const auto isOff = (cut == "low" && sliderPos <= 0.001f) || (fillsFromEnd && sliderPos >= 0.999f);
    const auto colour = slider.isEnabled() && ! isOff ? slider.findColour (juce::Slider::rotarySliderFillColourId) : theme::textDim.withAlpha (0.5f);
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);
    const auto applied = static_cast<float> (static_cast<double> (slider.getProperties().getWithDefault ("applied", -1.0)));
    const auto catchingUp = applied >= 0.0f && std::abs (applied - sliderPos) > 0.004f;
    const auto heardAngle = catchingUp ? startAngle + applied * (endAngle - startAngle) : angle;

    g.setColour (colour.withAlpha (0.07f));
    g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));

    juce::Path ring;
    ring.addCentredArc (centre.x, centre.y, radius - 1.0f, radius - 1.0f, 0.0f, startAngle, endAngle, true);
    g.setColour (colour.withAlpha (0.25f));
    g.strokePath (ring, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const juce::PathStrokeType arcStroke (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    const auto pending = theme::textDim.withAlpha (0.6f);

    juce::Path value;
    value.addCentredArc (centre.x, centre.y, radius - 1.0f, radius - 1.0f, 0.0f,
                         fillsFromEnd ? std::max (angle, heardAngle) : startAngle, fillsFromEnd ? endAngle : std::min (angle, heardAngle), true);
    g.setColour (colour);
    g.strokePath (value, arcStroke);

    if (catchingUp)
    {
        juce::Path gap;
        gap.addCentredArc (centre.x, centre.y, radius - 1.0f, radius - 1.0f, 0.0f, std::min (angle, heardAngle), std::max (angle, heardAngle), true);
        g.setColour (pending);
        g.strokePath (gap, arcStroke);
    }

    const auto tip = centre.getPointOnCircumference (radius - 1.0f, angle);
    g.setColour (catchingUp ? pending : colour);
    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (tip));

    g.setColour (isOff ? theme::textDim : theme::text);
    g.setFont (theme::labelFont (13.0f));
    g.drawText (slider.getTextFromValue (slider.getValue()), bounds.reduced (radius * 0.2f), juce::Justification::centred);
}

void KnobLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool isMouseOver, bool)
{
    if (isMouseOver)
    {
        g.setColour (theme::text.withAlpha (0.08f));
        g.fillEllipse (button.getLocalBounds().toFloat().reduced (2.0f));
    }
}

juce::Font KnobLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return theme::labelFont (13.0f);
}

} // namespace lucky
