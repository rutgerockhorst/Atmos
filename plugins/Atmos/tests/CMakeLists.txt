# DSP tests: JUCE-free, plain C++17. Can be configured on their own:
#   cmake -S plugins/Atmos/tests -B build-tests && cmake --build build-tests --config Release
cmake_minimum_required(VERSION 3.22)
if(NOT DEFINED PROJECT_NAME)
    project(AtmosTests LANGUAGES CXX)
    enable_testing()
endif()

add_executable(AtmosTests AtmosTests.cpp)
target_compile_features(AtmosTests PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(AtmosTests PRIVATE /W4 /permissive- /fp:precise)
else()
    target_compile_options(AtmosTests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME AtmosDSPTests COMMAND AtmosTests)

# State test: needs JUCE and the plugin sources; only built from ci/AtmosBuild.
if(COMMAND juce_add_console_app AND TARGET Atmos)
    juce_add_console_app(AtmosStateTest PRODUCT_NAME "AtmosStateTest")
    target_sources(AtmosStateTest PRIVATE
        AtmosStateTest.cpp
        ../Source/PluginProcessor.cpp
        ../Source/PluginEditor.cpp
        ../Source/PresetManager.cpp)
    target_include_directories(AtmosStateTest PRIVATE ../Source)
    target_compile_definitions(AtmosStateTest PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(AtmosStateTest PRIVATE
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME AtmosStateTest COMMAND AtmosStateTest)
endif()
