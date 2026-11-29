#pragma once

#include "melisma/core/model/Take.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace melisma::model
{
/** Saves everything about a take except its audio: the pitch track, pitch
    marks and notes with their edits. Restoring it avoids re-analysing when a
    project is reopened. The audio is stored separately (compressed by the
    plugin). Versioned little-endian binary format. */
std::vector<std::uint8_t> serializeAnalysis (const Take& take);

/** Rebuilds a take from `source` and data written by serializeAnalysis.
    Returns nullopt if the data is corrupt, truncated or from an unknown
    version. */
std::optional<Take> deserializeAnalysis (std::span<const std::uint8_t> data, audio::MonoAudio source);
} // namespace melisma::model
