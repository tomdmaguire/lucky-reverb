cmake_minimum_required(VERSION 3.25)

project(LuckyReverb VERSION 2.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

set(LUCKY_LABS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../lucky-labs" CACHE PATH "Lucky Labs shared code")
include("${LUCKY_LABS_DIR}/cmake/LuckyLabs.cmake")

option(LUCKY_REVERB_INSTALL_AFTER_BUILD "Copy the plug-ins into ~/Library/Audio/Plug-Ins after building" ON)

juce_add_plugin(LuckyReverb
    COMPANY_NAME "Lucky Labs"
    BUNDLE_ID com.luckylabs.luckyreverb
    PLUGIN_MANUFACTURER_CODE Lcky
    PLUGIN_CODE Lsv7
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Lucky Reverb"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Reverb
    COPY_PLUGIN_AFTER_BUILD ${LUCKY_REVERB_INSTALL_AFTER_BUILD}
)

set(LUCKY_REVERB_CORE_SOURCES
    Source/ir/IrAnalysis.cpp
    Source/ir/IrLibrary.cpp
    Source/ir/IrDownloader.cpp
    Source/dsp/DecayShaper.cpp
    Source/dsp/ReverbEngine.cpp
    Source/dsp/IrLoader.cpp
    Source/dsp/TailConvolver.cpp
)

target_sources(LuckyReverb PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ir/IrCatalogue.cpp
    Source/ui/KnobLookAndFeel.cpp
    Source/ui/ListBrowserView.cpp
    Source/ui/SoundMapView.cpp
    Source/ui/BrowserPanel.cpp
    Source/ui/EmptyStateView.cpp
    ${LUCKY_REVERB_CORE_SOURCES}
)

target_include_directories(LuckyReverb PRIVATE Source)

target_compile_definitions(LuckyReverb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(LuckyReverb
    PRIVATE
        lucky_ui
        lucky_dsp
        LuckyLabsFonts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_add_console_app(LuckyReverbTests PRODUCT_NAME "Lucky Reverb Tests")

target_sources(LuckyReverbTests PRIVATE
    Tests/TestMain.cpp
    Tests/DecayShaperTests.cpp
    Tests/IrLibraryTests.cpp
    Tests/RealLibraryTests.cpp
    Tests/ReverbEngineTests.cpp
    Tests/IrDownloaderTests.cpp
    Tests/IrLoaderTests.cpp
    Tests/TailConvolverTests.cpp
    ${LUCKY_REVERB_CORE_SOURCES}
)

target_include_directories(LuckyReverbTests PRIVATE Source)

target_compile_definitions(LuckyReverbTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_UNIT_TESTS=1
)

target_link_libraries(LuckyReverbTests
    PRIVATE
        lucky_dsp
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_data_structures
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

enable_testing()
add_test(NAME LuckyReverbTests COMMAND $<TARGET_FILE:LuckyReverbTests>)

juce_add_console_app(LuckyReverbBench PRODUCT_NAME "Lucky Reverb Bench")
target_sources(LuckyReverbBench PRIVATE tools/Benchmark.cpp ${LUCKY_REVERB_CORE_SOURCES})
target_include_directories(LuckyReverbBench PRIVATE Source)
target_compile_definitions(LuckyReverbBench PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(LuckyReverbBench
    PRIVATE lucky_dsp juce::juce_audio_formats juce::juce_dsp juce::juce_data_structures
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

juce_add_console_app(LuckyReverbProbe PRODUCT_NAME "Lucky Reverb Probe")
target_sources(LuckyReverbProbe PRIVATE tools/PluginProbe.cpp)
target_compile_definitions(LuckyReverbProbe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1)
target_link_libraries(LuckyReverbProbe
    PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(LuckyReverbSnapshot tools/Snapshot.cpp)
target_include_directories(LuckyReverbSnapshot PRIVATE Source $<TARGET_PROPERTY:LuckyReverb,INCLUDE_DIRECTORIES>)
target_compile_definitions(LuckyReverbSnapshot PRIVATE $<TARGET_PROPERTY:LuckyReverb,COMPILE_DEFINITIONS>)
target_link_libraries(LuckyReverbSnapshot PRIVATE LuckyReverb)
