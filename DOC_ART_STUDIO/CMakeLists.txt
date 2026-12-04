cmake_minimum_required(VERSION 3.22)
project(DocArtStudio VERSION 0.1.0 LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(DocArtStudio
    PRODUCT_NAME "DOC ART STUDIO"
    COMPANY_NAME "DOC ART"
    BUNDLE_ID "net.docart.studio"
)

juce_generate_juce_header(DocArtStudio)

target_sources(DocArtStudio PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/MainComponent.h
)

target_compile_features(DocArtStudio PRIVATE cxx_std_20)

target_compile_definitions(DocArtStudio PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:DocArtStudio,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:DocArtStudio,JUCE_VERSION>"
)

target_link_libraries(DocArtStudio PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
