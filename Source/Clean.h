#pragma once

#include "Lanes.h"
#include "Tracks.h"

//==============================================================================
/** Nettoyer (V4, étapes 2 et 3).

    Les respirations : elles sont trouvées toutes seules dans la partie jouée par le clip (là où il n'y a pas
    de note chantée : un souffle assez fort, au son large et doux, pas un « s »), puis chaque respiration
    devient son propre petit clip « respiration », baissé du nombre de dB choisi (ou presque coupé), avec des
    fondus de 5 ms. On peut ensuite régler chaque respiration à la main comme n'importe quel clip, et tout
    s'annule en une fois (Cmd+Z). */
namespace Clean
{
    struct Breath
    {
        double start = 0.0, end = 0.0;      // secondes (dans le fichier pour findBreathsInFile, dans le morceau pour findBreaths)
        float levelDb = -100.0f;
    };

    /** Les respirations d'une partie d'un fichier. */
    std::vector<Breath> findBreathsInFile (const juce::File&, double offsetSeconds, double lengthSeconds);

    /** Les respirations de la partie jouée par le clip, dans le temps du morceau. */
    std::vector<Breath> findBreaths (te::WaveAudioClip&);

    /** « Enlever » : les respirations descendent à ce volume (presque coupées). */
    constexpr float removeGainDb = -60.0f;

    struct BreathResult
    {
        int found = 0;
        juce::Array<te::Clip*> breathClips;
        juce::String message;
    };

    /** Baisse les respirations des clips de `gainDb` (removeGainDb : les enlève), en une seule action à annuler. */
    BreathResult reduceBreaths (te::Edit&, const juce::Array<te::WaveAudioClip*>&, float gainDb);
}
