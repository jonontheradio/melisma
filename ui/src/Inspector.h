#pragma once

#include "PianoRoll.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

namespace melisma::ui
{
/** Side panel showing the selected note's values, all editable. Changes apply
    to every selected note; dragging a slider is a single undo step. */
class Inspector final : public juce::Component
{
public:
    explicit Inspector (PianoRoll& roll);

    /** Re-reads the selection (call when it or the take changes). */
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row
    {
        juce::String name;
        juce::Slider slider;
        std::function<double (const model::NoteEdits&)> get;
        std::function<void (model::NoteEdits&, double)> set;
    };

    void addRow (std::size_t index, const juce::String& name, double min, double max, double step,
                 const juce::String& suffix, std::function<double (const model::NoteEdits&)> get,
                 std::function<void (model::NoteEdits&, double)> set);
    void applyRow (Row& row);

    PianoRoll& pianoRoll;
    juce::Label title;
    juce::Label details;
    std::array<Row, 6> rows;
    juce::TextButton muteButton{"Mute"};
    editor::EditSnapshot dragSnapshot;
    bool dragging = false;
    bool updating = false;
    bool compact = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Inspector)
};
} // namespace melisma::ui
