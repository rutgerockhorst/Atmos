// Atmos editor (v04): the concept panel from "Reverb algo research pt 2" made functional.
// Native JUCE, no image assets: everything is drawn in code, so it renders headless.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

namespace atmos::ui {

class LookAndFeel : public juce::LookAndFeel_V4 {
public:
    LookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float startAngle,
                          float endAngle, juce::Slider&) override;
};

// SPACE | AMBIENT selector bound to the "character" parameter.
class SegmentedChoice : public juce::Component {
public:
    SegmentedChoice(juce::RangedAudioParameter& param, juce::StringArray labels);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    juce::StringArray labels;
    int index = 0;
    juce::ParameterAttachment attachment;
};

// Freeze row: title, subtitle and snowflake; the whole row toggles.
class FreezeRow : public juce::Component {
public:
    explicit FreezeRow(juce::RangedAudioParameter& param);
    void setReleasedByBypass(bool r) { if (r != released) { released = r; repaint(); } }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    bool on = false, released = false;   // bypass releases Freeze in the engine; show it
    juce::ParameterAttachment attachment;
};

// Power pill in the header, bound to "bypass": ACTIVE (green) or BYPASSED (grey).
class PowerPill : public juce::Component {
public:
    explicit PowerPill(juce::RangedAudioParameter& param);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    bool bypassed = false;
    juce::ParameterAttachment attachment;
};

// Preset bar: previous arrow, name (click for the menu), next arrow.
class PresetBox : public juce::Component {
public:
    std::function<void(int)> onStep;
    std::function<void()> onMenu;
    void setPresetName(const juce::String& name, bool modified);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    juce::String text;
    bool dirty = false;
};

} // namespace atmos::ui

class AtmosEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit AtmosEditor(AtmosProcessor&);
    ~AtmosEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = 760, kHeight = 520;

private:
    void timerCallback() override;
    void showPresetMenu();
    void handleMenuResult(int result);
    void savePresetChosen(const juce::File& f);
    void loadPresetChosen(const juce::File& f);
    void updateValueText(int knob);

    AtmosProcessor& proc;
    atmos::ui::LookAndFeel lnf;

    static constexpr int kKnobs = 8;
    std::array<juce::Slider, kKnobs> knobs;
    std::array<juce::Label, kKnobs> names, values;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, kKnobs> attachments;

    atmos::ui::SegmentedChoice character;
    atmos::ui::FreezeRow freeze;
    atmos::ui::PowerPill power;
    atmos::ui::PresetBox presetBox;
    std::unique_ptr<juce::FileChooser> chooser;
    int lastCharacter = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AtmosEditor)
};
