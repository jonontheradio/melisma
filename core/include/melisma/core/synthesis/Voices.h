#pragma once

#include "melisma/core/audio/MonoAudio.h"
#include "melisma/core/model/Take.h"
#include "melisma/core/music/Scale.h"
#include "melisma/core/synthesis/Renderer.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <thread>
#include <vector>

namespace melisma::synthesis
{
/** What an extra voice sings. */
enum class VoiceType : std::uint8_t
{
    doubleTrack, // the same melody, slightly detuned and late (a "double")
    harmony,     // the melody moved a number of scale steps (a third, a fifth...)
};

/** One extra voice generated from the take. */
struct VoiceSettings
{
    bool enabled = false;
    VoiceType type = VoiceType::doubleTrack;
    int scaleSteps = 2;            // harmony: +2 = third above, -2 = third below, +4 = fifth, +7 = octave
    double detuneCents = 8.0;      // random pitch offset per note, up to this many cents
    double timingMs = 18.0;        // delay behind the lead, wandering slowly between 20 % and 100 %
    double formantSemitones = 0.0; // timbre of the voice
    double gainDb = -6.0;
    double pan = 0.0; // -1 = left ... +1 = right
    std::uint32_t seed = 1;

    /** Exact comparison (settings are only ever copied, never computed). */
    bool operator== (const VoiceSettings& other) const;
};

/** The voices a take can have (a typical stack: one double plus one harmony). */
constexpr std::size_t maxVoices = 2;
using VoiceStack = std::array<VoiceSettings, maxVoices>;

/** Default stack: a double panned left and a third above panned right, both off. */
VoiceStack defaultVoices();

bool anyVoiceEnabled (const VoiceStack& voices);

/** Semitones from `midi` (rounded to the nearest in-scale note of the tuning)
    to the note `steps` scale degrees away. With a chromatic scale the major
    scale on the tuning's root is used, so "a third" is still a third. */
int harmonySemitones (double midi, int steps, const music::Tuning& tuning);

/** The take a voice sings: the lead's notes (same timing, so the same output
    timeline) with their pitch moved and humanised. */
model::Take makeVoiceTake (const model::Take& lead, const VoiceSettings& voice, const music::Tuning& tuning);

/** Delays `audio` by the voice's slowly wandering delay (doubles sound
    natural when they are never exactly locked to the lead). */
audio::MonoAudio applyHumanDelay (const audio::MonoAudio& audio, const VoiceSettings& voice);

/** The enabled voices rendered, delayed, scaled and panned, summed into a
    stereo pair the length of the lead's render. */
struct StereoAudio
{
    audio::MonoAudio left;
    audio::MonoAudio right;
    bool empty() const { return left.empty(); }
};

StereoAudio renderVoices (const model::Take& lead, const VoiceStack& voices, const music::Tuning& tuning,
                          RenderSettings settings = {});

/** Runs renderVoices on a background thread on its own copy of the take.
    Destroying it waits for the thread. */
class VoicesJob
{
public:
    VoicesJob (model::Take snapshot, VoiceStack voices, music::Tuning tuning, RenderSettings settings = {});
    ~VoicesJob() = default;

    VoicesJob (const VoicesJob&) = delete;
    VoicesJob& operator= (const VoicesJob&) = delete;
    VoicesJob (VoicesJob&&) = delete;
    VoicesJob& operator= (VoicesJob&&) = delete;

    bool isFinished() const { return finished.load(); }
    /** The mix once finished (nullptr before). */
    std::shared_ptr<const StereoAudio> takeResult();

private:
    std::shared_ptr<const StereoAudio> result;
    std::atomic<bool> finished{false};
    std::jthread worker; // last: starts after the members above exist
};
} // namespace melisma::synthesis
