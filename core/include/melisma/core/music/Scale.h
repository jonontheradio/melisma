#pragma once

#include "melisma/core/model/Take.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace melisma::music
{
/** Scale types. `custom` uses the mask given in Scale::customMask. */
enum class ScaleType : std::uint8_t
{
    chromatic,
    major,
    naturalMinor,
    harmonicMinor,
    melodicMinor,
    dorian,
    phrygian,
    lydian,
    mixolydian,
    locrian,
    majorPentatonic,
    minorPentatonic,
    blues,
    custom,
};

/** All scale types with display names, in menu order. */
const std::vector<std::pair<ScaleType, std::string>>& scaleTypes();

/** A key and scale, e.g. A minor. */
struct Scale
{
    int root = 0; // pitch class: 0 = C ... 11 = B
    ScaleType type = ScaleType::chromatic;
    std::uint16_t customMask = 0xFFF; // bit i = pitch class (root + i) is in the scale

    /** 12-bit mask relative to the root (bit 0 = root). */
    std::uint16_t mask() const;
    /** True if the pitch class of this (integer) MIDI note is in the scale. */
    bool contains (int midi) const;
    /** Display name, e.g. "A minor". */
    std::string name() const;

    bool operator== (const Scale&) const = default;
};

/** Reference tuning: A4 frequency. Notes are "in tune" when they sit on the
    equal-tempered grid around this reference. */
struct Tuning
{
    double referenceHz = 440.0;
    Scale scale;

    /** Offset of the tuning grid from A4 = 440 Hz, in semitones (A4 = 432 -> -0.32). */
    double gridOffsetSemitones() const;

    /** The in-tune pitch (fractional MIDI, relative to A4 = 440) nearest to
        `midi`, restricted to the scale. */
    double nearestTarget (double midi) const;
};

/** Estimates the key of a take from its notes (Krumhansl-Schmuckler
    profiles, notes weighted by duration). Returns a major or minor scale. */
Scale detectKey (const model::Take& take, double referenceHz = 440.0);

/** Name of a pitch class, e.g. 9 -> "A". */
std::string pitchClassName (int pitchClass);
} // namespace melisma::music
