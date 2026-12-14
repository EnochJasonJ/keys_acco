get_filename_component(viewport "${PROJECT_SOURCE_DIR}/experiments/keysui-viewport" ABSOLUTE)
set(workspace_source "${CMAKE_CURRENT_SOURCE_DIR}/Workspace.mm")
set_property(SOURCE "${workspace_source}" TARGET_DIRECTORY MidiArranger
    APPEND PROPERTY COMPILE_OPTIONS -fobjc-arc)
set_property(SOURCE "${workspace_source}" TARGET_DIRECTORY MidiArranger PROPERTY LANGUAGE OBJCXX)
set_target_properties(MidiArranger PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
target_sources(MidiArranger PRIVATE "${workspace_source}" "${CMAKE_CURRENT_SOURCE_DIR}/PianoRollView.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ArrangementView.cpp" "${viewport}/sdl/GpuRenderer.cpp")
target_sources(MidiArranger PRIVATE
    "${PROJECT_SOURCE_DIR}/src/CompositionTransport.cpp"
    "${PROJECT_SOURCE_DIR}/src/ProjectPlayback.cpp"
    "${PROJECT_SOURCE_DIR}/src/editing/ProjectTimeline.cpp")
target_compile_definitions(MidiArranger PRIVATE KEYS_BUILD_KEYSUI=1)
target_link_libraries(MidiArranger PRIVATE KeysUIViewportGpuScene SDL3::SDL3-static "-framework AppKit")
set_property(TARGET MidiArranger APPEND PROPERTY LINK_DEPENDS "${keys_sdl3_SOURCE_DIR}/LICENSE.txt")
