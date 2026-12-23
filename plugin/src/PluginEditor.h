#pragma once

#include "IconButton.h"
#include "Inspector.h"
#include "MelismaLookAndFeel.h"
#include "PianoRoll.h"
#include "PluginProcessor.h"
#include "VoicesPanel.h"

#include <array>
#include <memory>

namespace melisma::plugin
{
/** Main window.
      header   : brand, transport (capture, open, play, loop, A/B), status, history, export
      toolbar  : editing tools, snap, key and scale, A4, engine
      side     : note inspector, and a card with two tabs: correction macro / voices
      centre   : piano roll */
class MelismaEditor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit MelismaEditor (MelismaProcessor&);
    ~MelismaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;

private:
    void timerCallback() override;
    void openFile (const juce::File& file);
    void chooseFile();
    void togglePlay();
    void exportWav();
    /** Writes the take's notes as a MIDI file; returns an error message or empty. */
    juce::String writeMidi (const juce::File& file);
    void dragMidi();
    void saveMidi();
    void updateButtons();
    void updateTuning();
    void detectKey();
    void applyCorrection();
    void applyQuantize();
    /** The selected notes, or all of them when nothing is selected. */
    std::vector<model::NoteId> targetNotes();
    void captureAgain();
    void showTake();
    void restoreSettings();
    void saveSettings();
    void selectTool (ui::PianoRoll::Tool tool);
    void showLowerTab (bool voices);
    juce::String captureStatus() const;

    // Layout regions (computed in resized, used by paint).
    juce::Rectangle<int> headerArea, toolbarArea, sideArea, statusPill, inspectorCard, correctionCard;
    std::array<juce::Rectangle<int>, 4> toolbarGroups;
    juce::Rectangle<int> brandArea, transportSegment, historySegment, toolsSegment, tabsSegment;

    ui::MelismaLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips{this, 600};

    MelismaProcessor& melismaProcessor;
    ui::PianoRoll pianoRoll;
    ui::Inspector inspector{pianoRoll};

    // Header.
    ui::IconButton captureButton{"Capture a new take on the next host playback", ui::icons::Icon::record, "Capture"};
    ui::IconButton openButton{"Open an audio file", ui::icons::Icon::open, "Open"};
    ui::IconButton playButton{"Play / stop (space)", ui::icons::Icon::play};
    ui::IconButton loopButton{"Loop playback", ui::icons::Icon::loop};
    ui::IconButton originalButton{"Hear the original (A/B)", ui::icons::Icon::compare, "A/B"};
    ui::IconButton undoButton{"Undo (cmd+Z)", ui::icons::Icon::undo};
    ui::IconButton redoButton{"Redo (shift+cmd+Z)", ui::icons::Icon::redo};
    ui::IconButton fitButton{"Fit the take in view", ui::icons::Icon::fit};
    ui::IconButton exportButton{"Export the edited take as WAV", ui::icons::Icon::exportFile, "Export"};
    ui::IconButton midiButton{"Drag the melody into Ableton as a MIDI clip, or click to save a .mid file",
                              ui::icons::Icon::midi, "MIDI"};
    juce::Label status;
    double progress = -1.0;
    juce::ProgressBar progressBar{progress};

    // Toolbar.
    std::array<std::unique_ptr<ui::IconButton>, 7> toolButtons;
    juce::ComboBox snapBox;
    juce::ComboBox rootBox;
    juce::ComboBox scaleBox;
    juce::TextButton detectKeyButton{"Detect"};
    juce::Slider referenceSlider;
    juce::ComboBox engineBox;

    // Correction card.
    juce::Slider correctPitchSlider;
    juce::Slider correctDriftSlider;
    ui::IconButton correctButton{"Move the selected notes (or all) towards the scale and flatten their drift",
                                 ui::icons::Icon::wand, "Correct"};
    juce::Slider quantizeSlider;
    juce::ComboBox gridBox;
    ui::IconButton quantizeButton{"Move the starts of the selected notes (or all) towards the host's beat grid",
                                  ui::icons::Icon::quantize, "Quantize"};

    // Lower card tabs and the voices panel.
    juce::TextButton correctionTab{"Correction"};
    juce::TextButton voicesTab{"Voices"};
    ui::VoicesPanel voicesPanel;

    std::unique_ptr<juce::FileChooser> chooser;
    bool fileDragOver = false;
    bool settingsRestored = false; // until then nothing is saved: the controls still hold their defaults

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MelismaEditor)
};
} // namespace melisma::plugin
