#pragma once

#include "melisma/core/model/Take.h"

#include <cstddef>
#include <string>
#include <vector>

namespace melisma::editor
{
/** One note's edits before and after a command. */
struct NoteChange
{
    model::NoteId id = 0;
    model::NoteEdits before;
    model::NoteEdits after;
};

/** A user action (e.g. "Move pitch" on 3 notes), undoable as one step.
    Edits of existing notes are stored as `changes`; structural actions
    (split, join) store the whole note list before and after instead. */
struct EditCommand
{
    std::string name;
    std::vector<NoteChange> changes;
    // The {} initialisers keep -Wmissing-field-initializers quiet for brace-initialised commands.
    std::vector<model::Note>
        notesBefore{}; // NOLINT(readability-redundant-member-init): non-empty for structural commands
    std::vector<model::Note> notesAfter{}; // NOLINT(readability-redundant-member-init)

    bool empty() const;
};

/** Edits of some notes captured before a gesture (e.g. at mouse down), so the
    whole drag becomes a single undo step at mouse up. */
class EditSnapshot
{
public:
    EditSnapshot() = default;
    EditSnapshot (const model::Take& take, const std::vector<model::NoteId>& ids);

    /** Command from the snapshot to the take's current state (only notes that changed). */
    EditCommand toCommand (std::string name, const model::Take& take) const;

    /** Puts the captured edits back (e.g. Escape during a drag). */
    void restore (model::Take& take) const;

    /** Edits of a note at capture time (nullptr if it was not captured). */
    const model::NoteEdits* find (model::NoteId id) const;
    std::vector<model::NoteId> ids() const;

private:
    std::vector<std::pair<model::NoteId, model::NoteEdits>> saved;
};

/** Undo/redo stack of edit commands. */
class EditHistory
{
public:
    explicit EditHistory (std::size_t maxSteps = 500)
        : limit (maxSteps)
    {
    }

    /** Applies the command's `after` values and records it. */
    void perform (model::Take& take, EditCommand command);

    /** Records a command whose changes are already applied (end of a drag). */
    void push (EditCommand command);

    bool canUndo() const { return position > 0; }
    bool canRedo() const { return position < commands.size(); }
    std::string undoName() const;
    std::string redoName() const;

    bool undo (model::Take& take);
    bool redo (model::Take& take);

    void clear();

private:
    std::vector<EditCommand> commands;
    std::size_t position = 0; // commands[0, position) are applied
    std::size_t limit;
};
} // namespace melisma::editor
