#pragma once

#include "Fx/FxCore.h"

//==============================================================================
/** Comp Pro (phase 6) : le compresseur moderne de DOC ART, sur le type « docartComp » (les anciens
    projets avec le Compresseur s'ouvrent dans Comp Pro, mêmes réglages, même son en style Clean). */
namespace Fx::CompPro
{
    /** Les styles, dans l'ordre du réglage « style ». */
    juce::StringArray getStyleNames();

    /** Les thèmes de couleur (touches 1 à 9 puis 0) : la couleur principale et son nom. */
    struct ThemeColours
    {
        juce::String name;
        juce::Colour accent, curve, reduction, background;
    };

    const ThemeColours& getTheme (int index);
    int getNumThemes();

    /** Le genou réellement utilisé (le style l'adoucit), et la compensation automatique. */
    float effectiveKnee (int style, float knee);
    float autoMakeupDb (int style, float threshold, float ratio, float knee);

    /** La courbe statique : niveau de sortie (dB) pour un niveau d'entrée (dB), avec ces réglages
        (dans l'ordre du descripteur). Sert à l'affichage et aux tests. */
    float transfer (const float* params, float inDb);

    /** Les catégories des réglages d'usine, dans l'ordre du menu. */
    juce::StringArray getPresetCategories();

    /** Les trames de l'affichage poussées par le son : niveau d'entrée, de sortie (dB crête), réduction (dB). */
    constexpr int frameValues = 3;

    /** Ouverture d'un ancien projet : chaque « Compresseur » du moteur devient Comp Pro, réglages repris.
        Renvoie le nombre de compresseurs convertis. */
    int upgradeLegacyCompressors (juce::ValueTree editState);

    /** Pour le test automatique : les actions de la fenêtre (ab, copy, next, prev, pin, sidechain, paint, key:x)
        et son état (slot, preset, pinned, sidechain, history, accent). */
    bool editorAction (juce::Component& editor, const juce::String& action);
    juce::String editorState (juce::Component& editor, const juce::String& what);
}
