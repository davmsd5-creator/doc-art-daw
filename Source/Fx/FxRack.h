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
namespace Fx::Rack
{
    enum class Kind { compressor, limiter, gate, deEsser, soothe };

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
    };

    /** Branche la fenêtre commune sur un descripteur (le paramètre « theme » doit exister). */
    void attach (Descriptor&, Info);

    /** Les catégories des réglages d'usine, dans l'ordre des menus. */
    juce::StringArray getPresetCategories();

    /** Les trames de l'écran poussées par le son toutes les 10 ms : entrée, sortie (dB crête), réduction (dB),
        puis, pour Soothe1, la réduction de chaque bande. */
    constexpr int frameValues = 3;
    constexpr int sootheBands = 32;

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
        key:x) et son état (slot, preset, pinned, theme, scale, history, bypass, kind, overlaps). */
    bool editorAction (juce::Component& editor, const juce::String& action);
    juce::String editorState (juce::Component& editor, const juce::String& what);
}
