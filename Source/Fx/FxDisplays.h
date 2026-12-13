#pragma once

#include "Fx/FxUi.h"

//==============================================================================
/** Les affichages partagés par les effets de dynamique (courbe de transfert, historique de la réduction). */
namespace Fx
{
    /** L'affichage d'un effet de dynamique :
        - à gauche, la courbe entrée / sortie (et le niveau qui arrive, en point) ;
        - au milieu, l'historique des 4 dernières secondes (réduction de gain, ou gain + / - pour le transient) ;
        - à droite, la barre de réduction. */
    class DynamicsDisplay  : public juce::Component,
                             public Refreshable
    {
    public:
        struct Config
        {
            std::function<float (float inDb)> transfer;     // sortie (dB) pour une entrée (dB) ; vide : pas de courbe
            bool bipolar = false;                           // historique en + / - (meters.values[2] et [3])
            float range = 24.0f;                            // échelle de l'historique (dB)
            juce::String historyTitle = "RÉDUCTION DE GAIN"_fr; // au-dessus de l'historique
            std::function<juce::String()> status;           // une ligne d'information (facultatif)
            bool showLevelDot = true;                       // meters.values[0] = niveau détecté (dB)
        };

        DynamicsDisplay (EditorHost&, Config);

        void refresh() override;
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        EditorHost& host;
        Config config;
        ReductionMeter meter;
        std::vector<float> history, historyDown;
        int historyPos = 0;
        float level = -120.0f;
        juce::Rectangle<int> curveArea, historyArea;
    };
}
