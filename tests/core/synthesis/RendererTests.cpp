#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/Renderer.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ts = melisma::testsignals;
using melisma::audio::MonoAudio;
using melisma::model::Take;
using melisma::synthesis::Renderer;
using melisma::synthesis::renderTake;

namespace
{
Take analyse (const ts::Signal& s)
{
    auto take = melisma::analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    return std::move (*take);
}

/** Median f0 (Hz) measured by YIN between two times. */
double medianF0 (const MonoAudio& a, double from, double to)
{
    const auto track = melisma::analysis::detectPitchYin (a);
    std::vector<double> f;
    for (const auto& fr : track.frames)
    {
        if (fr.timeSeconds >= from && fr.timeSeconds <= to && fr.hasPitch())
        {
            f.push_back (fr.f0Hz);
        }
    }
    if (f.empty())
    {
        return 0.0;
    }
    std::ranges::sort (f);
    return f[f.size() / 2];
}

double rms (const MonoAudio& a, double from, double to)
{
    const auto i0 = static_cast<std::size_t> (from * a.sampleRate);
    const auto i1 = std::min (a.size(), static_cast<std::size_t> (to * a.sampleRate));
    double sum = 0.0;
    for (std::size_t i = i0; i < i1; ++i)
    {
        sum += static_cast<double> (a.samples[i]) * static_cast<double> (a.samples[i]);
    }
    return std::sqrt (sum / static_cast<double> (std::max<std::size_t> (1, i1 - i0)));
}

float maxStep (const std::vector<float>& x)
{
    float m = 0.0f;
    for (std::size_t i = 1; i < x.size(); ++i)
    {
        m = std::max (m, std::abs (x[i] - x[i - 1]));
    }
    return m;
}

ts::Signal vowelNote (double midi, double seconds)
{
    ts::VowelSettings v;
    v.f0Hz = melisma::pitch::midiToHz (midi);
    v.vibratoRateHz = 5.5;
    v.vibratoDepthCents = 30.0;
    auto s = ts::silence (0.15);
    auto note = ts::vowel (v, seconds);
    ts::applyFades (note, 0.02);
    s.append (note);
    s.append (ts::silence (0.15));
    return s;
}

double centsShiftMeasured (const ts::Signal& s, double cents, double from, double to)
{
    auto take = analyse (s);
    REQUIRE (take.notes().size() == 1);
    take.findNote (take.notes()[0].id)->edits.pitchOffsetCents = cents;
    const auto out = renderTake (take);
    const MonoAudio original{s.samples, s.sampleRate};
    return melisma::pitch::centsBetween (medianF0 (original, from, to), medianF0 (out, from, to));
}
} // namespace

TEST_CASE ("An unedited take renders bit-exactly to its source", "[core][synthesis]")
{
    const auto s = ts::melody ({{57.0, 0.4}, {62.0, 0.3}, {64.0, 0.4}});
    const auto take = analyse (s);
    const auto out = renderTake (take);
    REQUIRE (out.size() == s.samples.size());
    CHECK (out.samples == s.samples);
}

TEST_CASE ("Pitch shift lands on the requested pitch", "[core][synthesis]")
{
    // Issue #39: 220 Hz moved up 2 semitones must measure 246.9 Hz +- 3 cents.
    auto sine = ts::silence (0.1);
    auto tone = ts::sine (220.0, 0.8, 44100.0, 0.5f);
    ts::applyFades (tone, 0.02);
    sine.append (tone);
    sine.append (ts::silence (0.1));
    const double sineShift = centsShiftMeasured (sine, 200.0, 0.3, 0.7);
    INFO ("sine: " << sineShift << " cents");
    CHECK (std::abs (sineShift - 200.0) < 3.0);

    for (const double cents : {-500.0, -100.0, 100.0, 300.0, 700.0})
    {
        const double measured = centsShiftMeasured (vowelNote (57.0, 1.0), cents, 0.4, 0.95);
        INFO ("vowel shifted " << cents << " cents measures " << measured);
        CHECK (std::abs (measured - cents) < 5.0);
    }
}

TEST_CASE ("Pitch shift keeps the level", "[core][synthesis]")
{
    const auto s = vowelNote (60.0, 1.0);
    for (const double cents : {-1200.0, -700.0, -300.0, 300.0, 700.0, 1200.0})
    {
        auto take = analyse (s);
        take.findNote (take.notes()[0].id)->edits.pitchOffsetCents = cents;
        const auto out = renderTake (take);
        const double ratioDb = 20.0 * std::log10 (rms (out, 0.3, 1.0) / rms ({s.samples, s.sampleRate}, 0.3, 1.0));
        INFO (cents << " cents: level change " << ratioDb << " dB");
        CHECK (std::abs (ratioDb) < 1.5);
    }
}

TEST_CASE ("Only the edited note changes", "[core][synthesis]")
{
    const auto s = ts::melody ({{57.0, 0.4}, {62.0, 0.4}, {64.0, 0.4}}, true, 0.15);
    auto take = analyse (s);
    REQUIRE (take.notes().size() == 3);
    const auto& middle = take.notes()[1];
    take.findNote (middle.id)->edits.pitchOffsetCents = 200.0;
    const auto out = renderTake (take);

    REQUIRE (out.size() == s.samples.size());
    const auto editStart = static_cast<std::size_t> ((middle.startSeconds - 0.06) * s.sampleRate);
    const auto editEnd = static_cast<std::size_t> ((middle.endSeconds + 0.06) * s.sampleRate);
    std::size_t differing = 0;
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        if ((i < editStart || i >= editEnd) && out.samples[i] != s.samples[i])
        {
            ++differing;
        }
    }
    CHECK (differing == 0);

    const MonoAudio original{s.samples, s.sampleRate};
    const double mid = 0.5 * (middle.startSeconds + middle.endSeconds);
    CHECK (std::abs (melisma::pitch::centsBetween (medianF0 (original, mid - 0.1, mid + 0.1),
                                                   medianF0 (out, mid - 0.1, mid + 0.1))
                     - 200.0)
           < 5.0);
}

TEST_CASE ("Edits do not create clicks", "[core][synthesis]")
{
    const auto s = ts::legatoMelody ({{57.0, 0.4}, {60.0, 0.4}, {62.0, 0.4}, {57.0, 0.5}});
    auto take = analyse (s);
    double cents = 150.0;
    for (const auto& n : take.notes())
    {
        take.findNote (n.id)->edits.pitchOffsetCents = cents;
        cents = -cents;
    }
    const auto out = renderTake (take);
    INFO ("max step: source " << maxStep (s.samples) << ", output " << maxStep (out.samples));
    // A higher pitch legitimately has steeper slopes (~ ratio); clicks would be far larger.
    CHECK (maxStep (out.samples) < 1.6f * maxStep (s.samples));
}

TEST_CASE ("Time stretch lengthens a note without changing its pitch", "[core][synthesis]")
{
    const auto s = ts::melody ({{57.0, 0.4}, {62.0, 0.4}, {64.0, 0.4}}, true, 0.15);
    auto take = analyse (s);
    REQUIRE (take.notes().size() == 3);
    const auto middle = take.notes()[1];
    take.findNote (middle.id)->edits.timeStretch = 1.5;
    const auto out = renderTake (take);

    // The extra length first fills the gap after the note, then pushes the rest.
    const double gapAfter = take.notes()[2].startSeconds - middle.endSeconds;
    const double extra = std::max (0.0, 0.5 * middle.durationSeconds() - gapAfter);
    INFO ("gap after " << gapAfter << ", output grows " << out.durationSeconds() - s.durationSeconds());
    CHECK (std::abs (out.durationSeconds() - (s.durationSeconds() + extra)) < 0.01);

    const auto reanalysed = melisma::analysis::analyseTake (out);
    REQUIRE (reanalysed.has_value());
    REQUIRE (reanalysed->notes().size() == 3);
    const auto& stretched = reanalysed->notes()[1];
    INFO ("stretched note: " << stretched.durationSeconds() << " s (was " << middle.durationSeconds() << ")");
    CHECK (std::abs (stretched.durationSeconds() - 1.5 * middle.durationSeconds()) < 0.04);
    CHECK (std::abs (stretched.detectedMidi - middle.detectedMidi) < 0.05);
}

TEST_CASE ("Moving a note in time moves its audio", "[core][synthesis]")
{
    const auto s = ts::melody ({{57.0, 0.4}, {62.0, 0.3}, {64.0, 0.4}}, true, 0.25);
    auto take = analyse (s);
    REQUIRE (take.notes().size() == 3);
    const auto middle = take.notes()[1];
    take.findNote (middle.id)->edits.timeOffsetSeconds = 0.1;
    const auto out = renderTake (take);

    const auto reanalysed = melisma::analysis::analyseTake (out);
    REQUIRE (reanalysed.has_value());
    REQUIRE (reanalysed->notes().size() == 3);
    INFO ("moved note starts at " << reanalysed->notes()[1].startSeconds << " (was " << middle.startSeconds << ")");
    CHECK (std::abs (reanalysed->notes()[1].startSeconds - (middle.startSeconds + 0.1)) < 0.03);
    CHECK (std::abs (out.durationSeconds() - s.durationSeconds()) < 0.01); // the gaps absorb the move
}

TEST_CASE ("Gain and mute change the level of a note", "[core][synthesis]")
{
    const auto s = vowelNote (62.0, 0.8);
    const MonoAudio original{s.samples, s.sampleRate};
    auto take = analyse (s);
    const auto id = take.notes()[0].id;

    take.findNote (id)->edits.gainDb = -6.0;
    const double ratio = rms (renderTake (take), 0.35, 0.75) / rms (original, 0.35, 0.75);
    CHECK (std::abs (20.0 * std::log10 (ratio) + 6.0) < 0.5);

    take.findNote (id)->edits.muted = true;
    CHECK (rms (renderTake (take), 0.35, 0.75) < 1.0e-4);
}

TEST_CASE ("Consonants are kept, not pitch-shifted away", "[core][synthesis]")
{
    ts::VowelSettings v;
    v.f0Hz = 196.0;
    auto s = ts::silence (0.1);
    s.append (ts::vowel (v, 0.4));
    s.append (ts::noise (0.15, 44100.0, 0.15f, 5));
    s.append (ts::vowel (v, 0.4));
    s.append (ts::silence (0.1));
    auto take = analyse (s);
    for (const auto& n : take.notes())
    {
        take.findNote (n.id)->edits.pitchOffsetCents = 300.0;
    }
    const auto out = renderTake (take);
    const MonoAudio original{s.samples, s.sampleRate};
    const double ratioDb = 20.0 * std::log10 (rms (out, 0.53, 0.62) / rms (original, 0.53, 0.62));
    INFO ("consonant level change " << ratioDb << " dB");
    CHECK (std::abs (ratioDb) < 1.0);
}

TEST_CASE ("Rendering in blocks equals rendering at once", "[core][synthesis]")
{
    const auto s = ts::legatoMelody ({{57.0, 0.3}, {61.0, 0.3}, {64.0, 0.4}});
    auto take = analyse (s);
    for (const auto& n : take.notes())
    {
        take.findNote (n.id)->edits.pitchOffsetCents = -120.0;
    }
    const Renderer renderer (take);
    const auto all = renderer.renderAll();

    std::vector<float> pieces (renderer.outputLength());
    std::size_t pos = 0;
    std::size_t block = 37;
    while (pos < pieces.size())
    {
        const std::size_t n = std::min (block, pieces.size() - pos);
        renderer.render (pos, std::span<float> (pieces).subspan (pos, n));
        pos += n;
        block = block * 3 % 4093 + 512;
    }
    CHECK (pieces == all.samples);
}
