#include "melisma/core/editor/Correction.h"

#include <algorithm>
#include <cmath>

namespace melisma::editor
{
EditCommand applyCorrection (model::Take& take, const std::vector<model::NoteId>& ids,
                             const CorrectionSettings& settings)
{
    const EditSnapshot before (take, ids);
    const double pitchAmount = std::clamp (settings.pitchCentre, 0.0, 1.0);
    const double driftAmount = std::clamp (settings.drift, 0.0, 1.0);

    for (const auto id : ids)
    {
        if (auto* note = take.findNote (id))
        {
            const double target = settings.tuning.nearestTarget (note->detectedMidi);
            note->edits.pitchOffsetCents = pitchAmount * 100.0 * (target - note->detectedMidi);
            note->edits.driftAmount = 1.0 - driftAmount;
        }
    }
    return before.toCommand ("Correct pitch", take);
}

double nearestGridSeconds (double seconds, const QuantizeSettings& settings)
{
    const double bpm = std::max (1.0, settings.bpm);
    const double grid = std::max (1.0 / 64.0, settings.gridQuarters);
    const double ppq = settings.ppqAtTakeStart + seconds * bpm / 60.0;
    const double snapped = std::round (ppq / grid) * grid;
    return (snapped - settings.ppqAtTakeStart) * 60.0 / bpm;
}

EditCommand quantizeTiming (model::Take& take, const std::vector<model::NoteId>& ids, const QuantizeSettings& settings)
{
    const EditSnapshot before (take, ids);
    const double amount = std::clamp (settings.amount, 0.0, 1.0);
    for (const auto id : ids)
    {
        if (auto* note = take.findNote (id))
        {
            const double target = nearestGridSeconds (note->startSeconds, settings);
            note->edits.timeOffsetSeconds = amount * (target - note->startSeconds);
        }
    }
    return before.toCommand ("Quantize timing", take);
}
} // namespace melisma::editor
