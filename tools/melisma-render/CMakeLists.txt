# melisma-render: analyse a file, apply simple edits to every note and write
# the resynthesised result as WAV.
juce_add_console_app(melisma-render PRODUCT_NAME "melisma-render")

target_sources(melisma-render PRIVATE Main.cpp)

target_compile_definitions(melisma-render PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(melisma-render
    PRIVATE
        melisma::juce_adapters # brings melisma::core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

melisma_set_warnings(melisma-render)
