// melisma-render: resynthesise a file with edits applied to every note.
//
//   melisma-render in.wav out.wav --snap               # every note to the nearest semitone
//   melisma-render in.wav out.wav --transpose 300      # every note +300 cents
//   melisma-render in.wav out.wav --stretch 1.25       # every note 25% longer
//   options can be combined; add --float for 32-bit float output (default 24-bit)
#include "AudioFileLoader.h"
#include "AudioFileWriter.h"

#include <melisma/core/analysis/Analysis.h>
#include <melisma/core/synthesis/Renderer.h>

#include <juce_core/juce_core.h>

#include <chrono>
#include <cmath>
#include <exception>
#include <iostream>
#include <span>
#include <vector>

namespace
{
int usage()
{
    std::cerr << "usage: melisma-render <in> <out.wav> [--snap] [--transpose CENTS] [--stretch FACTOR] [--float]\n";
    return 2;
}

double secondsSince (std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
}
} // namespace

static int run (const std::vector<juce::String>& args)
{
    if (args.size() < 3)
    {
        return usage();
    }
    bool snap = false;
    bool floatOutput = false;
    double transpose = 0.0;
    double stretch = 1.0;
    for (std::size_t i = 3; i < args.size(); ++i)
    {
        if (args[i] == "--snap")
        {
            snap = true;
        }
        else if (args[i] == "--float")
        {
            floatOutput = true;
        }
        else if ((args[i] == "--transpose" || args[i] == "--stretch") && i + 1 < args.size())
        {
            (args[i] == "--transpose" ? transpose : stretch) = args[i + 1].getDoubleValue();
            ++i;
        }
        else
        {
            return usage();
        }
    }
    if (stretch <= 0.0)
    {
        return usage();
    }

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    juce::String error;
    auto loaded = melisma::adapters::loadAudioFile (cwd.getChildFile (args[1]), error);
    if (!loaded)
    {
        std::cerr << error << '\n';
        return 1;
    }

    auto t0 = std::chrono::steady_clock::now();
    auto take = melisma::analysis::analyseTake (std::move (loaded->audio));
    if (!take)
    {
        return 1;
    }
    const double analysisTime = secondsSince (t0);

    // Longer notes push the following ones later (see synthesis::TimeMap).
    for (const auto& n : take->notes())
    {
        auto& e = take->findNote (n.id)->edits;
        if (snap)
        {
            e.pitchOffsetCents = 100.0 * (std::round (n.detectedMidi) - n.detectedMidi);
        }
        e.pitchOffsetCents += transpose;
        e.timeStretch = stretch;
    }

    t0 = std::chrono::steady_clock::now();
    const auto out = melisma::synthesis::renderTake (*take);
    const double renderTime = secondsSince (t0);

    const auto outFile = cwd.getChildFile (args[2]);
    error = melisma::adapters::writeWavFile (out, outFile, floatOutput ? 32 : 24);
    if (error.isNotEmpty())
    {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << take->notes().size() << " notes, " << juce::String (take->source().durationSeconds(), 2) << " s in -> "
              << juce::String (out.durationSeconds(), 2) << " s out\n"
              << "analysis " << juce::String (analysisTime, 2) << " s, render " << juce::String (renderTime, 2)
              << " s\nWrote " << outFile.getFullPathName() << '\n';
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
