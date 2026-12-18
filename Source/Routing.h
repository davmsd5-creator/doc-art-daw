#pragma once

#include "EditViewState.h"

//==============================================================================
/** Routage et groupes (clic droit sur les pistes, Cmd+G) : créer un groupe pour les pistes sélectionnées,
    un groupe vide, un groupe d'effets (Reverb, Delay, compression parallèle...), copier les envois,
    supprimer les pistes inutilisées. Le nom et la couleur sont choisis dans une petite fenêtre ;
    tout est fait en une seule action à annuler. Aucune boucle de son n'est possible (message clair). */
namespace RoutingActions
{
    /** Les effets qu'on peut mettre dans un nouveau groupe d'effets. */
    struct FxKind
    {
        juce::String label, defaultName, effectType;    // effectType vide : groupe d'effets vide
    };

    std::vector<FxKind> getFxKinds();

    /** Ajoute au menu (clic droit) : groupes, groupe d'effets, copier les envois, supprimer les pistes inutilisées. */
    void addMenuItems (juce::PopupMenu&, EditViewState&, bool forSelection);

    // Les actions (elles demandent le nom et la couleur, puis agissent sur les pistes sélectionnées)
    void askCreateGroup (EditViewState&, bool withSelection);
    void askCreateFxGroup (EditViewState&, const FxKind&, bool withSelection);
    void copySendsToSelection (EditViewState&);
    void askDeleteUnused (EditViewState&);

    // Le cœur des actions (sans fenêtre : aussi pour le test automatique). Renvoie le message affiché.
    juce::String createGroupNow (EditViewState&, const juce::String& name, juce::Colour, bool withSelection);
    juce::String createFxGroupNow (EditViewState&, const FxKind&, const juce::String& name, juce::Colour, bool withSelection);
    juce::String deleteUnusedNow (EditViewState&);

    /** Les pistes que l'action « pour les pistes sélectionnées » prendrait (sans les dossiers). */
    juce::Array<te::AudioTrack*> getSelectionForRouting (EditViewState&);

    constexpr float defaultSendDb = -12.0f;     // le niveau des envois créés vers un nouveau groupe d'effets
}
