#include "melisma/core/synthesis/Voices.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <utility>

namespace melisma::synthesis
{
namespace
{
/** Deterministic value in [-1, 1] from a seed and two keys (splitmix64). */
double randomSigned (std::uint32_t seed, std::uint32_t a, std::uint32_t b)
{
    std::uint64_t x = (static_cast<std::uint64_t> (seed) << 32U) ^ (static_cast<std::uint64_t> (a) * 0x9E3779B1U) ^ b;
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
    x ^= x >> 31U;
    constexpr double scale = 1.0 / static_cast<double> (1ULL << 53U);
    return static_cast<double> (x >> 11U) * scale * 2.0 - 1.0;
}

double dbToGain (double db)
{
    return std::pow (10.0, db / 20.0);
}
} // namespace

bool VoiceSettings::operator== (const VoiceSettings& other) const
{
    const std::equal_to<> same;
    return enabled == other.enabled && type == other.type && scaleSteps == other.scaleSteps
           && same (detuneCents, other.detuneCents) && same (timingMs, other.timingMs)
           && same (formantSemitones, other.formantSemitones) && same (gainDb, other.gainDb) && same (pan, other.pan)
           && seed == other.seed;
}

VoiceStack defaultVoices()
{
    VoiceStack stack{};
    stack[0].type = VoiceType::doubleTrack;
    stack[0].pan = -0.5;
    stack[0].seed = 17;
    stack[1].type = VoiceType::harmony;
    stack[1].scaleSteps = 2;
    stack[1].detuneCents = 4.0;
    stack[1].timingMs = 10.0;
    stack[1].gainDb = -9.0;
    stack[1].pan = 0.5;
    stack[1].seed = 29;
    return stack;
}

bool anyVoiceEnabled (const VoiceStack& voices)
{
    return std::ranges::any_of (voices, [] (const VoiceSettings& v) { return v.enabled; });
}

int harmonySemitones (double midi, int steps, const music::Tuning& tuning)
{
    music::Tuning t = tuning;
    if (t.scale.type == music::ScaleType::chromatic)
    {
        t.scale.type = music::ScaleType::major;
    }
    const auto from = static_cast<int> (std::lround (t.nearestTarget (midi) - t.gridOffsetSemitones()));
    int note = from;
    const int direction = steps >= 0 ? 1 : -1;
    for (int remaining = std::abs (steps); remaining > 0;)
    {
        note += direction;
        if (t.scale.contains (note))
        {
            --remaining;
        }
    }
    return note - from;
}

model::Take makeVoiceTake (const model::Take& lead, const VoiceSettings& voice, const music::Tuning& tuning)
{
    model::Take result = lead;
    std::vector<model::Note> notes = lead.notes();
    for (auto& note : notes)
    {
        auto& e = note.edits;
        if (voice.type == VoiceType::harmony)
        {
            e.pitchOffsetCents += 100.0 * harmonySemitones (note.targetMidi(), voice.scaleSteps, tuning);
        }
        e.pitchOffsetCents += voice.detuneCents * randomSigned (voice.seed, note.id, 1);
        e.driftAmount *= 1.0 + 0.25 * randomSigned (voice.seed, note.id, 2);
        e.vibratoAmount *= 0.85 + 0.15 * randomSigned (voice.seed, note.id, 3);
        e.formantShiftSemitones += voice.formantSemitones;
    }
    result.restoreNotes (std::move (notes));
    return result;
}

audio::MonoAudio applyHumanDelay (const audio::MonoAudio& audio, const VoiceSettings& voice)
{
    if (voice.timingMs <= 0.0 || audio.empty())
    {
        return audio;
    }
    constexpr double twoPi = 2.0 * std::numbers::pi;
    const double phaseA = twoPi * randomSigned (voice.seed, 0, 4);
    const double phaseB = twoPi * randomSigned (voice.seed, 0, 5);
    const double maxDelay = voice.timingMs * 0.001 * audio.sampleRate;

    audio::MonoAudio out{std::vector<float> (audio.size(), 0.0f), audio.sampleRate};
    const auto last = static_cast<double> (audio.size() - 1);
    for (std::size_t i = 0; i < audio.size(); ++i)
    {
        const double t = static_cast<double> (i) / audio.sampleRate;
        const double wander =
            0.6 * std::sin ((twoPi * 0.23 * t) + phaseA) + 0.4 * std::sin ((twoPi * 0.61 * t) + phaseB); // [-1, 1]
        const double pos = static_cast<double> (i) - (maxDelay * (0.6 + 0.4 * wander));
        if (pos < 0.0 || pos >= last)
        {
            continue;
        }
        const auto k = static_cast<std::size_t> (pos);
        const auto frac = static_cast<float> (pos - static_cast<double> (k));
        out.samples[i] = audio.samples[k] + frac * (audio.samples[k + 1] - audio.samples[k]);
    }
    return out;
}

StereoAudio renderVoices (const model::Take& lead, const VoiceStack& voices, const music::Tuning& tuning,
                          RenderSettings settings)
{
    StereoAudio mix;
    for (const auto& voice : voices)
    {
        if (!voice.enabled)
        {
            continue;
        }
        const auto rendered = applyHumanDelay (renderTake (makeVoiceTake (lead, voice, tuning), settings), voice);
        if (mix.empty())
        {
            mix.left = audio::MonoAudio{std::vector<float> (rendered.size(), 0.0f), rendered.sampleRate};
            mix.right = mix.left;
        }
        const double pan = std::clamp (voice.pan, -1.0, 1.0);
        const auto gain = dbToGain (voice.gainDb);
        const auto gainLeft = static_cast<float> (gain * std::min (1.0, 1.0 - pan));
        const auto gainRight = static_cast<float> (gain * std::min (1.0, 1.0 + pan));
        const std::size_t n = std::min (rendered.size(), mix.left.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            mix.left.samples[i] += gainLeft * rendered.samples[i];
            mix.right.samples[i] += gainRight * rendered.samples[i];
        }
    }
    return mix;
}

VoicesJob::VoicesJob (model::Take snapshot, VoiceStack voices, music::Tuning tuning, RenderSettings settings)
    : worker (
          [this, take = std::move (snapshot), voices, tuning, settings]
          {
              result = std::make_shared<const StereoAudio> (renderVoices (take, voices, tuning, settings));
              finished.store (true); // publishes `result`
          })
{
}

std::shared_ptr<const StereoAudio> VoicesJob::takeResult()
{
    return finished.load() ? std::exchange (result, nullptr) : nullptr;
}
} // namespace melisma::synthesis
