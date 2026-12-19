#pragma once

#include "Fx/FxCore.h"

//==============================================================================
/** La fenêtre commune de la famille Dynamique (phase 6, suite) : SSL Bus, 1176, Opto, LA-2A, ASA-6A, Vari-Mu,
    D-Comp, Gate, De-Esser, Soothe1, L-Pro, Limit 2, Maxim, Limiter, SoftLimit, MV2, Parallèle Comp, Devil Doc.

    En-tête : logo DA doré, petit bouton rond de contournement, annuler / rétablir, A/B, copie, réglages < >,
    thème (1 à 9 et 0), Afficher 50 / 100 / 150 / 200 %, aide, épingle. Au milieu : l'aiguille VU (compresseurs),
    l'écran (onde qui arrive, réduction en rouge, courbe de transfert, seuil ou plafond déplaçable), les vumètres.
    En bas : les boutons de l'effet, rangés par sections. Toute la fenêtre s'agrandit à la souris (même dessin,
    plus grand : aucun texte coupé), la taille est gardée dans le projet. */
namespace Fx::CompPro { struct ThemeColours; }

namespace Fx::Rack
{
    enum class Kind { compressor, limiter, gate, deEsser, soothe, multiband, equalizer };

    /** La famille Égaliseurs (phase 8) : un écran propre à l'effet (courbe, poignées, analyseur), posé à la place
        de l'écran commun. La fenêtre garde l'en-tête, les vumètres, les réglages du bas et le pied. L'écran lit
        lui-même la file de l'analyseur (la fenêtre ne la touche plus). */
    class Screen  : public juce::Component
    {
    public:
        // Donnés par la fenêtre
        std::function<const CompPro::ThemeColours& ()> theme;
        std::function<void (int band)> selectBand;      // la page de réglages du bas (-1 : aucune)
        std::function<int ()> selectedBand;
        std::function<void ()> changed;                 // un réglage a changé : tout redessiner

        virtual void tick() {}                                              // 30 fois par seconde
        virtual bool action (const juce::String&)                { return false; }   // pour les tests
        virtual juce::String state (const juce::String&)         { return {}; }
    };

    /** La famille Multibande (phase 7) : ce que la fenêtre doit savoir des bandes. Les réglages d'une bande ont des
        identifiants « b1thr », « b2gain »... : les sections dont tous les réglages commencent par « bN » sont celles
        de la bande N (une seule bande affichée à la fois, choisie sur l'écran ou avec [ et ]). */
    struct Bands
    {
        int count = 0;                                              // nombre de bandes au plus
        std::function<int (const float* params)> active;            // nombre de bandes en service (facultatif)
        std::function<juce::String (int band)> name;                // nom court sur l'écran
        juce::StringArray handles;                                  // fréquences déplaçables sur l'écran
        bool handlesAreBands = false;                               // vrai : poignée k = centre de la bande k (égaliseur)
        juce::String soloSuffix, bypassSuffix, gainSuffix, thresholdSuffix;

        /** Les valeurs envoyées par bande : réduction (dB, du haut), gain signé (dB), ou niveau (dB pleine échelle). */
        enum class Bars { reduction, signedGain, level };
        Bars bars = Bars::reduction;

        /** La courbe (dB) à la fréquence f : `live` = valeurs de bande reçues (nullptr : la courbe au repos). */
        std::function<float (const float* params, const float* live, double freq)> response;

        /** Famille Égaliseurs : les réglages n'ont pas des identifiants « bN » (anciens projets). Facultatifs. */
        std::function<int (const juce::String& paramId)> bandOf;                        // la bande d'un réglage (-1 : commun)
        std::function<juce::String (int band, const juce::String& suffix)> idFor;       // l'identifiant d'un réglage de bande
        std::function<bool (const juce::String& paramId)> secondRow;                    // réglage de bande rangé sur la 2e ligne
    };

    struct Info
    {
        Kind kind = Kind::compressor;

        /** La courbe statique (sortie en dB pour une entrée en dB), pour l'écran. Facultative. */
        std::function<float (const float* params, float inDb)> transfer;

        juce::String lineId;            // le seuil (ou le plafond) : ligne déplaçable sur l'écran
        juce::String help;              // le texte de l'aide (touche H)
        int width = 940, height = 600;  // la taille de base (100 %)

        /** Facultatif : la ligne du pied (ex. le volume en LUFS du Limiter), à la place de la phrase de l'effet. */
        std::function<juce::String (EditorHost&)> status;

        Bands bands;                    // familles Multibande et Égaliseurs

        /** Famille Égaliseurs : l'écran propre à l'effet. */
        std::function<std::unique_ptr<Screen> (EditorHost&)> screen;
    };

    /** Branche la fenêtre commune sur un descripteur (le paramètre « theme » doit exister). */
    void attach (Descriptor&, Info);

    /** Les catégories des réglages d'usine, dans l'ordre des menus. */
    juce::StringArray getPresetCategories();

    /** Les trames de l'écran poussées par le son toutes les 10 ms : entrée, sortie (dB crête), réduction (dB),
        puis, pour Soothe1, la réduction de chaque bande. */
    constexpr int frameValues = 3;
    constexpr int sootheBands = 32;
    constexpr int maxBands = 6;         // famille Multibande : une valeur par bande après les trois premières

    /** Le rassembleur de trames, côté son (sans allocation). */
    struct FrameWriter
    {
        void prepare (double sampleRate)    { period = juce::jmax (1, juce::roundToInt (sampleRate * 0.010)); count = 0; inPeak = outPeak = 0.0f; gr = 0.0f; }

        inline void addInput (float absValue) noexcept      { inPeak = juce::jmax (inPeak, absValue); }
        inline void addOutput (float absValue) noexcept     { outPeak = juce::jmax (outPeak, absValue); }
        inline void addReduction (float db) noexcept        { gr = juce::jmax (gr, db); }

        /** Après chaque échantillon : pousse la trame quand 10 ms sont passées. `extra` : valeurs en plus (Soothe1). */
        inline void tick (SampleFifo* fifo, const float* extra = nullptr, int numExtra = 0) noexcept
        {
            if (++count < period)
                return;

            count = 0;

            if (fifo != nullptr)
            {
                float frame[frameValues + sootheBands];
                frame[0] = gainToDb (inPeak);
                frame[1] = gainToDb (outPeak);
                frame[2] = gr;

                for (int i = 0; i < numExtra && i < sootheBands; ++i)
                    frame[frameValues + i] = extra[i];

                fifo->pushValues (frame, frameValues + juce::jlimit (0, sootheBands, numExtra));
            }

            inPeak = outPeak = 0.0f;
            gr = 0.0f;
        }

        int period = 441, count = 0;
        float inPeak = 0.0f, outPeak = 0.0f, gr = 0.0f;
    };

    /** Pour le test automatique : les actions de la fenêtre (ab, copy, next, prev, pin, paint, zoom:<pourcent>,
        key:x, band:N, solo, bypassBand) et son état (slot, preset, pinned, theme, scale, history, bypass, kind,
        overlaps, band, bandValues). */
    bool editorAction (juce::Component& editor, const juce::String& action);
    juce::String editorState (juce::Component& editor, const juce::String& what);
}
