#include "melisma/core/model/MidiExport.h"

#include "melisma/core/synthesis/TimeMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace melisma::model
{
namespace
{
/** RMS level of the source over a note, in dBFS (-120 for silence). */
double levelDb (const audio::MonoAudio& source, const Note& note)
{
    const auto first = static_cast<std::size_t> (std::max (0.0, note.startSeconds * source.sampleRate));
    const auto last = std::min (source.size(), static_cast<std::size_t> (note.endSeconds * source.sampleRate));
    if (last <= first)
    {
        return -120.0;
    }
    double sum = 0.0;
    for (std::size_t i = first; i < last; ++i)
    {
        sum += static_cast<double> (source.samples[i]) * static_cast<double> (source.samples[i]);
    }
    const double rms = std::sqrt (sum / static_cast<double> (last - first));
    return rms > 1.0e-6 ? 20.0 * std::log10 (rms) : -120.0;
}

void put32 (std::vector<std::uint8_t>& out, std::uint32_t v)
{
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        out.push_back (static_cast<std::uint8_t> ((v >> static_cast<unsigned> (shift)) & 0xFFU));
    }
}

void put16 (std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back (static_cast<std::uint8_t> ((v >> 8U) & 0xFFU));
    out.push_back (static_cast<std::uint8_t> (v & 0xFFU));
}

/** MIDI variable-length quantity. */
void putVarLen (std::vector<std::uint8_t>& out, std::uint32_t v)
{
    std::array<std::uint8_t, 5> bytes{};
    std::size_t n = 0;
    do
    {
        bytes.at (n++) = static_cast<std::uint8_t> (v & 0x7FU);
        v >>= 7U;
    } while (v != 0);
    while (n > 0)
    {
        --n;
        out.push_back (static_cast<std::uint8_t> (bytes.at (n) | (n > 0 ? 0x80U : 0x00U)));
    }
}
} // namespace

std::vector<MidiNote> takeToMidiNotes (const Take& take, const MidiExportSettings& settings)
{
    const auto map = synthesis::TimeMap::fromTake (take);
    const double beatsPerSecond = settings.bpm / 60.0;
    const double gridOffset = 12.0 * std::log2 (settings.referenceHz / 440.0);

    // Velocity is relative to the loudest note, so it does not depend on the recording level.
    std::vector<double> levels;
    double loudest = -120.0;
    for (const auto& note : take.notes())
    {
        const double db = levelDb (take.source(), note) + note.edits.gainDb;
        levels.push_back (db);
        if (!note.edits.muted)
        {
            loudest = std::max (loudest, db);
        }
    }

    std::vector<MidiNote> result;
    for (std::size_t i = 0; i < take.notes().size(); ++i)
    {
        const auto& note = take.notes()[i];
        if (note.edits.muted)
        {
            continue;
        }
        MidiNote m;
        m.pitch = std::clamp (static_cast<int> (std::lround (note.targetMidi() - gridOffset)), 0, 127);
        const double start = map.sourceToOutput (note.startSeconds);
        const double end = map.sourceToOutput (note.endSeconds);
        m.startBeats = settings.startOffsetBeats + start * beatsPerSecond;
        m.lengthBeats = std::max (1.0 / 64.0, (end - start) * beatsPerSecond);
        m.velocity = settings.velocityFromLevel
                         ? std::clamp (static_cast<int> (std::lround (112.0 + 2.5 * (levels[i] - loudest))), 20, 127)
                         : std::clamp (settings.fixedVelocity, 1, 127);
        result.push_back (m);
    }
    return result;
}

std::vector<std::uint8_t> writeMidiFile (const std::vector<MidiNote>& notes, const MidiExportSettings& settings)
{
    const int tpq = std::clamp (settings.ticksPerQuarter, 24, 0x7FFF);
    const auto toTicks = [tpq] (double beats)
    { return static_cast<std::uint32_t> (std::max (0L, std::lround (beats * static_cast<double> (tpq)))); };

    // Events: (tick, order, bytes). Note-offs sort before note-ons on the same tick.
    struct Event
    {
        std::uint32_t tick;
        int order;
        std::array<std::uint8_t, 3> data;
    };
    std::vector<Event> events;
    for (const auto& n : notes)
    {
        const auto pitch = static_cast<std::uint8_t> (std::clamp (n.pitch, 0, 127));
        const auto velocity = static_cast<std::uint8_t> (std::clamp (n.velocity, 1, 127));
        const auto on = toTicks (n.startBeats);
        const auto off = std::max (on + 1, toTicks (n.startBeats + n.lengthBeats));
        events.push_back ({on, 1, {0x90, pitch, velocity}});
        events.push_back ({off, 0, {0x80, pitch, 0x40}});
    }
    std::ranges::sort (events, [] (const Event& a, const Event& b)
                       { return std::tie (a.tick, a.order) < std::tie (b.tick, b.order); });

    std::vector<std::uint8_t> track;
    // Tempo.
    const auto microsPerQuarter =
        static_cast<std::uint32_t> (std::lround (60.0e6 / std::clamp (settings.bpm, 10.0, 999.0)));
    track.insert (track.end(), {0x00, 0xFF, 0x51, 0x03});
    track.push_back (static_cast<std::uint8_t> ((microsPerQuarter >> 16U) & 0xFFU));
    track.push_back (static_cast<std::uint8_t> ((microsPerQuarter >> 8U) & 0xFFU));
    track.push_back (static_cast<std::uint8_t> (microsPerQuarter & 0xFFU));
    // Time signature (denominator as a power of two).
    std::uint8_t denominatorPower = 0;
    for (int d = std::max (1, settings.denominator); d > 1; d /= 2)
    {
        ++denominatorPower;
    }
    track.insert (track.end(),
                  {0x00, 0xFF, 0x58, 0x04, static_cast<std::uint8_t> (std::clamp (settings.numerator, 1, 32)),
                   denominatorPower, 24, 8});

    std::uint32_t lastTick = 0;
    for (const auto& e : events)
    {
        putVarLen (track, e.tick - lastTick);
        track.insert (track.end(), e.data.begin(), e.data.end());
        lastTick = e.tick;
    }
    track.insert (track.end(), {0x00, 0xFF, 0x2F, 0x00}); // end of track

    std::vector<std::uint8_t> file{'M', 'T', 'h', 'd'};
    put32 (file, 6);
    put16 (file, 0); // format 0
    put16 (file, 1); // one track
    put16 (file, static_cast<std::uint32_t> (tpq));
    file.insert (file.end(), {'M', 'T', 'r', 'k'});
    put32 (file, static_cast<std::uint32_t> (track.size()));
    file.insert (file.end(), track.begin(), track.end());
    return file;
}

std::vector<std::uint8_t> exportMidi (const Take& take, const MidiExportSettings& settings)
{
    return writeMidiFile (takeToMidiNotes (take, settings), settings);
}
} // namespace melisma::model
