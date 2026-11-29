#pragma once

#include "melisma/core/model/Take.h"

#include <vector>

namespace melisma::synthesis
{
/** Pitch and level changes to apply, per pitch-track frame (source time). */
struct FrameChanges
{
    double hopSeconds = 0.005;
    std::vector<double> cents;  // pitch shift to apply (0 = unchanged)
    std::vector<double> gainDb; // level change (-inf as -120 for muted notes)

    /** Linear interpolation at a source time. */
    double centsAt (double sourceSeconds) const;
    double gainDbAt (double sourceSeconds) const;
};

/** Computes, for every frame, how much to shift the pitch so that each note
    follows its edits:
      target = detected + offset + driftAmount * drift + vibratoAmount * vibrato
    where the deviation of the real pitch from the note centre is split into
    slow drift (< ~3 Hz) and faster vibrato. Shifts change smoothly at note
    boundaries over `transitionSeconds` so legato lines do not jump. */
FrameChanges computeFrameChanges (const model::Take& take, double transitionSeconds = 0.03);
} // namespace melisma::synthesis
