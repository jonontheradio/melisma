#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/TimeMap.h>
#include <melisma/core/synthesis/Voices.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ts = melisma::testsignals;
using melisma::audio::MonoAudio;
using melisma::model::Take;
using melisma::music::ScaleType;
using melisma::music::Tuning;
using namespace melisma::synthesis;

namespace
{
Tuning cMajor()
{
    Tuning t;
    t.scale.root = 0;
    t.scale.type = ScaleType::major;
    return t;
}

Take analyse (const ts::Signal& s)
{
    auto take = melisma::analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    return std::move (*take);
}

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

double centsBetween (double hz, double midi)
{
    return 1200.0 * std::log2 (hz / melisma::pitch::midiToHz (midi));
}

VoiceSettings plainHarmony (int steps)
{
    VoiceSettings v;
    v.enabled = true;
    v.type = VoiceType::harmony;
    v.scaleSteps = steps;
    v.detuneCents = 0.0;
    v.timingMs = 0.0;
    v.gainDb = 0.0;
    v.pan = 0.0;
    return v;
}
} // namespace

TEST_CASE ("Harmony intervals follow the scale", "[voices]")
{
    const auto t = cMajor();
    CHECK (harmonySemitones (60.0, 2, t) == 4);   // C -> E (major third)
    CHECK (harmonySemitones (64.0, 2, t) == 3);   // E -> G (minor third)
    CHECK (harmonySemitones (60.0, -2, t) == -3); // C -> A below
    CHECK (harmonySemitones (60.0, 4, t) == 7);   // fifth
    CHECK (harmonySemitones (60.0, 7, t) == 12);  // octave
    CHECK (harmonySemitones (71.0, 4, t) == 6);   // B -> F (diminished fifth, in the key)
    CHECK (harmonySemitones (60.3, 2, t) == 4);   // slightly sharp C still harmonises as C

    Tuning aMinor;
    aMinor.scale.root = 9;
    aMinor.scale.type = ScaleType::naturalMinor;
    CHECK (harmonySemitones (69.0, 2, aMinor) == 3); // A -> C

    Tuning chromatic; // falls back to the major scale on the root
    CHECK (harmonySemitones (60.0, 2, chromatic) == 4);
}

TEST_CASE ("A voice keeps the lead's timing", "[voices]")
{
    const auto take = analyse (ts::melody ({{60.0, 0.4}, {64.0, 0.4}, {67.0, 0.4}}));
    auto lead = take;
    auto notes = lead.notes();
    REQUIRE (notes.size() == 3);
    notes[1].edits.timeOffsetSeconds = 0.05;
    lead.restoreNotes (notes);

    auto voice = defaultVoices()[0];
    voice.enabled = true;
    const auto doubled = makeVoiceTake (lead, voice, cMajor());
    REQUIRE (doubled.notes().size() == 3);
    CHECK (TimeMap::fromTake (doubled).outputDuration() == Catch::Approx (TimeMap::fromTake (lead).outputDuration()));
    for (std::size_t i = 0; i < 3; ++i)
    {
        const auto& a = lead.notes()[i];
        const auto& b = doubled.notes()[i];
        CHECK (b.id == a.id);
        CHECK (b.edits.timeOffsetSeconds == Catch::Approx (a.edits.timeOffsetSeconds));
        CHECK (std::abs (b.edits.pitchOffsetCents - a.edits.pitchOffsetCents) <= voice.detuneCents);
    }

    // Deterministic: the same settings give the same voice.
    CHECK (makeVoiceTake (lead, voice, cMajor()).notes() == doubled.notes());
}

TEST_CASE ("Harmony voice sings a third above in the key", "[voices]")
{
    const auto take = analyse (ts::melody ({{60.0, 0.5}, {64.0, 0.5}}));
    VoiceStack stack{};
    stack[0] = plainHarmony (2);
    const auto mix = renderVoices (take, stack, cMajor());
    REQUIRE_FALSE (mix.empty());
    CHECK (mix.left.size() == renderTake (take).size());
    CHECK (mix.left.samples == mix.right.samples); // centred

    const auto& n0 = take.notes()[0];
    const auto& n1 = take.notes()[1];
    CHECK (std::abs (centsBetween (medianF0 (mix.left, n0.startSeconds + 0.1, n0.endSeconds - 0.1), 64.0)) < 15.0);
    CHECK (std::abs (centsBetween (medianF0 (mix.left, n1.startSeconds + 0.1, n1.endSeconds - 0.1), 67.0)) < 15.0);
}

TEST_CASE ("Disabled voices render nothing and pan moves a voice", "[voices]")
{
    const auto take = analyse (ts::melody ({{62.0, 0.4}}));
    CHECK (renderVoices (take, VoiceStack{}, cMajor()).empty());
    CHECK_FALSE (anyVoiceEnabled (defaultVoices()));

    VoiceStack stack{};
    stack[0] = plainHarmony (0); // unison
    stack[0].pan = -1.0;
    const auto mix = renderVoices (take, stack, cMajor());
    REQUIRE_FALSE (mix.empty());
    CHECK (std::ranges::all_of (mix.right.samples, [] (float s) { return s == 0.0f; }));
    CHECK (std::ranges::any_of (mix.left.samples, [] (float s) { return std::abs (s) > 0.01f; }));
}

TEST_CASE ("Human delay stays between 20 % and 100 % of the timing", "[voices]")
{
    MonoAudio impulses{std::vector<float> (std::size_t{44100} * 4, 0.0f), 44100.0};
    VoiceSettings v;
    v.timingMs = 20.0;
    for (std::size_t i = 4410; i < impulses.size(); i += 4410)
    {
        impulses.samples[i] = 1.0f;
    }
    const auto delayed = applyHumanDelay (impulses, v);
    REQUIRE (delayed.size() == impulses.size());
    for (std::size_t i = 4410; i + 4410 < impulses.size(); i += 4410)
    {
        // Centre of mass of the delayed impulse.
        double sum = 0.0;
        double weighted = 0.0;
        for (std::size_t k = i; k < i + 2000; ++k)
        {
            sum += delayed.samples[k];
            weighted += delayed.samples[k] * static_cast<double> (k - i);
        }
        REQUIRE (sum > 0.5);
        const double delayMs = weighted / sum / 44.1;
        CHECK (delayMs >= 4.0 - 0.1);
        CHECK (delayMs <= 20.0 + 0.1);
    }

    v.timingMs = 0.0;
    CHECK (applyHumanDelay (impulses, v).samples == impulses.samples);
}
