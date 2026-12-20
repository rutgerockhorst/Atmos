// Preset handling: factory presets (AtmosPresets.h) plus user preset files.
// Message thread only. Presets hold the parameters marked inPreset; Freeze and Bypass stay global.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>

class PresetManager {
public:
    struct Entry { juce::String name; bool factory = true; juce::File file; };

    explicit PresetManager(juce::AudioProcessorValueTreeState& state);

    static juce::File userFolder();                 // created on first save
    static constexpr const char* fileExtension = ".atmospreset";

    juce::Array<Entry> list() const;                // factory first (in table order), then user files by name
    bool load(const Entry& e);
    bool loadFactory(const juce::String& name);
    bool loadFile(const juce::File& f);
    bool saveFile(const juce::File& f);             // also makes it the current preset
    void step(int direction);                       // previous (-1) / next (+1), wrapping

    juce::String getCurrentName() const { return currentName; }
    bool isModified() const;                        // current values differ from the loaded preset
    void restoreName(const juce::String& name);     // after a host state load: name only, values come from the state

private:
    void setValue(const juce::String& id, float value);
    void snapshot();

    juce::AudioProcessorValueTreeState& apvts;
    juce::String currentName;
    std::map<juce::String, float> loadedValues;
};
