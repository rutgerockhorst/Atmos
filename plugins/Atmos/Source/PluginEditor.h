#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

class AtmosEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit AtmosEditor(AtmosProcessor&);
    ~AtmosEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    static constexpr int kKnobs = 7;
    AtmosProcessor& proc;

    std::array<juce::Slider, kKnobs> knobs;
    std::array<juce::Label, kKnobs> labels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attachments;

    juce::ComboBox character;
    juce::ToggleButton freeze { "Freeze" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> characterAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAttachment;

    int lastCharacter = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AtmosEditor)
};
