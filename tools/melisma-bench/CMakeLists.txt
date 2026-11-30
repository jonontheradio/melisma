# melisma-bench: times each analysis and rendering stage on an audio file.
juce_add_console_app(melisma-bench PRODUCT_NAME "melisma-bench")
target_sources(melisma-bench PRIVATE Main.cpp)
target_compile_definitions(melisma-bench PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(melisma-bench
    PRIVATE
        melisma::juce_adapters # brings melisma::core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
melisma_set_warnings(melisma-bench)
