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

    /** A ghost button has no fill until hovered or on (for buttons sitting on a segment). */
    void setGhost (bool shouldBeGhost)
    {
        ghost = shouldBeGhost;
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
        // Borderless: icon-only buttons are transparent until hovered (they sit on a
        // segment background); labelled ones have a soft fill.
        juce::Colour fill = juce::Colours::transparentBlack;
        if (on)
        {
            fill = onColour.withAlpha (highlighted ? 1.0f : 0.92f);
        }
        else if (highlighted && isEnabled())
        {
            fill = theme::raisedHover;
        }
        else if (label.isNotEmpty() && !ghost)
        {
            fill = theme::raised;
        }
        if (down)
        {
            fill = fill.isTransparent() ? theme::raisedHover : fill.brighter (0.08f);
        }
        g.setColour (fill);
        g.fillRoundedRectangle (bounds, theme::smallRadius);

        const auto iconColour =
            on ? juce::Colours::white
               : (isEnabled() ? (highlighted ? theme::text : theme::text.withAlpha (0.82f)) : theme::textFaint);
        const float pad = std::round (bounds.getHeight() * 0.22f);
        auto area = bounds.reduced (label.isNotEmpty() ? 8.0f : pad, pad);
        if (label.isNotEmpty())
        {
            const auto iconArea = area.removeFromLeft (area.getHeight());
            icons::draw (g, icon, iconArea, iconColour);
            g.setColour (iconColour);
            g.setFont (theme::font (13.0f, on));
            g.drawText (label, area.withTrimmedLeft (7.0f), juce::Justification::centredLeft);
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
    bool ghost = false;
};
} // namespace melisma::ui
