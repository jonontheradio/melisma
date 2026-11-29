#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/editor/EditHistory.h>
#include <melisma/core/synthesis/Renderer.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using namespace melisma;
namespace ts = melisma::testsignals;

namespace
{
model::Take analyse (const ts::Signal& s)
{
    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    return std::move (*take);
}
} // namespace

TEST_CASE ("Split a note in two and join it back", "[core][model][split]")
{
    // A legato line the segmentation sees as two notes; join them, then split again.
    auto take = analyse (ts::legatoMelody ({{60.0, 0.5}, {62.0, 0.5}}));
    REQUIRE (take.notes().size() == 2);
    const auto firstId = take.notes()[0].id;
    take.findNote (firstId)->edits.gainDb = -3.0;

    REQUIRE (take.joinWithNext (firstId));
    REQUIRE (take.notes().size() == 1);
    const auto& joined = take.notes()[0];
    CHECK (joined.id == firstId);
    CHECK (joined.edits.gainDb == -3.0);
    CHECK (joined.detectedMidi > 60.0);
    CHECK (joined.detectedMidi < 62.0);
    CHECK (joined.targetMidi() == Approx (60.0).margin (0.05)); // the first part keeps sounding as before
    CHECK_FALSE (take.joinWithNext (firstId));                  // nothing after it

    const double boundary = 0.5;
    const auto secondId = take.splitNote (firstId, boundary);
    REQUIRE (secondId != 0);
    REQUIRE (take.notes().size() == 2);
    CHECK (take.notes()[0].endSeconds == Approx (boundary));
    CHECK (take.notes()[1].startSeconds == Approx (boundary));
    CHECK (take.notes()[0].detectedMidi == Approx (60.0).margin (0.1));
    CHECK (take.notes()[1].detectedMidi == Approx (62.0).margin (0.1));
    CHECK (take.notes()[1].edits.gainDb == -3.0);

    CHECK (take.splitNote (secondId, take.notes()[1].startSeconds + 0.01) == 0); // part too short
}

TEST_CASE ("Split and join are undoable", "[core][model][split]")
{
    auto take = analyse (ts::legatoMelody ({{60.0, 0.5}, {62.0, 0.5}}));
    const auto before = take.notes();
    editor::EditHistory history;

    editor::EditCommand join{"Join notes", {}, take.notes(), {}};
    REQUIRE (take.joinWithNext (take.notes()[0].id));
    join.notesAfter = take.notes();
    history.push (join);
    CHECK (take.notes().size() == 1);

    history.undo (take);
    CHECK (take.notes() == before);
    history.redo (take);
    CHECK (take.notes().size() == 1);
}

TEST_CASE ("Transition time sets how fast the pitch glides between notes", "[core][synthesis][transition]")
{
    // Two adjacent notes at the same pitch; the second is moved up 300 cents.
    const auto s = ts::legatoMelody ({{60.0, 0.6}, {60.0, 0.6}}, 0.0);
    const auto glideTime = [&s] (double transition)
    {
        auto take = analyse (s);
        // The same pitch twice is one note: split it in the middle.
        REQUIRE (take.notes().size() == 1);
        const auto second = take.splitNote (take.notes()[0].id, 0.6);
        REQUIRE (second != 0);
        take.findNote (second)->edits.pitchOffsetCents = 300.0;
        take.findNote (second)->edits.transitionSeconds = transition;
        const auto out = synthesis::renderTake (take);

        // Time spent between 10% and 90% of the way to the new pitch.
        const auto track = analysis::detectPitchYin (out);
        double t10 = -1.0;
        double t90 = -1.0;
        for (const auto& f : track.frames)
        {
            if (!f.hasPitch() || f.timeSeconds < 0.3 || f.timeSeconds > 0.9)
            {
                continue;
            }
            const double cents = 100.0 * (pitch::hzToMidi (f.f0Hz) - 60.0);
            if (t10 < 0.0 && cents > 30.0)
            {
                t10 = f.timeSeconds;
            }
            if (t90 < 0.0 && cents > 270.0)
            {
                t90 = f.timeSeconds;
            }
        }
        return t90 - t10;
    };

    const double quick = glideTime (0.02);
    const double slow = glideTime (0.25);
    INFO ("glide 10-90%: " << quick << " s with 20 ms, " << slow << " s with 250 ms");
    CHECK (quick < 0.05);
    CHECK (slow > 0.12);
    CHECK (slow < 0.25);
}
