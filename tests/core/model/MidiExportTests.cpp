#include "TestSignals.h"

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/model/MidiExport.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace ts = melisma::testsignals;
using namespace melisma::model;

namespace
{
Take analyse (const ts::Signal& s)
{
    auto take = melisma::analysis::analyseTake ({s.samples, s.sampleRate});
    REQUIRE (take.has_value());
    return std::move (*take);
}

/** Parsed note-on / note-off events of a format-0 file. */
struct ParsedEvent
{
    std::uint32_t tick;
    std::uint8_t status;
    std::uint8_t pitch;
    std::uint8_t velocity;
};

struct ParsedFile
{
    int ticksPerQuarter = 0;
    std::uint32_t microsPerQuarter = 0;
    int numerator = 0;
    int denominatorPower = 0;
    std::vector<ParsedEvent> events;
    bool endOfTrack = false;
};

ParsedFile parse (const std::vector<std::uint8_t>& f)
{
    ParsedFile p;
    REQUIRE (f.size() > 22);
    REQUIRE (std::string (f.begin(), f.begin() + 4) == "MThd");
    p.ticksPerQuarter = (f[12] * 256) + f[13];
    REQUIRE (std::string (f.begin() + 14, f.begin() + 18) == "MTrk");
    const std::size_t length = (static_cast<std::size_t> (f[18]) << 24U) | (static_cast<std::size_t> (f[19]) << 16U)
                               | (static_cast<std::size_t> (f[20]) << 8U) | f[21];
    REQUIRE (f.size() == 22 + length);
    std::size_t i = 22;
    std::uint32_t tick = 0;
    while (i < f.size())
    {
        std::uint32_t delta = 0;
        std::uint8_t b = 0;
        do
        {
            b = f[i++];
            delta = (delta << 7U) | (b & 0x7FU);
        } while ((b & 0x80U) != 0);
        tick += delta;
        const std::uint8_t status = f[i++];
        if (status == 0xFF)
        {
            const std::uint8_t type = f[i++];
            const std::uint8_t len = f[i++];
            if (type == 0x51)
            {
                p.microsPerQuarter = (static_cast<std::uint32_t> (f[i]) << 16U)
                                     | (static_cast<std::uint32_t> (f[i + 1]) << 8U) | f[i + 2];
            }
            if (type == 0x58)
            {
                p.numerator = f[i];
                p.denominatorPower = f[i + 1];
            }
            if (type == 0x2F)
            {
                p.endOfTrack = true;
            }
            i += len;
            continue;
        }
        p.events.push_back ({tick, status, f[i], f[i + 1]});
        i += 2;
    }
    return p;
}
} // namespace

TEST_CASE ("MIDI notes follow the edited pitch and timing", "[midi]")
{
    auto take = analyse (ts::melody ({{60.0, 0.4}, {64.0, 0.4}, {67.0, 0.4}}));
    REQUIRE (take.notes().size() == 3);
    MidiExportSettings settings;
    settings.bpm = 120.0;

    auto notes = takeToMidiNotes (take, settings);
    REQUIRE (notes.size() == 3);
    CHECK (notes[0].pitch == 60);
    CHECK (notes[1].pitch == 64);
    CHECK (notes[2].pitch == 67);
    for (std::size_t i = 0; i < 3; ++i)
    {
        const auto& n = take.notes()[i];
        CHECK (notes[i].startBeats == Catch::Approx (n.startSeconds * 2.0).margin (1e-6));
        CHECK (notes[i].lengthBeats == Catch::Approx (n.durationSeconds() * 2.0).margin (1e-6));
    }

    // Pitch edit, mute and a time offset.
    auto edited = take.notes();
    edited[0].edits.pitchOffsetCents = 200.0;
    edited[1].edits.muted = true;
    edited[2].edits.timeOffsetSeconds = 0.25;
    take.restoreNotes (edited);
    settings.startOffsetBeats = 1.0;
    notes = takeToMidiNotes (take, settings);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].pitch == 62);
    CHECK (notes[0].startBeats == Catch::Approx (1.0 + take.notes()[0].startSeconds * 2.0).margin (1e-6));
    CHECK (notes[1].pitch == 67);
    CHECK (notes[1].startBeats == Catch::Approx (1.0 + (take.notes()[2].startSeconds + 0.25) * 2.0).margin (1e-6));
}

TEST_CASE ("MIDI velocity follows the note level", "[midi]")
{
    auto take = analyse (ts::melody ({{60.0, 0.4}, {62.0, 0.4}}));
    REQUIRE (take.notes().size() == 2);
    auto edited = take.notes();
    edited[1].edits.gainDb = -12.0;
    take.restoreNotes (edited);

    auto notes = takeToMidiNotes (take);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].velocity == 112);
    CHECK (notes[1].velocity < notes[0].velocity - 20);

    MidiExportSettings fixed;
    fixed.velocityFromLevel = false;
    fixed.fixedVelocity = 90;
    notes = takeToMidiNotes (take, fixed);
    CHECK (notes[0].velocity == 90);
    CHECK (notes[1].velocity == 90);
}

TEST_CASE ("MIDI file is a valid format-0 file", "[midi]")
{
    MidiExportSettings settings;
    settings.bpm = 100.0;
    settings.numerator = 3;
    settings.denominator = 4;
    settings.ticksPerQuarter = 480;
    const std::vector<MidiNote> notes{{60, 100, 0.0, 1.0}, {62, 80, 1.0, 0.5}, {64, 90, 200.0, 2.0}};
    const auto file = parse (writeMidiFile (notes, settings));

    CHECK (file.ticksPerQuarter == 480);
    CHECK (file.microsPerQuarter == 600000);
    CHECK (file.numerator == 3);
    CHECK (file.denominatorPower == 2);
    CHECK (file.endOfTrack);
    REQUIRE (file.events.size() == 6);
    // Legato: the first note-off comes before the second note-on on the same tick.
    CHECK (file.events[0].status == 0x90);
    CHECK (file.events[0].tick == 0);
    CHECK (file.events[1].status == 0x80);
    CHECK (file.events[1].tick == 480);
    CHECK (file.events[2].status == 0x90);
    CHECK (file.events[2].pitch == 62);
    CHECK (file.events[2].velocity == 80);
    CHECK (file.events[2].tick == 480);
    CHECK (file.events[4].tick == 96000); // a long delta (multi-byte length)
    CHECK (file.events[5].tick == 96960);
}
