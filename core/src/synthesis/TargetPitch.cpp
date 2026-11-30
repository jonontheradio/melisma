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

/** Moving average of a fixed length (frames) over x. Near the edges the
    window slides inwards instead of shrinking, so it always covers `length`
    frames: a full vibrato period keeps cancelling the vibrato there too. */
std::vector<double> slidingBox (const std::vector<double>& x, std::size_t length)
{
    const std::size_t n = x.size();
    if (n == 0)
    {
        return {};
    }
    length = std::clamp<std::size_t> (length, 1, n);
    std::vector<double> prefix (n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i)
    {
        prefix[i + 1] = prefix[i] + x[i];
    }
    std::vector<double> out (n);
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::size_t half = length / 2;
        const std::size_t a = std::min (i >= half ? i - half : 0, n - length);
        out[i] = (prefix[a + length] - prefix[a]) / static_cast<double> (length);
    }
    return out;
}

/** Fills unvoiced frames by linear interpolation between voiced neighbours
    (holding the first/last voiced value at the edges). */
std::vector<double> fillGaps (const std::vector<double>& x, const std::vector<bool>& voiced)
{
    std::vector<double> out = x;
    const std::size_t n = x.size();
    std::size_t previous = n; // last voiced index (n = none yet)
    for (std::size_t i = 0; i < n; ++i)
    {
        if (!voiced[i])
        {
            continue;
        }
        if (previous == n)
        {
            std::fill (out.begin(), out.begin() + static_cast<std::ptrdiff_t> (i), x[i]);
        }
        else
        {
            for (std::size_t k = previous + 1; k < i; ++k)
            {
                const double f = static_cast<double> (k - previous) / static_cast<double> (i - previous);
                out[k] = x[previous] + f * (x[i] - x[previous]);
            }
        }
        previous = i;
    }
    if (previous != n)
    {
        std::fill (out.begin() + static_cast<std::ptrdiff_t> (previous) + 1, out.end(), x[previous]);
    }
    return out;
}

/** Vibrato period of a deviation curve, in frames: the autocorrelation peak
    for rates of 3.5 - 8.5 Hz, or a typical 5.5 Hz when there is no clear
    vibrato. */
std::size_t vibratoPeriodFrames (const std::vector<double>& deviation, double hopSeconds)
{
    const auto typical = static_cast<std::size_t> (std::lround (1.0 / (5.5 * hopSeconds)));
    const auto minLag = static_cast<std::size_t> (std::lround (1.0 / (8.5 * hopSeconds)));
    const auto maxLag = static_cast<std::size_t> (std::lround (1.0 / (3.5 * hopSeconds)));
    const std::size_t n = deviation.size();
    if (n < 2 * maxLag)
    {
        return typical;
    }
    // Remove the slow part first (a long average) so drift does not dominate.
    const auto slow = slidingBox (slidingBox (deviation, maxLag), maxLag);
    std::vector<double> fast (n);
    double energy = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        fast[i] = deviation[i] - slow[i];
        energy += fast[i] * fast[i];
    }
    if (energy <= 1.0e-12)
    {
        return typical;
    }
    double best = 0.0;
    std::size_t bestLag = typical;
    for (std::size_t lag = minLag; lag <= maxLag; ++lag)
    {
        double sum = 0.0;
        for (std::size_t i = lag; i < n; ++i)
        {
            sum += fast[i] * fast[i - lag];
        }
        const double r = sum / energy * static_cast<double> (n) / static_cast<double> (n - lag);
        if (r > best)
        {
            best = r;
            bestLag = lag;
        }
    }
    return best > 0.3 ? bestLag : typical;
}

/** Slow part (drift) of a note's deviation: two moving averages one vibrato
    period long. A box of exactly one period cancels the vibrato and its
    harmonics; doing it twice keeps it cancelled when the rate wanders,
    while drift (well below the vibrato rate) passes almost untouched. */
std::vector<double> driftOf (const std::vector<double>& deviation, double hopSeconds)
{
    const auto period = vibratoPeriodFrames (deviation, hopSeconds);
    return slidingBox (slidingBox (deviation, period), period);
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

    for (const auto& note : take.notes())
    {
        const auto first = track.frameIndexAt (note.startSeconds);
        const auto last = std::min (track.size(), track.frameIndexAt (note.endSeconds) + 1);
        if (last <= first)
        {
            continue;
        }

        // Deviation of the real pitch from the note centre (gaps filled), split into drift and vibrato.
        std::vector<double> raw (last - first, 0.0);
        std::vector<bool> voiced (last - first, false);
        for (std::size_t i = first; i < last; ++i)
        {
            const auto& f = track.frames[i];
            voiced[i - first] = f.hasPitch();
            raw[i - first] = f.hasPitch() ? pitch::hzToMidi (f.f0Hz) - note.detectedMidi : 0.0;
        }
        const auto deviation = fillGaps (raw, voiced);
        const auto drift = driftOf (deviation, track.hopSeconds);

        const auto& e = note.edits;
        for (std::size_t i = first; i < last; ++i)
        {
            const double slow = drift[i - first];
            const double fast = deviation[i - first] - slow;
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
