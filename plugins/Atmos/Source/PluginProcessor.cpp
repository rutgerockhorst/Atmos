#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace atmos::params;

namespace {
constexpr int kMix = indexOf("mix"), kDecay = indexOf("decay"), kSize = indexOf("size"), kPreDelay = indexOf("predelay"),
              kTone = indexOf("tone"), kDiffusion = indexOf("diffusion"), kMod = indexOf("mod"), kShimmer = indexOf("shimmer"),
              kCharacter = indexOf("character"), kFreeze = indexOf("freeze"), kBypass = indexOf("bypass");
static_assert(kMix >= 0 && kDecay >= 0 && kSize >= 0 && kPreDelay >= 0 && kTone >= 0 && kDiffusion >= 0 && kMod >= 0
              && kShimmer >= 0 && kCharacter >= 0 && kFreeze >= 0 && kBypass >= 0, "parameter table is missing an ID");
}

AtmosProcessor::AtmosProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameterLayout()),
      presets(apvts)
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
    p.shimmer    = raw[kShimmer]->load();
    p.character  = raw[kCharacter]->load() > 0.5f ? 1 : 0;
    p.freeze     = raw[kFreeze]->load() > 0.5f;
    p.power      = raw[kBypass]->load() < 0.5f;
    return p;
}

juce::AudioProcessorParameter* AtmosProcessor::getBypassParameter() const
{
    return apvts.getParameter("bypass");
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

void AtmosProcessor::runEngine(juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0) return;

    // Mono in, stereo out: channel 1 holds no input, so feed it the left input.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom(1, 0, buffer, 0, 0, n);

    auto p = readParameters();
    if (forceBypass) p.power = false;
    reverb.setParameters(p);
    reverb.process(buffer.getWritePointer(0), buffer.getWritePointer(1), n);
}

void AtmosProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    runEngine(buffer, false);
}

// Hosts that bypass without using the bypass parameter call this: keep the tail ringing.
void AtmosProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    runEngine(buffer, true);
}

juce::AudioProcessorEditor* AtmosProcessor::createEditor() { return new AtmosEditor(*this); }

void AtmosProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty("stateVersion", stateVersion, nullptr);
    state.setProperty("presetName", presets.getCurrentName(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void AtmosProcessor::setStateInformation(const void* data, int size)
{
    // Unknown IDs are ignored and missing ones keep their default (APVTS behaviour; tested).
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(apvts.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            const auto name = tree.getProperty("presetName").toString();
            apvts.replaceState(tree);
            presets.restoreName(name);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AtmosProcessor(); }
