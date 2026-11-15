#pragma once

#include <lucky_ui/lucky_ui.h>

/** Lucky Reverb's additions to the shared Lucky palette: category colours, the favourites heart and duration text. */
namespace lucky::theme
{

/** Pseudo-category index used for the favourites filter and list entry. */
inline constexpr int favouritesCategory = 0;

/** Colour for a Bricasti category index (1 = Halls ... 6 = Spaces; 0 = favourites). */
inline juce::Colour categoryColour (int categoryIndex)
{
    if (categoryIndex == favouritesCategory)
        return text;

    if (categoryIndex > 6)
    {
        const auto hue = std::fmod (0.08f + static_cast<float> (categoryIndex) * 0.61803f, 1.0f);
        return juce::Colour::fromHSV (hue, 0.38f, 0.84f, 1.0f);
    }

    static const juce::Colour colours[] { gold, pink, green, teal, blue, purple };
    return colours[static_cast<size_t> (juce::jlimit (1, 6, categoryIndex) - 1)];
}

/** Heart outline fitted to the given bounds. */
inline juce::Path heartPath (juce::Rectangle<float> r)
{
    const auto x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    juce::Path path;
    path.startNewSubPath (x + w * 0.5f, y + h * 0.95f);
    path.cubicTo (x - w * 0.1f, y + h * 0.5f, x + w * 0.1f, y - h * 0.1f, x + w * 0.5f, y + h * 0.25f);
    path.cubicTo (x + w * 0.9f, y - h * 0.1f, x + w * 1.1f, y + h * 0.5f, x + w * 0.5f, y + h * 0.95f);
    path.closeSubPath();
    return path;
}

/** Formats a duration in seconds as e.g. "2.4 s" or "850 ms". */
inline juce::String formatSeconds (float seconds)
{
    return seconds < 1.0f ? juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms"
                          : juce::String (seconds, 1) + " s";
}

} // namespace lucky::theme
