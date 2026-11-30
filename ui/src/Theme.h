#pragma once

#include <juce_graphics/juce_graphics.h>

/** Melisma's design tokens. Everything visual takes its colours, radii and
    sizes from here, so the look can be tuned in one place. */
namespace melisma::ui::theme
{
// Surfaces, from the back to the front.
inline const juce::Colour background{0xff0e1014}; // note area
inline const juce::Colour panel{0xff15181e};      // bars, keyboard, side panel
inline const juce::Colour raised{0xff1d2129};     // cards, buttons
inline const juce::Colour raisedHover{0xff252a34};
inline const juce::Colour border{0xff2a303b};

// Text.
inline const juce::Colour text{0xffe6e8ee};
inline const juce::Colour textDim{0xff8a92a3};
inline const juce::Colour textFaint{0xff5a6272};

// Accent and states.
inline const juce::Colour accent{0xff6c8cff}; // interactive, selected controls
inline const juce::Colour accentSoft{0x336c8cff};
inline const juce::Colour record{0xffff5d6c};
inline const juce::Colour success{0xff52d69a};

// Grid.
inline const juce::Colour gridLine{0xff1a1e25};
inline const juce::Colour gridOctave{0xff2a303b};
inline const juce::Colour blackKeyRow{0xff12151a};
inline const juce::Colour outOfScaleRow{0xff0a0b0e};

// Keyboard.
inline const juce::Colour whiteKey{0xff3a404c};
inline const juce::Colour blackKey{0xff181b21};

// Notes.
inline const juce::Colour blob{0xff5b8cff};
inline const juce::Colour blobSelected{0xffffb547};
inline const juce::Colour blobEdited{0xff52d69a};
inline const juce::Colour drift{0xfff4f6fb};
inline const juce::Colour playhead{0xffff5d6c};
inline const juce::Colour rubberBand{0x226c8cff};

// Geometry.
inline constexpr float radius = 7.0f;
inline constexpr float smallRadius = 5.0f;
inline constexpr int gap = 8;
inline constexpr int controlHeight = 30;

inline juce::FontOptions font (float size, bool bold = false)
{
    return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
}
} // namespace melisma::ui::theme
