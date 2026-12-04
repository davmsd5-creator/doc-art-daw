# =============================================================================
#  DOC ART STUDIO - le DAW de DOC ART
#  Fabrication du programme avec CMake (Windows, Mac et Linux).
#  Le moteur audio vient de Tracktion Engine (GPL v3) et de JUCE (AGPL v3).
# =============================================================================

cmake_minimum_required(VERSION 3.22)

if (APPLE)
    # macOS 12 (Monterey) minimum
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Version minimale de macOS")
endif()

project(DocArtStudio VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    # Bibliothèque C++ intégrée au .exe : rien d'autre à installer sous Windows
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# --- Moteur audio : JUCE + Tracktion Engine (sous-module libs/tracktion_engine)
set(TRACKTION_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/tracktion_engine")

if (NOT EXISTS "${TRACKTION_DIR}/modules/juce/CMakeLists.txt")
    message(FATAL_ERROR "Le moteur audio est absent. Lance : git submodule update --init --recursive")
endif()

add_subdirectory("${TRACKTION_DIR}/modules/juce" juce EXCLUDE_FROM_ALL)
add_subdirectory("${TRACKTION_DIR}/modules" tracktion EXCLUDE_FROM_ALL)

# --- Le programme
set(DOCART_PRODUCT_NAME "DOC ART STUDIO")

juce_add_gui_app(DocArtStudio
    PRODUCT_NAME "${DOCART_PRODUCT_NAME}"
    VERSION "${PROJECT_VERSION}"
    COMPANY_NAME "DOC ART"
    BUNDLE_ID "com.docart.studio"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    DOCUMENT_EXTENSIONS docart
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "DOC ART STUDIO a besoin du micro pour enregistrer ta voix et tes instruments."
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    PLUGINHOST_AU TRUE)

juce_add_binary_data(DocArtStudioData
    HEADER_NAME "DocArtBinaryData.h"
    NAMESPACE DocArtData
    SOURCES
        Resources/fonts/Inter-Regular.otf
        Resources/fonts/Inter-SemiBold.otf
        Resources/icon.png)

target_sources(DocArtStudio PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/ArrangeView.cpp
    Source/MixerView.cpp
    Source/SelfTest.cpp)

target_include_directories(DocArtStudio PRIVATE Source)

target_compile_definitions(DocArtStudio PRIVATE
    DOCART_VERSION="${PROJECT_VERSION}"
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:DocArtStudio,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:DocArtStudio,JUCE_VERSION>"
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=1
    $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LADSPA=1>
    $<$<PLATFORM_ID:Windows>:JUCE_ASIO=1>
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)

target_link_libraries(DocArtStudio PRIVATE
    DocArtStudioData
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)

set_target_properties(DocArtStudio PROPERTIES
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden)

if (APPLE)
    target_compile_options(DocArtStudio PRIVATE "-fno-aligned-allocation")
elseif (MSVC)
    # /utf-8 : les textes en français (accents) sont lus correctement
    target_compile_options(DocArtStudio PRIVATE /bigobj /utf-8)
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(DocArtStudio PRIVATE "-latomic")
endif()
