# Miracle7 plugin (AU / VST3 / Standalone).
# Configure from the repository root:  cmake -B build-plugin -DMIRACLE7_BUILD_PLUGIN=ON -DCMAKE_BUILD_TYPE=Release
option(MIRACLE7_BUILD_VST3 "Build the VST3" ON)
option(MIRACLE7_BUILD_STANDALONE "Build the standalone app" ON)
option(MIRACLE7_COPY_AFTER_BUILD "Copy the plugins to the user plugin folders after building" OFF)

if(NOT EXISTS "${PROJECT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found in libs/JUCE. It is a git submodule; run:\n"
                        "  git submodule update --init")
endif()
add_subdirectory("${PROJECT_SOURCE_DIR}/libs/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

set(plugin_formats "")
if(APPLE)
    list(APPEND plugin_formats AU)
endif()
if(MIRACLE7_BUILD_VST3)
    list(APPEND plugin_formats VST3)
endif()
if(MIRACLE7_BUILD_STANDALONE)
    list(APPEND plugin_formats Standalone)
endif()

juce_add_plugin(Miracle7
    COMPANY_NAME "Miracle7"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    JUCE_VST3_CAN_REPLACE_VST2 FALSE
    COPY_PLUGIN_AFTER_BUILD ${MIRACLE7_COPY_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Mrcl
    PLUGIN_CODE Mr7r
    FORMATS ${plugin_formats}
    PRODUCT_NAME "Miracle7"
    BUNDLE_ID "com.github.pschopen.miracle7"
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Reverb
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Miracle7 processes audio input in the standalone app.")


file(GLOB MIRACLE7_PLUGIN_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/*.h")

set(MIRACLE7_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    MIRACLE7_VERSION="${PROJECT_VERSION}")

target_sources(Miracle7 PRIVATE ${MIRACLE7_PLUGIN_SOURCES})
target_include_directories(Miracle7 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(Miracle7 PUBLIC ${MIRACLE7_DEFS})
target_link_libraries(Miracle7
    PRIVATE
        miracle7_dsp
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(Miracle7 PRIVATE /utf-8)
else()
    set_source_files_properties(${MIRACLE7_PLUGIN_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wno-implicit-int-float-conversion")
endif()
juce_generate_juce_header(Miracle7)
