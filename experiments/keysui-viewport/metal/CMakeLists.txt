add_executable(KeysUIViewportMetal MACOSX_BUNDLE MetalViewport.mm MetalRenderer.mm)
set_target_properties(KeysUIViewportMetal PROPERTIES
    OUTPUT_NAME "KeysUI Metal Viewport"
    MACOSX_BUNDLE_GUI_IDENTIFIER com.keys.experimental.viewport.metal
    MACOSX_BUNDLE_BUNDLE_NAME "KeysUI Metal Viewport"
    OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON OBJCXX_EXTENSIONS OFF)
target_compile_options(KeysUIViewportMetal PRIVATE -fobjc-arc)
target_link_libraries(KeysUIViewportMetal PRIVATE KeysUIViewportGpuScene
    "-framework AppKit" "-framework Metal" "-framework QuartzCore")
