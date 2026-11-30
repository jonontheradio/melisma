#include "AudioCodec.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <memory>

namespace melisma::adapters
{
juce::MemoryBlock encodeFlac (const audio::MonoAudio& audio)
{
    juce::MemoryBlock block;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
        juce::FlacAudioFormat flac;
        const auto writer = flac.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                              .withSampleRate (audio.sampleRate)
                                                              .withNumChannels (1)
                                                              .withBitsPerSample (24));
        if (writer == nullptr)
        {
            return {};
        }
        const std::array<const float*, 1> channels{audio.samples.data()};
        if (!writer->writeFromFloatArrays (channels.data(), 1, static_cast<int> (audio.size())))
        {
            return {};
        }
    } // the writer flushes on destruction
    return block;
}

std::optional<audio::MonoAudio> decodeFlac (const juce::MemoryBlock& data)
{
    if (data.isEmpty())
    {
        return std::nullopt;
    }
    juce::FlacAudioFormat flac;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        flac.createReaderFor (new juce::MemoryInputStream (data, false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels < 1)
    {
        return std::nullopt;
    }
    const auto length = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> buffer (static_cast<int> (reader->numChannels), length);
    if (!reader->read (&buffer, 0, length, 0, true, false))
    {
        return std::nullopt;
    }
    audio::MonoAudio out;
    out.sampleRate = reader->sampleRate;
    out.samples.assign (buffer.getReadPointer (0), buffer.getReadPointer (0) + length);
    return out;
}
} // namespace melisma::adapters
