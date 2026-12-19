#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace atmos::params;

namespace {
enum Index { kMix, kDecay, kSize, kPreDelay, kTone, kDiffusion, kMod, kCharacter, kFreeze };
}

AtmosProcessor::AtmosProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameterLayout())
{
    for (size_t i = 0; i < table.size(); ++i)
        raw[i] = apvts.getRawParameterValue(table[i].id);
    apvts.state.setProperty("stateVersion", stateVersion, nullptr);
}

juce::AudioProcessorValueTreeState::ParameterLayout AtmosProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& s : table) {
        const juce::ParameterID pid { s.id, s.version };
        switch (s.kind) {
            case Kind::Float:
                layout.add(std::make_unique<juce::AudioParameterFloat>(
                    pid, s.name, juce::NormalisableRange<float>(s.min, s.max, s.step, s.skew), s.def));
                break;
            case Kind::Choice:
                layout.add(std::make_unique<juce::AudioParameterChoice>(
                    pid, s.name, juce::StringArray { characterNames[0], characterNames[1] }, static_cast<int>(s.def)));
                break;
            case Kind::Bool:
                layout.add(std::make_unique<juce::AudioParameterBool>(pid, s.name, s.def > 0.5f));
                break;
        }
    }
    return layout;
}

atmos::Parameters AtmosProcessor::readParameters() const
{
    atmos::Parameters p;
    p.mix        = raw[kMix]->load();
    p.decay      = raw[kDecay]->load();
    p.size       = raw[kSize]->load();
    p.preDelayMs = raw[kPreDelay]->load();
    p.tone       = raw[kTone]->load();
    p.diffusion  = raw[kDiffusion]->load();
    p.modulation = raw[kMod]->load();
    p.character  = raw[kCharacter]->load() > 0.5f ? 1 : 0;
    p.freeze     = raw[kFreeze]->load() > 0.5f;
    return p;
}

void AtmosProcessor::prepareToPlay(double sampleRate, int)
{
    reverb.setParameters(readParameters());
    reverb.prepare(sampleRate);   // allocates; snaps smoothers to the current parameters
}

bool AtmosProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo()) return false;
    return in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void AtmosProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0) return;

    // Mono in, stereo out: channel 1 holds no input, so feed it the left input.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom(1, 0, buffer, 0, 0, n);

    reverb.setParameters(readParameters());
    reverb.process(buffer.getWritePointer(0), buffer.getWritePointer(1), n);
}

juce::AudioProcessorEditor* AtmosProcessor::createEditor() { return new AtmosEditor(*this); }

void AtmosProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty("stateVersion", stateVersion, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void AtmosProcessor::setStateInformation(const void* data, int size)
{
    // Unknown IDs are ignored and missing ones keep their default (APVTS behaviour; tested).
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AtmosProcessor(); }
