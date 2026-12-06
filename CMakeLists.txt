cmake_minimum_required(VERSION 3.22)
project(UndergroundMelody VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)

# On télécharge JUCE directement depuis GitHub (version stable)
include(FetchContent)
FetchContent_Declare(
  JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 7.0.9
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(UndergroundMelody
    COMPANY_NAME "Indie"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Indi
    PLUGIN_CODE UgMl
    FORMATS VST3
    PRODUCT_NAME "UndergroundMelody")

target_sources(UndergroundMelody PRIVATE Main.cpp)

target_link_libraries(UndergroundMelody PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)
