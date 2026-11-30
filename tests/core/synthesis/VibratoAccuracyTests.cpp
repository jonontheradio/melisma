// Accuracy of the drift / vibrato edits: renders vowels with a known slow
// drift and a known vibrato, applies the edits, and measures what is left in
// the output by least-squares fitting the pitch curve.
#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/Renderer.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <vector>

using namespace melisma;
namespace ts = melisma::testsignals;

namespace
{
constexpr double twoPi = 2.0 * std::numbers::pi;
constexpr double driftRateHz = 0.7;

struct Fit
{
    double vibratoCents = 0.0; // amplitude of the sinusoid at the vibrato rate
    double driftCents = 0.0;   // amplitude of the sinusoid at the drift rate
};

/** Least squares: cents(t) ~ c0 + c1 t + drift sin/cos + vibrato sin/cos. */
Fit fitPitch (const audio::MonoAudio& a, double from, double to, double vibratoHz, double centreMidi)
{
    const auto track = analysis::detectPitchYin (a);
    constexpr std::size_t n = 6;
    std::array<std::array<double, n + 1>, n> m{}; // normal equations, augmented
    for (const auto& f : track.frames)
    {
        if (f.timeSeconds < from || f.timeSeconds > to || !f.hasPitch())
        {
            continue;
        }
        const double t = f.timeSeconds;
        const std::array<double, n> basis{1.0,
                                          t - from,
                                          std::sin (twoPi * driftRateHz * t),
                                          std::cos (twoPi * driftRateHz * t),
                                          std::sin (twoPi * vibratoHz * t),
                                          std::cos (twoPi * vibratoHz * t)};
        const double y = 100.0 * (pitch::hzToMidi (f.f0Hz) - centreMidi);
        for (std::size_t r = 0; r < n; ++r)
        {
            for (std::size_t c = 0; c < n; ++c)
            {
                m.at (r).at (c) += basis.at (r) * basis.at (c);
            }
            m.at (r).at (n) += basis.at (r) * y;
        }
    }
    // Gaussian elimination.
    for (std::size_t p = 0; p < n; ++p)
    {
        for (std::size_t r = p + 1; r < n; ++r)
        {
            const double k = m.at (r).at (p) / m.at (p).at (p);
            for (std::size_t c = p; c <= n; ++c)
            {
                m.at (r).at (c) -= k * m.at (p).at (c);
            }
        }
    }
    std::array<double, n> x{};
    for (std::size_t p = n; p-- > 0;)
    {
        double s = m.at (p).at (n);
        for (std::size_t c = p + 1; c < n; ++c)
        {
            s -= m.at (p).at (c) * x.at (c);
        }
        x.at (p) = s / m.at (p).at (p);
    }
    return {std::hypot (x[4], x[5]), std::hypot (x[2], x[3])};
}

struct Case
{
    double vibratoHz;
    double vibratoCents;
    double driftCents;
};

/** A 2 s note around G3 with a 0.7 Hz drift and a vibrato. */
ts::Signal makeNote (const Case& c)
{
    const double base = pitch::midiToHz (55.0);
    ts::VowelSettings voice;
    voice.vibratoRateHz = c.vibratoHz;
    voice.vibratoDepthCents = c.vibratoCents;
    auto s = ts::silence (0.2);
    auto note = ts::vowelWithPitchCurve (
        voice, [base, &c] (double t)
        { return base * pitch::centsToRatio (c.driftCents * std::sin (twoPi * driftRateHz * (t + 0.2))); }, 2.0);
    ts::applyFades (note, 0.02);
    s.append (note);
    s.append (ts::silence (0.2));
    return s;
}

model::Take analyse (const Case& c)
{
    const auto s = makeNote (c);
    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    REQUIRE (take->notes().size() == 1);
    return std::move (*take);
}

Fit renderWith (model::Take take, const Case& c, double driftAmount, double vibratoAmount)
{
    auto notes = take.notes();
    notes[0].edits.driftAmount = driftAmount;
    notes[0].edits.vibratoAmount = vibratoAmount;
    take.restoreNotes (notes);
    const auto out = synthesis::renderTake (take);
    // Measure away from the note's edges.
    return fitPitch (out, 0.5, 1.9, c.vibratoHz, 55.0);
}
} // namespace

TEST_CASE ("Vibrato and drift edits are accurate", "[synthesis][vibrato]")
{
    for (const Case c : {Case{5.5, 40.0, 25.0}, Case{4.5, 40.0, 25.0}, Case{7.0, 30.0, 25.0}})
    {
        const auto take = analyse (c);
        const auto original = renderWith (take, c, 1.0, 1.0);
        const auto noVibrato = renderWith (take, c, 1.0, 0.0);
        const auto doubleVibrato = renderWith (take, c, 1.0, 2.0);
        const auto noDrift = renderWith (take, c, 0.0, 1.0);
        const auto flat = renderWith (take, c, 0.0, 0.0);

        std::cout << "vibrato " << c.vibratoHz << " Hz +-" << c.vibratoCents << " c, drift +-" << c.driftCents << " c\n"
                  << "  unedited      vib " << original.vibratoCents << "  drift " << original.driftCents << "\n"
                  << "  vibrato 0     vib " << noVibrato.vibratoCents << "  drift " << noVibrato.driftCents << "\n"
                  << "  vibrato 200%  vib " << doubleVibrato.vibratoCents << "  drift " << doubleVibrato.driftCents
                  << "\n"
                  << "  drift 0       vib " << noDrift.vibratoCents << "  drift " << noDrift.driftCents << "\n"
                  << "  both 0        vib " << flat.vibratoCents << "  drift " << flat.driftCents << "\n";

        CHECK (std::abs (original.vibratoCents - c.vibratoCents) < 0.1 * c.vibratoCents);
        // What is left of a removed vibrato must be inaudible (a few cents, from the source's own marks).
        CHECK (noVibrato.vibratoCents < 5.0);
        CHECK (std::abs (noVibrato.driftCents - c.driftCents) < 0.15 * c.driftCents);
        CHECK (std::abs (doubleVibrato.vibratoCents - 2.0 * c.vibratoCents) < 0.15 * c.vibratoCents);
        CHECK (std::abs (noDrift.vibratoCents - c.vibratoCents) < 0.1 * c.vibratoCents);
        CHECK (noDrift.driftCents < 0.15 * c.driftCents);
        CHECK (flat.vibratoCents < 5.0);
        CHECK (flat.driftCents < 0.15 * c.driftCents);
    }
}
