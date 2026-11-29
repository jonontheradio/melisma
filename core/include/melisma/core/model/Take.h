#pragma once

#include "melisma/core/analysis/PitchMarks.h"
#include "melisma/core/analysis/PitchTrack.h"
#include "melisma/core/audio/MonoAudio.h"
#include "melisma/core/model/Note.h"

#include <utility>
#include <vector>

namespace melisma::model
{
/** One analysed recording: the source audio (never modified), its pitch
    analysis and the list of notes with their edits. */
class Take
{
public:
    Take() = default;
    Take (audio::MonoAudio source, analysis::PitchTrack pitch);

    const audio::MonoAudio& source() const { return sourceAudio; }
    const analysis::PitchTrack& pitch() const { return pitchTrack; }

    /** Glottal-cycle marks used by resynthesis. */
    const analysis::PitchMarks& pitchMarks() const { return marks; }
    void setPitchMarks (analysis::PitchMarks newMarks) { marks = std::move (newMarks); }

    /** Notes sorted by start time. */
    const std::vector<Note>& notes() const { return noteList; }

    /** Replaces all notes (e.g. after segmentation). Assigns fresh ids and sorts. */
    void setNotes (std::vector<Note> newNotes);

    /** Adds a note, assigns it a fresh id and returns that id. */
    NoteId addNote (Note note);

    /** Removes a note. Returns false if no note had this id. */
    bool removeNote (NoteId id);

    const Note* findNote (NoteId id) const;
    Note* findNote (NoteId id);

    /** Note under a time in the source (nullptr if none). */
    const Note* noteAt (double seconds) const;

    /** Notes overlapping [startSeconds, endSeconds). */
    std::vector<const Note*> notesInRange (double startSeconds, double endSeconds) const;

    /** Replaces all notes keeping their ids (undo of split/join). */
    void restoreNotes (std::vector<Note> notes);

    /** Splits a note at a source time. Both parts keep the edits; the first
        keeps the id. Each part must last at least minPartSeconds. Returns the
        id of the second part, or 0 if the split is not possible. */
    NoteId splitNote (NoteId id, double atSeconds, double minPartSeconds = 0.03);

    /** Joins a note with the next one (no note in between, gap <= maxGapSeconds).
        The result keeps the first note's id and edits. Returns false if not possible. */
    bool joinWithNext (NoteId id, double maxGapSeconds = 0.15);

    /** True when no note has edits, i.e. the output equals the source. */
    bool isUnedited() const;

private:
    void sortNotes();

    audio::MonoAudio sourceAudio;
    analysis::PitchTrack pitchTrack;
    analysis::PitchMarks marks;
    std::vector<Note> noteList;
    NoteId nextId = 1;
};
} // namespace melisma::model
