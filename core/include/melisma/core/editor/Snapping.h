#pragma once

#include "melisma/core/music/Scale.h"

#include <cstdint>

namespace melisma::editor
{
/** How dragged pitches are snapped. */
enum class PitchSnap : std::uint8_t
{
    free,     // any value
    semitone, // the note's centre lands on the equal-tempered grid
    scale,    // ...on a note of the current scale
};

/** Pitch offset (cents) to apply to a note whose detected centre is
    `detectedMidi` so that it ends up at `wantedMidi`, after snapping to the
    tuning's grid (reference A4) or scale. */
double snappedPitchOffsetCents (double detectedMidi, double wantedMidi, PitchSnap snap,
                                const music::Tuning& tuning = {});
} // namespace melisma::editor
