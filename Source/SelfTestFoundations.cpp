// =============================================================================
//  Tests automatiques de la phase 2A (--selftest, groupe « Fondations ») :
//    a) un projet neuf est vraiment vide (le modèle voix seulement sur demande),
//    b) les anciens projets s'ouvrent sans perte ni changement silencieux,
//    c) la hauteur de chaque piste (glisser le bord bas, tailles toutes prêtes, gardée dans la session),
//    d) les prises en boucle restent dans les couloirs de la piste : aucune piste créée toute seule,
//       déplacer une prise ne déplace jamais les autres, envoyer une prise vers une nouvelle piste sur demande.
// =============================================================================

#include "SelfTestKit.h"
#include "ClipEdit.h"

using namespace SelfTestKit;

namespace
{
    struct FoundationState
    {
        juce::File folder, emptyFile, templateFile, takesFile;
        te::EditItemID takesTrack;
        int lanesAfterLoop = 0;
    };

    int countTracksOfKind (te::Edit& edit, int& folders)
    {
        folders = 0;
        int audio = 0;

        for (auto t : te::getAllTracks (edit))
        {
            if (dynamic_cast<te::AudioTrack*> (t) != nullptr) ++audio;
            if (dynamic_cast<te::FolderTrack*> (t) != nullptr) ++folders;
        }

        return audio;
    }

    EditViewState* viewStateOf (MainComponent& mc)
    {
        if (auto av = mc.getArrangeView())
            return &av->getViewState();

        return nullptr;
    }

    TrackHeader* findHeader (MainComponent& mc, te::AudioTrack& t)
    {
        if (auto av = mc.getArrangeView())
            for (auto c : av->getHeaders().getChildren())
                if (auto h = dynamic_cast<TrackHeader*> (c))
                    if (&h->getTrack() == &t)
                        return h;

        return nullptr;
    }

    // Ce que contient vraiment le fichier enregistré (relu depuis le disque)
    void scanTree (const juce::ValueTree& v, const juce::Identifier& property, int& audioTracks, bool& hasProperty)
    {
        for (auto c : v)
        {
            if (c.hasType (te::IDs::TRACK))
                ++audioTracks;

            if (c.hasProperty (property))
                hasProperty = true;

            scanTree (c, property, audioTracks, hasProperty);
        }
    }

    int countAudioTracksInFile (te::Engine& engine, const juce::File& f)
    {
        int n = 0;
        bool unused = false;
        scanTree (te::loadEditFromFile (engine, f, te::ProjectItemID {}), "docartHeight", n, unused);
        return n;
    }

    // Le nombre de prises différentes rangées dans le fichier (une prise coupée en morceaux compte une fois)
    int countTakesInFile (te::Engine& engine, const juce::File& f)
    {
        std::set<int> takes;
        std::function<void (const juce::ValueTree&)> scan = [&] (const juce::ValueTree& v)
        {
            for (auto c : v)
            {
                if ((int) c.getProperty ("docartTake", 0) > 0 && ! (bool) c.getProperty ("docartXfade", false))
                    takes.insert ((int) c.getProperty ("docartTake"));

                scan (c);
            }
        };

        scan (te::loadEditFromFile (engine, f, te::ProjectItemID {}));
        return (int) takes.size();
    }

    bool fileHasProperty (te::Engine& engine, const juce::File& f, const juce::String& property)
    {
        int n = 0;
        bool found = false;
        scanTree (te::loadEditFromFile (engine, f, te::ProjectItemID {}), property, n, found);
        return found;
    }

    // Les prises d'une piste : numéro de prise -> où elle est (début, fin) et son point d'ancrage dans le fichier
    struct TakePlace
    {
        double start = 1.0e9, end = -1.0e9, anchor = 0.0;
        int pieces = 0;
        bool anchorsAgree = true;
    };

    std::map<int, TakePlace> takePlaces (te::AudioTrack& t)
    {
        std::map<int, TakePlace> places;

        for (auto c : t.getClips())
        {
            if (Lanes::isCrossfadeClip (*c) || Lanes::getTakeNumber (*c) <= 0)
                continue;

            auto& p = places[Lanes::getTakeNumber (*c)];
            const auto pos = c->getPosition();
            const double anchor = pos.getStart().inSeconds() - pos.getOffset().inSeconds();

            if (p.pieces > 0 && std::abs (p.anchor - anchor) > 0.0005)
                p.anchorsAgree = false;

            p.anchor = anchor;
            p.start = juce::jmin (p.start, pos.getStart().inSeconds());
            p.end = juce::jmax (p.end, pos.getEnd().inSeconds());
            ++p.pieces;
        }

        return places;
    }

    bool samePlace (const TakePlace& a, const TakePlace& b, double shift = 0.0)
    {
        return std::abs (a.start + shift - b.start) < 0.0005 && std::abs (a.end + shift - b.end) < 0.0005
                 && std::abs (a.anchor + shift - b.anchor) < 0.0005 && b.anchorsAgree;
    }

    te::Clip* firstPieceOfTake (te::AudioTrack& t, int take)
    {
        for (auto c : t.getClips())
            if (! Lanes::isCrossfadeClip (*c) && Lanes::getTakeNumber (*c) == take)
                return c;

        return nullptr;
    }

    // Les menus sont préparés sans être affichés : on déclenche l'article comme un clic
    const juce::PopupMenu::Item* findMenuItem (const juce::PopupMenu& m, const juce::String& start)
    {
        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.startsWith (start))
                return &it.getItem();

        return nullptr;
    }

    bool invokeMenuItem (const juce::PopupMenu& m, const juce::String& start)
    {
        if (auto item = findMenuItem (m, start))
            if (item->action != nullptr && item->isEnabled)
            {
                item->action();
                return true;
            }

        return false;
    }

    const EditViewState::Row* rowOf (EditViewState& vs, std::vector<EditViewState::Row>& rows, te::Track* t)
    {
        rows = vs.getRows();

        for (auto& r : rows)
            if (r.item == t)
                return &r;

        return nullptr;
    }

    // Un point dans le corps du clip joué d'une piste (sous l'en-tête et les poignées), à `seconds`
    juce::Point<float> clipBodyPoint (EditViewState& vs, te::AudioTrack& t, double seconds)
    {
        std::vector<EditViewState::Row> rows;

        if (auto r = rowOf (vs, rows, &t))
            return { vs.timeToX (seconds), (float) (r->y - vs.scrollY) + (float) r->mainHeight * 0.7f };

        return { -1000.0f, -1000.0f };
    }

    // Un point dans la zone vide, sous la dernière piste
    juce::Point<float> belowLastRow (EditViewState& vs, double seconds)
    {
        auto rows = vs.getRows();
        const float bottom = rows.empty() ? 0.0f : (float) (rows.back().y + rows.back().height - vs.scrollY);
        return { vs.timeToX (seconds), bottom + 30.0f };
    }

    te::Clip* heardClipAt (te::AudioTrack& t, double time)
    {
        for (auto c : t.getClips())
            if (! c->isMuted() && ! Lanes::isCrossfadeClip (*c) && time >= c->getPosition().getStart().inSeconds()
                 && time < c->getPosition().getEnd().inSeconds())
                return c;

        return nullptr;
    }

    // Un enregistrement en boucle comme le moteur le pose : un clip, la liste de ses passages (le dernier est celui du clip)
    te::Clip* layLoopRecording (te::AudioTrack& t, const juce::Array<juce::File>& passes, double startSeconds)
    {
        auto c = EditHelpers::insertAudioFile (t, passes.getLast(), te::TimePosition::fromSeconds (startSeconds));

        if (c != nullptr && passes.size() > 1)
            for (auto& f : passes)
                c->addTake (f);

        return c.get();
    }
}

void SelfTestKit::addFoundationTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = &mc;
    auto st = std::make_shared<FoundationState>();
    st->folder = outDir.getChildFile ("Fondations");
    st->folder.deleteRecursively();
    st->folder.createDirectory();

    //==============================================================================
    // a) Projet neuf vide
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        info ("--- Phase 2A, a) : un projet neuf est vide ---"_fr);

        auto& screen = sp->getStartScreenForTest();
        check (! screen.isVocalTemplateChosen(),
               "Écran d'accueil : « Projet vide (aucune piste) » est choisi par défaut"_fr);

        VocalSession::Settings s;      // les réglages par défaut : rien de demandé
        check (! s.vocalTemplate, "Réglages d'une nouvelle session : pas de modèle par défaut"_fr);
        s.name = "Projet vide";
        s.bpm = 104.0;
        s.keyRoot = 2;
        s.minor = false;

        const bool created = sp->createSessionForTest (s, st->folder);
        st->emptyFile = sp->getProjectFileForTest();
        check (created && st->emptyFile.existsAsFile(), "Projet vide créé et enregistré (.docart)"_fr);

        if (auto edit = sp->getEdit())
        {
            int folders = 0;
            const int audio = countTracksOfKind (*edit, folders);
            juce::StringArray plugins;

            for (auto p : te::getAllPlugins (*edit, false))
                plugins.add (p->getName());

            const bool noRouting = edit->getAuxBusName (0).isEmpty() && edit->getAuxBusName (1).isEmpty();
            check (audio == 0 && folders == 0, "Projet vide : aucune piste, aucun groupe (pistes : "_fr
                                                  + juce::String (audio) + ", dossiers : " + juce::String (folders) + ")");
            check (noRouting, "Projet vide : aucun retour d'effet créé (Reverb / Delay)"_fr);
            check (! plugins.joinIntoString ("|").containsIgnoreCase ("DOC ART")
                     && ! plugins.joinIntoString ("|").containsIgnoreCase ("Aux"),
                   "Projet vide : aucune chaîne d'effets ni envoi ajouté (plugins du projet : "_fr
                     + (plugins.isEmpty() ? juce::String ("aucun") : plugins.joinIntoString (", ")) + ")");
            check (std::abs (EditHelpers::getBpm (*edit) - 104.0) < 0.01 && VocalSession::getKeyRoot (*edit) == 2
                     && ! VocalSession::isMinor (*edit),
                   "Projet vide : le tempo (104) et la tonalité (Ré majeur) choisis sont gardés"_fr);
        }

        check (countAudioTracksInFile (sp->getEngine(), st->emptyFile) == 0, "Projet vide : le fichier enregistré ne contient aucune piste"_fr);

        // Enregistrer, fermer, rouvrir
        te::EditFileOperations (*sp->getEdit()).save (false, true, false);
        const bool reopened = sp->reopenSessionForTest();
        int folders = 0;
        const int audio = sp->getEdit() != nullptr ? countTracksOfKind (*sp->getEdit(), folders) : -1;
        check (reopened && audio == 0 && folders == 0 && sp->getEdit()->getAuxBusName (0).isEmpty()
                 && std::abs (EditHelpers::getBpm (*sp->getEdit()) - 104.0) < 0.01,
               "Projet vide enregistré puis rouvert : toujours vide, même tempo"_fr);

        // L'utilisateur ajoute lui-même une piste : seulement celle-là
        EditHelpers::addAudioTrack (*sp->getEdit(), nullptr, "Ma voix");
        check (te::getAudioTracks (*sp->getEdit()).size() == 1,
               "Projet vide : ajouter une piste à la main en ajoute une seule (aucune autre ne vient avec)"_fr);
        next();
    });

    //==============================================================================
    // b) Le modèle « Production vocale » seulement sur demande, et les anciens projets
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        info ("--- Phase 2A, b) : le modèle sur demande, les anciens projets ---"_fr);

        auto& screen = sp->getStartScreenForTest();
        screen.setVocalTemplateChosen (true);
        check (screen.isVocalTemplateChosen(), "Écran d'accueil : on peut choisir le modèle « Production vocale »"_fr);
        screen.setVocalTemplateChosen (false);

        VocalSession::Settings s;
        s.name = "Avec modele";
        s.vocalTemplate = true;
        const bool created = sp->createSessionForTest (s, st->folder);
        st->templateFile = sp->getProjectFileForTest();

        auto rolesOf = [] (te::Edit& edit)
        {
            juce::StringArray roles;

            for (auto t : VocalSession::getAllTracks (edit))
                roles.add (t->getName() + "=" + VocalSession::getRoleLabel (VocalSession::getRole (*t)));

            return roles.joinIntoString (", ");
        };

        const auto rolesBefore = sp->getEdit() != nullptr ? rolesOf (*sp->getEdit()) : juce::String();
        const int numBefore = sp->getEdit() != nullptr ? VocalSession::getAllTracks (*sp->getEdit()).size() : 0;
        check (created && numBefore == 9 && sp->getEdit()->getAuxBusName (0) == "Reverb",
               "Modèle « Production vocale » demandé : ses 9 pistes et ses retours ("_fr + rolesBefore + ")");

        sp->reopenSessionForTest();
        check (sp->getEdit() != nullptr && rolesOf (*sp->getEdit()) == rolesBefore,
               "Modèle rouvert : mêmes pistes, mêmes rôles, dans le même ordre"_fr);

        // Un ancien projet (créé par les étapes précédentes du test, comme avec la version d'avant)
        auto oldFile = outDir.getChildFile ("Session test").getChildFile ("Session test.docart");

        if (! oldFile.existsAsFile())
            oldFile = st->templateFile;

        juce::MemoryBlock bytesBefore;
        oldFile.loadFileAsData (bytesBefore);
        const int tracksInFile = countAudioTracksInFile (sp->getEngine(), oldFile);
        const bool hadHeights = fileHasProperty (sp->getEngine(), oldFile, "docartHeight");

        const bool opened = sp->openSessionForTest (oldFile);
        juce::MemoryBlock bytesAfter;
        oldFile.loadFileAsData (bytesAfter);

        bool noHeightAdded = true, defaultsOk = true;
        int numTracks = 0;

        if (opened && sp->getEdit() != nullptr)
        {
            auto* vs = viewStateOf (*sp);

            for (auto t : te::getAudioTracks (*sp->getEdit()))
            {
                ++numTracks;

                if (t->state.hasProperty ("docartHeight"))
                    noHeightAdded = false;

                if (vs != nullptr && vs->getMainHeightFor (*t) != (VocalSession::isReturnOrBus (VocalSession::getRole (*t)) ? 34 : 76))
                    defaultsOk = false;
            }
        }

        check (opened && numTracks == tracksInFile && numTracks > 0,
               "Ancien projet (« "_fr + oldFile.getFileNameWithoutExtension() + " ») ouvert : toutes ses pistes sont là ("_fr
                 + juce::String (numTracks) + " / " + juce::String (tracksInFile) + ")");
        check (! hadHeights && noHeightAdded && defaultsOk,
               "Ancien projet : aucune hauteur ajoutée, les pistes gardent leurs tailles d'avant (76, retours 34)"_fr);
        check (bytesBefore == bytesAfter, "Ancien projet : l'ouvrir ne réécrit pas son fichier (aucun changement silencieux)"_fr);
        next();
    });

    //==============================================================================
    // c) La hauteur des pistes
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        info ("--- Phase 2A, c) : la hauteur des pistes ---"_fr);
        const bool opened = sp->openSessionForTest (st->templateFile);
        auto* vs = viewStateOf (*sp);
        auto* edit = sp->getEdit();

        if (! opened || vs == nullptr || edit == nullptr)
        {
            check (false, "Hauteur des pistes : la session du modèle s'ouvre"_fr);
            next();
            return;
        }

        auto* lead = VocalSession::findTrack (*edit, VocalSession::Role::lead);
        auto* reverb = VocalSession::findTrack (*edit, VocalSession::Role::reverb);
        auto* backs = VocalSession::findTrack (*edit, VocalSession::Role::backs);

        if (lead == nullptr || reverb == nullptr || backs == nullptr)
        {
            check (false, "Hauteur des pistes : les pistes Lead, Backs et Reverb existent"_fr);
            next();
            return;
        }

        check (vs->getMainHeightFor (*lead) == 76 && vs->getMainHeightFor (*reverb) == 34 && EditViewState::getStoredHeight (*lead) == 0,
               "Tailles par défaut : piste 76, retour d'effet 34 (rien d'enregistré tant qu'on ne change rien)"_fr);

        // Les tailles toutes prêtes
        vs->setTrackHeight (*lead, EditViewState::HeightPreset::large);
        const int large = vs->getMainHeightFor (*lead);
        vs->setTrackHeight (*lead, EditViewState::HeightPreset::small);
        const int small = vs->getMainHeightFor (*lead);
        vs->setTrackHeight (*lead, EditViewState::HeightPreset::medium);
        const int medium = vs->getMainHeightFor (*lead);
        vs->setTrackHeight (*reverb, EditViewState::HeightPreset::large);
        const int reverbLarge = vs->getMainHeightFor (*reverb);
        check (large == 140 && small == 44 && medium == 76 && reverbLarge == 64
                 && vs->getCurrentPreset (*lead) == EditViewState::HeightPreset::medium,
               "Tailles toutes prêtes : petite 44, moyenne 76, grande 140 (retour d'effet en grand : 64)"_fr);
        check (vs->getMainHeightFor (*backs) == 76, "Changer la hauteur d'une piste ne change pas les autres"_fr);
        check (edit->hasChangedSinceSaved(), "Changer la hauteur : la session est à enregistrer"_fr);

        // Glisser le bord bas de l'en-tête, avec la souris
        sp->getArrangeView()->getHeaders().resized();
        auto* header = findHeader (*sp, *lead);
        bool dragOk = false;

        if (header != nullptr)
        {
            const float edgeY = (float) vs->getMainHeightFor (*lead) - 2.0f;
            dragMouse (*header, { 60.0f, edgeY }, { 60.0f, edgeY + 60.0f });
            dragOk = vs->getMainHeightFor (*lead) == 136;
            info ("Glisser le bord bas de 60 pixels : 76 -> " + juce::String (vs->getMainHeightFor (*lead)));

            // Glisser loin vers le haut : jamais en dessous du minimum
            sp->getArrangeView()->getHeaders().resized();
            const float edge2 = (float) vs->getMainHeightFor (*lead) - 2.0f;
            dragMouse (*header, { 60.0f, edge2 }, { 60.0f, edge2 - 400.0f });
            dragOk = dragOk && vs->getMainHeightFor (*lead) == EditViewState::minTrackHeight;
        }

        check (dragOk, "Glisser le bord bas de l'en-tête agrandit la piste, et elle ne descend pas sous 28 pixels"_fr);

        // Le milieu de l'en-tête ne change pas la hauteur (pas de redimensionnement par erreur)
        vs->setTrackHeight (*lead, 100);
        sp->getArrangeView()->getHeaders().resized();

        if (header != nullptr)
            dragMouse (*header, { 60.0f, 30.0f }, { 60.0f, 70.0f });

        check (vs->getMainHeightFor (*lead) == 100, "Glisser au milieu de l'en-tête ne change pas la hauteur"_fr);

        vs->setTrackHeight (*lead, 5);
        const int lowest = vs->getMainHeightFor (*lead);
        vs->setTrackHeight (*lead, 5000);
        const int highest = vs->getMainHeightFor (*lead);
        check (lowest == 28 && highest == 320, "Hauteur limitée entre 28 et 320 pixels"_fr);

        // Les lignes restent collées les unes aux autres, les en-têtes alignés sur les clips
        vs->setTrackHeight (*lead, 200);
        vs->setTrackHeight (*backs, EditViewState::HeightPreset::small);
        sp->getArrangeView()->getHeaders().resized();
        auto rows = vs->getRows();
        bool contiguous = ! rows.empty(), aligned = true;

        for (size_t i = 1; i < rows.size(); ++i)
            if (rows[i].y != rows[i - 1].y + rows[i - 1].height)
                contiguous = false;

        for (auto& r : rows)
        {
            if (r.track == nullptr)
                continue;

            if (r.mainHeight != vs->getMainHeightFor (*r.track))
                aligned = false;

            if (auto h = findHeader (*sp, *r.track))
                if (h->isVisible() && (h->getY() != r.y - vs->scrollY || h->getHeight() != r.height))
                    aligned = false;
        }

        check (contiguous && aligned, "Lignes collées les unes aux autres, chaque en-tête aligné sur sa ligne de clips"_fr);

        // Un peu de son sur les pistes pour voir les formes d'onde à toutes les tailles
        auto tone = st->folder.getChildFile ("ton.wav");
        writeTone (tone, 220.0, 4.0, 0.5f);
        EditHelpers::insertAudioFile (*lead, tone, 1_tp);
        EditHelpers::insertAudioFile (*backs, tone, 1_tp);
        sp->getArrangeView()->zoomToFitProject();

        // Les formes d'onde se calculent en arrière-plan : on leur laisse le temps avant la capture
        juce::Timer::callAfterDelay (2000, next);
    });

    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto* edit = sp->getEdit();

        if (edit == nullptr || sp->getArrangeView() == nullptr)
        {
            check (false, "Hauteur des pistes : la session est toujours ouverte"_fr);
            next();
            return;
        }

        sp->getArrangeView()->repaint();
        check (saveSnapshot (*sp->getArrangeView(), outDir.getChildFile ("fondations-hauteurs.png")),
               "Capture des pistes à trois hauteurs : 200, 76 et 44 pixels (fondations-hauteurs.png)"_fr);

        // Enregistrer, rouvrir : les hauteurs sont gardées
        te::EditFileOperations (*edit).save (false, true, false);
        check (fileHasProperty (sp->getEngine(), st->templateFile, "docartHeight"), "La hauteur est enregistrée dans la session"_fr);
        const bool reopened = sp->reopenSessionForTest();
        auto* vs2 = viewStateOf (*sp);
        auto* edit2 = sp->getEdit();
        bool restored = false;

        if (reopened && vs2 != nullptr && edit2 != nullptr)
        {
            auto* lead2 = VocalSession::findTrack (*edit2, VocalSession::Role::lead);
            auto* backs2 = VocalSession::findTrack (*edit2, VocalSession::Role::backs);
            auto* reverb2 = VocalSession::findTrack (*edit2, VocalSession::Role::reverb);
            auto* dbl2 = VocalSession::findTrack (*edit2, VocalSession::Role::doubleVoice);
            restored = lead2 != nullptr && backs2 != nullptr && reverb2 != nullptr && dbl2 != nullptr
                         && vs2->getMainHeightFor (*lead2) == 200 && vs2->getMainHeightFor (*backs2) == 44
                         && vs2->getMainHeightFor (*reverb2) == 64 && vs2->getMainHeightFor (*dbl2) == 76;
        }

        check (restored, "Session rouverte : chaque piste retrouve sa hauteur (200, 44, 64, les autres 76)"_fr);
        next();
    });

    //==============================================================================
    // d) Les prises en boucle
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        info ("--- Phase 2A, d) : les prises en boucle ---"_fr);

        VocalSession::Settings s;
        s.name = "Prises en boucle";
        sp->createSessionForTest (s, st->folder);
        st->takesFile = sp->getProjectFileForTest();
        auto* edit = sp->getEdit();
        auto* track = edit != nullptr ? EditHelpers::addAudioTrack (*edit, nullptr, "Voix") : nullptr;

        if (track == nullptr)
        {
            check (false, "Prises en boucle : une piste « Voix » dans un projet vide"_fr);
            next();
            return;
        }

        st->takesTrack = track->itemID;

        // Trois passages d'une boucle de 4 s (des sons différents, pour les reconnaître)
        juce::Array<juce::File> passes;

        for (int i = 0; i < 3; ++i)
        {
            auto f = st->folder.getChildFile ("passage" + juce::String (i + 1) + ".wav");
            writeTone (f, 220.0 + 110.0 * i, 4.0, 0.3f);
            passes.add (f);
        }

        sp->simulateRecordingForTest ([track, passes] { layLoopRecording (*track, passes, 1.0); });

        waitFor ([sp, st]
                 {
                     auto t = sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->takesTrack) : nullptr;
                     return t != nullptr && Lanes::getNumLanes (*t) >= 3;
                 }, 3.0, [next] (bool) { next(); });
    });

    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto* edit = sp->getEdit();
        auto* track = edit != nullptr ? te::findAudioTrackForID (*edit, st->takesTrack) : nullptr;
        auto* vs = viewStateOf (*sp);

        if (track == nullptr || vs == nullptr)
        {
            check (false, "Prises en boucle : la piste est toujours là"_fr);
            next();
            return;
        }

        auto places = takePlaces (*track);
        st->lanesAfterLoop = Lanes::getNumLanes (*track);
        check (te::getAudioTracks (*edit).size() == 1 && st->lanesAfterLoop == 3 && places.size() == 3,
               "Boucle de 3 passages : 3 prises dans 3 couloirs de la même piste, aucune piste créée (pistes : "_fr
                 + juce::String (te::getAudioTracks (*edit).size()) + ", couloirs : " + juce::String (st->lanesAfterLoop) + ")");
        check (! vs->isLanesOpen (*track), "Les couloirs ne s'ouvrent pas tout seuls (ils ressemblaient à de nouvelles pistes)"_fr);

        bool lastHeard = false;

        if (auto c = firstPieceOfTake (*track, places.empty() ? 0 : places.rbegin()->first))
            lastHeard = Lanes::isActive (*c);

        check (lastHeard, "Le dernier passage est joué, les autres restent dans leurs couloirs"_fr);
        check (countAudioTracksInFile (sp->getEngine(), st->takesFile) == 1 && countTakesInFile (sp->getEngine(), st->takesFile) == 3,
               "La prise est gardée : la session est enregistrée tout de suite, avec ses 3 prises (relu sur le disque)"_fr);

        // Deux prises de plus, l'une juste après l'autre (sans attendre le rangement de la première)
        auto f4 = st->folder.getChildFile ("prise4.wav");
        auto f5 = st->folder.getChildFile ("prise5.wav");
        writeTone (f4, 550.0, 4.0, 0.3f);
        writeTone (f5, 660.0, 4.0, 0.3f);

        sp->simulateRecordingForTest ([track, f4] { EditHelpers::insertAudioFile (*track, f4, 1_tp); });
        sp->simulateRecordingForTest ([track, f5] { EditHelpers::insertAudioFile (*track, f5, 1_tp); });

        waitFor ([sp, st]
                 {
                     auto t = sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->takesTrack) : nullptr;
                     return t != nullptr && takePlaces (*t).size() >= 5;
                 }, 3.0, [next] (bool) { juce::Timer::callAfterDelay (300, next); });
    });

    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto* edit = sp->getEdit();
        auto* track = edit != nullptr ? te::findAudioTrackForID (*edit, st->takesTrack) : nullptr;
        auto* vs = viewStateOf (*sp);

        if (track == nullptr || vs == nullptr)
        {
            check (false, "Prises en boucle : la piste est toujours là après 5 prises"_fr);
            next();
            return;
        }

        auto places = takePlaces (*track);
        check (te::getAudioTracks (*edit).size() == 1 && places.size() == 5 && Lanes::getNumLanes (*track) == 5
                 && ! vs->isLanesOpen (*track),
               "Après 5 prises (dont 2 à la suite) : toujours une seule piste, 5 couloirs fermés (pistes : "_fr
                 + juce::String (te::getAudioTracks (*edit).size()) + ", prises : " + juce::String ((int) places.size())
                 + ", couloirs : " + juce::String (Lanes::getNumLanes (*track)) + ")");

        // Déplacer une prise (comme un glisser sur la ligne de la piste) : les autres ne bougent pas
        const int movedTake = 2;
        auto* moving = firstPieceOfTake (*track, movedTake);
        auto before = places;
        edit->getUndoManager().beginNewTransaction ("Déplacer les clips"_fr);
        auto moved = moving != nullptr ? ClipEdit::move (*edit, { moving }, te::TimeDuration::fromSeconds (0.5), 0, false)
                                       : juce::Array<te::Clip*>();
        auto after = takePlaces (*track);
        bool othersStill = after.size() == before.size();

        for (auto& [take, place] : before)
            if (take != movedTake && (after.count (take) == 0 || ! samePlace (place, after[take])))
                othersStill = false;

        check (! moved.isEmpty() && after.count (movedTake) > 0 && samePlace (before[movedTake], after[movedTake], 0.5),
               "La prise 2 déplacée de 0,5 s a bien bougé"_fr);
        check (othersStill && te::getAudioTracks (*edit).size() == 1,
               "Déplacer la prise 2 ne déplace aucune autre prise (prises 1, 3, 4, 5 à la même place), aucune piste créée"_fr);

        // Une autre prise, puis une autre : chaque fois, seule celle qu'on déplace bouge
        bool eachAlone = true;

        for (int take : { 4, 1 })
        {
            auto b = takePlaces (*track);

            edit->getUndoManager().beginNewTransaction ("Déplacer les clips"_fr);

            if (auto c = firstPieceOfTake (*track, take))
                ClipEdit::move (*edit, { c }, te::TimeDuration::fromSeconds (-0.25), 0, false);

            auto a = takePlaces (*track);

            for (auto& [n, place] : b)
                if (a.count (n) == 0 || ! samePlace (place, a[n], n == take ? -0.25 : 0.0))
                    eachAlone = false;
        }

        check (eachAlone, "Déplacer ensuite la prise 4, puis la prise 1 : chaque fois, elle seule bouge"_fr);

        edit->getUndoManager().beginNewTransaction();
        edit->getUndoManager().undo();
        edit->getUndoManager().undo();
        edit->getUndoManager().undo();
        bool undoneOk = true;
        auto undone = takePlaces (*track);

        for (auto& [take, place] : before)
            if (undone.count (take) == 0 || ! samePlace (place, undone[take]))
                undoneOk = false;

        check (undoneOk, "Annuler (Cmd+Z) remet chaque prise à sa place"_fr);

        // Envoyer une prise, une seule, vers une nouvelle piste (sur demande)
        const int sentTake = 3;
        int lane = -1;

        if (auto c = firstPieceOfTake (*track, sentTake))
            lane = Lanes::getLane (*c);

        const int lanesBefore = Lanes::getNumLanes (*track);
        auto originalPlaces = takePlaces (*track);
        auto* newTrack = lane >= 0 ? Lanes::sendToNewTrack (*track, lane, std::nullopt, false, sentTake) : nullptr;
        auto newPlaces = newTrack != nullptr ? takePlaces (*newTrack) : std::map<int, TakePlace>();

        check (newTrack != nullptr && te::getAudioTracks (*edit).size() == 2 && newPlaces.size() == 1 && newPlaces.count (sentTake) > 0,
               "Envoyer la prise 3 vers une nouvelle piste : une seule piste créée, avec cette seule prise"_fr);

        auto stillThere = takePlaces (*track);
        bool originalsKept = stillThere.size() == originalPlaces.size() && Lanes::getNumLanes (*track) == lanesBefore;

        for (auto& [take, place] : originalPlaces)
            if (stillThere.count (take) == 0 || ! samePlace (place, stillThere[take]))
                originalsKept = false;

        check (originalsKept, "Les prises d'origine restent toutes dans les couloirs de la piste, à leur place"_fr);

        // Sur sa nouvelle piste, la prise bouge seule
        if (newTrack != nullptr)
        {
            auto* sentClip = firstPieceOfTake (*newTrack, sentTake);
            const auto newBefore = takePlaces (*newTrack);

            edit->getUndoManager().beginNewTransaction ("Déplacer les clips"_fr);

            if (sentClip != nullptr)
                ClipEdit::move (*edit, { sentClip }, te::TimeDuration::fromSeconds (1.0), 0, false);

            auto newAfter = takePlaces (*newTrack);
            auto origAfter = takePlaces (*track);
            bool alone = newAfter.count (sentTake) > 0 && samePlace (newBefore.at (sentTake), newAfter[sentTake], 1.0);

            for (auto& [take, place] : originalPlaces)
                if (origAfter.count (take) == 0 || ! samePlace (place, origAfter[take]))
                    alone = false;

            check (alone, "La prise envoyée bouge seule sur sa nouvelle piste : rien ne bouge sur la piste d'origine"_fr);
        }

        // Écouter, comparer, choisir : toujours possible sur la piste d'origine
        bool choose = false;

        if (auto c1 = firstPieceOfTake (*track, 1))
        {
            const int lane1 = Lanes::getLane (*c1);
            Lanes::setSoloLane (*track, lane1);
            const bool soloOk = Lanes::getSoloLane (*track) == lane1;
            Lanes::setSoloLane (*track, -1);
            Lanes::activateWholeTake (*track, lane1, 1);
            auto* c1b = firstPieceOfTake (*track, 1);
            choose = soloOk && c1b != nullptr && Lanes::isActive (*c1b);
        }

        check (choose, "Écouter une prise seule et choisir la prise 1 : toujours possible après l'envoi"_fr);

        // Enregistrer, rouvrir : les couloirs et les prises sont gardés
        const int numTakes = (int) takePlaces (*track).size();
        te::EditFileOperations (*edit).save (false, true, false);
        const bool reopened = sp->reopenSessionForTest();
        auto* edit2 = sp->getEdit();
        auto* track2 = edit2 != nullptr ? te::findAudioTrackForID (*edit2, st->takesTrack) : nullptr;
        check (reopened && track2 != nullptr && te::getAudioTracks (*edit2).size() == 2
                 && (int) takePlaces (*track2).size() == numTakes && Lanes::getNumLanes (*track2) == lanesBefore,
               "Session rouverte : 2 pistes, toutes les prises dans leurs couloirs"_fr);
        next();
    });

    addFoundationFixTests (mc, steps, check, info, outDir);
}

//==============================================================================
// Corrections après le test Mac de la phase 2A : boucle sur la règle, prises sur la piste,
// clic droit dans la zone vide, hauteur des pistes au clavier
//==============================================================================
void SelfTestKit::addFoundationFixTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = &mc;
    struct FixState
    {
        juce::File folder;
        te::EditItemID voix, chant, prise2;
        std::map<int, TakePlace> chantBefore;
        int tracksBefore = 0;
    };

    auto st = std::make_shared<FixState>();
    auto command = [sp] (int id) { sp->getCommandManager().invokeDirectly (id, false); };

    // e) La boucle sur la règle
    steps.push_back ([sp, st, check, info, command, outDir] (std::function<void()> next)
    {
        info ("--- Correction 2A, 1) : la boucle sur la règle ---"_fr);

        VocalSession::Settings s;
        s.name = "Corrections 2A";
        s.bpm = 120.0;          // une mesure = 2 secondes
        auto dir = outDir.getChildFile ("Corrections 2A");
        dir.deleteRecursively();
        st->folder = dir;
        sp->createSessionForTest (s, dir);
        auto* edit = sp->getEdit();
        auto* av = sp->getArrangeView();

        if (edit == nullptr || av == nullptr)
        {
            check (false, "Corrections 2A : la session s'ouvre"_fr);
            next();
            return;
        }

        auto* voix = EditHelpers::addAudioTrack (*edit, nullptr, "Voix");
        st->voix = voix != nullptr ? voix->itemID : te::EditItemID();

        auto& vs = av->getViewState();
        vs.setPixelsPerSecond (60.0, 0.0f);
        vs.setViewStart (0.0);
        auto& ruler = av->getRuler();
        auto& tr = edit->getTransport();
        tr.looping = false;
        tr.setLoopRange ({ 0_tp, 0_tp });

        const double barBeats = (double) EditHelpers::getTimeSigNumerator (*edit);
        auto bar = [edit, barBeats] (double n) { return edit->tempoSequence.toTime (te::BeatPosition::fromBeats ((n - 1.0) * barBeats)).inSeconds(); };
        auto x = [&vs] (double seconds) { return vs.timeToX (seconds); };
        auto near = [] (double a, double b) { return std::abs (a - b) < 0.002; };
        auto loopIs = [&tr, near] (double a, double b) { return near (tr.getLoopRange().getStart().inSeconds(), a) && near (tr.getLoopRange().getEnd().inSeconds(), b); };
        auto describe = [&tr] { return juce::String (tr.getLoopRange().getStart().inSeconds(), 2) + " - " + juce::String (tr.getLoopRange().getEnd().inSeconds(), 2) + " s"; };

        // Dessiner : la boucle s'allume pendant le geste, sans toucher au bouton Boucle
        const juce::Point<float> a (x (bar (2)) + 1.0f, 12.0f), b (x (bar (4)) + 1.0f, 12.0f);
        sendMouse (ruler, MouseAction::down, a, a);
        sendMouse (ruler, MouseAction::drag, (a + b) * 0.5f, a);
        sendMouse (ruler, MouseAction::drag, b, a);
        const bool onWhileDrawing = tr.looping.get();
        sendMouse (ruler, MouseAction::up, b, a);
        check (onWhileDrawing && tr.looping.get() && loopIs (bar (2), bar (4)),
               "Dessiner une boucle sur la règle (mesures 2 à 4) : elle s'allume toute seule ("_fr + describe() + ")");

        // Déplacer toute la zone par son centre : d'une mesure, calée sur les mesures
        tr.looping = false;
        dragMouse (ruler, { x (bar (3)), 12.0f }, { x (bar (4)) + 7.0f, 12.0f });
        check (tr.looping.get() && loopIs (bar (3), bar (5)),
               "Glisser le centre de la boucle : toute la zone se déplace d'une mesure (mesures 3 à 5), même longueur, allumée ("_fr + describe() + ")");

        // Tirer le bord droit, puis le bord gauche
        dragMouse (ruler, { x (bar (5)) - 1.0f, 12.0f }, { x (bar (7)) + 6.0f, 12.0f });
        const bool rightOk = loopIs (bar (3), bar (7));
        dragMouse (ruler, { x (bar (3)) + 1.0f, 12.0f }, { x (bar (2)) - 6.0f, 12.0f });
        check (rightOk && loopIs (bar (2), bar (7)) && tr.looping.get(),
               "Tirer le bord droit (jusqu'à la mesure 7) puis le bord gauche (jusqu'à la mesure 2), calés sur les mesures ("_fr + describe() + ")");

        // Cmd en tirant : calé sur la grille (plus fin que la mesure)
        dragMouse (ruler, { x (bar (7)) - 1.0f, 12.0f }, { x (bar (7) + 0.5) + 1.0f, 12.0f }, juce::ModifierKeys::commandModifier);
        check (loopIs (bar (2), bar (7) + 0.5), "Cmd en tirant un bord : calé sur la grille, pas seulement sur les mesures ("_fr + describe() + ")");

        // Un simple clic au centre : la boucle ne bouge pas, la tête de lecture y va
        clickMouse (ruler, { x (bar (5)), 12.0f });
        check (loopIs (bar (2), bar (7) + 0.5) && std::abs (tr.getPosition().inSeconds() - bar (5)) < 0.05,
               "Simple clic au milieu de la boucle : elle ne bouge pas, la tête de lecture va à la mesure 5"_fr);

        // Le bouton Boucle (touche L) éteint et rallume, la zone reste
        command (CommandIDs::toggleLoop);
        const bool off = ! tr.looping.get();
        command (CommandIDs::toggleLoop);
        check (off && tr.looping.get() && loopIs (bar (2), bar (7) + 0.5), "Le bouton Boucle (L) éteint puis rallume la boucle, la zone reste la même"_fr);
        next();
    });

    // f) Les prises, directement sur la piste
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        info ("--- Correction 2A, 2) : les prises directement sur la piste ---"_fr);
        auto* edit = sp->getEdit();
        auto* track = edit != nullptr ? te::findAudioTrackForID (*edit, st->voix) : nullptr;

        if (track == nullptr)
        {
            check (false, "Prises : la piste Voix existe"_fr);
            next();
            return;
        }

        edit->getTransport().looping = false;
        juce::Array<juce::File> passes;

        for (int i = 0; i < 3; ++i)
        {
            auto f = st->folder.getChildFile ("passe" + juce::String (i + 1) + ".wav");
            writeTone (f, 220.0 + 110.0 * i, 4.0, 0.3f);
            passes.add (f);
        }

        sp->simulateRecordingForTest ([track, passes] { layLoopRecording (*track, passes, 2.0); });
        waitFor ([sp, st]
                 {
                     auto t = sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->voix) : nullptr;
                     return t != nullptr && Lanes::getNumLanes (*t) >= 3;
                 }, 3.0, [next] (bool) { next(); });
    });

    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto* edit = sp->getEdit();
        auto* track = edit != nullptr ? te::findAudioTrackForID (*edit, st->voix) : nullptr;
        auto* av = sp->getArrangeView();

        if (track == nullptr || av == nullptr)
        {
            check (false, "Prises : la piste Voix est toujours là"_fr);
            next();
            return;
        }

        auto& vs = av->getViewState();
        auto& canvas = av->getCanvas();
        auto& um = edit->getUndoManager();
        auto undo = [&um, edit] { um.undo(); Lanes::syncEngine (*edit); };   // comme Cmd+Z : le son suit le montage tout de suite
        vs.setPixelsPerSecond (60.0, 0.0f);
        vs.setViewStart (0.0);
        av->getHeaders().resized();
        sp->getSelectionManager().deselectAll();

        auto audioTracks = [edit] { return te::getAudioTracks (*edit).size(); };
        const auto before = takePlaces (*track);

        // Sur la piste, sans ouvrir les couloirs : l'étiquette des prises
        juce::Rectangle<float> bounds;
        auto* shown = canvas.clipAt (clipBodyPoint (vs, *track, 3.0), &bounds);
        const auto badge = shown != nullptr ? canvas.getTakeBadgeBounds (*shown, bounds) : juce::Rectangle<float>();
        check (! vs.isLanesOpen (*track) && shown != nullptr && ! badge.isEmpty()
                 && ArrangeCanvas::getTakesUnder (*track, *shown).size() == 3,
               "Couloirs fermés : le clip de la piste montre l'étiquette « 3 prises »"_fr);
        check (saveSnapshot (*av, outDir.getChildFile ("capture-prises-sur-la-piste.png")),
               "Capture : les prises sur la piste, couloirs fermés (capture-prises-sur-la-piste.png)"_fr);

        // Choisir la prise 1 depuis l'étiquette (sans couloir)
        bool chose = false;

        if (shown != nullptr)
            chose = invokeMenuItem (canvas.getTakeMenu (*shown), "Jouer la Prise 1");

        auto* now = heardClipAt (*track, 3.0);
        check (chose && now != nullptr && Lanes::getTakeNumber (*now) == 1 && audioTracks() == 1,
               "Étiquette des prises : « Jouer la Prise 1 ici », on l'entend sur la piste, sans ouvrir les couloirs"_fr);

        if (now != nullptr)
            invokeMenuItem (canvas.getTakeMenu (*now), "Jouer la Prise 3");

        // Le geste : prendre la prise et la glisser dans la zone vide sous les pistes
        sp->getSelectionManager().deselectAll();
        dragMouse (canvas, clipBodyPoint (vs, *track, 3.0), belowLastRow (vs, 3.0));
        auto tracks = te::getAudioTracks (*edit);
        auto* nt = tracks.size() == 2 ? tracks[1] : nullptr;
        auto ntPlaces = nt != nullptr ? takePlaces (*nt) : std::map<int, TakePlace>();
        check (nt != nullptr && nt->getName() == "Prise 3" && ntPlaces.size() == 1 && ntPlaces.count (3) > 0
                 && samePlace (before.at (3), ntPlaces[3]),
               "Glisser la prise sous les pistes : une nouvelle piste indépendante avec la Prise 3, à la même place ("_fr
                 + (nt != nullptr ? nt->getName() : juce::String ("aucune")) + ")");

        auto afterSend = takePlaces (*track);
        bool originalsStay = afterSend.size() == before.size() - 1 && afterSend.count (3) == 0;

        for (auto& [n, place] : before)
            if (n != 3 && (afterSend.count (n) == 0 || ! samePlace (place, afterSend[n])))
                originalsStay = false;

        check (originalsStay, "La Prise 3 quitte la piste Voix (rien n'est copié) ; les autres prises restent sur Voix, à leur place"_fr);

        // Sur sa nouvelle piste, elle bouge seule (glisser d'une seconde)
        if (nt != nullptr)
        {
            av->getHeaders().resized();
            dragMouse (canvas, clipBodyPoint (vs, *nt, 3.0), clipBodyPoint (vs, *nt, 4.0));
            auto moved = takePlaces (*nt);
            auto orig = takePlaces (*track);
            bool alone = moved.count (3) > 0 && samePlace (before.at (3), moved[3], 1.0);

            for (auto& [n, place] : before)
                if (n != 3 && (orig.count (n) == 0 || ! samePlace (place, orig[n])))
                    alone = false;

            check (alone && audioTracks() == 2, "Sur sa nouvelle piste, la prise glissée d'une seconde bouge seule : rien ne bouge sur Voix"_fr);
        }

        // Cmd+Z : le déplacement, puis la nouvelle piste, s'annulent
        undo();
        undo();
        auto undone = takePlaces (*track);
        bool undoneOk = audioTracks() == 1 && undone.size() == before.size();

        for (auto& [n, place] : before)
            if (undone.count (n) == 0 || ! samePlace (place, undone[n]))
                undoneOk = false;

        check (undoneOk, "Cmd+Z deux fois : le déplacement puis la nouvelle piste sont annulés, la piste Voix est intacte"_fr);

        // Glisser sous les pistes en décalant : la prise arrive décalée sur sa nouvelle piste
        sp->getSelectionManager().deselectAll();
        dragMouse (canvas, clipBodyPoint (vs, *track, 3.0), belowLastRow (vs, 5.0));
        tracks = te::getAudioTracks (*edit);
        auto shifted = tracks.size() == 2 ? takePlaces (*tracks[1]) : std::map<int, TakePlace>();
        check (shifted.count (3) > 0 && samePlace (before.at (3), shifted[3], 2.0),
               "Glisser sous les pistes en décalant de 2 s : la prise arrive décalée de 2 s sur sa nouvelle piste"_fr);
        undo();

        // En secours : clic droit sur le clip, « Envoyer vers une nouvelle piste »
        bool sentByMenu = false;

        if (auto* c = heardClipAt (*track, 3.0))
            sentByMenu = invokeMenuItem (canvas.showClipMenu (*c, 3.0, false), "Descendre sur une nouvelle piste");

        check (sentByMenu && audioTracks() == 2, "Clic droit sur le clip : « Descendre sur une nouvelle piste » crée la même nouvelle piste"_fr);
        undo();

        // Et depuis l'étiquette, pour une autre prise (la Prise 2, qui n'est pas jouée)
        bool sentTake2 = false;

        if (auto* c = heardClipAt (*track, 3.0))
            sentTake2 = invokeMenuItem (canvas.getTakeMenu (*c), "Prise 2");

        tracks = te::getAudioTracks (*edit);
        check (sentTake2 && tracks.size() == 2 && takePlaces (*tracks[1]).count (2) > 0,
               "Étiquette des prises, « Descendre une prise sur une nouvelle piste », Prise 2 : elle part seule sur une nouvelle piste"_fr);
        undo();

        // Une prise cachée restée sélectionnée ne suit jamais celle qu'on glisse
        auto* hidden = firstPieceOfTake (*track, 1);
        auto* visible = heardClipAt (*track, 3.0);
        bool onlyIt = false;
        juce::String why;

        auto describePlaces = [] (const std::map<int, TakePlace>& m)
        {
            juce::StringArray parts;

            for (auto& [n, p] : m)
                parts.add ("P" + juce::String (n) + " " + juce::String (p.start, 2) + "-" + juce::String (p.end, 2) + (p.anchorsAgree ? "" : " !"));

            return parts.joinIntoString (", ");
        };

        why << "avant : " << describePlaces (takePlaces (*track)) << " ; cachée "_fr << (hidden != nullptr && hidden->isMuted() ? "oui" : "non");

        if (hidden != nullptr && visible != nullptr && hidden->isMuted())
        {
            const int visibleTake = Lanes::getTakeNumber (*visible);
            sp->getSelectionManager().selectOnly (hidden);
            sp->getSelectionManager().addToSelection (visible);
            dragMouse (canvas, clipBodyPoint (vs, *track, 3.0), clipBodyPoint (vs, *track, 3.5));
            auto after = takePlaces (*track);
            why << " ; jouée P"_fr << visibleTake << " ; après : "_fr << describePlaces (after);
            onlyIt = after.count (visibleTake) > 0 && samePlace (before.at (visibleTake), after[visibleTake], 0.5);

            for (auto& [n, place] : before)
                if (n != visibleTake && (after.count (n) == 0 || ! samePlace (place, after[n])))
                    onlyIt = false;

            undo();
        }

        check (onlyIt, "Glisser la prise jouée d'une demi-seconde : elle seule bouge, même si une prise cachée était aussi sélectionnée"_fr
                         + (onlyIt ? juce::String() : " (" + why + ")"));
        next();
    });

    // g) Clic droit dans la zone vide des pistes
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        info ("--- Correction 2A, 3) : clic droit dans la zone vide des pistes ---"_fr);
        auto* edit = sp->getEdit();
        auto* av = sp->getArrangeView();

        if (edit == nullptr || av == nullptr)
        {
            check (false, "Zone vide : la session est ouverte"_fr);
            next();
            return;
        }

        auto& canvas = av->getCanvas();
        auto& vs = av->getViewState();
        auto menu = canvas.getEmptyAreaMenu();
        juce::StringArray items;

        for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
            if (it.getItem().text.isNotEmpty() && ! it.getItem().isSectionHeader)
                items.add (it.getItem().text);

        int adds = 0;

        for (auto& i : items)
            if (i.startsWith ("Ajouter : "))
                ++adds;

        check (adds == 5 && findMenuItem (menu, "Ajouter une piste...") != nullptr,
               "Menu de la zone vide : audio mono, audio stéréo, groupe, effet, dossier, et « Ajouter une piste... » ("_fr
                 + items.joinIntoString (" | ") + ")");

        const auto tracksBefore = te::getAudioTracks (*edit);
        const int before = tracksBefore.size();
        const bool added = invokeMenuItem (menu, "Ajouter : " + Tracks::getTypeName (Tracks::NewType::audioMono));
        auto tracks = te::getAudioTracks (*edit);
        check (added && tracks.size() == before + 1 && ! tracksBefore.contains (tracks.getLast()),
               "« Ajouter : Audio mono » crée une seule piste, à la fin"_fr);
        edit->getUndoManager().undo();
        check (te::getAudioTracks (*edit).size() == before, "Cmd+Z enlève la piste ajoutée"_fr);

        const bool group = invokeMenuItem (canvas.getEmptyAreaMenu(), "Ajouter : " + Tracks::getTypeName (Tracks::NewType::group));
        bool isGroup = false;

        if (auto t = te::getAudioTracks (*edit).getLast())
            isGroup = Tracks::isGroupTrack (*t);

        check (group && isGroup, "« Ajouter : Groupe » crée une piste groupe"_fr);
        edit->getUndoManager().undo();

        // Le vrai clic droit, dans la zone vide sous les pistes, puis sous les en-têtes : le menu s'ouvre
        av->getHeaders().resized();
        const auto below = belowLastRow (vs, 3.0);
        sendMouse (canvas, MouseAction::down, below, below, {}, true);
        sendMouse (canvas, MouseAction::up, below, below, {}, true);
        const bool canvasMenu = juce::PopupMenu::dismissAllActiveMenus();

        auto& headers = av->getHeaders();
        const juce::Point<float> hp (40.0f, below.y);
        sendMouse (headers, MouseAction::down, hp, hp, {}, true);
        sendMouse (headers, MouseAction::up, hp, hp, {}, true);
        const bool headersMenu = juce::PopupMenu::dismissAllActiveMenus();
        check (canvasMenu && headersMenu, "Clic droit dans la zone vide (sous les pistes et sous les en-têtes) : le menu de création s'ouvre"_fr);
        next();
    });

    // h) La hauteur des pistes au clavier
    steps.push_back ([sp, st, check, info, command] (std::function<void()> next)
    {
        info ("--- Correction 2A, 4) : la hauteur des pistes au clavier ---"_fr);
        auto* edit = sp->getEdit();
        auto* av = sp->getArrangeView();
        auto* track = edit != nullptr ? te::findAudioTrackForID (*edit, st->voix) : nullptr;

        if (track == nullptr || av == nullptr)
        {
            check (false, "Hauteur au clavier : la piste Voix existe"_fr);
            next();
            return;
        }

        auto& vs = av->getViewState();
        auto* second = EditHelpers::addAudioTrack (*edit, nullptr, "Choeur");
        vs.setTrackHeight (*track, EditViewState::HeightPreset::medium);

        if (second != nullptr)
            vs.setTrackHeight (*second, EditViewState::HeightPreset::large);

        vs.setSelectedTrack (track);

        auto* km = sp->getCommandManager().getKeyMappings();
        auto has = [km] (int id, juce::KeyPress k) { return km->getKeyPressesAssignedToCommand (id).contains (k); };
        const auto alt = juce::ModifierKeys::altModifier, cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        check (has (CommandIDs::trackHeightUp, juce::KeyPress (juce::KeyPress::upKey, alt, 0))
                 && has (CommandIDs::trackHeightDown, juce::KeyPress (juce::KeyPress::downKey, alt, 0))
                 && has (CommandIDs::allTracksHeightUp, juce::KeyPress (juce::KeyPress::upKey, cmd | alt, 0))
                 && has (CommandIDs::allTracksHeightDown, juce::KeyPress (juce::KeyPress::downKey, cmd | alt, 0)),
               "Raccourcis : Alt + flèche haut / bas (la piste), Cmd + Alt + flèche haut / bas (toutes les pistes)"_fr);
        check (has (CommandIDs::moveTrackUp, juce::KeyPress (juce::KeyPress::upKey, cmd | shift, 0))
                 && ! has (CommandIDs::moveTrackUp, juce::KeyPress (juce::KeyPress::upKey, cmd | alt, 0)),
               "Monter / descendre la piste passe à Cmd + Maj + flèches (plus de conflit avec la hauteur)"_fr);

        command (CommandIDs::trackHeightUp);
        const int up = vs.getMainHeightFor (*track);
        command (CommandIDs::trackHeightDown);
        command (CommandIDs::trackHeightDown);
        const int down = vs.getMainHeightFor (*track);
        check (up == 110 && down == 64 && (second == nullptr || vs.getMainHeightFor (*second) == 140),
               "Alt + flèche haut : 76 -> 110 ; deux fois Alt + flèche bas : 64 ; l'autre piste ne change pas"_fr);

        command (CommandIDs::allTracksHeightUp);
        check (vs.getMainHeightFor (*track) == 76 && (second == nullptr || vs.getMainHeightFor (*second) == 200),
               "Cmd + Alt + flèche haut : toutes les pistes grandissent d'un cran (64 -> 76, 140 -> 200)"_fr);
        command (CommandIDs::allTracksHeightDown);
        check (vs.getMainHeightFor (*track) == 64 && (second == nullptr || vs.getMainHeightFor (*second) == 140),
               "Cmd + Alt + flèche bas : toutes les pistes rapetissent d'un cran"_fr);

        // Au vrai clavier (la touche passe par les raccourcis du studio)
        const int beforeKey = vs.getMainHeightFor (*track);
        km->keyPressed (juce::KeyPress (juce::KeyPress::upKey, alt, 0), sp);
        waitFor ([&vs, track, beforeKey] { return vs.getMainHeightFor (*track) != beforeKey; }, 2.0,
                 [check, &vs, track, next] (bool changed)
                 {
                     check (changed && vs.getMainHeightFor (*track) == 76, "Touche Alt + flèche haut au clavier : la piste choisie grandit d'un cran (64 -> 76)"_fr);
                     next();
                 });
    });

    //==============================================================================
    // Correction A, 1) Trois prises en boucle : Prise 1, 2, 3 ; une seule descend, sans multiplier les pistes
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        info ("--- Correction A, 1) : une seule prise descend, les prises s'appellent Prise 1, 2, 3 ---"_fr);
        auto* edit = sp->getEdit();
        auto* chant = edit != nullptr ? EditHelpers::addAudioTrack (*edit, nullptr, "Chant") : nullptr;

        if (chant == nullptr)
        {
            check (false, "Correction A : la piste Chant est créée"_fr);
            next();
            return;
        }

        st->chant = chant->itemID;
        edit->getTransport().looping = false;
        juce::Array<juce::File> passes;

        for (int i = 0; i < 3; ++i)
        {
            auto f = st->folder.getChildFile ("chant-passe" + juce::String (i + 1) + ".wav");
            writeTone (f, 262.0 + 66.0 * i, 4.0, 0.3f);
            passes.add (f);
        }

        sp->simulateRecordingForTest ([chant, passes] { layLoopRecording (*chant, passes, 2.0); });
        waitFor ([sp, st]
                 {
                     auto t = sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->chant) : nullptr;
                     return t != nullptr && Lanes::getNumLanes (*t) >= 3;
                 }, 3.0, [next] (bool) { next(); });
    });

    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto* edit = sp->getEdit();
        auto* chant = edit != nullptr ? te::findAudioTrackForID (*edit, st->chant) : nullptr;
        auto* av = sp->getArrangeView();

        if (chant == nullptr || av == nullptr)
        {
            check (false, "Correction A : les 3 prises sont posées sur Chant"_fr);
            next();
            return;
        }

        // Les noms, dans l'ordre où on a chanté
        juce::StringArray names;
        bool named = true;

        for (int n = 1; n <= 3; ++n)
        {
            auto* c = firstPieceOfTake (*chant, n);
            auto* wc = dynamic_cast<te::WaveAudioClip*> (c);
            names.add (c != nullptr ? c->getName() : juce::String ("?"));
            named = named && c != nullptr && c->getName() == "Prise " + juce::String (n) && wc != nullptr
                      && wc->getSourceFileReference().getFile().getFileNameWithoutExtension().contains ("passe" + juce::String (n));
        }

        check (named, "Trois passages en boucle : les prises s'appellent Prise 1, Prise 2, Prise 3, dans l'ordre chanté ("_fr
                        + names.joinIntoString (", ") + ")");
        check (Lanes::peekNextTakeNumber (*chant) == 4 && Lanes::peekNextTakeNumber (*chant) == 4,
               "La prochaine prise de Chant sera la Prise 4 (on peut le lire sans rien changer)"_fr);

        auto& vs = av->getViewState();
        auto& canvas = av->getCanvas();
        vs.setPixelsPerSecond (60.0, 0.0f);
        vs.setViewStart (0.0);
        vs.setScrollY (0);
        av->getHeaders().resized();

        // On choisit d'entendre la Prise 2, puis on la glisse sous les pistes
        if (auto* heard = heardClipAt (*chant, 3.0))
            invokeMenuItem (canvas.getTakeMenu (*heard), "Jouer la Prise 2");

        st->chantBefore = takePlaces (*chant);
        st->tracksBefore = te::getAudioTracks (*edit).size();
        sp->getSelectionManager().deselectAll();
        dragMouse (canvas, clipBodyPoint (vs, *chant, 3.0), belowLastRow (vs, 3.0));

        auto tracks = te::getAudioTracks (*edit);
        auto* nt = tracks.size() == st->tracksBefore + 1 ? tracks.getLast() : nullptr;
        auto ntPlaces = nt != nullptr ? takePlaces (*nt) : std::map<int, TakePlace>();
        st->prise2 = nt != nullptr ? nt->itemID : te::EditItemID();

        check (nt != nullptr && nt->getName() == "Prise 2" && ntPlaces.size() == 1 && ntPlaces.count (2) > 0
                 && st->chantBefore.count (2) > 0 && samePlace (st->chantBefore.at (2), ntPlaces[2]),
               "Descendre la Prise 2 : une seule nouvelle piste, nommée « Prise 2 », avec la Prise 2 seule, à la même place ("_fr
                 + juce::String (tracks.size() - st->tracksBefore) + " piste créée, « "_fr + (nt != nullptr ? nt->getName() : juce::String ("aucune")) + " »)"_fr);

        auto left = takePlaces (*chant);
        bool othersStay = left.size() == 2 && left.count (2) == 0;

        for (int n : { 1, 3 })
            othersStay = othersStay && left.count (n) > 0 && st->chantBefore.count (n) > 0 && samePlace (st->chantBefore.at (n), left[n]);

        check (othersStay && heardClipAt (*chant, 3.0) != nullptr,
               "Les Prises 1 et 3 ne viennent pas avec elle : elles restent sur Chant, à leur place, et Chant joue toujours"_fr);

        // Le moteur range ses clips un peu plus tard : on attend comme sur un Mac avant de lire l'étape d'annulation
        juce::Timer::callAfterDelay (600, next);
    });

    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto* edit = sp->getEdit();
        auto* chant = edit != nullptr ? te::findAudioTrackForID (*edit, st->chant) : nullptr;
        auto* nt = edit != nullptr ? te::findAudioTrackForID (*edit, st->prise2) : nullptr;
        auto* av = sp->getArrangeView();

        if (chant == nullptr || nt == nullptr || av == nullptr)
        {
            check (false, "Correction A : la piste « Prise 2 » existe"_fr);
            next();
            return;
        }

        auto& um = edit->getUndoManager();
        auto undo = [&um, edit] { um.undo(); Lanes::syncEngine (*edit); };   // comme Cmd+Z
        auto& vs = av->getViewState();
        auto& canvas = av->getCanvas();
        auto& sm = sp->getSelectionManager();
        av->getHeaders().resized();

        check (um.getUndoDescription() == juce::String ("Descendre la prise sur une nouvelle piste"_fr),
               "Une seule étape à annuler : « "_fr + um.getUndoDescription() + " »"_fr);

        // La redescendre : elle est déjà seule, aucune piste de plus (par le geste, puis par le clic droit)
        const auto ntBefore = takePlaces (*nt);
        dragMouse (canvas, clipBodyPoint (vs, *nt, 3.0), belowLastRow (vs, 3.0));
        const int afterGesture = te::getAudioTracks (*edit).size();
        bool menuFound = false;

        if (auto* c = heardClipAt (*nt, 3.0))
            menuFound = invokeMenuItem (canvas.showClipMenu (*c, 3.0, false), "Descendre sur une nouvelle piste");

        auto ntAfter = takePlaces (*nt);
        check (afterGesture == st->tracksBefore + 1 && te::getAudioTracks (*edit).size() == st->tracksBefore + 1 && menuFound
                 && ntAfter.size() == 1 && ntAfter.count (2) > 0 && samePlace (ntBefore.at (2), ntAfter[2]),
               "Redescendre la Prise 2, déjà seule sur sa piste : aucune piste créée en plus (geste et clic droit), elle ne bouge pas"_fr);

        // Un simple glisser ne bouge que la prise prise en main, même si un autre bloc était choisi
        auto* chantClip = heardClipAt (*chant, 3.0);
        auto* ntClip = heardClipAt (*nt, 3.0);
        const auto chantNow = takePlaces (*chant);
        const int chantTake = chantClip != nullptr ? Lanes::getTakeNumber (*chantClip) : -1;
        bool onlyClicked = false, shiftMovesAll = false, shiftClickDeselects = false;

        if (chantClip != nullptr && ntClip != nullptr)
        {
            sm.selectOnly (chantClip);
            sm.addToSelection (ntClip);
            dragMouse (canvas, clipBodyPoint (vs, *nt, 3.0), clipBodyPoint (vs, *nt, 4.0));
            auto a = takePlaces (*nt);
            auto b = takePlaces (*chant);
            onlyClicked = a.count (2) > 0 && samePlace (ntBefore.at (2), a[2], 1.0) && b.size() == chantNow.size();

            for (auto& [n, place] : chantNow)
                onlyClicked = onlyClicked && b.count (n) > 0 && samePlace (place, b[n]);

            undo();

            // Maj + glisser : tout le choix bouge ensemble
            chantClip = heardClipAt (*chant, 3.0);
            ntClip = heardClipAt (*nt, 3.0);

            if (chantClip != nullptr && ntClip != nullptr)
            {
                sm.selectOnly (chantClip);
                sm.addToSelection (ntClip);
                dragMouse (canvas, clipBodyPoint (vs, *nt, 3.0), clipBodyPoint (vs, *nt, 4.0), juce::ModifierKeys::shiftModifier);
                auto c = takePlaces (*nt);
                auto d = takePlaces (*chant);
                shiftMovesAll = c.count (2) > 0 && samePlace (ntBefore.at (2), c[2], 1.0)
                                  && d.count (chantTake) > 0 && samePlace (chantNow.at (chantTake), d[chantTake], 1.0);
                undo();
            }

            // Maj + clic (sans glisser) sur un bloc choisi : il sort du choix
            ntClip = heardClipAt (*nt, 3.0);

            if (ntClip != nullptr)
            {
                sm.selectOnly (ntClip);
                clickMouse (canvas, clipBodyPoint (vs, *nt, 3.0), juce::ModifierKeys::shiftModifier);
                shiftClickDeselects = ! sm.isSelected (ntClip);
            }
        }

        check (onlyClicked, "Glisser la Prise 2 d'une seconde : elle seule bouge, l'autre bloc choisi sur Chant ne bouge pas"_fr);
        check (shiftMovesAll, "Maj + glisser : les blocs choisis bougent ensemble (d'une seconde)"_fr);
        check (shiftClickDeselects, "Maj + clic sur un bloc choisi, sans glisser : il sort du choix"_fr);

        // Cmd+Z : la descente s'annule d'un coup, les 3 prises reviennent sur Chant
        undo();
        auto back = takePlaces (*chant);
        bool undone = te::getAudioTracks (*edit).size() == st->tracksBefore && back.size() == 3;

        for (auto& [n, place] : st->chantBefore)
            undone = undone && back.count (n) > 0 && samePlace (place, back[n]);

        check (undone, "Cmd+Z : la piste « Prise 2 » disparaît et la Prise 2 revient sur Chant, à sa place"_fr);
        sm.deselectAll();
        next();
    });

    //==============================================================================
    // Correction A, 2) Pendant l'enregistrement en boucle : la prise finie reste visible pendant la suivante
    steps.push_back ([check, info] (std::function<void()> next)
    {
        info ("--- Correction A, 2) : en boucle, la prise finie reste visible ---"_fr);
        auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };

        auto first = ArrangeCanvas::getRecordingBands (4.0, 5.0, true, 4.0, 6.5);
        check (first.size() == 1 && first[0].live && first[0].pass == 1 && near (first[0].from, 4.0) && near (first[0].to, 5.0),
               "1er passage de la boucle : une seule bande, celle qu'on chante"_fr);

        auto second = ArrangeCanvas::getRecordingBands (4.0, 7.5, true, 4.0, 6.5);
        check (second.size() == 2 && ! second[0].live && second[0].pass == 1 && near (second[0].from, 4.0) && near (second[0].to, 6.5)
                 && near (second[0].source, 0.0) && second[1].live && second[1].pass == 2 && near (second[1].from, 4.0)
                 && near (second[1].to, 5.0) && near (second[1].source, 2.5),
               "2e passage : la prise 1 terminée reste affichée sur toute la boucle, au-dessus de la prise 2 en cours"_fr);

        auto third = ArrangeCanvas::getRecordingBands (4.0, 9.5, true, 4.0, 6.5);
        check (third.size() == 2 && ! third[0].live && third[0].pass == 2 && near (third[0].source, 2.5)
                 && third[1].live && third[1].pass == 3 && near (third[1].to, 4.5) && near (third[1].source, 5.0),
               "3e passage : c'est la prise 2 (celle qui vient de finir) qui reste affichée, son propre son"_fr);

        auto plain = ArrangeCanvas::getRecordingBands (1.0, 3.0, false, 4.0, 6.5);
        check (plain.size() == 1 && plain[0].live && plain[0].pass == 0 && near (plain[0].from, 1.0) && near (plain[0].to, 3.0),
               "Sans boucle : une seule bande, du début de l'enregistrement à la tête de lecture"_fr);
        next();
    });

    //==============================================================================
    // Correction A, 3) Allumer / éteindre la boucle directement sur la règle : double-clic sur la zone de boucle
    steps.push_back ([sp, check, info] (std::function<void()> next)
    {
        info ("--- Correction A, 3) : allumer / éteindre la boucle sur la règle ---"_fr);
        auto* edit = sp->getEdit();
        auto* av = sp->getArrangeView();

        if (edit == nullptr || av == nullptr)
        {
            check (false, "Boucle sur la règle : la session est ouverte"_fr);
            next();
            return;
        }

        auto& vs = av->getViewState();
        auto& ruler = av->getRuler();
        auto& tr = edit->getTransport();
        vs.setPixelsPerSecond (60.0, 0.0f);
        vs.setViewStart (0.0);
        tr.setLoopRange ({ te::TimePosition::fromSeconds (4.0), te::TimePosition::fromSeconds (8.0) });
        tr.looping = true;
        tr.setPosition (te::TimePosition::fromSeconds (0.5));

        // Un vrai double-clic : deux clics (le 2e compte 2), puis le double-clic
        auto doubleClick = [&ruler] (juce::Point<float> p)
        {
            auto send = [&ruler, p] (int what, int clicks)
            {
                const auto mods = what == 1 ? juce::ModifierKeys() : juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
                const auto now = juce::Time::getCurrentTime();
                juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                    &ruler, &ruler, now, p, now, clicks, false);

                if (what == 0) ruler.mouseDown (e);
                else if (what == 1) ruler.mouseUp (e);
                else ruler.mouseDoubleClick (e);
            };

            send (0, 1); send (1, 1);
            send (0, 2); send (1, 2); send (2, 2);
        };

        auto rangeIs = [&tr] (double a, double b) { return std::abs (tr.getLoopRange().getStart().inSeconds() - a) < 0.002
                                                             && std::abs (tr.getLoopRange().getEnd().inSeconds() - b) < 0.002; };
        const juce::Point<float> inside (vs.timeToX (6.0), 12.0f);

        doubleClick (inside);
        check (! tr.looping.get() && rangeIs (4.0, 8.0) && std::abs (tr.getPosition().inSeconds() - 0.5) < 0.01,
               "Double-clic sur la boucle : elle s'éteint, la zone reste, la tête de lecture ne bouge pas"_fr);

        doubleClick (inside);
        check (tr.looping.get() && rangeIs (4.0, 8.0) && std::abs (tr.getPosition().inSeconds() - 0.5) < 0.01,
               "Double-clic à nouveau (boucle éteinte) : elle se rallume, même zone"_fr);

        // Le reste ne change pas : glisser déplace, tirer un bord redimensionne, un simple clic place la tête
        const double barSeconds = edit->tempoSequence.toTime (te::BeatPosition::fromBeats ((double) EditHelpers::getTimeSigNumerator (*edit))).inSeconds();
        dragMouse (ruler, inside, { vs.timeToX (6.0 + barSeconds) + 2.0f, 12.0f });
        const auto moved = tr.getLoopRange();
        check (tr.looping.get() && std::abs (moved.getLength().inSeconds() - 4.0) < 0.002 && moved.getStart().inSeconds() > 4.5,
               "Après le double-clic, glisser la boucle la déplace toujours (même longueur)"_fr);

        dragMouse (ruler, { vs.timeToX (moved.getEnd().inSeconds()) - 1.0f, 12.0f }, { vs.timeToX (moved.getEnd().inSeconds() + barSeconds) + 2.0f, 12.0f });
        check (tr.getLoopRange().getLength().inSeconds() > 4.5 && std::abs (tr.getLoopRange().getStart().inSeconds() - moved.getStart().inSeconds()) < 0.002,
               "Tirer le bord droit l'agrandit toujours"_fr);

        clickMouse (ruler, { vs.timeToX (tr.getLoopRange().getStart().inSeconds() + 1.0), 12.0f });
        check (tr.looping.get() && std::abs (tr.getPosition().inSeconds() - (tr.getLoopRange().getStart().inSeconds() + 1.0)) < 0.05,
               "Un simple clic dans la boucle place la tête de lecture, la boucle reste allumée"_fr);

        tr.looping = false;
        next();
    });
}
