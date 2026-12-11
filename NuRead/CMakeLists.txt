cmake_minimum_required(VERSION 3.22)
project(NuRead VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE location (same pattern as the rest of the line): beside the
# project, else the shared dev-tree checkout. Override: -DJUCE_DIR=...
set(_NUREAD_DEFAULT_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE")
if(NOT EXISTS "${_NUREAD_DEFAULT_JUCE}/CMakeLists.txt")
    set(_NUREAD_DEFAULT_JUCE "/home/hatch/workspace/pro-tools-plugin-src/JUCE")
endif()
set(JUCE_DIR "${_NUREAD_DEFAULT_JUCE}" CACHE PATH "Path to JUCE")
add_subdirectory(${JUCE_DIR} JUCE)

set(NUREAD_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND NUREAD_FORMATS AU)
endif()

# AAX (Pro Tools native) — in the tree from NuRead's FIRST build
# (Dec 10, 2026), per Sonny's AAX-every-build rule, mirroring the
# NuDelay pattern. Requires Avid's AAX SDK + PACE signing. The SDK is
# Avid-confidential under Sonny's developer agreement: it is NEVER
# committed to this repo and never uploaded anywhere public. Point
# AAX_SDK_PATH at a local/private copy of the SDK (or set the
# AAX_SDK_PATH environment variable). Without the juce_set_aax_sdk_path
# call JUCE silently falls back to the headers-only stub bundled
# inside JUCE, which cannot build a real AAX.
option(NUREAD_BUILD_AAX "Build AAX (requires the Avid AAX SDK)" OFF)
set(AAX_SDK_PATH "" CACHE PATH "Path to the Avid AAX SDK (confidential; never commit it)")
if(NUREAD_BUILD_AAX)
    list(APPEND NUREAD_FORMATS AAX)
    if(NOT AAX_SDK_PATH AND DEFINED ENV{AAX_SDK_PATH})
        set(AAX_SDK_PATH "$ENV{AAX_SDK_PATH}")
    endif()
    if(NOT AAX_SDK_PATH)
        message(FATAL_ERROR
            "NUREAD_BUILD_AAX is ON but AAX_SDK_PATH is not set. "
            "Pass -DAAX_SDK_PATH=<path to the Avid AAX SDK folder>.")
    endif()
    juce_set_aax_sdk_path("${AAX_SDK_PATH}")
endif()

set(NUREAD_VST3_MANIFEST_ARG "")
if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL CMAKE_SYSTEM_NAME)
    set(NUREAD_VST3_MANIFEST_ARG VST3_AUTO_MANIFEST FALSE)
endif()

juce_add_plugin(NuRead
    ${NUREAD_VST3_MANIFEST_ARG}
    VERSION 1.0.0
    COMPANY_NAME "NuWorld Inc"
    COMPANY_WEBSITE ""
    PLUGIN_MANUFACTURER_CODE NuWo
    PLUGIN_CODE NuRd
    FORMATS ${NUREAD_FORMATS}
    PRODUCT_NAME "NuRead"
    DESCRIPTION "Key + tempo detector: reads a dropped file or the live track and reports key (with confidence) and tempo (with its half-time partner)"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AAX_CATEGORY "AAX_ePlugInCategory_None"
    VST3_CATEGORIES "Fx;Analyzer")

juce_generate_juce_header(NuRead)

# Face artwork EXTRACTED FROM THE APPROVED STILLS by
# Assets/extract_assets.py (face and panel textures, corner screw —
# this face has no knobs) and embedded, following the house approach.
juce_add_binary_data(NuReadAssets SOURCES
    Assets/face_bg.png
    Assets/panel_tex.png
    Assets/screw.png)

target_sources(NuRead PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Mp3Format.cpp)

target_include_directories(NuRead PRIVATE Source)

if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(NuRead PRIVATE -include cstring)
endif()

target_compile_definitions(NuRead PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(NuRead PRIVATE
    NuReadAssets
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Duke's bench harness.
juce_add_console_app(NuReadTest PRODUCT_NAME "NuReadTest")
juce_generate_juce_header(NuReadTest)
target_sources(NuReadTest PRIVATE Tests/TestMain.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Mp3Format.cpp)
target_include_directories(NuReadTest PRIVATE Source Tests)
target_compile_definitions(NuReadTest PRIVATE NUREAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(NuReadTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(NuReadTest PRIVATE
    NuReadAssets
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# Editor snapshot tool for the face pass.
juce_add_console_app(NuReadShot PRODUCT_NAME "NuReadShot")
juce_generate_juce_header(NuReadShot)
target_sources(NuReadShot PRIVATE Tests/EditorShot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Mp3Format.cpp)
target_include_directories(NuReadShot PRIVATE Source Tests)
target_compile_definitions(NuReadShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(NuReadShot PRIVATE
    NuReadAssets
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags)
