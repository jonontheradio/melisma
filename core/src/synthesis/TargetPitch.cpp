#include "melisma/core/synthesis/TargetPitch.h"

#include "melisma/core/Pitch.h"

#include <algorithm>
#include <cmath>

namespace melisma::synthesis
{
namespace
{
double sampleAt (const std::vector<double>& v, double hop, double seconds)
{
    if (v.empty())
    {
        return 0.0;
    }
    const double pos = std::clamp (seconds / hop, 0.0, static_cast<double> (v.size() - 1));
    const auto i = static_cast<std::size_t> (pos);
    const std::size_t j = std::min (i + 1, v.size() - 1);
    const double frac = pos - static_cast<double> (i);
    return v[i] + frac * (v[j] - v[i]);
}

/** Centred moving average over [first, last) with the given radius. */
std::vector<double> movingAverage (const std::vector<double>& x, std::size_t first, std::size_t last,
                                   std::size_t radius)
{
    std::vector<double> out (last - first, 0.0);
    for (std::size_t i = first; i < last; ++i)
    {
        const std::size_t a = std::max (first, i >= radius ? i - radius : 0);
        const std::size_t b = std::min (last, i + radius + 1);
        double sum = 0.0;
        for (std::size_t k = a; k < b; ++k)
        {
            sum += x[k];
        }
        out[i - first] = sum / static_cast<double> (b - a);
    }
    return out;
}

constexpr double mutedDb = -120.0;
constexpr double adjacentGapSeconds = 0.05; // notes closer than this are a legato line
} // namespace

double FrameChanges::centsAt (double sourceSeconds) const
{
    return sampleAt (cents, hopSeconds, sourceSeconds);
}

double FrameChanges::gainDbAt (double sourceSeconds) const
{
    return sampleAt (gainDb, hopSeconds, sourceSeconds);
}

double FrameChanges::formantAt (double sourceSeconds) const
{
    return sampleAt (formantSemitones, hopSeconds, sourceSeconds);
}

FrameChanges computeFrameChanges (const model::Take& take, double transitionSeconds)
{
    const auto& track = take.pitch();
    FrameChanges out;
    out.hopSeconds = track.hopSeconds;
    out.cents.assign (track.size(), 0.0);
    out.gainDb.assign (track.size(), 0.0);
    out.formantSemitones.assign (track.size(), 0.0);
    if (track.empty())
    {
        return out;
    }

    std::vector<double> offset (track.size(), 0.0); // the note's own shift, stepped
    std::vector<double> gain (track.size(), 0.0);
    std::vector<double> formant (track.size(), 0.0);
    const auto driftRadius = static_cast<std::size_t> (std::lround (0.15 / track.hopSeconds)); // ~3 Hz

    for (const auto& note : take.notes())
    {
        const auto first = track.frameIndexAt (note.startSeconds);
        const auto last = std::min (track.size(), track.frameIndexAt (note.endSeconds) + 1);
        if (last <= first)
        {
            continue;
        }

        // Deviation of the real pitch from the note centre, split into drift and vibrato.
        std::vector<double> deviation (track.size(), 0.0);
        for (std::size_t i = first; i < last; ++i)
        {
            const auto& f = track.frames[i];
            deviation[i] = f.hasPitch() ? pitch::hzToMidi (f.f0Hz) - note.detectedMidi : 0.0;
        }
        const auto drift = movingAverage (deviation, first, last, driftRadius);

        const auto& e = note.edits;
        for (std::size_t i = first; i < last; ++i)
        {
            const double slow = drift[i - first];
            const double fast = deviation[i] - slow;
            out.cents[i] = 100.0 * ((e.driftAmount - 1.0) * slow + (e.vibratoAmount - 1.0) * fast);
            offset[i] = e.pitchOffsetCents;
            gain[i] = e.muted ? mutedDb : e.gainDb;
            formant[i] = e.formantShiftSemitones;
        }
    }

    // Glide between adjacent notes: each note's offset is reached through a
    // smooth S-curve centred on its start, lasting its transitionSeconds.
    std::vector<double> smoothOffset = offset;
    const auto& notes = take.notes();
    for (std::size_t k = 1; k < notes.size(); ++k)
    {
        const auto& prev = notes[k - 1];
        const auto& note = notes[k];
        if (note.startSeconds - prev.endSeconds > adjacentGapSeconds)
        {
            continue; // separate notes: no glide
        }
        const double length = std::max (track.hopSeconds, note.edits.transitionSeconds);
        const double from = prev.edits.pitchOffsetCents;
        const double to = note.edits.pitchOffsetCents;
        const double t0 = note.startSeconds - 0.5 * length;
        const auto first = track.frameIndexAt (t0);
        const auto last = std::min (track.size() - 1, track.frameIndexAt (t0 + length));
        for (std::size_t i = first; i <= last; ++i)
        {
            const double x = std::clamp ((track.frames[i].timeSeconds - t0) / length, 0.0, 1.0);
            smoothOffset[i] = from + (to - from) * x * x * (3.0 - 2.0 * x);
        }
    }

    // Gains and formants change smoothly over the default transition time.
    const auto radius = static_cast<std::size_t> (std::lround (0.5 * transitionSeconds / track.hopSeconds));
    const auto smoothGain = movingAverage (gain, 0, gain.size(), radius);
    const auto smoothFormant = movingAverage (formant, 0, formant.size(), radius);
    for (std::size_t i = 0; i < track.size(); ++i)
    {
        out.cents[i] += smoothOffset[i];
        out.gainDb[i] = smoothGain[i];
        out.formantSemitones[i] = smoothFormant[i];
    }
    return out;
}
} // namespace melisma::synthesis
