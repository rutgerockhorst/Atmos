#include "PluginEditor.h"

namespace {
const juce::Colour kBg     { 0xff171b22 };
const juce::Colour kText   { 0xffe6edf5 };
const juce::Colour kDim    { 0xff7d91a8 };
const juce::Colour kAccent { 0xff6fb3e0 };

constexpr int kW = 640, kH = 320, kMargin = 20, kKnobW = 84, kKnobH = 150, kKnobTop = 110;

// Knob order matches the first seven entries of the parameter table.
constexpr const char* kLabels[] = { "MIX", "DECAY", "SIZE", "PRE-DELAY", "TONE", "DIFFUSION", "MOD" };
}

AtmosEditor::AtmosEditor(AtmosProcessor& p) : AudioProcessorEditor(&p), proc(p)
{
    for (int i = 0; i < kKnobs; ++i) {
        auto& k = knobs[(size_t) i];
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 76, 20);
        k.setColour(juce::Slider::rotarySliderFillColourId, kAccent);
        k.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible(k);

        auto& l = labels[(size_t) i];
        l.setText(kLabels[i], juce::dontSendNotification);
        l.setJustificationType(juce::Justification::centred);
        l.setColour(juce::Label::textColourId, kDim);
        addAndMakeVisible(l);

        attachments[(size_t) i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            proc.apvts, atmos::params::table[(size_t) i].id, k);
    }

    // Value text in musical units. Set after the attachment so it is not overwritten.
    knobs[0].textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + " %"; };
    knobs[1].textFromValueFunction = [this](double v) {
        const int ch = proc.apvts.getRawParameterValue("character")->load() > 0.5f ? 1 : 0;
        const float s = atmos::decaySeconds((float) v, ch);
        return s < 10.0f ? juce::String(s, 2) + " s" : juce::String(s, 1) + " s";
    };
    knobs[2].textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + " %"; };
    knobs[3].textFromValueFunction = [](double v) { return juce::String(v, 1) + " ms"; };
    knobs[4].textFromValueFunction = [](double v) { return juce::String(atmos::toneCutoffHz((float) v) / 1000.0f, 1) + " kHz"; };
    knobs[5].textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + " %"; };
    knobs[6].textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + " %"; };
    for (auto& k : knobs) k.updateText();

    character.addItem("SPACE", 1);
    character.addItem("AMBIENT", 2);
    addAndMakeVisible(character);
    characterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, "character", character);

    freeze.setColour(juce::ToggleButton::textColourId, kText);
    freeze.setColour(juce::ToggleButton::tickColourId, kAccent);
    addAndMakeVisible(freeze);
    freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, "freeze", freeze);

    setSize(kW, kH);
    startTimerHz(10);
}

AtmosEditor::~AtmosEditor() { stopTimer(); }

void AtmosEditor::timerCallback()
{
    // Decay text depends on Character; refresh it when Character changes.
    const int ch = proc.apvts.getRawParameterValue("character")->load() > 0.5f ? 1 : 0;
    if (ch != lastCharacter) { lastCharacter = ch; knobs[1].updateText(); }
}

void AtmosEditor::paint(juce::Graphics& g)
{
    g.fillAll(kBg);
    g.setColour(kText);
    g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
    g.drawText("ATMOS", kMargin, 16, 200, 34, juce::Justification::centredLeft);
    g.setColour(kDim);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText("STEREO ALGORITHMIC REVERB", kMargin + 2, 48, 260, 18, juce::Justification::centredLeft);
    g.drawHorizontalLine(84, (float) kMargin, (float) (kW - kMargin));
}

void AtmosEditor::resized()
{
    character.setBounds(kW - kMargin - 230, 22, 120, 28);
    freeze.setBounds(kW - kMargin - 100, 22, 100, 28);

    const int span = (kW - 2 * kMargin - kKnobW) / (kKnobs - 1);   // even spacing, one grid
    for (int i = 0; i < kKnobs; ++i) {
        const int x = kMargin + i * span;
        labels[(size_t) i].setBounds(x, kKnobTop - 18, kKnobW, 18);
        knobs[(size_t) i].setBounds(x, kKnobTop, kKnobW, kKnobH);
    }
}
