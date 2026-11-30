#pragma once

#include <melisma/core/synthesis/Voices.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

namespace melisma::ui
{
/** Controls for the extra voices (doubles and harmonies). Each voice has an
    on/off switch, what it sings, a level and a pan. The background is
    transparent: the editor draws the card. */
class VoicesPanel final : public juce::Component
{
public:
    VoicesPanel();

    void setVoices (const synthesis::VoiceStack& voices);
    const synthesis::VoiceStack& getVoices() const { return stack; }

    /** Shows "rendering" next to the title while voices are being rendered. */
    void setBusy (bool isBusy);

    /** Called after any change, with the new stack. */
    std::function<void (const synthesis::VoiceStack&)> onChange;

    /** The "what it sings" choices: double, or a harmony of N scale steps. */
    struct Part
    {
        const char* name;
        synthesis::VoiceType type;
        int steps;
    };
    static const std::array<Part, 9>& parts();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row
    {
        juce::TextButton enable;
        juce::ComboBox part;
        juce::Slider level;
        juce::Slider pan;
    };

    void changed (std::size_t index);
    void refresh();

    synthesis::VoiceStack stack;
    std::array<std::unique_ptr<Row>, synthesis::maxVoices> rows;
    bool busy = false;
};
} // namespace melisma::ui
