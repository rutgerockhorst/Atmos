// Plugin-level checks with JUCE: state round trip, old/partial state, unknown IDs,
// processing at odd block sizes, mono-in layout, and editor construction.
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cstdio>

static int failures = 0, passes = 0;
static void check(bool ok, const char* name) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", name);
    (ok ? passes : failures)++;
}

static float value(AtmosProcessor& p, const char* id) { return p.apvts.getRawParameterValue(id)->load(); }
static void set(AtmosProcessor& p, const char* id, float v) {
    auto* prm = p.apvts.getParameter(id);
    prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
static juce::MemoryBlock stateFromXml(const juce::String& xmlText) {
    juce::MemoryBlock mb;
    if (auto xml = juce::parseXML(xmlText)) juce::AudioProcessor::copyXmlToBinary(*xml, mb);
    return mb;
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;

    {   // Round trip.
        AtmosProcessor a;
        set(a, "decay", 0.8f); set(a, "predelay", 120.0f); set(a, "character", 1.0f); set(a, "freeze", 1.0f);
        juce::MemoryBlock mb; a.getStateInformation(mb);
        AtmosProcessor b; b.setStateInformation(mb.getData(), (int) mb.getSize());
        check(std::abs(value(b, "decay") - 0.8f) < 1e-3f && std::abs(value(b, "predelay") - 120.0f) < 0.06f
              && value(b, "character") > 0.5f && value(b, "freeze") > 0.5f, "state round trip");
    }
    {   // Old state with only some parameters and an unknown ID: missing -> default, unknown -> ignored.
        AtmosProcessor b; set(b, "mix", 0.9f);
        auto mb = stateFromXml("<Parameters stateVersion=\"0\">"
                               "<PARAM id=\"decay\" value=\"0.7\"/>"
                               "<PARAM id=\"shimmer\" value=\"1\"/>"
                               "</Parameters>");
        b.setStateInformation(mb.getData(), (int) mb.getSize());
        check(std::abs(value(b, "decay") - 0.7f) < 1e-3f, "partial state: stored value loads");
        check(std::abs(value(b, "mix") - 0.30f) < 1e-3f, "partial state: missing parameter at default");
        check(b.apvts.getParameter("shimmer") == nullptr, "partial state: unknown id ignored");
    }
    {   // Processing at the sizes the playbook asks for, including 1 and 7 samples.
        bool finite = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int bs : { 1, 7, 64 }) {
                AtmosProcessor p; p.setRateAndBufferSizeDetails(sr, bs); p.prepareToPlay(sr, bs);
                juce::AudioBuffer<float> buf(2, bs); juce::MidiBuffer midi;
                for (int blk = 0; blk < 2000 / bs + 4; ++blk) {
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < bs; ++i) buf.setSample(c, i, (blk == 0 && i == 0) ? 1.0f : 0.0f);
                    p.processBlock(buf, midi);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < bs; ++i) finite &= std::isfinite(buf.getSample(c, i));
                }
            }
        check(finite, "processBlock finite at 44.1/48/96/192 kHz, blocks 1/7/64");
    }
    {   // Layouts.
        AtmosProcessor p;
        juce::AudioProcessor::BusesLayout st, mo, bad;
        st.inputBuses.add(juce::AudioChannelSet::stereo()); st.outputBuses.add(juce::AudioChannelSet::stereo());
        mo.inputBuses.add(juce::AudioChannelSet::mono());   mo.outputBuses.add(juce::AudioChannelSet::stereo());
        bad.inputBuses.add(juce::AudioChannelSet::mono());  bad.outputBuses.add(juce::AudioChannelSet::mono());
        check(p.checkBusesLayoutSupported(st) && p.checkBusesLayoutSupported(mo) && !p.checkBusesLayoutSupported(bad),
              "layouts: stereo>stereo and mono>stereo only");
    }
    {   // Editor builds and lays out without a window.
        AtmosProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        check(ed != nullptr && ed->getWidth() == 640 && ed->getHeight() == 320, "editor constructs at 640x320");
        juce::Image img(juce::Image::RGB, ed->getWidth(), ed->getHeight(), true);
        juce::Graphics g(img); ed->paintEntireComponent(g, false);
        const auto png = juce::File::getCurrentWorkingDirectory().getChildFile("atmos_editor.png");
        png.deleteFile();
        if (auto os = png.createOutputStream()) juce::PNGImageFormat().writeImageToStream(img, *os);
        check(png.existsAsFile(), "editor renders headless (atmos_editor.png)");
    }

    std::printf("\n%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
