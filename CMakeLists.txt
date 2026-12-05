cmake_minimum_required(VERSION 3.22)
project(BpmDetector VERSION 1.0.0)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(BpmDetector
    COMPANY_NAME "Lucky"
    PLUGIN_MANUFACTURER_CODE Lcky
    PLUGIN_CODE Bpmd
    FORMATS VST3
    PRODUCT_NAME "BPM Detector"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_generate_juce_header(BpmDetector)

target_sources(BpmDetector PRIVATE Source/BpmPlugin.cpp)

target_compile_definitions(BpmDetector PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(BpmDetector
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_warning_flags)
