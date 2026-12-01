#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/Renderer.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <span>
#include <vector>

using namespace melisma;
namespace ts = melisma::testsignals;
using synthesis::Algorithm;
using synthesis::RenderSettings;

namespace
{
model::Take analyse (const ts::Signal& s)
{
    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    return std::move (*take);
}

ts::Signal vowelNote (double f0, double formantScale = 1.0)
{
    ts::VowelSettings v;
    v.f0Hz = f0;
    v.vibratoRateHz = 5.0;
    v.vibratoDepthCents = 20.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        v.formantsHz[i] *= formantScale;
        v.bandwidthsHz[i] *= formantScale;
    }
    auto s = ts::silence (0.1);
    auto note = ts::vowel (v, 1.0);
    ts::applyFades (note, 0.02);
    s.append (note);
    s.append (ts::silence (0.1));
    return s;
}

double medianF0 (const audio::MonoAudio& a, double from, double to)
{
    const auto track = analysis::detectPitchYin (a);
    std::vector<double> f;
    for (const auto& fr : track.frames)
    {
        if (fr.timeSeconds >= from && fr.timeSeconds <= to && fr.hasPitch())
        {
            f.push_back (fr.f0Hz);
        }
    }
    std::ranges::sort (f);
    return f.empty() ? 0.0 : f[f.size() / 2];
}

double rms (const audio::MonoAudio& a, double from, double to)
{
    double sum = 0.0;
    const auto i0 = static_cast<std::size_t> (from * a.sampleRate);
    const auto i1 = static_cast<std::size_t> (to * a.sampleRate);
    for (std::size_t i = i0; i < i1; ++i)
    {
        sum += static_cast<double> (a.samples[i]) * static_cast<double> (a.samples[i]);
    }
    return std::sqrt (sum / static_cast<double> (i1 - i0));
}

/** dB amplitudes of the first harmonics of f0 (Hann window). */
std::vector<double> harmonics (const audio::MonoAudio& a, double f0, double from, double to, int count)
{
    const auto i0 = static_cast<std::size_t> (from * a.sampleRate);
    const auto n = static_cast<std::size_t> ((to - from) * a.sampleRate);
    std::vector<double> db;
    for (int h = 1; h <= count; ++h)
    {
        double re = 0.0;
        double im = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            const double w =
                0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * static_cast<double> (i) / static_cast<double> (n));
            const double ph = 2.0 * std::numbers::pi * f0 * h * static_cast<double> (i) / a.sampleRate;
            re += w * static_cast<double> (a.samples[i0 + i]) * std::cos (ph);
            im += w * static_cast<double> (a.samples[i0 + i]) * std::sin (ph);
        }
        db.push_back (10.0 * std::log10 (re * re + im * im + 1e-12));
    }
    return db;
}

/** Level-independent RMS distance between dB profiles. */
double distance (const std::vector<double>& a, const std::vector<double>& b)
{
    double mean = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        mean += a[i] - b[i];
    }
    mean /= static_cast<double> (a.size());
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        sum += (a[i] - b[i] - mean) * (a[i] - b[i] - mean);
    }
    return std::sqrt (sum / static_cast<double> (a.size()));
}

struct Measures
{
    double pitchErrorCents;
    double levelDb;
    double spectralDistanceDb; // to a vowel synthesised directly at the target pitch
    double milliseconds;
};

Measures measure (Algorithm algorithm, double baseHz, double cents, double formantSemitones = 0.0)
{
    const auto s = vowelNote (baseHz);
    auto take = analyse (s);
    REQUIRE (take.notes().size() == 1);
    auto& e = take.findNote (take.notes()[0].id)->edits;
    e.pitchOffsetCents = cents;
    e.formantShiftSemitones = formantSemitones;

    const auto t0 = std::chrono::steady_clock::now();
    const auto out = synthesis::renderTake (take, RenderSettings{algorithm});
    const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();

    const audio::MonoAudio original{s.samples, s.sampleRate};
    const double targetHz = baseHz * pitch::centsToRatio (cents);
    const auto ideal = vowelNote (targetHz, std::exp2 (formantSemitones / 12.0));
    const int count = std::min (25, static_cast<int> (8000.0 / targetHz));
    return {pitch::centsBetween (medianF0 (original, 0.4, 0.9), medianF0 (out, 0.4, 0.9)) - cents,
            20.0 * std::log10 (rms (out, 0.3, 1.0) / rms (original, 0.3, 1.0)),
            distance (harmonics (out, targetHz, 0.35, 0.95, count),
                      harmonics ({ideal.samples, ideal.sampleRate}, targetHz, 0.35, 0.95, count)),
            ms};
}
} // namespace

TEST_CASE ("PSOLA vs WORLD vocoder: pitch, level and spectral fidelity", "[core][synthesis][vocoder]")
{
    std::printf ("\n%-7s %-12s %10s %10s %12s %9s\n", "shift", "algorithm", "pitch err", "level", "spectrum", "time");
    for (const double cents : {-1200.0, -700.0, -200.0, 200.0, 700.0, 1200.0})
    {
        for (const auto algorithm : {Algorithm::psola, Algorithm::vocoder})
        {
            const auto m = measure (algorithm, 196.0, cents);
            std::printf ("%+6.0fc %-12s %+9.1fc %+8.2fdB %10.2fdB %7.0fms\n", cents,
                         algorithm == Algorithm::psola ? "PSOLA" : "vocoder", m.pitchErrorCents, m.levelDb,
                         m.spectralDistanceDb, m.milliseconds);
            INFO ((algorithm == Algorithm::psola ? "PSOLA " : "vocoder ") << cents << " c");
            CHECK (std::abs (m.pitchErrorCents) < 10.0);
            CHECK (std::abs (m.levelDb) < 3.0);
            CHECK (m.spectralDistanceDb < 8.0);
        }
    }
}

TEST_CASE ("Formant shift: PSOLA vs vocoder", "[core][synthesis][vocoder]")
{
    for (const double semitones : {-4.0, 4.0})
    {
        const auto psola = measure (Algorithm::psola, 110.0, 0.0, semitones);
        const auto vocoder = measure (Algorithm::vocoder, 110.0, 0.0, semitones);
        std::printf ("formants %+.0f st: PSOLA %.2f dB, vocoder %.2f dB from a vowel with really shifted formants\n",
                     semitones, psola.spectralDistanceDb, vocoder.spectralDistanceDb);
        CHECK (psola.spectralDistanceDb < 6.0);
        CHECK (vocoder.spectralDistanceDb < 6.0);
        CHECK (std::abs (psola.pitchErrorCents) < 5.0);
        CHECK (std::abs (vocoder.pitchErrorCents) < 5.0);
    }
}

TEST_CASE ("Vocoder mode keeps the renderer's guarantees", "[core][synthesis][vocoder]")
{
    const auto s = ts::legatoMelody ({{57.0, 0.4}, {60.0, 0.4}, {64.0, 0.5}});
    auto take = analyse (s);
    const RenderSettings vocoder{Algorithm::vocoder};

    // Unedited: still a bit-exact copy.
    CHECK (synthesis::renderTake (take, vocoder).samples == s.samples);

    // Rendering in blocks equals rendering at once.
    take.findNote (take.notes()[1].id)->edits.pitchOffsetCents = 300.0;
    const synthesis::Renderer renderer (take, vocoder);
    const auto all = renderer.renderAll();
    std::vector<float> pieces (renderer.outputLength());
    for (std::size_t pos = 0; pos < pieces.size(); pos += 1000)
    {
        const synthesis::Renderer fresh (take, vocoder); // a new cache every block
        fresh.render (pos, std::span<float> (pieces).subspan (pos, std::min<std::size_t> (1000, pieces.size() - pos)));
    }
    CHECK (pieces == all.samples);
}
