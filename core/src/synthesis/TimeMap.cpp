#include "melisma/core/synthesis/TimeMap.h"

#include <algorithm>
#include <cmath>

namespace melisma::synthesis
{
namespace
{
constexpr double minGapSeconds = 0.001; // keeps the map strictly increasing

double interpolate (const std::vector<TimeMap::Anchor>& pts, double x, bool fromSource)
{
    const auto key = [fromSource] (const TimeMap::Anchor& a) { return fromSource ? a.source : a.output; };
    const auto value = [fromSource] (const TimeMap::Anchor& a) { return fromSource ? a.output : a.source; };

    if (x <= key (pts.front()))
    {
        return value (pts.front()) + (x - key (pts.front())); // slope 1 outside
    }
    if (x >= key (pts.back()))
    {
        return value (pts.back()) + (x - key (pts.back()));
    }
    const auto it = std::ranges::upper_bound (pts, x, {}, key);
    const auto& b = *it;
    const auto& a = *(it - 1);
    const double frac = (x - key (a)) / (key (b) - key (a));
    return value (a) + frac * (value (b) - value (a));
}
} // namespace

TimeMap::TimeMap (double durationSeconds)
    : points{{0.0, 0.0}, {std::max (durationSeconds, minGapSeconds), std::max (durationSeconds, minGapSeconds)}}
{
}

TimeMap TimeMap::fromTake (const model::Take& take)
{
    const double duration = std::max (take.source().durationSeconds(), minGapSeconds);
    TimeMap map (duration);
    if (take.notes().empty())
    {
        return map;
    }

    // Notes keep their (edited) length. If a note would start before the
    // previous one ends, it and everything after it are pushed later: the gaps
    // between notes absorb edits first, neighbours are never squeezed.
    std::vector<Anchor> pts{{0.0, 0.0}};
    double push = 0.0;
    for (const auto& note : take.notes())
    {
        const double sourceStart = std::max (note.startSeconds, pts.back().source + minGapSeconds);
        const double sourceEnd = std::max (note.endSeconds, sourceStart + minGapSeconds);
        const double wantedStart = note.editedStartSeconds() + push;
        const double outputStart = std::max (wantedStart, pts.back().output + minGapSeconds);
        push += outputStart - wantedStart;
        const double outputEnd = std::max (note.editedEndSeconds() + push, outputStart + minGapSeconds);
        pts.push_back ({sourceStart, outputStart});
        pts.push_back ({sourceEnd, outputEnd});
    }
    const auto& last = pts.back();
    const double tail = std::max (minGapSeconds, duration - last.source);
    pts.push_back ({last.source + tail, last.output + tail});
    map.points = std::move (pts);
    return map;
}

double TimeMap::sourceToOutput (double sourceSeconds) const
{
    return interpolate (points, sourceSeconds, true);
}

double TimeMap::outputToSource (double outputSeconds) const
{
    return interpolate (points, outputSeconds, false);
}

double TimeMap::outputDuration() const
{
    return points.back().output;
}

bool TimeMap::isIdentityAt (double outputSeconds) const
{
    return std::abs (outputToSource (outputSeconds) - outputSeconds) < 1.0e-9
           && std::abs (outputToSource (outputSeconds + 0.001) - (outputSeconds + 0.001)) < 1.0e-9;
}
} // namespace melisma::synthesis
