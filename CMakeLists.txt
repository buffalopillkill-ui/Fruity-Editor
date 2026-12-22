cmake_minimum_required(VERSION 3.22)
project(FLVideoPanel VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(FLVideoPanel
    COMPANY_NAME "ChessAudio"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Chsa
    PLUGIN_CODE Flvd
    FORMATS VST3
    PRODUCT_NAME "FL Video Panel")

target_sources(FLVideoPanel PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(FLVideoPanel PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

if(WIN32)
    find_package(FFMPEG REQUIRED)
    target_include_directories(FLVideoPanel PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_directories(FLVideoPanel PRIVATE ${FFMPEG_LIBRARY_DIRS})
    target_link_libraries(FLVideoPanel PRIVATE ${FFMPEG_LIBRARIES}
        ws2_32 secur32 bcrypt crypt32 user32 ole32 shlwapi advapi32)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
    target_link_libraries(FLVideoPanel PRIVATE PkgConfig::FFMPEG)
endif()

target_link_libraries(FLVideoPanel
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
