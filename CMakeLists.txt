# =============================================================================
#  DOC ART STUDIO - le studio voix de DOC ART
#  Un DAW pensé pour la voix : enregistrer, choisir ses prises, mixer, exporter.
#  Fabrication avec CMake (Windows, Mac et Linux).
#  Le moteur audio vient de Tracktion Engine (GPL v3) et de JUCE (AGPL v3).
# =============================================================================

cmake_minimum_required(VERSION 3.22)

if (APPLE)
    # macOS 12 (Monterey) minimum
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Version minimale de macOS")
endif()

project(DocArtStudio VERSION 1.0.0 LANGUAGES C CXX)

# Numéro de fabrication (donné par GitHub). N'influence que l'écran "À propos".
set(DOCART_BUILD_NUMBER "0" CACHE STRING "Numéro de fabrication")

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

# Corrections du moteur audio, appliquées à la source (boucle façon Cubase...)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/CorrectionsMoteur.cmake")

add_subdirectory("${TRACKTION_DIR}/modules/juce" juce EXCLUDE_FROM_ALL)
add_subdirectory("${TRACKTION_DIR}/modules" tracktion EXCLUDE_FROM_ALL)
add_subdirectory(libs/lame)    # l'encodeur MP3 de l'export (LAME, licence LGPL)

# --- Le programme
juce_add_gui_app(DocArtStudio
    PRODUCT_NAME "DOC ART STUDIO"
    VERSION "${PROJECT_VERSION}"
    COMPANY_NAME "DOC ART"
    BUNDLE_ID "com.docart.studio"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    DOCUMENT_EXTENSIONS docart
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "DOC ART STUDIO a besoin du micro pour enregistrer ta voix."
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

set(DOCART_SOURCES
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/ArrangeView.cpp
    Source/Automation.cpp
    Source/AutomationActions.cpp
    Source/Browser.cpp
    Source/Markers.cpp
    Source/Shortcuts.cpp
    Source/EffectChains.cpp
    Source/ProjectSafety.cpp
    Source/HistoryPanel.cpp
    Source/VocalSession.cpp
    Source/Lanes.cpp
    Source/Tracks.cpp
    Source/ClipEdit.cpp
    Source/Sections.cpp
    Source/MixerView.cpp
    Source/ConsoleRack.cpp
    Source/Routing.cpp
    Source/Export.cpp
    Source/VoiceChain.cpp
    Source/PitchCorrect.cpp
    Source/Presets.cpp
    Source/PresetLibrary.cpp
    Source/Tuning.cpp
    Source/Align.cpp
    Source/Clean.cpp
    Source/BeatAnalysis.cpp
    Source/AutoMix.cpp
    Source/Loudness.cpp
    Source/Master.cpp
    Source/AutoMaster.cpp
    Source/SilenceCut.cpp
    Source/Waveform.cpp
    Source/TrackInspector.cpp
    Source/Fx/FxCore.cpp
    Source/Fx/FxUi.cpp
    Source/Fx/FxPlugin.cpp
    Source/Fx/FxEffects.cpp
    Source/Fx/FxEq.cpp
    Source/Fx/FxEqScreen.cpp
    Source/Fx/FxEq31.cpp
    Source/Fx/FxAnalogEq.cpp
    Source/Fx/FxDisplays.cpp
    Source/Fx/FxDynamics.cpp
    Source/Fx/FxCompPro.cpp
    Source/Fx/FxCompProUi.cpp
    Source/Fx/FxMultibandFx.cpp
    Source/Fx/FxRackUi.cpp
    Source/Fx/FxCharComps.cpp
    Source/Fx/FxLimitersPro.cpp
    Source/Fx/FxSoothe.cpp
    Source/Fx/FxSpace.cpp
    Source/Fx/FxColour.cpp
    Source/SelfTest.cpp
    Source/SelfTestEdit.cpp
    Source/SelfTestMixer.cpp
    Source/SelfTestExport.cpp
    Source/SelfTestVoice.cpp
    Source/SelfTestPitch.cpp
    Source/SelfTestTuning.cpp
    Source/SelfTestAlign.cpp
    Source/SelfTestClean.cpp
    Source/SelfTestBeat.cpp
    Source/SelfTestMix.cpp
    Source/SelfTestMaster.cpp
    Source/SelfTestFx.cpp
    Source/SelfTestAutomation.cpp
    Source/SelfTestEditPro.cpp
    Source/SelfTestPlugins.cpp
    Source/SelfTestProject.cpp
    Source/SelfTestExportPro.cpp
    Source/SelfTestEngine.cpp
    Source/SelfTestLibrary.cpp
    Source/SelfTestFoundations.cpp
    Source/SelfTestSilence.cpp
    Source/SelfTestCorrectionB.cpp
    Source/SelfTestInspector.cpp
    Source/SelfTestConsole.cpp
    Source/SelfTestRouting.cpp
    Source/SelfTestAutomationFull.cpp
    Source/SelfTestBrowser.cpp
    Source/SelfTestCompPro.cpp
    Source/SelfTestDynamics.cpp
    Source/SelfTestMultiband.cpp
    Source/SelfTestEq.cpp)

target_sources(DocArtStudio PRIVATE ${DOCART_SOURCES})
target_include_directories(DocArtStudio PRIVATE Source)

# Le numéro de fabrication n'est donné qu'aux fichiers du programme (pas au moteur),
# pour que GitHub puisse réutiliser le moteur déjà fabriqué d'une fois sur l'autre.
set_source_files_properties(Source/Main.cpp Source/MainComponent.cpp
    PROPERTIES COMPILE_DEFINITIONS "DOCART_BUILD_NUMBER=${DOCART_BUILD_NUMBER}")

target_compile_definitions(DocArtStudio PRIVATE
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
    docart_lame
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_dsp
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
