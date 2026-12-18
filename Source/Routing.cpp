// =============================================================================
//  Routage et groupes : les actions du clic droit (et de Cmd+G).
//  Tout passe par Tracks (le cœur : groupes, envois, aucune boucle de son) en une seule action à annuler.
// =============================================================================

#include "Routing.h"
#include "Dialogs.h"
#include "Fx/FxEffects.h"

namespace RoutingActions
{
namespace
{
    juce::String undoText()
    {
       #if JUCE_MAC
        return "Cmd+Z";
       #else
        return "Ctrl+Z";
       #endif
    }

    void tell (EditViewState& vs, const juce::String& text)
    {
        if (vs.showMessage && text.isNotEmpty())
            vs.showMessage (text);
    }

    /** « 3 pistes », « 1 piste ». */
    juce::String countText (int n, const juce::String& singular, const juce::String& plural)
    {
        return juce::String (n) + " " + (n > 1 ? plural : singular);
    }

    /** Un nom libre : « Groupe 2 » si « Groupe » existe déjà. */
    juce::String freeName (te::Edit& edit, const juce::String& base)
    {
        juce::StringArray names;

        for (auto& item : Tracks::getTracksInOrder (edit, false))
            names.add (item.track->getName());

        if (! names.contains (base))
            return base;

        for (int i = 2;; ++i)
            if (! names.contains (base + " " + juce::String (i)))
                return base + " " + juce::String (i);
    }

    te::Track* lastOf (const juce::Array<te::AudioTrack*>& tracks)
    {
        return tracks.isEmpty() ? nullptr : tracks.getLast();
    }

    juce::String refusedText (const juce::StringArray& refused)
    {
        if (refused.isEmpty())
            return {};

        return " Refusé pour "_fr + refused.joinIntoString (", ")
                 + " : le son reviendrait dans la piste (boucle de son, larsen)."_fr;
    }
}

//==============================================================================
std::vector<FxKind> getFxKinds()
{
    return {
        { "Reverb...", "Reverb", te::ReverbPlugin::xmlTypeName },
        { "Delay...", "Delay", te::DelayPlugin::xmlTypeName },
        { "Compression parallèle..."_fr, "Compression parallèle"_fr, FxCompPlugin::xmlTypeName },
        { "Vide (j'y mettrai mes effets)..."_fr, "Effet", {} },
    };
}

juce::Array<te::AudioTrack*> getSelectionForRouting (EditViewState& vs)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : vs.getSelectedTracks())
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (t))
        {
            list.addIfNotAlreadyThere (at);
        }
        else if (auto folder = dynamic_cast<te::FolderTrack*> (t))
        {
            // Un dossier sélectionné : les pistes qu'il contient
            for (auto sub : folder->getAllSubTracks (true))
                if (auto sat = dynamic_cast<te::AudioTrack*> (sub))
                    list.addIfNotAlreadyThere (sat);
        }
    }

    return list;
}

//==============================================================================
juce::String createGroupNow (EditViewState& vs, const juce::String& name, juce::Colour colour, bool withSelection)
{
    auto& edit = vs.edit;
    const auto sources = withSelection ? getSelectionForRouting (vs) : juce::Array<te::AudioTrack*>();
    auto* after = withSelection ? lastOf (sources) : vs.getSelectedItem();
    auto result = Tracks::createGroup (edit, name, colour, sources, after);

    if (result.track == nullptr)
        return "Le groupe n'a pas pu être créé."_fr;

    vs.setSelectedTrack (result.track);

    juce::String text = "Groupe « "_fr + result.track->getName() + " » créé, il sort vers « "_fr + result.outputName + " »."_fr;

    if (withSelection)
        text << " " << countText (result.routed, "piste y envoie", "pistes y envoient") << " leur son"_fr
             << (result.routed > 0 ? " (sortie de chaque piste : « "_fr + result.track->getName() + " »)."_fr : juce::String ("."));

    return text + refusedText (result.refused) + " " + undoText() + " pour annuler.";
}

juce::String createFxGroupNow (EditViewState& vs, const FxKind& kind, const juce::String& name, juce::Colour colour, bool withSelection)
{
    auto& edit = vs.edit;
    const auto senders = withSelection ? getSelectionForRouting (vs) : juce::Array<te::AudioTrack*>();
    auto* after = withSelection ? lastOf (senders) : vs.getSelectedItem();
    auto result = Tracks::createFxGroup (edit, name, colour, kind.effectType, senders, defaultSendDb, after);

    if (result.track == nullptr)
        return "Aucun groupe d'effets créé : il n'y a plus de bus d'effet libre (32 au plus)."_fr;

    vs.setSelectedTrack (result.track);

    juce::String text = "Groupe d'effets « "_fr + result.track->getName() + " » créé"_fr
                          + (kind.effectType.isNotEmpty() ? " avec l'effet "_fr + kind.defaultName : juce::String (" (vide : mets-y tes effets)"))
                          + ", son retour va vers « "_fr + result.outputName + " »."_fr;

    if (withSelection && result.routed > 0)
        text << " " << countText (result.routed, "piste y envoie", "pistes y envoient") << " à "_fr
             << juce::String (juce::roundToInt (defaultSendDb)) << " dB (envoi post-fader)."_fr;

    return text + refusedText (result.refused) + " " + undoText() + " pour annuler.";
}

juce::String deleteUnusedNow (EditViewState& vs)
{
    const auto unused = Tracks::getUnusedTracks (vs.edit);

    if (unused.isEmpty())
        return "Aucune piste inutilisée."_fr;

    juce::StringArray names;

    for (auto t : unused)
        names.add (t->getName());

    vs.setSelectedTrack (nullptr);
    const int deleted = Tracks::deleteTracks (vs.edit, unused);
    return countText (deleted, "piste inutilisée supprimée"_fr, "pistes inutilisées supprimées"_fr) + " ("_fr
             + names.joinIntoString (", ") + "). " + undoText() + " pour les remettre.";
}

//==============================================================================
void askCreateGroup (EditViewState& vs, bool withSelection)
{
    auto* p = &vs;
    const int n = getSelectionForRouting (vs).size();
    const auto message = withSelection ? "Le son de "_fr + countText (n, "piste sélectionnée"_fr, "pistes sélectionnées"_fr)
                                           + " ira dans ce groupe (sa sortie change toute seule)."
                                       : "Un groupe vide : choisis-le ensuite comme sortie d'une piste."_fr;

    askForNameAndColour ("Créer un groupe"_fr, message, freeName (vs.edit, "Groupe"), "Créer"_fr, [p, withSelection] (juce::String name, juce::Colour c)
    {
        tell (*p, createGroupNow (*p, name, c, withSelection));
    });
}

void askCreateFxGroup (EditViewState& vs, const FxKind& kind, bool withSelection)
{
    auto* p = &vs;
    const int n = withSelection ? getSelectionForRouting (vs).size() : 0;
    const auto message = (kind.effectType.isNotEmpty() ? "Un groupe d'effets avec l'effet "_fr + kind.defaultName + ". "
                                                       : "Un groupe d'effets vide : ajoute tes effets dans ses inserts. "_fr)
                           + (n > 0 ? countText (n, "piste sélectionnée y enverra"_fr, "pistes sélectionnées y enverront"_fr)
                                        + " leur son à "_fr + juce::String (juce::roundToInt (defaultSendDb)) + " dB."
                                    : juce::String ("Ouvre ensuite un envoi depuis une piste vers ce groupe."));

    askForNameAndColour ("Créer un groupe d'effets"_fr, message, freeName (vs.edit, kind.defaultName), "Créer"_fr,
                         [p, kind, withSelection] (juce::String name, juce::Colour c)
    {
        tell (*p, createFxGroupNow (*p, kind, name, c, withSelection));
    });
}

void copySendsToSelection (EditViewState& vs)
{
    auto from = vs.getSelectedTrack();

    if (from == nullptr)
        return;

    vs.edit.getUndoManager().beginNewTransaction ("Copier les envois"_fr);
    int tracks = 0;

    for (auto t : getSelectionForRouting (vs))
        if (t != from && Tracks::copySends (*from, *t) > 0)
            ++tracks;

    tell (vs, "Envois de « "_fr + from->getName() + " » copiés vers "_fr + countText (tracks, "piste", "pistes")
                + " (niveau, allumé ou non, pré ou post-fader). "_fr + undoText() + " pour annuler.");
}

void askDeleteUnused (EditViewState& vs)
{
    const auto unused = Tracks::getUnusedTracks (vs.edit);

    if (unused.isEmpty())
    {
        tell (vs, "Aucune piste inutilisée."_fr);
        return;
    }

    juce::StringArray names;

    for (auto t : unused)
        names.add (t->getName());

    auto* p = &vs;
    const int n = unused.size();
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle ("Supprimer les pistes inutilisées"_fr)
                                    .withMessage (countText (n, "piste inutilisée"_fr, "pistes inutilisées"_fr) + " : " + names.joinIntoString (", ")
                                                    + ".\n\nInutilisée : piste sans aucun clip ni prise (et pas armée), groupe où rien n'arrive, "
                                                      "groupe d'effets sans envoi, dossier vide.\n\n"_fr + undoText() + " pour les remettre.")
                                    .withButton ("Supprimer " + countText (n, "piste", "pistes"), 1)
                                    .withButton ("Annuler", 0),
                                  [p] (int result)
    {
        if (result == 1)
            tell (*p, deleteUnusedNow (*p));
    });
}

//==============================================================================
void addMenuItems (juce::PopupMenu& m, EditViewState& vs, bool forSelection)
{
    auto* p = &vs;
    const auto selection = forSelection ? getSelectionForRouting (vs) : juce::Array<te::AudioTrack*>();
    const int n = selection.size();

    m.addSeparator();

    if (n > 0)
        m.addItem ("Créer un groupe pour "_fr + (n > 1 ? "les " + juce::String (n) + " pistes sélectionnées"_fr : juce::String ("la piste sélectionnée"_fr))
                     + "...", [p] { askCreateGroup (*p, true); });

    m.addItem ("Créer un groupe (vide)..."_fr, [p] { askCreateGroup (*p, false); });

    juce::PopupMenu fx;

    for (auto& kind : getFxKinds())
        fx.addItem (kind.label, [p, kind, forSelection] { askCreateFxGroup (*p, kind, forSelection); });

    m.addSubMenu (n > 0 ? "Créer un groupe d'effets (envoi depuis "_fr + countText (n, "piste", "pistes") + ")"
                        : juce::String ("Créer un groupe d'effets"_fr), fx);

    // Copier les envois de la piste choisie vers les autres pistes sélectionnées
    if (forSelection && n > 1)
        if (auto from = vs.getSelectedTrack(); from != nullptr && Tracks::canSend (*from))
            m.addItem ("Copier les envois de « "_fr + from->getName() + " » vers les "_fr + juce::String (n - 1) + " autres pistes",
                       [p] { copySendsToSelection (*p); });

    const int unused = Tracks::getUnusedTracks (vs.edit).size();
    m.addItem (juce::PopupMenu::Item ("Supprimer les pistes inutilisées ("_fr + juce::String (unused) + ")...")
                 .setEnabled (unused > 0).setAction ([p] { askDeleteUnused (*p); }));
}
}
