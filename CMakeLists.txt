cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: Coil.exe laeuft ohne extra installierte Visual-C++-Redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(Coil VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE wird beim ersten Konfigurieren automatisch von GitHub geladen.
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(Coil
    PRODUCT_NAME "Coil"
    COMPANY_NAME "Coil"
    VERSION      0.2.0)

target_sources(Coil PRIVATE
    Source/Main.cpp
    Source/Model/Project.cpp
    Source/Audio/Engine.cpp
    Source/Audio/PluginHost.cpp)

target_compile_definitions(Coil PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

if(APPLE)
    target_compile_definitions(Coil PRIVATE JUCE_PLUGINHOST_AU=1)
endif()

if(MSVC)
    target_compile_options(Coil PRIVATE /utf-8 /bigobj)
endif()

target_link_libraries(Coil PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_gui_extra
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
