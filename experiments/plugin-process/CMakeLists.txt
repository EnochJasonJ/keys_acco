cmake_minimum_required(VERSION 3.25)
project(KeysIsolatedInsertExperiment LANGUAGES C CXX)

if(NOT APPLE)
    message(FATAL_ERROR "The disconnected supervisor currently requires macOS. The wire contract is shared C++20.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(JUCE
    URL https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.12
    URL_HASH SHA256=dec1a8baee5aaec4502b717a421b850e257ab7e9c2efd03766185ec1957cf102
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
# Use the same pinned source as the desktop.
FetchContent_MakeAvailable(JUCE)

add_executable(KeysInsertWorker Worker.cpp ../../src/plugins/PluginLifecycle.cpp)
target_include_directories(KeysInsertWorker PRIVATE ../../src)
target_compile_definitions(KeysInsertWorker PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1
    JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 KEYS_PLUGIN_INSTANTIATION_TRACE=1)
target_link_libraries(KeysInsertWorker PRIVATE juce::juce_audio_processors
    "-framework CoreAudioKit" "-framework CoreFoundation" juce::juce_recommended_config_flags)

add_executable(KeysInsertSupervisor Supervisor.cpp)
option(KEYS_INSERT_SANITIZERS "Instrument the disconnected experiment's own code" OFF)
if(KEYS_INSERT_SANITIZERS)
    set_property(SOURCE Worker.cpp Supervisor.cpp ../../src/plugins/PluginLifecycle.cpp APPEND PROPERTY
        COMPILE_OPTIONS -fsanitize=address,undefined -fno-omit-frame-pointer)
    foreach(target KeysInsertWorker KeysInsertSupervisor)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()
