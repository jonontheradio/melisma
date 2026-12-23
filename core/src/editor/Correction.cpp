#include "melisma/core/editor/Correction.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>

namespace melisma::editor
{
namespace
{
constexpr double legatoGapSeconds = 0.05; // notes closer than this are sung legato
constexpr double minSlope = 0.35;         // how much the audio between two anchors may be squeezed...
constexpr double maxSlope = 3.0;          // ...or stretched
constexpr double minStretch = 0.05;

/** Where a sung time goes. */
struct Anchor
{
    double to = 0.0;
    bool noteEnd = false; // a silence may follow: it can shrink to nothing or grow
};
using Anchors = std::map<double, Anchor>; // by sung time

/** Adds the anchor only if the audio on both sides keeps a sensible length. */
void addAnchor (Anchors& anchors, double from, Anchor anchor)
{
    const auto fits = [] (double fromA, const Anchor& a, double fromB, const Anchor& b)
    {
        const double sung = fromB - fromA;
        const double now = b.to - a.to;
        return a.noteEnd ? now >= 0.0 : now >= minSlope * sung && now <= maxSlope * sung;
    };
    const auto next = anchors.lower_bound (from);
    if (next != anchors.end() && (next->first <= from || !fits (from, anchor, next->first, next->second)))
    {
        return;
    }
    if (next != anchors.begin())
    {
        const auto previous = std::prev (next);
        if (!fits (previous->first, previous->second, from, anchor))
        {
            return;
        }
    }
    anchors.emplace_hint (next, from, anchor);
}

/** New time of a sung time: interpolated between anchors, moved along with the
    nearest one outside them. */
double mapThroughAnchors (const Anchors& anchors, double seconds)
{
    if (anchors.empty())
    {
        return seconds;
    }
    const auto next = anchors.lower_bound (seconds);
    if (next == anchors.begin())
    {
        return seconds + next->second.to - next->first;
    }
    const auto previous = std::prev (next);
    if (next == anchors.end())
    {
        return seconds + previous->second.to - previous->first;
    }
    const double x = (seconds - previous->first) / (next->first - previous->first);
    return previous->second.to + x * (next->second.to - previous->second.to);
}
} // namespace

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
    const auto notes = take.notes(); // as they are now, sorted by start
    const auto isGiven = [&ids] (const model::Note& n) { return std::ranges::find (ids, n.id) != ids.end(); };

    // Anchors: sung time -> new time, strictly increasing. Notes that are not given come first.
    Anchors anchors;
    for (const auto& n : notes)
    {
        if (!isGiven (n))
        {
            addAnchor (anchors, n.startSeconds, {n.editedStartSeconds(), false});
            addAnchor (anchors, n.endSeconds, {n.editedEndSeconds(), true});
        }
    }
    std::vector<const model::Note*> byLength;
    for (const auto& n : notes)
    {
        if (isGiven (n))
        {
            byLength.push_back (&n);
        }
    }
    std::ranges::stable_sort (byLength, [] (const model::Note* a, const model::Note* b)
                              { return a->durationSeconds() > b->durationSeconds(); });
    for (const auto* n : byLength)
    {
        const double target = nearestGridSeconds (n->startSeconds, settings);
        addAnchor (anchors, n->startSeconds, {n->startSeconds + amount * (target - n->startSeconds), false});
    }

    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        const auto& n = notes[i];
        auto* edited = isGiven (n) ? take.findNote (n.id) : nullptr;
        if (edited == nullptr || n.durationSeconds() <= 0.0)
        {
            continue;
        }
        const double start = mapThroughAnchors (anchors, n.startSeconds);
        double end = start + n.durationSeconds();
        if (i + 1 < notes.size())
        {
            const auto& next = notes[i + 1];
            const double nextStart =
                isGiven (next) ? mapThroughAnchors (anchors, next.startSeconds) : next.editedStartSeconds();
            const double gap = std::max (0.0, next.startSeconds - n.endSeconds);
            const bool legato = gap < legatoGapSeconds;
            end = legato ? std::max (0.5 * (start + nextStart), nextStart - gap) : std::min (end, nextStart);
        }
        edited->edits.timeOffsetSeconds = start - n.startSeconds;
        edited->edits.timeStretch = std::max (minStretch, (end - start) / n.durationSeconds());
    }
    return before.toCommand ("Quantize timing", take);
}
} // namespace melisma::editor
