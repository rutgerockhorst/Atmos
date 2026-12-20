// Plugin-level checks with JUCE: state round trip, v03 state loading into v04, unknown IDs,
// presets (factory by name, user file round trip, modified flag), host bypass with trails,
// processing at odd block sizes, layouts, and a headless editor render.
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "AtmosPresets.h"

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

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::File outDir = argc > 1 ? juce::File(juce::String(argv[1])) : juce::File::getCurrentWorkingDirectory();

    {   // Round trip, including the new parameters and the preset name.
        AtmosProcessor a;
        a.presets.loadFactory("Shimmer Pad");
        set(a, "decay", 0.8f); set(a, "predelay", 120.0f); set(a, "freeze", 1.0f); set(a, "bypass", 1.0f);
        juce::MemoryBlock mb; a.getStateInformation(mb);
        AtmosProcessor b; b.setStateInformation(mb.getData(), (int) mb.getSize());
        check(std::abs(value(b, "decay") - 0.8f) < 1e-3f && std::abs(value(b, "predelay") - 120.0f) < 0.06f
              && value(b, "character") > 0.5f && value(b, "freeze") > 0.5f && value(b, "bypass") > 0.5f
              && std::abs(value(b, "shimmer") - 0.5f) < 1e-3f, "state round trip (with shimmer and bypass)");
        check(b.presets.getCurrentName() == "Shimmer Pad", "state round trip keeps the preset name");
    }
    {   // A v03 project: 9 parameters, no shimmer or bypass. New parameters load at their defaults.
        AtmosProcessor b; set(b, "shimmer", 0.9f); set(b, "bypass", 1.0f);
        auto mb = stateFromXml("<Parameters stateVersion=\"1\">"
                               "<PARAM id=\"mix\" value=\"0.4\"/><PARAM id=\"decay\" value=\"0.7\"/>"
                               "<PARAM id=\"size\" value=\"0.5\"/><PARAM id=\"predelay\" value=\"30\"/>"
                               "<PARAM id=\"tone\" value=\"0.65\"/><PARAM id=\"diffusion\" value=\"0.75\"/>"
                               "<PARAM id=\"mod\" value=\"0.18\"/><PARAM id=\"character\" value=\"1\"/>"
                               "<PARAM id=\"freeze\" value=\"0\"/><PARAM id=\"nonexistent\" value=\"1\"/>"
                               "</Parameters>");
        b.setStateInformation(mb.getData(), (int) mb.getSize());
        check(std::abs(value(b, "decay") - 0.7f) < 1e-3f && value(b, "character") > 0.5f, "v03 state: stored values load");
        check(value(b, "shimmer") == 0.0f && value(b, "bypass") == 0.0f, "v03 state: shimmer and bypass at their defaults");
        check(b.apvts.getParameter("nonexistent") == nullptr, "v03 state: unknown id ignored");
    }
    {   // Defaults are the start-up preset.
        AtmosProcessor p;
        const auto* hall = atmos::presets::find(atmos::presets::startupPreset);
        bool same = hall != nullptr;
        if (same) for (const auto& v : hall->values) same &= std::abs(value(p, v.id) - v.value) < 1e-4f;
        check(same && p.presets.getCurrentName() == atmos::presets::startupPreset && !p.presets.isModified(),
              "defaults equal the start-up preset; not marked modified");
    }
    {   // Factory presets by name; Freeze and Bypass untouched; modified flag; step wraps.
        AtmosProcessor p; set(p, "freeze", 1.0f);
        const bool ok = p.presets.loadFactory("Deep Space");
        check(ok && value(p, "character") > 0.5f && std::abs(value(p, "decay") - 0.85f) < 1e-3f && value(p, "freeze") > 0.5f,
              "factory preset loads by name and leaves Freeze alone");
        set(p, "mix", 0.9f);
        check(p.presets.isModified(), "editing after a preset load marks it modified");
        check(!p.presets.loadFactory("No Such Preset"), "unknown preset name refused");
        p.presets.loadFactory("Studio Room"); p.presets.step(-1);
        const auto all = p.presets.list();
        check(p.presets.getCurrentName() == all.getLast().name, "previous from the first preset wraps to the last");
    }
    {   // User preset file round trip; an older file missing "shimmer" loads it at its default.
        const auto dir = juce::File::createTempFile("atmos_presets"); dir.createDirectory();
        AtmosProcessor a; a.presets.loadFactory("Crystal Cloud"); set(a, "tone", 0.33f);
        const auto f = dir.getChildFile("My Cloud");
        check(a.presets.saveFile(f) && a.presets.getCurrentName() == "My Cloud", "user preset saves");
        AtmosProcessor b; b.presets.loadFile(f.withFileExtension(PresetManager::fileExtension));
        check(std::abs(value(b, "tone") - 0.33f) < 1e-3f && std::abs(value(b, "shimmer") - 0.8f) < 1e-3f, "user preset loads back");
        const auto old = dir.getChildFile("Old.atmospreset");
        old.replaceWithText("<AtmosPreset version=\"1\"><PARAM id=\"decay\" value=\"0.2\"/></AtmosPreset>");
        set(b, "shimmer", 0.7f);
        check(b.presets.loadFile(old) && std::abs(value(b, "decay") - 0.2f) < 1e-3f && value(b, "shimmer") == 0.0f,
              "older preset file: missing parameter goes to its default");
        dir.deleteRecursively();
    }
    {   // Host bypass parameter is "bypass"; bypassing keeps the tail and passes new input dry.
        AtmosProcessor p;
        check(p.getBypassParameter() == p.apvts.getParameter("bypass"), "host bypass parameter is 'bypass'");
        p.setRateAndBufferSizeDetails(48000, 256); p.prepareToPlay(48000, 256);
        juce::AudioBuffer<float> buf(2, 256); juce::MidiBuffer midi;
        for (int blk = 0; blk < 40; ++blk) {   // noise burst, then silence
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) buf.setSample(c, i, blk < 4 ? juce::Random::getSystemRandom().nextFloat() - 0.5f : 0.0f);
            p.processBlock(buf, midi);
        }
        double tail = 0;
        for (int blk = 0; blk < 20; ++blk) {   // host bypass via processBlockBypassed
            buf.clear(); p.processBlockBypassed(buf, midi);
            for (int i = 0; i < 256; ++i) tail += buf.getSample(0, i) * buf.getSample(0, i);
        }
        check(tail > 1e-4, "processBlockBypassed keeps the tail ringing");
    }
    {   // Processing at the sizes the playbook asks for, including 1 and 7 samples.
        bool finite = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int bs : { 1, 7, 64 }) {
                AtmosProcessor p; p.setRateAndBufferSizeDetails(sr, bs); p.prepareToPlay(sr, bs);
                set(p, "shimmer", 1.0f);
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
    {   // Editor builds without a window; render states: default, and Ambient + freeze + bypassed + edited.
        AtmosProcessor p;
        auto render = [&](const char* file) {
            std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
            const bool sizeOk = ed != nullptr && ed->getWidth() == AtmosEditor::kWidth && ed->getHeight() == AtmosEditor::kHeight;
            juce::Image img(juce::Image::RGB, ed->getWidth() * 2, ed->getHeight() * 2, true);
            juce::Graphics g(img); g.addTransform(juce::AffineTransform::scale(2.0f));
            ed->paintEntireComponent(g, false);
            const auto png = outDir.getChildFile(file);
            png.deleteFile();
            if (auto os = png.createOutputStream()) juce::PNGImageFormat().writeImageToStream(img, *os);
            return sizeOk && png.existsAsFile();
        };
        check(render("atmos_editor_default.png"), "editor renders headless at 760x520 (default state)");
        p.presets.loadFactory("Shimmer Pad"); set(p, "freeze", 1.0f); set(p, "bypass", 1.0f); set(p, "mix", 0.62f);
        check(render("atmos_editor_ambient_freeze_bypassed.png"), "editor renders headless (Ambient, Freeze, bypassed, modified)");
    }

    std::printf("\n%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
