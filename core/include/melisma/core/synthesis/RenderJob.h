#pragma once

#include "melisma/core/audio/MonoAudio.h"
#include "melisma/core/model/Take.h"
#include "melisma/core/synthesis/Renderer.h"

#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <thread>

namespace melisma::synthesis
{
/** Edits of every note, keyed by id: what a render was made from. */
using EditState = std::map<model::NoteId, model::NoteEdits>;

EditState captureEdits (const model::Take& take);

/** Output range (seconds) that must be re-rendered after the take's edits
    changed from `before`. nullopt = nothing changed. A changed time edit
    moves everything after it, so it returns the range up to the end. */
std::optional<std::pair<double, double>> dirtyOutputRange (const model::Take& take, const EditState& before);

/** Renders `take` reusing `previous` (the render of an earlier state) outside
    [dirtyStart, dirtyEnd) when possible. Falls back to a full render when the
    output length changed or there is no previous render. The result is
    identical to a full render. */
audio::MonoAudio renderIncremental (const model::Take& take, const audio::MonoAudio* previous, double dirtyStart,
                                    double dirtyEnd, RenderSettings settings = {});

/** Runs renderIncremental on a background thread on its own copy of the take.
    Poll isFinished() from the GUI, then takeResult(). Destroying it waits for
    the thread. */
class RenderJob
{
public:
    RenderJob (model::Take snapshot, std::shared_ptr<const audio::MonoAudio> previous, double dirtyStart,
               double dirtyEnd, RenderSettings settings = {});
    ~RenderJob() = default;

    RenderJob (const RenderJob&) = delete;
    RenderJob& operator= (const RenderJob&) = delete;
    RenderJob (RenderJob&&) = delete;
    RenderJob& operator= (RenderJob&&) = delete;

    bool isFinished() const { return finished.load(); }
    /** The rendered audio once finished (nullptr before). */
    std::shared_ptr<const audio::MonoAudio> takeResult();
    /** Edits the render was made from. */
    const EditState& renderedEdits() const { return edits; }

private:
    EditState edits;
    std::shared_ptr<const audio::MonoAudio> result;
    std::atomic<bool> finished{false};
    std::jthread worker; // last: starts after the members above exist
};
} // namespace melisma::synthesis
