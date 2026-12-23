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

/** Timing quantize: moves note starts towards the host's beat grid. */
struct QuantizeSettings
{
    double amount = 1.0;         // 0..1: how far each start moves to its grid line
    double gridQuarters = 0.25;  // grid in quarter notes: 1 = 1/4, 0.5 = 1/8, 0.25 = 1/16
    double bpm = 120.0;          // host tempo
    double ppqAtTakeStart = 0.0; // host position (quarter notes) where the take starts
};

/** Nearest grid line to a time of the take (seconds from its start). */
double nearestGridSeconds (double seconds, const QuantizeSettings& settings);

/** Moves the given notes' starts towards the grid without delaying anything
    else. In a sung phrase several notes can want the same grid line, so the
    longest notes go to the grid and the short ones around them (scoops,
    ornaments) keep their place in between. Notes sung legato stay joined: they
    are stretched or shortened to meet the next one; separate notes keep their
    length. Notes that are not given stay where they are.
    Absolute like the pitch macro: it starts from where each note was sung, so
    applying 50 % twice still gives 50 % (it replaces earlier time edits). */
EditCommand quantizeTiming (model::Take& take, const std::vector<model::NoteId>& ids, const QuantizeSettings& settings);
} // namespace melisma::editor
