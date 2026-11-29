#include "TestSignals.h"

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/RenderJob.h>
#include <melisma/core/synthesis/Renderer.h>

#include <catch2/catch_test_macros.hpp>

namespace ts = melisma::testsignals;
using namespace melisma::synthesis;

namespace
{
melisma::model::Take analyse()
{
    const auto s = ts::melody ({{57.0, 0.4}, {62.0, 0.4}, {64.0, 0.4}, {60.0, 0.5}}, true, 0.12);
    auto take = melisma::analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    REQUIRE (take->notes().size() == 4);
    return std::move (*take);
}
} // namespace

TEST_CASE ("Dirty range covers only the changed note for pitch edits", "[core][synthesis][incremental]")
{
    auto take = analyse();
    const auto before = captureEdits (take);
    CHECK_FALSE (dirtyOutputRange (take, before).has_value());

    const auto note = take.notes()[2];
    take.findNote (note.id)->edits.pitchOffsetCents = 100.0;
    const auto range = dirtyOutputRange (take, before);
    REQUIRE (range.has_value());
    CHECK (range->first <= note.startSeconds - 0.05);
    CHECK (range->first >= note.startSeconds - 0.15);
    CHECK (range->second >= note.endSeconds + 0.05);
    CHECK (range->second <= note.endSeconds + 0.15);
}

TEST_CASE ("Time edits dirty everything after the note", "[core][synthesis][incremental]")
{
    auto take = analyse();
    const auto before = captureEdits (take);
    const auto note = take.notes()[1];
    take.findNote (note.id)->edits.timeStretch = 1.3;
    const auto range = dirtyOutputRange (take, before);
    REQUIRE (range.has_value());
    CHECK (range->first < note.startSeconds);
    CHECK (range->second > TimeMap::fromTake (take).outputDuration());
}

TEST_CASE ("Incremental render equals a full render", "[core][synthesis][incremental]")
{
    auto take = analyse();
    const auto first = renderTake (take);

    const auto before = captureEdits (take);
    take.findNote (take.notes()[1].id)->edits.pitchOffsetCents = -200.0;
    take.findNote (take.notes()[3].id)->edits.gainDb = -4.0;
    const auto range = dirtyOutputRange (take, before);
    REQUIRE (range.has_value());

    const auto incremental = renderIncremental (take, &first, range->first, range->second);
    CHECK (incremental.samples == renderTake (take).samples);
}

TEST_CASE ("RenderJob renders in the background", "[core][synthesis][incremental]")
{
    auto take = analyse();
    take.findNote (take.notes()[0].id)->edits.pitchOffsetCents = 300.0;
    const auto expected = renderTake (take);

    RenderJob job (take, nullptr, 0.0, 0.0);
    while (!job.isFinished())
    {
        std::this_thread::yield();
    }
    const auto result = job.takeResult();
    REQUIRE (result != nullptr);
    CHECK (result->samples == expected.samples);
    CHECK (job.renderedEdits().at (take.notes()[0].id).pitchOffsetCents == 300.0);
    CHECK (job.takeResult() == nullptr);
}
