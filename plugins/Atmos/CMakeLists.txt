# Atmos plugin target. Expects JUCE to be added already (see ci/AtmosBuild/CMakeLists.txt).

set(ATMOS_VERSION 0.4.0)

set(ATMOS_FORMATS VST3 Standalone)
set(ATMOS_AU_ARGS "")
if(APPLE)
    list(APPEND ATMOS_FORMATS AU)
    set(ATMOS_AU_ARGS AU_MAIN_TYPE kAudioUnitType_Effect)
endif()

juce_add_plugin(Atmos
    VERSION                   ${ATMOS_VERSION}    # required: configure fails without it
    COMPANY_NAME              "Atmos Audio"
    BUNDLE_ID                 com.atmosaudio.atmos
    PLUGIN_MANUFACTURER_CODE  Atmo
    PLUGIN_CODE               Atm1
    FORMATS                   ${ATMOS_FORMATS}
    PRODUCT_NAME              "Atmos"
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE
    NEEDS_WEBVIEW2            FALSE
    VST3_CATEGORIES           Fx Reverb
    ${ATMOS_AU_ARGS})

target_sources(Atmos PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/PresetManager.cpp)

target_include_directories(Atmos PRIVATE Source)

target_compile_definitions(Atmos PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Atmos
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
