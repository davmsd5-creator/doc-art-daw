#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "FrenchText.h"

//==============================================================================
/** Mesurer le volume comme les plateformes de streaming (V5, étape 3).

    - La loudness (LUFS, norme ITU-R BS.1770-4, celle de Spotify, YouTube, Apple Music, Deezer) : le son
      passe par la pondération K (un plateau qui monte les aigus de 4 dB, puis un coupe-bas vers 38 Hz,
      à peu près comme l'oreille), puis on fait la moyenne de l'énergie par blocs de 400 ms.
        - momentanée : les 400 dernières ms ; court terme : les 3 dernières secondes ;
        - intégrée : tout le morceau, sans les silences (sous -70 LUFS) ni les passages très calmes
          (10 LU sous la moyenne) : c'est LE chiffre que les plateformes regardent.
    - La crête réelle (dBTP) : le son est suréchantillonné 4 fois pour voir les crêtes qui passent
      entre les échantillons (celles qui saturent après la conversion en MP3, AAC ou Ogg).
    - La plage de loudness (LU, EBU Tech 3342) : l'écart entre les passages calmes et les passages forts. */
namespace Loudness
{
    /** La pondération K d'un canal (deux filtres à la suite). */
    struct KFilter
    {
        void prepare (double sampleRate);
        void reset();

        inline float process (float x) noexcept
        {
            double v = x;

            for (int s = 0; s < 2; ++s)
            {
                const double y = b[s][0] * v + z[s][0];
                z[s][0] = b[s][1] * v - a[s][1] * y + z[s][1];
                z[s][1] = b[s][2] * v - a[s][2] * y;
                v = y;
            }

            return (float) v;
        }

        double b[2][3] {}, a[2][3] {}, z[2][2] {};
    };

    //==============================================================================
    /** La crête réelle d'un canal : 4 fois plus de points (interpolation par sinus cardinal fenêtré). */
    class TruePeakDetector
    {
    public:
        static constexpr int halfTaps = 8;

        void reset();

        /** Ajoute un échantillon. Renvoie la plus grande valeur absolue de l'intervalle qui va de
            l'échantillon reçu il y a `halfTaps` appels au suivant (les deux bouts et 3 points entre eux). */
        float push (float x) noexcept;

    private:
        float history[4 * halfTaps] {};     // deux fois les 16 derniers échantillons (lecture d'un seul bloc)
        int pos = 0;
    };

    //==============================================================================
    /** La mesure en continu, pour les vumètres (sans allocation pendant la lecture). */
    class Meter
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void process (const float* const* channels, int numChannels, int numSamples) noexcept;

        float getMomentary() const      { return momentary.load(); }       // LUFS (-100 : rien)
        float getShortTerm() const      { return shortTerm.load(); }
        float getIntegrated() const     { return integrated.load(); }

    private:
        void endOfStep() noexcept;

        KFilter filters[2];
        int stepLength = 4410, stepCount = 0, stepsFilled = 0, ringPos = 0;
        double stepSum = 0.0;
        double ring[30] {};

        // L'intégrée : un histogramme des blocs de 400 ms (par 0,1 LU, de -70 à +5 LUFS)
        static constexpr int numBins = 750;
        double binEnergy[numBins] {};
        int binCount[numBins] {};

        std::atomic<float> momentary { -100.0f }, shortTerm { -100.0f }, integrated { -100.0f };
    };

    //==============================================================================
    struct Analysis
    {
        bool ok = false;
        double seconds = 0.0;
        float integrated = -100.0f;     // LUFS
        float truePeak = -100.0f;       // dBTP
        float samplePeak = -100.0f;     // dBFS
        float shortTermMax = -100.0f;   // LUFS : le passage de 3 s le plus fort
        float range = 0.0f;             // LU : la plage de loudness
    };

    /** Mesure tout un son (stéréo ou mono). `withTruePeak` : faux pour aller plus vite (la loudness seule). */
    Analysis analyse (const juce::AudioBuffer<float>&, double sampleRate, bool withTruePeak = true);
    Analysis analyseFile (const juce::File&);

    /** "-14,0 LUFS", "-1,0 dBTP", "6,2 LU" (et "-" quand il n'y a rien). */
    juce::String lufsText (float);
    juce::String dbtpText (float);
    juce::String luText (float);
}
