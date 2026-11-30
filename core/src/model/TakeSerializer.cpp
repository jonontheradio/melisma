#include "melisma/core/model/TakeSerializer.h"

#include <array>
#include <bit>
#include <cstring>
#include <utility>

namespace melisma::model
{
namespace
{
constexpr std::array<std::uint8_t, 4> magic{'M', 'L', 'S', 'A'};
constexpr std::uint32_t formatVersion = 1;
constexpr std::uint32_t maxCount = 50'000'000; // sanity limit when reading

static_assert (std::endian::native == std::endian::little, "the format is little-endian");

class Writer
{
public:
    template <typename T>
    void put (T value)
    {
        const auto* p =
            reinterpret_cast<const std::uint8_t*> (&value); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
        bytes.insert (bytes.end(), p, p + sizeof (T));      // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    }
    std::vector<std::uint8_t> bytes;
};

class Reader
{
public:
    explicit Reader (std::span<const std::uint8_t> d)
        : data (d)
    {
    }

    template <typename T>
    bool get (T& value)
    {
        if (pos + sizeof (T) > data.size())
        {
            return false;
        }
        std::memcpy (&value, data.data() + pos, sizeof (T)); // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
        pos += sizeof (T);
        return true;
    }

    bool atEnd() const { return pos == data.size(); }

private:
    std::span<const std::uint8_t> data;
    std::size_t pos = 0;
};

void putEdits (Writer& w, const NoteEdits& e)
{
    w.put (e.pitchOffsetCents);
    w.put (e.driftAmount);
    w.put (e.vibratoAmount);
    w.put (e.formantShiftSemitones);
    w.put (e.gainDb);
    w.put (e.timeOffsetSeconds);
    w.put (e.timeStretch);
    w.put (e.transitionSeconds);
    w.put (static_cast<std::uint8_t> (e.muted ? 1 : 0));
}

bool getEdits (Reader& r, NoteEdits& e)
{
    std::uint8_t muted = 0;
    const bool ok = r.get (e.pitchOffsetCents) && r.get (e.driftAmount) && r.get (e.vibratoAmount)
                    && r.get (e.formantShiftSemitones) && r.get (e.gainDb) && r.get (e.timeOffsetSeconds)
                    && r.get (e.timeStretch) && r.get (e.transitionSeconds) && r.get (muted);
    e.muted = muted != 0;
    return ok && muted <= 1;
}
} // namespace

std::vector<std::uint8_t> serializeAnalysis (const Take& take)
{
    Writer w;
    for (const auto b : magic)
    {
        w.put (b);
    }
    w.put (formatVersion);

    const auto& track = take.pitch();
    w.put (track.hopSeconds);
    w.put (static_cast<std::uint32_t> (track.size()));
    for (const auto& f : track.frames)
    {
        w.put (f.timeSeconds);
        w.put (f.f0Hz);
        w.put (f.confidence);
        w.put (f.rms);
    }

    const auto& marks = take.pitchMarks().positions;
    w.put (static_cast<std::uint32_t> (marks.size()));
    for (const auto m : marks)
    {
        w.put (static_cast<std::uint64_t> (m));
    }

    w.put (static_cast<std::uint32_t> (take.notes().size()));
    for (const auto& n : take.notes())
    {
        w.put (n.id);
        w.put (n.startSeconds);
        w.put (n.endSeconds);
        w.put (n.detectedMidi);
        putEdits (w, n.edits);
    }
    return std::move (w.bytes);
}

std::optional<Take> deserializeAnalysis (std::span<const std::uint8_t> data, audio::MonoAudio source)
{
    Reader r (data);
    for (const auto expected : magic)
    {
        std::uint8_t b = 0;
        if (!r.get (b) || b != expected)
        {
            return std::nullopt;
        }
    }
    std::uint32_t version = 0;
    if (!r.get (version) || version != formatVersion)
    {
        return std::nullopt;
    }

    analysis::PitchTrack track;
    std::uint32_t count = 0;
    if (!r.get (track.hopSeconds) || !r.get (count) || count > maxCount || track.hopSeconds <= 0.0)
    {
        return std::nullopt;
    }
    track.frames.resize (count);
    for (auto& f : track.frames)
    {
        if (!(r.get (f.timeSeconds) && r.get (f.f0Hz) && r.get (f.confidence) && r.get (f.rms)))
        {
            return std::nullopt;
        }
    }

    analysis::PitchMarks marks;
    if (!r.get (count) || count > maxCount)
    {
        return std::nullopt;
    }
    marks.positions.resize (count);
    for (auto& m : marks.positions)
    {
        std::uint64_t v = 0;
        if (!r.get (v) || v >= source.size())
        {
            return std::nullopt;
        }
        m = static_cast<std::size_t> (v);
    }

    std::vector<Note> notes;
    if (!r.get (count) || count > maxCount)
    {
        return std::nullopt;
    }
    notes.resize (count);
    for (auto& n : notes)
    {
        if (!(r.get (n.id) && r.get (n.startSeconds) && r.get (n.endSeconds) && r.get (n.detectedMidi)
              && getEdits (r, n.edits))
            || n.endSeconds < n.startSeconds)
        {
            return std::nullopt;
        }
    }
    if (!r.atEnd())
    {
        return std::nullopt;
    }

    Take take (std::move (source), std::move (track));
    take.setPitchMarks (std::move (marks));
    take.restoreNotes (std::move (notes));
    return take;
}
} // namespace melisma::model
