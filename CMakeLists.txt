cmake_minimum_required(VERSION 3.22)
project(GlossComp VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                     GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

set(GLOSS_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND GLOSS_FORMATS AU)
endif()

juce_add_plugin(GlossComp
    PRODUCT_NAME "Gloss Comp"
    COMPANY_NAME ".wav industries"
    BUNDLE_ID com.wavindustries.glosscomp
    PLUGIN_MANUFACTURER_CODE Wavi
    PLUGIN_CODE Glc1
    FORMATS ${GLOSS_FORMATS}
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Dynamics)

juce_add_binary_data(GlossIcons SOURCES
    Source/icons/clamp.svg Source/icons/stopwatch.svg Source/icons/gate.svg
    Source/icons/drum.svg Source/icons/speaker.svg)

target_sources(GlossComp PRIVATE Source/Plugin.cpp)
target_compile_definitions(GlossComp PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(GlossComp
    PRIVATE juce::juce_audio_utils GlossIcons
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
