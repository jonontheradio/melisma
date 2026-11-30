# Unit tests: Catch2 v3 + CTest.
#
#   cmake --build build && ctest --test-dir build --output-on-failure
#
# Layout mirrors the source tree: tests/core/... tests melisma_core.
# tests/support/ holds helpers shared by the tests (synthetic signals...).

include(Catch)

# ---- Shared test helpers -------------------------------------------------------
add_library(melisma_test_support STATIC
    support/PitchAccuracy.cpp
    support/TestSignals.cpp)
target_include_directories(melisma_test_support PUBLIC support)
target_link_libraries(melisma_test_support PUBLIC melisma::core)
melisma_set_warnings(melisma_test_support)

# ---- Test executable -----------------------------------------------------------
add_executable(melisma_tests
    core/PitchTests.cpp
    core/analysis/AnalysisTests.cpp
    core/analysis/HardCasesTests.cpp
    core/analysis/NoteSegmentationTests.cpp
    core/analysis/OnsetTests.cpp
    core/analysis/PitchMarksTests.cpp
    core/analysis/PyinTests.cpp
    core/analysis/VoicingTests.cpp
    core/analysis/YinTests.cpp
    core/audio/MonoAudioTests.cpp
    core/capture/CaptureBufferTests.cpp
    core/dsp/FftTests.cpp
    core/editor/CorrectionTests.cpp
    core/editor/EditHistoryTests.cpp
    core/editor/SelectionTests.cpp
    core/editor/ViewportTests.cpp
    core/model/MidiExportTests.cpp
    core/model/SplitJoinTests.cpp
    core/model/TakeSerializerTests.cpp
    core/model/TakeTests.cpp
    core/music/ScaleTests.cpp
    core/synthesis/RenderJobTests.cpp
    core/synthesis/RendererTests.cpp
    core/synthesis/TimeMapTests.cpp
    core/synthesis/VibratoAccuracyTests.cpp
    core/synthesis/VocoderTests.cpp
    core/synthesis/VoicesTests.cpp
    core/VersionTests.cpp
    support/TestSignalsTests.cpp)

target_link_libraries(melisma_tests
    PRIVATE
        melisma_test_support # brings melisma::core
        Catch2::Catch2WithMain)

melisma_set_warnings(melisma_tests)

# One CTest entry per TEST_CASE, so failures are reported individually.
catch_discover_tests(melisma_tests
    TEST_PREFIX "core."
    PROPERTIES TIMEOUT 60)

# ---- Plugin processor tests --------------------------------------------------
# The processor's sources are compiled into this console app with its own JUCE
# (linking the plugin's shared-code library would duplicate JUCE).
if(MELISMA_BUILD_PLUGIN)
    juce_add_console_app(melisma_plugin_tests PRODUCT_NAME "melisma_plugin_tests")
    target_sources(melisma_plugin_tests PRIVATE
        plugin/ProcessorTests.cpp
        "${PROJECT_SOURCE_DIR}/plugin/src/PluginProcessor.cpp"
        "${PROJECT_SOURCE_DIR}/plugin/src/PluginEditor.cpp"
        ${MELISMA_UI_SOURCES})
    target_include_directories(melisma_plugin_tests PRIVATE
        "${PROJECT_SOURCE_DIR}/plugin/src"
        "${MELISMA_UI_INCLUDE_DIR}")
    target_compile_definitions(melisma_plugin_tests PRIVATE
        JucePlugin_Name="Melisma"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(melisma_plugin_tests
        PRIVATE
            melisma::juce_adapters
            melisma_test_support
            juce::juce_audio_utils
            juce::juce_dsp
            Catch2::Catch2WithMain
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    melisma_set_warnings(melisma_plugin_tests)
    catch_discover_tests(melisma_plugin_tests
        TEST_PREFIX "plugin."
        PROPERTIES TIMEOUT 120)
endif()
