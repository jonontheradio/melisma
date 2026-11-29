#include "AudioFileWriter.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <memory>

namespace melisma::adapters
{
juce::String writeWavFile (const audio::MonoAudio& audio, const juce::File& file, int bitsPerSample)
{
    if (bitsPerSample != 24 && bitsPerSample != 32)
    {
        return "Only 24-bit and 32-bit float WAV are supported";
    }

    const auto temp = file.getSiblingFile (file.getFileName() + ".tmp");
    temp.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (temp);
        if (!dynamic_cast<juce::FileOutputStream&> (*stream).openedOk())
        {
            return "Cannot write " + file.getFullPathName();
        }

        juce::WavAudioFormat wav;
        const auto options =
            juce::AudioFormatWriterOptions{}
                .withSampleRate (audio.sampleRate)
                .withNumChannels (1)
                .withBitsPerSample (bitsPerSample)
                .withSampleFormat (bitsPerSample == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                       : juce::AudioFormatWriterOptions::SampleFormat::integral);
        const auto writer = wav.createWriterFor (stream, options);
        if (writer == nullptr)
        {
            return "Cannot create WAV writer";
        }
        const std::array<const float*, 1> channels{audio.samples.data()};
        if (!writer->writeFromFloatArrays (channels.data(), 1, static_cast<int> (audio.size())))
        {
            return "Error while writing " + file.getFullPathName();
        }
    }
    if (!temp.moveFileTo (file))
    {
        temp.deleteFile();
        return "Cannot replace " + file.getFullPathName();
    }
    return {};
}
} // namespace melisma::adapters
