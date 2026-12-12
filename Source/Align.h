#pragma once

#include "Lanes.h"
#include "Tracks.h"

//==============================================================================
/** Aligner (V4, étape 1) : caler une doublure, des chœurs ou des backs sur le lead, façon VocAlign.

    On compare, toutes les 10 ms, le son du clip et celui de la piste de référence au même moment (l'énergie
    et la couleur du son, sur 20 bandes de fréquences), puis on cherche le meilleur chemin entre les deux
    (déformation temporelle, ±300 ms au plus). Le clip est ensuite rendu à nouveau : chaque passage avance ou
    recule pour tomber en même temps que la référence, sans changer de hauteur (méthode PSOLA, le timbre est
    gardé). Comme pour « Accorder », le fichier d'origine n'est jamais touché, une version « alignée » est
    fabriquée dans le dossier Audio de la session, et on peut revenir en arrière (Cmd+Z, ou « Annuler
    l'alignement »). */
namespace Align
{
    constexpr double frameSeconds = 0.010;
    constexpr double maxShiftSeconds = 0.300;

    /** Vide si le clip peut être aligné, sinon la raison. */
    juce::String canAlign (te::Clip&);
    bool isAligned (const te::Clip&);
    juce::String getReferenceName (const te::Clip&);

    /** Les pistes qui peuvent servir de référence pour ce clip (du son au même moment), le lead d'abord. */
    juce::Array<te::AudioTrack*> getReferenceTracks (te::Clip&);

    struct Result
    {
        bool ok = false;
        juce::String error;
        double averageShiftMs = 0.0, maxShiftMs = 0.0;
    };

    /** Aligne le clip sur ce que joue la piste de référence au même moment (strength : 1 = exactement, 0,5 = à moitié). */
    Result alignClip (te::WaveAudioClip&, te::AudioTrack& reference, float strength);

    /** Aligne plusieurs clips (une seule action à annuler) ; renvoie le message à afficher. */
    juce::String alignClips (const juce::Array<te::WaveAudioClip*>&, te::AudioTrack& reference, float strength);

    /** Le clip rejoue la prise telle qu'elle était avant l'alignement. */
    bool removeAlignment (te::WaveAudioClip&);

    /** La force choisie (dans les réglages du studio), de 0,1 à 1. */
    float getStrength();
    void setStrength (float);

    /** Le calcul seul (pour le test) : pour chaque mesure de la référence, la mesure du clip qui lui correspond. */
    std::vector<float> computeWarp (const std::vector<float>& reference, const std::vector<float>& target, double sampleRate);
}
