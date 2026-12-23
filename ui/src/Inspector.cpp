#include "Inspector.h"

#include "Theme.h"

#include <melisma/core/Pitch.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace melisma::ui
{
namespace
{
constexpr int sidePadding = 10;
constexpr int fullHeight = 36 + 50 + 8 + 6 * (16 + 20 + 8) + 4 + 28; // what the full layout needs
} // namespace

Inspector::Inspector (PianoRoll& roll)
    : pianoRoll (roll)
{
    title.setFont (theme::font (26.0f, true));
    title.setColour (juce::Label::textColourId, theme::text);
    details.setColour (juce::Label::textColourId, theme::textDim);
    details.setFont (theme::font (12.0f));
    details.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (title);
    addAndMakeVisible (details);

    addRow (
        0, "Pitch", -1200.0, 1200.0, 1.0, " c", [] (const auto& e) { return e.pitchOffsetCents; },
        [] (auto& e, double v) { e.pitchOffsetCents = v; });
    addRow (
        1, "Drift", 0.0, 200.0, 1.0, " %", [] (const auto& e) { return 100.0 * e.driftAmount; },
        [] (auto& e, double v) { e.driftAmount = v / 100.0; });
    addRow (
        2, "Vibrato", 0.0, 300.0, 1.0, " %", [] (const auto& e) { return 100.0 * e.vibratoAmount; },
        [] (auto& e, double v) { e.vibratoAmount = v / 100.0; });
    addRow (
        3, "Formant", -12.0, 12.0, 0.1, " st", [] (const auto& e) { return e.formantShiftSemitones; },
        [] (auto& e, double v) { e.formantShiftSemitones = v; });
    addRow (
        4, "Gain", -60.0, 12.0, 0.1, " dB", [] (const auto& e) { return e.gainDb; },
        [] (auto& e, double v) { e.gainDb = v; });
    addRow (
        5, "Transition", 5.0, 500.0, 1.0, " ms", [] (const auto& e) { return 1000.0 * e.transitionSeconds; },
        [] (auto& e, double v) { e.transitionSeconds = v / 1000.0; });

    muteButton.setClickingTogglesState (true);
    muteButton.setColour (juce::TextButton::buttonOnColourId, theme::record);
    muteButton.setColour (juce::TextButton::buttonColourId, theme::raisedHover);
    muteButton.setTooltip ("Silence the selected notes (M)");
    addAndMakeVisible (muteButton);
    muteButton.onClick = [this]
    {
        if (!updating)
        {
            const bool mute = muteButton.getToggleState();
            pianoRoll.editSelection ("Mute", [mute] (model::Note& n) { n.edits.muted = mute; });
        }
    };
    refresh();
}

void Inspector::addRow (std::size_t index, const juce::String& name, double min, double max, double step,
                        const juce::String& suffix, std::function<double (const model::NoteEdits&)> get,
                        std::function<void (model::NoteEdits&, double)> set)
{
    auto& row = rows[index];
    row.name = name;
    row.get = std::move (get);
    row.set = std::move (set);
    row.slider.setSliderStyle (juce::Slider::LinearHorizontal);
    row.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    row.slider.setRange (min, max, step);
    row.slider.setTextValueSuffix (suffix);
    row.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    row.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    row.slider.setDoubleClickReturnValue (true, row.get (model::NoteEdits{}));
    row.slider.onDragStart = [this]
    {
        if (const auto* take = pianoRoll.getTake())
        {
            dragSnapshot = editor::EditSnapshot (*take, pianoRoll.selection().toVector());
            dragging = true;
        }
    };
    row.slider.onValueChange = [this, &row]
    {
        applyRow (row);
        repaint(); // the value is drawn by the inspector
    };
    row.slider.onDragEnd = [this, &row]
    {
        dragging = false;
        if (const auto* take = pianoRoll.getTake())
        {
            pianoRoll.pushCommand (dragSnapshot.toCommand (row.name.toStdString(), *take));
        }
    };
    addAndMakeVisible (row.slider);
}

void Inspector::applyRow (Row& row)
{
    if (updating)
    {
        return;
    }
    const double value = row.slider.getValue();
    if (dragging)
    {
        // Live while dragging; recorded as one step on drag end.
        if (auto* take = pianoRoll.getTake())
        {
            for (const auto id : pianoRoll.selection().noteIds())
            {
                if (auto* n = take->findNote (id))
                {
                    row.set (n->edits, value);
                }
            }
            pianoRoll.repaint();
        }
        return;
    }
    pianoRoll.editSelection (row.name.toStdString(), [&row, value] (model::Note& n) { row.set (n.edits, value); });
}

void Inspector::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    auto* take = pianoRoll.getTake();
    const auto& selection = pianoRoll.selection();
    const model::Note* note = nullptr;
    if (take != nullptr && !selection.empty())
    {
        note = take->findNote (*selection.noteIds().begin());
    }

    const bool enabled = note != nullptr;
    for (auto& row : rows)
    {
        row.slider.setEnabled (enabled);
        row.slider.setValue (enabled ? row.get (note->edits) : row.get (model::NoteEdits{}),
                             juce::dontSendNotification);
    }
    muteButton.setEnabled (enabled);
    muteButton.setToggleState (enabled && note->edits.muted, juce::dontSendNotification);

    if (!enabled)
    {
        title.setText ("No note selected", juce::dontSendNotification);
        details.setText ("Click a note to edit it. Keys 1-7 pick a tool, J joins notes, M mutes.",
                         juce::dontSendNotification);
        return;
    }

    const double cents = pitch::centsFromNearestNote (note->detectedMidi);
    juce::String text;
    text << "Detected: " << juce::String (pitch::noteName (note->detectedMidi)) << " " << (cents >= 0 ? "+" : "")
         << juce::String (cents, 1) << " c\n"
         << "Start " << juce::String (note->startSeconds, 3) << " s, length "
         << juce::String (note->durationSeconds(), 3) << " s";
    if (selection.size() > 1)
    {
        text << "\n" << static_cast<int> (selection.size()) << " notes selected: changes apply to all";
    }
    title.setText (juce::String (pitch::noteName (note->targetMidi())), juce::dontSendNotification);
    details.setText (text, juce::dontSendNotification);
}

void Inspector::paint (juce::Graphics& g)
{
    for (auto& row : rows)
    {
        const auto slider = row.slider.getBounds();
        const auto line = compact ? slider.withX (sidePadding).withRight (getWidth() - sidePadding)
                                  : slider.withHeight (16).translated (0, -15);
        g.setColour (theme::textDim);
        g.setFont (theme::font (12.0f));
        g.drawText (row.name, line, juce::Justification::centredLeft);
        g.setColour (row.slider.isEnabled() ? theme::text : theme::textFaint);
        g.setFont (theme::font (12.0f, true));
        g.drawText (row.slider.getTextFromValue (row.slider.getValue()), line, juce::Justification::centredRight);
    }
}

void Inspector::resized()
{
    auto area = getLocalBounds().reduced (sidePadding, 4);
    // Short windows: one line per value, Mute beside the title, no details.
    compact = area.getHeight() < fullHeight;
    details.setVisible (!compact);
    if (compact)
    {
        auto top = area.removeFromTop (28);
        muteButton.setBounds (top.removeFromRight (70).reduced (0, 2));
        title.setBounds (top);
        area.removeFromTop (4);
        const int rowHeight = std::min (32, area.getHeight() / static_cast<int> (rows.size()));
        for (auto& row : rows)
        {
            row.slider.setBounds (area.removeFromTop (rowHeight).withTrimmedLeft (70).withTrimmedRight (62));
        }
        return;
    }

    title.setBounds (area.removeFromTop (36));
    details.setBounds (area.removeFromTop (50));
    area.removeFromTop (8);
    for (auto& row : rows)
    {
        area.removeFromTop (16); // name and value line
        row.slider.setBounds (area.removeFromTop (20));
        area.removeFromTop (8);
    }
    area.removeFromTop (4);
    muteButton.setBounds (area.removeFromTop (28).withWidth (84));
}
} // namespace melisma::ui
