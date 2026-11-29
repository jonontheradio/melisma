#pragma once

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/audio/MonoAudio.h>
#include <melisma/core/model/Take.h>
#include <melisma/core/synthesis/RenderJob.h>
#include <melisma/core/synthesis/TimeMap.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>

namespace melisma::plugin
{
/** Melisma's audio processor.

    It loads an audio file, analyses it in the background and plays it with
    its own transport. After every edit the take is re-rendered in the
    background (only the changed region) and playback switches to the new
    render without blocking the audio thread. Without a file it is a
    transparent pass-through. Capture inside the DAW arrives with M5. */
class MelismaProcessor final : public juce::AudioProcessor
{
public:
    MelismaProcessor();
    ~MelismaProcessor() override = default;

    // ---- Message-thread API used by the editor ----
    /** Loads an audio file and starts analysing it. Returns an error message
        on failure (empty on success). */
    juce::String loadFile (const juce::File& file);
    juce::String loadedFileName() const { return fileName; }

    /** Call regularly from the GUI. Returns true once, when a new take is ready. */
    bool pollAnalysis();
    /** 0..1 while analysing, < 0 when idle. */
    double analysisProgress() const;
    model::Take* currentTake() { return take.get(); }

    /** Call after the take was edited: re-renders in the background. */
    void notifyEdited();
    /** Call regularly from the GUI: publishes finished renders. */
    void pollRender();
    bool isRendering() const { return renderJob != nullptr; }

    /** A/B: play the original instead of the edited render. */
    void setBypassEdits (bool shouldBypass);
    bool isBypassingEdits() const { return bypassEdits; }

    /** Converts between the source time shown in the editor and the playback
        (output) time of the current render. */
    double outputToSourceSeconds (double outputSeconds) const { return playbackMap.outputToSource (outputSeconds); }
    double sourceToOutputSeconds (double sourceSeconds) const { return playbackMap.sourceToOutput (sourceSeconds); }

    /** The latest render of the edits (the source until something is edited). */
    std::shared_ptr<const audio::MonoAudio> currentRender() const { return renderedAudio; }

    void setPlaying (bool shouldPlay);
    bool isPlaying() const { return playing.load(); }
    void setLooping (bool shouldLoop) { looping.store (shouldLoop); }
    bool isLooping() const { return looping.load(); }
    void seek (double seconds);
    double playheadSeconds() const { return playhead.load(); }

    // ---- juce::AudioProcessor ----
    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    // Owned by the message thread.
    std::unique_ptr<model::Take> take;
    std::unique_ptr<analysis::AnalysisJob> job;
    juce::String fileName;
    std::shared_ptr<const audio::MonoAudio> originalAudio; // the source, for A/B
    std::shared_ptr<const audio::MonoAudio> renderedAudio; // latest render of the edits
    synthesis::EditState renderedEdits;
    synthesis::TimeMap renderedMap;
    synthesis::TimeMap pendingMap;
    synthesis::TimeMap playbackMap; // map of what is playing now
    std::unique_ptr<synthesis::RenderJob> renderJob;
    bool editedDuringRender = false;
    bool bypassEdits = false;

    void startRender();
    void publishPlayback();

    // Shared with the audio thread: the buffer is swapped under the lock and
    // the audio thread only try-locks (outputs silence for a block if busy).
    juce::SpinLock playbackLock;
    std::shared_ptr<const audio::MonoAudio> playbackAudio;
    std::atomic<bool> playing{false};
    std::atomic<bool> looping{false};
    std::atomic<double> playhead{0.0};
    std::atomic<double> pendingSeek{-1.0};

    // Audio thread only.
    double readPosition = 0.0; // in source samples
    double deviceRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MelismaProcessor)
};
} // namespace melisma::plugin
