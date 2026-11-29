#pragma once

#include <melisma/core/audio/MonoAudio.h>

#include <juce_core/juce_core.h>

#include <optional>

namespace melisma::adapters
{
/** Lossless-enough compression of mono audio for storing it inside a DAW
    project: FLAC, 24-bit. */
juce::MemoryBlock encodeFlac (const audio::MonoAudio& audio);

/** Decodes audio written by encodeFlac. nullopt on corrupt data. */
std::optional<audio::MonoAudio> decodeFlac (const juce::MemoryBlock& data);
} // namespace melisma::adapters
