# Isolated build entry for Atmos: builds only Atmos and its tests, not every APC plugin.
#   cmake -S ci/AtmosBuild -B build-atmos -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-atmos --config Release --target Atmos_VST3 AtmosTests AtmosStateTest
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
endif()

project(AtmosCI VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # static CRT: no VC++ redistributable needed
endif()

# JUCE source, in order of preference:
#   1. -DATMOS_JUCE_DIR=<path>
#   2. the APC submodule at _tools/JUCE, if it has been initialised
#   3. download the pinned tag below (what CI uses; no submodules needed)
set(ATMOS_JUCE_TAG "8.0.15" CACHE STRING "JUCE tag fetched when no local JUCE is found")
set(_apc_juce "${CMAKE_CURRENT_LIST_DIR}/../../_tools/JUCE")
if(NOT ATMOS_JUCE_DIR AND EXISTS "${_apc_juce}/CMakeLists.txt")
    set(ATMOS_JUCE_DIR "${_apc_juce}")
endif()

if(ATMOS_JUCE_DIR)
    message(STATUS "Atmos: using JUCE at ${ATMOS_JUCE_DIR}")
    add_subdirectory("${ATMOS_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    message(STATUS "Atmos: fetching JUCE ${ATMOS_JUCE_TAG}")
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${ATMOS_JUCE_TAG}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

enable_testing()
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../plugins/Atmos"       "${CMAKE_BINARY_DIR}/Atmos")
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../plugins/Atmos/tests" "${CMAKE_BINARY_DIR}/AtmosTests")
