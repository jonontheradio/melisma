#include "TestSignals.h"

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/model/TakeSerializer.h>

#include <catch2/catch_test_macros.hpp>

using namespace melisma;
namespace ts = melisma::testsignals;

TEST_CASE ("A take's analysis and edits survive a save/load round trip", "[core][model][serialize]")
{
    const auto s = ts::melody ({{57.0, 0.4}, {62.0, 0.3}, {64.0, 0.4}});
    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    auto& n = *take->findNote (take->notes()[1].id);
    n.edits.pitchOffsetCents = 123.0;
    n.edits.formantShiftSemitones = -2.5;
    n.edits.muted = true;
    n.edits.transitionSeconds = 0.2;

    const auto bytes = model::serializeAnalysis (*take);
    const auto restored = model::deserializeAnalysis (bytes, take->source());
    REQUIRE (restored.has_value());
    CHECK (restored->notes() == take->notes());
    CHECK (restored->pitchMarks().positions == take->pitchMarks().positions);
    REQUIRE (restored->pitch().size() == take->pitch().size());
    CHECK (restored->pitch().frames.back().f0Hz == take->pitch().frames.back().f0Hz);
    CHECK (restored->pitch().hopSeconds == take->pitch().hopSeconds);

    // New notes after a reload never reuse an existing id.
    auto copy = *restored;
    const auto newId = copy.addNote ({});
    for (const auto& note : take->notes())
    {
        CHECK (note.id != newId);
    }
}

TEST_CASE ("Corrupt or truncated data is rejected", "[core][model][serialize]")
{
    const auto s = ts::melody ({{60.0, 0.3}});
    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    auto bytes = model::serializeAnalysis (*take);

    CHECK_FALSE (model::deserializeAnalysis ({}, take->source()).has_value());
    for (const std::size_t cut : {std::size_t{3}, std::size_t{20}, bytes.size() / 2, bytes.size() - 1})
    {
        CHECK_FALSE (model::deserializeAnalysis (std::span (bytes).first (cut), take->source()).has_value());
    }
    auto badMagic = bytes;
    badMagic[0] = 'X';
    CHECK_FALSE (model::deserializeAnalysis (badMagic, take->source()).has_value());
    auto badVersion = bytes;
    badVersion[4] = 99;
    CHECK_FALSE (model::deserializeAnalysis (badVersion, take->source()).has_value());
    // Pitch marks beyond the audio (wrong audio for this analysis).
    CHECK_FALSE (model::deserializeAnalysis (bytes, audio::MonoAudio{std::vector<float> (10), 44100.0}).has_value());
}
