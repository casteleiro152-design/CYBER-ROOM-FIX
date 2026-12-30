cmake_minimum_required(VERSION 3.22)
project(CyberRoom VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Plugin VST3
juce_add_plugin(CyberRoom
    COMPANY_NAME "CyberAudio"
    PLUGIN_MANUFACTURER_CODE Cybr
    PLUGIN_CODE CrRm
    FORMATS VST3
    VST3_CATEGORIES Fx EQ
    PRODUCT_NAME "Cyber Room")

target_sources(CyberRoom PRIVATE
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp)

target_compile_definitions(CyberRoom PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CyberRoom
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)

# App de medicion
juce_add_gui_app(CyberRoomMeasure PRODUCT_NAME "Cyber Room Measure")
target_sources(CyberRoomMeasure PRIVATE Source/Measure/Main.cpp)
target_compile_definitions(CyberRoomMeasure PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(CyberRoomMeasure
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags)
