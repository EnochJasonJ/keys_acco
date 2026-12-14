add_library(KeysUIViewportModel STATIC ViewportModel.cpp Replay.cpp)
target_include_directories(KeysUIViewportModel PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(KEYS_BUILD_UI_VIEWPORT_BASELINE)
    juce_add_gui_app(KeysUIViewportBaseline
        PRODUCT_NAME "KeysUI Viewport Baseline"
        BUNDLE_ID com.keys.experimental.viewport)
    target_sources(KeysUIViewportBaseline PRIVATE Baseline.cpp)
    target_compile_definitions(KeysUIViewportBaseline PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(KeysUIViewportBaseline PRIVATE
        KeysUIViewportModel juce::juce_gui_basics juce::juce_recommended_config_flags)
endif()

if(KEYS_BUILD_UI_VIEWPORT_SDL OR KEYS_BUILD_UI_VIEWPORT_METAL OR KEYS_BUILD_KEYSUI)
    if(NOT APPLE)
        message(FATAL_ERROR "The experimental GPU viewport profiles require macOS.")
    endif()
    add_library(KeysUIViewportGpuScene STATIC GpuScene.cpp TextAtlas.cpp)
    target_link_libraries(KeysUIViewportGpuScene PUBLIC KeysUIViewportModel
        "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation")
endif()

if(KEYS_BUILD_UI_VIEWPORT_SDL)
    add_subdirectory(sdl)
endif()

if(KEYS_BUILD_UI_VIEWPORT_METAL)
    add_subdirectory(metal)
endif()

add_executable(KeysUIViewportTests ViewportTests.cpp)
target_link_libraries(KeysUIViewportTests PRIVATE KeysUIViewportModel)
add_test(NAME KeysUIViewportTests COMMAND KeysUIViewportTests)
