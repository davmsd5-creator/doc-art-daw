#pragma once

// En-tête commun : JUCE (interface, audio) + Tracktion Engine (moteur du DAW)
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <tracktion_engine/tracktion_engine.h>

#include "DocArtBinaryData.h"

namespace te = tracktion;
using namespace std::literals;
using namespace tracktion::literals;

/** Texte en français (avec accents) : "Réverbération"_fr crée une juce::String en UTF-8. */
inline juce::String operator""_fr (const char* text, size_t numBytes)
{
    return juce::String::fromUTF8 (text, (int) numBytes);
}
