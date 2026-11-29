#pragma once

#include "melisma/core/audio/MonoAudio.h"
#include "melisma/core/model/Take.h"
#include "melisma/core/synthesis/TargetPitch.h"
#include "melisma/core/synthesis/TimeMap.h"

#include <cstddef>
#include <span>
#include <vector>

namespace melisma::synthesis
{
/** Renders a take with its edits applied.

    - Voiced parts (runs of pitch marks) use TD-PSOLA: two-period grains taken
      around the analysis pitch marks are re-placed at the target period.
      Formants are preserved because the grains themselves are not resampled,
      unless a formant shift is requested: then each grain is read faster or
      slower (keeping its placement, hence the pitch), which moves the
      spectral envelope.
    - Unvoiced parts (consonants, breaths, noise) use plain overlap-add of
      short grains following the time map, so they are stretched or moved but
      never pitch-shifted.
    - Wherever nothing is edited the ORIGINAL samples are copied untouched,
      with short crossfades into processed regions. An unedited take renders
      bit-exactly to its source.

    A Renderer is a snapshot of the take's edits at construction: build a new
    one after edits. render() is deterministic for any range, so ranges can be
    rendered independently (incremental re-rendering) and concatenated. */
class Renderer
{
public:
    explicit Renderer (const model::Take& take);

    double sampleRate() const { return rate; }
    /** Length of the rendered output, in samples. */
    std::size_t outputLength() const { return outLength; }

    /** Renders output samples [firstSample, firstSample + out.size()). */
    void render (std::size_t firstSample, std::span<float> out) const;

    /** Renders the whole take. */
    audio::MonoAudio renderAll() const;

    const TimeMap& timeMap() const { return map; }

private:
    struct SynthesisMark
    {
        double outputPosition;    // samples
        std::size_t analysisMark; // index into marks
        double scale;
        double formantRatio; // > 1 reads the grain faster: formants move up
        double leftSamples;  // grain extent before the mark
        double rightSamples; // grain extent after the mark
    };

    double processWeight (double outputSample) const;
    float sourceSample (double sourcePosition) const;
    void renderVoiced (std::size_t first, std::span<float> out, std::span<float> weight) const;
    void renderUnvoiced (std::size_t first, std::span<float> out) const;

    const audio::MonoAudio& source;
    std::vector<std::size_t> marks;
    double rate;
    TimeMap map;
    FrameChanges changes;
    std::size_t outLength = 0;
    std::vector<SynthesisMark> synthesisMarks;
    std::vector<std::pair<double, double>> voicedOutputRegions; // [start, end) in output samples
    std::vector<std::pair<double, double>> editedOutputRegions; // where processing is needed
};

/** Convenience: renders a take with its current edits. */
audio::MonoAudio renderTake (const model::Take& take);
} // namespace melisma::synthesis
