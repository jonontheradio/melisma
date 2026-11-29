#include "melisma/core/editor/Correction.h"

#include <algorithm>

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
} // namespace melisma::editor
