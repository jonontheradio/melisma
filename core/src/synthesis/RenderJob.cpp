#include "melisma/core/synthesis/RenderJob.h"

#include "melisma/core/synthesis/Renderer.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace melisma::synthesis
{
namespace
{
/** Extra time re-rendered around changed notes: pitch transitions (30 ms),
    crossfades (10 ms) and the longest grain (~33 ms). */
constexpr double marginSeconds = 0.1;

bool sameTiming (const model::NoteEdits& a, const model::NoteEdits& b)
{
    return a.timeOffsetSeconds == b.timeOffsetSeconds && a.timeStretch == b.timeStretch;
}
} // namespace

EditState captureEdits (const model::Take& take)
{
    EditState state;
    for (const auto& n : take.notes())
    {
        state.emplace (n.id, n.edits);
    }
    return state;
}

std::optional<std::pair<double, double>> dirtyOutputRange (const model::Take& take, const EditState& before)
{
    std::optional<std::pair<double, double>> range;
    const auto extend = [&range] (double a, double b)
    { range = range ? std::pair{std::min (range->first, a), std::max (range->second, b)} : std::pair{a, b}; };

    const auto map = TimeMap::fromTake (take);
    for (const auto& n : take.notes())
    {
        const auto it = before.find (n.id);
        const model::NoteEdits old = it != before.end() ? it->second : model::NoteEdits{};
        if (old == n.edits && it != before.end())
        {
            continue;
        }
        if (!sameTiming (old, n.edits) || it == before.end())
        {
            // Time edits move the rest of the take.
            extend (std::min (map.sourceToOutput (n.startSeconds), n.startSeconds + old.timeOffsetSeconds)
                        - marginSeconds,
                    map.outputDuration() + 1.0);
            continue;
        }
        extend (map.sourceToOutput (n.startSeconds) - marginSeconds, map.sourceToOutput (n.endSeconds) + marginSeconds);
    }
    if (before.size() != take.notes().size())
    {
        extend (0.0, map.outputDuration() + 1.0); // notes added or removed
    }
    if (range)
    {
        range->first = std::max (0.0, range->first);
    }
    return range;
}

audio::MonoAudio renderIncremental (const model::Take& take, const audio::MonoAudio* previous, double dirtyStart,
                                    double dirtyEnd, RenderSettings settings)
{
    const Renderer renderer (take, settings);
    if (previous == nullptr || previous->size() != renderer.outputLength()
        || previous->sampleRate != renderer.sampleRate())
    {
        return renderer.renderAll();
    }

    audio::MonoAudio out = *previous;
    const double rate = renderer.sampleRate();
    const auto first = static_cast<std::size_t> (std::max (0.0, std::floor (dirtyStart * rate)));
    const auto last = std::min (out.size(), static_cast<std::size_t> (std::ceil (std::max (0.0, dirtyEnd) * rate)));
    if (last > first)
    {
        renderer.render (first, std::span<float> (out.samples).subspan (first, last - first));
    }
    return out;
}

RenderJob::RenderJob (model::Take snapshot, std::shared_ptr<const audio::MonoAudio> previous, double dirtyStart,
                      double dirtyEnd, RenderSettings settings)
    : edits (captureEdits (snapshot))
    , worker (
          [this, take = std::move (snapshot), prev = std::move (previous), dirtyStart, dirtyEnd, settings]
          {
              result = std::make_shared<const audio::MonoAudio> (
                  renderIncremental (take, prev.get(), dirtyStart, dirtyEnd, settings));
              finished.store (true); // publishes `result`
          })
{
}

std::shared_ptr<const audio::MonoAudio> RenderJob::takeResult()
{
    return finished.load() ? std::exchange (result, nullptr) : nullptr;
}
} // namespace melisma::synthesis
