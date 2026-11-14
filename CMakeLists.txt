cmake_minimum_required(VERSION 3.25)

project(LuckySeven VERSION 1.3.0 LANGUAGES C CXX)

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

option(LUCKY_SEVEN_INSTALL_AFTER_BUILD "Copy the plug-ins into ~/Library/Audio/Plug-Ins after building" ON)

juce_add_plugin(LuckySeven
    COMPANY_NAME "Lucky Labs"
    BUNDLE_ID com.luckylabs.luckyseven
    PLUGIN_MANUFACTURER_CODE Lcky
    PLUGIN_CODE Lsv7
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Lucky Seven"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Reverb
    COPY_PLUGIN_AFTER_BUILD ${LUCKY_SEVEN_INSTALL_AFTER_BUILD}
)

set(LUCKY_SEVEN_CORE_SOURCES
    Source/ir/IrAnalysis.cpp
    Source/ir/IrLibrary.cpp
    Source/ir/IrDownloader.cpp
    Source/dsp/DecayShaper.cpp
    Source/dsp/ReverbEngine.cpp
    Source/dsp/IrLoader.cpp
    Source/dsp/TailConvolver.cpp
)

target_sources(LuckySeven PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ir/IrCatalogue.cpp
    Source/ui/KnobLookAndFeel.cpp
    Source/ui/ListBrowserView.cpp
    Source/ui/SoundMapView.cpp
    Source/ui/BrowserPanel.cpp
    Source/ui/EmptyStateView.cpp
    ${LUCKY_SEVEN_CORE_SOURCES}
)

target_include_directories(LuckySeven PRIVATE Source)

target_compile_definitions(LuckySeven PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(LuckySeven
    PRIVATE
        lucky_ui
        LuckyLabsFonts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

juce_add_console_app(LuckySevenTests PRODUCT_NAME "Lucky Seven Tests")

target_sources(LuckySevenTests PRIVATE
    Tests/TestMain.cpp
    Tests/DecayShaperTests.cpp
    Tests/IrLibraryTests.cpp
    Tests/RealLibraryTests.cpp
    Tests/ReverbEngineTests.cpp
    Tests/IrDownloaderTests.cpp
    Tests/IrLoaderTests.cpp
    Tests/TailConvolverTests.cpp
    ${LUCKY_SEVEN_CORE_SOURCES}
)

target_include_directories(LuckySevenTests PRIVATE Source)

target_compile_definitions(LuckySevenTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_UNIT_TESTS=1
)

target_link_libraries(LuckySevenTests
    PRIVATE
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_data_structures
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

enable_testing()
add_test(NAME LuckySevenTests COMMAND $<TARGET_FILE:LuckySevenTests>)

juce_add_console_app(LuckySevenBench PRODUCT_NAME "Lucky Seven Bench")
target_sources(LuckySevenBench PRIVATE tools/Benchmark.cpp ${LUCKY_SEVEN_CORE_SOURCES})
target_include_directories(LuckySevenBench PRIVATE Source)
target_compile_definitions(LuckySevenBench PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(LuckySevenBench
    PRIVATE juce::juce_audio_formats juce::juce_dsp juce::juce_data_structures
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

juce_add_console_app(LuckySevenProbe PRODUCT_NAME "Lucky Seven Probe")
target_sources(LuckySevenProbe PRIVATE tools/PluginProbe.cpp)
target_compile_definitions(LuckySevenProbe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1)
target_link_libraries(LuckySevenProbe
    PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(LuckySevenSnapshot tools/Snapshot.cpp)
target_include_directories(LuckySevenSnapshot PRIVATE Source $<TARGET_PROPERTY:LuckySeven,INCLUDE_DIRECTORIES>)
target_compile_definitions(LuckySevenSnapshot PRIVATE $<TARGET_PROPERTY:LuckySeven,COMPILE_DEFINITIONS>)
target_link_libraries(LuckySevenSnapshot PRIVATE LuckySeven)
