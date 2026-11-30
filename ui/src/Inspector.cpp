#include "Inspector.h"

#include "Theme.h"

#include <melisma/core/Pitch.h>

#include <cmath>
#include <utility>

namespace melisma::ui
{
Inspector::Inspector (PianoRoll& roll)
    : pianoRoll (roll)
{
    title.setFont (theme::font (24.0f, true));
    title.setColour (juce::Label::textColourId, theme::text);
    details.setColour (juce::Label::textColourId, theme::textDim);
    details.setFont (theme::font (12.5f));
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
    row.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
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
    row.slider.onValueChange = [this, &row] { applyRow (row); };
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

    g.setColour (theme::textDim);
    g.setFont (theme::font (12.5f));
    for (const auto& row : rows)
    {
        g.drawText (row.name, row.slider.getBounds().withX (10).withWidth (78), juce::Justification::centredLeft);
    }
}

void Inspector::resized()
{
    auto area = getLocalBounds().reduced (10, 4);
    title.setBounds (area.removeFromTop (34));
    details.setBounds (area.removeFromTop (58));
    area.removeFromTop (6);
    for (auto& row : rows)
    {
        row.slider.setBounds (area.removeFromTop (30).withTrimmedLeft (80));
        area.removeFromTop (6);
    }
    muteButton.setBounds (area.removeFromTop (28).withTrimmedLeft (80).withWidth (90));
}
} // namespace melisma::ui
