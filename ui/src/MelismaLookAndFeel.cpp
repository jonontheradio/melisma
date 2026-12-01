#include "MelismaLookAndFeel.h"

#include "Theme.h"

#include <algorithm>

namespace melisma::ui
{
MelismaLookAndFeel::MelismaLookAndFeel()
{
    using namespace theme;
    setColour (juce::ResizableWindow::backgroundColourId, panel);
    setColour (juce::TextButton::buttonColourId, raised);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ComboBox::backgroundColourId, raised);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::outlineColourId, border);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::PopupMenu::backgroundColourId, raised);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, border);
    setColour (juce::Slider::thumbColourId, juce::Colours::white);
    setColour (juce::TooltipWindow::backgroundColourId, raised);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, border);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, textDim);
}

void MelismaLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                               bool highlighted, bool down)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = button.getToggleState();
    const auto base = button.findColour (juce::TextButton::buttonColourId);
    auto fill =
        on ? button.findColour (juce::TextButton::buttonOnColourId) : (highlighted ? base.brighter (0.08f) : base);
    if (button.getRadioGroupId() != 0)
    {
        // Segmented control: the selected segment is a raised chip, the others are flat.
        fill = on ? theme::raisedHover.brighter (0.12f)
                  : (highlighted ? theme::raisedHover.withAlpha (0.6f) : juce::Colours::transparentBlack);
    }
    if (down)
    {
        fill = fill.brighter (0.08f);
    }
    if (!button.isEnabled())
    {
        fill = fill.withMultipliedAlpha (0.5f);
    }
    g.setColour (fill);
    g.fillRoundedRectangle (bounds, theme::smallRadius);
}

void MelismaLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));
    const bool segmented = button.getRadioGroupId() != 0;
    const auto colour = button.getToggleState() ? juce::Colours::white : (segmented ? theme::textDim : theme::text);
    g.setColour (button.isEnabled() ? colour : theme::textFaint);
    g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred);
}

juce::Font MelismaLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return juce::Font (theme::font (13.0f));
}

void MelismaLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int,
                                       juce::ComboBox& box)
{
    const auto bounds =
        juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height)).reduced (0.5f);
    g.setColour (box.isMouseOver (true) ? theme::raisedHover : theme::raised);
    g.fillRoundedRectangle (bounds, theme::smallRadius);
    if (box.hasKeyboardFocus (true))
    {
        g.setColour (theme::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (bounds, theme::smallRadius, 1.0f);
    }

    // Chevron.
    const float cx = static_cast<float> (width) - 14.0f;
    const float cy = static_cast<float> (height) * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.0f);
    chevron.lineTo (cx, cy + 2.0f);
    chevron.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (theme::textDim);
    g.strokePath (chevron, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font MelismaLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return juce::Font (theme::font (13.0f));
}

void MelismaLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void MelismaLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                           float, float, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
        return;
    }
    const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const auto track = juce::Rectangle<float> (static_cast<float> (x), cy - 1.5f, static_cast<float> (width), 3.0f);
    g.setColour (theme::border);
    g.fillRoundedRectangle (track, 1.5f);

    // Fill from the default value (centre for bipolar ranges) to the thumb.
    const double zeroValue = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0 ? 0.0 : slider.getMinimum();
    const auto zeroX = slider.getPositionOfValue (zeroValue);
    const auto fill =
        juce::Rectangle<float> (std::min (zeroX, sliderPos), cy - 1.5f, std::abs (sliderPos - zeroX), 3.0f);
    g.setColour (slider.isEnabled() ? theme::accent : theme::textFaint);
    g.fillRoundedRectangle (fill, 1.5f);

    const bool active = slider.isMouseOverOrDragging() && slider.isEnabled();
    const float r = active ? 7.0f : 6.0f;
    if (active)
    {
        g.setColour (theme::accent.withAlpha (0.25f));
        g.fillEllipse (sliderPos - r - 4.0f, cy - r - 4.0f, 2.0f * r + 8.0f, 2.0f * r + 8.0f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (sliderPos - r, cy - r + 1.0f, 2.0f * r, 2.0f * r);
    g.setColour (slider.isEnabled() ? juce::Colours::white : theme::textDim);
    g.fillEllipse (sliderPos - r, cy - r, 2.0f * r, 2.0f * r);
}

juce::Label* MelismaLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (theme::font (12.5f));
    label->setJustificationType (juce::Justification::centredRight);
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::textColourId, theme::text);
    return label;
}

void MelismaLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (theme::raised);
    g.setColour (theme::border);
    g.drawRect (0, 0, width, height);
    // (Native menus cannot be rounded; keep a crisp edge.)
}

juce::Font MelismaLookAndFeel::getPopupMenuFont()
{
    return juce::Font (theme::font (13.5f));
}

juce::Font MelismaLookAndFeel::getLabelFont (juce::Label& label)
{
    return label.getFont();
}

void MelismaLookAndFeel::drawProgressBar (juce::Graphics& g, juce::ProgressBar&, int width, int height, double progress,
                                          const juce::String&)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height))
                            .withSizeKeepingCentre (static_cast<float> (width), 6.0f);
    g.setColour (theme::border);
    g.fillRoundedRectangle (bounds, 3.0f);
    g.setColour (theme::accent);
    g.fillRoundedRectangle (
        bounds.withWidth (bounds.getWidth() * static_cast<float> (juce::jlimit (0.0, 1.0, progress))), 3.0f);
}

void MelismaLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    g.setColour (theme::raised);
    g.fillRoundedRectangle (bounds, theme::smallRadius);
    g.setColour (theme::border);
    g.drawRoundedRectangle (bounds.reduced (0.5f), theme::smallRadius, 1.0f);
    g.setColour (theme::text);
    g.setFont (theme::font (12.5f));
    g.drawFittedText (text, bounds.reduced (8.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 4);
}
} // namespace melisma::ui
