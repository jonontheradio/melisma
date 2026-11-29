#include "melisma/core/music/Scale.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace melisma::music
{
namespace
{
int pitchClassOf (int midi)
{
    return ((midi % 12) + 12) % 12;
}

std::uint16_t maskOf (std::initializer_list<int> degrees)
{
    std::uint16_t m = 0;
    for (const int d : degrees)
    {
        m = static_cast<std::uint16_t> (m | (1U << static_cast<unsigned> (d)));
    }
    return m;
}

/** Pearson correlation between two 12-element profiles. */
double correlation (const std::array<double, 12>& a, const std::array<double, 12>& b)
{
    const double ma = std::accumulate (a.begin(), a.end(), 0.0) / 12.0;
    const double mb = std::accumulate (b.begin(), b.end(), 0.0) / 12.0;
    double num = 0.0;
    double da = 0.0;
    double db = 0.0;
    for (std::size_t i = 0; i < 12; ++i)
    {
        num += (a[i] - ma) * (b[i] - mb);
        da += (a[i] - ma) * (a[i] - ma);
        db += (b[i] - mb) * (b[i] - mb);
    }
    return da > 0.0 && db > 0.0 ? num / std::sqrt (da * db) : 0.0;
}
} // namespace

const std::vector<std::pair<ScaleType, std::string>>& scaleTypes()
{
    static const std::vector<std::pair<ScaleType, std::string>> types = {
        {ScaleType::chromatic, "chromatic"},
        {ScaleType::major, "major"},
        {ScaleType::naturalMinor, "minor"},
        {ScaleType::harmonicMinor, "harmonic minor"},
        {ScaleType::melodicMinor, "melodic minor"},
        {ScaleType::dorian, "dorian"},
        {ScaleType::phrygian, "phrygian"},
        {ScaleType::lydian, "lydian"},
        {ScaleType::mixolydian, "mixolydian"},
        {ScaleType::locrian, "locrian"},
        {ScaleType::majorPentatonic, "major pentatonic"},
        {ScaleType::minorPentatonic, "minor pentatonic"},
        {ScaleType::blues, "blues"},
        {ScaleType::custom, "custom"},
    };
    return types;
}

std::uint16_t Scale::mask() const
{
    switch (type)
    {
        case ScaleType::chromatic:
            return 0xFFF;
        case ScaleType::major:
            return maskOf ({0, 2, 4, 5, 7, 9, 11});
        case ScaleType::naturalMinor:
            return maskOf ({0, 2, 3, 5, 7, 8, 10});
        case ScaleType::harmonicMinor:
            return maskOf ({0, 2, 3, 5, 7, 8, 11});
        case ScaleType::melodicMinor:
            return maskOf ({0, 2, 3, 5, 7, 9, 11});
        case ScaleType::dorian:
            return maskOf ({0, 2, 3, 5, 7, 9, 10});
        case ScaleType::phrygian:
            return maskOf ({0, 1, 3, 5, 7, 8, 10});
        case ScaleType::lydian:
            return maskOf ({0, 2, 4, 6, 7, 9, 11});
        case ScaleType::mixolydian:
            return maskOf ({0, 2, 4, 5, 7, 9, 10});
        case ScaleType::locrian:
            return maskOf ({0, 1, 3, 5, 6, 8, 10});
        case ScaleType::majorPentatonic:
            return maskOf ({0, 2, 4, 7, 9});
        case ScaleType::minorPentatonic:
            return maskOf ({0, 3, 5, 7, 10});
        case ScaleType::blues:
            return maskOf ({0, 3, 5, 6, 7, 10});
        case ScaleType::custom:
            return customMask == 0 ? std::uint16_t{0xFFF}
                                   : static_cast<std::uint16_t> (static_cast<unsigned> (customMask) & 0xFFFU);
    }
    return 0xFFF;
}

bool Scale::contains (int midi) const
{
    const int degree = pitchClassOf (midi - root);
    return ((static_cast<unsigned> (mask()) >> static_cast<unsigned> (degree)) & 1U) != 0U;
}

std::string Scale::name() const
{
    if (type == ScaleType::chromatic)
    {
        return "chromatic";
    }
    const auto& types = scaleTypes();
    const auto it = std::ranges::find (types, type, &std::pair<ScaleType, std::string>::first);
    return pitchClassName (root) + " " + (it != types.end() ? it->second : std::string{});
}

double Tuning::gridOffsetSemitones() const
{
    return 12.0 * std::log2 (referenceHz / 440.0);
}

double Tuning::nearestTarget (double midi) const
{
    const double offset = gridOffsetSemitones();
    const double onGrid = midi - offset;
    const auto centre = static_cast<int> (std::lround (onGrid));
    double best = std::numeric_limits<double>::max();
    int bestNote = centre;
    for (int d = -6; d <= 6; ++d)
    {
        const int candidate = centre + d;
        const double distance = std::abs (static_cast<double> (candidate) - onGrid);
        if (scale.contains (candidate) && distance < best)
        {
            best = distance;
            bestNote = candidate;
        }
    }
    return static_cast<double> (bestNote) + offset;
}

Scale detectKey (const model::Take& take, double referenceHz)
{
    // Krumhansl-Kessler key profiles.
    static constexpr std::array<double, 12> majorProfile{6.35, 2.23, 3.48, 2.33, 4.38, 4.09,
                                                         2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
    static constexpr std::array<double, 12> minorProfile{6.33, 2.68, 3.52, 5.38, 2.60, 3.53,
                                                         2.54, 4.75, 3.98, 2.69, 3.34, 3.17};

    const Tuning tuning{referenceHz, {}};
    std::array<double, 12> histogram{};
    for (const auto& n : take.notes())
    {
        const auto pc = pitchClassOf (static_cast<int> (std::lround (n.detectedMidi - tuning.gridOffsetSemitones())));
        histogram[static_cast<std::size_t> (pc)] += n.durationSeconds();
    }

    Scale best;
    best.type = ScaleType::major;
    double bestScore = -2.0;
    for (int root = 0; root < 12; ++root)
    {
        for (const auto& [type, profile] :
             {std::pair{ScaleType::major, majorProfile}, std::pair{ScaleType::naturalMinor, minorProfile}})
        {
            std::array<double, 12> rotated{};
            for (std::size_t i = 0; i < 12; ++i)
            {
                rotated[(i + static_cast<std::size_t> (root)) % 12] = profile[i];
            }
            const double score = correlation (histogram, rotated);
            if (score > bestScore)
            {
                bestScore = score;
                best = Scale{root, type, 0xFFF};
            }
        }
    }
    return best;
}

std::string pitchClassName (int pitchClass)
{
    static constexpr std::array<const char*, 12> names = {"C",  "C#", "D",  "Eb", "E",  "F",
                                                          "F#", "G",  "Ab", "A",  "Bb", "B"};
    return names[static_cast<std::size_t> (pitchClassOf (pitchClass))];
}
} // namespace melisma::music
