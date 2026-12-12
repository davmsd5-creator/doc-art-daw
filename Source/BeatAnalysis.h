#pragma once

#include "DocArtCommon.h"

//==============================================================================
/** Outils intelligents (V5, étape 1) : le tempo et la tonalité du beat, trouvés en l'écoutant.

    - Le tempo : on suit les attaques du beat (les coups de grosse caisse, de caisse claire, de charley...),
      puis on cherche l'écart qui revient le plus souvent entre elles (et ses multiples), de 60 à 200 BPM ;
      entre deux tempos possibles (70 ou 140...), celui autour de 110 BPM est préféré.
    - La tonalité : on additionne l'énergie de chaque note (Do, Do#, Ré...) sur tout le beat, puis on la
      compare au profil des 24 tonalités (majeures et mineures). Un beat sans notes (que des percussions)
      n'a pas de tonalité : rien n'est proposé. */
namespace BeatAnalysis
{
    struct Result
    {
        bool ok = false;
        double bpm = 0.0;
        float tempoConfidence = 0.0f;   // 0 à 1
        int keyRoot = -1;               // 0 = Do ... 11 = Si ; -1 : pas de tonalité claire
        bool minor = false;
        float keyConfidence = 0.0f;     // corrélation avec le profil de la tonalité
    };

    /** Écoute le fichier (au plus `maxSeconds`, pris au milieu du morceau). */
    Result analyse (const juce::File&, double maxSeconds = 90.0);

    /** Le tempo d'une courbe d'attaques (`framesPerSecond` mesures par seconde). */
    double estimateTempo (const std::vector<float>& onsetEnvelope, double framesPerSecond, float& confidence);

    /** La tonalité d'un profil de notes (12 valeurs, Do à Si). */
    void estimateKey (const std::array<double, 12>& chroma, int& root, bool& minor, float& confidence);
}
