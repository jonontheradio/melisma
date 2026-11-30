// Harder material for the analysis pipeline (issue #67): fast melismas, slow
// slides, whisper and unstable voices. Synthetic, but built to mimic what
// breaks naive segmenters.
#include "TestSignals.h"

#include <melisma/core/Pitch.h>
#include <melisma/core/analysis/Analysis.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

using namespace melisma;
namespace ts = melisma::testsignals;

namespace
{
std::vector<model::Note> notesOf (const ts::Signal& s)
{
    auto take = analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    return take->notes();
}

ts::Signal padded (const ts::Signal& inner)
{
    auto s = ts::silence (0.15);
    s.append (inner);
    s.append (ts::silence (0.15));
    return s;
}

std::string describe (const std::vector<model::Note>& notes)
{
    std::string out;
    for (const auto& n : notes)
    {
        out += pitch::noteName (n.detectedMidi) + "(" + std::to_string (static_cast<int> (1000.0 * n.durationSeconds()))
               + "ms) ";
    }
    return out;
}
} // namespace

TEST_CASE ("A fast melisma is split into its notes", "[core][analysis][hard]")
{
    // Eight 110 ms notes in a legato run (a typical vocal run), with light vibrato.
    const std::vector<ts::Note> run = {{62.0, 0.11}, {64.0, 0.11}, {65.0, 0.11}, {67.0, 0.11},
                                       {65.0, 0.11}, {64.0, 0.11}, {62.0, 0.11}, {60.0, 0.3}};
    ts::VowelSettings voice;
    voice.jitterCents = 8.0;
    const auto notes = notesOf (padded (ts::legatoMelody (run, 0.02, voice)));
    INFO (describe (notes));
    CHECK (notes.size() >= run.size() - 1);
    CHECK (notes.size() <= run.size() + 1);
    // Each sung pitch appears as a detected note.
    for (const auto& sung : run)
    {
        bool found = false;
        for (const auto& n : notes)
        {
            found = found || std::abs (n.detectedMidi - sung.midi) < 0.3;
        }
        CHECK (found);
    }
}

TEST_CASE ("A slow slide between two held notes stays two notes", "[core][analysis][hard]")
{
    // C4 held, 300 ms glide, E4 held: the slide must not shatter into fragments.
    const auto notes = notesOf (padded (ts::legatoMelody ({{60.0, 0.6}, {64.0, 0.6}}, 0.3)));
    INFO (describe (notes));
    CHECK (notes.size() >= 2);
    CHECK (notes.size() <= 3);
    CHECK (std::abs (notes.front().detectedMidi - 60.0) < 0.3);
    CHECK (std::abs (notes.back().detectedMidi - 64.0) < 0.3);
}

TEST_CASE ("Whisper (no pitch) gives no notes", "[core][analysis][hard]")
{
    // Formant-filtered noise: speech-like spectrum, no periodicity.
    auto whisper = ts::noise (1.0, 44100.0, 0.25f, 77);
    // Simple formant colouring: a resonator around 700 Hz.
    double y1 = 0.0;
    double y2 = 0.0;
    const double r = 0.995;
    const double theta = 2.0 * std::numbers::pi * 700.0 / 44100.0;
    for (auto& x : whisper.samples)
    {
        const double y = (1.0 - r) * x + 2.0 * r * std::cos (theta) * y1 - r * r * y2;
        y2 = y1;
        y1 = y;
        x = static_cast<float> (y * 8.0);
    }
    CHECK (notesOf (padded (whisper)).empty());
}

TEST_CASE ("An unsteady voice still gives one note per sung note", "[core][analysis][hard]")
{
    // Heavy jitter (+-35 c random wander) and a wide slow vibrato, three notes with gaps.
    ts::VowelSettings voice;
    voice.jitterCents = 35.0;
    voice.vibratoRateHz = 4.5;
    voice.vibratoDepthCents = 70.0;
    ts::Signal s = ts::silence (0.1);
    for (const double midi : {55.0, 59.0, 62.0})
    {
        voice.f0Hz = pitch::midiToHz (midi);
        auto note = ts::vowel (voice, 0.8);
        ts::applyFades (note, 0.02);
        s.append (note);
        s.append (ts::silence (0.12));
    }
    const auto notes = notesOf (s);
    INFO (describe (notes));
    CHECK (notes.size() == 3);
}
