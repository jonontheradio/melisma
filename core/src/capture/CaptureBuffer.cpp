#include "melisma/core/capture/CaptureBuffer.h"

#include <algorithm>
#include <cmath>

namespace melisma::capture
{
CaptureBuffer::CaptureBuffer (double sampleRate, std::size_t chunkSamples, double maxSeconds)
    : rate (sampleRate)
    , chunkSize (std::max<std::size_t> (64, chunkSamples))
    , numSlots (static_cast<std::size_t> (std::ceil (maxSeconds * sampleRate / static_cast<double> (chunkSize))) + 1)
    , storage (numSlots)
    , slots (numSlots) // value-initialised: all nullptr
{
}

CaptureBuffer::~CaptureBuffer() = default;

float* CaptureBuffer::chunkFor (std::int64_t relative) const noexcept
{
    const auto slot = static_cast<std::size_t> (relative) / chunkSize;
    return slot < numSlots ? slots[slot].load (std::memory_order_acquire) : nullptr;
}

void CaptureBuffer::write (std::int64_t hostPosition, const float* samples, std::size_t count) noexcept
{
    std::int64_t start = origin.load (std::memory_order_relaxed);
    if (start == noOrigin)
    {
        origin.store (hostPosition, std::memory_order_release);
        start = hostPosition;
    }

    std::int64_t written = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::int64_t relative = hostPosition + static_cast<std::int64_t> (i) - start;
        if (relative < 0)
        {
            continue; // before the origin: not part of this take
        }
        if (float* chunk = chunkFor (relative); chunk != nullptr)
        {
            chunk[static_cast<std::size_t> (relative) % chunkSize] = samples[i];
            written = std::max (written, relative + 1);
        }
        else
        {
            dropped.fetch_add (1, std::memory_order_relaxed);
        }
    }

    // Only this thread raises `furthest`, so a plain compare is enough.
    if (written > furthest.load (std::memory_order_relaxed))
    {
        furthest.store (written, std::memory_order_release);
    }
}

void CaptureBuffer::prepareAhead (std::int64_t hostPosition, double seconds)
{
    const std::int64_t start = origin.load() == noOrigin ? hostPosition : origin.load();
    const std::int64_t endRelative = std::max ({std::int64_t{0}, hostPosition - start, furthest.load()})
                                     + static_cast<std::int64_t> (seconds * rate);
    const auto lastSlot =
        std::min (numSlots - 1, static_cast<std::size_t> (std::max<std::int64_t> (0, endRelative)) / chunkSize);
    for (std::size_t slot = 0; slot <= lastSlot; ++slot)
    {
        if (storage[slot].empty())
        {
            storage[slot].assign (chunkSize, 0.0f);
            slots[slot].store (storage[slot].data(), std::memory_order_release);
        }
    }
}

audio::MonoAudio CaptureBuffer::extract() const
{
    audio::MonoAudio out;
    out.sampleRate = rate;
    const auto length =
        static_cast<std::size_t> (std::max<std::int64_t> (0, furthest.load (std::memory_order_acquire)));
    out.samples.assign (length, 0.0f);
    for (std::size_t i = 0; i < length; ++i)
    {
        if (const float* chunk = slots[i / chunkSize].load (std::memory_order_acquire); chunk != nullptr)
        {
            out.samples[i] = chunk[i % chunkSize];
        }
    }
    return out;
}
} // namespace melisma::capture
