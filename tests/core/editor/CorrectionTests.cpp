#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/editor/Correction.h>
#include <melisma/core/editor/Snapping.h>
#include <melisma/core/synthesis/Renderer.h>
#include <melisma/core/synthesis/TimeMap.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using Catch::Approx;
using namespace melisma;
namespace ts = melisma::testsignals;

namespace
{
model::Take detunedTake()
{
    model::Take take;
    std::vector<model::Note> notes;
    const std::vector<double> pitches{60.3, 61.6, 64.45, 66.8};
    for (std::size_t i = 0; i < pitches.size(); ++i)
    {
        model::Note n;
        n.startSeconds = static_cast<double> (i);
        n.endSeconds = static_cast<double> (i) + 0.5;
        n.detectedMidi = pitches[i];
        notes.push_back (n);
    }
    take.setNotes (notes);
    return take;
}

std::vector<model::NoteId> allIds (const model::Take& take)
{
    std::vector<model::NoteId> ids;
    for (const auto& n : take.notes())
    {
        ids.push_back (n.id);
    }
    return ids;
}
} // namespace

TEST_CASE ("Scale snapping when dragging", "[core][editor][snap]")
{
    using editor::PitchSnap;
    music::Tuning cMajor;
    cMajor.scale = {0, music::ScaleType::major};
    CHECK (editor::snappedPitchOffsetCents (60.0, 60.9, PitchSnap::scale, cMajor) == Approx (0.0));   // nearer C than D
    CHECK (editor::snappedPitchOffsetCents (60.0, 61.7, PitchSnap::scale, cMajor) == Approx (200.0)); // -> D
    CHECK (editor::snappedPitchOffsetCents (60.0, 61.2, PitchSnap::semitone, cMajor)
           == Approx (100.0)); // chromatic grid

    music::Tuning a432;
    a432.referenceHz = 432.0;
    CHECK (editor::snappedPitchOffsetCents (69.0, 69.0, PitchSnap::semitone, a432) == Approx (-31.77).margin (0.01));
}

TEST_CASE ("Correction macro moves notes towards the scale", "[core][editor][correction]")
{
    auto take = detunedTake();
    editor::CorrectionSettings full;
    full.pitchCentre = 1.0;
    const auto command = editor::applyCorrection (take, allIds (take), full);
    CHECK (command.changes.size() == 4);
    for (const auto& n : take.notes())
    {
        CHECK (n.targetMidi() == Approx (std::round (n.detectedMidi)));
    }

    editor::CorrectionSettings half;
    half.pitchCentre = 0.5;
    editor::applyCorrection (take, allIds (take), half);
    editor::applyCorrection (take, allIds (take), half); // absolute, not cumulative
    CHECK (take.notes()[0].targetMidi() == Approx (60.15));
    CHECK (take.notes()[1].targetMidi() == Approx (61.8));

    editor::CorrectionSettings inScale;
    inScale.pitchCentre = 1.0;
    inScale.tuning.scale = {0, music::ScaleType::major};
    editor::applyCorrection (take, allIds (take), inScale);
    CHECK (take.notes()[1].targetMidi() == Approx (62.0)); // 61.6 -> D, not C#
    CHECK (take.notes()[3].targetMidi() == Approx (67.0)); // 66.8 -> G, not F#
}

TEST_CASE ("Correction can be undone in one step", "[core][editor][correction]")
{
    auto take = detunedTake();
    editor::EditHistory history;
    editor::CorrectionSettings s;
    s.pitchCentre = 1.0;
    s.drift = 1.0;
    history.push (editor::applyCorrection (take, allIds (take), s));
    CHECK_FALSE (take.isUnedited());
    history.undo (take);
    CHECK (take.isUnedited());
}

TEST_CASE ("Drift correction flattens slow drift but keeps vibrato", "[core][editor][correction][synthesis]")
{
    // A note that slides 60 cents up over 1.2 s, with a 5.5 Hz vibrato of +-35 cents.
    const double base = pitch::midiToHz (60.0);
    ts::VowelSettings voice;
    voice.vibratoRateHz = 5.5;
    voice.vibratoDepthCents = 35.0;
    auto s = ts::silence (0.15);
    auto note = ts::vowelWithPitchCurve (
        voice, [base] (double t) { return base * pitch::centsToRatio (-30.0 + 50.0 * t); }, 1.2);
    ts::applyFades (note, 0.02);
    s.append (note);
    s.append (ts::silence (0.15));

    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    REQUIRE (take->notes().size() == 1);

    editor::CorrectionSettings settings;
    settings.drift = 1.0;
    editor::applyCorrection (*take, allIds (*take), settings);
    const auto out = synthesis::renderTake (*take);

    // Measure the slow trend (0.3 s averages) and the vibrato depth in the output.
    const auto measure = [] (const audio::MonoAudio& a)
    {
        const auto track = analysis::detectPitchYin (a);
        const auto meanMidi = [&track] (double from, double to)
        {
            double sum = 0.0;
            int n = 0;
            for (const auto& f : track.frames)
            {
                if (f.timeSeconds >= from && f.timeSeconds < to && f.hasPitch())
                {
                    sum += pitch::hzToMidi (f.f0Hz);
                    ++n;
                }
            }
            return n > 0 ? sum / n : 0.0;
        };
        double peak = 0.0;
        const double centre = meanMidi (0.55, 0.95);
        for (const auto& f : track.frames)
        {
            if (f.timeSeconds >= 0.55 && f.timeSeconds < 0.95 && f.hasPitch())
            {
                peak = std::max (peak, std::abs (pitch::hzToMidi (f.f0Hz) - centre));
            }
        }
        return std::pair{100.0 * (meanMidi (1.0, 1.25) - meanMidi (0.25, 0.5)), 100.0 * peak};
    };

    const auto [driftBefore, vibratoBefore] = measure ({s.samples, s.sampleRate});
    const auto [driftAfter, vibratoAfter] = measure (out);
    INFO ("drift " << driftBefore << " -> " << driftAfter << " cents, vibrato " << vibratoBefore << " -> "
                   << vibratoAfter);
    CHECK (driftBefore > 30.0);
    CHECK (std::abs (driftAfter) < 0.3 * driftBefore);
    CHECK (vibratoAfter > 0.7 * vibratoBefore);
}

TEST_CASE ("Grid lines follow the host tempo and position", "[core][editor][quantize]")
{
    editor::QuantizeSettings s;
    s.bpm = 120.0;        // a quarter = 0.5 s
    s.gridQuarters = 0.5; // eighths = 0.25 s
    s.ppqAtTakeStart = 0.0;
    CHECK (editor::nearestGridSeconds (0.11, s) == Approx (0.0));
    CHECK (editor::nearestGridSeconds (0.14, s) == Approx (0.25));
    CHECK (editor::nearestGridSeconds (1.01, s) == Approx (1.0));

    // The take starts off the grid: grid lines are shifted relative to it.
    s.ppqAtTakeStart = 8.2;
    CHECK (editor::nearestGridSeconds (0.0, s) == Approx (-0.1));
    CHECK (editor::nearestGridSeconds (0.1, s) == Approx (0.15));
}

TEST_CASE ("Quantize moves note starts to the grid, absolute and undoable", "[core][editor][quantize]")
{
    model::Take take;
    std::vector<model::Note> notes;
    for (const double start : {0.07, 1.13, 2.41})
    {
        model::Note n;
        n.startSeconds = start;
        n.endSeconds = start + 0.4;
        n.detectedMidi = 60.0;
        notes.push_back (n);
    }
    take.setNotes (notes);
    const auto ids = allIds (take);

    editor::QuantizeSettings s;
    s.bpm = 100.0; // sixteenths = 0.15 s
    s.gridQuarters = 0.25;
    editor::EditHistory history;
    history.push (editor::quantizeTiming (take, ids, s));
    CHECK (take.notes()[0].editedStartSeconds() == Approx (0.0).margin (1e-9));
    CHECK (take.notes()[1].editedStartSeconds() == Approx (1.2).margin (1e-9));
    CHECK (take.notes()[2].editedStartSeconds() == Approx (2.4).margin (1e-9));
    for (const auto& n : take.notes())
    {
        CHECK (n.edits.timeStretch == Approx (1.0)); // length kept
    }

    // Undo goes back to the sung timing.
    REQUIRE (history.undo (take));
    for (const auto& n : take.notes())
    {
        CHECK (n.edits.timeOffsetSeconds == Approx (0.0));
    }

    // 50 % lands half-way, also when applied twice.
    s.amount = 0.5;
    editor::quantizeTiming (take, ids, s);
    editor::quantizeTiming (take, ids, s);
    CHECK (take.notes()[1].editedStartSeconds() == Approx ((1.13 + 1.2) / 2.0).margin (1e-9));
}

TEST_CASE ("Quantizing a legato phrase never delays the notes after it", "[core][editor][quantize]")
{
    // Joined notes of uneven length (as in real singing: a scoop, long notes, ornaments), then a rest.
    model::Take take ({std::vector<float> (std::size_t{44100} * 9, 0.0f), 44100.0}, {});
    std::vector<model::Note> notes;
    double at = 0.31;
    for (int phrase = 0; phrase < 4; ++phrase)
    {
        for (const double length : {0.05, 0.33, 0.07, 0.26, 0.41, 0.06, 0.05, 0.38})
        {
            model::Note n;
            n.startSeconds = at;
            n.endSeconds = at + length;
            n.detectedMidi = 60.0;
            notes.push_back (n);
            at += length;
        }
        at += 0.43;
    }
    take.setNotes (notes);

    for (const double grid : {1.0, 0.5, 0.25, 0.125})
    {
        for (const double amount : {1.0, 0.5})
        {
            INFO ("grid " << grid << " amount " << amount);
            auto edited = take;
            editor::QuantizeSettings s;
            s.bpm = 116.0;
            s.gridQuarters = grid;
            s.amount = amount;
            editor::quantizeTiming (edited, allIds (edited), s);
            const auto map = synthesis::TimeMap::fromTake (edited);
            const double halfGrid = 0.5 * grid * 60.0 / s.bpm;
            int onGrid = 0;
            for (const auto& n : edited.notes())
            {
                const double heard = map.sourceToOutput (n.startSeconds);
                CHECK (std::abs (heard - n.editedStartSeconds()) < 1.0e-6); // nothing is pushed
                CHECK (std::abs (heard - n.startSeconds) <= halfGrid + 1.0e-6);
                onGrid += std::abs (heard - editor::nearestGridSeconds (n.startSeconds, s)) < 1.0e-6 ? 1 : 0;
            }
            if (amount > 0.99)
            {
                CHECK (onGrid >= 4); // at least the main note of each phrase
            }
            for (std::size_t i = 1; i < edited.notes().size(); ++i)
            {
                const auto& a = edited.notes()[i - 1];
                const auto& b = edited.notes()[i];
                if (b.startSeconds - a.endSeconds < 0.01)
                {
                    CHECK (std::abs (b.editedStartSeconds() - a.editedEndSeconds()) < 1.0e-6); // still joined
                }
            }
        }
    }
}

TEST_CASE ("Quantizing some notes leaves the others in place", "[core][editor][quantize]")
{
    model::Take take ({std::vector<float> (std::size_t{44100} * 3, 0.0f), 44100.0}, {});
    std::vector<model::Note> notes;
    for (const double start : {0.1, 0.56, 1.13, 1.61})
    {
        model::Note n;
        n.startSeconds = start;
        n.endSeconds = start + 0.4;
        n.detectedMidi = 60.0;
        notes.push_back (n);
    }
    take.setNotes (notes);
    const auto original = take.notes();
    editor::QuantizeSettings s;
    s.bpm = 120.0;
    s.gridQuarters = 1.0;
    editor::quantizeTiming (take, {original[1].id}, s);
    CHECK (take.notes()[1].editedStartSeconds() == Approx (0.5).margin (1.0e-9));
    for (const auto i : {std::size_t{0}, std::size_t{2}, std::size_t{3}})
    {
        CHECK (take.notes()[i] == original[i]);
        CHECK (synthesis::TimeMap::fromTake (take).sourceToOutput (original[i].startSeconds)
               == Approx (original[i].startSeconds).margin (1.0e-6));
    }
}
