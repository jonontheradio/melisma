#include "PluginEditor.h"

#include "AudioFileWriter.h"
#include "Theme.h"

#include <melisma/core/Version.h>
#include <melisma/core/editor/Correction.h>
#include <melisma/core/model/MidiExport.h>
#include <melisma/core/music/Scale.h>

#include <algorithm>

namespace melisma::plugin
{
namespace
{
constexpr int headerHeight = 56;
constexpr int toolbarHeight = 46;
constexpr int sideWidth = 300;
constexpr int minWidth = 1240;
constexpr int minHeight = 640; // the side panel needs it

using Tool = ui::PianoRoll::Tool;
constexpr std::array<std::pair<Tool, ui::icons::Icon>, 7> toolIcons{{
    {Tool::main, ui::icons::Icon::pitchTool},
    {Tool::drift, ui::icons::Icon::driftTool},
    {Tool::vibrato, ui::icons::Icon::vibratoTool},
    {Tool::formant, ui::icons::Icon::formantTool},
    {Tool::gain, ui::icons::Icon::gainTool},
    {Tool::transition, ui::icons::Icon::transitionTool},
    {Tool::split, ui::icons::Icon::splitTool},
}};

void styleSlider (juce::Slider& s, double min, double max, double step, const juce::String& suffix, int textWidth)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, textWidth, 22);
    s.setRange (min, max, step);
    s.setTextValueSuffix (suffix);
}

void drawCard (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title)
{
    const auto r = area.toFloat();
    g.setColour (ui::theme::raised);
    g.fillRoundedRectangle (r, ui::theme::radius);
    g.setColour (ui::theme::border.withAlpha (0.7f));
    g.drawRoundedRectangle (r.reduced (0.5f), ui::theme::radius, 1.0f);
    g.setColour (ui::theme::textFaint);
    g.setFont (ui::theme::font (10.5f, true));
    g.drawText (title.toUpperCase(), area.reduced (14, 10).removeFromTop (14), juce::Justification::topLeft);
}
} // namespace

MelismaEditor::MelismaEditor (MelismaProcessor& p)
    : AudioProcessorEditor (p)
    , melismaProcessor (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (pianoRoll);
    addAndMakeVisible (inspector);

    for (auto* c : std::initializer_list<juce::Component*>{&captureButton,
                                                           &openButton,
                                                           &playButton,
                                                           &loopButton,
                                                           &originalButton,
                                                           &undoButton,
                                                           &redoButton,
                                                           &fitButton,
                                                           &exportButton,
                                                           &midiButton,
                                                           &status,
                                                           &snapBox,
                                                           &rootBox,
                                                           &scaleBox,
                                                           &detectKeyButton,
                                                           &referenceSlider,
                                                           &engineBox,
                                                           &correctPitchSlider,
                                                           &correctDriftSlider,
                                                           &correctButton,
                                                           &quantizeSlider,
                                                           &gridBox,
                                                           &quantizeButton,
                                                           &correctionTab,
                                                           &voicesTab})
    {
        addAndMakeVisible (c);
    }
    addChildComponent (progressBar);
    addChildComponent (voicesPanel);

    // ---- Header ----
    for (auto* b : {&playButton, &loopButton, &originalButton, &undoButton, &redoButton, &fitButton})
    {
        b->setGhost (true);
    }
    captureButton.setOnColour (ui::theme::record);
    captureButton.onClick = [this] { captureAgain(); };
    openButton.onClick = [this] { chooseFile(); };
    playButton.onClick = [this] { togglePlay(); };
    loopButton.setClickingTogglesState (true);
    loopButton.setToggleState (melismaProcessor.isLooping(), juce::dontSendNotification);
    loopButton.onClick = [this] { melismaProcessor.setLooping (loopButton.getToggleState()); };
    originalButton.setClickingTogglesState (true);
    originalButton.setOnColour (ui::theme::blobSelected);
    originalButton.onClick = [this] { melismaProcessor.setBypassEdits (originalButton.getToggleState()); };
    undoButton.onClick = [this] { pianoRoll.undo(); };
    redoButton.onClick = [this] { pianoRoll.redo(); };
    fitButton.onClick = [this] { pianoRoll.fitToContent(); };
    exportButton.onClick = [this] { exportWav(); };
    midiButton.onClick = [this] { saveMidi(); };
    midiButton.onDragOut = [this] { dragMidi(); };
    status.setFont (ui::theme::font (13.0f));
    status.setColour (juce::Label::textColourId, ui::theme::textDim);
    status.setJustificationType (juce::Justification::centredLeft);
    status.setText ("Melisma " + juce::String (std::string (libraryVersionString())), juce::dontSendNotification);

    // ---- Toolbar: tools ----
    for (std::size_t i = 0; i < toolIcons.size(); ++i)
    {
        const auto [tool, icon] = toolIcons[i];
        toolButtons[i] = std::make_unique<ui::IconButton> (
            ui::PianoRoll::toolName (tool) + "  (" + juce::String (static_cast<int> (i) + 1) + ")", icon);
        toolButtons[i]->setRadioGroupId (1);
        toolButtons[i]->setGhost (true);
        toolButtons[i]->setClickingTogglesState (true);
        toolButtons[i]->onClick = [this, t = tool] { selectTool (t); };
        addAndMakeVisible (*toolButtons[i]);
    }
    toolButtons[0]->setToggleState (true, juce::dontSendNotification);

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
    detectKeyButton.setTooltip ("Guess the key from the notes");
    detectKeyButton.onClick = [this] { detectKey(); };

    styleSlider (referenceSlider, 415.0, 466.0, 0.1, " Hz", 70);
    referenceSlider.setValue (440.0, juce::dontSendNotification);
    referenceSlider.setDoubleClickReturnValue (true, 440.0);
    referenceSlider.setTooltip ("Reference tuning (A4)");
    referenceSlider.onValueChange = [this] { updateTuning(); };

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

    // ---- Correction card ----
    styleSlider (correctPitchSlider, 0.0, 100.0, 1.0, " %", 54);
    styleSlider (correctDriftSlider, 0.0, 100.0, 1.0, " %", 54);
    correctPitchSlider.setValue (100.0, juce::dontSendNotification);
    correctDriftSlider.setValue (0.0, juce::dontSendNotification);
    correctButton.setPrimary (true);
    correctButton.onClick = [this] { applyCorrection(); };
    styleSlider (quantizeSlider, 0.0, 100.0, 1.0, " %", 54);
    quantizeSlider.setValue (100.0, juce::dontSendNotification);
    quantizeSlider.setTooltip ("How far note starts move to the grid");
    gridBox.addItem ("1/4", 1);
    gridBox.addItem ("1/8", 2);
    gridBox.addItem ("1/16", 3);
    gridBox.addItem ("1/32", 4);
    gridBox.setSelectedId (3, juce::dontSendNotification);
    gridBox.setTooltip ("Quantize grid");
    quantizeButton.onClick = [this] { applyQuantize(); };

    // ---- Lower card tabs: correction / voices ----
    for (auto* tab : {&correctionTab, &voicesTab})
    {
        tab->setRadioGroupId (2);
        tab->setClickingTogglesState (true);
    }
    correctionTab.onClick = [this] { showLowerTab (false); };
    voicesTab.onClick = [this] { showLowerTab (true); };
    voicesTab.setTooltip ("Doubles and harmonies generated from the take");
    voicesPanel.setVoices (melismaProcessor.voices());
    voicesPanel.onChange = [this] (const synthesis::VoiceStack& v) { melismaProcessor.setVoices (v); };

    // ---- Piano roll ----
    pianoRoll.onEdit = [this]
    {
        updateButtons();
        inspector.refresh();
        melismaProcessor.notifyEdited();
    };
    pianoRoll.onSelectionChanged = [this]
    {
        inspector.refresh();
        const auto current = static_cast<std::size_t> (pianoRoll.getTool());
        toolButtons[current]->setToggleState (true, juce::dontSendNotification);
    };
    pianoRoll.onSeek = [this] (double seconds)
    { melismaProcessor.seek (melismaProcessor.sourceToOutputSeconds (seconds)); };

    setResizable (true, true);
    setResizeLimits (minWidth, minHeight, 3200, 2000);
    restoreSettings();
    showLowerTab (static_cast<bool> (melismaProcessor.editorSettings().getProperty ("voicesTab", false)));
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
    setLookAndFeel (nullptr);
}

void MelismaEditor::paint (juce::Graphics& g)
{
    using namespace ui;
    g.fillAll (theme::panel);

    // Brand: a small mark and the name.
    {
        const auto mark = brandArea.withWidth (26).withSizeKeepingCentre (26, 26).toFloat();
        g.setGradientFill (juce::ColourGradient (theme::accent, mark.getX(), mark.getY(), juce::Colour (0xffb57bff),
                                                 mark.getRight(), mark.getBottom(), false));
        g.fillRoundedRectangle (mark, 7.0f);
        juce::Path wave;
        const float w = mark.getWidth() - 10.0f;
        for (int k = 0; k <= 24; ++k)
        {
            const float x = mark.getX() + 5.0f + w * static_cast<float> (k) / 24.0f;
            const float y = mark.getCentreY()
                            - 4.5f * std::sin (static_cast<float> (k) / 24.0f * 2.0f * juce::MathConstants<float>::pi);
            if (k == 0)
            {
                wave.startNewSubPath (x, y);
            }
            else
            {
                wave.lineTo (x, y);
            }
        }
        g.setColour (juce::Colours::white);
        g.strokePath (wave, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (theme::text);
        g.setFont (theme::font (17.0f, true));
        g.drawText ("Melisma", brandArea.withTrimmedLeft (36), juce::Justification::centredLeft);
    }

    // Segments: groups of related buttons on one rounded background.
    for (const auto& seg : {transportSegment, historySegment, toolsSegment})
    {
        if (!seg.isEmpty())
        {
            g.setColour (theme::segment);
            g.fillRoundedRectangle (seg.toFloat(), theme::smallRadius + 3.0f);
            g.setColour (theme::border.withAlpha (0.6f));
            g.drawRoundedRectangle (seg.toFloat().reduced (0.5f), theme::smallRadius + 3.0f, 1.0f);
        }
    }

    // Status pill.
    if (!statusPill.isEmpty())
    {
        const auto pill = statusPill.toFloat();
        g.setColour (theme::background);
        g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
        g.setColour (theme::border.withAlpha (0.6f));
        g.drawRoundedRectangle (pill.reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);
        const bool recording = melismaProcessor.captureState() == MelismaProcessor::CaptureState::recording;
        const bool armed = melismaProcessor.captureState() == MelismaProcessor::CaptureState::armed;
        const auto dot = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({pill.getX() + 18.0f, pill.getCentreY()});
        const auto dotColour = recording ? theme::record : (armed ? theme::record.withAlpha (0.5f) : theme::success);
        g.setColour (dotColour.withAlpha (0.25f));
        g.fillEllipse (dot.expanded (4.0f));
        g.setColour (dotColour);
        g.fillEllipse (dot);
    }

    // One hairline under the bars and one beside the side panel.
    g.setColour (theme::border);
    g.fillRect (toolbarArea.withTop (toolbarArea.getBottom() - 1));
    g.fillRect (sideArea.withWidth (1));

    // Side cards.
    drawCard (g, inspectorCard, "Note");
    drawCard (g, correctionCard, {});
    g.setColour (theme::background.withAlpha (0.6f));
    g.fillRoundedRectangle (tabsSegment.toFloat(), theme::smallRadius + 2.0f);
    g.setColour (theme::textDim);
    g.setFont (theme::font (12.5f));
    const auto labelFor = [&] (const juce::Slider& s, const char* text)
    {
        g.drawText (text, s.getBounds().withX (correctionCard.getX() + 14).withWidth (60),
                    juce::Justification::centredLeft);
    };
    g.setColour (theme::textFaint);
    g.setFont (theme::font (11.0f, true));
    g.drawText ("A4", referenceSlider.getBounds().withX (referenceSlider.getX() - 26).withWidth (24),
                juce::Justification::centredRight);
    g.setColour (theme::textDim);
    g.setFont (theme::font (12.5f));
    if (correctButton.isVisible())
    {
        labelFor (correctPitchSlider, "Pitch");
        labelFor (correctDriftSlider, "Drift");
        g.drawText ("Time", gridBox.getBounds().withX (correctionCard.getX() + 14).withWidth (60),
                    juce::Justification::centredLeft);
        g.setColour (theme::textFaint);
        g.setFont (theme::font (11.5f));
        g.drawFittedText ("Applies to the selected notes, or to all of them if none is selected.",
                          correctionCard.reduced (14, 0).withTop (correctButton.getBottom() + 6).withHeight (30),
                          juce::Justification::topLeft, 2);
    }

    if (fileDragOver)
    {
        const auto r = pianoRoll.getBounds().toFloat().reduced (12.0f);
        g.setColour (theme::accentSoft);
        g.fillRoundedRectangle (r, theme::radius);
        g.setColour (theme::accent);
        g.drawRoundedRectangle (r, theme::radius, 2.0f);
    }
}

void MelismaEditor::resized()
{
    saveSettings();
    using ui::theme::gap;
    auto area = getLocalBounds();

    // ---- Header ----
    headerArea = area.removeFromTop (headerHeight);
    auto header = headerArea.reduced (gap * 2, 11);
    brandArea = header.removeFromLeft (128);
    captureButton.setBounds (header.removeFromLeft (104));
    header.removeFromLeft (6);
    openButton.setBounds (header.removeFromLeft (84));
    header.removeFromLeft (gap * 2);
    transportSegment = header.removeFromLeft (3 + 38 + 2 + 34 + 2 + 66 + 3);
    {
        auto seg = transportSegment.reduced (3);
        playButton.setBounds (seg.removeFromLeft (38));
        seg.removeFromLeft (2);
        loopButton.setBounds (seg.removeFromLeft (34));
        seg.removeFromLeft (2);
        originalButton.setBounds (seg);
    }

    exportButton.setBounds (header.removeFromRight (96));
    header.removeFromRight (6);
    midiButton.setBounds (header.removeFromRight (84));
    header.removeFromRight (gap * 2);
    historySegment = header.removeFromRight (3 + 34 * 3 + 4 + 3);
    {
        auto seg = historySegment.reduced (3);
        undoButton.setBounds (seg.removeFromLeft (34));
        seg.removeFromLeft (2);
        redoButton.setBounds (seg.removeFromLeft (34));
        seg.removeFromLeft (2);
        fitButton.setBounds (seg);
    }
    header.removeFromRight (gap * 2);
    header.removeFromLeft (gap * 2);
    statusPill = header;
    auto pill = statusPill.reduced (16, 0).withTrimmedLeft (18);
    progressBar.setBounds (pill.removeFromRight (std::min (160, pill.getWidth() / 3)).reduced (0, 11));
    status.setBounds (pill);

    // ---- Toolbar ----
    toolbarArea = area.removeFromTop (toolbarHeight);
    auto bar = toolbarArea.reduced (gap * 2, 6).withTrimmedBottom (1);
    toolsSegment = bar.removeFromLeft (3 + static_cast<int> (toolButtons.size()) * 34 + 3);
    {
        auto seg = toolsSegment.reduced (3);
        for (auto& b : toolButtons)
        {
            b->setBounds (seg.removeFromLeft (34));
        }
    }
    toolbarGroups[0] = toolsSegment;
    const auto controls = [] (juce::Rectangle<int> r) { return r.reduced (0, 2); };
    bar.removeFromLeft (gap * 2);
    toolbarGroups[1] = bar.withWidth (148);
    snapBox.setBounds (controls (bar.removeFromLeft (148)));
    bar.removeFromLeft (gap * 2);
    toolbarGroups[2] = bar;
    rootBox.setBounds (controls (bar.removeFromLeft (62)));
    bar.removeFromLeft (4);
    scaleBox.setBounds (controls (bar.removeFromLeft (150)));
    bar.removeFromLeft (4);
    detectKeyButton.setBounds (controls (bar.removeFromLeft (64)));
    bar.removeFromLeft (gap * 2 + 26); // room for the "A4" label
    referenceSlider.setBounds (bar.removeFromLeft (200));
    engineBox.setBounds (controls (bar.removeFromRight (156)));
    toolbarGroups[3] = engineBox.getBounds();

    // ---- Side panel ----
    sideArea = area.removeFromRight (sideWidth);
    auto side = sideArea.reduced (12);
    correctionCard = side.removeFromBottom (252);
    side.removeFromBottom (12);
    inspectorCard = side;
    inspector.setBounds (inspectorCard.reduced (4, 24).withTrimmedBottom (-20));

    auto card = correctionCard.reduced (14, 12);
    tabsSegment = card.removeFromTop (30);
    auto tabs = tabsSegment.reduced (3);
    correctionTab.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2));
    voicesTab.setBounds (tabs);
    card.removeFromTop (10);
    voicesPanel.setBounds (card);
    correctPitchSlider.setBounds (card.removeFromTop (30).withTrimmedLeft (52));
    card.removeFromTop (6);
    correctDriftSlider.setBounds (card.removeFromTop (30).withTrimmedLeft (52));
    card.removeFromTop (6);
    auto timeRow = card.removeFromTop (30).withTrimmedLeft (52);
    gridBox.setBounds (timeRow.removeFromLeft (66).reduced (0, 2));
    timeRow.removeFromLeft (6);
    quantizeSlider.setBounds (timeRow);
    card.removeFromTop (12);
    auto buttons = card.removeFromTop (34);
    correctButton.setBounds (buttons.removeFromLeft ((buttons.getWidth() - ui::theme::gap) / 2));
    buttons.removeFromLeft (ui::theme::gap);
    quantizeButton.setBounds (buttons);

    pianoRoll.setBounds (area);
}

void MelismaEditor::selectTool (ui::PianoRoll::Tool tool)
{
    pianoRoll.setTool (tool);
    pianoRoll.grabKeyboardFocus();
}

void MelismaEditor::showLowerTab (bool voices)
{
    correctionTab.setToggleState (!voices, juce::dontSendNotification);
    voicesTab.setToggleState (voices, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*>{&correctPitchSlider, &correctDriftSlider, &correctButton,
                                                           &quantizeSlider, &gridBox, &quantizeButton})
    {
        c->setVisible (!voices);
    }
    voicesPanel.setVisible (voices);
    melismaProcessor.editorSettings().setProperty ("voicesTab", voices, nullptr);
    repaint();
}

void MelismaEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    fileDragOver = true;
    repaint();
}

void MelismaEditor::fileDragExit (const juce::StringArray&)
{
    fileDragOver = false;
    repaint();
}

void MelismaEditor::togglePlay()
{
    melismaProcessor.setPlaying (!melismaProcessor.isPlaying());
    updateButtons();
}

void MelismaEditor::updateButtons()
{
    const bool playingNow = melismaProcessor.isPlaying();
    playButton.setIcon (playingNow ? ui::icons::Icon::stop : ui::icons::Icon::play);
    playButton.setToggleState (playingNow, juce::dontSendNotification);
    undoButton.setEnabled (pianoRoll.history().canUndo());
    redoButton.setEnabled (pianoRoll.history().canRedo());
    undoButton.setTooltip ("Undo " + juce::String (pianoRoll.history().undoName()) + " (cmd+Z)");
    redoButton.setTooltip ("Redo " + juce::String (pianoRoll.history().redoName()) + " (shift+cmd+Z)");
    const bool hasTake = melismaProcessor.currentTake() != nullptr;
    exportButton.setEnabled (hasTake);
    midiButton.setEnabled (hasTake);
    correctButton.setEnabled (hasTake);
    quantizeButton.setEnabled (hasTake);
    fitButton.setEnabled (hasTake);
}

void MelismaEditor::timerCallback()
{
    if (melismaProcessor.takeNewTake())
    {
        showTake();
    }

    progress = melismaProcessor.analysisProgress();
    progressBar.setVisible (progress >= 0.0);
    voicesPanel.setBusy (melismaProcessor.isRenderingVoices());
    if (const auto text = captureStatus(); text.isNotEmpty())
    {
        status.setText (text, juce::dontSendNotification);
    }
    repaint (statusPill); // the state dot

    // The A/B parameter can be automated by the host.
    originalButton.setToggleState (melismaProcessor.isBypassingEdits(), juce::dontSendNotification);

    const auto tempo = melismaProcessor.tempo();
    pianoRoll.setTempoGrid (tempo.bpm, tempo.numerator, tempo.denominator, tempo.ppqAtTakeStart);

    pianoRoll.setPlayheadSeconds (melismaProcessor.outputToSourceSeconds (melismaProcessor.playheadSeconds()));
    if (playButton.getToggleState() != melismaProcessor.isPlaying())
    {
        updateButtons(); // playback stopped by itself (end of take)
    }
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

juce::String MelismaEditor::writeMidi (const juce::File& file)
{
    const auto* take = melismaProcessor.currentTake();
    if (take == nullptr || take->notes().empty())
    {
        return "No notes to export yet";
    }
    model::MidiExportSettings settings;
    settings.referenceHz = referenceSlider.getValue();
    if (const auto tempo = melismaProcessor.tempo(); tempo.valid())
    {
        // Keep the take where it lies in its bar, so the clip lines up when dropped on a bar line.
        settings.bpm = tempo.bpm;
        settings.numerator = tempo.numerator;
        settings.denominator = tempo.denominator;
        settings.startOffsetBeats = std::max (0.0, tempo.ppqAtTakeStart - tempo.barStartPpq);
    }
    const auto bytes = model::exportMidi (*take, settings);
    file.deleteFile();
    if (!file.replaceWithData (bytes.data(), bytes.size()))
    {
        return "Could not write " + file.getFullPathName();
    }
    return {};
}

void MelismaEditor::dragMidi()
{
    const auto name = juce::File (melismaProcessor.loadedFileName()).getFileNameWithoutExtension();
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ((name.isEmpty() ? juce::String ("Melisma") : name) + " melody.mid");
    if (const auto error = writeMidi (file); error.isNotEmpty())
    {
        status.setText (error, juce::dontSendNotification);
        return;
    }
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({file.getFullPathName()}, false, this);
}

void MelismaEditor::saveMidi()
{
    if (melismaProcessor.currentTake() == nullptr)
    {
        status.setText ("No notes to export yet", juce::dontSendNotification);
        return;
    }
    const auto suggested =
        juce::File::getSpecialLocation (juce::File::userMusicDirectory)
            .getChildFile (juce::File (melismaProcessor.loadedFileName()).getFileNameWithoutExtension()
                           + " (Melisma).mid");
    chooser = std::make_unique<juce::FileChooser> ("Export the melody as MIDI", suggested, "*.mid");
    // JUCE's chooser flags are an int bitmask.
    // NOLINTBEGIN(bugprone-signed-bitwise)
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult() == juce::File{})
                              {
                                  return;
                              }
                              const auto file = fc.getResult().withFileExtension (".mid");
                              const auto error = writeMidi (file);
                              status.setText (error.isEmpty() ? "Exported " + file.getFileName() : error,
                                              juce::dontSendNotification);
                          });
    // NOLINTEND(bugprone-signed-bitwise)
}

void MelismaEditor::restoreSettings()
{
    const auto& s = melismaProcessor.editorSettings();
    rootBox.setSelectedId (static_cast<int> (s.getProperty ("root", 0)) + 1, juce::dontSendNotification);
    scaleBox.setSelectedId (static_cast<int> (s.getProperty ("scale", static_cast<int> (music::ScaleType::chromatic)))
                                + 1,
                            juce::dontSendNotification);
    referenceSlider.setValue (s.getProperty ("referenceHz", 440.0), juce::dontSendNotification);
    snapBox.setSelectedId (s.getProperty ("snap", 1), juce::sendNotificationSync);
    const int width = std::max (minWidth, static_cast<int> (s.getProperty ("width", 1400)));
    const int height = std::max (minHeight, static_cast<int> (s.getProperty ("height", 760)));
    settingsRestored = true;
    setSize (width, height);
    updateTuning();
}

void MelismaEditor::saveSettings()
{
    if (!settingsRestored)
    {
        return; // e.g. resized() while the window is being built
    }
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
            return "Ready to capture: start playback in the host";
        case State::recording:
            return "Recording " + juce::String (melismaProcessor.capturedSeconds(), 1) + " s - stop the host when done";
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
    melismaProcessor.setTuning (tuning);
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

std::vector<model::NoteId> MelismaEditor::targetNotes()
{
    auto ids = pianoRoll.selection().toVector();
    if (const auto* take = melismaProcessor.currentTake(); ids.empty() && take != nullptr)
    {
        for (const auto& n : take->notes())
        {
            ids.push_back (n.id);
        }
    }
    return ids;
}

void MelismaEditor::applyCorrection()
{
    auto* take = melismaProcessor.currentTake();
    if (take == nullptr)
    {
        return;
    }
    editor::CorrectionSettings settings;
    settings.pitchCentre = correctPitchSlider.getValue() / 100.0;
    settings.drift = correctDriftSlider.getValue() / 100.0;
    settings.tuning = pianoRoll.getTuning();
    pianoRoll.pushCommand (editor::applyCorrection (*take, targetNotes(), settings));
}

void MelismaEditor::applyQuantize()
{
    auto* take = melismaProcessor.currentTake();
    if (take == nullptr)
    {
        return;
    }
    static constexpr std::array<double, 4> gridQuarters{1.0, 0.5, 0.25, 0.125};
    editor::QuantizeSettings settings;
    settings.amount = quantizeSlider.getValue() / 100.0;
    settings.gridQuarters = gridQuarters.at (static_cast<std::size_t> (std::clamp (gridBox.getSelectedId(), 1, 4) - 1));
    if (const auto tempo = melismaProcessor.tempo(); tempo.valid())
    {
        settings.bpm = tempo.bpm;
        settings.ppqAtTakeStart = tempo.ppqAtTakeStart;
    }
    else
    {
        status.setText ("No host tempo: quantized at 120 BPM from the start of the take", juce::dontSendNotification);
    }
    pianoRoll.pushCommand (editor::quantizeTiming (*take, targetNotes(), settings));
}

} // namespace melisma::plugin
