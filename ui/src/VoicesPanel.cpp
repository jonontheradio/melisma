#include "VoicesPanel.h"

#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace melisma::ui
{
const std::array<VoicesPanel::Part, 9>& VoicesPanel::parts()
{
    using synthesis::VoiceType;
    static const std::array<Part, 9> list{{
        {"Double", VoiceType::doubleTrack, 0},
        {"3rd above", VoiceType::harmony, 2},
        {"3rd below", VoiceType::harmony, -2},
        {"4th above", VoiceType::harmony, 3},
        {"5th above", VoiceType::harmony, 4},
        {"5th below", VoiceType::harmony, -4},
        {"6th above", VoiceType::harmony, 5},
        {"Octave above", VoiceType::harmony, 7},
        {"Octave below", VoiceType::harmony, -7},
    }};
    return list;
}

VoicesPanel::VoicesPanel()
    : stack (synthesis::defaultVoices())
{
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        rows[i] = std::make_unique<Row>();
        auto& r = *rows[i];
        r.enable.setButtonText ("Voice " + juce::String (static_cast<int> (i) + 1));
        r.enable.setClickingTogglesState (true);
        r.enable.setColour (juce::TextButton::buttonColourId, theme::raisedHover);
        r.enable.setTooltip ("Turn this voice on or off");
        r.enable.onClick = [this, i] { changed (i); };

        int id = 1;
        for (const auto& p : parts())
        {
            r.part.addItem (p.name, id++);
        }
        r.part.setTooltip ("A double of the lead, or a harmony that follows the key set in the toolbar");
        r.part.onChange = [this, i] { changed (i); };

        r.level.setSliderStyle (juce::Slider::LinearHorizontal);
        r.level.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22);
        r.level.setRange (-30.0, 6.0, 0.5);
        r.level.setTextValueSuffix (" dB");
        r.level.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        r.level.setDoubleClickReturnValue (true, -6.0);
        r.level.setTooltip ("Level of this voice");
        r.level.onDragEnd = [this, i] { changed (i); };
        r.level.onValueChange = [this, i]
        {
            if (!rows[i]->level.isMouseButtonDown())
            {
                changed (i); // typed or double-clicked (drags report on release)
            }
        };

        r.pan.setSliderStyle (juce::Slider::LinearHorizontal);
        r.pan.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        r.pan.setRange (-1.0, 1.0, 0.01);
        r.pan.setDoubleClickReturnValue (true, 0.0);
        r.pan.setTooltip ("Pan: left ... right");
        r.pan.onDragEnd = [this, i] { changed (i); };
        r.pan.onValueChange = [this, i]
        {
            if (!rows[i]->pan.isMouseButtonDown())
            {
                changed (i); // typed or double-clicked (drags report on release)
            }
        };

        for (auto* c : std::initializer_list<juce::Component*>{&r.enable, &r.part, &r.level, &r.pan})
        {
            addAndMakeVisible (c);
        }
    }
    refresh();
}

void VoicesPanel::setVoices (const synthesis::VoiceStack& voices)
{
    stack = voices;
    refresh();
}

void VoicesPanel::setBusy (bool isBusy)
{
    if (busy != isBusy)
    {
        busy = isBusy;
        repaint();
    }
}

void VoicesPanel::refresh()
{
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        auto& r = *rows[i];
        const auto& v = stack[i];
        r.enable.setToggleState (v.enabled, juce::dontSendNotification);
        int selected = 1;
        for (std::size_t k = 0; k < parts().size(); ++k)
        {
            const auto& p = parts()[k];
            if (p.type == v.type && (p.type == synthesis::VoiceType::doubleTrack || p.steps == v.scaleSteps))
            {
                selected = static_cast<int> (k) + 1;
                break;
            }
        }
        r.part.setSelectedId (selected, juce::dontSendNotification);
        r.level.setValue (v.gainDb, juce::dontSendNotification);
        r.pan.setValue (v.pan, juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*>{&r.part, &r.level, &r.pan})
        {
            c->setAlpha (v.enabled ? 1.0f : 0.45f);
        }
    }
}

void VoicesPanel::changed (std::size_t index)
{
    const auto& r = *rows[index];
    auto& v = stack[index];
    const bool wasHarmony = v.type == synthesis::VoiceType::harmony;
    v.enabled = r.enable.getToggleState();
    const auto k = static_cast<std::size_t> (std::max (1, r.part.getSelectedId()) - 1);
    const auto& p = parts()[std::min (k, parts().size() - 1)];
    v.type = p.type;
    if (p.type == synthesis::VoiceType::harmony)
    {
        v.scaleSteps = p.steps;
    }
    const bool isHarmony = v.type == synthesis::VoiceType::harmony;
    if (wasHarmony != isHarmony)
    {
        // Doubles want more spread than harmonies, which should stay tight.
        v.detuneCents = isHarmony ? 4.0 : 8.0;
        v.timingMs = isHarmony ? 10.0 : 18.0;
    }
    v.gainDb = r.level.getValue();
    v.pan = r.pan.getValue();
    refresh();
    if (onChange)
    {
        onChange (stack);
    }
}

void VoicesPanel::paint (juce::Graphics& g)
{
    g.setColour (theme::textFaint);
    g.setFont (theme::font (11.5f));
    const juce::String help = busy ? "Rendering voices..." : "Generated from the take. Harmonies follow the key.";
    g.drawFittedText (help, getLocalBounds().removeFromBottom (18), juce::Justification::bottomLeft, 1);

    // L / R marks around each pan slider.
    g.setFont (theme::font (10.0f, true));
    for (const auto& r : rows)
    {
        const auto b = r->pan.getBounds();
        g.drawText ("L", b.withWidth (12).translated (-14, 0), juce::Justification::centred);
        g.drawText ("R", b.withX (b.getRight() + 2).withWidth (12), juce::Justification::centred);
    }
}

void VoicesPanel::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom (20);
    for (const auto& r : rows)
    {
        auto top = area.removeFromTop (28);
        r->enable.setBounds (top.removeFromLeft (74));
        top.removeFromLeft (theme::gap);
        r->part.setBounds (top);
        area.removeFromTop (4);
        auto bottom = area.removeFromTop (26);
        r->level.setBounds (bottom.removeFromLeft (bottom.getWidth() * 3 / 5));
        bottom.removeFromLeft (18);
        r->pan.setBounds (bottom.withTrimmedRight (14));
        area.removeFromTop (10);
    }
}
} // namespace melisma::ui
