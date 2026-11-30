#include "melisma/core/synthesis/Vocoder.h"

#include <world/cheaptrick.h>
#include <world/d4c.h>
#include <world/synthesis.h>

#include <algorithm>
#include <cmath>

namespace melisma::synthesis
{
namespace
{
/** Frames x bins matrix with the double** view WORLD expects. */
class Matrix
{
public:
    Matrix (std::size_t rows, std::size_t columns)
        : data (rows * columns, 0.0)
        , pointers (rows)
        , cols (columns)
    {
        for (std::size_t r = 0; r < rows; ++r)
        {
            pointers[r] = data.data() + r * columns; // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        }
    }

    double** rows() { return pointers.data(); }
    double* row (std::size_t r) { return pointers[r]; }
    const double* row (std::size_t r) const { return pointers[r]; }
    std::size_t columns() const { return cols; }

private:
    std::vector<double> data;
    std::vector<double*> pointers;
    std::size_t cols;
};

constexpr double marginSeconds = 0.05;
} // namespace

std::vector<float> vocode (const audio::MonoAudio& source, const analysis::PitchTrack& track, const TimeMap& map,
                           const FrameChanges& changes, double sourceStart, double sourceEnd, double outputStart,
                           double outputEnd)
{
    const auto fs = static_cast<int> (std::lround (source.sampleRate));
    const double hop = track.hopSeconds;
    const auto outLength =
        static_cast<std::size_t> (std::max (0.0, std::round ((outputEnd - outputStart) * source.sampleRate)));
    std::vector<float> result (outLength, 0.0f);
    if (outLength == 0 || source.empty() || track.empty())
    {
        return result;
    }

    // ---- Analysis of the source stretch (with margins) ----
    const double segStart = std::max (0.0, sourceStart - marginSeconds);
    const double segEnd = std::min (source.durationSeconds(), sourceEnd + marginSeconds);
    const auto first = static_cast<std::size_t> (segStart * source.sampleRate);
    const auto last = std::min (source.size(), static_cast<std::size_t> (segEnd * source.sampleRate));
    if (last <= first + 16)
    {
        return result;
    }
    std::vector<double> x (source.samples.begin() + static_cast<std::ptrdiff_t> (first),
                           source.samples.begin() + static_cast<std::ptrdiff_t> (last));

    const auto f0At = [&track] (double seconds)
    {
        const auto& f = track.frames[track.frameIndexAt (seconds)];
        return f.hasPitch() ? f.f0Hz : 0.0;
    };

    const double xStart = static_cast<double> (first) / source.sampleRate;
    const auto numIn =
        static_cast<std::size_t> (std::floor (static_cast<double> (x.size()) / source.sampleRate / hop)) + 1;
    std::vector<double> times (numIn);
    std::vector<double> f0In (numIn);
    for (std::size_t i = 0; i < numIn; ++i)
    {
        times[i] = static_cast<double> (i) * hop;
        f0In[i] = f0At (xStart + times[i]);
    }

    CheapTrickOption cheapTrick{};
    InitializeCheapTrickOption (fs, &cheapTrick);
    const int fftSize = GetFFTSizeForCheapTrick (fs, &cheapTrick);
    cheapTrick.fft_size = fftSize;
    const auto bins = static_cast<std::size_t> (fftSize) / 2 + 1;

    Matrix envelope (numIn, bins);
    Matrix aperiodicity (numIn, bins);
    CheapTrick (x.data(), static_cast<int> (x.size()), fs, times.data(), f0In.data(), static_cast<int> (numIn),
                &cheapTrick, envelope.rows());
    D4COption d4c{};
    InitializeD4COption (&d4c);
    D4C (x.data(), static_cast<int> (x.size()), fs, times.data(), f0In.data(), static_cast<int> (numIn), fftSize, &d4c,
         aperiodicity.rows());

    // ---- Output frames: re-timed, re-pitched, formant-warped ----
    const double outFrom = outputStart - marginSeconds;
    const auto numOut = static_cast<std::size_t> (std::ceil ((outputEnd + marginSeconds - outFrom) / hop)) + 1;
    std::vector<double> f0Out (numOut, 0.0);
    Matrix envelopeOut (numOut, bins);
    Matrix aperiodicityOut (numOut, bins);

    for (std::size_t i = 0; i < numOut; ++i)
    {
        const double sourceTime = map.outputToSource (outFrom + static_cast<double> (i) * hop);
        const double pos = std::clamp ((sourceTime - xStart) / hop, 0.0, static_cast<double> (numIn - 1));
        const auto a = static_cast<std::size_t> (pos);
        const std::size_t b = std::min (a + 1, numIn - 1);
        const double frac = pos - static_cast<double> (a);

        const double f0 = f0At (sourceTime);
        f0Out[i] = f0 > 0.0 ? f0 * std::exp2 (changes.centsAt (sourceTime) / 1200.0) : 0.0;

        // Formant shift: the envelope at bin k comes from bin k / ratio.
        const double warp = std::exp2 (-changes.formantAt (sourceTime) / 12.0);
        for (std::size_t k = 0; k < bins; ++k)
        {
            const double from = std::min (static_cast<double> (bins - 1), static_cast<double> (k) * warp);
            const auto k0 = static_cast<std::size_t> (from);
            const std::size_t k1 = std::min (k0 + 1, bins - 1);
            const double kf = from - static_cast<double> (k0);
            const auto lerp = [&] (const Matrix& m, std::size_t frame)
            { return m.row (frame)[k0] + kf * (m.row (frame)[k1] - m.row (frame)[k0]); };
            envelopeOut.row (i)[k] = lerp (envelope, a) + frac * (lerp (envelope, b) - lerp (envelope, a));
            aperiodicityOut.row (i)[k] =
                aperiodicity.row (a)[k] + frac * (aperiodicity.row (b)[k] - aperiodicity.row (a)[k]);
        }
    }

    const auto yLength = static_cast<int> (std::ceil (static_cast<double> (numOut - 1) * hop * source.sampleRate)) + 1;
    std::vector<double> y (static_cast<std::size_t> (yLength), 0.0);
    Synthesis (f0Out.data(), static_cast<int> (numOut), envelopeOut.rows(), aperiodicityOut.rows(), fftSize,
               hop * 1000.0, fs, yLength, y.data());

    const auto offset = static_cast<std::size_t> (std::lround (marginSeconds * source.sampleRate));
    for (std::size_t i = 0; i < outLength && offset + i < y.size(); ++i)
    {
        result[i] = static_cast<float> (y[offset + i]);
    }
    return result;
}
} // namespace melisma::synthesis
