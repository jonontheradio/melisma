#include "melisma/core/model/Take.h"

#include "melisma/core/analysis/NoteSegmentation.h"

#include <algorithm>
#include <utility>

namespace melisma::model
{
bool NoteEdits::isNeutral() const
{
    return *this == NoteEdits{};
}

Take::Take (audio::MonoAudio source, analysis::PitchTrack pitch)
    : sourceAudio (std::move (source))
    , pitchTrack (std::move (pitch))
{
}

void Take::setNotes (std::vector<Note> newNotes)
{
    noteList = std::move (newNotes);
    for (auto& note : noteList)
    {
        note.id = nextId++;
    }
    sortNotes();
}

NoteId Take::addNote (Note note)
{
    note.id = nextId++;
    const NoteId id = note.id;
    noteList.push_back (note);
    sortNotes();
    return id;
}

bool Take::removeNote (NoteId id)
{
    return std::erase_if (noteList, [id] (const Note& n) { return n.id == id; }) > 0;
}

const Note* Take::findNote (NoteId id) const
{
    const auto it = std::ranges::find (noteList, id, &Note::id);
    return it != noteList.end() ? &*it : nullptr;
}

Note* Take::findNote (NoteId id)
{
    const auto it = std::ranges::find (noteList, id, &Note::id);
    return it != noteList.end() ? &*it : nullptr;
}

const Note* Take::noteAt (double seconds) const
{
    // Last note starting at or before `seconds` (notes are sorted and don't overlap).
    const auto it = std::ranges::upper_bound (noteList, seconds, {}, &Note::startSeconds);
    if (it == noteList.begin())
    {
        return nullptr;
    }
    const auto& candidate = *std::prev (it);
    return candidate.contains (seconds) ? &candidate : nullptr;
}

std::vector<const Note*> Take::notesInRange (double startSeconds, double endSeconds) const
{
    std::vector<const Note*> result;
    for (const auto& note : noteList)
    {
        if (note.endSeconds > startSeconds && note.startSeconds < endSeconds)
        {
            result.push_back (&note);
        }
    }
    return result;
}

void Take::restoreNotes (std::vector<Note> notes)
{
    noteList = std::move (notes);
    for (const auto& n : noteList)
    {
        nextId = std::max (nextId, n.id + 1);
    }
    sortNotes();
}

NoteId Take::splitNote (NoteId id, double atSeconds, double minPartSeconds)
{
    auto* note = findNote (id);
    if (note == nullptr || atSeconds - note->startSeconds < minPartSeconds
        || note->endSeconds - atSeconds < minPartSeconds)
    {
        return 0;
    }

    Note second = *note;
    second.id = nextId++;
    second.startSeconds = atSeconds;
    second.edits.timeOffsetSeconds =
        note->edits.timeOffsetSeconds + (atSeconds - note->startSeconds) * (note->edits.timeStretch - 1.0);
    note->endSeconds = atSeconds;

    for (auto* part : {note, &second})
    {
        if (const double midi = analysis::noteCentreMidi (pitchTrack, part->startSeconds, part->endSeconds); midi > 0.0)
        {
            // Keep the part's sounding pitch where it was: move the offset with the new centre.
            part->edits.pitchOffsetCents += 100.0 * (part->detectedMidi - midi);
            part->detectedMidi = midi;
        }
    }
    const NoteId secondId = second.id;
    noteList.push_back (second);
    sortNotes();
    return secondId;
}

bool Take::joinWithNext (NoteId id, double maxGapSeconds)
{
    const auto it = std::ranges::find (noteList, id, &Note::id);
    if (it == noteList.end() || std::next (it) == noteList.end())
    {
        return false;
    }
    auto& first = *it;
    const auto& second = *std::next (it);
    if (second.startSeconds - first.endSeconds > maxGapSeconds)
    {
        return false;
    }

    const double targetBefore = first.targetMidi();
    first.endSeconds = second.endSeconds;
    if (const double midi = analysis::noteCentreMidi (pitchTrack, first.startSeconds, first.endSeconds); midi > 0.0)
    {
        first.detectedMidi = midi;
        first.edits.pitchOffsetCents = 100.0 * (targetBefore - midi);
    }
    noteList.erase (std::next (it));
    return true;
}

bool Take::isUnedited() const
{
    return std::ranges::all_of (noteList, [] (const Note& n) { return n.edits.isNeutral(); });
}

void Take::sortNotes()
{
    std::ranges::stable_sort (noteList, {}, &Note::startSeconds);
}
} // namespace melisma::model
