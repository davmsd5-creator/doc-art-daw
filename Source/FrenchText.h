#pragma once

#include <juce_core/juce_core.h>

/** Texte en français (avec accents) : "Réverbération"_fr crée une juce::String en UTF-8. */
inline juce::String operator""_fr (const char* text, size_t numBytes)
{
    return juce::String::fromUTF8 (text, (int) numBytes);
}
