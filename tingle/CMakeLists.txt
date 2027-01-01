cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
project(Tingle VERSION 1.0.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Uses a local JUCE checkout when -DJUCE_PATH=... is given, otherwise downloads it.
set(JUCE_PATH "" CACHE PATH "Existing JUCE checkout")
if(JUCE_PATH)
    add_subdirectory(${JUCE_PATH} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

set(formats VST3 Standalone)
if(APPLE)
    list(APPEND formats AU)
endif()

juce_add_plugin(Tingle
    PRODUCT_NAME "Tingle"
    COMPANY_NAME ".wav industries"
    COMPANY_COPYRIGHT "Copyright (c) .wav industries"
    BUNDLE_ID com.wavindustries.tingle
    PLUGIN_MANUFACTURER_CODE Wavi
    PLUGIN_CODE Tngl
    DESCRIPTION "ASMR finder, sampler and granular synth"
    FORMATS ${formats}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Tingle can sample from your audio input."
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE
    NEEDS_CURL TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(TingleAssets SOURCES
    Assets/IBMPlexSansCondensed_400Regular.ttf
    Assets/IBMPlexSansCondensed_600SemiBold.ttf)

set(sources Source/Engine.cpp Source/Recorder.cpp Source/YouTubeFinder.cpp
    Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/WaveformView.cpp)
if(WIN32)
    list(APPEND sources Source/LoopbackCapture_win.cpp)
elseif(APPLE)
    list(APPEND sources Source/LoopbackCapture_mac.mm)
    set_source_files_properties(Source/LoopbackCapture_mac.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
    list(APPEND sources Source/LoopbackCapture_linux.cpp)
endif()

set(defs JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=1 JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
set(libs TingleAssets juce::juce_audio_utils juce::juce_dsp juce::juce_audio_formats)

target_sources(Tingle PRIVATE ${sources})
target_compile_definitions(Tingle PUBLIC ${defs})
target_link_libraries(Tingle PRIVATE ${libs}
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
if(WIN32)
    target_link_libraries(Tingle PRIVATE mmdevapi ole32)
elseif(APPLE)
    target_link_libraries(Tingle PRIVATE "-weak_framework ScreenCaptureKit" "-framework CoreMedia" "-framework CoreGraphics")
endif()

option(TINGLE_TESTS "Build the test program" OFF)
if(TINGLE_TESTS)
    juce_add_console_app(TingleTests PRODUCT_NAME "TingleTests" NEEDS_CURL TRUE)
    target_sources(TingleTests PRIVATE Tests/Tests.cpp Source/Engine.cpp Source/Recorder.cpp Source/YouTubeFinder.cpp
        $<IF:$<BOOL:${WIN32}>,Source/LoopbackCapture_win.cpp,$<IF:$<BOOL:${APPLE}>,Source/LoopbackCapture_mac.mm,Source/LoopbackCapture_linux.cpp>>)
    target_compile_definitions(TingleTests PRIVATE JUCE_USE_CURL=1 JUCE_WEB_BROWSER=0)
    target_link_libraries(TingleTests PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_audio_formats juce::juce_recommended_config_flags)
    if(WIN32)
        target_link_libraries(TingleTests PRIVATE mmdevapi ole32)
    elseif(APPLE)
        target_link_libraries(TingleTests PRIVATE "-weak_framework ScreenCaptureKit" "-framework CoreMedia" "-framework CoreGraphics")
    endif()
endif()
