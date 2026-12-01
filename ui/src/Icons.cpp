#include "Icons.h"

#include <algorithm>
#include <numbers>

namespace melisma::ui::icons
{
namespace
{
void addArrowHead (juce::Path& p, juce::Point<float> tip, float angle, float size)
{
    const auto left = tip + juce::Point<float> (std::cos (angle + 2.5f), std::sin (angle + 2.5f)) * size;
    const auto right = tip + juce::Point<float> (std::cos (angle - 2.5f), std::sin (angle - 2.5f)) * size;
    p.startNewSubPath (left);
    p.lineTo (tip);
    p.lineTo (right);
}

juce::Path sineWave (float amplitude, float cycles, float y)
{
    juce::Path p;
    for (int i = 0; i <= 48; ++i)
    {
        const float x = 3.0f + 18.0f * static_cast<float> (i) / 48.0f;
        const float v =
            y - amplitude * std::sin (2.0f * std::numbers::pi_v<float> * cycles * static_cast<float> (i) / 48.0f);
        if (i == 0)
        {
            p.startNewSubPath (x, v);
        }
        else
        {
            p.lineTo (x, v);
        }
    }
    return p;
}
} // namespace

bool isStroked (Icon icon)
{
    return icon != Icon::play && icon != Icon::stop && icon != Icon::record;
}

juce::Path path (Icon icon)
{
    juce::Path p;
    switch (icon)
    {
        case Icon::play:
            p.addTriangle (7.0f, 4.5f, 7.0f, 19.5f, 19.5f, 12.0f);
            break;
        case Icon::stop:
            p.addRoundedRectangle (6.0f, 6.0f, 12.0f, 12.0f, 2.0f);
            break;
        case Icon::record:
            p.addEllipse (6.0f, 6.0f, 12.0f, 12.0f);
            break;
        case Icon::loop:
            p.addCentredArc (12.0f, 12.0f, 7.5f, 6.0f, 0.0f, 0.6f, 2.9f, true);
            addArrowHead (p, {19.3f, 8.0f}, -1.9f, 3.5f);
            p.addCentredArc (12.0f, 12.0f, 7.5f, 6.0f, 0.0f, 3.74f, 6.04f, true);
            addArrowHead (p, {4.7f, 16.0f}, 1.25f, 3.5f);
            break;
        case Icon::open:
            p.startNewSubPath (3.5f, 7.0f);
            p.lineTo (3.5f, 18.5f);
            p.lineTo (19.0f, 18.5f);
            p.lineTo (20.5f, 10.0f);
            p.lineTo (8.0f, 10.0f);
            p.lineTo (6.0f, 18.5f);
            p.startNewSubPath (3.5f, 7.0f);
            p.lineTo (9.0f, 7.0f);
            p.lineTo (10.5f, 8.5f);
            p.lineTo (17.0f, 8.5f);
            p.lineTo (17.0f, 10.0f);
            break;
        case Icon::undo:
        case Icon::redo:
        {
            p.addCentredArc (12.0f, 13.0f, 7.0f, 5.5f, 0.0f, -1.6f, 1.6f, true);
            p.lineTo (7.0f, 18.5f);
            addArrowHead (p, {12.0f, 7.5f}, std::numbers::pi_v<float>, 3.5f);
            if (icon == Icon::undo)
            {
                p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, 12.0f, 12.0f));
            }
            break;
        }
        case Icon::fit:
            for (const auto& [x, y, dx, dy] :
                 {std::tuple{4.0f, 4.0f, 1.0f, 1.0f}, std::tuple{20.0f, 4.0f, -1.0f, 1.0f},
                  std::tuple{4.0f, 20.0f, 1.0f, -1.0f}, std::tuple{20.0f, 20.0f, -1.0f, -1.0f}})
            {
                p.startNewSubPath (x + dx * 5.0f, y);
                p.lineTo (x, y);
                p.lineTo (x, y + dy * 5.0f);
            }
            break;
        case Icon::exportFile:
            p.startNewSubPath (12.0f, 15.0f);
            p.lineTo (12.0f, 3.5f);
            addArrowHead (p, {12.0f, 3.5f}, -1.5708f, 4.0f);
            p.startNewSubPath (5.0f, 12.0f);
            p.lineTo (5.0f, 20.0f);
            p.lineTo (19.0f, 20.0f);
            p.lineTo (19.0f, 12.0f);
            break;
        case Icon::pitchTool:
            p.startNewSubPath (12.0f, 3.5f);
            p.lineTo (12.0f, 20.5f);
            addArrowHead (p, {12.0f, 3.5f}, -1.5708f, 4.0f);
            addArrowHead (p, {12.0f, 20.5f}, 1.5708f, 4.0f);
            break;
        case Icon::driftTool:
            p = sineWave (3.5f, 0.75f, 12.0f);
            break;
        case Icon::vibratoTool:
            p = sineWave (4.5f, 3.0f, 12.0f);
            break;
        case Icon::formantTool:
            p.startNewSubPath (3.0f, 19.0f);
            p.cubicTo (6.0f, 19.0f, 6.5f, 6.0f, 9.0f, 6.0f);
            p.cubicTo (11.0f, 6.0f, 11.5f, 14.0f, 13.5f, 14.0f);
            p.cubicTo (15.5f, 14.0f, 16.0f, 9.0f, 17.5f, 9.0f);
            p.cubicTo (19.0f, 9.0f, 19.5f, 19.0f, 21.0f, 19.0f);
            break;
        case Icon::gainTool:
            for (int i = 0; i < 4; ++i)
            {
                const float x = 5.0f + static_cast<float> (i) * 4.5f;
                p.startNewSubPath (x, 19.0f);
                p.lineTo (x, 19.0f - 3.5f * static_cast<float> (i + 1));
            }
            break;
        case Icon::transitionTool:
            p.startNewSubPath (3.0f, 17.0f);
            p.lineTo (8.0f, 17.0f);
            p.cubicTo (12.0f, 17.0f, 12.0f, 7.0f, 16.0f, 7.0f);
            p.lineTo (21.0f, 7.0f);
            break;
        case Icon::splitTool:
            p.addEllipse (4.0f, 14.0f, 5.0f, 5.0f);
            p.addEllipse (4.0f, 5.0f, 5.0f, 5.0f);
            p.startNewSubPath (8.5f, 8.5f);
            p.lineTo (20.0f, 17.5f);
            p.startNewSubPath (8.5f, 15.5f);
            p.lineTo (20.0f, 6.5f);
            break;
        case Icon::compare:
            p.addRoundedRectangle (3.5f, 6.0f, 7.5f, 12.0f, 1.5f);
            p.addRoundedRectangle (13.0f, 6.0f, 7.5f, 12.0f, 1.5f);
            break;
        case Icon::midi: // eighth note
            p.addEllipse (4.5f, 14.5f, 7.0f, 5.5f);
            p.startNewSubPath (11.5f, 17.0f);
            p.lineTo (11.5f, 4.0f);
            p.quadraticTo (14.0f, 8.0f, 18.5f, 9.0f);
            break;
        case Icon::quantize: // grid lines and a start pulled onto one
            for (const float x : {5.0f, 12.0f, 19.0f})
            {
                p.startNewSubPath (x, 4.0f);
                p.lineTo (x, 9.0f);
                p.startNewSubPath (x, 15.0f);
                p.lineTo (x, 20.0f);
            }
            p.startNewSubPath (17.0f, 12.0f);
            p.lineTo (13.0f, 12.0f);
            addArrowHead (p, {12.5f, 12.0f}, std::numbers::pi_v<float>, 3.0f);
            break;
        case Icon::wand:
            p.startNewSubPath (4.0f, 20.0f);
            p.lineTo (15.0f, 9.0f);
            for (const auto& [x, y] : {std::pair{18.0f, 3.5f}, std::pair{20.5f, 8.0f}, std::pair{13.0f, 4.0f}})
            {
                p.startNewSubPath (x - 1.5f, y);
                p.lineTo (x + 1.5f, y);
                p.startNewSubPath (x, y - 1.5f);
                p.lineTo (x, y + 1.5f);
            }
            break;
    }
    return p;
}

void draw (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto size = std::min (area.getWidth(), area.getHeight());
    const auto box = juce::Rectangle<float> (size, size).withCentre (area.getCentre());
    const auto transform = juce::AffineTransform::scale (size / 24.0f).translated (box.getX(), box.getY());
    auto p = path (icon);
    p.applyTransform (transform);
    g.setColour (colour);
    if (isStroked (icon))
    {
        g.strokePath (
            p, juce::PathStrokeType (1.7f * size / 24.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else
    {
        g.fillPath (p);
    }
}
} // namespace melisma::ui::icons
