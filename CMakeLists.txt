cmake_minimum_required(VERSION 3.22)
project(MidiArranger VERSION 0.7.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KEYS_BUILD_APP "Build the Keys desktop application" ON)
option(KEYS_BUILD_SCHEDULER_TESTS "Build the headless hybrid scheduler tests" OFF)

if(KEYS_BUILD_SCHEDULER_TESTS)
    enable_testing()
    add_executable(KeysSchedulerTests
        src/session/LaunchScheduler.cpp
        tests/LaunchSchedulerTests.cpp)
    target_include_directories(KeysSchedulerTests PRIVATE src)
    add_test(NAME KeysSchedulerTests COMMAND KeysSchedulerTests)
endif()

option(KEYS_BUILD_PROJECT_TESTS "Build the headless project and legacy compatibility tests" OFF)

option(KEYS_BUILD_ENGINE_TESTS "Build the headless native multitrack engine tests" OFF)

option(KEYS_BUILD_MIDI_EDIT_TESTS "Build the headless MIDI editing and playback handoff tests" OFF)

if(NOT KEYS_BUILD_APP AND NOT KEYS_BUILD_PROJECT_TESTS AND NOT KEYS_BUILD_ENGINE_TESTS AND NOT KEYS_BUILD_MIDI_EDIT_TESTS)
    return()
endif()

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(JUCE
    URL https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.12
    URL_HASH SHA256=dec1a8baee5aaec4502b717a421b850e257ab7e9c2efd03766185ec1957cf102)
FetchContent_MakeAvailable(JUCE)

if(KEYS_BUILD_PROJECT_TESTS)
    enable_testing()
    add_executable(KeysProjectTests
        src/project/ProjectDocument.cpp
        src/project/ProjectFile.cpp
        src/project/LegacyStyleAdapter.cpp
        src/session/LaunchScheduler.cpp
        src/Arranger.cpp
        tests/ProjectSchedulerFixture.cpp
        tests/ProjectTests.cpp)
    target_include_directories(KeysProjectTests PRIVATE src)
    target_compile_definitions(KeysProjectTests PRIVATE JUCE_USE_CURL=0)
    target_link_libraries(KeysProjectTests PRIVATE juce::juce_audio_devices juce::juce_recommended_config_flags)
    add_test(NAME KeysProjectTests COMMAND KeysProjectTests)
endif()

if(KEYS_BUILD_ENGINE_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(KeysEngineTests
        src/engine/AudioEngine.cpp
        src/engine/RenderPlan.cpp
        src/engine/TrackEdits.cpp
        src/project/ProjectDocument.cpp
        src/project/ProjectFile.cpp
        src/project/LegacyStyleAdapter.cpp
        src/session/LaunchScheduler.cpp
        src/Arranger.cpp
        tests/EngineTests.cpp
        tests/EngineBenchmark.cpp)
    target_include_directories(KeysEngineTests PRIVATE src)
    target_compile_definitions(KeysEngineTests PRIVATE JUCE_USE_CURL=0)
    target_link_libraries(KeysEngineTests PRIVATE juce::juce_audio_devices juce::juce_recommended_config_flags Threads::Threads)
    add_test(NAME KeysEngineTests COMMAND KeysEngineTests)
endif()

if(KEYS_BUILD_MIDI_EDIT_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(KeysMidiEditTests
        src/editing/ProjectTimeline.cpp
        src/editing/MidiRevisionPlayer.cpp
        src/project/MidiEditService.cpp
        src/project/TakeCommitter.cpp
        src/project/ProjectDocument.cpp
        src/project/ProjectFile.cpp
        src/project/LegacyStyleAdapter.cpp
        src/engine/AudioEngine.cpp
        src/engine/RenderPlan.cpp
        tests/MidiEditTests.cpp)
    target_include_directories(KeysMidiEditTests PRIVATE src)
    target_compile_definitions(KeysMidiEditTests PRIVATE JUCE_USE_CURL=0)
    target_link_libraries(KeysMidiEditTests PRIVATE juce::juce_audio_devices juce::juce_recommended_config_flags Threads::Threads)
    add_test(NAME KeysMidiEditTests COMMAND KeysMidiEditTests)
endif()

if(NOT KEYS_BUILD_APP)
    return()
endif()


option(KEYS_WEB_UI "Build the embedded React transport (requires Node.js and npm)" ${APPLE})
juce_add_gui_app(MidiArranger PRODUCT_NAME "MIDI Arranger"
    NEEDS_WEB_BROWSER ${KEYS_WEB_UI}
    BUNDLE_ID com.midiarranger.desktop)
target_sources(MidiArranger PRIVATE src/Main.cpp src/Arranger.cpp)
target_compile_definitions(MidiArranger PRIVATE
    KEYS_WEB_UI=$<BOOL:${KEYS_WEB_UI}>
    JUCE_WEB_BROWSER=$<BOOL:${KEYS_WEB_UI}>
    JUCE_USE_CURL=0)
target_link_libraries(MidiArranger PRIVATE
    juce::juce_gui_basics juce::juce_audio_devices juce::juce_recommended_config_flags)


if(KEYS_WEB_UI)
    find_program(KEYS_NODE_EXECUTABLE NAMES node REQUIRED)
    find_program(KEYS_NPM_EXECUTABLE NAMES npm npm.cmd REQUIRED)
    set(KEYS_NPM_CACHE "${CMAKE_CURRENT_BINARY_DIR}/npm-cache" CACHE PATH "npm build cache for Keys")
    set(frontend_source "${CMAKE_CURRENT_SOURCE_DIR}/frontend")
    set(frontend_build "${CMAKE_CURRENT_BINARY_DIR}/frontend")
    set(frontend_stamp "${frontend_build}/npm-ci.stamp")
    set(web_assets "${frontend_build}/KeysWebAssets.h")
    file(MAKE_DIRECTORY "${frontend_build}")

    add_custom_command(OUTPUT "${frontend_stamp}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${frontend_source}/package.json" "${frontend_source}/package-lock.json" "${frontend_build}"
        COMMAND "${KEYS_NPM_EXECUTABLE}" ci --cache "${KEYS_NPM_CACHE}" --ignore-scripts --no-audit --no-fund
        COMMAND "${CMAKE_COMMAND}" -E touch "${frontend_stamp}"
        DEPENDS "${frontend_source}/package.json" "${frontend_source}/package-lock.json"
        WORKING_DIRECTORY "${frontend_build}"
        COMMENT "Installing pinned frontend build dependencies"
        VERBATIM)

    file(GLOB_RECURSE frontend_sources CONFIGURE_DEPENDS "${frontend_source}/src/*")
    set(juce_frontend "${juce_SOURCE_DIR}/modules/juce_gui_extra/native/javascript/index.js")
    add_custom_command(OUTPUT "${web_assets}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${frontend_source}/src" "${frontend_build}/src"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${frontend_source}/index.html" "${frontend_source}/tsconfig.json"
            "${frontend_source}/vite.config.mjs" "${frontend_build}"
        COMMAND "${CMAKE_COMMAND}" -E env "KEYS_JUCE_FRONTEND=${juce_frontend}"
            "${KEYS_NPM_EXECUTABLE}" run build
        COMMAND "${KEYS_NODE_EXECUTABLE}" "${frontend_source}/embed.mjs" "${frontend_build}/dist" "${web_assets}"
        DEPENDS "${frontend_stamp}" ${frontend_sources}
            "${frontend_source}/index.html" "${frontend_source}/tsconfig.json"
            "${frontend_source}/vite.config.mjs" "${frontend_source}/embed.mjs" "${juce_frontend}"
        WORKING_DIRECTORY "${frontend_build}"
        COMMENT "Building and embedding the React transport"
        VERBATIM)

    target_sources(MidiArranger PRIVATE "${web_assets}"
        src/Composition.cpp
        src/project/ProjectDocument.cpp
        src/project/ProjectFile.cpp
        src/project/LegacyStyleAdapter.cpp
        src/project/MidiEditService.cpp
        src/editing/MidiRevisionPlayer.cpp
        src/engine/TrackEdits.cpp
        src/engine/AudioEngine.cpp
        src/engine/RenderPlan.cpp)
    target_include_directories(MidiArranger PRIVATE src "${frontend_build}")
    target_link_libraries(MidiArranger PRIVATE juce::juce_gui_extra)
endif()

option(KEYS_PLUGIN_HOSTING "Build macOS plugin discovery and hosting infrastructure" ${APPLE})
if(KEYS_PLUGIN_HOSTING AND APPLE)
    function(keys_plugin_modules target)
        target_compile_definitions(${target} PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1
            JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
        target_link_libraries(${target} PRIVATE juce::juce_audio_processors_headless juce::juce_recommended_config_flags)
    endfunction()

    juce_add_console_app(KeysPluginScanner PRODUCT_NAME "Keys Plugin Scanner")
    target_sources(KeysPluginScanner PRIVATE src/plugins/ScannerMain.cpp)
    keys_plugin_modules(KeysPluginScanner)

    target_sources(MidiArranger PRIVATE src/plugins/PluginRegistry.cpp src/plugins/ScannerProcess.cpp
        src/plugins/PluginLifecycle.cpp)
    if(KEYS_WEB_UI)
        target_sources(MidiArranger PRIVATE src/CompositionHosted.cpp src/StyleInstrumentOwner.cpp
            src/engine/ArrangerPartRenderer.cpp)
    endif()
    target_compile_definitions(MidiArranger PRIVATE KEYS_PLUGIN_HOSTING=1 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1)
    find_library(KEYS_CORE_AUDIO_KIT CoreAudioKit REQUIRED)
    target_link_libraries(MidiArranger PRIVATE juce::juce_audio_processors "${KEYS_CORE_AUDIO_KIT}")
    add_dependencies(MidiArranger KeysPluginScanner)
    set_property(TARGET MidiArranger APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:KeysPluginScanner>")
    add_custom_command(TARGET MidiArranger POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_BUNDLE_DIR:MidiArranger>/Contents/Helpers"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:KeysPluginScanner>"
            "$<TARGET_BUNDLE_DIR:MidiArranger>/Contents/Helpers/KeysPluginScanner"
        VERBATIM)
    option(KEYS_BUILD_PLUGIN_TESTS "Build plugin scanner and registry tests" OFF)
    if(KEYS_BUILD_PLUGIN_TESTS)
        enable_testing()
        add_executable(KeysPluginScannerTests tests/PluginScannerTests.cpp src/plugins/ScannerProcess.cpp
            src/plugins/PluginRegistry.cpp)
        target_include_directories(KeysPluginScannerTests PRIVATE src)
        target_compile_definitions(KeysPluginScannerTests PRIVATE JUCE_USE_CURL=0)
        target_link_libraries(KeysPluginScannerTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
        add_dependencies(KeysPluginScannerTests KeysPluginScanner)
        add_test(NAME KeysPluginScannerTests COMMAND KeysPluginScannerTests "$<TARGET_FILE:KeysPluginScanner>")
        add_executable(KeysPluginLifecycleTests tests/PluginLifecycleTests.cpp src/plugins/PluginLifecycle.cpp)
        target_include_directories(KeysPluginLifecycleTests PRIVATE src)
        target_compile_definitions(KeysPluginLifecycleTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
        target_link_libraries(KeysPluginLifecycleTests PRIVATE juce::juce_audio_processors "${KEYS_CORE_AUDIO_KIT}"
            juce::juce_recommended_config_flags)
        add_test(NAME KeysPluginLifecycleTests COMMAND KeysPluginLifecycleTests)
        add_executable(KeysProjectPlaybackTests tests/ProjectPlaybackTests.cpp src/ProjectPlayback.cpp
            src/Arranger.cpp src/engine/ArrangerPartRenderer.cpp
            src/plugins/PluginLifecycle.cpp src/editing/ProjectTimeline.cpp src/editing/MidiRevisionPlayer.cpp
            src/engine/AudioEngine.cpp src/engine/RenderPlan.cpp src/project/ProjectDocument.cpp)
        target_include_directories(KeysProjectPlaybackTests PRIVATE src)
        target_compile_definitions(KeysProjectPlaybackTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
        target_link_libraries(KeysProjectPlaybackTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices
            "${KEYS_CORE_AUDIO_KIT}" juce::juce_recommended_config_flags)
        add_test(NAME KeysProjectPlaybackTests COMMAND KeysProjectPlaybackTests)
        add_executable(KeysHostedProjectTests tests/HostedProjectTests.cpp
            src/Composition.cpp src/CompositionHosted.cpp src/plugins/PluginLifecycle.cpp
            src/plugins/PluginRegistry.cpp src/plugins/ScannerProcess.cpp src/editing/MidiRevisionPlayer.cpp
            src/engine/AudioEngine.cpp src/engine/RenderPlan.cpp src/engine/TrackEdits.cpp
            src/project/ProjectDocument.cpp src/project/ProjectFile.cpp src/project/LegacyStyleAdapter.cpp
            src/project/MidiEditService.cpp)
        target_include_directories(KeysHostedProjectTests PRIVATE src)
        target_compile_definitions(KeysHostedProjectTests PRIVATE KEYS_PLUGIN_HOSTING=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
        target_link_libraries(KeysHostedProjectTests PRIVATE juce::juce_audio_processors juce::juce_audio_devices
            "${KEYS_CORE_AUDIO_KIT}" "-framework CoreFoundation" juce::juce_recommended_config_flags)
        add_test(NAME KeysHostedProjectTests COMMAND KeysHostedProjectTests)
    endif()
endif()
