#pragma once

#include "melisma/core/audio/MonoAudio.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace melisma::capture
{
/** Records mono audio indexed by the host's timeline position, safe for the
    audio thread: write() never allocates, locks or blocks.

    Memory is split into fixed-size chunks. The message thread keeps chunks
    allocated ahead of the recording position (prepareAhead); the audio
    thread only writes into chunks that already exist and counts what it
    had to drop otherwise. The first written position becomes the origin;
    audio written before it (e.g. after the host jumps back) is ignored. */
class CaptureBuffer
{
public:
    /** sampleRate: the device rate the host positions are counted in. */
    explicit CaptureBuffer (double sampleRate, std::size_t chunkSamples = 1U << 16U, double maxSeconds = 3600.0);
    ~CaptureBuffer();

    CaptureBuffer (const CaptureBuffer&) = delete;
    CaptureBuffer& operator= (const CaptureBuffer&) = delete;
    CaptureBuffer (CaptureBuffer&&) = delete;
    CaptureBuffer& operator= (CaptureBuffer&&) = delete;

    // ---- Audio thread ----
    /** Writes `count` samples that the host plays at `hostPosition` (samples). */
    void write (std::int64_t hostPosition, const float* samples, std::size_t count) noexcept;

    // ---- Message thread ----
    /** Allocates chunks from the origin (or `hostPosition` before anything was
        written) up to `seconds` beyond the furthest written sample. */
    void prepareAhead (std::int64_t hostPosition, double seconds);

    bool hasAudio() const { return origin.load() != noOrigin && furthest.load() > 0; }
    /** Host position of the first captured sample (valid if hasAudio()). */
    std::int64_t originPosition() const { return origin.load(); }
    double capturedSeconds() const { return static_cast<double> (furthest.load()) / rate; }
    double sampleRate() const { return rate; }
    /** Samples the audio thread could not store (no chunk ready, or beyond the limit). */
    std::uint64_t droppedSamples() const { return dropped.load(); }

    /** Copies everything captured, from the origin to the furthest sample. */
    audio::MonoAudio extract() const;

private:
    static constexpr std::int64_t noOrigin = INT64_MIN;

    float* chunkFor (std::int64_t relative) const noexcept;

    double rate;
    std::size_t chunkSize;
    std::size_t numSlots;
    std::vector<std::vector<float>> storage; // owned by the message thread
    std::vector<std::atomic<float*>> slots;  // published to the audio thread
    std::atomic<std::int64_t> origin{noOrigin};
    std::atomic<std::int64_t> furthest{0}; // relative end of what was written
    std::atomic<std::uint64_t> dropped{0};
};
} // namespace melisma::capture
