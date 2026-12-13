// =============================================================================
//  Tests automatiques de la V6, étape 7 (sécurité des projets) :
//  pj1) la sauvegarde automatique (écrite, pas de doublon, 10 au plus, plus récente que la session, récupérée, écartée) ;
//  pj2) le témoin « session ouverte » (récupération après incident) ;
//  pj3) les fichiers audio manquants : repérés, retrouvés dans un dossier, aussi pour une prise supprimée ;
//  pj4) rassembler les fichiers audio rangés ailleurs ;
//  pj5) l'historique des modifications (revenir à n'importe quel moment) ;
//  pj6) enregistrer une nouvelle version.
// =============================================================================

#include "SelfTestKit.h"
#include "ProjectSafety.h"
#include "HistoryPanel.h"
#include "Lanes.h"
#include "Tracks.h"
#include "VocalSession.h"

using namespace SelfTestKit;

namespace ProjectTest
{
    te::AudioTrack* addTrackWithFile (te::Edit& edit, const juce::String& name, const juce::File& file, double start)
    {
        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        auto t = te::getAudioTracks (edit).getLast();
        t->setName (name);

        if (auto c = EditHelpers::insertAudioFile (*t, file, te::TimePosition::fromSeconds (start)))
            Lanes::placeNewClip (*t, *c);

        return t;
    }

    te::WaveAudioClip* firstClip (te::AudioTrack& t)
    {
        for (auto c : t.getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && ! Lanes::isCrossfadeClip (*w))
                return w;

        return nullptr;
    }
}

using namespace ProjectTest;

void SelfTestKit::addProjectTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        te::AudioTrack::Ptr track, ext;
        juce::String beatName;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // pj1) La sauvegarde automatique
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        const auto file = sp->getSessionFile();
        auto* beat = VocalSession::findTrack (edit, VocalSession::Role::beat);
        st->beatName = beat->getName();
        ProjectSafety::getAutosaveFolder (file).deleteRecursively();

        edit.getUndoManager().beginNewTransaction ("Renommer");
        beat->setName ("Beat (auto 1)");
        const auto f1 = ProjectSafety::writeAutosave (edit, file);
        const auto again = ProjectSafety::writeAutosave (edit, file);

        check (f1.existsAsFile() && f1.isAChildOf (ProjectSafety::getAutosaveFolder (file)) && again == juce::File(),
               "Sauvegarde automatique : une copie dans « Sauvegardes automatiques » ("_fr + f1.getFileName()
                 + "), pas de copie en double si rien n'a changé");

        // Au plus 10
        for (int i = 2; i <= 13; ++i)
        {
            beat->setName ("Beat (auto " + juce::String (i) + ")");
            ProjectSafety::writeAutosave (edit, file);
        }

        const auto all = ProjectSafety::getAutosaves (file);
        check (all.size() == ProjectSafety::maxAutosaves, "On garde les "_fr + juce::String (ProjectSafety::maxAutosaves)
                                                            + " dernières sauvegardes automatiques (" + juce::String (all.size()) + ")");

        // Plus récente que la session enregistrée (enregistrée il y a une minute) : proposée, et elle contient les modifications
        file.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::minutes (1.0));
        const auto newer = ProjectSafety::findNewerAutosave (file);
        auto recovered = newer != juce::File() ? ProjectSafety::loadAutosave (edit.engine, newer, file) : nullptr;
        juce::String recoveredName;
        bool soundFound = false;

        if (recovered != nullptr)
        {
            if (auto* rb = VocalSession::findTrack (*recovered, VocalSession::Role::beat))
            {
                recoveredName = rb->getName();

                if (auto* c = firstClip (*rb))
                    soundFound = c->getSourceFileReference().getFile().existsAsFile();
            }
        }

        recovered.reset();
        check (newer == all.getFirst() && recoveredName == "Beat (auto 13)" && soundFound,
               "Récupérer : la dernière sauvegarde automatique rouvre la session avec ses dernières modifications (« "_fr + recoveredName
                 + " ») et retrouve ses sons");

        // « Ne pas enregistrer » : elles ne sont plus proposées (mais gardées de côté)
        ProjectSafety::discardNewerAutosaves (file);
        const auto ignored = ProjectSafety::getAutosaveFolder (file).findChildFiles (juce::File::findFiles, false, "*.docart-ignoree");
        check (ProjectSafety::findNewerAutosave (file) == juce::File() && ignored.size() == ProjectSafety::maxAutosaves,
               "« Ne pas enregistrer » : ces sauvegardes ne sont plus proposées (gardées de côté : "_fr + juce::String (ignored.size()) + ")");

        beat->setName (st->beatName);
        next();
    });

    //==============================================================================
    // pj2) Le témoin « session ouverte »
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        const auto file = sp->getSessionFile();
        const auto whileOpen = ProjectSafety::getUnclosedProject();
        ProjectSafety::markClosed();
        const auto afterClose = ProjectSafety::getUnclosedProject();
        ProjectSafety::markOpen (file);

        check (whileOpen == file && afterClose == juce::File(),
               "Témoin « session ouverte » : posé tant que la session est ouverte (au démarrage suivant, s'il est encore là, le studio propose de la récupérer), enlevé à la fermeture"_fr);
        next();
    });

    //==============================================================================
    // pj3) Les fichiers audio manquants
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto audio = folder.getChildFile ("Audio");
        auto f1 = audio.getChildFile ("Son a retrouver.wav");
        auto f2 = audio.getChildFile ("Prise a retrouver.wav");
        writeTone (f1, 440.0, 2.0, 0.25f, 1);
        writeTone (f2, 660.0, 2.0, 0.25f, 1);

        edit.getUndoManager().beginNewTransaction ("Test");
        st->track = addTrackWithFile (edit, "Fichiers manquants", f1, 0.0);
        auto& t = *st->track;

        // Une deuxième prise par-dessus, supprimée ensuite (elle reste récupérable)
        if (auto c = EditHelpers::insertAudioFile (t, f2, 0_tp))
            Lanes::placeNewClip (t, *c);

        const int lane2 = Lanes::getNumLanes (t) - 1;
        Lanes::deleteTake (t, lane2, Lanes::getTakesOnLane (t, lane2).getFirst());

        // Les deux fichiers « déménagent » ailleurs (session copiée sans son dossier Audio, disque rangé...)
        auto elsewhere = outDir.getChildFile ("Ailleurs").getChildFile ("Sous-dossier");
        elsewhere.deleteRecursively();
        elsewhere.createDirectory();
        f1.moveFileTo (elsewhere.getChildFile (f1.getFileName()));
        f2.moveFileTo (elsewhere.getChildFile (f2.getFileName()));

        const auto missing = ProjectSafety::findMissingFiles (edit);
        const auto text = ProjectSafety::describeMissingFiles (missing);
        check (missing.size() == 2 && text.contains ("Son a retrouver.wav") && text.contains ("supprim"),
               "Fichiers audio manquants repérés : "_fr + text);

        edit.getUndoManager().beginNewTransaction ("Retrouver");
        const int found = ProjectSafety::relinkMissingFiles (edit, outDir.getChildFile ("Ailleurs"), folder);
        auto* clip = firstClip (t);
        const bool back = clip != nullptr && clip->getSourceFileReference().getFile().existsAsFile()
                            && clip->getSourceFileReference().getFile().isAChildOf (folder);

        check (found == 2 && back && ProjectSafety::findMissingFiles (edit).isEmpty(),
               "Rechercher les fichiers manquants : "_fr + juce::String (found) + " retrouvés dans un sous-dossier, copiés dans le dossier Audio de la session, clips raccrochés");

        // La prise supprimée aussi : récupérée, elle retrouve son son
        const auto deleted = Lanes::getDeletedTakes (t);
        edit.getUndoManager().beginNewTransaction ("Récupérer");
        const bool restored = ! deleted.isEmpty() && Lanes::restoreDeletedTake (t, deleted[0].index);
        bool restoredSound = false;

        for (auto c : Lanes::getClipsOnLane (t, Lanes::getNumLanes (t) - 1))
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                restoredSound = w->getSourceFileReference().getFile().existsAsFile();

        check (restored && restoredSound, "La prise supprimée a aussi retrouvé son fichier : récupérée, elle a du son"_fr);

        // Le son revient vraiment
        auto render = outDir.getChildFile ("fichier-retrouve.wav");

        renderTracks (edit, { &t }, 2.0, render, [sp, st, check, render, next] (bool ok)
        {
            const double a = toneAmplitude (sp->getEdit()->engine, render, 440.0, 0.3, 1.5);
            check (ok && a > 0.05, "Le clip raccroché joue à nouveau (amplitude "_fr + juce::String (a, 3) + ")");
            next();
        });
    });

    //==============================================================================
    // pj4) Rassembler les fichiers rangés ailleurs
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto external = outDir.getChildFile ("Externe").getChildFile ("Son externe.wav");
        external.getParentDirectory().createDirectory();
        writeTone (external, 550.0, 1.0, 0.2f, 1);

        edit.getUndoManager().beginNewTransaction ("Test");
        st->ext = addTrackWithFile (edit, "Son externe", external, 0.0);
        const auto before = ProjectSafety::findExternalFiles (edit, folder);
        const int copied = ProjectSafety::gatherFiles (edit, folder);
        auto* clip = firstClip (*st->ext);
        const auto now = clip != nullptr ? clip->getSourceFileReference().getFile() : juce::File();

        check (before.contains (external) && copied >= 1 && now.isAChildOf (folder) && now.existsAsFile() && external.existsAsFile()
                 && ! ProjectSafety::findExternalFiles (edit, folder).contains (external),
               "Rassembler les fichiers : le son rangé ailleurs est copié dans le dossier Audio de la session ("_fr + now.getFileName()
                 + "), l'original n'est pas touché");
        next();
    });

    //==============================================================================
    // pj5) L'historique des modifications
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->ext;
        const auto original = t.getName();
        auto& um = edit.getUndoManager();
        um.clearUndoHistory();

        for (int i = 1; i <= 3; ++i)
        {
            um.beginNewTransaction ("Renommer la piste " + juce::String (i));
            t.setName ("Historique " + juce::String (i));
        }

        um.beginNewTransaction();
        HistoryPanel panel (edit);
        const auto entries = panel.getEntries();
        const bool listed = entries.size() == 4 && entries[1] == "Renommer la piste 1" && entries[3] == "Renommer la piste 3"
                              && panel.getCurrentIndex() == 3;

        panel.goTo (1);
        const auto at1 = t.getName();
        const int index1 = panel.getCurrentIndex();
        const int rows = panel.getEntries().size();
        panel.goTo (0);
        const auto at0 = t.getName();
        panel.goTo (3);
        const auto at3 = t.getName();

        check (listed && at1 == "Historique 1" && index1 == 1 && rows == 4 && at0 == original && at3 == "Historique 3",
               "Historique : chaque modification est listée ("_fr + juce::String (entries.size() - 1) + "), un clic ramène la session à ce moment (« "
                 + at1 + " »), au début (« " + at0 + " ») ou de nouveau à la fin (« " + at3 + " »)");

        // La fenêtre
        sp->getCommandManager().invokeDirectly (CommandIDs::showHistory, false);

        juce::Timer::callAfterDelay (500, [sp, check, outDir, next]
        {
            juce::Component* window = nullptr;

            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (auto* c = juce::Desktop::getInstance().getComponent (i); c != nullptr && c->getName() == "Historique des modifications")
                    window = c;

            const bool captured = window != nullptr && saveSnapshot (*window, outDir.getChildFile ("capture-fx-historique.png"));
            check (captured, "Édition > Historique des modifications... ouvre la fenêtre (capture-fx-historique.png)"_fr);

            if (auto* dw = dynamic_cast<juce::DialogWindow*> (window))
                dw->exitModalState (0);

            juce::Timer::callAfterDelay (200, next);
        });
    });

    //==============================================================================
    // pj6) Enregistrer une nouvelle version
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        // Ménage avant : les pistes de test
        for (auto t : { st->track, st->ext })
            if (t != nullptr)
                Tracks::deleteTracks (*sp->getEdit(), { t.get() });

        st->track = st->ext = nullptr;

        const auto before = sp->getSessionFile();
        sp->getCommandManager().invokeDirectly (CommandIDs::saveNewVersion, false);

        juce::Timer::callAfterDelay (300, [sp, check, before, next]
        {
            const auto after = sp->getSessionFile();
            bool beatSound = false;

            if (auto* beat = VocalSession::findTrack (*sp->getEdit(), VocalSession::Role::beat))
                if (auto* c = firstClip (*beat))
                    beatSound = c->getSourceFileReference().getFile().existsAsFile();

            check (after != before && after.getParentDirectory() == before.getParentDirectory() && before.existsAsFile() && after.existsAsFile()
                     && after.getFileNameWithoutExtension().endsWith ("-02") && beatSound,
                   "Enregistrer une nouvelle version : « "_fr + after.getFileName() + " » dans le même dossier (la précédente reste intacte), les sons sont là");
            next();
        });
    });
}
