#pragma once

#include "melisma/core/editor/EditHistory.h"
#include "melisma/core/music/Scale.h"

#include <vector>

namespace melisma::editor
{
/** The pitch-correction macro (see docs/PLAN.md, "Corrección automática"). */
struct CorrectionSettings
{
    double pitchCentre = 0.0; // 0..1: how far each note's centre moves to its in-scale target
    double drift = 0.0;       // 0..1: how much slow pitch drift is flattened (vibrato is kept)
    music::Tuning tuning;
};

/** Applies the macro to the given notes and returns the command (already
    applied) for the undo history. Absolute, not cumulative: applying 50 %
    twice still gives 50 %. Other edits (vibrato, time, gain...) are kept. */
EditCommand applyCorrection (model::Take& take, const std::vector<model::NoteId>& ids,
                             const CorrectionSettings& settings);
} // namespace melisma::editor
