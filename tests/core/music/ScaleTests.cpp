#include <melisma/core/music/Scale.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using namespace melisma::music;

TEST_CASE ("Scale membership", "[core][music][scale]")
{
    const Scale aMinor{9, ScaleType::naturalMinor};
    for (const int midi : {57, 59, 60, 62, 64, 65, 67, 69})
    {
        CHECK (aMinor.contains (midi));
    }
    for (const int midi : {58, 61, 63, 66, 68})
    {
        CHECK_FALSE (aMinor.contains (midi));
    }
    CHECK (aMinor.name() == "A minor");
    CHECK (Scale{}.contains (61));
    CHECK (Scale{0, ScaleType::custom, 0b000010010001}.contains (64)); // C E G
    CHECK_FALSE (Scale{0, ScaleType::custom, 0b000010010001}.contains (62));
}

TEST_CASE ("Nearest in-tune target respects scale and reference", "[core][music][scale]")
{
    Tuning t;
    CHECK (t.nearestTarget (60.3) == Approx (60.0));
    CHECK (t.nearestTarget (60.6) == Approx (61.0));

    t.scale = Scale{0, ScaleType::major}; // C major: no C#
    CHECK (t.nearestTarget (60.6) == Approx (60.0));
    CHECK (t.nearestTarget (60.8) == Approx (60.0)); // C# not allowed, C (0.8) beats D (1.2)
    CHECK (t.nearestTarget (61.6) == Approx (62.0));

    t.referenceHz = 432.0; // grid 31.8 cents lower
    t.scale = {};
    CHECK (t.gridOffsetSemitones() == Approx (-0.3176).epsilon (1e-3));
    CHECK (t.nearestTarget (69.0) == Approx (69.0 - 0.3176).epsilon (1e-4));
}

TEST_CASE ("Key detection from a melody", "[core][music][key]")
{
    using melisma::model::Note;
    const auto takeOf = [] (const std::vector<int>& pitches)
    {
        melisma::model::Take take;
        std::vector<Note> notes;
        double t = 0.0;
        for (const int p : pitches)
        {
            Note n;
            n.startSeconds = t;
            n.endSeconds = t + 0.4;
            n.detectedMidi = p + 0.1; // slightly sharp: still the same notes
            notes.push_back (n);
            t += 0.5;
        }
        take.setNotes (notes);
        return take;
    };

    const auto gMajor = detectKey (takeOf ({67, 71, 74, 72, 71, 69, 67, 66, 67, 74, 79, 67}));
    CHECK (gMajor == Scale{7, ScaleType::major});

    const auto dMinor = detectKey (takeOf ({62, 65, 69, 67, 65, 64, 62, 61, 62, 69, 65, 62}));
    CHECK (dMinor == Scale{2, ScaleType::naturalMinor});
}
