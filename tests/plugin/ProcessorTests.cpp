// End-to-end tests of the plugin's processor: file loading, background
// analysis and rendering, playback, and the real-time rule that the audio
// thread never allocates.
#include "PianoRoll.h"
#include "PluginProcessor.h"
#include "TestSignals.h"

#include <melisma/core/synthesis/Renderer.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <new>
#include <thread>

// ---- Allocation counter (global operator new) --------------------------------
namespace
{
// Only allocations made by the thread that calls processBlock count: the
// analysis and render threads run (and allocate) at the same time.
thread_local bool countAllocations = false;
std::atomic<int> allocations{0};
} // namespace

void* operator new (std::size_t size)
{
    if (countAllocations)
    {
        allocations.fetch_add (1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc (size == 0 ? 1 : size)) // NOLINT(cppcoreguidelines-no-malloc)
    {
        return p;
    }
    throw std::bad_alloc();
}

void operator delete (void* p) noexcept
{
    std::free (p); // NOLINT(cppcoreguidelines-no-malloc)
}

void operator delete (void* p, std::size_t) noexcept
{
    std::free (p); // NOLINT(cppcoreguidelines-no-malloc)
}

namespace
{
namespace ts = melisma::testsignals;
using melisma::plugin::MelismaProcessor;

juce::File writeTestFile (const ts::Signal& s)
{
    const auto file = juce::File::createTempFile (".wav");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    const auto writer = wav.createWriterFor (
        stream, juce::AudioFormatWriterOptions{}
                    .withSampleRate (s.sampleRate)
                    .withNumChannels (1)
                    .withBitsPerSample (32)
                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    REQUIRE (writer != nullptr);
    const std::array<const float*, 1> channels{s.samples.data()};
    REQUIRE (writer->writeFromFloatArrays (channels.data(), 1, static_cast<int> (s.samples.size())));
    return file;
}

/** Bit-exact sample comparison (the renders must match exactly). */
bool same (float a, float b)
{
    return std::equal_to<float>{}(a, b);
}

template <typename Predicate>
bool waitFor (Predicate done, double seconds = 20.0)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double> (seconds);
    while (!done())
    {
        if (std::chrono::steady_clock::now() > deadline)
        {
            return false;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return true;
}

/** Plays the processor for `seconds` and returns channel 0. */
std::vector<float> play (MelismaProcessor& p, double seconds, int blockSize = 512)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    std::vector<float> out;
    const auto blocks = static_cast<int> (seconds * 44100.0 / blockSize) + 1;
    for (int b = 0; b < blocks; ++b)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
    }
    return out;
}
} // namespace

TEST_CASE ("Plugin: load, analyse, edit, render and play the edited take", "[plugin]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto signal = ts::melody ({{57.0, 0.4}, {62.0, 0.4}, {64.0, 0.4}}, true, 0.12);
    const auto file = writeTestFile (signal);

    MelismaProcessor p;
    p.setPlayConfigDetails (2, 2, 44100.0, 512);
    p.prepareToPlay (44100.0, 512);

    REQUIRE (p.loadFile (file).isEmpty());
    REQUIRE (waitFor ([&p] { return p.pollAnalysis(); }));
    auto* take = p.currentTake();
    REQUIRE (take != nullptr);
    REQUIRE (take->notes().size() == 3);

    // Unedited: plays the source.
    p.seek (0.0);
    p.setPlaying (true);
    const auto original = play (p, 0.5);
    for (std::size_t i = 0; i < 20000; ++i)
    {
        REQUIRE (same (original[i], signal.samples[i]));
    }

    // Edit, let the background render finish, then play the edited take.
    take->findNote (take->notes()[0].id)->edits.pitchOffsetCents = 200.0;
    p.notifyEdited();
    REQUIRE (p.isRendering());
    REQUIRE (waitFor (
        [&p]
        {
            p.pollRender();
            return !p.isRendering();
        }));

    const auto expected = melisma::synthesis::renderTake (*take);
    p.seek (0.0);
    p.setPlaying (true);
    const auto edited = play (p, 0.5);
    std::size_t differing = 0;
    for (std::size_t i = 0; i < 20000; ++i)
    {
        differing += same (edited[i], expected.samples[i]) ? 0 : 1;
    }
    CHECK (differing == 0);

    // A/B: the original again.
    p.setBypassEdits (true);
    p.seek (0.0);
    p.setPlaying (true);
    const auto bypassed = play (p, 0.2);
    CHECK (same (bypassed[1000], signal.samples[1000]));

    file.deleteFile();
}

TEST_CASE ("Plugin: the audio thread never allocates", "[plugin][realtime]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto file = writeTestFile (ts::melody ({{60.0, 0.4}, {64.0, 0.4}}));

    MelismaProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;

    const auto processSome = [&] (int blocks)
    {
        countAllocations = true;
        for (int b = 0; b < blocks; ++b)
        {
            p.processBlock (buffer, midi);
        }
        countAllocations = false;
    };

    // The counter itself must work, or "0 allocations" would prove nothing.
    countAllocations = true;
    const auto probe = std::make_unique<int> (1);
    countAllocations = false;
    REQUIRE (allocations.load() == 1);
    allocations = 0;

    processSome (20); // pass-through, no file
    REQUIRE (p.loadFile (file).isEmpty());
    p.setLooping (true);
    p.setPlaying (true);
    processSome (200); // playing the source (with resampling 44.1 -> 48 kHz), while analysing
    REQUIRE (waitFor ([&p] { return p.pollAnalysis(); }));
    p.currentTake()->findNote (p.currentTake()->notes()[0].id)->edits.pitchOffsetCents = -150.0;
    p.notifyEdited();
    processSome (200); // while rendering
    REQUIRE (waitFor (
        [&p]
        {
            p.pollRender();
            return !p.isRendering();
        }));
    processSome (200); // playing the render

    CHECK (allocations.load() == 0);
}

TEST_CASE ("Plugin: the editor builds, shows a take and its inspector", "[plugin][editor]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto file =
        writeTestFile (ts::legatoMelody ({{57.0, 0.5}, {60.0, 0.4}, {64.0, 0.5}, {62.0, 0.4}, {60.0, 0.6}}));

    MelismaProcessor p;
    p.prepareToPlay (44100.0, 512);
    REQUIRE (p.loadFile (file).isEmpty());
    REQUIRE (waitFor ([&p] { return p.pollAnalysis(); }));

    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    REQUIRE (editor != nullptr);
    editor->setSize (1400, 760);

    // Find the piano roll and drive it like a user would.
    melisma::ui::PianoRoll* roll = nullptr;
    for (auto* child : editor->getChildren())
    {
        if (auto* r = dynamic_cast<melisma::ui::PianoRoll*> (child))
        {
            roll = r;
        }
    }
    REQUIRE (roll != nullptr);
    roll->setTake (p.currentTake());
    REQUIRE (p.currentTake()->notes().size() == 5);

    melisma::music::Tuning tuning;
    tuning.scale = {0, melisma::music::ScaleType::major};
    roll->setTuning (tuning);
    roll->selection().selectOnly (p.currentTake()->notes()[2].id);
    roll->editSelection ("test",
                         [] (melisma::model::Note& n)
                         {
                             n.edits.pitchOffsetCents = 100.0;
                             n.edits.gainDb = -3.0;
                         });
    CHECK (roll->history().canUndo());
    CHECK (p.isRendering()); // the edit started a background render

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("MELISMA_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const juce::File out (juce::File (dir).getChildFile ("editor.png"));
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
    REQUIRE (waitFor (
        [&p]
        {
            p.pollRender();
            return !p.isRendering();
        }));
    file.deleteFile();
}
