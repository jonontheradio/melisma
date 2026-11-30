#pragma once

#include <juce_graphics/juce_graphics.h>

#include <cstdint>

/** Vector icons, drawn in a 24 x 24 box (scaled to fit when painted). */
namespace melisma::ui::icons
{
enum class Icon : std::uint8_t
{
    play,
    stop,
    loop,
    record,
    open,
    undo,
    redo,
    fit,
    exportFile,
    pitchTool,
    driftTool,
    vibratoTool,
    formantTool,
    gainTool,
    transitionTool,
    splitTool,
    compare,
    wand,
    midi,
    quantize,
};

/** Path of an icon. Filled icons are closed shapes; stroked ones are lines
    (see isStroked). */
juce::Path path (Icon icon);
bool isStroked (Icon icon);

/** Draws an icon centred in `area`. */
void draw (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour);
} // namespace melisma::ui::icons
