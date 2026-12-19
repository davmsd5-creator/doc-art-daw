#include "ArrangeView.h"
#include "Dialogs.h"
#include "Mixer.h"
#include "Markers.h"
#include "Commands.h"
#include "Routing.h"
#include "AutomationActions.h"
#include "Tuning.h"
#include "Align.h"
#include "Clean.h"

//==============================================================================
// Outils de dessin de la grille (mesures et temps)
//==============================================================================
namespace
{
    struct GridLine
    {
        float x;
        bool isBar;
        int barNumber;   // 1, 2, 3...
    };

    std::vector<GridLine> getGridLines (const EditViewState& vs, int width)
    {
        std::vector<GridLine> lines;
        auto& ts = vs.edit.tempoSequence;
        const double grid = vs.getGridBeats();
        const double barBeats = (double) EditHelpers::getTimeSigNumerator (vs.edit);
        const double startBeat = juce::jmax (0.0, ts.toBeats (te::TimePosition::fromSeconds (vs.xToTime (0.0f))).inBeats());
        const double endBeat = ts.toBeats (te::TimePosition::fromSeconds (vs.xToTime ((float) width))).inBeats();

        for (double b = std::floor (startBeat / grid) * grid; b <= endBeat + grid && lines.size() < 4000; b += grid)
        {
            const float x = vs.timeToX (ts.toTime (te::BeatPosition::fromBeats (b)));
            const double barIndex = b / barBeats;
            const bool isBar = std::abs (barIndex - std::round (barIndex)) < 1.0e-6;
            lines.push_back ({ x, isBar, (int) std::round (barIndex) + 1 });
        }

        return lines;
    }

    //==============================================================================
    /** La touche pour annuler, selon le système. */
    juce::String undoKeys()
    {
       #if JUCE_MAC
        return "Cmd+Z";
       #else
        return "Ctrl+Z";
       #endif
    }

    /** « Cmd+C » sur Mac, « Ctrl+C » sur Windows. */
    juce::String cmdKey (const juce::String& key)
    {
       #if JUCE_MAC
        return "Cmd+" + key;
       #else
        return "Ctrl+" + key;
       #endif
    }

    /** Lance une commande du studio (menus, raccourcis) depuis un clic droit. */
    void runCommand (int id)
    {
        if (AppCommands::manager != nullptr)
            AppCommands::manager->invokeDirectly (id, true);
    }

    /** Renommer une piste ou un dossier. */
    void askToRename (te::Track& track)
    {
        te::Track::Ptr t (&track);
        const bool isFolder = Tracks::isFolder (track);

        askForText (isFolder ? "Renommer le dossier" : "Renommer la piste", "Nouveau nom :", track.getName(), "Renommer",
                    [t] (juce::String name) { Tracks::rename (*t, name); });
    }

    /** Les choix communs aux pistes et aux dossiers (clic droit sur l'en-tête) : couleur, sortie, envois,
        dupliquer, monter, descendre, ranger dans un dossier, ajouter une piste, supprimer. */
    void addTrackMenuItems (juce::PopupMenu& m, EditViewState& vs, te::Track& track)
    {
        te::Track::Ptr t (&track);
        auto& edit = track.edit;
        const bool isFolder = Tracks::isFolder (track);
        auto* viewState = &vs;

        // Couleur
        {
            juce::PopupMenu colours;
            const auto names = Theme::trackColourNames();
            const auto current = Tracks::getColour (track);

            for (int i = 0; i < names.size(); ++i)
            {
                const auto c = Theme::trackColour (i);
                colours.addItem (juce::PopupMenu::Item (names[i]).setColour (c).setTicked (current == c)
                                   .setAction ([t, c] { Tracks::setColour (*t, c); }));
            }

            m.addSubMenu ("Couleur", colours);
        }

        // Couleur des formes d'onde : bleu par défaut, ou au choix
        if (dynamic_cast<te::AudioTrack*> (&track) != nullptr)
        {
            juce::PopupMenu waves;
            const auto current = track.state.getProperty (EditHelpers::waveColourID).toString();
            waves.addItem (juce::PopupMenu::Item ("Bleu (par défaut)"_fr).setColour (Waveform::defaultColour()).setTicked (current.isEmpty())
                             .setAction ([t] { EditHelpers::setWaveColour (*t, {}); }));
            waves.addItem (juce::PopupMenu::Item ("Comme la piste").setColour (EditHelpers::getTrackColour (track).brighter (0.35f))
                             .setTicked (current == "track").setAction ([t] { EditHelpers::setWaveColour (*t, "track"); }));
            waves.addSeparator();
            const auto names = Theme::trackColourNames();

            for (int i = 0; i < names.size(); ++i)
            {
                const auto c = Theme::trackColour (i).brighter (0.2f);
                const auto text = c.toString();
                waves.addItem (juce::PopupMenu::Item (names[i]).setColour (c).setTicked (current == text)
                                 .setAction ([t, text] { EditHelpers::setWaveColour (*t, text); }));
            }

            m.addSubMenu ("Couleur des formes d'onde", waves);
        }

        // Sortie : vers le Master ou un groupe
        if (auto at = dynamic_cast<te::AudioTrack*> (&track))
        {
            juce::ReferenceCountedObjectPtr<te::AudioTrack> a (at);
            auto current = at->getOutput().getDestinationTrack();
            juce::PopupMenu outputs;

            outputs.addItem (juce::PopupMenu::Item ("Master").setTicked (current == nullptr).setAction ([a, viewState]
            {
                a->edit.getUndoManager().beginNewTransaction ("Sortie de la piste");
                Tracks::setOutput (*a, nullptr);

                if (viewState->showMessage)
                    viewState->showMessage ("« "_fr + a->getName() + " » sort maintenant vers le Master."_fr);
            }));

            for (auto g : Tracks::getPossibleOutputs (*at))
            {
                juce::ReferenceCountedObjectPtr<te::AudioTrack> dest (g);

                outputs.addItem (juce::PopupMenu::Item (g->getName()).setTicked (current == g).setAction ([a, dest, viewState]
                {
                    a->edit.getUndoManager().beginNewTransaction ("Sortie de la piste");

                    if (Tracks::setOutput (*a, dest.get()) && viewState->showMessage)
                        viewState->showMessage ("« "_fr + a->getName() + " » envoie maintenant son son dans « "_fr + dest->getName() + " »."_fr);
                }));
            }

            for (auto g : Tracks::getGroupTracks (edit))
                if (g != at && Tracks::wouldLoopOutput (*at, *g))
                    outputs.addItem (g->getName() + "  (impossible : boucle de son)", false, false, [] {});

            if (Tracks::getGroupTracks (edit).isEmpty())
                outputs.addItem ("(Pas encore de groupe : clic droit sur des pistes, Créer un groupe)"_fr, false, false, [] {});

            m.addSubMenu ("Sortie (vers un groupe)", outputs);

            // Envois vers les pistes d'effet
            if (Tracks::canSend (*at))
            {
                juce::PopupMenu sends;
                auto fxTracks = Tracks::getFxTracks (edit);

                for (auto fx : fxTracks)
                {
                    const int bus = Tracks::getFxBus (*fx);
                    const float db = Tracks::getSendDb (*at, bus);
                    juce::PopupMenu levels;

                    for (float level : { -100.0f, -24.0f, -18.0f, -12.0f, -6.0f, 0.0f })
                    {
                        const auto label = level <= -99.0f ? juce::String ("Coupé"_fr) : juce::String (juce::roundToInt (level)) + " dB";

                        levels.addItem (juce::PopupMenu::Item (label).setTicked (std::abs (db - level) < 0.5f)
                                          .setAction ([a, bus, level, name = fx->getName(), viewState]
                        {
                            a->edit.getUndoManager().beginNewTransaction ("Envoi vers un effet");

                            // Coupé : éteint, le niveau est gardé pour quand on le rallume
                            const bool ok = level <= -99.0f ? Tracks::setSendOn (*a, bus, false) : Tracks::setSendDb (*a, bus, level);

                            if (! ok)
                            {
                                if (auto fxTrack = Tracks::getFxTracks (a->edit)[0]; fxTrack != nullptr && viewState->showMessage)
                                    for (auto f : Tracks::getFxTracks (a->edit))
                                        if (Tracks::getFxBus (*f) == bus)
                                            viewState->showMessage (Tracks::describeLoop (*a, *f));

                                return;
                            }

                            if (viewState->showMessage)
                                viewState->showMessage (level <= -99.0f ? "Envoi de « "_fr + a->getName() + " » vers « "_fr + name + " » coupé."_fr
                                                                        : "« "_fr + a->getName() + " » envoie vers « "_fr + name + " » à "_fr
                                                                            + juce::String (juce::roundToInt (level)) + " dB.");
                        }));
                    }

                    sends.addSubMenu (fx->getName() + (db > -99.0f ? "  (" + juce::String (juce::roundToInt (db)) + " dB)" : juce::String ("  (coupé)"_fr)),
                                      levels);
                }

                if (fxTracks.isEmpty())
                    sends.addItem ("(Pas encore de piste d'effet : Ajouter une piste, Effet)", false, false, [] {});

                m.addSubMenu ("Envois vers les effets", sends);
            }
        }

        m.addSeparator();
        m.addItem (isFolder ? "Dupliquer le dossier (avec son contenu)" : "Dupliquer la piste", [] { runCommand (CommandIDs::duplicateTrack); });
        m.addItem (juce::PopupMenu::Item ("Monter").setEnabled (Tracks::canMoveUp (track)).setAction ([] { runCommand (CommandIDs::moveTrackUp); }));
        m.addItem (juce::PopupMenu::Item ("Descendre").setEnabled (Tracks::canMoveDown (track)).setAction ([] { runCommand (CommandIDs::moveTrackDown); }));

        // Dossiers : ranger dedans, ou sortir du dossier
        {
            juce::PopupMenu folders;

            for (auto f : Tracks::getFolders (edit))
            {
                if (f == track.getParentFolderTrack() || ! Tracks::canGoInto (track, *f))
                    continue;

                juce::ReferenceCountedObjectPtr<te::FolderTrack> folder (f);

                folders.addItem (f->getName(), [t, folder, viewState]
                {
                    t->edit.getUndoManager().beginNewTransaction ("Ranger dans le dossier");

                    if (Tracks::moveTrack (*t, folder.get(), nullptr) && viewState->showMessage)
                        viewState->showMessage ("« "_fr + t->getName() + " » rangée dans le dossier « "_fr + folder->getName() + " »."_fr);
                });
            }

            if (folders.getNumItems() > 0)
                m.addSubMenu ("Ranger dans le dossier", folders);

            if (auto parent = track.getParentFolderTrack())
            {
                m.addItem ("Sortir du dossier « "_fr + parent->getName() + " »"_fr, [t, viewState]
                {
                    auto parentFolder = t->getParentFolderTrack();

                    if (parentFolder == nullptr)
                        return;

                    // Juste sous le dossier
                    auto siblings = Tracks::getChildren (t->edit, parentFolder->getParentFolderTrack());
                    const int i = siblings.indexOf (parentFolder);
                    auto before = i >= 0 && i + 1 < siblings.size() ? siblings[i + 1] : nullptr;

                    t->edit.getUndoManager().beginNewTransaction ("Sortir du dossier");

                    if (Tracks::moveTrack (*t, parentFolder->getParentFolderTrack(), before) && viewState->showMessage)
                        viewState->showMessage ("« "_fr + t->getName() + " » sortie du dossier « "_fr + parentFolder->getName() + " »."_fr);
                });
            }
        }

        // Groupes, groupes d'effets, pistes inutilisées (pour les pistes sélectionnées)
        RoutingActions::addMenuItems (m, vs, true);

        m.addSeparator();
        m.addItem (isFolder ? "Ajouter une piste dans le dossier..." : "Ajouter une piste...", [] { runCommand (CommandIDs::addTrack); });
        m.addItem (isFolder ? "Supprimer le dossier (et ce qu'il contient)" : "Supprimer la piste", [] { runCommand (CommandIDs::deleteTrack); });
    }

    /** Le menu de création de pistes (clic droit dans la zone vide des pistes, sous la dernière piste ou sous les en-têtes) :
        une piste de chaque type d'un seul clic, ou la fenêtre « Ajouter une piste » pour tout régler. */
    juce::PopupMenu getCreateTracksMenu (EditViewState& viewState, juce::Component& target)
    {
        auto* vs = &viewState;
        juce::Component::SafePointer<juce::Component> alive (&target);
        juce::PopupMenu m;
        m.addSectionHeader ("Créer des pistes"_fr);

        for (auto type : { Tracks::NewType::audioMono, Tracks::NewType::audioStereo, Tracks::NewType::group,
                           Tracks::NewType::fx, Tracks::NewType::folder })
        {
            m.addItem ("Ajouter : " + Tracks::getTypeName (type), [alive, vs, type]
            {
                if (alive == nullptr)
                    return;

                Tracks::NewTracks o;
                o.type = type;
                // À la fin de la liste : c'est là qu'on a cliqué
                auto created = Tracks::addTracks (vs->edit, o, nullptr);

                if (created.isEmpty())
                {
                    if (vs->showMessage)
                        vs->showMessage ("Aucune piste ajoutée (32 pistes d'effet au plus : il n'y a plus de bus d'effet libre)."_fr);

                    return;
                }

                vs->setSelectedTrack (created.getFirst());

                if (vs->showMessage)
                    vs->showMessage ("Piste « "_fr + created.getFirst()->getName() + " » ajoutée ("_fr + Tracks::getTypeName (type)
                                       + "). " + undoKeys() + " pour annuler.");
            });
        }

        m.addSeparator();
        m.addItem ("Ajouter une piste... (nombre, nom, entrée, sortie) ("_fr + cmdKey ("T") + ")", [] { runCommand (CommandIDs::addTrack); });

        // Un groupe vide, un groupe d'effets, les pistes inutilisées
        RoutingActions::addMenuItems (m, viewState, false);
        return m;
    }

    void showCreateTracksMenu (EditViewState& viewState, juce::Component& target)
    {
        getCreateTracksMenu (viewState, target).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target).withMousePosition());
    }

    /** Un petit œil (bouton « masquer le couloir »). */
    void drawEye (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
    {
        const auto c = r.getCentre();
        const float w = r.getWidth() * 0.8f, h = r.getHeight() * 0.62f;
        juce::Path p;
        p.startNewSubPath (c.x - w * 0.5f, c.y);
        p.quadraticTo (c.x, c.y - h, c.x + w * 0.5f, c.y);
        p.quadraticTo (c.x, c.y + h, c.x - w * 0.5f, c.y);
        p.closeSubPath();
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (1.2f));
        g.fillEllipse (c.x - 2.2f, c.y - 2.2f, 4.4f, 4.4f);
    }

    /** Le menu d'un couloir de prises (clic droit sur son nom, ou sur une prise dans le couloir).
        `passage` : le morceau visé (le passage choisi en glissant, ou le morceau sous la souris).
        `take` : la prise cliquée (-1 : tout le couloir, quand on clique sur le nom du couloir). */
    void showLaneMenu (EditViewState& viewState, te::AudioTrack& track, int lane, std::optional<te::TimeRange> passage,
                       int take, juce::Component& target)
    {
        juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
        juce::Component::SafePointer<juce::Component> alive (&target);
        auto* vs = &viewState;

        // Chaque action passe par ici : le composant existe encore, la piste aussi
        auto act = [alive, vs, t] (const juce::String& undoName, std::function<juce::String()> f)
        {
            return [alive, vs, t, undoName, f]
            {
                if (alive == nullptr || te::findAudioTrackForID (t->edit, t->itemID) == nullptr)
                    return;

                if (undoName.isNotEmpty())
                    t->edit.getUndoManager().beginNewTransaction (undoName);

                const auto message = f();

                if (message.isNotEmpty() && vs->showMessage)
                    vs->showMessage (message);

                vs->notify();
            };
        };

        // Une seule prise dans le couloir : on parle de « la prise », sinon du « couloir »
        const auto takesOnLane = Lanes::getTakesOnLane (track, lane);
        const bool singleTake = takesOnLane.size() <= 1;

        if (singleTake && take < 0 && ! takesOnLane.isEmpty())
            take = takesOnLane.getFirst();

        const auto laneName = Lanes::getLaneName (track, lane);
        const auto takeName = take > 0 ? "Prise " + juce::String (take) : laneName;
        const bool soloed = Lanes::getSoloLane (track) == lane;
        const int numLanes = Lanes::getNumLanes (track);
        const auto passageText = [t] (te::TimeRange r)
        {
            return EditHelpers::formatBarsBeats (t->edit, r.getStart()) + " à "_fr + EditHelpers::formatBarsBeats (t->edit, r.getEnd());
        };

        juce::PopupMenu m;
        m.addSectionHeader (track.getName() + " - " + (take >= 0 ? takeName : laneName));

        const auto listenText = singleTake ? "Écouter cette prise seule (S)"_fr : "Écouter ce couloir seul (S)"_fr;
        m.addItem (soloed ? "Revenir au montage (arrêter d'écouter seul)"_fr : listenText,
                   act ({}, [t, lane, soloed, laneName]
                   {
                       Lanes::setSoloLane (*t, soloed ? -1 : lane);
                       return soloed ? "Tu écoutes de nouveau ton montage."_fr
                                     : "Tu écoutes « "_fr + laneName + " » seule. Ton montage n'a pas changé : reclique sur S pour y revenir."_fr;
                   }));

        if (passage)
            m.addItem ("Garder ce passage ("_fr + passageText (*passage) + ")",
                       act ("Garder un passage", [t, lane, p = *passage, takeName, passageText]
                       {
                           return Lanes::activateRange (*t, lane, p) ? takeName + " gardée de "_fr + passageText (p)
                                                                       : juce::String ("Pas de son dans ce couloir à cet endroit."_fr);
                       }));

        if (take >= 0)
            m.addItem ("Garder toute la "_fr + takeName,
                       act ("Garder la prise", [t, lane, take, takeName]
                       {
                           Lanes::activateWholeTake (*t, lane, take);
                           return takeName + " gardée en entier."_fr;
                       }));
        else
            m.addItem ("Garder tout le couloir (" + laneName + ")",
                       act ("Garder le couloir", [t, lane, laneName]
                       {
                           Lanes::activateWholeLane (*t, lane);
                           return laneName + " gardé en entier."_fr;
                       }));

        m.addSeparator();

        auto sendItem = [&] (const juce::String& text, bool move, std::optional<te::TimeRange> p)
        {
            m.addItem (text, act (move ? "Déplacer vers une nouvelle piste"_fr : "Copier vers une nouvelle piste", [t, lane, p, move, take, vs]
            {
                auto nt = Lanes::sendToNewTrack (*t, lane, p, move, take);

                if (nt == nullptr)
                    return juce::String ("Rien à copier à cet endroit."_fr);

                vs->setSelectedTrack (nt);
                return "« "_fr + nt->getName() + (move ? " » est sur une nouvelle piste (elle a quitté les couloirs)."_fr
                                                       : " » est copiée sur une nouvelle piste (l'original reste dans son couloir)."_fr);
            }));
        };

        const auto whole = take >= 0 ? "toute la "_fr + takeName : "tout le couloir"_fr;

        // Comme glisser la prise sous les pistes : elle descend seule sur une nouvelle piste indépendante
        if (take >= 0)
            if (auto* canvas = dynamic_cast<ArrangeCanvas*> (&target))
                if (auto* clipOfTake = [&] { for (auto c : Lanes::getClipsOnLane (track, lane))
                                                 if (Lanes::getTakeNumber (*c) == take && ! Lanes::isCrossfadeClip (*c)) return c;
                                             return (te::Clip*) nullptr; }())
                {
                    te::Clip::Ptr keep (clipOfTake);
                    juce::Component::SafePointer<ArrangeCanvas> sc (canvas);
                    m.addItem ("Descendre la "_fr + takeName + " sur une nouvelle piste (ou la glisser sous les pistes)", [sc, keep]
                    {
                        if (sc != nullptr && keep->getParent() != nullptr)
                            sc->sendTakeToNewTrack (*keep);
                    });
                }

        if (passage)
        {
            sendItem ("Copier ce passage vers une nouvelle piste", false, passage);
            sendItem ("Déplacer ce passage vers une nouvelle piste"_fr, true, passage);
        }

        sendItem ("Copier " + whole + " vers une nouvelle piste", false, {});
        sendItem ("Déplacer "_fr + whole + " vers une nouvelle piste", true, {});

        m.addSeparator();
        m.addItem ("Monter le couloir", lane > 0, false, act ("Monter le couloir", [t, lane] { Lanes::moveLane (*t, lane, -1); return juce::String(); }));
        m.addItem ("Descendre le couloir", lane < numLanes - 1, false, act ("Descendre le couloir", [t, lane] { Lanes::moveLane (*t, lane, 1); return juce::String(); }));
        m.addItem ("Masquer ce couloir",
                   act ("Masquer le couloir", [t, lane, laneName]
                   {
                       Lanes::setLaneHidden (*t, lane, true);
                       return "« "_fr + laneName + " » masqué (rien n'est effacé). Pour le revoir : clic droit sur la piste, « Afficher les prises masquées »."_fr;
                   }));

        m.addSeparator();

        if (take >= 0)
            m.addItem ("Supprimer la "_fr + takeName,
                       act ("Supprimer la prise", [t, lane, take, takeName]
                       {
                           Lanes::deleteTake (*t, lane, take);
                           return takeName + " supprimée. Pour la récupérer : "_fr + undoKeys() + ".";
                       }));

        if (! singleTake)
            m.addItem ("Supprimer tout le couloir (" + laneName + ")",
                       act ("Supprimer le couloir", [t, lane, laneName]
                       {
                           Lanes::deleteLane (*t, lane);
                           return laneName + " supprimé. Pour le récupérer : "_fr + undoKeys() + ".";
                       }));

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target).withMousePosition());
    }
}

//==============================================================================
// Règle du temps
//==============================================================================
TimeRuler::TimeRuler (EditViewState& vs) : viewState (vs)
{
    viewState.addListener (this);
    viewState.edit.getMarkerManager().addChangeListener (this);
    startTimerHz (30);
}

TimeRuler::~TimeRuler()
{
    viewState.edit.getMarkerManager().removeChangeListener (this);
    viewState.removeListener (this);
}

void TimeRuler::changeListenerCallback (juce::ChangeBroadcaster*)
{
    repaint();

    if (auto* p = getParentComponent())
        p->repaint();   // les traits des repères dans les pistes
}

//==============================================================================
// Les repères (V6, étape 5)
juce::Rectangle<float> TimeRuler::getMarkerLabelBounds (te::MarkerClip& m, juce::Graphics*) const
{
    const float x = viewState.timeToX (Markers::getTime (m));
    const auto text = juce::String (Markers::getNumber (m)) + "  " + Markers::getName (m);
    const float w = juce::jlimit (22.0f, 140.0f, (float) juce::GlyphArrangement::getStringWidthInt (Theme::font (10.5f, true), text) + 12.0f);
    return { x, (float) getHeight() - 14.0f, w, 13.0f };
}

te::MarkerClip* TimeRuler::markerAt (juce::Point<float> p) const
{
    auto markers = Markers::getAll (viewState.edit);

    // Le plus à droite d'abord (son étiquette est dessinée par-dessus)
    for (int i = markers.size(); --i >= 0;)
    {
        auto* m = markers[i];
        const float x = viewState.timeToX (Markers::getTime (*m));

        if (getMarkerLabelBounds (*m).expanded (1.0f, 2.0f).contains (p) || std::abs (p.x - x) <= 3.0f)
            return m;
    }

    return nullptr;
}

//==============================================================================
namespace
{
    const juce::Identifier rulerFormatId ("docartRulerFormat");
    constexpr int timecodeFps = 25;
}

TimeRuler::Format TimeRuler::getFormat (const te::Edit& edit)
{
    const int v = (int) edit.state.getProperty (rulerFormatId, 0);
    return v >= 0 && v <= 3 ? (Format) v : Format::bars;
}

void TimeRuler::setFormat (te::Edit& edit, Format f)
{
    if (getFormat (edit) == f)
        return;

    edit.state.setProperty (rulerFormatId, (int) f, nullptr);
    edit.markAsChanged();
}

juce::String TimeRuler::getFormatName (Format f)
{
    switch (f)
    {
        case Format::seconds:   return "Secondes (minutes:secondes)";
        case Format::samples:   return "Échantillons"_fr;
        case Format::timecode:  return "Timecode (heures:minutes:secondes:images, 25 i/s)";
        case Format::bars:      break;
    }

    return "Mesures et temps";
}

juce::String TimeRuler::formatTime (te::Edit& edit, te::TimePosition t, Format f)
{
    const double s = juce::jmax (0.0, t.inSeconds());

    switch (f)
    {
        case Format::seconds:
        {
            const int m = (int) std::floor (s / 60.0 + 1.0e-9);
            const double rest = juce::jmax (0.0, s - m * 60.0);
            auto text = juce::String (rest, 1).replaceCharacter ('.', ',');
            return juce::String (m) + ":" + (rest < 9.95 ? "0" : "") + text;
        }

        case Format::samples:
        {
            auto rate = edit.engine.getDeviceManager().getSampleRate();
            if (rate <= 0.0) rate = 44100.0;
            auto digits = juce::String ((juce::int64) std::llround (s * rate));
            juce::String out;

            for (int i = 0; i < digits.length(); ++i)
            {
                if (i > 0 && (digits.length() - i) % 3 == 0)
                    out << " ";
                out << digits[i];
            }

            return out;
        }

        case Format::timecode:
        {
            const auto frames = (juce::int64) std::floor (s * timecodeFps + 1.0e-6);
            const auto secs = frames / timecodeFps;
            return juce::String::formatted ("%02d:%02d:%02d:%02d", (int) (secs / 3600), (int) ((secs / 60) % 60),
                                            (int) (secs % 60), (int) (frames % timecodeFps));
        }

        case Format::bars:
            break;
    }

    return EditHelpers::formatBarsBeats (edit, t).upToFirstOccurrenceOf (" . ", false, false);
}

juce::PopupMenu TimeRuler::createFormatMenu (te::Edit& edit, std::function<void()> changed)
{
    juce::PopupMenu m;
    te::Edit* e = &edit;

    for (auto f : { Format::bars, Format::seconds, Format::samples, Format::timecode })
        m.addItem (getFormatName (f), true, getFormat (edit) == f, [e, f, changed]
        {
            setFormat (*e, f);
            if (changed) changed();
        });

    return m;
}

void TimeRuler::showMarkerMenu (te::MarkerClip* marker, te::TimePosition at)
{
    auto& edit = viewState.edit;
    auto* vs = &viewState;
    juce::PopupMenu m;

    if (marker != nullptr)
    {
        const auto id = marker->itemID;
        const auto name = Markers::getName (*marker);
        auto find = [vs, id] () -> te::MarkerClip* { for (auto c : Markers::getAll (vs->edit)) if (c->itemID == id) return c; return nullptr; };

        m.addSectionHeader ("Repère "_fr + juce::String (Markers::getNumber (*marker)) + " : " + name);
        m.addItem ("Aller à ce repère"_fr, [vs, find] { if (auto c = find()) vs->edit.getTransport().setPosition (Markers::getTime (*c)); });
        m.addItem ("Renommer...", [vs, find, name]
        {
            askForText ("Renommer le repère"_fr, "Nom du repère :"_fr, name, "Renommer", [vs, find] (juce::String text)
            {
                if (auto c = find())
                {
                    vs->edit.getUndoManager().beginNewTransaction ("Renommer le repère"_fr);
                    Markers::rename (*c, text);
                }
            });
        });
        m.addItem ("Supprimer le repère"_fr, [vs, find]
        {
            if (auto c = find())
            {
                vs->edit.getUndoManager().beginNewTransaction ("Supprimer le repère"_fr);
                Markers::remove (*c);
            }
        });
        m.addSeparator();
    }

    const auto t = viewState.snap (at);
    m.addItem ("Poser un repère ici ("_fr + EditHelpers::formatBarsBeats (edit, t).upToLastOccurrenceOf (" . ", false, false) + ")", [vs, t]
    {
        vs->edit.getUndoManager().beginNewTransaction ("Poser un repère"_fr);

        if (auto c = Markers::add (vs->edit, t); c != nullptr && vs->showMessage)
            vs->showMessage ("« "_fr + Markers::getName (*c) + " » posé. Double-clic dessus dans la règle pour le renommer ; Maj+N / Maj+B pour aller d'un repère à l'autre."_fr);
    });

    if (! Markers::getAll (edit).isEmpty())
    {
        juce::PopupMenu go;

        for (auto c : Markers::getAll (edit))
        {
            const auto time = Markers::getTime (*c);
            go.addItem (juce::String (Markers::getNumber (*c)) + "  " + Markers::getName (*c), [vs, time] { vs->edit.getTransport().setPosition (time); });
        }

        m.addSubMenu ("Aller au repère", go);
    }

    m.addSeparator();
    juce::Component::SafePointer<TimeRuler> self (this);
    m.addSubMenu ("Règle : afficher en ("_fr + getFormatName (getFormat (edit)).upToFirstOccurrenceOf (" (", false, false) + ")",
                  createFormatMenu (edit, [self] { if (self != nullptr) self->repaint(); }));

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void TimeRuler::mouseMove (const juce::MouseEvent& e)
{
    const bool onMarker = markerAt (e.position) != nullptr;
    const auto grab = onMarker ? LoopGrab::none : loopGrabAt (e.position);
    juce::String tip;

    if (onMarker)
        tip = "Clic : aller au repère. Glisser : le déplacer. Double-clic : le renommer. Clic droit : menu."_fr;
    else if (grab == LoopGrab::whole)
        tip = "Double-clic : allumer / éteindre la boucle. Glisser : déplacer toute la boucle (calée sur les mesures ; Cmd : sur la grille). Clic : placer la tête de lecture."_fr;
    else if (grab != LoopGrab::none)
        tip = "Glisser : allonger ou raccourcir la boucle (calée sur les mesures ; Cmd : sur la grille). Double-clic : allumer / éteindre la boucle."_fr;
    else
        tip = "Clic : placer la tête de lecture. Glisser : dessiner une boucle (elle s'allume toute seule). Clic droit : poser un repère (ou touche M)."_fr;

    if (tip != getTooltip())
        setTooltip (tip);

    setMouseCursor (onMarker ? juce::MouseCursor::DraggingHandCursor
                  : grab == LoopGrab::whole ? juce::MouseCursor::DraggingHandCursor
                  : grab != LoopGrab::none ? juce::MouseCursor::LeftRightResizeCursor
                  : juce::MouseCursor::NormalCursor);
}

TimeRuler::LoopGrab TimeRuler::loopGrabAt (juce::Point<float> p) const
{
    auto loop = viewState.edit.getTransport().getLoopRange();

    if (loop.getLength() < te::TimeDuration::fromSeconds (0.01))
        return LoopGrab::none;

    const float x1 = viewState.timeToX (loop.getStart());
    const float x2 = viewState.timeToX (loop.getEnd());
    const float edge = juce::jmin (6.0f, (x2 - x1) / 4.0f);

    if (std::abs (p.x - x1) <= edge)  return LoopGrab::start;
    if (std::abs (p.x - x2) <= edge)  return LoopGrab::end;
    if (p.x > x1 && p.x < x2)         return LoopGrab::whole;

    return LoopGrab::none;
}

void TimeRuler::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto* m = markerAt (e.position))
    {
        draggedMarker = {};
        auto* vs = &viewState;
        const auto id = m->itemID;

        askForText ("Renommer le repère"_fr, "Nom du repère :"_fr, Markers::getName (*m), "Renommer", [vs, id] (juce::String text)
        {
            for (auto c : Markers::getAll (vs->edit))
            {
                if (c->itemID == id)
                {
                    vs->edit.getUndoManager().beginNewTransaction ("Renommer le repère"_fr);
                    Markers::rename (*c, text);
                }
            }
        });

        return;
    }

    // Double-clic sur la zone de boucle : on l'allume ou on l'éteint, sans déplacer la tête de lecture
    if (loopGrabAt (e.position) != LoopGrab::none)
    {
        auto& transport = viewState.edit.getTransport();
        transport.setPosition (positionBeforeLoopClick);
        transport.looping = ! transport.looping.get();
        loopGrab = LoopGrab::none;
        loopMoved = false;

        if (viewState.showMessage)
            viewState.showMessage (transport.looping.get() ? "Boucle allumée (double-clic sur la boucle pour l'éteindre)."_fr
                                                           : "Boucle éteinte (double-clic sur la boucle pour la rallumer)."_fr);

        repaint();
    }
}

void TimeRuler::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface2);
    g.setColour (Theme::border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    auto lines = getGridLines (viewState, getWidth());

    // Espace entre deux numéros de mesure : on en saute si c'est trop serré
    float barWidth = 1000.0f;

    for (size_t i = 1; i < lines.size(); ++i)
        if (lines[i].isBar)
            for (size_t j = i + 1; j < lines.size(); ++j)
                if (lines[j].isBar) { barWidth = lines[j].x - lines[i].x; break; }

    const auto format = getFormat (viewState.edit);
    const float minSpacing = format == Format::bars ? 38.0f : format == Format::seconds ? 52.0f : 92.0f;
    int labelEvery = 1;

    while (barWidth * (float) labelEvery < minSpacing && labelEvery < 256)
        labelEvery *= 2;

    g.setFont (Theme::font (11.5f, true));

    for (auto& l : lines)
    {
        if (l.isBar)
        {
            const bool labelled = ((l.barNumber - 1) % labelEvery) == 0;
            g.setColour (labelled ? Theme::textDim : Theme::textFaint.withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float> (l.x, labelled ? 6.0f : 16.0f, 1.0f, (float) getHeight()));

            if (labelled)
            {
                g.setColour (Theme::text.withAlpha (0.85f));
                const auto label = format == Format::bars ? juce::String (l.barNumber)
                                                          : formatTime (viewState.edit, te::TimePosition::fromSeconds (viewState.xToTime (l.x)), format);
                g.drawText (label, juce::Rectangle<float> (l.x + 4.0f, 3.0f, minSpacing * (float) labelEvery - 6.0f, 14.0f),
                            juce::Justification::centredLeft, false);
            }
        }
        else
        {
            g.setColour (Theme::textFaint.withAlpha (0.35f));
            g.fillRect (juce::Rectangle<float> (l.x, (float) getHeight() - 7.0f, 1.0f, 6.0f));
        }
    }

    // Zone de boucle
    {
        auto& transport = viewState.edit.getTransport();
        auto loop = transport.getLoopRange();

        if (loop.getLength() > te::TimeDuration::fromSeconds (0.01))
        {
            const float x1 = viewState.timeToX (loop.getStart());
            const float x2 = viewState.timeToX (loop.getEnd());
            const bool on = transport.looping.get();
            g.setColour ((on ? Theme::gold : Theme::textFaint).withAlpha (on ? 0.22f : 0.12f));
            g.fillRect (juce::Rectangle<float> (x1, 0.0f, x2 - x1, (float) getHeight() - 1.0f));
            g.setColour (on ? Theme::gold : Theme::textFaint.withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float> (x1, 0.0f, x2 - x1, 4.0f));
        }
    }

    // Les repères : un trait et une étiquette (numéro, nom)
    for (auto m : Markers::getAll (viewState.edit))
    {
        auto label = getMarkerLabelBounds (*m);

        if (label.getRight() < 0.0f || label.getX() > (float) getWidth())
            continue;

        const auto c = Markers::getColour();
        const bool dragged = m->itemID == draggedMarker;
        g.setColour (c.withAlpha (0.9f));
        g.fillRect (juce::Rectangle<float> (label.getX(), 0.0f, 1.5f, (float) getHeight()));
        g.setColour (dragged ? c : c.withAlpha (0.82f));
        g.fillRoundedRectangle (label, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.setFont (Theme::font (10.5f, true));
        g.drawText (juce::String (Markers::getNumber (*m)) + "  " + Markers::getName (*m), label.toNearestInt().reduced (5, 0),
                    juce::Justification::centredLeft, true);
    }

    // Tête de lecture
    const float x = viewState.timeToX (viewState.edit.getTransport().getPosition());

    if (x >= -8.0f && x <= (float) getWidth() + 8.0f)
    {
        juce::Path tri;
        tri.addTriangle (x - 6.0f, (float) getHeight() - 11.0f, x + 6.0f, (float) getHeight() - 11.0f, x, (float) getHeight() - 1.0f);
        g.setColour (Theme::gold);
        g.fillPath (tri);
    }
}

void TimeRuler::movePlayhead (float x)
{
    auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (x)));
    viewState.edit.getTransport().setPosition (t);
}

void TimeRuler::mouseDown (const juce::MouseEvent& e)
{
    draggingLoop = false;
    draggedMarker = {};
    markerMoved = false;
    loopGrab = LoopGrab::none;
    loopMoved = false;
    auto* marker = markerAt (e.position);

    if (e.mods.isPopupMenu())
    {
        showMarkerMenu (marker, te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x))));
        return;
    }

    // Sur un repère : on y va (au lâcher), ou on le glisse
    if (marker != nullptr)
    {
        draggedMarker = marker->itemID;
        markerGrabOffset = e.position.x - viewState.timeToX (Markers::getTime (*marker));
        return;
    }

    // Sur la zone de boucle : on la déplace (par son centre) ou on tire un de ses bords.
    // Un simple clic au centre place quand même la tête de lecture (au lâcher).
    loopGrab = loopGrabAt (e.position);

    if (loopGrab != LoopGrab::none)
    {
        loopAtGrab = viewState.edit.getTransport().getLoopRange();

        if (e.getNumberOfClicks() < 2)
            positionBeforeLoopClick = viewState.edit.getTransport().getPosition();

        return;
    }

    movePlayhead ((float) e.x);
}

void TimeRuler::mouseDrag (const juce::MouseEvent& e)
{
    if (draggedMarker.isValid())
    {
        if (! markerMoved && std::abs (e.getDistanceFromDragStartX()) < 4)
            return;

        for (auto c : Markers::getAll (viewState.edit))
        {
            if (c->itemID != draggedMarker)
                continue;

            if (! markerMoved)
                viewState.edit.getUndoManager().beginNewTransaction ("Déplacer le repère"_fr);

            markerMoved = true;
            auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (e.position.x - markerGrabOffset)));
            Markers::move (*c, e.mods.isCommandDown() ? t : viewState.snap (t));
            repaint();
        }

        return;
    }

    // Déplacer ou redimensionner la boucle existante : calée sur les mesures (Cmd : sur la grille, plus fin)
    if (loopGrab != LoopGrab::none)
    {
        if (! loopMoved && std::abs (e.getDistanceFromDragStartX()) < 4)
            return;

        loopMoved = true;
        auto snapLoop = [this, fine = e.mods.isCommandDown()] (te::TimePosition t)
        {
            return fine || ! viewState.snapEnabled ? viewState.snapToGrid (t) : viewState.snapToBar (t);
        };

        const auto delta = te::TimeDuration::fromSeconds (viewState.xToTime ((float) e.x) - viewState.xToTime ((float) e.getMouseDownX()));
        auto start = loopAtGrab.getStart(), end = loopAtGrab.getEnd();
        const auto minLength = te::TimeDuration::fromSeconds (0.05);

        if (loopGrab == LoopGrab::whole)
        {
            const auto length = loopAtGrab.getLength();
            start = snapLoop (te::TimePosition::fromSeconds (juce::jmax (0.0, (loopAtGrab.getStart() + delta).inSeconds())));
            end = start + length;
        }
        else if (loopGrab == LoopGrab::start)
        {
            start = snapLoop (te::TimePosition::fromSeconds (juce::jmax (0.0, (loopAtGrab.getStart() + delta).inSeconds())));

            if (end - start < minLength)
                start = loopAtGrab.getStart() < end - minLength ? loopAtGrab.getStart() : end - minLength;
        }
        else
        {
            end = snapLoop (loopAtGrab.getEnd() + delta);

            if (end - start < minLength)
                end = loopAtGrab.getEnd() > start + minLength ? loopAtGrab.getEnd() : start + minLength;
        }

        auto& transport = viewState.edit.getTransport();
        transport.setLoopRange ({ start, end });
        transport.looping = true;       // une boucle qu'on déplace est une boucle qu'on veut entendre
        repaint();
        return;
    }

    // Glisser sur la règle : on dessine la zone de boucle (calée sur la grille)
    if (! draggingLoop && std::abs (e.getDistanceFromDragStartX()) < 6)
        return;

    draggingLoop = true;
    auto t1 = viewState.snapToGrid (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.getMouseDownX()))));
    auto t2 = viewState.snapToGrid (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x))));

    if (t2 < t1)
        std::swap (t1, t2);

    // Calée sur la grille, une petite zone peut devenir vide : on garde au moins un pas de grille
    if (t2 - t1 < te::TimeDuration::fromSeconds (0.05))
    {
        auto& ts = viewState.edit.tempoSequence;
        t2 = ts.toTime (te::BeatPosition::fromBeats (ts.toBeats (t1).inBeats() + viewState.getGridBeats()));
    }

    viewState.edit.getTransport().setLoopRange ({ t1, t2 });
    viewState.edit.getTransport().looping = true;       // la boucle dessinée s'allume tout de suite
    repaint();
}

void TimeRuler::mouseUp (const juce::MouseEvent& e)
{
    if (loopGrab != LoopGrab::none)
    {
        const auto grab = loopGrab;
        loopGrab = LoopGrab::none;

        // Un simple clic au centre de la boucle : la tête de lecture y va (pas au 2e clic d'un double-clic)
        if (! loopMoved)
        {
            if (e.getNumberOfClicks() < 2)
                movePlayhead ((float) e.x);

            return;
        }

        loopMoved = false;
        auto& transport = viewState.edit.getTransport();
        transport.looping = true;

        if (viewState.showMessage)
        {
            auto r = transport.getLoopRange();
            viewState.showMessage ((grab == LoopGrab::whole ? "Boucle déplacée : "_fr : "Boucle redimensionnée : "_fr)
                                     + EditHelpers::formatBarsBeats (viewState.edit, r.getStart()) + " à "_fr
                                     + EditHelpers::formatBarsBeats (viewState.edit, r.getEnd())
                                     + ", allumée. Touche L ou bouton Boucle pour l'éteindre."_fr);
        }

        return;
    }

    if (draggedMarker.isValid())
    {
        // Un simple clic sur un repère : la tête de lecture y va
        if (! markerMoved)
            for (auto c : Markers::getAll (viewState.edit))
                if (c->itemID == draggedMarker)
                    viewState.edit.getTransport().setPosition (Markers::getTime (*c));

        draggedMarker = {};
        markerMoved = false;
        return;
    }

    if (! draggingLoop)
        return;

    draggingLoop = false;
    auto& transport = viewState.edit.getTransport();

    if (transport.getLoopRange().getLength() < te::TimeDuration::fromSeconds (0.05))
        return;

    transport.looping = true;

    if (viewState.showMessage)
    {
        auto r = transport.getLoopRange();
        viewState.showMessage ("Boucle allumée, de "_fr + EditHelpers::formatBarsBeats (viewState.edit, r.getStart()) + " à "_fr
                                 + EditHelpers::formatBarsBeats (viewState.edit, r.getEnd())
                                 + " : chaque passage enregistré donne une prise. Touche L pour allumer / éteindre la boucle."_fr);
    }
}

void TimeRuler::timerCallback()
{
    auto& transport = viewState.edit.getTransport();

    if (transport.getLoopRange() != lastLoopRange || transport.looping.get() != lastLooping)
    {
        lastLoopRange = transport.getLoopRange();
        lastLooping = transport.looping.get();
        repaint();

        if (auto* p = getParentComponent())
            p->repaint();
    }

    const float x = viewState.timeToX (viewState.edit.getTransport().getPosition());

    if (std::abs (x - lastPlayheadX) > 0.5f)
    {
        repaint (juce::Rectangle<int> ((int) lastPlayheadX - 8, 0, 16, getHeight()));
        repaint (juce::Rectangle<int> ((int) x - 8, 0, 16, getHeight()));
        lastPlayheadX = x;
    }
}

//==============================================================================
// Glisser un en-tête pour réorganiser les pistes
//==============================================================================
void HeaderBase::dragHeader (const juce::MouseEvent& e)
{
    if (! dragging && e.getDistanceFromDragStart() < 6)
        return;

    dragging = true;

    if (auto* panel = findParentComponentOfClass<TrackHeadersPanel>())
        panel->headerDragged (getItem(), e.getEventRelativeTo (panel).getPosition());
}

bool HeaderBase::finishDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return false;

    dragging = false;

    if (auto* panel = findParentComponentOfClass<TrackHeadersPanel>())
        panel->headerDropped (getItem(), e.getEventRelativeTo (panel).getPosition());

    return true;
}

//==============================================================================
// En-tête de piste
//==============================================================================
TrackHeader::TrackHeader (EditViewState& vs, te::AudioTrack& t)
    : viewState (vs), trackPtr (&t), track (t)
{
    armButton.setTooltip ("Armer la piste pour enregistrer : elle enregistre quand tu appuies sur Enregistrer (R)");
    monitorButton.setTooltip ("Écoute : t'entendre au casque à travers le logiciel. "
                              "Laisse-la éteinte si ta carte son a un bouton « direct monitor »."_fr);
    muteButton.setTooltip ("Muet (couper le son de la piste)");
    soloButton.setTooltip ("Solo (n'écouter que cette piste)"_fr);
    inputButton.setTooltip ("Entrée de la carte son où est branché ton micro"_fr);
    monitorButton.setFlat (true);

    armButton.onClick = [this]
    {
        const bool arm = ! EditHelpers::isArmed (track);

        if (arm && EditHelpers::getWaveInputs (track.edit).isEmpty())
        {
            if (viewState.showMessage)
                viewState.showMessage ("Aucune entrée trouvée : branche ta carte son, puis choisis-la avec la roue dentée."_fr);

            return;
        }

        EditHelpers::setArmed (track, arm);
        viewState.setSelectedTrack (&track);

        if (arm && viewState.showMessage)
            viewState.showMessage ("« "_fr + track.getName() + " » est armée sur "_fr + EditHelpers::getInputName (EditHelpers::getTrackInput (track))
                                     + " : appuie sur Enregistrer (R) pour chanter."_fr);

        updateFromModel();
    };

    monitorButton.onClick = [this]
    {
        const bool on = ! EditHelpers::isMonitoring (track);

        if (on && EditHelpers::getWaveInputs (track.edit).isEmpty())
        {
            if (viewState.showMessage)
                viewState.showMessage ("Aucune entrée trouvée : branche ta carte son, puis choisis-la avec la roue dentée."_fr);

            return;
        }

        EditHelpers::setMonitoring (track, on);

        if (on && viewState.showMessage)
            viewState.showMessage ("Écoute allumée : tu t'entends à travers le logiciel. Mets un casque pour éviter le larsen."_fr);

        updateFromModel();
    };

    muteButton.onClick = [this] { track.setMute (! track.isMuted (false)); updateFromModel(); };
    soloButton.onClick = [this] { track.setSolo (! track.isSolo (false)); updateFromModel(); };
    inputButton.onClick = [this] { showInputMenu(); };

    autoButton.setTooltip ("Automation : afficher les courbes de la piste sous elle (volume, panoramique, réglages des effets). "
                           "Raccourci : A. Un point sous le A : la piste a des courbes cachées."_fr);
    autoButton.onClick = [this] { viewState.setAutomationOpen (track, ! viewState.isAutomationOpen (track)); updateFromModel(); };
    addAndMakeVisible (autoButton);

    lanesButton.setTooltip ("Afficher les prises en couloirs sous la piste : clique sur un morceau pour le garder, "
                            "glisse sur un passage pour garder seulement ce passage, S pour écouter une prise seule."_fr);
    lanesButton.onClick = [this] { viewState.setLanesOpen (track, ! viewState.isLanesOpen (track)); updateFromModel(); };
    addChildComponent (lanesButton);

    addAndMakeVisible (muteButton);
    addAndMakeVisible (soloButton);

    if (canRecord())
    {
        addAndMakeVisible (armButton);
        addAndMakeVisible (monitorButton);
        addAndMakeVisible (inputButton);
    }

    setTooltip (VocalSession::getRoleHint (VocalSession::getRole (track)));
    updateFromModel();
    startTimerHz (8);
}

TrackHeader::~TrackHeader()
{
    stopTimer();
}

bool TrackHeader::canRecord() const
{
    const auto role = VocalSession::getRole (track);
    return VocalSession::isVocal (role) || role == VocalSession::Role::other;
}

void TrackHeader::updateFromModel()
{
    muteButton.setToggleState (track.isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (track.isSolo (false), juce::dontSendNotification);
    autoButton.setToggleState (viewState.isAutomationOpen (track), juce::dontSendNotification);

    // Couloirs d'automation : paramètres, mode, valeurs (redessinés quand ça change)
    if (const auto autoState = getAutoStateText(); autoState != lastAutoState)
    {
        const bool layoutChanged = autoState.upToFirstOccurrenceOf ("#", false, false) != lastAutoState.upToFirstOccurrenceOf ("#", false, false);
        lastAutoState = autoState;

        if (layoutChanged)
            resized();

        repaint();
    }

    if (const bool has = Automation::hasAnyAutomation (track); has != lastHasAutomation)
    {
        lastHasAutomation = has;
        repaint (autoButton.getBounds().expanded (2, 6));
    }

    if (canRecord())
    {
        armButton.setToggleState (EditHelpers::isArmed (track), juce::dontSendNotification);
        monitorButton.setToggleState (EditHelpers::isMonitoring (track), juce::dontSendNotification);
    }

    // Bouton des couloirs de prises
    const int numLanes = Lanes::getNumLanes (track);
    const int shownLanes = viewState.getNumLanesShown (track);
    const bool open = viewState.isLanesOpen (track);
    const auto lanesText = juce::String::fromUTF8 (open ? "\xe2\x96\xbe " : "\xe2\x96\xb8 ") + juce::String (numLanes) + " couloirs"
                             + (Lanes::getSoloLane (track) >= 0 ? " (S)" : "");

    if (numLanes != lastNumLanes || shownLanes != lastShownLanes || lanesButton.getButtonText() != lanesText)
    {
        const bool layoutChanged = (numLanes != lastNumLanes || shownLanes != lastShownLanes) && open;
        lastNumLanes = numLanes;
        lastShownLanes = shownLanes;
        lanesButton.setButtonText (lanesText);
        lanesButton.setVisible (numLanes >= 2);

        if (numLanes < 2 && open)
            viewState.setLanesOpen (track, false);
        else if (layoutChanged)
            viewState.notify();

        resized();
        repaint();
    }

    // Noms des prises, prise écoutée seule, prises gardées : on redessine les couloirs si ça change
    if (const auto laneState = getLaneStateText(); laneState != lastLaneState)
    {
        lastLaneState = laneState;
        repaint();
    }

    const auto name = track.getName();
    const auto output = VocalSession::getOutputName (track);
    auto in = EditHelpers::getTrackInput (track);
    const auto input = in != nullptr ? EditHelpers::getInputName (in) : juce::String ("Choisir l'entrée"_fr);

    if (input != inputButton.text)
    {
        inputButton.text = input;
        inputButton.repaint();
    }

    if (name != lastName || output != lastOutput)
    {
        lastName = name;
        lastOutput = output;
        repaint();
    }
}

void TrackHeader::timerCallback()
{
    updateFromModel();
}

void TrackHeader::updateMeter()
{
    if (! canRecord() || viewState.inputMonitor == nullptr)
        return;

    const bool active = EditHelpers::isArmed (track) || EditHelpers::isMonitoring (track);
    float peak = 0.0f;

    if (active)
        for (auto ch : EditHelpers::getInputDeviceChannels (track))
            peak = juce::jmax (peak, viewState.inputMonitor->getLastPeak (ch));

    if (peak >= 0.98f)
        clipTime = juce::Time::getMillisecondCounter();

    const float newLevel = juce::jmax (peak, meterLevel * 0.78f);

    if (std::abs (newLevel - meterLevel) > 0.001f || (active && peak > 0.0f) || clipTime != 0)
    {
        meterLevel = newLevel < 0.0005f ? 0.0f : newLevel;
        repaint (meterArea.expanded (2));
    }
}

void TrackHeader::InputButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? Theme::surface4 : (over ? Theme::surface3 : Theme::bg));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Theme::border);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);

    auto inner = getLocalBounds().reduced (6, 0);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (11.0f));
    g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe"), inner.removeFromRight (10), juce::Justification::centred, false);
    g.setColour (Theme::text.withAlpha (0.85f));
    g.drawText (text, inner, juce::Justification::centredLeft, true);
}

void TrackHeader::showInputMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Entrée de la carte son pour "_fr + track.getName());

    auto current = EditHelpers::getTrackInput (track);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);

    for (auto in : EditHelpers::getWaveInputs (track.edit))
    {
        const auto name = EditHelpers::getInputName (in);

        m.addItem (name, true, in == current, [t, name]
        {
            for (auto i : EditHelpers::getWaveInputs (t->edit))
                if (EditHelpers::getInputName (i) == name)
                    EditHelpers::setTrackInput (*t, i);
        });
    }

    if (EditHelpers::getWaveInputs (track.edit).isEmpty())
        m.addItem ("Aucune entrée trouvée"_fr, false, false, [] {});

    m.addItem ("Aucune entrée"_fr, true, current == nullptr, [t] { EditHelpers::setTrackInput (*t, nullptr); });
    m.addSeparator();
    m.addItem ("Configurer la carte son...", [] { if (AppCommands::manager != nullptr) AppCommands::manager->invokeDirectly (CommandIDs::studioSetup, true); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inputButton));
}

int TrackHeader::getMainHeight() const
{
    return viewState.getMainHeightFor (track);
}

int TrackHeader::getRow1Y() const
{
    return juce::jlimit (3, 7, (getMainHeight() - 22) / 2);
}

bool TrackHeader::showsSecondRow() const     { return getMainHeight() >= 56; }
bool TrackHeader::showsInputRow() const      { return getMainHeight() >= 74; }

bool TrackHeader::isOnHeightEdge (juce::Point<int> p) const
{
    const int mainH = getMainHeight();
    return p.y >= mainH - 5 && p.y < mainH + 1 && p.y < getHeight();
}

void TrackHeader::addHeightMenu (juce::PopupMenu& m)
{
    using Preset = EditViewState::HeightPreset;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    auto* vs = &viewState;
    auto sp = juce::Component::SafePointer<TrackHeader> (this);
    const auto current = viewState.getCurrentPreset (track);
    const std::pair<Preset, juce::String> presets[] = { { Preset::small, "Petite" }, { Preset::medium, "Moyenne" }, { Preset::large, "Grande" } };

    juce::PopupMenu heights;

    for (auto& p : presets)
        heights.addItem (p.second, true, current == p.first, [sp, t, vs, preset = p.first]
        {
            if (sp != nullptr)
                vs->setTrackHeight (*t, preset);
        });

    heights.addSeparator();
    heights.addItem ("Agrandir d'un cran (Alt + flèche haut)"_fr, [sp, t, vs] { if (sp != nullptr) vs->stepTrackHeight (*t, 1); });
    heights.addItem ("Réduire d'un cran (Alt + flèche bas)"_fr, [sp, t, vs] { if (sp != nullptr) vs->stepTrackHeight (*t, -1); });
    heights.addSeparator();
    heights.addItem ("Toutes les pistes : agrandir d'un cran (" + cmdKey ("Alt + flèche haut"_fr) + ")",
                     [sp, vs] { if (sp != nullptr) for (auto at : te::getAudioTracks (vs->edit)) vs->stepTrackHeight (*at, 1); });
    heights.addItem ("Toutes les pistes : réduire d'un cran ("_fr + cmdKey ("Alt + flèche bas"_fr) + ")",
                     [sp, vs] { if (sp != nullptr) for (auto at : te::getAudioTracks (vs->edit)) vs->stepTrackHeight (*at, -1); });

    for (auto& p : presets)
        heights.addItem ("Toutes les pistes : "_fr + p.second.toLowerCase(), [sp, vs, preset = p.first]
        {
            if (sp == nullptr)
                return;

            for (auto at : te::getAudioTracks (vs->edit))
                vs->setTrackHeight (*at, preset);
        });

    m.addSubMenu ("Hauteur de la piste (glisser son bord bas, ou Alt + flèches)"_fr, heights);
}

void TrackHeader::paint (juce::Graphics& g)
{
    paintAutomationLanes (g);

    // Couloirs de prises (sous la piste) : nom de la prise, S pour l'écouter seule, l'œil pour la masquer
    const int mainH = getMainHeight();
    const int lanes = viewState.getNumLanesShown (track);

    if (lanes > 0)
    {
        g.setColour (Theme::surface1);
        g.fillRect (0, mainH, getWidth(), getHeight() - mainH);

        const auto shown = Lanes::getShownLanes (track);
        const int solo = Lanes::getSoloLane (track);
        const auto colour = EditHelpers::getTrackColour (track);

        for (int k = 0; k < lanes && k < shown.size(); ++k)
        {
            const int lane = shown[k];
            const bool soloed = solo == lane;
            const bool used = Lanes::isLaneUsed (track, lane);
            auto r = getLaneRowBounds (k);

            if (soloed)
            {
                g.setColour (Theme::solo.withAlpha (0.14f));
                g.fillRect (r);
            }

            g.setColour (Theme::border.withAlpha (0.6f));
            g.fillRect (r.removeFromBottom (1));
            g.setColour (colour.withAlpha (used ? 0.9f : 0.3f));
            g.fillRect (r.removeFromLeft (5).reduced (0, 4));

            // S : écouter cette prise seule
            auto soloArea = getLaneSoloBounds (k).toFloat();
            g.setColour (soloed ? Theme::solo : Theme::surface3);
            g.fillRoundedRectangle (soloArea, 4.0f);
            g.setColour (soloed ? juce::Colours::black : Theme::textDim);
            g.setFont (Theme::font (11.5f, true));
            g.drawText ("S", soloArea.toNearestInt(), juce::Justification::centred, false);

            // L'œil : masquer le couloir
            drawEye (g, getLaneHideBounds (k).toFloat(), Theme::textFaint);

            g.setColour (used ? Theme::text : Theme::textDim);
            g.setFont (Theme::font (12.0f, used));
            auto nameArea = r.withTrimmedLeft (11).withRight (getLaneHideBounds (k).getX() - 6);
            g.drawText (Lanes::getLaneName (track, lane) + (soloed ? juce::String (" - seule") : juce::String()),
                        nameArea, juce::Justification::centredLeft, true);
        }

        g.reduceClipRegion (0, 0, getWidth(), mainH);
    }

    const auto role = VocalSession::getRole (track);
    const bool selected = viewState.isTrackSelected (track);
    const bool compact = VocalSession::isReturnOrBus (role);
    const bool armed = canRecord() && armButton.getToggleState();
    const auto colour = EditHelpers::getTrackColour (track);

    g.setColour (selected ? Theme::surface3 : (compact ? Theme::surface1 : Theme::surface2));
    g.fillRect (0, 0, getWidth(), mainH);

    if (armed)
    {
        g.setColour (Theme::record.withAlpha (0.08f));
        g.fillRect (0, 0, getWidth(), mainH);
    }

    g.setColour (Theme::border);
    g.fillRect (0, mainH - 1, getWidth(), 1);

    // Bande de couleur (rouge si la piste est armée)
    g.setColour (armed ? Theme::record : colour);
    g.fillRect (0, 0, compact ? 3 : 5, mainH - 1);

    auto drawBadge = [&] (juce::Rectangle<int> area) -> int
    {
        const auto label = VocalSession::getRoleLabel (role);
        g.setFont (Theme::captionFont());
        const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 12;
        auto badge = area.removeFromLeft (w).withSizeKeepingCentre (w, 16).toFloat();
        g.setColour (colour.withAlpha (0.18f));
        g.fillRoundedRectangle (badge, 4.0f);
        g.setColour (colour.brighter (0.25f));
        g.drawText (label, badge.toNearestInt(), juce::Justification::centred, false);
        return w;
    };

    // Un point sous le A : la piste a des courbes d'automation (même cachées)
    if (lastHasAutomation && ! autoButton.getToggleState() && autoButton.isVisible())
    {
        g.setColour (Theme::automation);
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ (float) autoButton.getBounds().getCentreX(), (float) autoButton.getBottom() + 3.5f }));
    }

    if (compact)
    {
        auto r = getLocalBounds().withHeight (mainH).withTrimmedLeft (12).withTrimmedRight (90);
        g.setColour (Theme::text.withAlpha (0.9f));
        g.setFont (Theme::font (13.0f, true));
        const int nameW = juce::jmin (r.getWidth() - 80, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), track.getName()) + 10);
        g.drawText (track.getName(), r.removeFromLeft (nameW), juce::Justification::centredLeft, true);
        r.removeFromLeft (drawBadge (r) + 6);

        // Où part le son (un groupe peut sortir vers un autre groupe)
        if (r.getWidth() > 30)
        {
            g.setColour (Theme::textFaint);
            g.setFont (Theme::font (11.0f));
            g.drawText (juce::String::fromUTF8 ("\xe2\x86\x92 ") + lastOutput, r, juce::Justification::centredLeft, true);
        }

        return;
    }

    const int buttonsWidth = canRecord() ? 132 : 80;
    auto row1 = juce::Rectangle<int> (14, getRow1Y(), getWidth() - 14 - buttonsWidth - 14, 22);
    g.setColour (Theme::text);
    g.setFont (Theme::font (15.0f, true));
    g.drawText (track.getName(), row1, juce::Justification::centredLeft, true);

    auto row2 = juce::Rectangle<int> (14, 33, getWidth() - 28, 18);

    // Piste basse : seulement le nom et les boutons
    if (showsSecondRow())
    {
        row2.removeFromLeft (drawBadge (row2) + 8);

        // Où part le son, et piste mono ou stéréo
        {
            g.setColour (Theme::textFaint);
            g.setFont (Theme::font (11.5f));
            const auto config = canRecord() ? (EditHelpers::isStereoTrack (track) ? "stéréo  "_fr : juce::String ("mono  "))
                                            : juce::String();
            g.drawText (config + juce::String::fromUTF8 ("\xe2\x86\x92 ") + lastOutput, row2, juce::Justification::centredLeft, true);
        }
    }

    // Vumètre d'entrée (actif quand la piste est armée ou en écoute)
    if (canRecord() && ! meterArea.isEmpty())
    {
        auto m = meterArea.toFloat();
        g.setColour (juce::Colour (0xff0b0c0e));
        g.fillRoundedRectangle (m, 2.0f);

        if (meterLevel > 0.0f)
        {
            const float db = juce::Decibels::gainToDecibels (meterLevel, -60.0f);
            const float proportion = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            auto filled = m.withWidth (m.getWidth() * proportion);
            juce::ColourGradient grad (Theme::meterGreen, m.getX(), 0.0f, Theme::meterRed, m.getRight(), 0.0f, false);
            grad.addColour (0.75, Theme::meterGreen);
            grad.addColour (0.9, Theme::meterYellow);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (filled, 2.0f);
        }

        if (clipTime != 0 && juce::Time::getMillisecondCounter() - clipTime < 2000)
        {
            g.setColour (Theme::meterRed);
            g.fillRoundedRectangle (m.removeFromRight (8.0f), 2.0f);
        }
        else
        {
            clipTime = 0;
        }
    }
}

void TrackHeader::resized()
{
    const bool compact = VocalSession::isReturnOrBus (VocalSession::getRole (track));

    if (compact)
    {
        auto r = getLocalBounds().withHeight (getMainHeight()).removeFromRight (86).withSizeKeepingCentre (72, 20);
        autoButton.setBounds (r.removeFromLeft (20));
        r.removeFromLeft (6);
        muteButton.setBounds (r.removeFromLeft (20));
        r.removeFromLeft (6);
        soloButton.setBounds (r.removeFromLeft (20));
        meterArea = {};
        return;
    }

    auto r = juce::Rectangle<int> (0, getRow1Y(), getWidth() - 12, 22);
    soloButton.setBounds (r.removeFromRight (22));
    r.removeFromRight (4);
    muteButton.setBounds (r.removeFromRight (22));

    if (canRecord())
    {
        r.removeFromRight (4);
        monitorButton.setBounds (r.removeFromRight (22));
        r.removeFromRight (4);
        armButton.setBounds (r.removeFromRight (22));
        r.removeFromRight (4);
        autoButton.setBounds (r.removeFromRight (22));

        // Piste basse : l'entrée et le vumètre (puis le bouton des prises) se cachent, ils reviennent en l'agrandissant
        if (showsInputRow())
        {
            auto row3 = juce::Rectangle<int> (14, getMainHeight() - 22, getWidth() - 26, 16);
            inputButton.setBounds (row3.removeFromLeft (112));
            row3.removeFromLeft (8);
            meterArea = row3.withSizeKeepingCentre (row3.getWidth(), 6);
        }
        else
        {
            inputButton.setBounds ({});
            meterArea = {};
        }

        lanesButton.setBounds (showsSecondRow() ? juce::Rectangle<int> (getWidth() - 12 - 100, 33, 100, 18) : juce::Rectangle<int>());
    }
    else
    {
        r.removeFromRight (4);
        autoButton.setBounds (r.removeFromRight (22));
        meterArea = {};
    }
}

//==============================================================================
juce::Rectangle<int> TrackHeader::getLaneRowBounds (int row) const
{
    return { 0, getMainHeight() + row * viewState.laneHeight, getWidth(), viewState.laneHeight };
}

juce::Rectangle<int> TrackHeader::getLaneSoloBounds (int row) const
{
    auto r = getLaneRowBounds (row);
    return { r.getRight() - 12 - 22, r.getCentreY() - 9, 22, 18 };
}

juce::Rectangle<int> TrackHeader::getLaneHideBounds (int row) const
{
    auto s = getLaneSoloBounds (row);
    return { s.getX() - 8 - 20, s.getY(), 20, s.getHeight() };
}

int TrackHeader::getLaneRowAt (int y) const
{
    const int mainH = getMainHeight();

    if (y < mainH)
        return -1;

    const int row = (y - mainH) / viewState.laneHeight;
    return row < viewState.getNumLanesShown (track) ? row : -1;
}

juce::String TrackHeader::getLaneStateText()
{
    if (viewState.getNumLanesShown (track) == 0)
        return {};

    juce::String text;
    text << Lanes::getSoloLane (track) << "|";

    for (auto lane : Lanes::getShownLanes (track))
        text << lane << (Lanes::isLaneUsed (track, lane) ? "+" : "-") << Lanes::getLaneName (track, lane) << "|";

    return text;
}

//==============================================================================
// Couloirs d'automation (V6, étape 4)
//==============================================================================
namespace
{
    juce::Colour getModeColour (te::AutomationMode m)
    {
        switch (m)
        {
            case te::AutomationMode::touch: return Theme::solo;
            case te::AutomationMode::latch: return Theme::mute;
            case te::AutomationMode::write: return Theme::record;
            case te::AutomationMode::read:
            default:                        return Theme::play;
        }
    }

    juce::String getModeHelp (te::AutomationMode m)
    {
        switch (m)
        {
            case te::AutomationMode::touch: return "Touch : pendant la lecture, la courbe s'écrit tant que tu tiens le fader ou le bouton ; quand tu lâches, la courbe d'avant reprend."_fr;
            case te::AutomationMode::latch: return "Latch : la courbe s'écrit dès que tu touches un réglage, et continue avec la dernière valeur jusqu'à l'arrêt de la lecture."_fr;
            case te::AutomationMode::write: return "Écriture : dès que la lecture démarre, les courbes de la piste sont réécrites avec la valeur du moment, jusqu'à ce que tu lâches le réglage. Ensuite la piste passe en Latch (comme dans les studios pro) pour ne pas tout effacer au passage suivant."_fr;
            case te::AutomationMode::read:
            default:                        return "Lecture : les courbes sont jouées, rien n'est écrit quand tu bouges les réglages."_fr;
        }
    }
}

juce::Rectangle<int> TrackHeader::getAutoLaneBounds (int lane) const
{
    return { 0, viewState.getAutoTopFor (track) + lane * viewState.autoLaneHeight, getWidth(), viewState.autoLaneHeight };
}

int TrackHeader::getAutoLaneAt (int y) const
{
    const int top = viewState.getAutoTopFor (track);

    if (y < top)
        return -1;

    const int lane = (y - top) / viewState.autoLaneHeight;
    return lane < viewState.getNumAutoLanesShown (track) ? lane : -1;
}

juce::Rectangle<int> TrackHeader::getAutoCloseBounds (int lane) const
{
    auto r = getAutoLaneBounds (lane);
    return { r.getRight() - 12 - 20, r.getY() + 6, 20, 20 };
}

juce::Rectangle<int> TrackHeader::getAutoNameBounds (int lane) const
{
    auto r = getAutoLaneBounds (lane);
    return { r.getX() + 12, r.getY() + 6, getAutoCloseBounds (lane).getX() - 6 - (r.getX() + 12), 20 };
}

juce::Rectangle<int> TrackHeader::getAutoAddBounds (int lane) const
{
    auto r = getAutoLaneBounds (lane);
    return { r.getRight() - 12 - 20, r.getY() + 31, 20, 20 };
}

juce::Rectangle<int> TrackHeader::getAutoModeBounds (int lane) const
{
    if (lane != 0)
        return {};

    auto r = getAutoLaneBounds (lane);
    return { r.getX() + 12, r.getY() + 31, 92, 20 };
}

juce::String TrackHeader::getAutoStateText()
{
    // Avant le « # » : ce qui change la mise en page ; après : ce qui change seulement l'affichage
    juce::String text;
    const auto lanes = viewState.getNumAutoLanesShown (track) > 0 ? Automation::getLanes (track) : juce::Array<te::AutomatableParameter*>();

    for (auto* p : lanes)
        text << Automation::keyFor (*p) << "|";

    text << "#" << Automation::getModeName (Automation::getMode (track)) << (Automation::isReading (track.edit) ? "+" : "-");

    for (auto* p : lanes)
        text << "|" << Automation::getDisplayName (*p) << "=" << Automation::formatValue (*p, p->getCurrentValue())
             << (p->getCurve().bypass.get() ? "b" : "") << p->getCurve().getNumPoints();

    return text;
}

void TrackHeader::paintAutomationLanes (juce::Graphics& g)
{
    const int numAuto = viewState.getNumAutoLanesShown (track);

    if (numAuto == 0)
        return;

    const auto lanes = Automation::getLanes (track);
    const auto mode = Automation::getMode (track);
    const bool reading = Automation::isReading (track.edit);

    for (int k = 0; k < numAuto && k < lanes.size(); ++k)
    {
        auto* p = lanes[k];
        auto r = getAutoLaneBounds (k);

        g.setColour (juce::Colour (0xff141518));
        g.fillRect (r);
        g.setColour (Theme::border.withAlpha (0.6f));
        g.fillRect (r.withHeight (1).withY (r.getBottom() - 1));
        g.setColour (Theme::automation.withAlpha (p->hasAutomationPoints() ? 0.9f : 0.35f));
        g.fillRect (r.withWidth (4).reduced (0, 4));

        // Le paramètre (menu)
        auto name = getAutoNameBounds (k).toFloat();
        g.setColour (Theme::surface3);
        g.fillRoundedRectangle (name, 4.0f);
        g.setColour (Theme::text.withAlpha (0.92f));
        g.setFont (Theme::font (12.0f, true));
        auto nameText = name.toNearestInt().reduced (7, 0);
        g.setColour (Theme::textDim);
        g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe"), nameText.removeFromRight (10), juce::Justification::centred, false);
        g.setColour (Theme::text.withAlpha (0.92f));
        g.drawText (Automation::getDisplayName (*p), nameText, juce::Justification::centredLeft, true);

        // × : masquer ce couloir
        auto close = getAutoCloseBounds (k).toFloat();
        g.setColour (Theme::textFaint);
        g.drawLine (close.getX() + 6.0f, close.getY() + 6.0f, close.getRight() - 6.0f, close.getBottom() - 6.0f, 1.4f);
        g.drawLine (close.getRight() - 6.0f, close.getY() + 6.0f, close.getX() + 6.0f, close.getBottom() - 6.0f, 1.4f);

        // + : un autre couloir
        auto add = getAutoAddBounds (k).toFloat();
        g.setColour (Theme::surface3);
        g.fillRoundedRectangle (add, 4.0f);
        g.setColour (Theme::textDim);
        g.fillRect (juce::Rectangle<float> (8.0f, 1.6f).withCentre (add.getCentre()));
        g.fillRect (juce::Rectangle<float> (1.6f, 8.0f).withCentre (add.getCentre()));

        // Le mode de la piste (sur le premier couloir)
        auto valueArea = juce::Rectangle<int> (r.getX() + 12, r.getY() + 31, getAutoAddBounds (k).getX() - 6 - (r.getX() + 12), 20);

        if (k == 0)
        {
            auto m = getAutoModeBounds (0).toFloat();
            const auto c = reading && Automation::isTrackOn (track) ? getModeColour (mode) : Theme::textFaint;
            g.setColour (c.withAlpha (0.16f));
            g.fillRoundedRectangle (m, 4.0f);
            g.setColour (c.withAlpha (0.8f));
            g.drawRoundedRectangle (m.reduced (0.5f), 4.0f, 1.0f);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ m.getX() + 10.0f, m.getCentreY() }));
            g.setColour (Theme::text.withAlpha (0.9f));
            g.setFont (Theme::font (11.5f, true));
            g.drawText (! reading ? juce::String ("Coupée"_fr) : ! Automation::isTrackOn (track) ? "Piste coupée"_fr : Automation::getModeName (mode),
                        m.toNearestInt().withTrimmedLeft (18).withTrimmedRight (4),
                        juce::Justification::centredLeft, true);
            valueArea.setLeft (getAutoModeBounds (0).getRight() + 6);
        }

        // La valeur du moment
        g.setColour (p->getCurve().bypass.get() ? Theme::textFaint : Theme::automation);
        g.setFont (Theme::font (11.5f));
        g.drawText (Automation::formatValue (*p, p->getCurrentValue()) + (p->getCurve().bypass.get() ? juce::String (" (courbe coupée)") : juce::String()),
                    valueArea, juce::Justification::centredRight, true);
    }
}

void TrackHeader::showAutomationParamMenu (int lane, bool addNew)
{
    const auto lanes = Automation::getLanes (track);
    auto* current = (! addNew && juce::isPositiveAndBelow (lane, lanes.size())) ? lanes[lane] : nullptr;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    auto* vs = &viewState;

    juce::PopupMenu m;
    m.addSectionHeader (addNew ? "Ajouter un couloir d'automation" : "Courbe affichée dans ce couloir");

    juce::String group;
    juce::PopupMenu sub;
    std::vector<std::pair<juce::String, juce::PopupMenu>> groups;

    for (auto& [g, p] : Automation::getCandidates (track))
    {
        const bool shownElsewhere = lanes.contains (p) && p != current;
        const auto key = Automation::keyFor (*p);
        auto action = [t, vs, key, lane, addNew]
        {
            if (auto* param = Automation::findByKey (*t, key))
            {
                if (addNew)
                    Automation::addLane (*t, *param);
                else
                    Automation::replaceLane (*t, lane, *param);

                Automation::setShown (*t, true);
                vs->notify();
            }
        };

        const auto label = Automation::getDisplayName (*p).fromFirstOccurrenceOf (" : ", false, false);
        const auto text = (g == "Piste" ? Automation::getDisplayName (*p) : label) + (p->hasAutomationPoints() ? juce::String (" *") : juce::String());

        if (g == "Piste")
        {
            m.addItem (text, ! shownElsewhere, p == current, action);
            continue;
        }

        if (groups.empty() || groups.back().first != g)
            groups.push_back ({ g, {} });

        groups.back().second.addItem (text, ! shownElsewhere, p == current, action);
    }

    if (! groups.empty())
    {
        m.addSeparator();

        for (auto& [g, menu] : groups)
            m.addSubMenu (g, menu);
    }
    else
    {
        m.addItem ("(ajoute un effet sur la piste pour automatiser ses réglages)"_fr, false, false, [] {});
    }

    if (current != nullptr)
    {
        const auto key = Automation::keyFor (*current);
        const bool hasPoints = current->hasAutomationPoints();
        const bool bypassed = current->getCurve().bypass.get();

        m.addSeparator();
        m.addItem (bypassed ? "Rallumer cette courbe (Alt+clic sur le nom)" : "Couper cette courbe, sans l'effacer (Alt+clic sur le nom)",
                   hasPoints, false, [t, key, vs] { AutomationActions::toggleCurve (*vs, *t, key); });
        m.addItem ("Effacer la courbe ("_fr + juce::String (current->getCurve().getNumPoints()) + " points)...", hasPoints, false, [t, key, vs]
        {
            AutomationActions::askClearCurve (*vs, *t, key);
        });
        m.addSubMenu ("Automation de la piste", AutomationActions::createTrackMenu (viewState, track));
        m.addItem ("Masquer ce couloir (la courbe reste jouée)"_fr, [t, vs, lane]
        {
            Automation::removeLane (*t, lane);

            if (Automation::getLanes (*t).isEmpty())
                Automation::setShown (*t, false);

            vs->notify();
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (addNew ? getAutoAddBounds (lane) : getAutoNameBounds (lane))));
}

void TrackHeader::showAutomationModeMenu()
{
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    const auto current = Automation::getMode (track);

    juce::PopupMenu m;
    m.addSectionHeader ("Mode d'automation de « "_fr + track.getName() + " »");

    for (auto mode : Automation::getModes())
    {
        juce::PopupMenu::Item item (Automation::getModeName (mode));
        item.setTicked (mode == current);
        item.setColour (getModeColour (mode));
        item.setAction ([t, mode] { Automation::setMode (*t, mode); });
        m.addItem (item);
    }

    m.addSeparator();
    auto* vs = &viewState;
    m.addItem ("Automation de cette piste allumée"_fr, true, Automation::isTrackOn (track), [t, vs] { AutomationActions::toggleTrack (*vs, *t); });
    m.addItem ("Lire l'automation (tout le projet)", true, Automation::isReading (track.edit), [t]
    {
        Automation::setReading (t->edit, ! Automation::isReading (t->edit));
    });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (getAutoModeBounds (0))));
}

void TrackHeader::mouseMove (const juce::MouseEvent& e)
{
    // L'aide qui s'affiche dépend de l'endroit survolé
    juce::String tip = VocalSession::getRoleHint (VocalSession::getRole (track));
    const bool onEdge = isOnHeightEdge (e.getPosition());
    setMouseCursor (onEdge ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);

    if (onEdge)
    {
        tip = "Glisser vers le haut ou le bas : hauteur de la piste (gardée dans la session). "
              "Clic droit sur la piste : Petite, Moyenne, Grande."_fr;
    }
    else if (const int k = getAutoLaneAt (e.y); k >= 0)
    {
        if (getAutoCloseBounds (k).expanded (3).contains (e.getPosition()))
            tip = "Masquer ce couloir (la courbe reste jouée ; le A de la piste réaffiche les couloirs)."_fr;
        else if (getAutoAddBounds (k).expanded (3).contains (e.getPosition()))
            tip = "Ajouter un couloir : volume, panoramique ou un réglage d'un effet de la piste."_fr;
        else if (k == 0 && getAutoModeBounds (0).expanded (3).contains (e.getPosition()))
            tip = getModeHelp (Automation::getMode (track));
        else
            tip = "Choisir la courbe affichée. Sur la courbe : clic = ajouter un point, glisser = le déplacer, "
                  "double-clic = le supprimer, clic droit = menu. Cmd/Ctrl en glissant : sans la grille."_fr;
    }
    else if (const int row = getLaneRowAt (e.y); row >= 0)
    {
        if (getLaneSoloBounds (row).expanded (3).contains (e.getPosition()))
            tip = "Écouter cette prise seule (ton montage ne change pas). Reclique pour revenir au montage."_fr;
        else if (getLaneHideBounds (row).expanded (3).contains (e.getPosition()))
            tip = "Masquer ce couloir (la prise est gardée, tu peux la réafficher avec un clic droit sur la piste)."_fr;
        else
            tip = "Clic : garder toute cette prise. Clic droit : écouter, copier, déplacer, monter, descendre, supprimer..."_fr;
    }

    if (tip != getTooltip())
        setTooltip (tip);
}

void TrackHeader::mouseDown (const juce::MouseEvent& e)
{
    // Plusieurs pistes : Cmd+clic ajoute ou retire la piste, Maj+clic sélectionne jusqu'à elle
    if (! e.mods.isPopupMenu() && (e.mods.isCommandDown() || e.mods.isShiftDown()) && e.y < getMainHeight())
    {
        if (e.mods.isCommandDown())
            viewState.toggleTrackSelection (track);
        else
            viewState.selectTrackRange (track);

        return;
    }

    // Clic droit sur une piste déjà sélectionnée : la sélection reste (pour grouper les pistes sélectionnées)
    if (! (e.mods.isPopupMenu() && viewState.isTrackSelected (track)))
        viewState.setSelectedTrack (&track);
    else if (viewState.selectedTrackID != track.itemID)
        viewState.makePrimaryInSelection (track);

    // Le bord bas de l'en-tête : changer la hauteur de la piste
    if (! e.mods.isPopupMenu() && isOnHeightEdge (e.getPosition()))
    {
        heightDrag.active = true;
        heightDrag.startHeight = getMainHeight();
        return;
    }

    // Couloirs d'automation : le paramètre, le mode, + et ×
    if (const int k = getAutoLaneAt (e.y); k >= 0)
    {
        if (getAutoCloseBounds (k).expanded (3).contains (e.getPosition()) && ! e.mods.isPopupMenu())
        {
            Automation::removeLane (track, k);

            if (Automation::getLanes (track).isEmpty())
                Automation::setShown (track, false);

            viewState.notify();
            updateFromModel();
        }
        else if (k == 0 && getAutoModeBounds (0).expanded (2).contains (e.getPosition()))
        {
            showAutomationModeMenu();
        }
        else if (getAutoAddBounds (k).expanded (3).contains (e.getPosition()))
        {
            showAutomationParamMenu (k, true);
        }
        else if (e.mods.isAltDown() && ! e.mods.isPopupMenu())
        {
            // Alt+clic sur le nom : couper / rallumer cette courbe (les points restent)
            const auto lanes = Automation::getLanes (track);

            if (juce::isPositiveAndBelow (k, lanes.size()) && lanes[k]->hasAutomationPoints())
                AutomationActions::toggleCurve (viewState, track, Automation::keyFor (*lanes[k]));

            repaint();
        }
        else
        {
            showAutomationParamMenu (k, false);
        }

        return;
    }

    if (! e.mods.isPopupMenu())
        return;

    // Clic droit sur un couloir : le menu de la prise
    if (const int row = getLaneRowAt (e.y); row >= 0)
    {
        const auto shown = Lanes::getShownLanes (track);

        if (row < shown.size())
            showLaneMenu (viewState, track, shown[row], {}, -1, *this);

        return;
    }

    if (e.y >= getMainHeight())
        return;

    auto sp = juce::Component::SafePointer<TrackHeader> (this);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    auto* vs = &viewState;

    juce::PopupMenu m;
    m.addSectionHeader (track.getName());
    m.addItem ("Renommer...", [sp] { if (sp != nullptr) sp->rename(); });

    if (canRecord())
    {
        m.addItem ("Choisir l'entrée..."_fr, [sp] { if (sp != nullptr) sp->showInputMenu(); });

        // Mono ou stéréo : la piste prend la première entrée qui lui convient
        const bool stereo = EditHelpers::isStereoTrack (track);
        m.addItem (stereo ? "Passer la piste en mono"_fr : "Passer la piste en stéréo"_fr, [t, stereo, vs]
        {
            t->edit.getUndoManager().beginNewTransaction (stereo ? "Piste en mono" : "Piste en stéréo"_fr);
            const bool wasArmed = EditHelpers::isArmed (*t);
            EditHelpers::setStereoTrack (*t, ! stereo);

            if (auto in = EditHelpers::getWaveInputsFor (t->edit, ! stereo); ! in.isEmpty())
                EditHelpers::setTrackInput (*t, in.getFirst());
            else
                EditHelpers::setTrackInput (*t, nullptr);

            if (wasArmed)
                EditHelpers::setArmed (*t, true);

            if (vs->showMessage)
                vs->showMessage ("« "_fr + t->getName() + " » est maintenant "_fr + (stereo ? "mono" : "stéréo"_fr) + ", sur l'entrée "_fr
                                   + EditHelpers::getInputName (EditHelpers::getTrackInput (*t)) + ".");
        });
    }

    addHeightMenu (m);
    addTrackMenuItems (m, viewState, track);

    // Les prises de la piste
    if (Lanes::hasLanes (track))
    {
        m.addSeparator();
        m.addItem (viewState.isLanesOpen (track) ? "Cacher les couloirs de prises" : "Afficher les couloirs de prises",
                   [sp, t, vs] { if (sp != nullptr) vs->setLanesOpen (*t, ! vs->isLanesOpen (*t)); });

        if (const int hidden = Lanes::getNumHiddenLanes (track); hidden > 0)
            m.addItem ("Afficher les prises masquées ("_fr + juce::String (hidden) + ")", [sp, t, vs]
            {
                if (sp == nullptr)
                    return;

                t->edit.getUndoManager().beginNewTransaction ("Afficher les prises");
                Lanes::showAllLanes (*t);
                vs->setLanesOpen (*t, true);
            });

        if (Lanes::getSoloLane (track) >= 0)
            m.addItem ("Revenir au montage (arrêter d'écouter une prise seule)"_fr, [sp, t] { if (sp != nullptr) Lanes::setSoloLane (*t, -1); });

        m.addItem ("Supprimer les morceaux de prises non gardés"_fr, [sp, t, vs]
        {
            if (sp == nullptr)
                return;

            t->edit.getUndoManager().beginNewTransaction ("Supprimer les prises non gardées"_fr);
            const int n = Lanes::deleteUnusedTakes (*t);

            if (vs->showMessage)
                vs->showMessage (juce::String (n) + " morceaux non gardés supprimés de la piste (les fichiers restent dans le dossier Audio). "
                                 "Pour revenir en arrière : "_fr + undoKeys() + ", ou « Récupérer une prise supprimée »."_fr);
        });

        // Le fondu enchaîné aux raccords entre passages
        juce::PopupMenu fades;
        const double currentFade = Lanes::getCompFadeSeconds (track);

        for (auto f : Lanes::getCompFadeChoices())
        {
            const auto label = f <= 0.0 ? juce::String ("Petits fondus sans chevauchement (8 ms)")
                                        : juce::String (juce::roundToInt (f * 1000.0)) + " ms" + (std::abs (f - 0.010) < 1.0e-6 ? " (conseillé)" : "");
            fades.addItem (label, true, std::abs (f - currentFade) < 1.0e-6, [sp, t, vs, f]
            {
                if (sp == nullptr)
                    return;

                t->edit.getUndoManager().beginNewTransaction ("Fondu aux raccords des prises"_fr);
                Lanes::setCompFadeSeconds (*t, f);

                if (vs->showMessage)
                    vs->showMessage (f > 0.0 ? "Fondu enchaîné de "_fr + juce::String (juce::roundToInt (f * 1000.0))
                                                 + " ms à chaque raccord entre deux prises : le passage d'avant baisse pendant que le suivant monte."_fr
                                             : "Raccords avec deux petits fondus de 8 ms, sans chevauchement."_fr);
            });
        }

        m.addSubMenu ("Fondu enchaîné aux raccords : "_fr + (currentFade > 0.0 ? juce::String (juce::roundToInt (currentFade * 1000.0)) + " ms" : juce::String ("court")), fades);
    }

    // Les prises supprimées (gardées dans le projet)
    if (const auto deleted = Lanes::getDeletedTakes (track); ! deleted.isEmpty())
    {
        juce::PopupMenu restore;

        for (auto& d : deleted)
        {
            const auto where = EditHelpers::formatBarsBeats (track.edit, d.range.getStart()).upToLastOccurrenceOf (" . ", false, false);
            const int index = d.index;
            restore.addItem (d.name + "  (mesure "_fr + where + ", supprimée le " + d.when + ")", [sp, t, vs, index, name = d.name]
            {
                if (sp == nullptr)
                    return;

                t->edit.getUndoManager().beginNewTransaction ("Récupérer une prise"_fr);

                if (Lanes::restoreDeletedTake (*t, index))
                {
                    vs->setLanesOpen (*t, true);

                    if (vs->showMessage)
                        vs->showMessage ("« "_fr + name + " » est revenue dans un couloir sous la piste. Clique sur ses passages pour les garder."_fr);
                }
            });
        }

        if (! Lanes::hasLanes (track))
            m.addSeparator();

        m.addSubMenu ("Récupérer une prise supprimée ("_fr + juce::String (deleted.size()) + ")", restore);
    }

    // L'automation de la piste
    {
        m.addSeparator();
        const bool open = viewState.isAutomationOpen (track);
        m.addItem (open ? "Cacher l'automation (A)" : "Afficher l'automation (A)", [sp, t, vs, open]
        {
            if (sp != nullptr)
                vs->setAutomationOpen (*t, ! open);
        });

        juce::PopupMenu modes;
        const auto current = Automation::getMode (track);

        for (auto mode : Automation::getModes())
            modes.addItem (Automation::getModeName (mode), true, mode == current, [t, mode] { Automation::setMode (*t, mode); });

        m.addSubMenu ("Mode d'automation : "_fr + Automation::getModeName (current), modes);
        m.addSubMenu (Automation::isTrackOn (track) ? "Automation de la piste" : "Automation de la piste (coupée)"_fr,
                      AutomationActions::createTrackMenu (viewState, track));
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void TrackHeader::mouseDrag (const juce::MouseEvent& e)
{
    if (heightDrag.active)
    {
        viewState.setTrackHeight (track, heightDrag.startHeight + e.getDistanceFromDragStartY());
        return;
    }

    if (e.mouseDownPosition.y < getMainHeight() && ! e.mods.isPopupMenu())
        dragHeader (e);
}

void TrackHeader::mouseUp (const juce::MouseEvent& e)
{
    if (heightDrag.active)
    {
        heightDrag.active = false;

        if (viewState.showMessage && e.getDistanceFromDragStartY() != 0)
            viewState.showMessage ("Hauteur de « "_fr + track.getName() + " » : " + juce::String (getMainHeight())
                                     + " pixels (gardée dans la session). Clic droit sur la piste : Petite, Moyenne, Grande."_fr);
        return;
    }

    if (finishDrag (e))
        return;

    if (e.mods.isPopupMenu() || ! e.mouseWasClicked())
        return;

    const int row = getLaneRowAt (e.y);
    const auto shown = Lanes::getShownLanes (track);

    if (row < 0 || row >= shown.size())
        return;

    const int lane = shown[row];
    const auto name = Lanes::getLaneName (track, lane);

    // S : écouter cette prise seule (le montage ne change pas)
    if (getLaneSoloBounds (row).expanded (3).contains (e.getPosition()))
    {
        const bool soloed = Lanes::getSoloLane (track) == lane;
        Lanes::setSoloLane (track, soloed ? -1 : lane);

        if (viewState.showMessage)
            viewState.showMessage (soloed ? "Tu écoutes de nouveau ton montage."_fr
                                          : "Tu écoutes la "_fr + name + " seule. Ton montage n'a pas changé : reclique sur S pour y revenir."_fr);
        repaint();
        return;
    }

    // L'œil : masquer le couloir (la prise est gardée)
    if (getLaneHideBounds (row).expanded (3).contains (e.getPosition()))
    {
        track.edit.getUndoManager().beginNewTransaction ("Masquer le couloir");
        Lanes::setLaneHidden (track, lane, true);

        if (viewState.showMessage)
            viewState.showMessage (name + " masquée (elle est gardée). Pour la revoir : clic droit sur la piste, « Afficher les prises masquées »."_fr);

        viewState.notify();
        return;
    }

    // Clic sur le nom : garder toute la prise
    track.edit.getUndoManager().beginNewTransaction ("Garder la prise");
    Lanes::activateWholeLane (track, lane);

    if (viewState.showMessage)
        viewState.showMessage ((Lanes::getTakesOnLane (track, lane).size() <= 1 ? name + " gardée en entier sur "_fr
                                                                                : "Couloir « "_fr + name + " » gardé en entier sur "_fr)
                                 + track.getName() + ".");
}

void TrackHeader::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < getMainHeight())
        rename();
}

void TrackHeader::rename()
{
    askToRename (track);
}

//==============================================================================
// En-tête de dossier
//==============================================================================
FolderHeader::FolderHeader (EditViewState& vs, te::FolderTrack& f)
    : viewState (vs), folderPtr (&f), folder (f)
{
    muteButton.setTooltip ("Muet : coupe tout le dossier");
    soloButton.setTooltip ("Solo : n'écouter que les pistes du dossier"_fr);
    muteButton.onClick = [this] { folder.setMute (! folder.isMuted (false)); updateFromModel(); };
    soloButton.onClick = [this] { folder.setSolo (! folder.isSolo (false)); updateFromModel(); };
    addAndMakeVisible (muteButton);
    addAndMakeVisible (soloButton);

    setTooltip ("Dossier : la flèche l'ouvre ou le ferme. Glisse des pistes dessus pour les ranger dedans, "
                "glisse-le pour le déplacer avec tout son contenu."_fr);
    updateFromModel();
    startTimerHz (6);
}

FolderHeader::~FolderHeader()
{
    stopTimer();
}

void FolderHeader::timerCallback()
{
    updateFromModel();
}

void FolderHeader::updateFromModel()
{
    muteButton.setToggleState (folder.isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (folder.isSolo (false), juce::dontSendNotification);

    juce::String state;
    state << folder.getName() << "|" << (int) Tracks::isCollapsed (folder) << "|" << folder.getAllSubTracks (true).size()
          << "|" << Tracks::getColour (folder).toString() << "|" << (int) viewState.isTrackSelected (folder);

    if (state != lastState)
    {
        lastState = state;
        repaint();
    }
}

void FolderHeader::paint (juce::Graphics& g)
{
    const bool selected = viewState.isTrackSelected (folder);
    const bool collapsed = Tracks::isCollapsed (folder);
    const auto colour = Tracks::getColour (folder);

    g.setColour (selected ? Theme::surface3 : juce::Colour (0xff1b1c20));
    g.fillAll();
    g.setColour (colour.withAlpha (0.08f));
    g.fillAll();

    g.setColour (Theme::border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
    g.setColour (colour);
    g.fillRect (0, 0, 5, getHeight() - 1);

    // La flèche (ouvrir / fermer)
    g.setColour (Theme::text.withAlpha (0.85f));
    g.setFont (Theme::font (13.0f));
    g.drawText (juce::String::fromUTF8 (collapsed ? "\xe2\x96\xb8" : "\xe2\x96\xbe"), getArrowBounds(), juce::Justification::centred, false);

    // L'icône du dossier
    auto iconArea = juce::Rectangle<float> (31.0f, ((float) getHeight() - 18.0f) * 0.5f, 18.0f, 18.0f);
    auto icon = Icons::folder();
    icon.applyTransform (icon.getTransformToScaleToFit (iconArea, true));
    g.setColour (colour);
    g.fillPath (icon);

    // Le nom et ce qu'il contient
    auto text = getLocalBounds().withTrimmedLeft (56).withTrimmedRight (64);
    g.setColour (Theme::text);
    g.setFont (Theme::font (14.0f, true));
    const int nameW = juce::jmin (text.getWidth() - 50, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), folder.getName()) + 10);
    g.drawText (folder.getName(), text.removeFromLeft (nameW), juce::Justification::centredLeft, true);

    const int n = folder.getAllSubTracks (true).size();
    g.setColour (Theme::textFaint);
    g.setFont (Theme::font (11.5f));
    g.drawText (n == 0 ? juce::String ("vide") : (n > 1 ? juce::String (n) + " pistes" : juce::String ("1 piste")), text,
                juce::Justification::centredLeft, true);
}

void FolderHeader::resized()
{
    auto r = getLocalBounds().removeFromRight (60).withSizeKeepingCentre (46, 20);
    muteButton.setBounds (r.removeFromLeft (20));
    r.removeFromLeft (6);
    soloButton.setBounds (r.removeFromLeft (20));
}

void FolderHeader::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() && (e.mods.isCommandDown() || e.mods.isShiftDown()) && ! getArrowBounds().contains (e.getPosition()))
    {
        if (e.mods.isCommandDown())
            viewState.toggleTrackSelection (folder);
        else
            viewState.selectTrackRange (folder);

        return;
    }

    if (! (e.mods.isPopupMenu() && viewState.isTrackSelected (folder)))
        viewState.setSelectedTrack (&folder);
    else if (viewState.selectedTrackID != folder.itemID)
        viewState.makePrimaryInSelection (folder);

    if (! e.mods.isPopupMenu())
        return;

    te::Track::Ptr t (&folder);
    auto* vs = &viewState;

    juce::PopupMenu m;
    m.addSectionHeader ("Dossier « "_fr + folder.getName() + " »"_fr);
    m.addItem ("Renommer...", [t] { askToRename (*t); });
    m.addItem (Tracks::isCollapsed (folder) ? "Ouvrir le dossier" : "Fermer le dossier", [t, vs]
    {
        Tracks::setCollapsed (*t, ! Tracks::isCollapsed (*t));
        vs->notify();
    });

    addTrackMenuItems (m, viewState, folder);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void FolderHeader::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        dragHeader (e);
}

void FolderHeader::mouseUp (const juce::MouseEvent& e)
{
    if (finishDrag (e))
        return;

    if (e.mods.isPopupMenu() || ! e.mouseWasClicked())
        return;

    if (getArrowBounds().expanded (4, 0).contains (e.getPosition()) || e.x < 52)
    {
        Tracks::setCollapsed (folder, ! Tracks::isCollapsed (folder));
        viewState.notify();
    }
}

void FolderHeader::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.x >= 52)
        askToRename (folder);
}

//==============================================================================
// Colonne des en-têtes
//==============================================================================
TrackHeadersPanel::TrackHeadersPanel (EditViewState& vs) : viewState (vs)
{
    viewState.addListener (this);
    rebuild();
    startTimerHz (20);
}

void TrackHeadersPanel::timerCallback()
{
    if (viewState.inputMonitor != nullptr)
        viewState.inputMonitor->poll();

    for (auto* h : headers)
        h->updateMeter();
}

TrackHeadersPanel::~TrackHeadersPanel()
{
    viewState.removeListener (this);
}

void TrackHeadersPanel::rebuild()
{
    headers.clear();

    for (auto& row : viewState.getRows())
    {
        if (row.track != nullptr)
            addAndMakeVisible (headers.add (new TrackHeader (viewState, *row.track)));
        else if (row.folder != nullptr)
            addAndMakeVisible (headers.add (new FolderHeader (viewState, *row.folder)));
    }

    resized();
    repaint();
}

void TrackHeadersPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);

    // Les pistes rangées dans un dossier : un trait de la couleur de chaque dossier, sur leur gauche
    for (auto& row : viewState.getRows())
    {
        int level = row.depth - 1;

        for (auto p = row.item->getParentFolderTrack(); p != nullptr && level >= 0; p = p->getParentFolderTrack(), --level)
        {
            g.setColour (Tracks::getColour (*p).withAlpha (0.55f));
            g.fillRect (level * EditViewState::indentWidth + EditViewState::indentWidth / 2 - 1, row.y - viewState.scrollY, 2, row.height);
        }
    }

    g.setColour (Theme::border);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());
}

void TrackHeadersPanel::paintOverChildren (juce::Graphics& g)
{
    if (! draggedID.isValid() || ! currentDrop.valid)
        return;

    g.setColour (Theme::gold);

    if (currentDrop.into != nullptr)
    {
        for (auto& row : viewState.getRows())
        {
            if (row.item == currentDrop.into)
            {
                const int x = row.depth * EditViewState::indentWidth;
                g.drawRoundedRectangle (juce::Rectangle<int> (x, row.y - viewState.scrollY, getWidth() - 1 - x, row.mainHeight).toFloat().reduced (1.5f),
                                        4.0f, 2.0f);
                break;
            }
        }

        return;
    }

    g.fillRect (juce::Rectangle<int> (currentDrop.lineX, currentDrop.lineY - 1, getWidth() - 1 - currentDrop.lineX, 3));
}

void TrackHeadersPanel::resized()
{
    auto rows = viewState.getRows();

    for (auto* h : headers)
    {
        bool placed = false;

        for (auto& row : rows)
        {
            if (row.item == &h->getItem())
            {
                const int x = row.depth * EditViewState::indentWidth;
                h->setBounds (x, row.y - viewState.scrollY, getWidth() - 1 - x, row.height);
                placed = true;
                break;
            }
        }

        h->setVisible (placed);
    }
}

TrackHeadersPanel::DropTarget TrackHeadersPanel::findDropTarget (te::Track& dragged, int y) const
{
    DropTarget d;
    auto& edit = viewState.edit;
    const auto rows = viewState.getRows();
    const int contentY = y + viewState.scrollY;
    const EditViewState::Row* hit = nullptr;

    for (auto& r : rows)
    {
        if (contentY >= r.y && contentY < r.y + r.height)
        {
            hit = &r;
            break;
        }
    }

    auto nextSibling = [&edit] (te::Track& t) -> te::Track*
    {
        auto siblings = Tracks::getChildren (edit, t.getParentFolderTrack());
        const int i = siblings.indexOf (&t);
        return i >= 0 && i + 1 < siblings.size() ? siblings[i + 1] : nullptr;
    };

    if (hit == nullptr)
    {
        // Sous toutes les pistes : à la fin, hors des dossiers
        d.lineY = (rows.empty() ? 0 : rows.back().y + rows.back().height) - viewState.scrollY;
        d.valid = true;
    }
    else
    {
        auto* item = hit->item;
        const float frac = (float) (contentY - hit->y) / (float) juce::jmax (1, hit->mainHeight);

        if (hit->folder != nullptr && frac >= 0.28f && frac <= 0.72f && Tracks::canGoInto (dragged, *hit->folder))
        {
            // Sur un dossier : dedans, à la fin
            d.into = hit->folder;
            d.parent = hit->folder;
            d.valid = true;
        }
        else if (frac < 0.5f)
        {
            // Moitié haute d'une ligne : juste au-dessus
            d.parent = item->getParentFolderTrack();
            d.before = item;
            d.lineY = hit->y - viewState.scrollY;
            d.lineX = hit->depth * EditViewState::indentWidth;
            d.valid = true;
        }
        else
        {
            // Moitié basse : juste en dessous (sous un dossier ouvert qui a des pistes : en premier dedans)
            auto children = hit->folder != nullptr ? Tracks::getChildren (edit, hit->folder) : juce::Array<te::Track*>();

            if (hit->folder != nullptr && ! Tracks::isCollapsed (*hit->folder) && ! children.isEmpty()
                 && Tracks::canGoInto (dragged, *hit->folder))
            {
                d.parent = hit->folder;
                d.before = children.getFirst();
                d.lineX = (hit->depth + 1) * EditViewState::indentWidth;
            }
            else
            {
                d.parent = item->getParentFolderTrack();
                d.before = nextSibling (*item);
                d.lineX = hit->depth * EditViewState::indentWidth;
            }

            d.lineY = hit->y + hit->height - viewState.scrollY;
            d.valid = true;
        }
    }

    // On ne range pas un dossier dans lui-même ; lâcher une piste juste avant elle-même ne fait rien
    if (d.parent != nullptr && ! Tracks::canGoInto (dragged, *d.parent))
        d.valid = false;

    if (d.before == &dragged)
        d.valid = false;

    return d;
}

void TrackHeadersPanel::headerDragged (te::Track& t, juce::Point<int> p)
{
    draggedID = t.itemID;

    // Défilement tout seul près des bords
    if (p.y < 18)
        viewState.setScrollY (viewState.scrollY - 14);
    else if (p.y > getHeight() - 18)
        viewState.setScrollY (viewState.scrollY + 14);

    currentDrop = findDropTarget (t, p.y);
    repaint();
}

void TrackHeadersPanel::headerDropped (te::Track& t, juce::Point<int> p)
{
    auto target = findDropTarget (t, p.y);
    draggedID = {};
    currentDrop = {};
    repaint();

    if (! target.valid)
        return;

    te::Track::Ptr keep (&t);
    const auto id = t.itemID;
    const auto name = t.getName();
    t.edit.getUndoManager().beginNewTransaction ("Déplacer la piste"_fr);

    if (! Tracks::moveTrack (t, target.parent, target.before))
        return;

    // La piste a pu être recréée par le moteur (changement de dossier) : on la retrouve par son identifiant
    viewState.setSelectedTrack (te::findTrackForID (viewState.edit, id));

    if (viewState.showMessage)
        viewState.showMessage (target.parent != nullptr ? "« "_fr + name + " » rangée dans le dossier « "_fr + target.parent->getName() + " »."_fr
                                                        : "« "_fr + name + " » déplacée. Pour revenir en arrière : "_fr + undoKeys() + ".");
}

void TrackHeadersPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    viewState.setScrollY (viewState.scrollY - juce::roundToInt (w.deltaY * 300.0f));
}

//==============================================================================
// Zone des pistes
//==============================================================================
ArrangeCanvas::ArrangeCanvas (EditViewState& vs)
    : viewState (vs), edit (vs.edit)
{
    viewState.addListener (this);
    setOpaque (true);
    startTimerHz (30);

    // Les crêtes d'un fichier sont prêtes (calculées en arrière-plan) : on redessine
    waveListener.onChange = [this] { repaint(); };
    Waveform::Cache::get().addChangeListener (&waveListener);
}

ArrangeCanvas::~ArrangeCanvas()
{
    Waveform::Cache::get().removeChangeListener (&waveListener);
    viewState.removeListener (this);
}

const EditViewState::Row* ArrangeCanvas::rowAt (const std::vector<EditViewState::Row>& rows, float y) const
{
    const float contentY = y + (float) viewState.scrollY;

    for (auto& r : rows)
        if (contentY >= (float) r.y && contentY < (float) (r.y + r.height))
            return &r;

    return nullptr;
}

juce::Rectangle<float> ArrangeCanvas::getClipBounds (te::Clip& c, const EditViewState::Row& row) const
{
    auto pos = c.getPosition();
    const float x1 = viewState.timeToX (pos.getStart());
    const float x2 = viewState.timeToX (pos.getEnd());
    const float y = (float) (row.y - viewState.scrollY);
    return { x1, y + 3.0f, juce::jmax (2.0f, x2 - x1), (float) row.mainHeight - 6.0f };
}

juce::Rectangle<float> ArrangeCanvas::getEmptyBeatZone (const EditViewState::Row& row) const
{
    const float x = juce::jmax (8.0f, viewState.timeToX (0.0) + 8.0f);
    const float y = (float) (row.y - viewState.scrollY);
    const float w = juce::jmin (460.0f, (float) getWidth() - x - 12.0f);
    return { x, y + 6.0f, juce::jmax (120.0f, w), (float) row.mainHeight - 12.0f };
}

void ArrangeCanvas::paintGrid (juce::Graphics& g)
{
    for (auto& l : getGridLines (viewState, getWidth()))
    {
        g.setColour (l.isBar ? juce::Colour (0xff24262b) : juce::Colour (0xff1a1b1f));
        g.fillRect (juce::Rectangle<float> (l.x, 0.0f, 1.0f, (float) getHeight()));
    }
}

void ArrangeCanvas::paint (juce::Graphics& g)
{
    g.fillAll (Theme::lane);

    auto rows = viewState.getRows();

    // Fond des pistes
    for (auto& row : rows)
    {
        const int y = row.y - viewState.scrollY;

        if (y > getHeight() || y + row.height < 0)
            continue;

        const bool selected = viewState.isTrackSelected (*row.item);
        const bool isDropTarget = dragActive && row.track != nullptr && dropTrack == row.track;

        g.setColour (isDropTarget ? Theme::gold.withAlpha (0.10f)
                                  : (selected ? Theme::laneSelected : (row.compact ? juce::Colour (0xff111214) : Theme::lane)));
        g.fillRect (0, y, getWidth(), row.mainHeight);

        for (int k = 0; k < row.numLanes; ++k)
        {
            g.setColour ((k % 2) == 0 ? juce::Colour (0xff101113) : juce::Colour (0xff131417));
            g.fillRect (0, y + row.mainHeight + k * viewState.laneHeight, getWidth(), viewState.laneHeight);
        }

        if (row.numAutoLanes > 0)
            paintAutomationBackground (g, row);
    }

    paintGrid (g);

    // Début de chaque section (Couplet, Refrain...) : un trait discret sur toutes les pistes
    for (auto sec : Sections::getAll (edit))
    {
        const float sx = viewState.timeToX (sec->getPosition().getStart());

        if (sx >= 0.0f && sx <= (float) getWidth())
        {
            g.setColour (sec->getColour().withAlpha (0.35f));
            g.fillRect (juce::Rectangle<float> (sx, 0.0f, 1.0f, (float) getHeight()));
        }
    }

    // Les repères : un trait fin à travers les pistes
    for (auto m : Markers::getAll (edit))
    {
        const float mx = viewState.timeToX (Markers::getTime (*m));

        if (mx >= 0.0f && mx <= (float) getWidth())
        {
            g.setColour (Markers::getColour().withAlpha (0.28f));
            g.fillRect (juce::Rectangle<float> (mx, 0.0f, 1.0f, (float) getHeight()));
        }
    }

    paintLoop (g);

    // Séparations et explications des retours / du bus
    for (auto& row : rows)
    {
        const int y = row.y - viewState.scrollY;

        if (y > getHeight() || y + row.height < 0)
            continue;

        g.setColour (Theme::border.withAlpha (0.7f));
        g.fillRect (0, y + row.mainHeight - 1, getWidth(), 1);
        g.fillRect (0, y + row.height - 1, getWidth(), 1);

        if (row.folder != nullptr)
        {
            paintFolderRow (g, row);
        }
        else if (row.compact)
        {
            g.setColour (Theme::textFaint.withAlpha (0.8f));
            g.setFont (Theme::font (12.0f));
            g.drawText (getRoutingText (*row.track), juce::Rectangle<int> (12, y, getWidth() - 24, row.mainHeight), juce::Justification::centredLeft, true);
        }
    }

    // Clips
    for (auto& row : rows)
    {
        const int y = row.y - viewState.scrollY;

        if (y > getHeight() || y + row.height < 0 || row.compact)
            continue;

        const auto colour = EditHelpers::getTrackColour (*row.track);

        // Sur la piste : ce qui est joué (le montage, ou la prise écoutée seule)
        for (auto c : row.track->getClips())
        {
            if (c->isMuted() || Lanes::isCrossfadeClip (*c))
                continue;

            auto r = getClipBounds (*c, row);

            if (r.getRight() < 0.0f || r.getX() > (float) getWidth())
                continue;

            paintClip (g, *c, r, colour, viewState.selectionManager.isSelected (c));
        }

        // Le beat n'est pas encore là : grande zone "Glisse ton beat ici"
        if (VocalSession::getRole (*row.track) == VocalSession::Role::beat && row.track->getClips().isEmpty())
        {
            auto zone = getEmptyBeatZone (row);
            juce::Path p;
            p.addRoundedRectangle (zone, 8.0f);

            g.setColour (Theme::gold.withAlpha (dragActive ? 0.16f : 0.06f));
            g.fillPath (p);

            juce::Path dashed;
            const float dashes[] = { 6.0f, 5.0f };
            juce::PathStrokeType (1.4f).createDashedStroke (dashed, p, dashes, 2);
            g.setColour (Theme::gold.withAlpha (0.75f));
            g.fillPath (dashed);

            auto text = zone.reduced (14.0f, 6.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (14.5f, true));
            g.drawText ("Glisse ton beat ici", text.removeFromTop (text.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (12.0f));
            g.drawText ("ou clique pour choisir le fichier (WAV, MP3, AIFF, FLAC, M4A)", text, juce::Justification::topLeft, true);
        }
    }

    for (auto& row : rows)
        if (row.numLanes > 0)
            paintLanes (g, row);

    for (auto& row : rows)
        if (row.numAutoLanes > 0 && row.y - viewState.scrollY < getHeight() && row.y - viewState.scrollY + row.height > 0)
            paintAutomation (g, row);

    paintRecordings (g, rows);
    paintSilencePreview (g, rows);
    paintEditPreview (g, rows);

    // Repère de dépôt
    if (dragActive && dropX >= 0.0f)
    {
        g.setColour (Theme::gold);
        g.fillRect (juce::Rectangle<float> (dropX - 1.0f, 0.0f, 2.0f, (float) getHeight()));
    }

    // Tête de lecture
    const float x = viewState.timeToX (edit.getTransport().getPosition());

    if (x >= 0.0f && x <= (float) getWidth())
    {
        g.setColour (Theme::gold);
        g.fillRect (juce::Rectangle<float> (x - 0.5f, 0.0f, 1.5f, (float) getHeight()));
    }
}

juce::String ArrangeCanvas::getRoutingText (te::AudioTrack& t) const
{
    const auto arrowIn = juce::String::fromUTF8 ("\xe2\x86\x90 ");
    const auto arrowOut = juce::String::fromUTF8 ("  \xe2\x86\x92 ");
    juce::StringArray names;

    // Un groupe (ou le Bus Voix) : les pistes qui y envoient leur son, et où il part
    if (Tracks::isGroupTrack (t))
    {
        for (auto src : Tracks::getSources (t))
            names.add (src->getName());

        if (names.isEmpty())
            return arrowIn + "aucune piste n'y envoie son son pour l'instant (clic droit sur une piste, « Sortie »)"_fr
                     + arrowOut + "part vers « "_fr + Tracks::getOutputName (t) + " »"_fr;

        return arrowIn + "reçoit : "_fr + names.joinIntoString (", ") + arrowOut + "part vers « "_fr + Tracks::getOutputName (t) + " »"_fr;
    }

    // Une piste d'effet : les pistes qui y envoient un peu de leur son
    if (const int bus = Tracks::getFxBus (t); bus >= 0)
    {
        for (auto src : Tracks::getSendingTracks (edit, bus))
            names.add (src->getName());

        if (names.isEmpty())
            return arrowIn + "reçoit les envois « "_fr + t.getName() + " » (aucun envoi ouvert : clic droit sur une piste, « Envois »)"_fr
                     + arrowOut + "« "_fr + Tracks::getOutputName (t) + " »"_fr;

        return arrowIn + "reçoit les envois de : "_fr + names.joinIntoString (", ") + arrowOut + "« "_fr + Tracks::getOutputName (t) + " »"_fr;
    }

    return {};
}

void ArrangeCanvas::paintFolderRow (juce::Graphics& g, const EditViewState::Row& row)
{
    // Un dossier : un aperçu des clips des pistes rangées dedans, une petite bande par piste
    const int y = row.y - viewState.scrollY;
    auto subs = row.folder->getAllAudioSubTracks (true);
    const auto colour = Tracks::getColour (*row.folder);

    g.setColour (colour.withAlpha (0.05f));
    g.fillRect (0, y, getWidth(), row.mainHeight - 1);

    if (subs.isEmpty())
    {
        g.setColour (Theme::textFaint.withAlpha (0.8f));
        g.setFont (Theme::font (12.0f));
        g.drawText ("Dossier vide : glisse des pistes sur son nom (à gauche) pour les ranger dedans"_fr,
                    juce::Rectangle<int> (12, y, getWidth() - 24, row.mainHeight), juce::Justification::centredLeft, true);
        return;
    }

    const float top = (float) y + 5.0f;
    const float height = (float) row.mainHeight - 11.0f;
    const float bandH = juce::jlimit (2.0f, 6.0f, height / (float) subs.size());
    const int maxBands = juce::jmax (1, (int) (height / bandH));

    for (int i = 0; i < subs.size(); ++i)
    {
        const auto c = EditHelpers::getTrackColour (*subs[i]);
        const float by = top + (float) (i % maxBands) * bandH;

        for (auto clip : subs[i]->getClips())
        {
            if (clip->isMuted() || Lanes::isCrossfadeClip (*clip))
                continue;

            const auto pos = clip->getPosition();
            const float x1 = viewState.timeToX (pos.getStart());
            const float x2 = viewState.timeToX (pos.getEnd());

            if (x2 < 0.0f || x1 > (float) getWidth())
                continue;

            g.setColour (c.withAlpha (0.75f));
            g.fillRect (juce::Rectangle<float> (x1, by, juce::jmax (1.0f, x2 - x1), juce::jmax (1.0f, bandH - 1.0f)));
        }
    }
}

void ArrangeCanvas::paintLoop (juce::Graphics& g)
{
    auto& transport = edit.getTransport();
    auto loop = transport.getLoopRange();

    if (loop.getLength() < te::TimeDuration::fromSeconds (0.01))
        return;

    const bool on = transport.looping.get();
    const float x1 = viewState.timeToX (loop.getStart());
    const float x2 = viewState.timeToX (loop.getEnd());

    if (on)
    {
        g.setColour (Theme::gold.withAlpha (0.045f));
        g.fillRect (juce::Rectangle<float> (x1, 0.0f, x2 - x1, (float) getHeight()));
    }

    g.setColour (on ? Theme::gold.withAlpha (0.55f) : Theme::textFaint.withAlpha (0.25f));
    g.fillRect (juce::Rectangle<float> (x1, 0.0f, 1.0f, (float) getHeight()));
    g.fillRect (juce::Rectangle<float> (x2 - 1.0f, 0.0f, 1.0f, (float) getHeight()));
}

void ArrangeCanvas::paintLanes (juce::Graphics& g, const EditViewState::Row& row)
{
    const int top = row.y - viewState.scrollY + row.mainHeight;
    const auto colour = EditHelpers::getTrackColour (*row.track);
    const auto shown = Lanes::getShownLanes (*row.track);
    const int solo = Lanes::getSoloLane (*row.track);

    for (int k = 0; k < row.numLanes && k < shown.size(); ++k)
    {
        const int lane = shown[k];
        const int y = top + k * viewState.laneHeight;

        if (y > getHeight() || y + viewState.laneHeight < 0)
            continue;

        if (solo == lane)
        {
            g.setColour (Theme::solo.withAlpha (0.07f));
            g.fillRect (0, y, getWidth(), viewState.laneHeight);
        }

        for (auto c : Lanes::getClipsOnLane (*row.track, lane))
        {
            const auto pos = c->getPosition();
            const float x1 = viewState.timeToX (pos.getStart());
            const float x2 = viewState.timeToX (pos.getEnd());

            if (x2 < 0.0f || x1 > (float) getWidth())
                continue;

            juce::Rectangle<float> r (x1, (float) (y + 3), juce::jmax (2.0f, x2 - x1), (float) viewState.laneHeight - 6.0f);
            const bool kept = Lanes::isActive (*c);
            const bool heard = ! c->isMuted();

            g.setColour (kept ? colour.withAlpha (0.30f) : juce::Colour (0xff202227));
            g.fillRoundedRectangle (r, 3.0f);

            if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                paintWaveform (g, *wc, r.reduced (0.0f, 2.0f), kept ? EditHelpers::getWaveColour (*row.track) : Theme::textFaint.withAlpha (0.55f));

            g.setColour (heard && solo == lane ? Theme::solo : (kept ? colour : Theme::border));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, kept || (heard && solo == lane) ? 1.4f : 1.0f);

            if (r.getWidth() > 56.0f)
            {
                g.setColour (kept ? Theme::text.withAlpha (0.85f) : Theme::textFaint);
                g.setFont (Theme::font (10.5f, kept));
                const int take = Lanes::getTakeNumber (*c);
                g.drawText (take > 0 ? "Prise " + juce::String (take) : c->getName(),
                            r.reduced (5.0f, 1.0f).removeFromTop (13.0f).toNearestInt(), juce::Justification::centredLeft, true);
            }
        }

        // Dernier passage choisi dans ce couloir
        if (laneSelection.lane == lane && laneSelection.trackID == row.track->itemID && ! laneDrag.active)
        {
            const float a = viewState.timeToX (laneSelection.range.getStart());
            const float b = viewState.timeToX (laneSelection.range.getEnd());
            g.setColour (Theme::gold.withAlpha (0.8f));
            g.drawRect (juce::Rectangle<float> (a, (float) y + 1.0f, juce::jmax (2.0f, b - a), (float) viewState.laneHeight - 2.0f), 1.2f);
        }
    }

    // Passage en train d'être choisi à la souris
    if (laneDrag.active && laneDrag.trackID == row.track->itemID && std::abs (laneDrag.endX - laneDrag.startX) >= 4.0f)
    {
        const int k = shown.indexOf (laneDrag.lane);

        if (k >= 0)
        {
            const float a = juce::jmin (laneDrag.startX, laneDrag.endX), b = juce::jmax (laneDrag.startX, laneDrag.endX);
            juce::Rectangle<float> r (a, (float) (top + k * viewState.laneHeight + 1), b - a, (float) viewState.laneHeight - 2.0f);
            g.setColour (Theme::gold.withAlpha (0.22f));
            g.fillRect (r);
            g.setColour (Theme::gold);
            g.drawRect (r, 1.5f);
        }
    }
}

//==============================================================================
// Couloirs d'automation (V6, étape 4)
//==============================================================================
bool ArrangeCanvas::autoHitTest (const std::vector<EditViewState::Row>& rows, juce::Point<float> p, AutoHit& hit) const
{
    auto* row = rowAt (rows, p.y);

    if (row == nullptr || row->track == nullptr || row->numAutoLanes == 0)
        return false;

    const float top = (float) (row->y - viewState.scrollY + row->autoTop);

    if (p.y < top)
        return false;

    const int k = (int) ((p.y - top) / (float) viewState.autoLaneHeight);
    const auto lanes = Automation::getLanes (*row->track);

    if (k >= row->numAutoLanes || k >= lanes.size())
        return false;

    hit.track = row->track;
    hit.param = lanes[k];
    hit.lane = k;
    hit.area = { 0.0f, top + (float) (k * viewState.autoLaneHeight), (float) getWidth(), (float) viewState.autoLaneHeight };
    return true;
}

float ArrangeCanvas::autoValueToY (te::AutomatableParameter& p, float value, juce::Rectangle<float> lane) const
{
    auto area = getAutoCurveArea (lane);
    const float n = juce::jlimit (0.0f, 1.0f, p.valueRange.convertTo0to1 (juce::jlimit (p.valueRange.start, p.valueRange.end, value)));
    return area.getBottom() - n * area.getHeight();
}

float ArrangeCanvas::autoYToValue (te::AutomatableParameter& p, float y, juce::Rectangle<float> lane) const
{
    auto area = getAutoCurveArea (lane);
    const float n = juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()));
    float v = p.valueRange.convertFrom0to1 (n);

    // Les réglages à crans (types, modes...) : la valeur entière la plus proche
    if (p.isDiscrete() || p.valueRange.interval >= 1.0f)
        v = (float) juce::roundToInt (v);

    return juce::jlimit (p.valueRange.start, p.valueRange.end, v);
}

int ArrangeCanvas::findAutoPoint (const AutoHit& hit, juce::Point<float> pos) const
{
    auto& curve = hit.param->getCurve();
    int best = -1;
    float bestDistance = 8.0f;

    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        const juce::Point<float> pt (viewState.timeToX (curve.getPointTime (i)), autoValueToY (*hit.param, curve.getPointValue (i), hit.area));
        const float d = pt.getDistanceFrom (pos);

        if (d < bestDistance)
        {
            bestDistance = d;
            best = i;
        }
    }

    return best;
}

void ArrangeCanvas::paintAutomationBackground (juce::Graphics& g, const EditViewState::Row& row)
{
    const int top = row.y - viewState.scrollY + row.autoTop;

    for (int k = 0; k < row.numAutoLanes; ++k)
    {
        g.setColour (juce::Colour (0xff0e0f11));
        g.fillRect (0, top + k * viewState.autoLaneHeight, getWidth(), viewState.autoLaneHeight);
    }
}

void ArrangeCanvas::paintAutomation (juce::Graphics& g, const EditViewState::Row& row)
{
    const float top = (float) (row.y - viewState.scrollY + row.autoTop);
    const auto lanes = Automation::getLanes (*row.track);
    auto& arm = edit.getAutomationRecordManager();
    const bool reading = arm.isReadingAutomation();
    const float w = (float) getWidth();

    for (int k = 0; k < row.numAutoLanes && k < lanes.size(); ++k)
    {
        auto* p = lanes[k];
        const juce::Rectangle<float> lane (0.0f, top + (float) (k * viewState.autoLaneHeight), w, (float) viewState.autoLaneHeight);

        if (lane.getBottom() < 0.0f || lane.getY() > (float) getHeight())
            continue;

        auto area = getAutoCurveArea (lane);
        auto& curve = p->getCurve();
        const int n = curve.getNumPoints();
        const bool recording = arm.isParameterRecording (p);
        const bool bypassed = curve.bypass.get() || ! reading;
        const auto colour = recording ? Theme::record : (bypassed ? Theme::textFaint : Theme::automation);

        g.setColour (Theme::border.withAlpha (0.55f));
        g.fillRect (lane.withHeight (1.0f).withY (lane.getBottom() - 1.0f));

        // Repères : le milieu (panoramique au centre) et 0 dB pour le volume
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.fillRect (area.withHeight (1.0f).withY (area.getCentreY()));

        if (p->paramID == "volume" && dynamic_cast<te::VolumeAndPanPlugin*> (p->getPlugin()) != nullptr)
        {
            const float y0 = autoValueToY (*p, te::decibelsToVolumeFaderPosition (0.0f), lane);
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillRect (juce::Rectangle<float> (0.0f, y0, w, 1.0f));
        }

        // Le haut et le bas du couloir (ex. +6 dB / -inf, D / G), discrets, à droite
        if (w > 200.0f && lane.getHeight() >= 40.0f)
        {
            const bool isPan = p->paramID == "pan" && dynamic_cast<te::VolumeAndPanPlugin*> (p->getPlugin()) != nullptr;
            const auto topText = isPan ? juce::String ("D") : Automation::formatValue (*p, p->valueRange.end);
            const auto bottomText = isPan ? juce::String ("G") : Automation::formatValue (*p, p->valueRange.start);
            g.setColour (Theme::textFaint.withAlpha (0.7f));
            g.setFont (Theme::font (10.0f));
            g.drawText (topText, juce::Rectangle<float> (w - 86.0f, lane.getY() + 1.0f, 80.0f, 12.0f).toNearestInt(), juce::Justification::centredRight, false);
            g.drawText (bottomText, juce::Rectangle<float> (w - 86.0f, lane.getBottom() - 13.0f, 80.0f, 12.0f).toNearestInt(), juce::Justification::centredRight, false);
        }

        if (n == 0)
        {
            // Pas encore de courbe : la valeur du réglage, en pointillés
            const float y = autoValueToY (*p, p->getCurrentBaseValue(), lane);
            juce::Path line;
            line.startNewSubPath (0.0f, y);
            line.lineTo (w, y);
            juce::Path dashed;
            const float dashes[] = { 5.0f, 5.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, line, dashes, 2);
            g.setColour (colour.withAlpha (0.45f));
            g.fillPath (dashed);

            if (w > 260.0f)
            {
                g.setColour (Theme::textFaint);
                g.setFont (Theme::font (11.5f));
                g.drawText ("Clique pour poser un point, Alt+glisser pour dessiner : "_fr + Automation::getDisplayName (*p),
                            area.toNearestInt().withTrimmedLeft (10), juce::Justification::centredLeft, true);
            }

            continue;
        }

        // La courbe (les passages arrondis sont suivis pas à pas)
        juce::Path path;
        path.startNewSubPath (-2.0f, autoValueToY (*p, curve.getPointValue (0), lane));

        for (int i = 0; i < n; ++i)
        {
            const float x = viewState.timeToX (curve.getPointTime (i));
            const float y = autoValueToY (*p, curve.getPointValue (i), lane);

            if (i > 0 && std::abs (curve.getPointCurve (i - 1)) > 0.001f)
            {
                const double t1 = curve.getPointTime (i - 1).inSeconds(), t2 = curve.getPointTime (i).inSeconds();

                for (int step = 1; step < 24; ++step)
                {
                    const double t = t1 + (t2 - t1) * step / 24.0;
                    path.lineTo (viewState.timeToX (t), autoValueToY (*p, curve.getValueAt (te::TimePosition::fromSeconds (t), p->getCurrentBaseValue()), lane));
                }
            }

            path.lineTo (x, y);
        }

        path.lineTo (w + 2.0f, autoValueToY (*p, curve.getPointValue (n - 1), lane));

        juce::Path fill (path);
        fill.lineTo (w + 2.0f, area.getBottom());
        fill.lineTo (-2.0f, area.getBottom());
        fill.closeSubPath();
        g.setColour (colour.withAlpha (0.08f));
        g.fillPath (fill);
        g.setColour (colour.withAlpha (bypassed ? 0.55f : 0.95f));
        g.strokePath (path, juce::PathStrokeType (1.6f));

        // Les points
        const bool hoverLane = autoHoverTrack == row.track->itemID && autoHoverKey == Automation::keyFor (*p);
        const bool dragLane = autoDrag.active && autoDrag.trackID == row.track->itemID && autoDrag.key == Automation::keyFor (*p);

        for (int i = 0; i < n; ++i)
        {
            const float x = viewState.timeToX (curve.getPointTime (i));

            if (x < -6.0f || x > w + 6.0f)
                continue;

            const float y = autoValueToY (*p, curve.getPointValue (i), lane);
            const bool active = (dragLane && autoDrag.point == i) || (hoverLane && autoHoverPoint == i);
            const float radius = active ? 4.8f : 3.4f;

            g.setColour (juce::Colour (0xff0b0c0e));
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f + 2.4f, radius * 2.0f + 2.4f).withCentre ({ x, y }));
            g.setColour (active ? colour.brighter (0.3f) : colour);
            g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({ x, y }));

            // La valeur du point qu'on déplace (ou survole)
            if (active)
            {
                const auto text = Automation::formatValue (*p, curve.getPointValue (i)) + "  " + EditHelpers::formatBarsBeats (edit, curve.getPointTime (i));
                g.setFont (Theme::font (11.5f, true));
                const float tw = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text) + 12.0f;
                auto box = juce::Rectangle<float> (tw, 18.0f).withPosition (juce::jlimit (2.0f, w - tw - 2.0f, x + 8.0f),
                                                                            juce::jlimit (lane.getY() + 1.0f, lane.getBottom() - 19.0f, y - 22.0f));
                g.setColour (juce::Colour (0xee1b1c20));
                g.fillRoundedRectangle (box, 4.0f);
                g.setColour (Theme::text);
                g.drawText (text, box.toNearestInt(), juce::Justification::centred, false);
            }
        }
    }
}

bool ArrangeCanvas::automationMouseDown (const juce::MouseEvent& e)
{
    const auto rows = viewState.getRows();
    AutoHit hit;

    if (! autoHitTest (rows, e.position, hit))
        return false;

    viewState.setSelectedTrack (hit.track);
    auto& p = *hit.param;
    int index = findAutoPoint (hit, e.position);

    if (e.mods.isPopupMenu())
    {
        showAutomationMenu (hit, index, e.position);
        return true;
    }

    edit.getUndoManager().beginNewTransaction ("Automation : "_fr + Automation::getDisplayName (p));
    autoDrag.inhibitor = std::make_unique<te::Edit::UndoTransactionInhibitor> (edit);
    autoDrag.created = false;
    autoDrag.draw = false;

    // Alt+glisser : dessiner la courbe à main levée (une seule action à annuler)
    if (e.mods.isAltDown())
    {
        const double time = juce::jmax (0.0, viewState.xToTime (e.position.x));
        Automation::drawTo (p, time, time, autoYToValue (p, e.position.y, hit.area));
        autoDrag.trackID = hit.track->itemID;
        autoDrag.key = Automation::keyFor (p);
        autoDrag.draw = true;
        autoDrag.active = true;
        autoDrag.moved = false;
        autoDrag.point = -1;
        autoDrag.lastDrawTime = time;
        autoDrag.lastDrawX = e.position.x;
        autoDrag.drawnPoints = 1;
        repaint();
        return true;
    }

    if (index < 0)
    {
        auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (e.position.x)));

        if (! e.mods.isCommandDown())
            time = viewState.snap (time);

        index = Automation::addPoint (p, time.inSeconds(), autoYToValue (p, e.position.y, hit.area));
        autoDrag.created = true;
    }

    auto& curve = p.getCurve();
    autoDrag.trackID = hit.track->itemID;
    autoDrag.key = Automation::keyFor (p);
    autoDrag.point = index;
    autoDrag.active = index >= 0;
    autoDrag.moved = false;
    autoDrag.minTime = index > 0 ? curve.getPointTime (index - 1).inSeconds() : 0.0;
    autoDrag.maxTime = index < curve.getNumPoints() - 1 ? curve.getPointTime (index + 1).inSeconds() : 1.0e9;

    if (index >= 0)
    {
        autoDrag.startTime = curve.getPointTime (index).inSeconds();
        autoDrag.startNorm = p.valueRange.convertTo0to1 (curve.getPointValue (index));
        autoDrag.startY = e.position.y;
    }

    repaint();
    return true;
}

void ArrangeCanvas::showAutomationMenu (const AutoHit& hit, int point, juce::Point<float> pos)
{
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (hit.track);
    const auto key = Automation::keyFor (*hit.param);
    auto& curve = hit.param->getCurve();
    const double time = juce::jmax (0.0, viewState.xToTime (pos.x));
    const float value = autoYToValue (*hit.param, pos.y, hit.area);
    auto sp = juce::Component::SafePointer<ArrangeCanvas> (this);

    juce::PopupMenu m;
    m.addSectionHeader (Automation::getDisplayName (*hit.param));

    if (point >= 0)
    {
        const float v = curve.getPointValue (point);
        const auto name = Automation::getDisplayName (*hit.param);

        m.addItem ("Taper la valeur du point ("_fr + Automation::formatValue (*hit.param, v) + ")...", [t, key, point, name, v]
        {
            auto* param = Automation::findByKey (*t, key);

            if (param == nullptr)
                return;

            const bool isVolume = param->paramID == "volume" && dynamic_cast<te::VolumeAndPanPlugin*> (param->getPlugin()) != nullptr;
            const auto initial = isVolume ? juce::String (Mixer::faderPositionToDb (v), 1).replaceCharacter ('.', ',')
                                          : param->valueToString (v);

            askForText (name, isVolume ? "Valeur du point en dB :"_fr : "Valeur du point :"_fr, initial, "OK", [t, key, point, isVolume] (juce::String text)
            {
                auto* prm = Automation::findByKey (*t, key);

                if (prm == nullptr || ! juce::isPositiveAndBelow (point, prm->getCurve().getNumPoints()))
                    return;

                const auto clean = text.replaceCharacter (',', '.').trim();
                float nv = isVolume ? Mixer::dbToFaderPosition (juce::jlimit (-100.0f, 6.0f, clean.retainCharacters ("+-.0123456789").getFloatValue()))
                                    : prm->stringToValue (clean);

                if (! std::isfinite (nv))
                    return;

                t->edit.getUndoManager().beginNewTransaction ("Automation : "_fr + Automation::getDisplayName (*prm));
                Automation::movePoint (*prm, point, prm->getCurve().getPointTime (point).inSeconds(), nv);
            });
        });

        m.addItem ("Supprimer le point", [t, key, point]
        {
            if (auto* param = Automation::findByKey (*t, key))
            {
                t->edit.getUndoManager().beginNewTransaction ("Supprimer un point d'automation");
                Automation::removePoint (*param, point);
            }
        });
    }
    else
    {
        m.addItem ("Ajouter un point ici ("_fr + Automation::formatValue (*hit.param, value) + ")", [t, key, time, value, sp]
        {
            if (auto* param = Automation::findByKey (*t, key))
            {
                t->edit.getUndoManager().beginNewTransaction ("Automation : "_fr + Automation::getDisplayName (*param));
                Automation::addPoint (*param, sp != nullptr ? sp->viewState.snap (te::TimePosition::fromSeconds (time)).inSeconds() : time, value);
            }
        });
    }

    auto* vs = &viewState;
    m.addItem ("Effacer toute la courbe ("_fr + juce::String (curve.getNumPoints()) + " points)...", curve.getNumPoints() > 0, false, [t, key, vs]
    {
        AutomationActions::askClearCurve (*vs, *t, key);
    });
    m.addItem (Automation::isCurveOn (*hit.param) ? "Couper cette courbe, sans l'effacer" : "Rallumer cette courbe",
               curve.getNumPoints() > 0, false, [t, key, vs] { AutomationActions::toggleCurve (*vs, *t, key); });

    m.addSeparator();
    juce::PopupMenu modes;
    const auto current = Automation::getMode (*hit.track);

    for (auto mode : Automation::getModes())
        modes.addItem (Automation::getModeName (mode), true, mode == current, [t, mode] { Automation::setMode (*t, mode); });

    m.addSubMenu ("Mode d'automation de la piste : "_fr + Automation::getModeName (current), modes);
    m.addSubMenu ("Automation de la piste", AutomationActions::createTrackMenu (viewState, *hit.track));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

bool ArrangeCanvas::laneHitTest (const std::vector<EditViewState::Row>& rows, juce::Point<float> p, te::AudioTrack*& track, int& lane) const
{
    auto* row = rowAt (rows, p.y);

    if (row == nullptr || row->numLanes == 0)
        return false;

    const float lanesTop = (float) (row->y - viewState.scrollY + row->mainHeight);

    if (p.y < lanesTop)
        return false;

    const auto shown = Lanes::getShownLanes (*row->track);
    const int k = juce::jlimit (0, row->numLanes - 1, (int) ((p.y - lanesTop) / (float) viewState.laneHeight));

    if (k >= shown.size())
        return false;

    lane = shown[k];
    track = row->track;
    return true;
}

void ArrangeCanvas::mouseDrag (const juce::MouseEvent& e)
{
    if (autoDrag.active && autoDrag.draw)
    {
        auto* track = te::findAudioTrackForID (edit, autoDrag.trackID);
        auto* param = track != nullptr ? Automation::findByKey (*track, autoDrag.key) : nullptr;
        AutoHit hit;

        if (param != nullptr)
            for (auto& row : viewState.getRows())
                if (row.track == track)
                {
                    const int k = Automation::getLanes (*track).indexOf (param);
                    const float top = (float) (row.y - viewState.scrollY + row.autoTop + k * viewState.autoLaneHeight);
                    hit = { track, param, k, { 0.0f, top, (float) getWidth(), (float) viewState.autoLaneHeight } };
                }

        // Un point tous les 6 pixels : assez pour suivre la main, pas trop pour garder la courbe légère
        if (hit.param != nullptr && hit.lane >= 0 && std::abs (e.position.x - autoDrag.lastDrawX) >= 6.0f)
        {
            const double time = juce::jmax (0.0, viewState.xToTime (e.position.x));
            Automation::drawTo (*param, autoDrag.lastDrawTime, time, autoYToValue (*param, e.position.y, hit.area));
            autoDrag.lastDrawTime = time;
            autoDrag.lastDrawX = e.position.x;
            autoDrag.moved = true;
            ++autoDrag.drawnPoints;
            repaint();
        }

        return;
    }

    if (autoDrag.active)
    {
        auto* track = te::findAudioTrackForID (edit, autoDrag.trackID);
        auto* param = track != nullptr ? Automation::findByKey (*track, autoDrag.key) : nullptr;

        if (param == nullptr || ! juce::isPositiveAndBelow (autoDrag.point, param->getCurve().getNumPoints()))
        {
            autoDrag.active = false;
            autoDrag.inhibitor.reset();
            return;
        }

        if (! autoDrag.moved && e.getDistanceFromDragStart() < 3)
            return;

        autoDrag.moved = true;

        // Le couloir de ce paramètre (pour la valeur)
        const auto rows = viewState.getRows();
        AutoHit hit;

        for (auto& row : rows)
        {
            if (row.track == track)
            {
                const auto lanes = Automation::getLanes (*track);
                const int k = lanes.indexOf (param);
                const float top = (float) (row.y - viewState.scrollY + row.autoTop + k * viewState.autoLaneHeight);
                hit = { track, param, k, { 0.0f, top, (float) getWidth(), (float) viewState.autoLaneHeight } };
            }
        }

        if (hit.param == nullptr || hit.lane < 0)
            return;

        auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (e.position.x)));

        if (! e.mods.isCommandDown())
            time = viewState.snap (time);

        const double t = juce::jlimit (autoDrag.minTime, juce::jmax (autoDrag.minTime, autoDrag.maxTime), time.inSeconds());

        if (e.mods.isShiftDown())
        {
            // Réglage fin : le point garde sa place, la valeur bouge dix fois moins vite que la souris
            const auto curveArea = getAutoCurveArea (hit.area);
            const float norm = juce::jlimit (0.0f, 1.0f, autoDrag.startNorm - (e.position.y - autoDrag.startY) / juce::jmax (1.0f, curveArea.getHeight()) * 0.1f);
            autoDrag.point = Automation::movePoint (*param, autoDrag.point, autoDrag.startTime, param->valueRange.convertFrom0to1 (norm));
        }
        else
        {
            autoDrag.point = Automation::movePoint (*param, autoDrag.point, t, autoYToValue (*param, e.position.y, hit.area));
        }

        repaint();
        return;
    }

    if (laneDrag.active)
    {
        laneDrag.endX = (float) e.x;
        repaint();
        return;
    }

    if (clipDrag.lasso)
    {
        clipDrag.current = e.position;
        clipDrag.moved = clipDrag.moved || e.position.getDistanceFrom (clipDrag.start) > 3.0f;
        repaint();
        return;
    }

    if (clipDrag.clip == nullptr || clipDrag.zone == ClipZone::none)
        return;

    clipDrag.current = e.position;

    if (! clipDrag.moved && e.position.getDistanceFrom (clipDrag.start) < 3.0f)
        return;

    clipDrag.moved = true;
    auto& c = *clipDrag.clip;
    const double t = viewState.xToTime (e.position.x);
    auto snapped = [this] (double sec) { return viewState.snap (te::TimePosition::fromSeconds (juce::jmax (0.0, sec))).inSeconds(); };

    switch (clipDrag.zone)
    {
        case ClipZone::body:
        {
            // On cale le début du clip sur la grille ; Alt (Option) en glissant : copie
            clipDrag.delta = snapped (clipDrag.origStart + (t - clipDrag.clickTime)) - clipDrag.origStart;
            clipDrag.copy = e.mods.isAltDown();
            auto rows = viewState.getRows();
            clipDrag.toNewTrack = false;

            if (auto row = rowAt (rows, e.position.y))
            {
                if (row->track != nullptr && Tracks::canHoldClips (*row->track))
                    clipDrag.trackDelta = ClipEdit::trackDeltaBetween (edit, ClipEdit::getTrack (c), row->track);
            }
            else if (! rows.empty() && e.position.y >= (float) (rows.back().y + rows.back().height - viewState.scrollY)
                      && ClipEdit::getTrack (c) != nullptr)
            {
                // Sous la dernière piste : la prise partira sur une nouvelle piste à elle
                clipDrag.toNewTrack = true;
                clipDrag.trackDelta = 0;
            }

            break;
        }

        case ClipZone::trimStart:
        case ClipZone::trimEnd:
        {
            const auto limits = ClipEdit::getTrimLimits (c);
            const double v = snapped (t);

            if (clipDrag.zone == ClipZone::trimStart)
                clipDrag.trimTime = juce::jlimit (juce::jmin (limits.getStart().inSeconds(), clipDrag.origEnd - 0.01), clipDrag.origEnd - 0.01, v);
            else
                clipDrag.trimTime = juce::jlimit (clipDrag.origStart + 0.01, juce::jmax (clipDrag.origStart + 0.01, limits.getEnd().inSeconds()), v);

            break;
        }

        case ClipZone::fadeIn:
            ClipEdit::setFadeIn (c, juce::jmax (0.0, t - clipDrag.origStart));
            break;

        case ClipZone::fadeOut:
            ClipEdit::setFadeOut (c, juce::jmax (0.0, clipDrag.origEnd - t));
            break;

        case ClipZone::gain:
        {
            const float step = e.mods.isShiftDown() ? 0.05f : 0.25f;
            ClipEdit::setGainDb (c, clipDrag.origGain - (e.position.y - clipDrag.start.y) * step);

            if (viewState.showMessage)
                viewState.showMessage ("Volume du clip : "_fr + ClipEdit::formatGain (ClipEdit::getGainDb (c)) + "   (Maj en glissant : plus fin)");

            break;
        }

        case ClipZone::none:
        default:
            break;
    }

    repaint();
}

void ArrangeCanvas::finishClipDrag (const juce::MouseEvent&)
{
    auto d = clipDrag;
    clipDrag = {};
    auto say = [this] (const juce::String& m) { if (viewState.showMessage) viewState.showMessage (m); };

    // Cadre de sélection : tous les clips joués qu'il touche
    if (d.lasso)
    {
        if (d.moved)
        {
            auto area = juce::Rectangle<float> (d.start, d.current);

            for (auto& row : viewState.getRows())
            {
                if (row.track == nullptr || row.compact)
                    continue;

                for (auto c : row.track->getClips())
                    if (! c->isMuted() && ClipEdit::isEditable (*c) && getClipBounds (*c, row).intersects (area))
                        viewState.selectionManager.addToSelection (c);
            }
        }

        repaint();
        return;
    }

    if (d.deselectOnClick && ! d.moved && d.clip != nullptr)
    {
        viewState.selectionManager.deselect (d.clip.get());
        repaint();
        return;
    }

    if (d.clip == nullptr || d.clip->getParent() == nullptr)
    {
        repaint();
        return;
    }

    auto& c = *d.clip;

    if (! d.moved)
    {
        // Alt (Option) + clic : scinder le clip à cet endroit, comme les ciseaux de Cubase
        if (d.altClick && d.zone == ClipZone::body)
        {
            const auto time = viewState.snap (te::TimePosition::fromSeconds (d.clickTime));
            edit.getUndoManager().beginNewTransaction ("Scinder");
            auto rights = ClipEdit::split ({ &c }, time);

            if (! rights.isEmpty())
            {
                viewState.selectionManager.selectOnly (rights.getFirst());
                say ("Clip scindé à "_fr + EditHelpers::formatBarsBeats (edit, time) + ". " + undoKeys() + " pour annuler.");
            }
        }

        repaint();
        return;
    }

    switch (d.zone)
    {
        case ClipZone::body:
        {
            // Lâchée dans la zone vide sous les pistes : une nouvelle piste indépendante avec cette prise
            if (d.toNewTrack)
            {
                sendTakeToNewTrack (c, d.delta);
                break;
            }

            if (std::abs (d.delta) < 1.0e-6 && d.trackDelta == 0)
                break;

            juce::Array<te::Clip*> clips;

            for (auto x : d.clips)
                if (x->getParent() != nullptr)
                    clips.add (x);

            if (clips.isEmpty())
                clips.add (&c);

            edit.getUndoManager().beginNewTransaction (d.copy ? "Copier les clips" : "Déplacer les clips"_fr);
            auto result = ClipEdit::move (edit, clips, te::TimeDuration::fromSeconds (d.delta), d.trackDelta, d.copy);
            viewState.selectionManager.deselectAll();

            for (auto x : result)
                viewState.selectionManager.addToSelection (x);

            if (! result.isEmpty())
            {
                auto dest = ClipEdit::getTrack (*result.getFirst());
                say ((d.copy ? "Copié à "_fr : "Déplacé à "_fr) + EditHelpers::formatBarsBeats (edit, result.getFirst()->getPosition().getStart())
                     + (d.trackDelta != 0 && dest != nullptr ? " sur " + dest->getName() : juce::String())
                     + ". " + undoKeys() + " pour annuler.");
            }

            break;
        }

        case ClipZone::trimStart:
        case ClipZone::trimEnd:
        {
            edit.getUndoManager().beginNewTransaction ("Rallonger / raccourcir le clip");
            const auto time = te::TimePosition::fromSeconds (d.trimTime);

            if (d.zone == ClipZone::trimStart ? ClipEdit::trimStart (c, time) : ClipEdit::trimEnd (c, time))
                say ((d.zone == ClipZone::trimStart ? "Début du clip à "_fr : "Fin du clip à "_fr) + EditHelpers::formatBarsBeats (edit, time) + ".");

            break;
        }

        case ClipZone::fadeIn:
            say ("Fondu d'entrée : "_fr + juce::String (juce::roundToInt (ClipEdit::getFadeIn (c) * 1000.0)) + " ms. Clic droit sur le clip pour choisir sa forme."_fr);
            break;

        case ClipZone::fadeOut:
            say ("Fondu de sortie : "_fr + juce::String (juce::roundToInt (ClipEdit::getFadeOut (c) * 1000.0)) + " ms. Clic droit sur le clip pour choisir sa forme."_fr);
            break;

        case ClipZone::gain:
            say ("Volume du clip : "_fr + ClipEdit::formatGain (ClipEdit::getGainDb (c)) + ".");
            break;

        case ClipZone::none:
        default:
            break;
    }

    repaint();
}

void ArrangeCanvas::mouseMove (const juce::MouseEvent& e)
{
    // Couloir d'automation : le point survolé grossit et montre sa valeur
    {
        AutoHit hit;

        if (autoHitTest (viewState.getRows(), e.position, hit))
        {
            const int index = findAutoPoint (hit, e.position);
            const auto key = Automation::keyFor (*hit.param);

            if (index != autoHoverPoint || key != autoHoverKey || hit.track->itemID != autoHoverTrack)
            {
                autoHoverPoint = index;
                autoHoverKey = key;
                autoHoverTrack = hit.track->itemID;
                repaint();
            }

            setMouseCursor (index >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);

            if (hoverClipID.isValid())
            {
                hoverClipID = {};
                repaint();
            }

            return;
        }

        if (autoHoverPoint >= 0 || autoHoverKey.isNotEmpty())
        {
            autoHoverPoint = -1;
            autoHoverKey = {};
            autoHoverTrack = {};
            repaint();
        }
    }

    juce::Rectangle<float> r;
    auto c = clipAt (e.position, &r);
    const auto zone = c != nullptr ? getClipZone (*c, r, e.position) : ClipZone::none;

    switch (zone)
    {
        case ClipZone::trimStart:
        case ClipZone::trimEnd:
        case ClipZone::fadeIn:
        case ClipZone::fadeOut:  setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
        case ClipZone::gain:     setMouseCursor (juce::MouseCursor::UpDownResizeCursor); break;
        case ClipZone::body:
        case ClipZone::none:
        default:                 setMouseCursor (juce::MouseCursor::NormalCursor); break;
    }

    const auto id = c != nullptr ? c->itemID : te::EditItemID();

    if (id != hoverClipID)
    {
        hoverClipID = id;
        repaint();
    }
}

void ArrangeCanvas::mouseExit (const juce::MouseEvent&)
{
    if (autoHoverPoint >= 0)
    {
        autoHoverPoint = -1;
        autoHoverKey = {};
        repaint();
    }

    if (hoverClipID.isValid())
    {
        hoverClipID = {};
        repaint();
    }
}

te::Clip* ArrangeCanvas::clipAt (juce::Point<float> p, juce::Rectangle<float>* bounds) const
{
    auto rows = viewState.getRows();
    auto* row = rowAt (rows, p.y);

    if (row == nullptr || row->compact || row->track == nullptr)
        return nullptr;

    if (p.y >= (float) (row->y - viewState.scrollY + row->mainHeight))
        return nullptr;   // dans les couloirs de prises

    auto& clips = row->track->getClips();

    for (int i = clips.size(); --i >= 0;)
    {
        auto c = clips.getUnchecked (i);

        if (c->isMuted() || Lanes::isCrossfadeClip (*c))
            continue;

        auto r = getClipBounds (*c, *row);

        if (r.contains (p))
        {
            if (bounds != nullptr)
                *bounds = r;

            return c;
        }
    }

    return nullptr;
}

ArrangeCanvas::ClipZone ArrangeCanvas::getClipZone (te::Clip& c, juce::Rectangle<float> r, juce::Point<float> p) const
{
    if (! r.contains (p))
        return ClipZone::none;

    if (! ClipEdit::isEditable (c))
        return ClipZone::body;

    const float headerH = juce::jmin (16.0f, r.getHeight() * 0.3f);
    const float pps = (float) viewState.pixelsPerSecond;

    // En haut : poignées de fondu aux coins, poignée de volume au milieu
    if (p.y <= r.getY() + headerH + 10.0f && r.getWidth() >= 24.0f)
    {
        const float fadeInX = juce::jlimit (r.getX() + 4.0f, r.getRight() - 4.0f, r.getX() + (float) ClipEdit::getFadeIn (c) * pps);
        const float fadeOutX = juce::jlimit (r.getX() + 4.0f, r.getRight() - 4.0f, r.getRight() - (float) ClipEdit::getFadeOut (c) * pps);

        if (p.y >= r.getY() + headerH - 2.0f)
        {
            if (std::abs (p.x - fadeInX) <= 7.0f)    return ClipZone::fadeIn;
            if (std::abs (p.x - fadeOutX) <= 7.0f)   return ClipZone::fadeOut;

            if (r.getWidth() > 60.0f && std::abs (p.x - r.getCentreX()) <= 8.0f)
                return ClipZone::gain;
        }

        return ClipZone::body;
    }

    // Sur les bords : rallonger ou raccourcir
    if (r.getWidth() >= 18.0f)
    {
        if (p.x <= r.getX() + 6.0f)      return ClipZone::trimStart;
        if (p.x >= r.getRight() - 6.0f)  return ClipZone::trimEnd;
    }

    return ClipZone::body;
}

const EditViewState::Row* ArrangeCanvas::rowForTrack (const std::vector<EditViewState::Row>& rows, const te::Track* t) const
{
    for (auto& r : rows)
        if (r.item == t)
            return &r;

    return nullptr;
}

void ArrangeCanvas::paintEditPreview (juce::Graphics& g, const std::vector<EditViewState::Row>& rows)
{
    if (clipDrag.lasso)
    {
        if (clipDrag.moved)
        {
            auto area = juce::Rectangle<float> (clipDrag.start, clipDrag.current);
            g.setColour (Theme::gold.withAlpha (0.08f));
            g.fillRect (area);
            g.setColour (Theme::gold.withAlpha (0.7f));
            g.drawRect (area, 1.0f);
        }

        return;
    }

    if (clipDrag.clip == nullptr || ! clipDrag.moved)
        return;

    auto& c = *clipDrag.clip;

    if (clipDrag.zone == ClipZone::body && clipDrag.toNewTrack && ! rows.empty())
    {
        const auto pos = c.getPosition();
        const float x1 = viewState.timeToX (pos.getStart().inSeconds() + clipDrag.delta);
        const float x2 = viewState.timeToX (pos.getEnd().inSeconds() + clipDrag.delta);
        const float top = (float) (rows.back().y + rows.back().height - viewState.scrollY);
        auto lane = juce::Rectangle<float> (0.0f, top, (float) getWidth(), (float) viewState.trackHeight);
        g.setColour (Theme::gold.withAlpha (0.06f));
        g.fillRect (lane);
        g.setColour (Theme::gold.withAlpha (0.5f));
        g.drawHorizontalLine ((int) top, 0.0f, (float) getWidth());

        auto r = juce::Rectangle<float> (x1, top + 4.0f, juce::jmax (2.0f, x2 - x1), (float) viewState.trackHeight - 8.0f);
        g.setColour (Theme::gold.withAlpha (0.22f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.drawRoundedRectangle (r, 4.0f, 1.4f);

        const int take = Lanes::getTakeNumber (c);
        g.setColour (Theme::text);
        g.setFont (Theme::font (11.0f, true));
        g.drawText ("Nouvelle piste : "_fr + (take > 0 ? "Prise " + juce::String (take) : c.getName())
                      + " (elle quitte sa piste, les autres prises restent)",
                    juce::Rectangle<float> (r.getX() + 6.0f, r.getY() + 4.0f, juce::jmax (260.0f, r.getWidth()), 14.0f).toNearestInt(),
                    juce::Justification::centredLeft, false);
        return;
    }

    if (clipDrag.zone == ClipZone::body)
    {
        auto order = ClipEdit::getClipTracksInOrder (edit);

        for (auto x : clipDrag.clips)
        {
            auto src = ClipEdit::getTrack (*x);
            const int i = order.indexOf (src);
            auto dst = (i >= 0 && juce::isPositiveAndBelow (i + clipDrag.trackDelta, order.size())) ? order[i + clipDrag.trackDelta] : src;
            auto row = rowForTrack (rows, dst);

            if (row == nullptr || dst == nullptr)
                continue;

            const auto pos = x->getPosition();
            const float x1 = viewState.timeToX (pos.getStart().inSeconds() + clipDrag.delta);
            const float x2 = viewState.timeToX (pos.getEnd().inSeconds() + clipDrag.delta);
            auto r = juce::Rectangle<float> (x1, (float) (row->y - viewState.scrollY) + 3.0f, juce::jmax (2.0f, x2 - x1), (float) row->mainHeight - 6.0f);

            g.setColour (EditHelpers::getTrackColour (*dst).withAlpha (0.25f));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawRoundedRectangle (r, 4.0f, 1.4f);

            if (x == clipDrag.clip.get())
            {
                const auto label = EditHelpers::formatBarsBeats (edit, te::TimePosition::fromSeconds (juce::jmax (0.0, pos.getStart().inSeconds() + clipDrag.delta)))
                                 + (clipDrag.copy ? "  (copie)" : "");
                g.setColour (Theme::text);
                g.setFont (Theme::font (11.0f, true));
                g.drawText (label, juce::Rectangle<float> (r.getX() + 4.0f, r.getY() + r.getHeight() * 0.45f, 160.0f, 14.0f).toNearestInt(),
                            juce::Justification::centredLeft, false);
            }
        }
    }
    else if (clipDrag.zone == ClipZone::trimStart || clipDrag.zone == ClipZone::trimEnd)
    {
        auto row = rowForTrack (rows, ClipEdit::getTrack (c));

        if (row == nullptr)
            return;

        auto r = getClipBounds (c, *row);
        const float x = viewState.timeToX (clipDrag.trimTime);
        auto ghost = clipDrag.zone == ClipZone::trimStart ? r.withLeft (juce::jmin (x, r.getRight() - 2.0f))
                                                          : r.withRight (juce::jmax (x, r.getX() + 2.0f));
        g.setColour (Theme::gold.withAlpha (0.15f));
        g.fillRoundedRectangle (ghost, 4.0f);
        g.setColour (Theme::goldBright);
        g.drawRoundedRectangle (ghost, 4.0f, 1.5f);
        g.fillRect (juce::Rectangle<float> (x - 0.5f, ghost.getY(), 1.5f, ghost.getHeight()));
        g.setColour (Theme::text);
        g.setFont (Theme::font (11.0f, true));
        g.drawText (EditHelpers::formatBarsBeats (edit, te::TimePosition::fromSeconds (clipDrag.trimTime)),
                    juce::Rectangle<float> (x + 4.0f, ghost.getY() + ghost.getHeight() * 0.45f, 140.0f, 14.0f).toNearestInt(),
                    juce::Justification::centredLeft, false);
    }
}

//==============================================================================
// Fondus et volume des clips : les mêmes menus au clic droit et dans le menu Audio.
// `selected` donne les clips touchés au moment du clic ; `current` sert seulement à cocher la valeur actuelle.
juce::PopupMenu ArrangeCanvas::makeFadeMenu (std::function<juce::Array<te::Clip*>()> selected, te::Clip* shown, bool in)
{
    juce::PopupMenu f;
    const std::pair<const char*, double> lengths[] = { { "Aucun", 0.0 }, { "10 ms", 0.01 }, { "50 ms", 0.05 }, { "200 ms", 0.2 }, { "1 s", 1.0 } };

    for (auto& l : lengths)
    {
        const double secs = l.second;
        const double current = shown == nullptr ? -1.0 : (in ? ClipEdit::getFadeIn (*shown) : ClipEdit::getFadeOut (*shown));

        f.addItem (juce::PopupMenu::Item (l.first).setTicked (std::abs (current - secs) < 0.0005).setAction ([selected, in, secs]
        {
            auto list = selected();

            if (list.isEmpty())
                return;

            list.getFirst()->edit.getUndoManager().beginNewTransaction (in ? "Fondu d'entrée"_fr : "Fondu de sortie");

            for (auto c : list)
            {
                if (in)
                    ClipEdit::setFadeIn (*c, secs);
                else
                    ClipEdit::setFadeOut (*c, secs);
            }
        }));
    }

    f.addSeparator();
    f.addSectionHeader ("Forme");

    for (auto type : { te::AudioFadeCurve::linear, te::AudioFadeCurve::convex, te::AudioFadeCurve::concave, te::AudioFadeCurve::sCurve })
    {
        const auto current = shown == nullptr ? (te::AudioFadeCurve::Type) -1 : (in ? ClipEdit::getFadeInShape (*shown) : ClipEdit::getFadeOutShape (*shown));

        f.addItem (juce::PopupMenu::Item (ClipEdit::getShapeName (type)).setTicked (current == type).setAction ([selected, in, type]
        {
            auto list = selected();

            if (list.isEmpty())
                return;

            list.getFirst()->edit.getUndoManager().beginNewTransaction ("Forme du fondu");

            for (auto c : list)
            {
                if (in)
                    ClipEdit::setFadeInShape (*c, type);
                else
                    ClipEdit::setFadeOutShape (*c, type);
            }
        }));
    }

    return f;
}

juce::PopupMenu ArrangeCanvas::makeGainMenu (std::function<juce::Array<te::Clip*>()> selected, te::Clip* shown)
{
    juce::PopupMenu gain;
    const float currentGain = shown == nullptr ? 1000.0f : ClipEdit::getGainDb (*shown);

    for (float db : { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -12.0f })
    {
        gain.addItem (juce::PopupMenu::Item (ClipEdit::formatGain (db)).setTicked (std::abs (currentGain - db) < 0.05f).setAction ([selected, db]
        {
            auto list = selected();

            if (list.isEmpty())
                return;

            list.getFirst()->edit.getUndoManager().beginNewTransaction ("Volume du clip");

            for (auto c : list)
                ClipEdit::setGainDb (*c, db);
        }));
    }

    gain.addItem ("Autre valeur...", [selected]
    {
        auto now = selected();
        const float start = now.isEmpty() ? 0.0f : ClipEdit::getGainDb (*now.getFirst());

        askForText ("Volume du clip", "Volume en dB (de -60 à +24) :"_fr, juce::String (start, 1), "OK", [selected] (juce::String v)
        {
            auto list = selected();

            if (list.isEmpty())
                return;

            const float db = v.replaceCharacter (',', '.').retainCharacters ("+-.0123456789").getFloatValue();
            list.getFirst()->edit.getUndoManager().beginNewTransaction ("Volume du clip");

            for (auto c : list)
                ClipEdit::setGainDb (*c, db);
        });
    });

    gain.addSeparator();
    gain.addItem ("Normaliser (crête à -1 dB)"_fr, [] { runCommand (CommandIDs::normaliseClips); });
    return gain;
}

juce::PopupMenu ArrangeCanvas::showClipMenu (te::Clip& clicked, double timeAtMouse, bool show)
{
    te::Clip::Ptr clip (&clicked);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (ClipEdit::getTrack (clicked));
    juce::Component::SafePointer<ArrangeCanvas> sp (this);
    const int take = Lanes::getTakeNumber (clicked);
    const auto mouseTime = viewState.snap (te::TimePosition::fromSeconds (juce::jmax (0.0, timeAtMouse)));

    // Ce que touche le menu : les clips sélectionnés (dont celui-ci), sinon ce clip seul
    auto selected = [sp, clip]
    {
        juce::Array<te::Clip*> list;

        if (sp != nullptr)
            list = ClipEdit::getSelected (sp->viewState.selectionManager);

        if (! list.contains (clip.get()))
            list = { clip.get() };

        return list;
    };

    juce::PopupMenu m;
    m.addSectionHeader (take > 0 ? "Prise " + juce::String (take) : clicked.getName());

    // Envoyer cette prise sur une nouvelle piste (comme la glisser sous les pistes) ; choisir une autre prise ici
    if (t != nullptr && ! Lanes::isCrossfadeClip (clicked))
    {
        m.addItem ("Descendre sur une nouvelle piste (ou glisser la prise sous les pistes)", [sp, clip]
        {
            if (sp != nullptr && clip->getParent() != nullptr)
                sp->sendTakeToNewTrack (*clip);
        });

        if (getTakesUnder (*t, clicked).size() > 1)
            m.addItem ("Choisir la prise jouée ici (étiquette « prises » du clip)..."_fr, [sp, clip]
            {
                if (sp != nullptr && clip->getParent() != nullptr)
                    sp->showTakeMenu (*clip);
            });

        m.addSeparator();
    }

    if (t != nullptr && Lanes::hasLanes (*t))
    {
        m.addItem (viewState.isLanesOpen (*t) ? "Cacher les couloirs de prises" : "Afficher les couloirs de prises",
                   [sp, t] { if (sp != nullptr) sp->viewState.setLanesOpen (*t, ! sp->viewState.isLanesOpen (*t)); });
        m.addSeparator();
    }

    m.addItem ("Couper les silences... (Alt+S)", [sp, clip]
    {
        if (sp == nullptr || clip->getParent() == nullptr)
            return;

        if (! sp->viewState.selectionManager.isSelected (clip.get()))
            sp->viewState.selectionManager.selectOnly (clip.get());

        runCommand (CommandIDs::cutSilences);
    });
    m.addSeparator();

    m.addItem ("Scinder ici (Alt+clic)", [clip, mouseTime]
    {
        if (clip->getParent() == nullptr)
            return;

        clip->edit.getUndoManager().beginNewTransaction ("Scinder");
        ClipEdit::split ({ clip.get() }, mouseTime);
    });
    m.addItem ("Scinder au curseur (Alt+X)", [] { runCommand (CommandIDs::splitAtPlayhead); });
    m.addSeparator();
    m.addItem ("Copier (" + cmdKey ("C") + ")", [] { runCommand (CommandIDs::copyClips); });
    m.addItem ("Couper (" + cmdKey ("X") + ")", [] { runCommand (CommandIDs::cutClips); });
    m.addItem ("Dupliquer (" + cmdKey ("D") + ")", [] { runCommand (CommandIDs::duplicateClips); });
    m.addSeparator();

    // Accorder (V3) : l'éditeur de notes
    if (dynamic_cast<te::WaveAudioClip*> (&clicked) != nullptr)
    {
        m.addItem ("Accorder la prise... (Alt+A, double-clic)", [sp, clip]
        {
            if (sp == nullptr || clip->getParent() == nullptr)
                return;

            sp->viewState.selectionManager.selectOnly (clip.get());
            runCommand (CommandIDs::tuneClip);
        });

        if (Tuning::isTuned (clicked))
        {
            m.addItem ("Revenir à la prise d'origine (enlever l'accordage)"_fr, [sp, clip]
            {
                if (clip->getParent() == nullptr)
                    return;

                if (auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get()))
                {
                    clip->edit.getUndoManager().beginNewTransaction ("Revenir à la prise d'origine"_fr);
                    Tuning::revertToOriginal (*wc);

                    if (sp != nullptr)
                        sp->viewState.showMessage ("Le clip rejoue la prise d'origine (Cmd+Z pour remettre l'accordage)."_fr);
                }
            });
        }

        m.addSeparator();
    }

    // Aligner (V4) : caler ce clip (et les autres clips choisis) sur une autre piste, comme VocAlign
    if (dynamic_cast<te::WaveAudioClip*> (&clicked) != nullptr)
    {
        juce::PopupMenu alignMenu;
        const auto refs = Align::getReferenceTracks (clicked);
        auto* lead = VocalSession::findTrack (clicked.edit, VocalSession::Role::lead);

        for (auto* ref : refs)
        {
            te::Track::Ptr refPtr (ref);

            alignMenu.addItem ("Sur « "_fr + ref->getName() + " »"_fr + (ref == lead ? "   (le lead, Alt+L)" : ""), [sp, refPtr]
            {
                auto* reference = dynamic_cast<te::AudioTrack*> (refPtr.get());

                if (sp == nullptr || reference == nullptr)
                    return;

                juce::Array<te::WaveAudioClip*> clips;

                for (auto c : ClipEdit::getSelected (sp->viewState.selectionManager))
                    if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                        if (wc->getTrack() != reference)
                            clips.add (wc);

                juce::MouseCursor::showWaitCursor();
                const auto text = Align::alignClips (clips, *reference, Align::getStrength());
                juce::MouseCursor::hideWaitCursor();

                if (sp->viewState.showMessage)
                    sp->viewState.showMessage (text);
            });
        }

        if (refs.isEmpty())
            alignMenu.addItem ("Aucune autre piste n'a de son à cet endroit"_fr, false, false, nullptr);

        alignMenu.addSeparator();
        alignMenu.addSectionHeader ("Force de l'alignement");
        const int strength = juce::roundToInt (Align::getStrength() * 100.0f);

        for (int pct : { 100, 70, 50 })
            alignMenu.addItem (juce::String (pct) + " %" + (pct == 100 ? juce::String ("  (exactement)") : pct == 50 ? juce::String ("  (plus naturel)") : juce::String()),
                               true, strength == pct, [pct] { Align::setStrength ((float) pct * 0.01f); });

        m.addSubMenu ("Aligner sur une autre piste", alignMenu);

        // Nettoyer (V4) : les respirations des clips choisis
        juce::PopupMenu breathMenu;

        for (float db : { -6.0f, -12.0f, -18.0f, Clean::removeGainDb })
        {
            const auto label = db <= Clean::removeGainDb ? "Les enlever (presque coupées)"_fr
                                                         : "Les baisser de " + juce::String (juce::roundToInt (-db)) + " dB" + (db == -12.0f ? "   (Alt+B)" : "");

            breathMenu.addItem (label, [sp, db]
            {
                if (sp == nullptr)
                    return;

                juce::Array<te::WaveAudioClip*> clips;

                for (auto c : ClipEdit::getSelected (sp->viewState.selectionManager))
                    if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                        clips.add (wc);

                juce::MouseCursor::showWaitCursor();
                auto r = Clean::reduceBreaths (sp->viewState.edit, clips, db);
                juce::MouseCursor::hideWaitCursor();

                sp->viewState.selectionManager.deselectAll();

                for (auto c : r.breathClips)
                    sp->viewState.selectionManager.addToSelection (c);

                if (sp->viewState.showMessage)
                    sp->viewState.showMessage (r.message);
            });
        }

        m.addSubMenu ("Respirations", breathMenu);

        if (Align::isAligned (clicked))
        {
            m.addItem ("Annuler l'alignement (sur « "_fr + Align::getReferenceName (clicked) + " »)"_fr, ! Tuning::isTuned (clicked), false, [sp, clip]
            {
                if (clip->getParent() == nullptr)
                    return;

                if (auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get()))
                {
                    clip->edit.getUndoManager().beginNewTransaction ("Annuler l'alignement");
                    Align::removeAlignment (*wc);

                    if (sp != nullptr && sp->viewState.showMessage)
                        sp->viewState.showMessage ("Le clip rejoue la prise telle qu'elle était avant l'alignement."_fr);
                }
            });
        }

        m.addSeparator();
    }

    m.addSubMenu ("Fondu d'entrée"_fr, makeFadeMenu (selected, &clicked, true));
    m.addSubMenu ("Fondu de sortie", makeFadeMenu (selected, &clicked, false));
    m.addSubMenu ("Volume du clip", makeGainMenu (selected, &clicked));
    m.addSeparator();
    m.addItem ("Boucle sur ce clip (P)", [] { runCommand (CommandIDs::loopSelection); });
    m.addItem ("Supprimer", [selected]
    {
        auto list = selected();

        if (list.isEmpty())
            return;

        auto& e = list.getFirst()->edit;
        e.getUndoManager().beginNewTransaction ("Supprimer");
        Lanes::deleteClips (e, list);
    });

    if (show)
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());

    return m;
}

void ArrangeCanvas::mouseUp (const juce::MouseEvent& e)
{
    if (autoDrag.active)
    {
        if (autoDrag.draw && autoDrag.moved && viewState.showMessage)
            viewState.showMessage ("Courbe dessinée : "_fr + juce::String (autoDrag.drawnPoints) + " points (Alt+glisser dans le couloir). "
                                     "Cmd+Z pour annuler."_fr);

        autoDrag.active = false;
        autoDrag.draw = false;
        autoDrag.inhibitor.reset();
        repaint();
        return;
    }

    if (! laneDrag.active)
    {
        finishClipDrag (e);
        return;
    }

    laneDrag.active = false;
    auto track = te::findAudioTrackForID (edit, laneDrag.trackID);

    if (track == nullptr)
    {
        repaint();
        return;
    }

    const auto name = Lanes::getLaneName (*track, laneDrag.lane);

    if (std::abs ((float) e.x - laneDrag.startX) < 4.0f)
    {
        // Clic : garder le morceau de la prise sous la souris
        edit.getUndoManager().beginNewTransaction ("Garder un morceau");
        laneSelection = {};

        const auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (laneDrag.startX)));
        auto clicked = Lanes::getClipAt (*track, laneDrag.lane, time);
        const int take = clicked != nullptr ? Lanes::getTakeNumber (*clicked) : 0;

        if (Lanes::activateSegmentAt (*track, laneDrag.lane, time) && viewState.showMessage)
            viewState.showMessage ((take > 0 ? "Prise " + juce::String (take) : name) + " gardée pour ce morceau. Glisse sur un passage pour "
                                     "n'en garder qu'une partie, clic droit pour plus de choix."_fr);
    }
    else
    {
        // Glisser : garder seulement ce passage
        const auto t1 = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (juce::jmin (laneDrag.startX, (float) e.x))));
        const auto t2 = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (juce::jmax (laneDrag.startX, (float) e.x))));
        edit.getUndoManager().beginNewTransaction ("Garder un passage");
        laneSelection = { track->itemID, laneDrag.lane, { t1, t2 } };

        if (! Lanes::activateRange (*track, laneDrag.lane, { t1, t2 }))
        {
            if (viewState.showMessage)
                viewState.showMessage ("Pas de son dans ce couloir à cet endroit."_fr);
        }
        else if (viewState.showMessage)
        {
            auto clicked = Lanes::getClipAt (*track, laneDrag.lane, t1 + (t2 - t1) * 0.5);
            const int take = clicked != nullptr ? Lanes::getTakeNumber (*clicked) : 0;
            viewState.showMessage ((take > 0 ? "Prise " + juce::String (take) : name) + " gardée de "_fr + EditHelpers::formatBarsBeats (edit, t1)
                                     + " à "_fr + EditHelpers::formatBarsBeats (edit, t2)
                                     + ". Clic droit sur ce passage : l'écouter, le copier ou le déplacer vers une nouvelle piste..."_fr);
        }
    }

    viewState.notify();
    repaint();
}

void ArrangeCanvas::paintRecordings (juce::Graphics& g, const std::vector<EditViewState::Row>& rows)
{
    auto& transport = edit.getTransport();
    auto* epc = transport.getCurrentPlaybackContext();

    if (! transport.isRecording() || epc == nullptr)
        return;

    const auto now = epc->getUnloopedPosition();

    for (auto& row : rows)
    {
        if (row.compact)
            continue;

        for (auto idi : edit.getEditInputDevices().getDevicesForTargetTrack (*row.track))
        {
            if (! idi->isRecording (row.track->itemID))
                continue;

            const auto punchIn = idi->getPunchInTime (row.track->itemID);

            if (now <= punchIn)
                continue;   // décompte en cours : la prise n'a pas encore commencé

            auto& thumb = recordingThumbs[row.track->itemID];

            if (thumb == nullptr)
            {
                auto file = idi->getRecordingFile (row.track->itemID);

                if (file.exists())
                    thumb = edit.engine.getRecordingThumbnailManager().getThumbnailFor (file);
            }

            const auto loop = transport.getLoopRange();
            const auto bands = getRecordingBands (punchIn.inSeconds(), now.inSeconds(), epc->isLooping(),
                                                  loop.getStart().inSeconds(), loop.getEnd().inSeconds());

            const float y = (float) (row.y - viewState.scrollY);
            auto area = juce::Rectangle<float> (0.0f, y + 3.0f, 0.0f, (float) row.mainHeight - 6.0f);
            const int firstTake = Lanes::peekNextTakeNumber (*row.track);   // les passages deviendront Prise N, N+1...

            auto drawPass = [&] (juce::Rectangle<float> band, double from, double to, double source, const juce::String& label, bool live)
            {
                const float x1 = viewState.timeToX (from), x2 = viewState.timeToX (to);
                auto r = band.withX (x1).withWidth (juce::jmax (2.0f, x2 - x1));
                const auto colour = live ? Theme::record : Theme::record.withSaturation (0.35f);

                g.setColour (colour.withAlpha (live ? 0.25f : 0.18f));
                g.fillRoundedRectangle (r, 4.0f);

                auto header = r.removeFromTop (juce::jmin (16.0f, r.getHeight() * 0.3f));
                g.setColour (colour.withAlpha (live ? 0.85f : 0.6f));
                g.fillRoundedRectangle (header.withHeight (header.getHeight() + 4.0f), 4.0f);
                g.setColour (juce::Colours::white);
                g.setFont (Theme::font (11.0f, true));
                g.drawText (label, header.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);

                if (thumb != nullptr && thumb->thumb != nullptr && to > from && source >= 0.0)
                {
                    g.setColour (juce::Colours::white.withAlpha (live ? 0.85f : 0.6f));
                    thumb->thumb->drawChannels (g, r.reduced (0.0f, 2.0f).toNearestInt(), source, source + (to - from), 1.0f);
                }

                g.setColour (colour);
                g.drawRoundedRectangle (r.withTop (header.getY()).reduced (0.5f), 4.0f, live ? 1.4f : 1.0f);
            };

            const auto dot = juce::String::fromUTF8 ("\xe2\x97\x8f ");

            // En boucle, à partir du 2e passage : la prise qui vient de finir reste visible au-dessus de celle qu'on chante
            const bool split = bands.size() > 1;
            auto previous = split ? area.removeFromTop (area.getHeight() * 0.5f) : juce::Rectangle<float>();

            if (split)
                area.removeFromTop (1.0f);

            for (auto& b : bands)
            {
                const int takeNumber = firstTake + b.pass - 1;

                if (b.live)
                    drawPass (area, b.from, b.to, b.source,
                              dot + "Enregistrement" + (b.pass > 0 ? " - Prise " + juce::String (takeNumber) : juce::String()), true);
                else
                    drawPass (previous, b.from, b.to, b.source,
                              "Prise " + juce::String (takeNumber) + juce::String::fromUTF8 (" (termin\xc3\xa9" "e)"), false);
            }
        }
    }
}

std::vector<ArrangeCanvas::RecordingBand> ArrangeCanvas::getRecordingBands (double punchIn, double now, bool looping,
                                                                           double loopStart, double loopEnd)
{
    std::vector<RecordingBand> bands;

    if (now <= punchIn)
        return bands;

    const double length = loopEnd - loopStart;

    if (! looping || length <= 0.05)
    {
        bands.push_back ({ punchIn, now, 0.0, 0, true });
        return bands;
    }

    if (now <= loopEnd)
    {
        bands.push_back ({ punchIn, now, 0.0, 1, true });
        return bands;
    }

    // Une prise par passage : le passage en cours, et celui qui vient de finir (toute la boucle)
    const double sinceStart = now - loopStart;
    const int loopsDone = (int) std::floor (sinceStart / length);
    const double currentSource = loopStart + loopsDone * length - punchIn;

    bands.push_back ({ loopStart, loopEnd, currentSource - length, loopsDone, false });
    bands.push_back ({ loopStart, loopStart + (sinceStart - loopsDone * length), currentSource, loopsDone + 1, true });
    return bands;
}

void ArrangeCanvas::paintClip (juce::Graphics& g, te::Clip& c, juce::Rectangle<float> r, juce::Colour colour, bool selected)
{
    g.setColour (colour.withAlpha (selected ? 0.42f : 0.26f));
    g.fillRoundedRectangle (r, 4.0f);

    auto header = r.removeFromTop (juce::jmin (16.0f, r.getHeight() * 0.3f));
    g.setColour (colour.withAlpha (selected ? 0.95f : 0.75f));
    g.fillRoundedRectangle (header.withHeight (header.getHeight() + 4.0f), 4.0f);
    g.setColour (colour.withAlpha (selected ? 0.42f : 0.26f));
    g.fillRect (header.withTop (header.getBottom()).withHeight (4.0f));

    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.setFont (Theme::font (11.0f, true));
    auto label = c.getName();

    if (const int take = Lanes::getTakeNumber (c); take > 0)
        label = "Prise " + juce::String (take);

    // Volume du clip (s'il n'est pas à 0 dB), à droite de l'en-tête
    const float gainDb = ClipEdit::getGainDb (c);
    auto labelArea = header.reduced (6.0f, 0.0f);

    // Plusieurs prises à cet endroit : l'étiquette « ▾ 3 prises » (clic : choisir la prise, l'envoyer vers une nouvelle piste)
    if (auto badge = getTakeBadgeBounds (c, r.withTop (header.getY())); ! badge.isEmpty())
    {
        int count = 0;

        if (auto t = dynamic_cast<te::AudioTrack*> (ClipEdit::getTrack (c)))
            count = getTakesUnder (*t, c).size();

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (badge, 3.0f);
        g.setColour (Theme::text);
        g.setFont (Theme::font (10.5f, true));
        g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe ") + juce::String (count) + " prises", badge.toNearestInt(), juce::Justification::centred, false);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.setFont (Theme::font (11.0f, true));
        labelArea.setRight (juce::jmin (labelArea.getRight(), badge.getX() - 4.0f));
    }

    if (std::abs (gainDb) >= 0.05f && labelArea.getWidth() > 90.0f)
    {
        g.setFont (Theme::font (10.5f, true));
        g.drawText (ClipEdit::formatGain (gainDb), labelArea.removeFromRight (56.0f).toNearestInt(), juce::Justification::centredRight, false);
        g.setFont (Theme::font (11.0f, true));
    }

    // Clip accordé (éditeur de notes) ou aligné : une petite marque dans l'en-tête
    {
        juce::StringArray marks;

        if (Align::isAligned (c))
            marks.add ("alignée"_fr);

        if (Tuning::isTuned (c))
            marks.add ("accordée"_fr);

        const float markWidth = marks.size() > 1 ? 118.0f : 58.0f;

        if (! marks.isEmpty() && labelArea.getWidth() > markWidth + 52.0f)
        {
            g.setFont (Theme::font (10.5f, true));
            g.drawText (marks.joinIntoString (", "), labelArea.removeFromRight (markWidth).toNearestInt(), juce::Justification::centredRight, false);
            g.setFont (Theme::font (11.0f, true));
        }
    }

    g.drawText (label, labelArea.toNearestInt(), juce::Justification::centredLeft, true);

    if (auto wc = dynamic_cast<te::WaveAudioClip*> (&c))
        if (auto* track = ClipEdit::getTrack (c))
            paintWaveform (g, *wc, r.reduced (0.0f, 2.0f), EditHelpers::getWaveColour (*track));

    paintFades (g, c, r, selected || c.itemID == hoverClipID);

    g.setColour (selected ? juce::Colours::white.withAlpha (0.9f) : colour.withAlpha (0.9f));
    g.drawRoundedRectangle (r.withTop (header.getY()).reduced (0.5f), 4.0f, selected ? 1.6f : 1.0f);
}

/** Les fondus (zone assombrie au-dessus de la courbe) et les poignées : fondus en haut aux coins, volume en haut au milieu. */
void ArrangeCanvas::paintFades (juce::Graphics& g, te::Clip& c, juce::Rectangle<float> body, bool showHandles)
{
    const float pps = (float) viewState.pixelsPerSecond;
    const float fadeIn = (float) ClipEdit::getFadeIn (c) * pps, fadeOut = (float) ClipEdit::getFadeOut (c) * pps;
    const float top = body.getY(), bottom = body.getBottom(), h = body.getHeight();

    auto drawFade = [&] (bool in, float width, te::AudioFadeCurve::Type type)
    {
        if (width < 0.75f)
            return;

        width = juce::jmin (width, body.getWidth());
        juce::Path shade, curve;
        const int steps = juce::jlimit (4, 48, (int) width / 3);

        for (int i = 0; i <= steps; ++i)
        {
            const float a = (float) i / (float) steps;
            const float gain = ClipEdit::getFadeGain (type, a);
            const float x = in ? body.getX() + a * width : body.getRight() - a * width;
            const float y = bottom - gain * h;

            if (i == 0)
                curve.startNewSubPath (x, y);
            else
                curve.lineTo (x, y);
        }

        shade = curve;
        shade.lineTo (in ? body.getX() + width : body.getRight() - width, top);
        shade.lineTo (in ? body.getX() : body.getRight(), top);
        shade.closeSubPath();

        g.setColour (juce::Colours::black.withAlpha (0.38f));
        g.fillPath (shade);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.strokePath (curve, juce::PathStrokeType (1.2f));
    };

    drawFade (true, fadeIn, ClipEdit::getFadeInShape (c));
    drawFade (false, fadeOut, ClipEdit::getFadeOutShape (c));

    if (! showHandles || body.getWidth() < 24.0f)
        return;

    auto handle = [&] (float x, juce::Colour col)
    {
        auto hr = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ x, top + 4.5f });
        g.setColour (col);
        g.fillRect (hr);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawRect (hr, 1.0f);
    };

    handle (juce::jlimit (body.getX() + 4.0f, body.getRight() - 4.0f, body.getX() + fadeIn), juce::Colours::white);
    handle (juce::jlimit (body.getX() + 4.0f, body.getRight() - 4.0f, body.getRight() - fadeOut), juce::Colours::white);

    if (body.getWidth() > 60.0f)
    {
        juce::Path d;
        const float cx = body.getCentreX(), cy = top + 4.5f;
        d.addTriangle (cx - 5.0f, cy - 3.0f, cx + 5.0f, cy - 3.0f, cx, cy + 4.0f);
        g.setColour (Theme::goldBright);
        g.fillPath (d);
    }
}

te::SmartThumbnail* ArrangeCanvas::getThumbnail (te::WaveAudioClip& clip)
{
    te::AudioFile af (clip.getPlaybackFile());

    if (! af.isValid())
        return nullptr;

    auto& entry = thumbnails[clip.itemID];

    if (entry.thumb == nullptr)
    {
        entry.thumb = std::make_unique<te::SmartThumbnail> (edit.engine, af, *this, &edit);
        entry.file = af.getFile();
    }
    else if (entry.file != af.getFile())
    {
        entry.thumb->setNewFile (af);
        entry.file = af.getFile();
    }

    return entry.thumb.get();
}

void ArrangeCanvas::paintWaveform (juce::Graphics& g, te::WaveAudioClip& clip, juce::Rectangle<float> area, juce::Colour colour)
{
    if (area.getHeight() < 4.0f)
        return;

    auto visibleArea = area.getIntersection (g.getClipBounds().toFloat());

    if (visibleArea.getWidth() < 1.0f)
        return;

    // Notre dessin : vraie forme centrée, amplitude réelle, zoom vertical, fluide à tous les zooms
    {
        const auto pos = clip.getPosition();
        const double speed = juce::jmax (0.01, clip.getSpeedRatio());
        const double offset = pos.getOffset().inSeconds();
        const double clipStart = pos.getStart().inSeconds();
        Waveform::Request request;
        request.file = te::AudioFile (clip.getPlaybackFile()).getFile();
        request.sourceStart = juce::jmax (0.0, (viewState.xToTime (visibleArea.getX()) - clipStart + offset) * speed);
        request.sourceEnd = juce::jmax (request.sourceStart + 0.0001, (viewState.xToTime (visibleArea.getRight()) - clipStart + offset) * speed);
        request.gain = juce::Decibels::decibelsToGain (clip.getGainDB());
        request.verticalZoom = viewState.waveZoom;
        request.colour = colour;

        if (request.file.existsAsFile() && Waveform::draw (g, visibleArea.withY (area.getY()).withHeight (area.getHeight()), request))
            return;
    }

    // En attendant que les crêtes soient prêtes : l'aperçu du moteur
    auto* thumb = getThumbnail (clip);

    if (thumb == nullptr)
        return;

    if (thumb->isGeneratingProxy())
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.0f));
        g.drawText ("Préparation... "_fr + juce::String (juce::roundToInt (thumb->getProxyProgress() * 100.0f)) + " %",
                    area, juce::Justification::centred, false);
        return;
    }

    auto visible = area.getIntersection (g.getClipBounds().toFloat());

    if (visible.getWidth() < 1.0f)
        return;

    const auto pos = clip.getPosition();
    const double speed = juce::jmax (0.01, clip.getSpeedRatio());
    const double offset = pos.getOffset().inSeconds();
    const double clipStart = pos.getStart().inSeconds();
    const double t1 = viewState.xToTime (visible.getX());
    const double t2 = viewState.xToTime (visible.getRight());
    const double s1 = juce::jmax (0.0, (t1 - clipStart + offset) * speed);
    const double s2 = juce::jmax (s1 + 0.0001, (t2 - clipStart + offset) * speed);

    g.setColour (colour.withAlpha (0.92f));
    const float gain = juce::Decibels::decibelsToGain (clip.getGainDB());
    thumb->drawChannels (g, visible.withY (area.getY()).withHeight (area.getHeight()).toNearestInt(),
                         te::TimeRange (te::TimePosition::fromSeconds (s1), te::TimePosition::fromSeconds (s2)), gain);
}

/** Double-clic sur un clip de voix : l'éditeur de notes (comme l'éditeur d'échantillons de Cubase, où se trouve VariAudio). */
void ArrangeCanvas::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isAltDown())
        return;

    auto rows = viewState.getRows();

    // Double-clic sur un point d'automation : il s'en va
    {
        AutoHit hit;

        if (autoHitTest (rows, e.position, hit))
        {
            if (const int index = findAutoPoint (hit, e.position); index >= 0)
            {
                autoDrag.active = false;
                autoDrag.inhibitor.reset();
                edit.getUndoManager().beginNewTransaction ("Supprimer un point d'automation");
                Automation::removePoint (*hit.param, index);
                autoHoverPoint = -1;
                repaint();
            }

            return;
        }
    }

    te::AudioTrack* laneTrack = nullptr;
    int lane = -1;

    if (laneHitTest (rows, e.position, laneTrack, lane))
        return;

    auto* row = rowAt (rows, (float) e.y);

    if (row == nullptr || row->compact || row->track == nullptr)
        return;

    if (auto c = clipAt (e.position))
    {
        if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr)
        {
            clipDrag = {};
            viewState.selectionManager.selectOnly (c);
            runCommand (CommandIDs::tuneClip);
        }
    }
}

void ArrangeCanvas::mouseDown (const juce::MouseEvent& e)
{
    // Dans un couloir d'automation : poser, prendre ou supprimer un point
    if (automationMouseDown (e))
        return;

    auto rows = viewState.getRows();

    // Dans un couloir de prise : clic = garder ce morceau, glisser = garder seulement ce passage, clic droit = menu de la prise
    {
        te::AudioTrack* laneTrack = nullptr;
        int lane = -1;

        if (laneHitTest (rows, e.position, laneTrack, lane))
        {
            viewState.setSelectedTrack (laneTrack);
            viewState.selectionManager.deselectAll();

            if (e.mods.isPopupMenu())
            {
                laneDrag.active = false;
                const auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x)));
                auto clicked = Lanes::getClipAt (*laneTrack, lane, time);
                std::optional<te::TimeRange> passage;

                if (laneSelection.trackID == laneTrack->itemID && laneSelection.lane == lane
                     && time >= laneSelection.range.getStart() && time <= laneSelection.range.getEnd())
                    passage = laneSelection.range;
                else if (clicked != nullptr)
                    passage = clicked->getEditTimeRange();

                showLaneMenu (viewState, *laneTrack, lane, passage, clicked != nullptr ? Lanes::getTakeNumber (*clicked) : -1, *this);
                return;
            }

            laneDrag = { laneTrack->itemID, lane, (float) e.x, (float) e.x, true };
            return;
        }
    }

    auto* row = rowAt (rows, (float) e.y);

    if (row == nullptr)
    {
        viewState.selectionManager.deselectAll();

        // Clic droit dans la zone vide sous les pistes : créer des pistes
        if (e.mods.isPopupMenu())
            showEmptyAreaMenu();

        return;
    }

    viewState.setSelectedTrack (row->item);
    auto& sm = viewState.selectionManager;

    // Clic sur un clip (ce qui est joué) : sélectionner, puis glisser pour déplacer, rallonger, faire un fondu...
    if (! row->compact && row->track != nullptr)
    {
        juce::Rectangle<float> bounds;

        if (auto c = clipAt (e.position, &bounds))
        {
            if (e.mods.isPopupMenu())
            {
                if (! sm.isSelected (c))
                    sm.selectOnly (c);

                showClipMenu (*c, viewState.xToTime (e.position.x));
                repaint();
                return;
            }

            // L'étiquette « ▾ 3 prises » : choisir la prise jouée ici, sans ouvrir les couloirs
            if (getTakeBadgeBounds (*c, bounds).contains (e.position))
            {
                sm.selectOnly (c);
                showTakeMenu (*c);
                repaint();
                return;
            }

            // Un simple clic : ce clip seul (il bougera seul, jamais tous les blocs ensemble).
            // Maj/Cmd + clic : on ajoute au choix (ou on retire, si on lâche sans glisser) ; Maj/Cmd + glisser : tout le choix bouge.
            bool deselectOnClick = false;

            if (e.mods.isShiftDown() || e.mods.isCommandDown())
            {
                if (sm.isSelected (c))
                    deselectOnClick = true;
                else
                    sm.addToSelection (c);
            }
            else
            {
                sm.selectOnly (c);
            }

            clipDrag = {};
            clipDrag.deselectOnClick = deselectOnClick;
            clipDrag.clip = c;
            clipDrag.zone = getClipZone (*c, bounds, e.position);
            clipDrag.start = clipDrag.current = e.position;
            clipDrag.clickTime = viewState.xToTime (e.position.x);
            clipDrag.origStart = c->getPosition().getStart().inSeconds();
            clipDrag.origEnd = c->getPosition().getEnd().inSeconds();
            clipDrag.origGain = ClipEdit::getGainDb (*c);
            clipDrag.altClick = e.mods.isAltDown();
            clipDrag.trimTime = clipDrag.zone == ClipZone::trimStart ? clipDrag.origStart : clipDrag.origEnd;

            // Seuls les clips qu'on voit bougent : une prise qui ne joue pas (cachée dans son couloir) ne suit jamais
            for (auto s : ClipEdit::getSelected (sm))
                if (s == c || (! s->isMuted() && ! Lanes::isCrossfadeClip (*s)))
                    clipDrag.clips.add (s);

            if (clipDrag.zone == ClipZone::fadeIn || clipDrag.zone == ClipZone::fadeOut)
                edit.getUndoManager().beginNewTransaction ("Fondu");
            else if (clipDrag.zone == ClipZone::gain)
                edit.getUndoManager().beginNewTransaction ("Volume du clip");

            repaint();
            return;
        }

        // Clic dans la zone vide du beat : choisir le fichier
        if (VocalSession::getRole (*row->track) == VocalSession::Role::beat && row->track->getClips().isEmpty()
             && getEmptyBeatZone (*row).contains (e.position) && onImportBeatClicked)
        {
            onImportBeatClicked();
            return;
        }

        // Clic droit dans le vide d'une piste : coller ici
        if (e.mods.isPopupMenu() && Tracks::canHoldClips (*row->track))
        {
            juce::ReferenceCountedObjectPtr<te::AudioTrack> t (row->track);
            juce::Component::SafePointer<ArrangeCanvas> sp (this);
            const auto time = viewState.snap (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (e.position.x))));

            juce::PopupMenu m;
            m.addItem (juce::PopupMenu::Item ("Coller ici (" + cmdKey ("V") + ")").setEnabled (ClipEdit::canPaste (edit)).setAction ([sp, t, time]
            {
                if (sp == nullptr)
                    return;

                sp->edit.getUndoManager().beginNewTransaction ("Coller");
                auto pasted = ClipEdit::paste (sp->edit, *t, time);
                sp->viewState.selectionManager.deselectAll();

                for (auto c : pasted)
                    sp->viewState.selectionManager.addToSelection (c);
            }));
            m.addItem ("Tout sélectionner ("_fr + cmdKey ("A") + ")", [] { runCommand (CommandIDs::selectAllClips); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
    }

    // Dans le vide : on désélectionne, et glisser dessine un cadre pour sélectionner plusieurs clips
    if (! (e.mods.isShiftDown() || e.mods.isCommandDown()))
        sm.deselectAll();

    clipDrag = {};
    clipDrag.lasso = ! e.mods.isPopupMenu();
    clipDrag.start = clipDrag.current = e.position;
    repaint();
}

//==============================================================================
// Les prises, directement sur la piste
//==============================================================================
juce::Array<ArrangeCanvas::TakeAt> ArrangeCanvas::getTakesUnder (te::AudioTrack& t, te::Clip& c)
{
    juce::Array<TakeAt> takes;
    const auto range = c.getEditTimeRange();

    for (auto x : t.getClips())
    {
        if (Lanes::isCrossfadeClip (*x))
            continue;

        const auto overlap = x->getEditTimeRange().getIntersectionWith (range);

        if (overlap.getLength() < te::TimeDuration::fromSeconds (0.001))
            continue;

        const int lane = Lanes::getLane (*x), take = Lanes::getTakeNumber (*x);
        bool known = false;

        for (auto& k : takes)
            if (k.lane == lane && k.take == take)
                known = true;

        if (! known)
            takes.add ({ lane, take, x });
    }

    std::sort (takes.begin(), takes.end(), [] (const TakeAt& a, const TakeAt& b) { return a.lane < b.lane; });
    return takes;
}

juce::Rectangle<float> ArrangeCanvas::getTakeBadgeBounds (te::Clip& c, juce::Rectangle<float> r) const
{
    auto t = ClipEdit::getTrack (c);

    if (t == nullptr || c.isMuted() || Lanes::isCrossfadeClip (c) || ! Lanes::hasLanes (*t))
        return {};

    constexpr float width = 72.0f;

    if (r.getWidth() < width + 30.0f || getTakesUnder (*t, c).size() < 2)
        return {};

    const float header = juce::jmin (16.0f, r.getHeight() * 0.3f);
    const float h = juce::jmax (12.0f, header - 2.0f);
    return { r.getRight() - width - 3.0f, r.getY() + 1.0f, width, h };
}

void ArrangeCanvas::showTakeMenu (te::Clip& clicked)
{
    getTakeMenu (clicked).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

juce::PopupMenu ArrangeCanvas::getTakeMenu (te::Clip& clicked)
{
    auto t = ClipEdit::getTrack (clicked);

    if (t == nullptr)
        return {};

    juce::ReferenceCountedObjectPtr<te::AudioTrack> track (t);
    juce::Component::SafePointer<ArrangeCanvas> sp (this);
    const auto range = clicked.getEditTimeRange();
    const int currentLane = Lanes::getLane (clicked);
    const auto takes = getTakesUnder (*t, clicked);
    auto nameOf = [t] (const TakeAt& k) { return k.take > 0 ? "Prise " + juce::String (k.take) : Lanes::getLaneName (*t, k.lane); };

    juce::PopupMenu m;
    m.addSectionHeader ("Prises ici ("_fr + EditHelpers::formatBarsBeats (edit, range.getStart()) + " à "_fr
                          + EditHelpers::formatBarsBeats (edit, range.getEnd()) + ")");

    juce::PopupMenu send;

    for (auto& k : takes)
    {
        const auto name = nameOf (k);
        const int lane = k.lane;

        m.addItem (juce::PopupMenu::Item ("Jouer la "_fr + name + " ici").setTicked (lane == currentLane).setAction ([sp, track, lane, range, name]
        {
            if (sp == nullptr || te::findAudioTrackForID (track->edit, track->itemID) == nullptr)
                return;

            track->edit.getUndoManager().beginNewTransaction ("Choisir une prise");
            const bool ok = Lanes::activateRange (*track, lane, range);
            sp->viewState.selectionManager.deselectAll();

            // Le clip qu'on entend maintenant à cet endroit est sélectionné : on peut le glisser tout de suite
            for (auto c : track->getClips())
                if (! c->isMuted() && ! Lanes::isCrossfadeClip (*c) && Lanes::getLane (*c) == lane
                     && c->getEditTimeRange().overlaps (range))
                    sp->viewState.selectionManager.addToSelection (c);

            if (sp->viewState.showMessage)
                sp->viewState.showMessage (ok ? "On entend la "_fr + name + " ici. Glisse-la sous les pistes pour l'avoir sur une piste à elle. "_fr
                                                  + undoKeys() + " pour revenir."
                                              : "La "_fr + name + " n'a pas de son à cet endroit."_fr);

            sp->viewState.notify();
        }));

        te::Clip::Ptr keep (k.clip);
        send.addItem (name, [sp, keep]
        {
            if (sp != nullptr && keep->getParent() != nullptr)
                sp->sendTakeToNewTrack (*keep);
        });
    }

    m.addSeparator();
    m.addSubMenu ("Descendre une prise sur une nouvelle piste", send);
    m.addItem (viewState.isLanesOpen (*t) ? "Cacher les couloirs de prises" : "Afficher les couloirs de prises (facultatif)",
               [sp, track] { if (sp != nullptr) sp->viewState.setLanesOpen (*track, ! sp->viewState.isLanesOpen (*track)); });
    return m;
}

te::AudioTrack* ArrangeCanvas::sendTakeToNewTrack (te::Clip& c, double delta)
{
    auto t = ClipEdit::getTrack (c);

    if (t == nullptr || Lanes::isCrossfadeClip (c))
        return nullptr;

    const int lane = Lanes::getLane (c), take = Lanes::getTakeNumber (c);
    const auto takeName = take > 0 ? "Prise " + juce::String (take) : c.getName();

    // Déjà seule sur sa piste : on ne crée pas une piste de plus (aucune prise n'est multipliée)
    bool alone = true;

    for (auto x : t->getClips())
        if (! Lanes::isCrossfadeClip (*x) && (Lanes::getLane (*x) != lane || Lanes::getTakeNumber (*x) != take || (take <= 0 && x != &c)))
            alone = false;

    if (alone)
    {
        if (viewState.showMessage)
            viewState.showMessage ("« "_fr + takeName + " » est déjà seule sur sa piste « "_fr + t->getName()
                                     + " » : glisse-la à gauche ou à droite pour la déplacer."_fr);
        return nullptr;
    }

    // La prise choisie DESCEND : elle quitte la piste (rien n'est copié) ; les autres prises restent.
    // Une prise enregistrée part en entier ; un son importé (pas une prise) part seulement ce morceau-là.
    std::optional<te::TimeRange> passage;

    if (take <= 0)
        passage = c.getEditTimeRange();

    edit.getUndoManager().beginNewTransaction ("Descendre la prise sur une nouvelle piste"_fr);
    auto* nt = Lanes::sendToNewTrack (*t, lane, passage, true, take > 0 ? take : -1);

    if (nt == nullptr)
    {
        if (viewState.showMessage)
            viewState.showMessage ("Rien à envoyer à cet endroit."_fr);

        return nullptr;
    }

    juce::Array<te::Clip*> sent;

    for (auto x : nt->getClips())
        if (! Lanes::isCrossfadeClip (*x))
            sent.add (x);

    if (std::abs (delta) > 1.0e-6 && ! sent.isEmpty())
        sent = ClipEdit::move (edit, sent, te::TimeDuration::fromSeconds (delta), 0, false);

    // Tout dans cette seule action : un Cmd+Z annule bien la descente, pas un rangement invisible
    Lanes::sortClipsNow (*t);
    Lanes::sortClipsNow (*nt);

    viewState.selectionManager.deselectAll();

    for (auto x : sent)
        viewState.selectionManager.addToSelection (x);

    viewState.setSelectedTrack (nt);

    if (viewState.showMessage)
        viewState.showMessage ("« "_fr + takeName + " » est descendue sur sa propre piste, « "_fr + nt->getName() + " », juste sous « "_fr + t->getName()
                                 + " » : elle bouge maintenant seule. Les autres prises restent sur « "_fr + t->getName() + " ». "_fr
                                 + undoKeys() + " pour annuler.");

    viewState.notify();
    repaint();
    return nt;
}

void ArrangeCanvas::showEmptyAreaMenu()
{
    showCreateTracksMenu (viewState, *this);
}

juce::PopupMenu ArrangeCanvas::getEmptyAreaMenu()
{
    return getCreateTracksMenu (viewState, *this);
}

void TrackHeadersPanel::mouseDown (const juce::MouseEvent& e)
{
    // Clic droit dans la colonne des en-têtes, sous la dernière piste : créer des pistes
    if (e.mods.isPopupMenu())
        showCreateTracksMenu (viewState, *this);
}

//==============================================================================
// Aperçu de la coupe des silences (phase 2B) : ce qui serait enlevé est hachuré, la voix reste claire
//==============================================================================
void ArrangeCanvas::paintSilencePreview (juce::Graphics& g, const std::vector<EditViewState::Row>& rows)
{
    if (viewState.silencePreview.empty())
        return;

    for (auto& z : viewState.silencePreview)
    {
        auto c = te::findClipForID (edit, z.clip);

        if (c == nullptr || c->isMuted())
            continue;

        auto row = rowForTrack (rows, ClipEdit::getTrack (*c));

        if (row == nullptr)
            continue;

        const float x1 = viewState.timeToX (z.range.getStart());
        const float x2 = viewState.timeToX (z.range.getEnd());
        auto r = juce::Rectangle<float> (x1, (float) (row->y - viewState.scrollY) + 2.0f, juce::jmax (1.0f, x2 - x1), (float) row->mainHeight - 4.0f);

        if (r.getRight() < 0.0f || r.getX() > (float) getWidth())
            continue;

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRect (r);

        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (r.toNearestInt());
            g.setColour (Theme::record.withAlpha (0.45f));

            for (float x = r.getX() - r.getHeight(); x < r.getRight(); x += 8.0f)
                g.drawLine (x, r.getBottom(), x + r.getHeight(), r.getY(), 1.0f);
        }

        g.setColour (Theme::record.withAlpha (0.9f));
        g.fillRect (juce::Rectangle<float> (r.getX(), r.getY(), 1.5f, r.getHeight()));
        g.fillRect (juce::Rectangle<float> (r.getRight() - 1.5f, r.getY(), 1.5f, r.getHeight()));

        if (r.getWidth() > 46.0f)
        {
            g.setColour (Theme::text);
            g.setFont (Theme::font (10.5f, true));
            g.drawText ("coupé"_fr, r.toNearestInt(), juce::Justification::centred, false);
        }
    }
}

void ArrangeCanvas::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // Alt + molette : le zoom vertical des formes d'onde (la hauteur des pistes ne change pas)
    if (e.mods.isAltDown() && ! e.mods.isCommandDown())
    {
        const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;

        if (std::abs (d) > 0.0001f)
            viewState.setWaveZoom (viewState.waveZoom * std::pow (2.0f, juce::jlimit (-1.0f, 1.0f, d * 4.0f) * 0.5f));

        return;
    }

    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        viewState.zoom (w.deltaY > 0 ? 1.15 : 1.0 / 1.15, (float) e.x);
        return;
    }

    float dx = w.deltaX, dy = w.deltaY;

    if (e.mods.isShiftDown() && std::abs (dx) < 0.0001f)
        std::swap (dx, dy);

    if (std::abs (dx) > 0.0001f)
        viewState.setViewStart (viewState.viewStart - (double) dx * 300.0 / viewState.pixelsPerSecond);

    if (std::abs (dy) > 0.0001f)
        viewState.setScrollY (viewState.scrollY - juce::roundToInt (dy * 300.0f));
}

void ArrangeCanvas::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    viewState.zoom (scale, (float) e.x);
}

//==============================================================================
bool ArrangeCanvas::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (EditHelpers::isAudioFile (juce::File (f)))
            return true;

    return false;
}

void ArrangeCanvas::updateDropTarget (int x, int y)
{
    auto rows = viewState.getRows();
    auto* row = rowAt (rows, (float) y);
    dropTrack = nullptr;

    if (row != nullptr && ! row->compact && row->track != nullptr)
        dropTrack = row->track;

    if (dropTrack == nullptr)
        dropTrack = VocalSession::findTrack (edit, VocalSession::Role::beat);

    auto t = viewState.snapToBar (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) x))));
    dropX = viewState.timeToX (t);
    repaint();
}

void ArrangeCanvas::fileDragEnter (const juce::StringArray&, int x, int y)    { dragActive = true; updateDropTarget (x, y); }
void ArrangeCanvas::fileDragMove (const juce::StringArray&, int x, int y)     { dragActive = true; updateDropTarget (x, y); }

void ArrangeCanvas::fileDragExit (const juce::StringArray&)
{
    dragActive = false;
    dropTrack = nullptr;
    dropX = -1.0f;
    repaint();
}

void ArrangeCanvas::filesDropped (const juce::StringArray& files, int x, int y)
{
    updateDropTarget (x, y);
    auto track = dropTrack;
    auto t = viewState.snapToBar (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) x))));

    dragActive = false;
    dropTrack = nullptr;
    dropX = -1.0f;
    repaint();

    if (onFilesDropped)
        onFilesDropped (files, track, t);
}

//==============================================================================
void ArrangeCanvas::timerCallback()
{
    auto& transport = edit.getTransport();
    const float x = viewState.timeToX (transport.getPosition());

    // Automation en cours d'écriture : la courbe se dessine pendant qu'on bouge le réglage
    if (const bool recordingAuto = edit.getAutomationRecordManager().isRecordingAutomation(); recordingAuto || wasRecordingAutomation)
    {
        wasRecordingAutomation = recordingAuto;
        repaint();
    }

    // La page suit la tête de lecture pendant la lecture
    if (transport.isPlaying() && (x > (float) getWidth() - 20.0f || x < 0.0f))
    {
        viewState.setViewStart (transport.getPosition().inSeconds() - 40.0 / viewState.pixelsPerSecond);
        return;
    }

    if (transport.isRecording())
    {
        if (++recordingRepaintCounter % 2 == 0)
            repaint();
    }
    else if (! recordingThumbs.empty())
    {
        recordingThumbs.clear();
        repaint();
    }

    if (std::abs (x - lastPlayheadX) > 0.5f)
    {
        repaint (juce::Rectangle<int> ((int) lastPlayheadX - 2, 0, 5, getHeight()));
        repaint (juce::Rectangle<int> ((int) x - 2, 0, 5, getHeight()));
        lastPlayheadX = x;
    }

    // Formes d'onde encore en préparation : on redessine jusqu'à ce qu'elles soient prêtes
    bool generating = false;

    for (auto& [id, entry] : thumbnails)
        if (entry.thumb != nullptr && entry.thumb->isGeneratingProxy())
            generating = true;

    if (generating || thumbnailsNeedCheck)
    {
        thumbnailsNeedCheck = generating;
        repaint();
    }
}

//==============================================================================
// Fenêtre projet
//==============================================================================
ArrangeView::ArrangeView (te::Edit& e, te::SelectionManager& sm)
    : edit (e), viewState (e, sm)
{
    addAndMakeVisible (ruler);
    addAndMakeVisible (sections);
    addAndMakeVisible (snapButton);
    addAndMakeVisible (headers);
    addAndMakeVisible (canvas);
    addAndMakeVisible (hScroll);
    addAndMakeVisible (vScroll);
    addAndMakeVisible (zoomInButton);
    addAndMakeVisible (zoomOutButton);
    addAndMakeVisible (addTrackButton);

   #if JUCE_MAC
    addTrackButton.setTooltip ("Ajouter des pistes : audio mono ou stéréo, groupe, effet, dossier (Cmd+T)"_fr);
   #else
    addTrackButton.setTooltip ("Ajouter des pistes : audio mono ou stéréo, groupe, effet, dossier (Ctrl+T)"_fr);
   #endif
    addTrackButton.setFlat (true);
    addTrackButton.onClick = [] { runCommand (CommandIDs::addTrack); };

    snapButton.setTooltip ("Calage sur la grille (J) : les clips et les sections se placent sur les temps et les mesures"_fr);
    snapButton.setFlat (true);
    snapButton.setToggleState (viewState.snapEnabled, juce::dontSendNotification);
    snapButton.onClick = [] { runCommand (CommandIDs::toggleSnap); };

    zoomInButton.setTooltip ("Zoom avant (H)");
    zoomOutButton.setTooltip ("Zoom arrière (G)"_fr);
    zoomInButton.setFlat (true);
    zoomOutButton.setFlat (true);
    zoomInButton.onClick = [this] { viewState.zoom (1.5, viewState.timeToX (edit.getTransport().getPosition())); };
    zoomOutButton.onClick = [this] { viewState.zoom (1.0 / 1.5, viewState.timeToX (edit.getTransport().getPosition())); };

    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    viewState.addListener (this);
    edit.state.addListener (this);

    // La première piste voix est sélectionnée au départ
    if (auto lead = VocalSession::findTrack (edit, VocalSession::Role::lead))
        viewState.selectedTrackID = lead->itemID;
}

ArrangeView::~ArrangeView()
{
    edit.state.removeListener (this);
    viewState.removeListener (this);
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);

    // Coin en haut à gauche, au-dessus des en-têtes
    auto corner = juce::Rectangle<int> (0, 0, EditViewState::headerWidth, 30);
    g.setColour (Theme::surface2);
    g.fillRect (corner);
    g.setColour (Theme::border);
    g.fillRect (corner.removeFromBottom (1));
    g.setColour (Theme::textDim);
    g.setFont (Theme::captionFont());
    g.drawText ("PISTES", juce::Rectangle<int> (14, 0, 120, 30), juce::Justification::centredLeft, false);

    // Sous la règle : la bande des sections
    auto sectionsCorner = juce::Rectangle<int> (0, 30, EditViewState::headerWidth, sectionsHeight);
    g.setColour (Theme::surface1);
    g.fillRect (sectionsCorner);
    g.setColour (Theme::border);
    g.fillRect (sectionsCorner.removeFromBottom (1));
    g.setColour (Theme::textDim);
    g.setFont (Theme::captionFont());
    g.drawText ("SECTIONS", juce::Rectangle<int> (14, 30, 120, sectionsHeight), juce::Justification::centredLeft, false);
}

void ArrangeView::setSnapEnabled (bool shouldSnap)
{
    viewState.snapEnabled = shouldSnap;
    snapButton.setToggleState (shouldSnap, juce::dontSendNotification);
    viewState.notify();
}

void ArrangeView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (30);
    auto corner = top.removeFromLeft (EditViewState::headerWidth);
    zoomInButton.setBounds (corner.removeFromRight (34).reduced (4));
    zoomOutButton.setBounds (corner.removeFromRight (30).reduced (4));
    corner.removeFromLeft (70);
    addTrackButton.setBounds (corner.removeFromLeft (30).reduced (4));
    top.removeFromRight (10);
    ruler.setBounds (top);

    auto sectionsRow = r.removeFromTop (sectionsHeight);
    auto sectionsCorner = sectionsRow.removeFromLeft (EditViewState::headerWidth);
    snapButton.setBounds (sectionsCorner.removeFromRight (34).reduced (4, 1));
    sectionsRow.removeFromRight (10);
    sections.setBounds (sectionsRow);

    hScroll.setBounds (r.removeFromBottom (10).withTrimmedLeft (EditViewState::headerWidth).withTrimmedRight (10));
    vScroll.setBounds (r.removeFromRight (10));
    headers.setBounds (r.removeFromLeft (EditViewState::headerWidth));
    canvas.setBounds (r);

    updateScrollBars();
}

void ArrangeView::updateScrollBars()
{
    updatingScrollBars = true;

    const double visibleSeconds = canvas.getWidth() / viewState.pixelsPerSecond;
    const double end = juce::jmax (EditHelpers::getProjectEnd (edit).inSeconds() + visibleSeconds * 0.5,
                                   viewState.viewStart + visibleSeconds, 60.0);
    hScroll.setRangeLimits (0.0, end);
    hScroll.setCurrentRange (viewState.viewStart, visibleSeconds, juce::dontSendNotification);

    const int contentH = viewState.getContentHeight() + 40;
    vScroll.setRangeLimits (0.0, juce::jmax ((double) contentH, (double) canvas.getHeight()));
    vScroll.setCurrentRange ((double) viewState.scrollY, (double) canvas.getHeight(), juce::dontSendNotification);

    updatingScrollBars = false;
}

void ArrangeView::scrollBarMoved (juce::ScrollBar* bar, double newStart)
{
    if (updatingScrollBars)
        return;

    if (bar == &hScroll)
        viewState.setViewStart (newStart);
    else
        viewState.setScrollY (juce::roundToInt (newStart));
}

void ArrangeView::viewStateChanged()
{
    updateScrollBars();
}

void ArrangeView::zoomToFitProject()
{
    const double end = EditHelpers::getProjectEnd (edit).inSeconds();
    const double length = end > 1.0 ? end * 1.04 : 60.0;
    viewState.viewStart = 0.0;
    viewState.setPixelsPerSecond (juce::jmax (1.0, (canvas.getWidth() - 20) / length));
}

void ArrangeView::scrollToPlayhead()
{
    const double t = edit.getTransport().getPosition().inSeconds();
    const double visible = canvas.getWidth() / viewState.pixelsPerSecond;

    if (t < viewState.viewStart || t > viewState.viewStart + visible)
        viewState.setViewStart (t - visible * 0.1);
}

//==============================================================================
static bool isTrackTree (const juce::ValueTree& v)
{
    return v.hasType (te::IDs::TRACK) || v.hasType (te::IDs::FOLDERTRACK);
}

void ArrangeView::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    static const juce::Identifier collapsed ("docartCollapsed"), role ("docartRole"), stereo ("docartStereo");

    // Les réglages des effets (qui bougent sans arrêt quand une automation est jouée) ne changent pas le montage :
    // seuls les envois (bus) et l'activation comptent pour la fenêtre projet
    if (v.hasType (te::IDs::PLUGIN) && id != te::IDs::busNum && id != te::IDs::enabled)
        return;

    if (isTrackTree (v) && (id == te::IDs::name || id == te::IDs::colour || id == collapsed || id == role || id == stereo))
        tracksChanged = true;
    else
        contentChanged = true;

    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (isTrackTree (child))
        tracksChanged = true;

    contentChanged = true;
    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int)
{
    if (isTrackTree (child))
        tracksChanged = true;

    contentChanged = true;
    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildOrderChanged (juce::ValueTree&, int, int)
{
    tracksChanged = true;
    triggerAsyncUpdate();
}

void ArrangeView::handleAsyncUpdate()
{
    if (tracksChanged)
    {
        tracksChanged = false;
        headers.rebuild();
    }

    if (contentChanged)
    {
        contentChanged = false;
        Lanes::syncEngine (edit);   // le moteur audio suit toujours le montage des prises (même après Annuler / Rétablir)
        canvas.editContentChanged();
        ruler.repaint();
        sections.repaint();
        headers.resized();   // les couloirs de prises peuvent changer de taille
    }

    updateScrollBars();
}
