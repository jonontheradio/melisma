#pragma once

#include "melisma/core/model/Take.h"

#include <cstdint>
#include <vector>

namespace melisma::model
{
/** How the take's notes are written to a MIDI file. */
struct MidiExportSettings
{
    double bpm = 120.0;            // tempo written in the file (the host's tempo when known)
    int numerator = 4;             // time signature
    int denominator = 4;           //
    double startOffsetBeats = 0.0; // quarter notes from the file's start (a bar line) to the take's start
    double referenceHz = 440.0;    // notes are rounded on the grid of this A4
    int ticksPerQuarter = 480;
    bool velocityFromLevel = true; // louder notes get higher velocities; otherwise all use fixedVelocity
    int fixedVelocity = 100;
};

/** One exported note, in beats from the start of the file. */
struct MidiNote
{
    int pitch = 60;
    int velocity = 100;
    double startBeats = 0.0;
    double lengthBeats = 0.0;
};

/** The take's notes as MIDI notes: edited pitch (rounded to the nearest
    semitone of the reference), edited timing, velocity from the note's level
    and gain. Muted notes are left out. */
std::vector<MidiNote> takeToMidiNotes (const Take& take, const MidiExportSettings& settings = {});

/** A standard MIDI file (format 0, one track) with the tempo, the time
    signature and the notes. */
std::vector<std::uint8_t> writeMidiFile (const std::vector<MidiNote>& notes, const MidiExportSettings& settings = {});

/** takeToMidiNotes + writeMidiFile. */
std::vector<std::uint8_t> exportMidi (const Take& take, const MidiExportSettings& settings = {});
} // namespace melisma::model
