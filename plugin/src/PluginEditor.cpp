#include "PluginEditor.h"

#include "AudioFileWriter.h"
#include "Theme.h"

#include <melisma/core/Version.h>
#include <melisma/core/editor/Correction.h>
#include <melisma/core/music/Scale.h>

#include <algorithm>

namespace melisma::plugin
{
namespace
{
constexpr int toolbarHeight = 40;
} // namespace

MelismaEditor::MelismaEditor (MelismaProcessor& p)
    : AudioProcessorEditor (p)
    , melismaProcessor (p)
{
    addAndMakeVisible (pianoRoll);
    for (auto* c : std::initializer_list<juce::Component*>{&captureButton, &openButton, &playButton, &loopButton,
                                                           &originalButton, &snapBox, &undoButton, &redoButton,
                                                           &fitButton, &exportButton, &status})
    {
        addAndMakeVisible (c);
    }
    addChildComponent (progressBar);
    addAndMakeVisible (inspector);
    for (auto* c : std::initializer_list<juce::Component*>{&toolBox, &rootBox, &scaleBox, &detectKeyButton, &engineBox,
                                                           &referenceSlider, &correctPitchSlider, &correctDriftSlider,
                                                           &correctButton, &referenceLabel, &pitchLabel, &driftLabel})
    {
        addAndMakeVisible (c);
    }

    for (int t = 0; t < 7; ++t)
    {
        toolBox.addItem (juce::String (t + 1) + "  " + ui::PianoRoll::toolName (static_cast<ui::PianoRoll::Tool> (t)),
                         t + 1);
    }
    toolBox.setSelectedId (1, juce::dontSendNotification);
    toolBox.onChange = [this] { pianoRoll.setTool (static_cast<ui::PianoRoll::Tool> (toolBox.getSelectedId() - 1)); };

    for (int pc = 0; pc < 12; ++pc)
    {
        rootBox.addItem (juce::String (music::pitchClassName (pc)), pc + 1);
    }
    rootBox.setSelectedId (1, juce::dontSendNotification);
    for (const auto& [type, name] : music::scaleTypes())
    {
        if (type != music::ScaleType::custom)
        {
            scaleBox.addItem (juce::String (name), static_cast<int> (type) + 1);
        }
    }
    scaleBox.setSelectedId (static_cast<int> (music::ScaleType::chromatic) + 1, juce::dontSendNotification);
    rootBox.onChange = [this] { updateTuning(); };
    scaleBox.onChange = [this] { updateTuning(); };
    engineBox.addItem ("Engine: PSOLA", 1);
    engineBox.addItem ("Engine: Vocoder", 2);
    engineBox.setTooltip (
        "PSOLA: fast and natural. Vocoder (WORLD): an alternative for large pitch and formant changes");
    engineBox.setSelectedId (melismaProcessor.renderAlgorithm() == synthesis::Algorithm::vocoder ? 2 : 1,
                             juce::dontSendNotification);
    engineBox.onChange = [this]
    {
        melismaProcessor.setRenderAlgorithm (engineBox.getSelectedId() == 2 ? synthesis::Algorithm::vocoder
                                                                            : synthesis::Algorithm::psola);
    };
    detectKeyButton.setTooltip ("Guess the key from the notes");
    detectKeyButton.onClick = [this] { detectKey(); };

    referenceSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    referenceSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
    referenceSlider.setRange (415.0, 466.0, 0.1);
    referenceSlider.setValue (440.0, juce::dontSendNotification);
    referenceSlider.setTextValueSuffix (" Hz");
    referenceSlider.setDoubleClickReturnValue (true, 440.0);
    referenceSlider.onValueChange = [this] { updateTuning(); };

    for (auto* s : {&correctPitchSlider, &correctDriftSlider})
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 20);
        s->setRange (0.0, 100.0, 1.0);
        s->setTextValueSuffix (" %");
    }
    correctPitchSlider.setValue (100.0, juce::dontSendNotification);
    correctDriftSlider.setValue (0.0, juce::dontSendNotification);
    correctButton.setTooltip ("Move the selected notes (or all) towards the scale and flatten their drift");
    correctButton.onClick = [this] { applyCorrection(); };
    for (auto* l : {&referenceLabel, &pitchLabel, &driftLabel})
    {
        l->setColour (juce::Label::textColourId, ui::theme::textDim);
        l->setJustificationType (juce::Justification::centredRight);
    }

    openButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    loopButton.setToggleState (melismaProcessor.isLooping(), juce::dontSendNotification);
    loopButton.onClick = [this] { melismaProcessor.setLooping (loopButton.getToggleState()); };
    captureButton.setTooltip ("Discard the current take and record a new one the next time the host plays");
    captureButton.onClick = [this] { captureAgain(); };
    originalButton.setTooltip ("Play the original audio instead of the edited one (A/B)");
    originalButton.onClick = [this] { melismaProcessor.setBypassEdits (originalButton.getToggleState()); };
    undoButton.onClick = [this] { pianoRoll.undo(); };
    redoButton.onClick = [this] { pianoRoll.redo(); };
    fitButton.onClick = [this] { pianoRoll.fitToContent(); };
    exportButton.onClick = [this] { exportWav(); };

    snapBox.addItem ("Snap: semitone", 1);
    snapBox.addItem ("Snap: free", 2);
    snapBox.addItem ("Snap: scale", 3);
    snapBox.setSelectedId (1, juce::dontSendNotification);
    snapBox.onChange = [this]
    {
        saveSettings();
        switch (snapBox.getSelectedId())
        {
            case 2:
                pianoRoll.setPitchSnap (editor::PitchSnap::free);
                break;
            case 3:
                pianoRoll.setPitchSnap (editor::PitchSnap::scale);
                break;
            default:
                pianoRoll.setPitchSnap (editor::PitchSnap::semitone);
                break;
        }
    };

    status.setColour (juce::Label::textColourId, ui::theme::textDim);
    status.setText (juce::String ("Melisma v") + juce::String (std::string (libraryVersionString())),
                    juce::dontSendNotification);

    pianoRoll.onEdit = [this]
    {
        updateButtons();
        inspector.refresh();
        melismaProcessor.notifyEdited();
    };
    pianoRoll.onSelectionChanged = [this]
    {
        inspector.refresh();
        toolBox.setSelectedId (static_cast<int> (pianoRoll.getTool()) + 1, juce::dontSendNotification);
    };
    pianoRoll.onSeek = [this] (double seconds)
    { melismaProcessor.seek (melismaProcessor.sourceToOutputSeconds (seconds)); };
    setResizable (true, true);
    setResizeLimits (1340, 500, 3200, 2000);
    restoreSettings();
    if (melismaProcessor.currentTake() != nullptr)
    {
        showTake();
    }
    updateButtons();
    startTimerHz (30);
}

MelismaEditor::~MelismaEditor()
{
    stopTimer();
}

void MelismaEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::theme::panel);
}

void MelismaEditor::resized()
{
    saveSettings();
    auto area = getLocalBounds();
    auto bar = area.removeFromTop (toolbarHeight).reduced (8, 6);
    captureButton.setBounds (bar.removeFromLeft (76));
    bar.removeFromLeft (4);
    openButton.setBounds (bar.removeFromLeft (76));
    bar.removeFromLeft (12);
    playButton.setBounds (bar.removeFromLeft (64));
    bar.removeFromLeft (6);
    loopButton.setBounds (bar.removeFromLeft (64));
    bar.removeFromLeft (4);
    originalButton.setBounds (bar.removeFromLeft (84));
    bar.removeFromLeft (12);
    snapBox.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (12);
    undoButton.setBounds (bar.removeFromLeft (56));
    bar.removeFromLeft (4);
    redoButton.setBounds (bar.removeFromLeft (56));
    bar.removeFromLeft (12);
    fitButton.setBounds (bar.removeFromLeft (48));
    bar.removeFromLeft (4);
    exportButton.setBounds (bar.removeFromLeft (72));
    bar.removeFromLeft (12);
    progressBar.setBounds (bar.removeFromRight (180));
    status.setBounds (bar);
    auto row2 = area.removeFromTop (36).reduced (8, 5);
    toolBox.setBounds (row2.removeFromLeft (150));
    row2.removeFromLeft (16);
    rootBox.setBounds (row2.removeFromLeft (64));
    row2.removeFromLeft (4);
    scaleBox.setBounds (row2.removeFromLeft (140));
    row2.removeFromLeft (4);
    detectKeyButton.setBounds (row2.removeFromLeft (60));
    row2.removeFromLeft (12);
    engineBox.setBounds (row2.removeFromLeft (150));
    row2.removeFromLeft (12);
    referenceLabel.setBounds (row2.removeFromLeft (28));
    referenceSlider.setBounds (row2.removeFromLeft (170));
    row2.removeFromLeft (16);
    correctButton.setBounds (row2.removeFromRight (80));
    row2.removeFromRight (8);
    correctDriftSlider.setBounds (row2.removeFromRight (150));
    driftLabel.setBounds (row2.removeFromRight (40));
    correctPitchSlider.setBounds (row2.removeFromRight (150));
    pitchLabel.setBounds (row2.removeFromRight (44));

    inspector.setBounds (area.removeFromRight (260));
    pianoRoll.setBounds (area);
}

bool MelismaEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        togglePlay();
        return true;
    }
    return false;
}

bool MelismaEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return std::ranges::any_of (files,
                                [] (const juce::String& f)
                                {
                                    return f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif")
                                           || f.endsWithIgnoreCase (".aiff") || f.endsWithIgnoreCase (".flac");
                                });
}

void MelismaEditor::filesDropped (const juce::StringArray& files, int, int)
{
    if (!files.isEmpty())
    {
        openFile (juce::File (files[0]));
    }
}

void MelismaEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open audio", juce::File{}, "*.wav;*.aif;*.aiff;*.flac");
    // JUCE's chooser flags are an int bitmask.
    // NOLINTBEGIN(bugprone-signed-bitwise)
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                              {
                                  openFile (fc.getResult());
                              }
                          });
    // NOLINTEND(bugprone-signed-bitwise)
}

void MelismaEditor::openFile (const juce::File& file)
{
    pianoRoll.setTake (nullptr);
    const auto error = melismaProcessor.loadFile (file);
    if (error.isNotEmpty())
    {
        status.setText (error, juce::dontSendNotification);
        return;
    }
    status.setText ("Analysing " + file.getFileName() + "...", juce::dontSendNotification);
    updateButtons();
}

void MelismaEditor::exportWav()
{
    if (melismaProcessor.isRendering())
    {
        status.setText ("Still rendering the last edit, try again in a moment", juce::dontSendNotification);
        return;
    }
    const auto render = melismaProcessor.currentRender();
    if (render == nullptr || melismaProcessor.currentTake() == nullptr)
    {
        status.setText ("Nothing to export yet", juce::dontSendNotification);
        return;
    }
    const auto suggested =
        juce::File::getSpecialLocation (juce::File::userMusicDirectory)
            .getChildFile (juce::File (melismaProcessor.loadedFileName()).getFileNameWithoutExtension()
                           + " (Melisma).wav");
    chooser = std::make_unique<juce::FileChooser> ("Export edited audio", suggested, "*.wav");
    // JUCE's chooser flags are an int bitmask.
    // NOLINTBEGIN(bugprone-signed-bitwise)
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, render] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file == juce::File{})
                              {
                                  return;
                              }
                              const auto error = adapters::writeWavFile (*render, file.withFileExtension (".wav"), 24);
                              status.setText (error.isEmpty() ? "Exported " + file.getFileName() : error,
                                              juce::dontSendNotification);
                          });
    // NOLINTEND(bugprone-signed-bitwise)
}

void MelismaEditor::restoreSettings()
{
    const auto& s = melismaProcessor.editorSettings();
    setSize (s.getProperty ("width", 1400), s.getProperty ("height", 760));
    rootBox.setSelectedId (static_cast<int> (s.getProperty ("root", 0)) + 1, juce::dontSendNotification);
    scaleBox.setSelectedId (static_cast<int> (s.getProperty ("scale", static_cast<int> (music::ScaleType::chromatic)))
                                + 1,
                            juce::dontSendNotification);
    referenceSlider.setValue (s.getProperty ("referenceHz", 440.0), juce::dontSendNotification);
    snapBox.setSelectedId (s.getProperty ("snap", 1), juce::sendNotificationSync);
    updateTuning();
}

void MelismaEditor::saveSettings()
{
    auto& s = melismaProcessor.editorSettings();
    s.setProperty ("width", getWidth(), nullptr);
    s.setProperty ("height", getHeight(), nullptr);
    s.setProperty ("root", rootBox.getSelectedId() - 1, nullptr);
    s.setProperty ("scale", scaleBox.getSelectedId() - 1, nullptr);
    s.setProperty ("referenceHz", referenceSlider.getValue(), nullptr);
    s.setProperty ("snap", snapBox.getSelectedId(), nullptr);
}

void MelismaEditor::captureAgain()
{
    pianoRoll.setTake (nullptr);
    inspector.refresh();
    melismaProcessor.armCapture();
    updateButtons();
}

void MelismaEditor::showTake()
{
    auto* take = melismaProcessor.currentTake();
    pianoRoll.setTake (take);
    inspector.refresh();
    if (take != nullptr)
    {
        status.setText (melismaProcessor.loadedFileName() + "  -  " + juce::String (take->notes().size()) + " notes",
                        juce::dontSendNotification);
    }
    updateButtons();
}

juce::String MelismaEditor::captureStatus() const
{
    using State = MelismaProcessor::CaptureState;
    switch (melismaProcessor.captureState())
    {
        case State::idle:
            return "Open a file, or press Capture and play the host";
        case State::armed:
            return juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x8f"))
                   + " Ready to capture: start playback in the host";
        case State::recording:
            return juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x8f")) + " Recording "
                   + juce::String (melismaProcessor.capturedSeconds(), 1) + " s - stop the host when done";
        case State::analysing:
            return "Analysing...";
        case State::ready:
            return {};
    }
    return {};
}

void MelismaEditor::updateTuning()
{
    music::Tuning tuning;
    tuning.referenceHz = referenceSlider.getValue();
    tuning.scale.root = rootBox.getSelectedId() - 1;
    tuning.scale.type = static_cast<music::ScaleType> (scaleBox.getSelectedId() - 1);
    pianoRoll.setTuning (tuning);
    saveSettings();
}

void MelismaEditor::detectKey()
{
    if (const auto* take = melismaProcessor.currentTake(); take != nullptr && !take->notes().empty())
    {
        const auto key = music::detectKey (*take, referenceSlider.getValue());
        rootBox.setSelectedId (key.root + 1, juce::dontSendNotification);
        scaleBox.setSelectedId (static_cast<int> (key.type) + 1, juce::dontSendNotification);
        updateTuning();
        status.setText ("Key: " + juce::String (key.name()), juce::dontSendNotification);
    }
}

void MelismaEditor::applyCorrection()
{
    auto* take = melismaProcessor.currentTake();
    if (take == nullptr)
    {
        return;
    }
    auto ids = pianoRoll.selection().toVector();
    if (ids.empty())
    {
        for (const auto& n : take->notes())
        {
            ids.push_back (n.id);
        }
    }
    editor::CorrectionSettings settings;
    settings.pitchCentre = correctPitchSlider.getValue() / 100.0;
    settings.drift = correctDriftSlider.getValue() / 100.0;
    settings.tuning = pianoRoll.getTuning();
    pianoRoll.pushCommand (editor::applyCorrection (*take, ids, settings));
}

void MelismaEditor::togglePlay()
{
    melismaProcessor.setPlaying (!melismaProcessor.isPlaying());
    updateButtons();
}

void MelismaEditor::updateButtons()
{
    playButton.setButtonText (melismaProcessor.isPlaying() ? "Stop" : "Play");
    undoButton.setEnabled (pianoRoll.history().canUndo());
    redoButton.setEnabled (pianoRoll.history().canRedo());
    undoButton.setTooltip (juce::String (pianoRoll.history().undoName()));
    redoButton.setTooltip (juce::String (pianoRoll.history().redoName()));
}

void MelismaEditor::timerCallback()
{
    if (melismaProcessor.takeNewTake())
    {
        showTake();
    }

    progress = melismaProcessor.analysisProgress();
    progressBar.setVisible (progress >= 0.0);
    if (const auto text = captureStatus(); text.isNotEmpty())
    {
        status.setText (text, juce::dontSendNotification);
    }

    // The A/B parameter can be automated by the host.
    originalButton.setToggleState (melismaProcessor.isBypassingEdits(), juce::dontSendNotification);

    const auto tempo = melismaProcessor.tempo();
    pianoRoll.setTempoGrid (tempo.bpm, tempo.numerator, tempo.denominator, tempo.ppqAtTakeStart);

    pianoRoll.setPlayheadSeconds (melismaProcessor.outputToSourceSeconds (melismaProcessor.playheadSeconds()));
    if (playButton.getButtonText() == "Stop" && !melismaProcessor.isPlaying())
    {
        updateButtons(); // playback reached the end
    }
}
} // namespace melisma::plugin
