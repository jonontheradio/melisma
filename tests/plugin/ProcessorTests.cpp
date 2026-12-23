// End-to-end tests of the plugin's processor: file loading, background
// analysis and rendering, playback, and the real-time rule that the audio
// thread never allocates.
#include "Inspector.h"
#include "PianoRoll.h"
#include "PluginProcessor.h"
#include "TestSignals.h"

#include <melisma/core/model/TakeSerializer.h>
#include <melisma/core/synthesis/Renderer.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>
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

/** Runs the processor's background work until a new take is ready. */
bool analysed (MelismaProcessor& p)
{
    p.runBackgroundTasks();
    return p.takeNewTake();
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
    REQUIRE (waitFor ([&p] { return analysed (p); }));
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
            p.runBackgroundTasks();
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

namespace
{
/** Minimal host transport for the realtime test (moved by the test itself). */
class TestHostForRealtime final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setTimeInSamples (position);
        info.setBpm (100.0);
        info.setPpqPosition (0.0);
        return info;
    }
    bool playing = false;
    std::int64_t position = 0;
};
} // namespace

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

    // Capture: armed and recording from a host that plays.
    TestHostForRealtime host;
    p.setPlayHead (&host);
    p.runBackgroundTasks(); // auto-arms
    host.playing = true;
    for (int round = 0; round < 10; ++round)
    {
        processSome (40); // recording
        host.position += std::int64_t{40} * 256;
        p.runBackgroundTasks(); // prepares capture memory ahead, as the timer does
    }
    host.playing = false;
    processSome (2);
    p.setPlayHead (nullptr);
    REQUIRE (waitFor ([&p] { return analysed (p); })); // the capture becomes a take
    REQUIRE (p.loadFile (file).isEmpty());
    p.setLooping (true);
    p.setPlaying (true);
    processSome (200); // playing the source (with resampling 44.1 -> 48 kHz), while analysing
    REQUIRE (waitFor ([&p] { return analysed (p); }));
    p.currentTake()->findNote (p.currentTake()->notes()[0].id)->edits.pitchOffsetCents = -150.0;
    p.notifyEdited();
    processSome (200); // while rendering
    REQUIRE (waitFor (
        [&p]
        {
            p.runBackgroundTasks();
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
    REQUIRE (waitFor ([&p] { return analysed (p); }));

    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    REQUIRE (editor != nullptr);
    editor->setSize (1500, 820);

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

        // The same window with the Voices tab.
        for (auto* child : editor->getChildren())
        {
            if (auto* tab = dynamic_cast<juce::TextButton*> (child); tab != nullptr && tab->getButtonText() == "Voices")
            {
                tab->setToggleState (true, juce::sendNotificationSync);
            }
        }
        const auto voicesImage = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        const juce::File voicesOut (juce::File (dir).getChildFile ("editor-voices.png"));
        voicesOut.deleteFile();
        juce::FileOutputStream voicesStream (voicesOut);
        juce::PNGImageFormat().writeImageToStream (voicesImage, voicesStream);
    }
    REQUIRE (waitFor (
        [&p]
        {
            p.runBackgroundTasks();
            return !p.isRendering();
        }));
    file.deleteFile();
}

// ---- Capture mode with a simulated host ---------------------------------------------

namespace
{
/** A host transport the tests can move and start/stop. */
class TestHost final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playingNow);
        info.setTimeInSamples (position);
        info.setBpm (120.0);
        info.setTimeSignature (TimeSignature{3, 4});
        info.setPpqPosition (static_cast<double> (position) / rate * 2.0); // 120 bpm = 2 quarters per second
        info.setPpqPositionOfLastBarStart (0.0);
        return info;
    }

    bool playingNow = false;
    std::int64_t position = 0;
    double rate = 48000.0;
};

/** Feeds `input` (mono, at the host rate) through the processor as the host
    plays from `startPosition`; returns the processor's output (channel 0). */
std::vector<float> runHost (MelismaProcessor& p, TestHost& host, const std::vector<float>& input,
                            std::int64_t startPosition, int block = 480)
{
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    std::vector<float> out;
    host.playingNow = true;
    for (std::size_t pos = 0; pos < input.size(); pos += static_cast<std::size_t> (block))
    {
        host.position = startPosition + static_cast<std::int64_t> (pos);
        for (int i = 0; i < block; ++i)
        {
            const auto idx = pos + static_cast<std::size_t> (i);
            const float x = idx < input.size() ? input[idx] : 0.0f;
            buffer.setSample (0, i, x);
            buffer.setSample (1, i, x);
        }
        p.processBlock (buffer, midi);
        out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
        if (pos % (48000 / 2) == 0)
        {
            p.runBackgroundTasks(); // the message thread keeps preparing capture memory
        }
    }
    host.playingNow = false;
    p.processBlock (buffer, midi); // one block with the host stopped
    return out;
}

double rmsOf (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i)
    {
        sum += static_cast<double> (x[i]) * static_cast<double> (x[i]);
    }
    return std::sqrt (sum / static_cast<double> (std::max<std::size_t> (1, to - from)));
}
} // namespace

TEST_CASE ("Plugin: captures from the host, analyses on stop, plays back in place", "[plugin][capture]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto voice = ts::melody ({{57.0, 0.4}, {62.0, 0.4}, {64.0, 0.5}}, true, 0.12, 48000.0);

    MelismaProcessor p;
    TestHost host;
    p.setPlayHead (&host);
    p.setPlayConfigDetails (2, 2, 48000.0, 480);
    p.prepareToPlay (48000.0, 480);
    p.runBackgroundTasks();
    REQUIRE (p.captureState() == MelismaProcessor::CaptureState::armed); // auto-armed

    // The vocal sits 2 s into the song.
    const std::int64_t origin = 96000;
    const auto monitored = runHost (p, host, voice.samples, origin);
    CHECK (same (monitored[1000], voice.samples[1000])); // input monitored while recording

    REQUIRE (waitFor ([&p] { return analysed (p); }));
    REQUIRE (p.captureState() == MelismaProcessor::CaptureState::ready);
    CHECK (p.takeOriginSeconds() == 2.0);
    REQUIRE (p.currentTake()->notes().size() == 3);
    CHECK (std::abs (p.currentTake()->notes()[1].detectedMidi - 62.0) < 0.1);
    CHECK (p.tempo().bpm == 120.0);
    CHECK (p.tempo().numerator == 3);
    CHECK (p.tempo().ppqAtTakeStart == 4.0); // 2 s at 120 bpm

    // Play the song again: Melisma outputs the take where it was recorded. Feed
    // silence as input so we hear only Melisma.
    const std::vector<float> silenceIn (voice.samples.size() + 48000, 0.0f);
    const auto played = runHost (p, host, silenceIn, origin - 24000); // from 0.5 s before the take
    const std::size_t takeStart = 24000;
    CHECK (rmsOf (played, 0, takeStart - 480) == 0.0); // before the take: the (silent) track
    // Inside the take: the captured voice (48k -> 44.1k -> 48k, so not bit-exact).
    double err = 0.0;
    double ref = 0.0;
    for (std::size_t i = 2000; i < voice.samples.size() - 2000; ++i)
    {
        const double d = static_cast<double> (played[takeStart + i]) - static_cast<double> (voice.samples[i]);
        err += d * d;
        ref += static_cast<double> (voice.samples[i]) * static_cast<double> (voice.samples[i]);
    }
    INFO ("playback error " << 10.0 * std::log10 (err / ref) << " dB");
    CHECK (10.0 * std::log10 (err / ref) < -40.0);
}

TEST_CASE ("Plugin: a too short capture (play/stop click) re-arms", "[plugin][capture]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    MelismaProcessor p;
    TestHost host;
    p.setPlayHead (&host);
    p.prepareToPlay (48000.0, 480);
    p.runBackgroundTasks();
    runHost (p, host, std::vector<float> (2400, 0.1f), 0); // 50 ms
    p.runBackgroundTasks();
    CHECK (p.captureState() == MelismaProcessor::CaptureState::armed);
    CHECK (p.currentTake() == nullptr);
}

TEST_CASE ("Plugin: the take and its edits are saved in the project", "[plugin][state]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto file = writeTestFile (ts::melody ({{57.0, 0.4}, {62.0, 0.4}, {64.0, 0.4}}, true, 0.12));

    juce::MemoryBlock saved;
    std::vector<std::uint8_t> analysisBefore; // notes compared through their serialised form (exact)
    std::shared_ptr<const melisma::audio::MonoAudio> renderBefore;
    {
        MelismaProcessor a;
        a.prepareToPlay (44100.0, 512);
        REQUIRE (a.loadFile (file).isEmpty());
        REQUIRE (waitFor ([&a] { return analysed (a); }));
        auto* take = a.currentTake();
        take->findNote (take->notes()[1].id)->edits.pitchOffsetCents = -200.0;
        take->findNote (take->notes()[2].id)->edits.formantShiftSemitones = 2.0;
        a.notifyEdited();
        REQUIRE (waitFor (
            [&a]
            {
                a.runBackgroundTasks();
                return !a.isRendering();
            }));
        a.editorSettings().setProperty ("root", 7, nullptr);
        a.setBypassEdits (true);
        a.getStateInformation (saved);
        analysisBefore = melisma::model::serializeAnalysis (*take);
        renderBefore = a.currentRender();
    }
    file.deleteFile(); // the project must not depend on the original file

    MelismaProcessor b;
    b.prepareToPlay (44100.0, 512);
    b.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (b.currentTake() != nullptr);
    CHECK (b.takeNewTake());
    CHECK (melisma::model::serializeAnalysis (*b.currentTake()) == analysisBefore);
    CHECK (b.editorSettings().getProperty ("root") == juce::var (7));
    CHECK (b.isBypassingEdits());
    CHECK (b.captureState() == MelismaProcessor::CaptureState::ready);

    REQUIRE (b.isRendering()); // the edits are rendered again after loading
    REQUIRE (waitFor (
        [&b]
        {
            b.runBackgroundTasks();
            return !b.isRendering();
        }));
    // Same edits on the same (FLAC 24-bit) audio: the render matches to within the codec's precision.
    const auto& r1 = *renderBefore;
    const auto& r2 = *b.currentRender();
    REQUIRE (r1.size() == r2.size());
    double maxDiff = 0.0;
    for (std::size_t i = 0; i < r1.size(); ++i)
    {
        maxDiff = std::max (maxDiff, static_cast<double> (std::abs (r1.samples[i] - r2.samples[i])));
    }
    CHECK (maxDiff < 1.0e-4);

    // Garbage state is ignored.
    const std::string junk = "not a state";
    b.setStateInformation (junk.data(), static_cast<int> (junk.size()));
    CHECK (b.currentTake() != nullptr);
}

TEST_CASE ("Plugin: Original and Mix parameters", "[plugin][parameters]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto signal = ts::melody ({{60.0, 0.5}});
    const auto file = writeTestFile (signal);
    MelismaProcessor p;
    p.setPlayConfigDetails (2, 2, 44100.0, 512);
    p.prepareToPlay (44100.0, 512);
    REQUIRE (p.loadFile (file).isEmpty());
    REQUIRE (waitFor ([&p] { return analysed (p); }));
    p.currentTake()->findNote (p.currentTake()->notes()[0].id)->edits.gainDb = -60.0;
    p.notifyEdited();
    REQUIRE (waitFor (
        [&p]
        {
            p.runBackgroundTasks();
            return !p.isRendering();
        }));

    const auto level = [&p]
    {
        p.seek (0.1);
        p.setPlaying (true);
        const auto out = play (p, 0.3);
        return rmsOf (out, 0, out.size());
    };
    const double edited = level();
    p.parameters().getParameter ("mix")->setValueNotifyingHost (0.0f);
    const double dry = level();
    p.parameters().getParameter ("mix")->setValueNotifyingHost (1.0f);
    p.parameters().getParameter ("bypassEdits")->setValueNotifyingHost (1.0f);
    const double bypassed = level();
    INFO ("edited " << edited << ", mix 0 " << dry << ", bypass " << bypassed);
    CHECK (edited < 0.01 * bypassed);
    CHECK (std::abs (dry - bypassed) < 0.01 * bypassed);
    file.deleteFile();
}

TEST_CASE ("Plugin: switching the engine re-renders and is saved", "[plugin][engine]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto file = writeTestFile (ts::melody ({{57.0, 0.4}, {62.0, 0.4}}));
    MelismaProcessor p;
    p.prepareToPlay (44100.0, 512);
    REQUIRE (p.loadFile (file).isEmpty());
    REQUIRE (waitFor ([&p] { return analysed (p); }));
    p.currentTake()->findNote (p.currentTake()->notes()[0].id)->edits.pitchOffsetCents = 500.0;
    p.notifyEdited();
    REQUIRE (waitFor (
        [&p]
        {
            p.runBackgroundTasks();
            return !p.isRendering();
        }));
    const auto psola = p.currentRender();

    p.setRenderAlgorithm (melisma::synthesis::Algorithm::vocoder);
    REQUIRE (p.isRendering());
    REQUIRE (waitFor (
        [&p]
        {
            p.runBackgroundTasks();
            return !p.isRendering();
        }));
    const auto vocoder = p.currentRender();
    CHECK (vocoder != psola);
    CHECK (vocoder->samples != psola->samples);

    juce::MemoryBlock state;
    p.getStateInformation (state);
    MelismaProcessor q;
    q.prepareToPlay (44100.0, 512);
    q.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (q.renderAlgorithm() == melisma::synthesis::Algorithm::vocoder);
    file.deleteFile();
}

TEST_CASE ("Plugin: doubles and harmonies are rendered, mixed in stereo and saved", "[plugin][voices]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto signal = ts::melody ({{60.0, 0.5}, {64.0, 0.5}}, true, 0.12);
    const auto file = writeTestFile (signal);

    MelismaProcessor p;
    p.setPlayConfigDetails (2, 2, 44100.0, 512);
    p.prepareToPlay (44100.0, 512);
    REQUIRE (p.loadFile (file).isEmpty());
    REQUIRE (waitFor ([&p] { return analysed (p); }));

    melisma::music::Tuning cMajor;
    cMajor.scale.type = melisma::music::ScaleType::major;
    p.setTuning (cMajor);
    auto voices = p.voices();
    voices[1].enabled = true; // third above, panned right
    voices[1].pan = 1.0;
    p.setVoices (voices);
    p.runBackgroundTasks();
    REQUIRE (p.isRenderingVoices());
    REQUIRE (waitFor (
        [&p]
        {
            p.runBackgroundTasks();
            return !p.isRenderingVoices();
        }));

    // Left = the lead alone (the voice is hard right), right = lead + harmony.
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    p.seek (0.0);
    p.setPlaying (true);
    double leftError = 0.0;
    double rightDifference = 0.0;
    for (int b = 0; b < 40; ++b)
    {
        buffer.clear();
        p.processBlock (buffer, midi);
        for (int i = 0; i < 512; ++i)
        {
            const auto k = (static_cast<std::size_t> (b) * 512) + static_cast<std::size_t> (i);
            leftError =
                std::max (leftError, static_cast<double> (std::abs (buffer.getSample (0, i) - signal.samples[k])));
            rightDifference += std::abs (buffer.getSample (1, i) - buffer.getSample (0, i));
        }
    }
    CHECK (leftError < 1.0e-6);
    CHECK (rightDifference > 10.0);

    // Saved with the project.
    juce::MemoryBlock state;
    p.getStateInformation (state);
    MelismaProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restored.voices() == voices);
    CHECK (restored.tuning().scale == cMajor.scale);

    // Turning every voice off removes them.
    voices[1].enabled = false;
    p.setVoices (voices);
    p.runBackgroundTasks();
    p.seek (0.0);
    p.setPlaying (true);
    buffer.clear();
    p.processBlock (buffer, midi);
    CHECK (same (buffer.getSample (1, 300), buffer.getSample (0, 300)));

    file.deleteFile();
}

TEST_CASE ("Plugin: the editor keeps its size, key and snap when reopened", "[plugin][editor][settings]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    MelismaProcessor p;
    auto& s = p.editorSettings();

    {
        const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        CHECK (editor->getWidth() == 1400); // the default size on the first opening
        CHECK (editor->getHeight() == 760);
    }

    s.setProperty ("width", 1500, nullptr);
    s.setProperty ("height", 800, nullptr);
    s.setProperty ("root", 3, nullptr);
    s.setProperty ("scale", static_cast<int> (melisma::music::ScaleType::naturalMinor), nullptr);
    s.setProperty ("referenceHz", 442.0, nullptr);
    s.setProperty ("snap", 3, nullptr);
    for (int opening = 0; opening < 2; ++opening)
    {
        const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        CHECK (editor->getWidth() == 1500);
        CHECK (editor->getHeight() == 800);
        CHECK (static_cast<int> (s["root"]) == 3);
        CHECK (static_cast<int> (s["scale"]) == static_cast<int> (melisma::music::ScaleType::naturalMinor));
        CHECK (std::abs (static_cast<double> (s["referenceHz"]) - 442.0) < 1.0e-9);
        CHECK (static_cast<int> (s["snap"]) == 3);
        CHECK (p.tuning().scale.root == 3); // the harmonies keep following the key
    }
}

TEST_CASE ("Plugin: every inspector control fits at the smallest window size", "[plugin][editor][layout]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    MelismaProcessor p;
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    REQUIRE (editor->getConstrainer() != nullptr);
    for (const int height : {editor->getConstrainer()->getMinimumHeight(), 700, 760, 900})
    {
        editor->setSize (editor->getConstrainer()->getMinimumWidth(), height);
        INFO ("window height " << height);
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("MELISMA_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            const juce::File out (juce::File (dir).getChildFile ("editor-" + juce::String (height) + ".png"));
            out.deleteFile();
            juce::FileOutputStream stream (out);
            juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()),
                                                       stream);
        }
        for (const auto* child : editor->getChildren())
        {
            const auto* inspector = dynamic_cast<const melisma::ui::Inspector*> (child);
            if (inspector == nullptr)
            {
                continue;
            }
            const auto& controls = inspector->getChildren();
            for (int i = 0; i < controls.size(); ++i)
            {
                const auto b = controls[i]->getBounds();
                if (!controls[i]->isVisible())
                {
                    continue;
                }
                CHECK (b.getHeight() >= 16);
                CHECK (inspector->getLocalBounds().contains (b));
                for (int k = i + 1; k < controls.size(); ++k)
                {
                    CHECK_FALSE ((controls[k]->isVisible() && b.intersects (controls[k]->getBounds())));
                }
            }
        }
    }
}
