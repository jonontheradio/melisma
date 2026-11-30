#pragma once

#include "melisma/core/analysis/PitchTrack.h"
#include "melisma/core/audio/MonoAudio.h"
#include "melisma/core/synthesis/TargetPitch.h"
#include "melisma/core/synthesis/TimeMap.h"

#include <vector>

namespace melisma::synthesis
{
/** Resynthesises one stretch of voiced audio with the WORLD vocoder
    (Morise et al.): the source is analysed into spectral envelope
    (CheapTrick) and aperiodicity (D4C) using Melisma's own f0, then rebuilt
    at the target pitch, with the envelope warped for formant shifts and the
    frames re-timed by the time map.

    Compared to PSOLA it handles large shifts and formant changes more
    gracefully, at a higher CPU cost.

    Returns output samples for output times [outputStart, outputEnd). */
std::vector<float> vocode (const audio::MonoAudio& source, const analysis::PitchTrack& track, const TimeMap& map,
                           const FrameChanges& changes, double sourceStart, double sourceEnd, double outputStart,
                           double outputEnd);
} // namespace melisma::synthesis
