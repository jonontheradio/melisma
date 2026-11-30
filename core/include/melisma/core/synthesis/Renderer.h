#pragma once

#include "melisma/core/audio/MonoAudio.h"
#include "melisma/core/model/Take.h"
#include "melisma/core/synthesis/TargetPitch.h"
#include "melisma/core/synthesis/TimeMap.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace melisma::synthesis
{
/** How voiced audio is resynthesised. */
enum class Algorithm : std::uint8_t
{
    psola,   // TD-PSOLA: fast, very natural for moderate shifts
    vocoder, // WORLD vocoder: better for large pitch and formant changes, slower
};

struct RenderSettings
{
    Algorithm algorithm = Algorithm::psola;
};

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
    one after edits. One Renderer must not render from two threads at once.
    With the vocoder each voiced run is synthesised whole (and cached), so
    the output is also independent of how ranges are split. render() is deterministic for any range, so ranges can be
    rendered independently (incremental re-rendering) and concatenated. */
class Renderer
{
public:
    explicit Renderer (const model::Take& take, RenderSettings settings = {});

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

    void renderVocoded (std::size_t first, std::span<float> out) const;

    const audio::MonoAudio& source;
    const analysis::PitchTrack& track;
    RenderSettings settings;
    std::vector<std::pair<double, double>> voicedSourceRuns; // [start, end) seconds, parallel to voicedOutputRegions
    mutable std::map<std::size_t, std::vector<float>> vocoderCache; // per voiced run (not thread-safe)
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
audio::MonoAudio renderTake (const model::Take& take, RenderSettings settings = {});
} // namespace melisma::synthesis
