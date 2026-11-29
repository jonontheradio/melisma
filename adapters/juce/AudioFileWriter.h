#pragma once

#include <melisma/core/audio/MonoAudio.h>

#include <juce_core/juce_core.h>

namespace melisma::adapters
{
/** Writes mono audio as a WAV file (24-bit integer or 32-bit float).
    Returns an error message, empty on success. Overwrites `file`. */
juce::String writeWavFile (const audio::MonoAudio& audio, const juce::File& file, int bitsPerSample = 24);
} // namespace melisma::adapters
