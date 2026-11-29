#include "melisma/core/editor/Snapping.h"

namespace melisma::editor
{
double snappedPitchOffsetCents (double detectedMidi, double wantedMidi, PitchSnap snap, const music::Tuning& tuning)
{
    double target = wantedMidi;
    if (snap == PitchSnap::semitone)
    {
        music::Tuning chromatic = tuning;
        chromatic.scale = {};
        target = chromatic.nearestTarget (wantedMidi);
    }
    else if (snap == PitchSnap::scale)
    {
        target = tuning.nearestTarget (wantedMidi);
    }
    return 100.0 * (target - detectedMidi);
}
} // namespace melisma::editor
