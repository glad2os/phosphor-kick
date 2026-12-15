cmake_minimum_required(VERSION 3.22)
project(PhosphorKick VERSION 1.2.1 LANGUAGES C CXX OBJC OBJCXX)
set(CMAKE_CXX_STANDARD 17)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_subdirectory("${ROOT}/target/vendor/JUCE" JUCE)
juce_add_plugin(PhosphorKick COMPANY_NAME glad2os BUNDLE_ID dev.glad2os.phosphorkick
 PLUGIN_MANUFACTURER_CODE Glos PLUGIN_CODE PhK1 FORMATS VST3 PRODUCT_NAME "Phosphor Kick"
 IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE EDITOR_WANTS_KEYBOARD_FOCUS TRUE VST3_CATEGORIES Instrument Drum
 COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(PhosphorKick PRIVATE Plugin.cpp Browser.cpp Entry.cpp Storage.cpp Tools.cpp)
target_compile_definitions(PhosphorKick PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(PhosphorKick PRIVATE juce::juce_audio_processors juce::juce_audio_formats "${ROOT}/target/release/libkick.a" "-framework Security" "-framework SystemConfiguration")
juce_add_console_app(Check PRODUCT_NAME "Check")
target_sources(Check PRIVATE Check.cpp)
target_compile_definitions(Check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(Check PRIVATE juce::juce_audio_processors)
juce_add_binary_data(Plate SOURCES Plate.png)
target_link_libraries(PhosphorKick PRIVATE Plate)
add_executable(Inspect Inspect.cpp)
target_include_directories(Inspect PRIVATE "${ROOT}/target/vendor/JUCE/modules")
target_compile_definitions(Inspect PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
target_link_libraries(Inspect PRIVATE PhosphorKick Plate)
# Keep the plugin's private JUCE singletons separate from those of the host.
target_link_options(PhosphorKick_VST3 PRIVATE
  "-Wl,-exported_symbol,_GetPluginFactory"
  "-Wl,-exported_symbol,_bundleEntry"
  "-Wl,-exported_symbol,_bundleExit")
