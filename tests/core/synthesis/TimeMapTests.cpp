#include <melisma/core/synthesis/TimeMap.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using melisma::model::Note;
using melisma::model::Take;
using melisma::synthesis::TimeMap;

namespace
{
Take takeWithNotes (double duration, const std::vector<std::pair<double, double>>& ranges)
{
    Take take ({std::vector<float> (static_cast<std::size_t> (duration * 44100.0)), 44100.0}, {});
    std::vector<Note> notes;
    for (const auto& [a, b] : ranges)
    {
        Note n;
        n.startSeconds = a;
        n.endSeconds = b;
        notes.push_back (n);
    }
    take.setNotes (notes);
    return take;
}
} // namespace

TEST_CASE ("Unedited notes give an identity map", "[core][synthesis][timemap]")
{
    const auto map = TimeMap::fromTake (takeWithNotes (3.0, {{0.5, 1.0}, {1.5, 2.0}}));
    for (const double t : {0.0, 0.7, 1.2, 1.9, 2.9})
    {
        CHECK (map.sourceToOutput (t) == Approx (t));
        CHECK (map.outputToSource (t) == Approx (t));
        CHECK (map.isIdentityAt (t));
    }
    CHECK (map.outputDuration() == Approx (3.0));
}

TEST_CASE ("Adjacent (legato) notes keep an identity map", "[core][synthesis][timemap]")
{
    const auto map = TimeMap::fromTake (takeWithNotes (2.0, {{0.2, 0.5}, {0.5, 0.9}, {0.9, 1.4}}));
    for (const double t : {0.1, 0.5, 0.7, 0.9, 1.2, 1.9})
    {
        CHECK (map.isIdentityAt (t));
    }
    CHECK (map.outputDuration() == Approx (2.0));
}

TEST_CASE ("Stretching a note shifts what follows", "[core][synthesis][timemap]")
{
    auto take = takeWithNotes (3.0, {{0.5, 1.0}, {1.5, 2.0}});
    take.findNote (take.notes()[0].id)->edits.timeStretch = 2.0;
    const auto map = TimeMap::fromTake (take);

    CHECK (map.sourceToOutput (0.75) == Approx (1.0)); // middle of the stretched note
    CHECK (map.sourceToOutput (1.0) == Approx (1.5));
    CHECK (map.sourceToOutput (1.5) == Approx (1.5).margin (1e-6)); // the gap shrinks to nothing
    CHECK (map.sourceToOutput (2.0) == Approx (2.0).margin (1e-6)); // note 2 keeps its length
    CHECK (map.outputDuration() == Approx (3.0).margin (1e-6));
    CHECK (map.outputToSource (map.sourceToOutput (0.9)) == Approx (0.9));
    CHECK_FALSE (map.isIdentityAt (0.8));
    CHECK (map.outputToSource (2.5) == Approx (2.5).margin (1e-6)); // after note 2: back in place
}

TEST_CASE ("A note dragged over its neighbour pushes it", "[core][synthesis][timemap]")
{
    auto take = takeWithNotes (3.0, {{0.5, 1.0}, {1.2, 1.6}});
    take.findNote (take.notes()[0].id)->edits.timeOffsetSeconds = 0.6; // would end at 1.6
    const auto map = TimeMap::fromTake (take);

    const auto& a = map.anchors();
    for (std::size_t i = 1; i < a.size(); ++i)
    {
        CHECK (a[i].source > a[i - 1].source);
        CHECK (a[i].output > a[i - 1].output);
    }
    // Note 1 now ends at 1.6, so note 2 (0.4 s long) is pushed to start right after it.
    CHECK (map.sourceToOutput (1.2) == Approx (1.6).margin (1e-6));
    CHECK (map.sourceToOutput (1.6) - map.sourceToOutput (1.2) == Approx (0.4));
}
