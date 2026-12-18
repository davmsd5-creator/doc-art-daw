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
}
