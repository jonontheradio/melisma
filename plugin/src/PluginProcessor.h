#pragma once

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/audio/MonoAudio.h>
#include <melisma/core/capture/CaptureBuffer.h>
#include <melisma/core/model/Take.h>
#include <melisma/core/synthesis/RenderJob.h>
#include <melisma/core/synthesis/TimeMap.h>
#include <melisma/core/synthesis/Voices.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>
#include <memory>

namespace melisma::plugin
{
/** Melisma's audio processor.

    In a DAW (capture mode, like Melodyne's "transfer"):
      1. With no take, Melisma is armed: when the host plays, it records the
         track's input, indexed by the host's timeline (input is monitored).
      2. When the host stops, the recording is analysed in the background.
      3. From then on, while the host plays, Melisma outputs its edited render
         at the host's position. Outside the take it passes the track through.
    Outside a DAW (standalone) a file can be opened and played with Melisma's
    own transport.

    After every edit the take is re-rendered in the background (only the
    changed region) and playback switches buffers without blocking or
    allocating on the audio thread. The take, its analysis and its edits are
    saved in the host's project. Background work is driven by a message-thread
    timer owned by the processor, so it runs with the editor closed. */
class MelismaProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    enum class CaptureState : std::uint8_t
    {
        idle,      // nothing loaded and not armed
        armed,     // waiting for the host to play
        recording, // host playing, input being captured
        analysing, // a take is being analysed
        ready,     // a take is loaded
    };

    MelismaProcessor();
    ~MelismaProcessor() override;

    // ---- Message-thread API used by the editor ----
    juce::String loadFile (const juce::File& file);
    juce::String loadedFileName() const { return fileName; }

    /** Discards the current take and records a new one on the next play. */
    void armCapture();
    CaptureState captureState() const { return state; }
    double capturedSeconds() const;
    /** Where the take starts on the host's timeline (seconds). */
    double takeOriginSeconds() const { return originSeconds.load(); }

    /** True once when a new take is ready (the editor then shows it). */
    bool takeNewTake();
    double analysisProgress() const;
    model::Take* currentTake() { return take.get(); }

    void notifyEdited();
    bool isRendering() const { return renderJob != nullptr; }
    std::shared_ptr<const audio::MonoAudio> currentRender() const { return renderedAudio; }

    /** Resynthesis engine for the whole take (re-renders everything). */
    void setRenderAlgorithm (synthesis::Algorithm algorithm);
    synthesis::Algorithm renderAlgorithm() const { return renderSettings.algorithm; }

    /** Extra voices (doubles and harmonies) generated from the take. They are
        rendered in the background after every edit and mixed in stereo. */
    void setVoices (const synthesis::VoiceStack& newVoices);
    const synthesis::VoiceStack& voices() const { return voiceStack; }
    /** Key and reference the harmonies follow (set by the editor). */
    void setTuning (const music::Tuning& newTuning);
    const music::Tuning& tuning() const { return voiceTuning; }
    bool isRenderingVoices() const { return voicesJob != nullptr; }

    void setBypassEdits (bool shouldBypass);
    bool isBypassingEdits() const;

    double outputToSourceSeconds (double outputSeconds) const
    {
        return isBypassingEdits() ? outputSeconds : playbackMap.outputToSource (outputSeconds);
    }
    double sourceToOutputSeconds (double sourceSeconds) const
    {
        return isBypassingEdits() ? sourceSeconds : playbackMap.sourceToOutput (sourceSeconds);
    }

    // Internal transport (standalone / preview).
    void setPlaying (bool shouldPlay);
    bool isPlaying() const { return playing.load(); }
    void setLooping (bool shouldLoop) { looping.store (shouldLoop); }
    bool isLooping() const { return looping.load(); }
    void seek (double seconds);
    /** Playback position in the render's timeline (seconds), from the host
        when it drives playback, else from the internal transport. */
    double playheadSeconds() const { return playhead.load(); }

    /** Host tempo info (valid() false when the host gives none). */
    struct TempoInfo
    {
        double bpm = 0.0;
        int numerator = 4;
        int denominator = 4;
        double ppqAtTakeStart = 0.0; // quarter notes at the take's origin
        double barStartPpq = 0.0;    // quarter notes of the bar containing the origin
        bool valid() const { return bpm > 0.0; }
    };
    TempoInfo tempo() const;
    bool isHostPlaying() const { return hostPlaying.load(); }

    /** Editor settings stored with the project (window size, key, snap...). */
    juce::ValueTree& editorSettings() { return settings; }

    juce::AudioProcessorValueTreeState& parameters() { return apvts; }

    // For tests: runs one round of background work (normally the timer does).
    void runBackgroundTasks() { timerCallback(); }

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
    void timerCallback() override;
    void startAnalysis (audio::MonoAudio audio, const juce::String& name);
    void finishCapture();
    void startRender();
    void publishPlayback();
    void restoreState (const juce::ValueTree& tree);
    void updateVoices();
    juce::ValueTree voicesState() const;
    void restoreVoices (const juce::ValueTree& node);

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters();

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* mixParam = nullptr;
    juce::ValueTree settings{"EditorSettings"};

    // ---- Message thread ----
    std::unique_ptr<model::Take> take;
    std::unique_ptr<analysis::AnalysisJob> job;
    juce::String fileName;
    CaptureState state = CaptureState::idle;
    bool newTakeReady = false;
    bool autoCapture = true;
    std::shared_ptr<const audio::MonoAudio> originalAudio;
    std::shared_ptr<const audio::MonoAudio> renderedAudio;
    synthesis::EditState renderedEdits;
    synthesis::TimeMap renderedMap;
    synthesis::TimeMap pendingMap;
    synthesis::TimeMap playbackMap;
    std::unique_ptr<synthesis::RenderJob> renderJob;
    synthesis::RenderSettings renderSettings;
    bool editedDuringRender = false;
    std::unique_ptr<capture::CaptureBuffer> captureOwned;
    synthesis::VoiceStack voiceStack = synthesis::defaultVoices();
    music::Tuning voiceTuning;
    std::unique_ptr<synthesis::VoicesJob> voicesJob;
    std::shared_ptr<const synthesis::StereoAudio> voicesAudio;
    bool voicesDirty = false;

    // ---- Shared with the audio thread (pointers swapped under the lock) ----
    juce::SpinLock audioLock;
    std::shared_ptr<const audio::MonoAudio> playRendered;
    std::shared_ptr<const audio::MonoAudio> playOriginal;
    std::shared_ptr<const synthesis::StereoAudio> playVoices;
    capture::CaptureBuffer* captureBuffer = nullptr;
    std::atomic<bool> playing{false};
    std::atomic<bool> looping{false};
    std::atomic<double> playhead{0.0};
    std::atomic<double> pendingSeek{-1.0};
    std::atomic<double> originSeconds{0.0};
    std::atomic<bool> hostPlaying{false};
    std::atomic<std::int64_t> hostPosition{0};
    std::atomic<double> hostBpm{0.0};
    std::atomic<int> hostNumerator{4};
    std::atomic<int> hostDenominator{4};
    std::atomic<double> capturePpq{0.0};
    std::atomic<double> captureBarPpq{0.0};
    std::atomic<bool> capturePpqSet{false};
    std::atomic<double> preparedRate{0.0};

    // ---- Audio thread only ----
    double readPosition = 0.0; // internal transport, in source samples
    double deviceRate = 44100.0;
    std::vector<float> monoScratch;

    JUCE_DECLARE_WEAK_REFERENCEABLE (MelismaProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MelismaProcessor)
};
} // namespace melisma::plugin
