#include "melisma/core/synthesis/Renderer.h"

#include "melisma/core/synthesis/Vocoder.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace melisma::synthesis
{
namespace
{
constexpr double crossfadeSeconds = 0.01; // between original and processed audio
constexpr double unvoicedGrainSeconds = 0.02;
constexpr double maxMarkGapPeriods = 2.5; // larger gaps between marks end a voiced run
constexpr double maxPeriodSeconds = 1.0 / 60.0;
constexpr double editThresholdCents = 0.05;
constexpr double editThresholdDb = 0.01;

double hannHalf (double x) // x in [0, 1]: 1 at 0, 0 at 1
{
    return 0.5 * (1.0 + std::cos (std::numbers::pi * std::clamp (x, 0.0, 1.0)));
}

/** Regions are sorted by start (and do not nest): the ones that can matter
    for `pos` start at the first region ending after pos - reach. */
auto firstRelevant (const std::vector<std::pair<double, double>>& regions, double pos, double reach)
{
    return std::ranges::lower_bound (regions, pos - reach, {}, &std::pair<double, double>::second);
}

/** Weight 0..1 of being inside a set of regions, with linear ramps of `fade` samples outside them. */
double regionWeight (const std::vector<std::pair<double, double>>& regions, double pos, double fade)
{
    double w = 0.0;
    for (auto it = firstRelevant (regions, pos, fade); it != regions.end() && it->first <= pos + fade; ++it)
    {
        const auto [a, b] = *it;
        if (pos >= a && pos < b)
        {
            return 1.0;
        }
        const double d = pos < a ? a - pos : pos - b;
        w = std::max (w, 1.0 - d / fade);
    }
    return std::max (0.0, w);
}

/** Weight 0..1 that rises linearly over `fade` samples from the edges INTO
    each region: 0 outside, 1 well inside. Grains near the ends of a voiced
    run are incomplete, so the crossfade to unvoiced happens inside it. */
double insideWeight (const std::vector<std::pair<double, double>>& regions, double pos, double fade)
{
    for (auto it = firstRelevant (regions, pos, 0.0); it != regions.end() && it->first <= pos; ++it)
    {
        const auto [a, b] = *it;
        if (pos >= a && pos < b)
        {
            return std::clamp (std::min (pos - a, b - pos) / fade, 0.0, 1.0);
        }
    }
    return 0.0;
}

/** Grain gain for a period ratio (target / source), chosen so the level
    stays constant across shifts (measured in RendererTests). */
double amplitudeScale (double periodRatio)
{
    return std::pow (periodRatio, periodRatio >= 1.0 ? 0.7 : 0.2);
}
} // namespace

Renderer::Renderer (const model::Take& take, RenderSettings renderSettings)
    : source (take.source())
    , track (take.pitch())
    , settings (renderSettings)
    , marks (take.pitchMarks().positions)
    , rate (take.source().sampleRate)
    , map (TimeMap::fromTake (take))
    , changes (computeFrameChanges (take))
{
    outLength = static_cast<std::size_t> (std::ceil (map.outputDuration() * rate));
    if (source.empty())
    {
        outLength = 0;
        return;
    }

    // ---- Regions that need processing (in output samples) ----
    // A sample needs processing if time is edited there or pitch/level changes.
    {
        const double step = changes.hopSeconds;
        bool inside = false;
        double start = 0.0;
        const double total = map.outputDuration();
        const auto steps = static_cast<std::size_t> (std::ceil ((total + step) / step));
        for (std::size_t k = 0; k <= steps; ++k)
        {
            const double t = static_cast<double> (k) * step;
            const double s = map.outputToSource (t);
            const bool edited = !map.isIdentityAt (t) || std::abs (changes.centsAt (s)) > editThresholdCents
                                || std::abs (changes.gainDbAt (s)) > editThresholdDb
                                || std::abs (changes.formantAt (s)) > editThresholdCents / 100.0;
            if (edited && !inside)
            {
                start = std::max (0.0, t - step) * rate;
                inside = true;
            }
            else if (!edited && inside)
            {
                editedOutputRegions.emplace_back (start, (t + step) * rate);
                inside = false;
            }
        }
        if (inside)
        {
            editedOutputRegions.emplace_back (start, total * rate + 1.0);
        }
    }

    // ---- Voiced runs of pitch marks and their synthesis marks ----
    std::size_t runStart = 0;
    while (runStart < marks.size())
    {
        std::size_t runEnd = runStart + 1;
        while (runEnd < marks.size())
        {
            const auto gap = static_cast<double> (marks[runEnd] - marks[runEnd - 1]);
            const double prev =
                runEnd >= runStart + 2 ? static_cast<double> (marks[runEnd - 1] - marks[runEnd - 2]) : gap;
            if (gap > maxMarkGapPeriods * prev || gap > maxPeriodSeconds * rate * maxMarkGapPeriods)
            {
                break;
            }
            ++runEnd;
        }

        if (runEnd - runStart >= 3)
        {
            const auto period = [this, runStart, runEnd] (std::size_t j)
            {
                const std::size_t a = j > runStart ? j - 1 : j;
                const std::size_t b = j + 1 < runEnd ? j + 1 : j;
                return b > a ? static_cast<double> (marks[b] - marks[a]) / static_cast<double> (b - a) : 0.0;
            };

            const auto firstSource = static_cast<double> (marks[runStart]);
            const auto lastSource = static_cast<double> (marks[runEnd - 1]);
            double t = map.sourceToOutput (firstSource / rate) * rate;
            const double tEnd = map.sourceToOutput (lastSource / rate) * rate;
            voicedOutputRegions.emplace_back (t - period (runStart), tEnd + period (runEnd - 1));
            voicedSourceRuns.emplace_back ((firstSource - period (runStart)) / rate,
                                           (lastSource + period (runEnd - 1)) / rate);

            std::size_t j = runStart;
            while (t <= tEnd)
            {
                const double s = map.outputToSource (t / rate) * rate;
                while (j + 1 < runEnd
                       && std::abs (static_cast<double> (marks[j + 1]) - s)
                              <= std::abs (static_cast<double> (marks[j]) - s))
                {
                    ++j;
                }
                const double sourcePeriod = period (j);
                if (sourcePeriod <= 1.0)
                {
                    break;
                }
                const double ratio = std::exp2 (changes.centsAt (s / rate) / 1200.0);
                const double targetPeriod = sourcePeriod / ratio;
                const double left = j > runStart ? static_cast<double> (marks[j] - marks[j - 1]) : sourcePeriod;
                const double right = j + 1 < runEnd ? static_cast<double> (marks[j + 1] - marks[j]) : sourcePeriod;
                const double formantRatio = std::exp2 (changes.formantAt (s / rate) / 12.0);
                synthesisMarks.push_back (
                    {t, j, amplitudeScale (targetPeriod / sourcePeriod), formantRatio, left, right});
                t += targetPeriod;
            }
        }
        runStart = runEnd;
    }
}

double Renderer::processWeight (double outputSample) const
{
    return regionWeight (editedOutputRegions, outputSample, crossfadeSeconds * rate);
}

float Renderer::sourceSample (double sourcePosition) const
{
    if (sourcePosition < 0.0)
    {
        return 0.0f;
    }
    const auto i = static_cast<std::size_t> (sourcePosition);
    if (i + 1 >= source.size())
    {
        return i < source.size() ? source.samples[i] : 0.0f;
    }
    const auto frac = static_cast<float> (sourcePosition - static_cast<double> (i));
    return source.samples[i] + frac * (source.samples[i + 1] - source.samples[i]);
}

void Renderer::renderVoiced (std::size_t first, std::span<float> out, std::span<float> weight) const
{
    const auto lo = static_cast<double> (first);
    const auto hi = lo + static_cast<double> (out.size());
    const double maxGrain = 2.0 * maxPeriodSeconds * rate;

    if (settings.algorithm == Algorithm::vocoder)
    {
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            weight[i] = static_cast<float> (
                insideWeight (voicedOutputRegions, lo + static_cast<double> (i), crossfadeSeconds * rate * 0.5));
        }
        return; // the voiced signal comes from renderVocoded
    }

    // Synthesis marks are sorted by position: skip the ones far before the range.
    auto it = std::ranges::lower_bound (synthesisMarks, lo - maxGrain, {}, &SynthesisMark::outputPosition);
    for (; it != synthesisMarks.end() && it->outputPosition < hi + maxGrain; ++it)
    {
        const std::size_t j = it->analysisMark;
        const auto centre = static_cast<double> (marks[j]);
        // Grain halves span to the neighbouring marks; at the ends of a voiced run
        // (no neighbour on one side) the other side's period is mirrored so the
        // window still rises and falls smoothly.
        double left = it->leftSamples;
        double right = it->rightSamples;
        left = std::min (left, maxGrain / 2.0);
        right = std::min (right, maxGrain / 2.0);
        const auto place = std::llround (it->outputPosition);
        const auto rangeStart = static_cast<long long> (first);
        const auto rangeEnd = rangeStart + static_cast<long long> (out.size());

        for (auto k = -static_cast<long long> (left); k <= static_cast<long long> (right); ++k)
        {
            const long long o = place + k;
            if (o < rangeStart || o >= rangeEnd)
            {
                continue;
            }
            const double w = k < 0 ? hannHalf (static_cast<double> (-k) / std::max (left, 1.0))
                                   : hannHalf (static_cast<double> (k) / std::max (right, 1.0));
            const auto idx = static_cast<std::size_t> (o) - first;
            out[idx] +=
                static_cast<float> (w * it->scale) * sourceSample (centre + static_cast<double> (k) * it->formantRatio);
        }
    }

    for (std::size_t i = 0; i < out.size(); ++i)
    {
        weight[i] = static_cast<float> (
            insideWeight (voicedOutputRegions, lo + static_cast<double> (i), crossfadeSeconds * rate * 0.5));
    }
}

void Renderer::renderVocoded (std::size_t first, std::span<float> out) const
{
    const auto lo = static_cast<double> (first);
    const auto hi = lo + static_cast<double> (out.size());
    for (std::size_t r = 0; r < voicedOutputRegions.size(); ++r)
    {
        const auto [a, b] = voicedOutputRegions[r];
        if (b <= lo || a >= hi)
        {
            continue;
        }
        const auto start = static_cast<std::size_t> (std::max (0.0, std::floor (a)));
        auto it = vocoderCache.find (r);
        if (it == vocoderCache.end())
        {
            const auto [s0, s1] = voicedSourceRuns[r];
            it = vocoderCache
                     .emplace (r, vocode (source, track, map, changes, s0, s1, static_cast<double> (start) / rate,
                                          std::ceil (b) / rate))
                     .first;
        }
        const auto& run = it->second;
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            const std::size_t o = first + i;
            if (o >= start && o - start < run.size())
            {
                out[i] = run[o - start];
            }
        }
    }
}

void Renderer::renderUnvoiced (std::size_t first, std::span<float> out) const
{
    // Hann grains with 50% overlap on a fixed output grid: they sum to 1, so an
    // identity time map reproduces the source exactly away from the edges.
    const auto grain =
        std::max<std::size_t> (2, static_cast<std::size_t> (unvoicedGrainSeconds * rate) & ~std::size_t{1});
    const std::size_t hop = grain / 2;
    const std::size_t firstGrain = first >= grain ? (first - grain) / hop : 0;

    for (std::size_t g = firstGrain;; ++g)
    {
        const std::size_t start = g * hop;
        if (start >= first + out.size())
        {
            break;
        }
        const auto centreOut = static_cast<double> (start + hop);
        const double centreSrc = map.outputToSource (centreOut / rate) * rate;
        for (std::size_t k = 0; k < grain; ++k)
        {
            const std::size_t o = start + k;
            if (o < first || o >= first + out.size())
            {
                continue;
            }
            const double w =
                0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * static_cast<double> (k) / static_cast<double> (grain));
            out[o - first] +=
                static_cast<float> (w) * sourceSample (centreSrc - static_cast<double> (hop) + static_cast<double> (k));
        }
    }
}

void Renderer::render (std::size_t firstSample, std::span<float> out) const
{
    std::ranges::fill (out, 0.0f);
    if (outLength == 0)
    {
        return;
    }

    std::vector<float> voiced (out.size(), 0.0f);
    std::vector<float> voicedWeight (out.size(), 0.0f);
    std::vector<float> unvoiced (out.size(), 0.0f);
    bool anyProcessing = false;
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        if (processWeight (static_cast<double> (firstSample + i)) > 0.0)
        {
            anyProcessing = true;
            break;
        }
    }
    if (anyProcessing)
    {
        if (settings.algorithm == Algorithm::vocoder)
        {
            renderVocoded (firstSample, voiced);
        }
        renderVoiced (firstSample, voiced, voicedWeight);
        renderUnvoiced (firstSample, unvoiced);
    }

    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const std::size_t o = firstSample + i;
        if (o >= outLength)
        {
            break;
        }
        const double p = anyProcessing ? processWeight (static_cast<double> (o)) : 0.0;
        const float original = o < source.size() ? source.samples[o] : 0.0f;
        if (p <= 0.0)
        {
            out[i] = original; // untouched: bit-exact copy
            continue;
        }
        const float synth = voicedWeight[i] * voiced[i] + (1.0f - voicedWeight[i]) * unvoiced[i];
        const double sourceSeconds = map.outputToSource (static_cast<double> (o) / rate);
        const auto gain = static_cast<float> (std::pow (10.0, changes.gainDbAt (sourceSeconds) / 20.0));
        out[i] = static_cast<float> (1.0 - p) * original + static_cast<float> (p) * synth * gain;
    }
}

audio::MonoAudio Renderer::renderAll() const
{
    audio::MonoAudio out;
    out.sampleRate = rate;
    out.samples.resize (outLength);
    constexpr std::size_t block = std::size_t{1} << 16U;
    for (std::size_t start = 0; start < outLength; start += block)
    {
        const std::size_t n = std::min (block, outLength - start);
        render (start, std::span<float> (out.samples).subspan (start, n));
    }
    return out;
}

audio::MonoAudio renderTake (const model::Take& take, RenderSettings settings)
{
    return Renderer (take, settings).renderAll();
}
} // namespace melisma::synthesis
