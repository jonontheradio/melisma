#pragma once

#include <juce_graphics/juce_graphics.h>

/** Melisma's design tokens. Everything visual takes its colours, radii and
    sizes from here, so the look can be tuned in one place. */
namespace melisma::ui::theme
{
// Surfaces, from the back to the front.
inline const juce::Colour background{0xff0b0d11}; // note area
inline const juce::Colour panel{0xff12141a};      // bars, keyboard, side panel
inline const juce::Colour raised{0xff191c23};     // cards, buttons
inline const juce::Colour raisedHover{0xff242833};
inline const juce::Colour border{0xff252a33};
inline const juce::Colour segment{0xff16191f}; // background of a group of controls

// Text.
inline const juce::Colour text{0xffeceef3};
inline const juce::Colour textDim{0xff8b93a4};
inline const juce::Colour textFaint{0xff565e6e};

// Accent and states.
inline const juce::Colour accent{0xff7b8cff}; // interactive, selected controls
inline const juce::Colour accentSoft{0x307b8cff};
inline const juce::Colour record{0xffff5d6c};
inline const juce::Colour success{0xff52d69a};

// Grid.
inline const juce::Colour gridLine{0xff15181e};
inline const juce::Colour gridOctave{0xff222630};
inline const juce::Colour blackKeyRow{0xff0e1015};
inline const juce::Colour outOfScaleRow{0xff08090c};

// Keyboard.
inline const juce::Colour whiteKey{0xff2b303a};
inline const juce::Colour blackKey{0xff0f1115};

// Notes.
inline const juce::Colour blob{0xff7b8cff};
inline const juce::Colour blobSelected{0xffffb454};
inline const juce::Colour blobEdited{0xff4fd1a5};
inline const juce::Colour drift{0xfff4f6fb};
inline const juce::Colour playhead{0xffff5d6c};
inline const juce::Colour rubberBand{0x1f7b8cff};

// Geometry.
inline constexpr float radius = 10.0f;
inline constexpr float smallRadius = 6.0f;
inline constexpr int gap = 8;
inline constexpr int controlHeight = 30;

inline juce::FontOptions font (float size, bool bold = false)
{
    return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
}
} // namespace melisma::ui::theme
