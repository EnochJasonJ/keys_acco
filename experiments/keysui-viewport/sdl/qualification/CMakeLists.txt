juce_add_plugin(KeysUIEditorFixture
    COMPANY_NAME "Keys"
    PRODUCT_NAME "KeysUI Editor Fixture"
    BUNDLE_ID com.keys.experimental.editorfixture
    PLUGIN_MANUFACTURER_CODE Keys
    PLUGIN_CODE Qfex
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(KeysUIEditorFixture PRIVATE EditorFixture.cpp)
target_compile_definitions(KeysUIEditorFixture PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(KeysUIEditorFixture PRIVATE juce::juce_audio_processors)

add_executable(KeysSDLEditorQualification MACOSX_BUNDLE
    Qualification.mm "${PROJECT_SOURCE_DIR}/src/plugins/PluginLifecycle.cpp" "${keys_sdl3_SOURCE_DIR}/LICENSE.txt")
set_source_files_properties("${keys_sdl3_SOURCE_DIR}/LICENSE.txt" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_target_properties(KeysSDLEditorQualification PROPERTIES
    OUTPUT_NAME "Keys SDL Qualification"
    MACOSX_BUNDLE_GUI_IDENTIFIER com.keys.experimental.sdlqualification
    OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON OBJCXX_EXTENSIONS OFF)
target_include_directories(KeysSDLEditorQualification PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(KeysSDLEditorQualification PRIVATE
    JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_PLUGINHOST_AU=1 JUCE_PLUGINHOST_VST3=1)
set_property(SOURCE Qualification.mm APPEND PROPERTY COMPILE_OPTIONS -fobjc-arc)
target_link_libraries(KeysSDLEditorQualification PRIVATE SDL3::SDL3-static juce::juce_audio_processors
    "-framework AppKit" "-framework CoreAudioKit")
