#pragma once

#include "melisma/core/model/Take.h"

#include <vector>

namespace melisma::synthesis
{
/** Monotonic piecewise-linear map between source time and output time,
    built from the notes' time edits. Each note's start/end is an anchor and
    the audio between notes is stretched or squeezed to fill the gap. When a
    note grows or moves into the next one, the following notes are pushed
    later (never squeezed), so the output can get longer. */
class TimeMap
{
public:
    /** Identity map over `durationSeconds`. */
    explicit TimeMap (double durationSeconds = 0.0);

    /** Map for the edited notes of a take. */
    static TimeMap fromTake (const model::Take& take);

    double sourceToOutput (double sourceSeconds) const;
    double outputToSource (double outputSeconds) const;
    double outputDuration() const;

    /** True if the map is the identity around this output time (no time edit). */
    bool isIdentityAt (double outputSeconds) const;

    struct Anchor
    {
        double source;
        double output;
    };
    const std::vector<Anchor>& anchors() const { return points; }

private:
    std::vector<Anchor> points; // strictly increasing in both coordinates
};
} // namespace melisma::synthesis
