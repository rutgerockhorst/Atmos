#include "PresetManager.h"
#include "AtmosParams.h"
#include "AtmosPresets.h"

using namespace atmos;

PresetManager::PresetManager(juce::AudioProcessorValueTreeState& state) : apvts(state)
{
    // Parameter defaults are the start-up preset, so it is current without touching any value.
    currentName = presets::startupPreset;
    snapshot();
}

juce::File PresetManager::userFolder()
{
    const auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    return base.getChildFile("Audio/Presets/Atmos Audio/Atmos");          // ~/Library/Audio/Presets/...
   #else
    return base.getChildFile("Atmos Audio").getChildFile("Atmos").getChildFile("Presets");   // %APPDATA%\...
   #endif
}

juce::Array<PresetManager::Entry> PresetManager::list() const
{
    juce::Array<Entry> out;
    for (const auto& p : presets::factory) out.add({ p.name, true, {} });
    auto files = userFolder().findChildFiles(juce::File::findFiles, false, juce::String("*") + fileExtension);
    files.sort();
    for (const auto& f : files) out.add({ f.getFileNameWithoutExtension(), false, f });
    return out;
}

void PresetManager::setValue(const juce::String& id, float value)
{
    if (auto* prm = apvts.getParameter(id)) {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost(prm->convertTo0to1(value));
        prm->endChangeGesture();
    }
}

void PresetManager::snapshot()
{
    loadedValues.clear();
    for (const auto& s : params::table)
        if (s.inPreset) loadedValues[s.id] = apvts.getRawParameterValue(s.id)->load();
}

bool PresetManager::loadFactory(const juce::String& name)
{
    const auto* p = presets::find(name.toRawUTF8());
    if (p == nullptr) return false;
    for (const auto& v : p->values) setValue(v.id, v.value);
    currentName = p->name;
    snapshot();
    return true;
}

bool PresetManager::loadFile(const juce::File& f)
{
    auto xml = juce::parseXML(f);
    if (xml == nullptr || !xml->hasTagName("AtmosPreset")) return false;
    // Parameters missing from an older file go to their default; unknown IDs are ignored.
    for (const auto& s : params::table) {
        if (!s.inPreset) continue;
        float v = s.def;
        for (auto* e : xml->getChildWithTagNameIterator("PARAM"))
            if (e->getStringAttribute("id") == s.id) v = static_cast<float>(e->getDoubleAttribute("value", s.def));
        setValue(s.id, juce::jlimit(s.min, s.max, v));
    }
    currentName = f.getFileNameWithoutExtension();
    snapshot();
    return true;
}

bool PresetManager::load(const Entry& e) { return e.factory ? loadFactory(e.name) : loadFile(e.file); }

bool PresetManager::saveFile(const juce::File& target)
{
    const auto f = target.withFileExtension(fileExtension);
    juce::XmlElement xml("AtmosPreset");
    xml.setAttribute("version", params::stateVersion);
    for (const auto& s : params::table) {
        if (!s.inPreset) continue;
        auto* e = xml.createNewChildElement("PARAM");
        e->setAttribute("id", s.id);
        e->setAttribute("value", static_cast<double>(apvts.getRawParameterValue(s.id)->load()));
    }
    f.getParentDirectory().createDirectory();
    if (!xml.writeTo(f)) return false;
    currentName = f.getFileNameWithoutExtension();
    snapshot();
    return true;
}

void PresetManager::step(int direction)
{
    const auto all = list();
    if (all.isEmpty()) return;
    int idx = -1;
    for (int i = 0; i < all.size(); ++i)
        if (all[i].name == currentName) { idx = i; break; }
    idx = idx < 0 ? 0 : (idx + direction + all.size()) % all.size();
    load(all[idx]);
}

bool PresetManager::isModified() const
{
    for (const auto& kv : loadedValues) {
        const int i = params::indexOf(kv.first.toRawUTF8());
        const float tol = i >= 0 ? params::table[static_cast<size_t>(i)].step * 0.5f : 1e-4f;
        if (std::abs(apvts.getRawParameterValue(kv.first)->load() - kv.second) > tol) return true;
    }
    return false;
}

void PresetManager::restoreName(const juce::String& name)
{
    currentName = name.isNotEmpty() ? name : juce::String(presets::startupPreset);
    snapshot();   // the restored values count as "as loaded"
}
