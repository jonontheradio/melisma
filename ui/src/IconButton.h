#pragma once

#include "Icons.h"
#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <utility>

namespace melisma::ui
{
/** A rounded button showing an icon (and optionally a short label). Can act
    as a toggle or as part of a radio group (e.g. the tool selector). */
class IconButton final : public juce::Button
{
public:
    IconButton (const juce::String& name, icons::Icon iconToShow, juce::String labelText = {})
        : juce::Button (name)
        , icon (iconToShow)
        , label (std::move (labelText))
    {
        setTooltip (name);
    }

    void setIcon (icons::Icon newIcon)
    {
        icon = newIcon;
        repaint();
    }

    /** Colour of the icon when the button is on (default: white on accent). */
    void setOnColour (juce::Colour c)
    {
        onColour = c;
        repaint();
    }

    /** A primary button is always drawn in the accent colour (the main action of its area). */
    void setPrimary (bool shouldBePrimary)
    {
        primary = shouldBePrimary;
        repaint();
    }

    /** When set, dragging out of the button calls this (e.g. to start an
        external file drag) instead of clicking. */
    std::function<void()> onDragOut;

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (onDragOut && !dragStarted && e.getDistanceFromDragStart() > 6)
        {
            dragStarted = true;
            setState (juce::Button::buttonNormal);
            onDragOut();
            return;
        }
        if (!dragStarted)
        {
            juce::Button::mouseDrag (e);
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (std::exchange (dragStarted, false))
        {
            setState (juce::Button::buttonNormal); // a drag is not a click
            return;
        }
        juce::Button::mouseUp (e);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState() || (primary && isEnabled());
        auto fill =
            on ? onColour.withAlpha (highlighted ? 1.0f : 0.9f) : (highlighted ? theme::raisedHover : theme::raised);
        if (down)
        {
            fill = fill.brighter (0.1f);
        }
        g.setColour (fill);
        g.fillRoundedRectangle (bounds, theme::smallRadius);
        if (!on)
        {
            g.setColour (theme::border);
            g.drawRoundedRectangle (bounds, theme::smallRadius, 1.0f);
        }

        const auto iconColour = on ? juce::Colours::white : (isEnabled() ? theme::text : theme::textFaint);
        auto area = bounds.reduced (6.0f);
        if (label.isNotEmpty())
        {
            const auto iconArea = area.removeFromLeft (area.getHeight());
            icons::draw (g, icon, iconArea, iconColour);
            g.setColour (iconColour);
            g.setFont (theme::font (13.0f));
            g.drawText (label, area.withTrimmedLeft (6.0f), juce::Justification::centredLeft);
        }
        else
        {
            icons::draw (g, icon, area, iconColour);
        }
    }

private:
    bool dragStarted = false;
    icons::Icon icon;
    juce::String label;
    juce::Colour onColour = theme::accent;
    bool primary = false;
};
} // namespace melisma::ui
