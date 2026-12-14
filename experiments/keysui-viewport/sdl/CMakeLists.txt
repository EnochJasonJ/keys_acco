if(NOT APPLE)
    message(FATAL_ERROR "This viewport profile uses MSL and CoreText and currently builds on macOS.")
endif()

FetchContent_GetProperties(keys_sdl3)

add_executable(KeysUIViewportSDL MACOSX_BUNDLE
    SdlViewport.cpp GpuRenderer.cpp "${keys_sdl3_SOURCE_DIR}/LICENSE.txt")
set_source_files_properties("${keys_sdl3_SOURCE_DIR}/LICENSE.txt" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_target_properties(KeysUIViewportSDL PROPERTIES
    OUTPUT_NAME "KeysUI SDL GPU Viewport"
    MACOSX_BUNDLE_GUI_IDENTIFIER com.keys.experimental.viewport.sdl
    MACOSX_BUNDLE_BUNDLE_NAME "KeysUI SDL GPU Viewport")
target_link_libraries(KeysUIViewportSDL PRIVATE KeysUIViewportGpuScene SDL3::SDL3-static)

if(KEYS_BUILD_UI_SDL_QUALIFICATION)
    add_subdirectory(qualification)
endif()
