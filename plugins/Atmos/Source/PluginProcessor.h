#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "AtmosParams.h"
#include "PresetManager.h"
#include "dsp/AtmosReverb.h"

class AtmosProcessor : public juce::AudioProcessor {
public:
    AtmosProcessor();
    ~AtmosProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    // The "bypass" parameter is the host's bypass: bypassing keeps the reverb running so tails ring out.
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Atmos"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 60.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    PresetManager presets;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    atmos::Parameters readParameters() const;

private:
    void runEngine(juce::AudioBuffer<float>&, bool forceBypass);

    std::array<std::atomic<float>*, atmos::params::table.size()> raw {};
    atmos::Reverb reverb;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AtmosProcessor)
};
