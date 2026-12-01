// melisma-bench: per-stage timings (use a Release build).
//
//   melisma-bench voice.wav [repeats]
#include "AudioFileLoader.h"

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/RenderJob.h>
#include <melisma/core/synthesis/Renderer.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <iostream>
#include <span>
#include <vector>

namespace
{
template <typename F>
double timeIt (int repeats, F&& f)
{
    double best = 1e30;
    for (int r = 0; r < repeats; ++r)
    {
        const auto t0 = std::chrono::steady_clock::now();
        f();
        best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
    }
    return best;
}

void report (const char* stage, double seconds, double audioSeconds)
{
    std::cout << juce::String (stage).paddedRight (' ', 28) << juce::String (seconds * 1000.0, 1).paddedLeft (' ', 9)
              << " ms   (" << juce::String (static_cast<int> (audioSeconds / seconds)) << "x real time)\n";
}
} // namespace

static int run (const std::vector<juce::String>& args)
{
    using namespace melisma;
    if (args.size() < 2)
    {
        std::cerr << "usage: melisma-bench <audio> [repeats]\n";
        return 2;
    }
    const int repeats = args.size() > 2 ? std::max (1, args[2].getIntValue()) : 3;

    juce::String error;
    auto loaded = adapters::loadAudioFile (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]), error);
    if (!loaded)
    {
        std::cerr << error << '\n';
        return 1;
    }
    const auto& audio = loaded->audio;
    const double length = audio.durationSeconds();
    std::cout << args[1] << ": " << juce::String (length, 1) << " s, best of " << repeats << "\n\n";

    analysis::PitchTrack track;
    report ("pitch (YIN)", timeIt (repeats, [&] { track = analysis::detectPitchYin (audio); }), length);
    report ("pitch (pYIN)", timeIt (repeats, [&] { track = analysis::detectPitchPyin (audio); }), length);
    std::vector<analysis::FrameClass> classes;
    analysis::VoicingSettings voicing;
    voicing.minConfidence = 0.0;
    report ("voicing", timeIt (repeats, [&] { classes = analysis::classifyFrames (audio, track, voicing); }), length);
    std::vector<double> onsets;
    report ("onsets", timeIt (repeats, [&] { onsets = analysis::detectOnsets (audio, track); }), length);
    std::vector<model::Note> notes;
    report ("segmentation", timeIt (repeats, [&] { notes = analysis::segmentNotes (track, classes, {}, onsets); }),
            length);
    analysis::PitchMarks marks;
    report ("pitch marks", timeIt (repeats, [&] { marks = analysis::detectPitchMarks (audio, track, classes); }),
            length);

    model::Take take (audio, track);
    take.setNotes (notes);
    take.setPitchMarks (marks);
    std::cout << "\n" << take.notes().size() << " notes\n\n";

    report ("frame changes", timeIt (repeats, [&] { (void) synthesis::computeFrameChanges (take); }), length);
    report ("renderer setup", timeIt (repeats, [&] { const synthesis::Renderer r (take); }), length);
    report ("render, unedited", timeIt (repeats, [&] { (void) synthesis::renderTake (take); }), length);
    for (const auto& n : take.notes())
    {
        take.findNote (n.id)->edits.pitchOffsetCents = 100.0 * (std::round (n.detectedMidi) - n.detectedMidi) + 150.0;
    }
    audio::MonoAudio full;
    report ("render, every note edited", timeIt (repeats, [&] { full = synthesis::renderTake (take); }), length);

    const auto before = synthesis::captureEdits (take);
    take.findNote (take.notes()[take.notes().size() / 2].id)->edits.pitchOffsetCents += 100.0;
    const auto range = synthesis::dirtyOutputRange (take, before);
    report ("render, one note changed",
            timeIt (repeats, [&] { (void) synthesis::renderIncremental (take, &full, range->first, range->second); }),
            length);
    return 0;
}

int main (int argc, char* argv[])
{
    try
    {
        const std::span<char*> raw (argv, static_cast<std::size_t> (argc));
        return run ({raw.begin(), raw.end()});
    }
    catch (const std::exception& e)
    {
        std::cerr << "error: " << e.what() << '\n';
    }
    return 1;
}
