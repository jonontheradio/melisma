#include "PluginProcessor.h"
#include "PluginEditor.h"

#include "AudioCodec.h"
#include "AudioFileLoader.h"

#include <melisma/core/model/TakeSerializer.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace melisma::plugin
{
namespace
{
constexpr double prepareAheadSeconds = 10.0;
constexpr double minCaptureSeconds = 0.25;
constexpr const char* stateType = "MELISMA";
constexpr const char* parametersType = "Parameters";

/** Linear-interpolated sample at a position (in samples); 0 outside the buffer. */
float sampleAtPosition (const audio::MonoAudio& a, double pos)
{
    if (pos < 0.0 || pos >= static_cast<double> (a.size()) - 1.0)
    {
        return 0.0f;
    }
    const auto i = static_cast<std::size_t> (pos);
    const auto frac = static_cast<float> (pos - static_cast<double> (i));
    return a.samples[i] + frac * (a.samples[i + 1] - a.samples[i]);
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout MelismaProcessor::createParameters()
{
    return {
        std::make_unique<juce::AudioParameterBool> (juce::ParameterID{"bypassEdits", 1}, "Original (A/B)", false),
        std::make_unique<juce::AudioParameterFloat> (juce::ParameterID{"mix", 1}, "Mix",
                                                     juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f),
    };
}

MelismaProcessor::MelismaProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    , apvts (*this, nullptr, juce::Identifier (parametersType), createParameters())
{
    bypassParam = apvts.getRawParameterValue ("bypassEdits");
    mixParam = apvts.getRawParameterValue ("mix");
    startTimerHz (30);
}

MelismaProcessor::~MelismaProcessor()
{
    stopTimer();
}

// ---- Loading, capture and analysis (message thread) -------------------------

juce::String MelismaProcessor::loadFile (const juce::File& file)
{
    juce::String error;
    auto loaded = adapters::loadAudioFile (file, error);
    if (!loaded)
    {
        return error;
    }
    autoCapture = false;
    originSeconds.store (0.0);
    startAnalysis (std::move (loaded->audio), file.getFileName());
    return {};
}

void MelismaProcessor::armCapture()
{
    autoCapture = true;
    if (preparedRate.load() <= 0.0)
    {
        state = CaptureState::idle; // armed as soon as the host prepares us
        return;
    }

    setPlaying (false);
    job.reset();
    renderJob.reset();
    take.reset();
    originalAudio.reset();
    renderedAudio.reset();
    renderedEdits.clear();
    renderedMap = synthesis::TimeMap{};
    voicesJob.reset();
    voicesAudio.reset();
    fileName.clear();
    publishPlayback();

    auto buffer = std::make_unique<capture::CaptureBuffer> (preparedRate.load());
    buffer->prepareAhead (hostPosition.load(), prepareAheadSeconds);
    capturePpqSet.store (false);
    {
        const juce::SpinLock::ScopedLockType lock (audioLock);
        captureBuffer = buffer.get();
    }
    captureOwned = std::move (buffer);
    state = CaptureState::armed;
}

double MelismaProcessor::capturedSeconds() const
{
    return captureOwned != nullptr ? captureOwned->capturedSeconds() : 0.0;
}

void MelismaProcessor::finishCapture()
{
    {
        const juce::SpinLock::ScopedLockType lock (audioLock);
        captureBuffer = nullptr;
    }
    const auto recorded = captureOwned->extract();
    originSeconds.store (static_cast<double> (captureOwned->originPosition()) / captureOwned->sampleRate());
    captureOwned.reset();
    autoCapture = false;
    startAnalysis (audio::resample (recorded, audio::analysisSampleRate), "Captured take");
}

void MelismaProcessor::startAnalysis (audio::MonoAudio audio, const juce::String& name)
{
    setPlaying (false);
    seek (0.0);
    renderJob.reset();
    voicesJob.reset();
    voicesAudio.reset();
    take.reset();
    originalAudio = std::make_shared<const audio::MonoAudio> (std::move (audio));
    renderedAudio = originalAudio;
    renderedMap = synthesis::TimeMap (originalAudio->durationSeconds());
    renderedEdits.clear();
    publishPlayback();

    job = std::make_unique<analysis::AnalysisJob> (*originalAudio, analysis::AnalysisSettings{});
    fileName = name;
    state = CaptureState::analysing;
}

bool MelismaProcessor::takeNewTake()
{
    return std::exchange (newTakeReady, false);
}

double MelismaProcessor::analysisProgress() const
{
    return job != nullptr ? job->progress() : -1.0;
}

// ---- Rendering --------------------------------------------------------------------

void MelismaProcessor::notifyEdited()
{
    if (take == nullptr)
    {
        return;
    }
    voicesDirty = true;
    if (renderJob != nullptr)
    {
        editedDuringRender = true; // re-render when the current job ends
        return;
    }
    startRender();
}

void MelismaProcessor::startRender()
{
    const auto range = synthesis::dirtyOutputRange (*take, renderedEdits);
    if (!range)
    {
        return;
    }
    pendingMap = synthesis::TimeMap::fromTake (*take);
    renderJob =
        std::make_unique<synthesis::RenderJob> (*take, renderedAudio, range->first, range->second, renderSettings);
    editedDuringRender = false;
}

void MelismaProcessor::setRenderAlgorithm (synthesis::Algorithm algorithm)
{
    if (algorithm == renderSettings.algorithm)
    {
        return;
    }
    renderSettings.algorithm = algorithm;
    renderedEdits.clear(); // everything edited must be rendered again with the new engine
    if (take != nullptr && renderJob == nullptr)
    {
        startRender();
    }
    else if (renderJob != nullptr)
    {
        editedDuringRender = true;
    }
}

void MelismaProcessor::setVoices (const synthesis::VoiceStack& newVoices)
{
    if (newVoices == voiceStack)
    {
        return;
    }
    voiceStack = newVoices;
    voicesDirty = true;
}

void MelismaProcessor::setTuning (const music::Tuning& newTuning)
{
    if (std::equal_to<double>{}(newTuning.referenceHz, voiceTuning.referenceHz) && newTuning.scale == voiceTuning.scale)
    {
        return;
    }
    voiceTuning = newTuning;
    voicesDirty = synthesis::anyVoiceEnabled (voiceStack) || voicesDirty;
}

void MelismaProcessor::updateVoices()
{
    if (voicesJob != nullptr && voicesJob->isFinished())
    {
        voicesAudio = voicesJob->takeResult();
        voicesJob.reset();
        publishPlayback();
    }
    if (!voicesDirty || voicesJob != nullptr || take == nullptr)
    {
        return;
    }
    voicesDirty = false;
    if (!synthesis::anyVoiceEnabled (voiceStack))
    {
        if (voicesAudio != nullptr)
        {
            voicesAudio.reset();
            publishPlayback();
        }
        return;
    }
    voicesJob = std::make_unique<synthesis::VoicesJob> (*take, voiceStack, voiceTuning, renderSettings);
}

void MelismaProcessor::setBypassEdits (bool shouldBypass)
{
    if (auto* p = apvts.getParameter ("bypassEdits"))
    {
        p->setValueNotifyingHost (shouldBypass ? 1.0f : 0.0f);
    }
}

bool MelismaProcessor::isBypassingEdits() const
{
    return bypassParam->load() > 0.5f;
}

void MelismaProcessor::publishPlayback()
{
    // Keep the internal playhead on the same musical position when timing changes.
    const double sourcePos = playbackMap.outputToSource (playhead.load());
    auto rendered = renderedAudio;
    auto original = originalAudio;
    auto extra = voicesAudio;
    {
        const juce::SpinLock::ScopedLockType lock (audioLock);
        std::swap (playRendered, rendered);
        std::swap (playOriginal, original);
        std::swap (playVoices, extra);
    }
    // `rendered` and `original` now hold the previous buffers; if they were the
    // last owners they are freed here, on the message thread.
    playbackMap = renderedMap;
    if (!hostPlaying.load())
    {
        seek (playbackMap.sourceToOutput (sourcePos));
    }
}

// ---- Background work: capture, analysis, rendering (message thread timer) ----

void MelismaProcessor::timerCallback()
{
    if (state == CaptureState::idle && autoCapture && take == nullptr && job == nullptr && preparedRate.load() > 0.0)
    {
        armCapture();
    }

    // The host changed its sample rate: the capture so far was counted at the old rate.
    if (captureOwned != nullptr && std::abs (captureOwned->sampleRate() - preparedRate.load()) > 1.0e-6)
    {
        if (state == CaptureState::recording && captureOwned->capturedSeconds() >= minCaptureSeconds)
        {
            finishCapture(); // keep what was recorded (it carries its own rate)
        }
        else
        {
            armCapture();
        }
    }

    if (captureOwned != nullptr)
    {
        captureOwned->prepareAhead (hostPosition.load(), prepareAheadSeconds);
        if (state == CaptureState::armed && captureOwned->hasAudio())
        {
            state = CaptureState::recording;
        }
        if (state == CaptureState::recording && !hostPlaying.load())
        {
            if (captureOwned->capturedSeconds() >= minCaptureSeconds)
            {
                finishCapture();
            }
            else
            {
                armCapture(); // too short (a click on play/stop): wait for a real take
            }
        }
    }

    if (job != nullptr && job->isFinished())
    {
        auto result = job->takeResult();
        job.reset();
        if (result)
        {
            take = std::make_unique<model::Take> (std::move (*result));
            // An unedited take renders exactly to its source: nothing to render yet.
            renderedEdits = synthesis::captureEdits (*take);
            renderedMap = synthesis::TimeMap::fromTake (*take);
            publishPlayback();
            state = CaptureState::ready;
            newTakeReady = true;
            voicesDirty = true;
        }
    }

    if (renderJob != nullptr && renderJob->isFinished())
    {
        renderedAudio = renderJob->takeResult();
        renderedEdits = renderJob->renderedEdits();
        renderedMap = pendingMap;
        renderJob.reset();
        publishPlayback();
        if (editedDuringRender)
        {
            startRender();
        }
    }

    updateVoices();
}

// ---- Transport -----------------------------------------------------------------

void MelismaProcessor::setPlaying (bool shouldPlay)
{
    playing.store (shouldPlay);
}

void MelismaProcessor::seek (double seconds)
{
    pendingSeek.store (std::max (0.0, seconds));
    playhead.store (std::max (0.0, seconds));
}

MelismaProcessor::TempoInfo MelismaProcessor::tempo() const
{
    return {hostBpm.load(), hostNumerator.load(), hostDenominator.load(), capturePpq.load(), captureBarPpq.load()};
}

// ---- Audio ----------------------------------------------------------------------

void MelismaProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    deviceRate = sampleRate;
    monoScratch.assign (static_cast<std::size_t> (std::max (1, maximumExpectedSamplesPerBlock)), 0.0f);
    preparedRate.store (sampleRate);
}

void MelismaProcessor::releaseResources() {}

bool MelismaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    // Mono or stereo, and the same layout in and out (vocals are usually mono tracks).
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
    {
        return false;
    }

    return layouts.getMainInputChannelSet() == out;
}

void MelismaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numInputs = getTotalNumInputChannels();
    for (auto ch = numInputs; ch < getTotalNumOutputChannels(); ++ch)
    {
        buffer.clear (ch, 0, numSamples);
    }

    // ---- Host transport and tempo ----
    bool isHostPlaying = false;
    bool hasTimeline = false;
    std::int64_t position = 0;
    std::optional<double> ppq;
    std::optional<double> barStart;
    if (const auto* head = getPlayHead())
    {
        if (const auto info = head->getPosition())
        {
            isHostPlaying = info->getIsPlaying();
            if (const auto samples = info->getTimeInSamples())
            {
                position = *samples;
                hasTimeline = true;
            }
            if (const auto bpm = info->getBpm())
            {
                hostBpm.store (*bpm);
            }
            if (const auto sig = info->getTimeSignature())
            {
                hostNumerator.store (sig->numerator);
                hostDenominator.store (sig->denominator);
            }
            if (const auto v = info->getPpqPosition())
            {
                ppq = *v;
            }
            if (const auto v = info->getPpqPositionOfLastBarStart())
            {
                barStart = *v;
            }
        }
    }
    hostPlaying.store (isHostPlaying && hasTimeline);
    hostPosition.store (position);

    const juce::SpinLock::ScopedTryLockType lock (audioLock);
    if (!lock.isLocked())
    {
        return; // the message thread is swapping buffers: pass through this block
    }

    // ---- Capture: record the input, let it through ----
    if (captureBuffer != nullptr)
    {
        if (isHostPlaying && hasTimeline && numInputs > 0)
        {
            const float gain = 1.0f / static_cast<float> (numInputs);
            for (int start = 0; start < numSamples; start += static_cast<int> (monoScratch.size()))
            {
                const int n = std::min (numSamples - start, static_cast<int> (monoScratch.size()));
                for (int i = 0; i < n; ++i)
                {
                    float sum = 0.0f;
                    for (int ch = 0; ch < numInputs; ++ch)
                    {
                        sum += buffer.getSample (ch, start + i);
                    }
                    monoScratch[static_cast<std::size_t> (i)] = sum * gain;
                }
                captureBuffer->write (position + start, monoScratch.data(), static_cast<std::size_t> (n));
            }
            if (!capturePpqSet.load() && ppq)
            {
                capturePpq.store (*ppq);
                captureBarPpq.store (barStart.value_or (*ppq));
                capturePpqSet.store (true);
            }
        }
        return;
    }

    const bool bypass = bypassParam->load() > 0.5f;
    const audio::MonoAudio* main = bypass ? playOriginal.get() : playRendered.get();
    if (main == nullptr || main->empty())
    {
        return; // nothing loaded: transparent pass-through
    }
    const audio::MonoAudio* original = playOriginal.get();
    const float mix = bypass ? 1.0f : mixParam->load();
    // Both buffers share the analysis sample rate, so one position serves both.
    const auto valueAtPosition = [main, original, mix] (double pos)
    {
        const float edited = sampleAtPosition (*main, pos);
        return mix >= 1.0f || original == nullptr ? edited
                                                  : mix * edited + (1.0f - mix) * sampleAtPosition (*original, pos);
    };

    // Extra voices (only when they match the render's timeline).
    const synthesis::StereoAudio* extra = bypass ? nullptr : playVoices.get();
    if (extra != nullptr && extra->left.size() != main->size())
    {
        extra = nullptr; // rendered for an older timeline: wait for the new one
    }
    const int numChannels = buffer.getNumChannels();
    const auto writeFrame = [&buffer, &valueAtPosition, extra, mix, numChannels] (int index, double pos)
    {
        const float v = valueAtPosition (pos);
        if (extra == nullptr)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                buffer.setSample (ch, index, v);
            }
            return;
        }
        const float left = mix * sampleAtPosition (extra->left, pos);
        const float right = mix * sampleAtPosition (extra->right, pos);
        if (numChannels == 1)
        {
            buffer.setSample (0, index, v + 0.5f * (left + right));
            return;
        }
        for (int ch = 0; ch < numChannels; ++ch)
        {
            buffer.setSample (ch, index, v + (ch % 2 == 0 ? left : right));
        }
    };

    // ---- The host drives playback: play the take where it lies on the timeline ----
    if (isHostPlaying && hasTimeline)
    {
        const double start = static_cast<double> (position) / deviceRate - originSeconds.load();
        const double duration = main->durationSeconds();
        for (int i = 0; i < numSamples; ++i)
        {
            const double t = start + static_cast<double> (i) / deviceRate;
            if (t < 0.0 || t >= duration)
            {
                continue; // outside the take: the track's own audio goes through
            }
            writeFrame (i, t * main->sampleRate);
        }
        playhead.store (start + static_cast<double> (numSamples) / deviceRate);
        return;
    }

    // ---- Internal transport (standalone / preview) ----
    if (const double seekTo = pendingSeek.exchange (-1.0); seekTo >= 0.0)
    {
        readPosition = seekTo * main->sampleRate;
    }
    buffer.clear();
    if (!playing.load())
    {
        return;
    }

    const double step = main->sampleRate / deviceRate;
    const auto length = static_cast<double> (main->size());
    for (int i = 0; i < numSamples; ++i)
    {
        if (readPosition >= length - 1.0)
        {
            if (!looping.load())
            {
                playing.store (false);
                readPosition = 0.0;
                break;
            }
            readPosition = 0.0;
        }
        writeFrame (i, readPosition);
        readPosition += step;
    }
    playhead.store (readPosition / main->sampleRate);
}

// ---- Editor and state ---------------------------------------------------------

const juce::String MelismaProcessor::getName() const
{
    return JucePlugin_Name;
}

juce::AudioProcessorEditor* MelismaProcessor::createEditor()
{
    return new MelismaEditor (*this);
}

void MelismaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree tree{juce::Identifier (stateType)};
    tree.setProperty ("version", 1, nullptr);
    tree.appendChild (apvts.copyState(), nullptr);
    tree.appendChild (settings.createCopy(), nullptr);
    tree.setProperty ("algorithm", static_cast<int> (renderSettings.algorithm), nullptr);
    tree.appendChild (voicesState(), nullptr);

    if (take != nullptr && originalAudio != nullptr)
    {
        tree.setProperty ("name", fileName, nullptr);
        tree.setProperty ("origin", originSeconds.load(), nullptr);
        tree.setProperty ("ppq", capturePpq.load(), nullptr);
        tree.setProperty ("barPpq", captureBarPpq.load(), nullptr);
        tree.setProperty ("audio", adapters::encodeFlac (*originalAudio), nullptr);
        const auto analysisBytes = model::serializeAnalysis (*take);
        tree.setProperty ("analysis", juce::MemoryBlock (analysisBytes.data(), analysisBytes.size()), nullptr);
    }

    juce::MemoryOutputStream stream (destData, false);
    tree.writeToStream (stream);
}

void MelismaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto tree = juce::ValueTree::readFromData (data, static_cast<std::size_t> (sizeInBytes));
    if (!tree.isValid() || !tree.hasType (juce::Identifier (stateType)))
    {
        return;
    }
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        restoreState (tree);
        return;
    }
    // Some hosts restore state from another thread: apply it on the message thread.
    juce::MessageManager::callAsync (
        [safe = juce::WeakReference<MelismaProcessor> (this), tree]
        {
            if (safe != nullptr)
            {
                safe->restoreState (tree);
            }
        });
}

juce::ValueTree MelismaProcessor::voicesState() const
{
    juce::ValueTree node{"Voices"};
    node.setProperty ("root", voiceTuning.scale.root, nullptr);
    node.setProperty ("scale", static_cast<int> (voiceTuning.scale.type), nullptr);
    node.setProperty ("mask", static_cast<int> (voiceTuning.scale.customMask), nullptr);
    node.setProperty ("referenceHz", voiceTuning.referenceHz, nullptr);
    for (const auto& v : voiceStack)
    {
        juce::ValueTree voice{"Voice"};
        voice.setProperty ("enabled", v.enabled, nullptr);
        voice.setProperty ("type", static_cast<int> (v.type), nullptr);
        voice.setProperty ("steps", v.scaleSteps, nullptr);
        voice.setProperty ("detune", v.detuneCents, nullptr);
        voice.setProperty ("timing", v.timingMs, nullptr);
        voice.setProperty ("formant", v.formantSemitones, nullptr);
        voice.setProperty ("gain", v.gainDb, nullptr);
        voice.setProperty ("pan", v.pan, nullptr);
        voice.setProperty ("seed", static_cast<int> (v.seed), nullptr);
        node.appendChild (voice, nullptr);
    }
    return node;
}

void MelismaProcessor::restoreVoices (const juce::ValueTree& node)
{
    if (!node.isValid())
    {
        return;
    }
    music::Tuning t;
    t.scale.root = std::clamp (static_cast<int> (node.getProperty ("root", 0)), 0, 11);
    t.scale.type = static_cast<music::ScaleType> (
        std::clamp (static_cast<int> (node.getProperty ("scale", 0)), 0, static_cast<int> (music::ScaleType::custom)));
    t.scale.customMask =
        static_cast<std::uint16_t> (std::clamp (static_cast<int> (node.getProperty ("mask", 0xFFF)), 0, 0xFFF));
    t.referenceHz = node.getProperty ("referenceHz", 440.0);
    voiceTuning = t;

    auto stack = synthesis::defaultVoices();
    for (std::size_t i = 0; i < stack.size() && std::cmp_less (i, node.getNumChildren()); ++i)
    {
        const auto voice = node.getChild (static_cast<int> (i));
        auto& v = stack[i];
        v.enabled = voice.getProperty ("enabled", v.enabled);
        v.type = static_cast<int> (voice.getProperty ("type", 0)) == static_cast<int> (synthesis::VoiceType::harmony)
                     ? synthesis::VoiceType::harmony
                     : synthesis::VoiceType::doubleTrack;
        v.scaleSteps = std::clamp (static_cast<int> (voice.getProperty ("steps", v.scaleSteps)), -14, 14);
        v.detuneCents = voice.getProperty ("detune", v.detuneCents);
        v.timingMs = voice.getProperty ("timing", v.timingMs);
        v.formantSemitones = voice.getProperty ("formant", v.formantSemitones);
        v.gainDb = voice.getProperty ("gain", v.gainDb);
        v.pan = std::clamp (static_cast<double> (voice.getProperty ("pan", v.pan)), -1.0, 1.0);
        v.seed = static_cast<std::uint32_t> (static_cast<int> (voice.getProperty ("seed", static_cast<int> (v.seed))));
    }
    voiceStack = stack;
    voicesDirty = true;
}

void MelismaProcessor::restoreState (const juce::ValueTree& tree)
{
    if (const auto params = tree.getChildWithName (juce::Identifier (parametersType)); params.isValid())
    {
        apvts.replaceState (params);
    }
    if (const auto saved = tree.getChildWithName (settings.getType()); saved.isValid())
    {
        settings.copyPropertiesAndChildrenFrom (saved, nullptr);
    }

    renderSettings.algorithm =
        static_cast<int> (tree.getProperty ("algorithm", 0)) == static_cast<int> (synthesis::Algorithm::vocoder)
            ? synthesis::Algorithm::vocoder
            : synthesis::Algorithm::psola;
    restoreVoices (tree.getChildWithName ("Voices"));

    const auto* audioBlock = tree.getProperty ("audio").getBinaryData();
    if (audioBlock == nullptr)
    {
        return; // saved without a take: keep capturing as usual
    }
    auto audio = adapters::decodeFlac (*audioBlock);
    if (!audio)
    {
        return;
    }

    // Stop any capture in progress.
    {
        const juce::SpinLock::ScopedLockType lock (audioLock);
        captureBuffer = nullptr;
    }
    captureOwned.reset();
    autoCapture = false;
    originSeconds.store (static_cast<double> (tree.getProperty ("origin", 0.0)));
    capturePpq.store (static_cast<double> (tree.getProperty ("ppq", 0.0)));
    captureBarPpq.store (static_cast<double> (tree.getProperty ("barPpq", 0.0)));
    const auto name = tree.getProperty ("name").toString();

    std::optional<model::Take> restored;
    if (const auto* analysisBlock = tree.getProperty ("analysis").getBinaryData())
    {
        const std::span<const std::uint8_t> bytes (static_cast<const std::uint8_t*> (analysisBlock->getData()),
                                                   analysisBlock->getSize());
        restored = model::deserializeAnalysis (bytes, *audio);
    }
    if (!restored)
    {
        startAnalysis (std::move (*audio), name); // analysis missing or from another version: redo it
        return;
    }

    job.reset();
    renderJob.reset();
    voicesJob.reset();
    voicesAudio.reset();
    originalAudio = std::make_shared<const audio::MonoAudio> (std::move (*audio));
    renderedAudio = originalAudio;
    renderedMap = synthesis::TimeMap (originalAudio->durationSeconds());
    renderedEdits.clear(); // nothing rendered yet: the first render covers every edit
    take = std::make_unique<model::Take> (std::move (*restored));
    fileName = name;
    publishPlayback();
    state = CaptureState::ready;
    newTakeReady = true;
    if (!take->isUnedited())
    {
        startRender();
    }
    else
    {
        renderedEdits = synthesis::captureEdits (*take);
        renderedMap = synthesis::TimeMap::fromTake (*take);
    }
}
} // namespace melisma::plugin

// Entry point JUCE uses to create the plugin instance.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new melisma::plugin::MelismaProcessor();
}
