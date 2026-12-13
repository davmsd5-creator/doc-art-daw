#pragma once

#include "EngineSetup.h"

//==============================================================================
/** Les raccourcis clavier personnalisables (V6, étape 5).
    Studio > Raccourcis clavier... : chaque commande, ses touches ; on en ajoute, on en change, on en enlève,
    « Revenir aux touches d'origine » remet tout. Les choix sont gardés dans les réglages du studio. */
namespace Shortcuts
{
    /** Au démarrage, après l'enregistrement des commandes : remet les touches choisies par l'utilisateur. */
    void load (juce::ApplicationCommandManager&);

    /** Garde les touches actuelles dans les réglages (seulement ce qui diffère des touches d'origine). */
    void save (juce::ApplicationCommandManager&);

    /** Remet les touches d'origine (et les garde). */
    void resetToDefaults (juce::ApplicationCommandManager&);

    /** La fenêtre des raccourcis. */
    void showEditor (juce::ApplicationCommandManager&, juce::Component* parent);

    /** « ⌘⇧N », « Ctrl + Maj + N », « Espace »... */
    juce::String describe (const juce::KeyPress&);
}
