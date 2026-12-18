#pragma once

#include "DocArtCommon.h"

//==============================================================================
/*  Les formes d'onde des pistes (correction B, après le test Mac de la phase 2B).

    Ce n'est que de l'affichage : le son et le moteur audio ne sont pas touchés.

    - Pour chaque fichier, les crêtes (le plus bas et le plus haut) sont calculées une fois,
      en arrière-plan, à plusieurs finesses (64, 256, 1024, 4096, 16384 échantillons par case),
      et gardées pour chaque canal : la stéréo pourra être dessinée plus tard sans rien recalculer.
    - Quand on zoome très fort (moins de 64 échantillons par pixel), on lit les vrais échantillons
      du fichier : la courbe reste juste et fluide, jamais en escalier ni en blocs.
    - La forme est centrée sur la ligne du milieu, à son amplitude réelle (le volume du clip compris),
      multipliée par le zoom vertical (indépendant du zoom horizontal).
*/
namespace Waveform
{
    /** Les crêtes d'un fichier. Rempli en arrière-plan ; `ready` passe à vrai à la fin. */
    struct Peaks
    {
        struct MinMax { float min = 0.0f, max = 0.0f; };

        static constexpr int baseBin = 64;          // échantillons par case, finesse 0
        static constexpr int numLevels = 5;         // 64, 256, 1024, 4096, 16384

        double sampleRate = 44100.0;
        juce::int64 length = 0;                     // en échantillons
        int numChannels = 0;

        // levels[finesse][canal][case]
        std::vector<std::vector<std::vector<MinMax>>> levels;
        std::atomic<bool> ready { false };
        std::atomic<bool> failed { false };

        static int binSize (int level)              { return baseBin << (2 * level); }
    };

    /** Comment dessiner les canaux. Mono : tous les canaux réunis en une seule forme centrée. */
    enum class Layout { mono };

    /** Le cache des crêtes (un seul pour tout le studio). Prévient ses écouteurs quand un fichier est prêt. */
    class Cache  : public juce::ChangeBroadcaster
    {
    public:
        static Cache& get();

        /** Les crêtes du fichier (peut-être pas encore prêtes : le calcul est lancé en arrière-plan). */
        std::shared_ptr<Peaks> getPeaks (const juce::File&);

        /** Lit les vrais échantillons [start, start + num) du fichier, canaux séparés (pour le zoom très fort). */
        bool readSamples (const juce::File&, juce::int64 start, int num, juce::AudioBuffer<float>& dest);

        /** Attend que les crêtes du fichier soient prêtes (pour les tests). */
        bool waitUntilReady (const juce::File&, int timeoutMs);

        ~Cache() override;

    private:
        Cache();
        struct Entry;
        juce::CriticalSection lock;
        std::map<juce::String, std::shared_ptr<Entry>> entries;
        juce::ThreadPool pool { 1 };
        juce::AudioFormatManager formats;

        std::shared_ptr<Entry> entryFor (const juce::File&);
        friend struct BuildJob;
    };

    /** Ce qu'on dessine : un morceau [sourceStart, sourceEnd] (en secondes dans le fichier) dans `area`. */
    struct Request
    {
        juce::File file;
        double sourceStart = 0.0, sourceEnd = 0.0;
        float gain = 1.0f;                          // volume du clip
        float verticalZoom = 1.0f;                  // zoom vertical (1 = amplitude réelle)
        juce::Colour colour;
        Layout layout = Layout::mono;
    };

    /** Dessine la forme d'onde. Faux si les crêtes ne sont pas encore prêtes (rien n'est dessiné). */
    bool draw (juce::Graphics&, juce::Rectangle<float> area, const Request&);

    /** Les valeurs (bas, haut) de chaque colonne de pixels, comme elles seront dessinées (pour les tests).
        Vide si les crêtes ne sont pas prêtes. */
    std::vector<Peaks::MinMax> columns (const Request&, int numColumns);

    /** La couleur par défaut des formes d'onde : bleu. */
    juce::Colour defaultColour();
}
