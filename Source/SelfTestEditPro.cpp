// =============================================================================
//  Tests automatiques de la V6, étape 5 (prises et édition) :
//  ep1) les fondus enchaînés aux raccords entre prises (pas de creux, le montage ne bouge pas) ;
//  ep2) récupérer une prise supprimée (aussi après avoir rouvert le projet) ;
//  ep3) les repères : poser, aller au suivant / précédent, renommer, déplacer à la souris, supprimer, projet ;
//  ep4) décaler finement les clips (10 ms, un pas de grille) ;
//  ep5) les raccourcis clavier personnalisables (gardés, rechargés, remis à l'origine), fenêtre en français.
// =============================================================================

#include "SelfTestKit.h"
#include "Lanes.h"
#include "Markers.h"
#include "Shortcuts.h"
#include "Tracks.h"
#include "ClipEdit.h"

using namespace SelfTestKit;

namespace EditProTest
{
    /** Un son de 1 kHz : sinus (phase 0) ou cosinus (phase 90°). Mélangés à puissance constante,
        les deux donnent exactement la même amplitude : un creux au raccord se voit tout de suite. */
    bool writeWave (const juce::File& f, double seconds, float amplitude, bool cosine)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24));

        if (writer == nullptr)
            return false;

        const int len = (int) (44100.0 * seconds);
        juce::AudioBuffer<float> b (1, len);

        for (int i = 0; i < len; ++i)
        {
            const double ph = juce::MathConstants<double>::twoPi * 1000.0 * i / 44100.0;
            b.setSample (0, i, amplitude * (float) (cosine ? std::cos (ph) : std::sin (ph)));
        }

        return writer->writeFromAudioSampleBuffer (b, 0, len);
    }

    /** L'amplitude du son (fenêtres de 4 ms) entre t1 et t2 : la plus petite et la plus grande, en dB. */
    std::pair<double, double> envelopeRange (te::Engine& engine, const juce::File& file, double t1, double t2)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

        if (reader == nullptr)
            return { -200.0, -200.0 };

        const double sr = reader->sampleRate;
        const int window = (int) (0.004 * sr);
        const auto start = (juce::int64) (t1 * sr);
        const int n = (int) ((t2 - t1) * sr) + window;
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, start, true, true);
        double lo = 1.0e9, hi = -1.0e9;

        for (int pos = 0; pos + window <= n; pos += window / 8)
        {
            double sum = 0.0;

            for (int i = 0; i < window; ++i)
                sum += (double) b.getSample (0, pos + i) * (double) b.getSample (0, pos + i);

            const double amp = std::sqrt (2.0 * sum / window);
            const double dbv = 20.0 * std::log10 (juce::jmax (1.0e-9, amp));
            lo = juce::jmin (lo, dbv);
            hi = juce::jmax (hi, dbv);
        }

        return { lo, hi };
    }

    juce::String txt (double v, int decimals = 2)    { return juce::String (v, decimals).replaceCharacter ('.', ','); }

    int countCrossfadeClips (te::AudioTrack& t)
    {
        int n = 0;

        for (auto c : t.getClips())
            if (Lanes::isCrossfadeClip (*c))
                ++n;

        return n;
    }

    /** Les morceaux gardés : « voie début-fin » (en secondes). */
    juce::String kept (te::AudioTrack& t)
    {
        juce::StringArray parts;
        juce::Array<te::Clip*> list;

        for (int lane = 0; lane < Lanes::getNumLanes (t); ++lane)
            for (auto c : Lanes::getClipsOnLane (t, lane))
                if (Lanes::isActive (*c))
                    list.add (c);

        std::sort (list.begin(), list.end(), [] (te::Clip* a, te::Clip* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });

        for (auto c : list)
            parts.add (juce::String (Lanes::getLane (*c)) + ":" + juce::String (c->getPosition().getStart().inSeconds(), 3)
                         + "-" + juce::String (c->getPosition().getEnd().inSeconds(), 3));

        return parts.joinIntoString (" ");
    }

    te::Edit::Options copyOptions (te::Edit& edit)
    {
        edit.flushState();
        te::Edit::Options eo { edit.engine, edit.state.createCopy(), te::ProjectItemID::createNewID (te::ProjectID {}) };
        eo.role = te::Edit::forRendering;
        eo.numUndoLevelsToStore = 0;
        return eo;
    }
}

using namespace EditProTest;

void SelfTestKit::addEditProTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        te::AudioTrack::Ptr track;
        juce::File fileA, fileB;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // ep1) Les fondus enchaînés aux raccords
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        st->fileA = folder.getChildFile ("Prise raccord A.wav");
        st->fileB = folder.getChildFile ("Prise raccord B.wav");

        if (! writeWave (st->fileA, 4.0, 0.3f, false) || ! writeWave (st->fileB, 4.0, 0.3f, true))
        {
            check (false, "Fondus enchaînés : les deux prises de test s'écrivent"_fr);
            next();
            return;
        }

        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        st->track = te::getAudioTracks (edit).getLast();
        auto& t = *st->track;
        t.setName ("Test raccords");
        edit.getUndoManager().beginNewTransaction ("Test");

        for (auto& f : { st->fileA, st->fileB })
            if (auto c = EditHelpers::insertAudioFile (t, f, 0_tp))
                Lanes::placeNewClip (t, *c);

        // Prise A au début, prise B ensuite : un raccord à 2,000 s
        Lanes::activateRange (t, 0, { 0_tp, te::TimePosition::fromSeconds (2.0) });
        const auto pieces = kept (t);
        const int extra = countCrossfadeClips (t);
        te::AudioClipBase* b = nullptr;

        for (auto c : Lanes::getClipsOnLane (t, 1))
            if (Lanes::isActive (*c))
                b = dynamic_cast<te::AudioClipBase*> (c);

        check (Lanes::getNumLanes (t) == 2 && pieces == "0:0.000-2.000 1:2.000-4.000" && extra == 1 && b != nullptr
                 && std::abs (b->getFadeIn().inSeconds() - 0.010) < 1.0e-6 && b->getFadeInType() == te::AudioFadeCurve::convex,
               "Raccord entre deux prises : le montage reste exact ("_fr + pieces + "), un fondu enchaîné de 10 ms est posé ("
                 + juce::String (extra) + " bout ajouté, invisible)");

        auto file = outDir.getChildFile ("raccord-fondu.wav");

        renderTracks (edit, { &t }, 4.0, file, [sp, st, check, info, outDir, file, next] (bool ok)
        {
            auto& engine = sp->getEdit()->engine;
            const auto ref = envelopeRange (engine, file, 1.0, 1.5);
            const auto join = envelopeRange (engine, file, 1.97, 2.03);
            const double dip = ref.first - join.first, bump = join.second - ref.second;
            check (ok && dip < 0.5 && bump < 0.5,
                   "Au raccord, le son ne creuse pas : amplitude "_fr + txt (join.first) + " à " + txt (join.second) + " dB (ailleurs "
                     + txt (ref.first) + " dB) ; fondu à puissance constante");

            // Pour comparer : les petits fondus d'avant (sans chevauchement) creusent le son au raccord
            auto& t = *st->track;
            sp->getEdit()->getUndoManager().beginNewTransaction ("Test");
            Lanes::setCompFadeSeconds (t, 0.0);
            auto shortFile = outDir.getChildFile ("raccord-court.wav");

            renderTracks (*sp->getEdit(), { &t }, 4.0, shortFile, [sp, st, check, shortFile, ref, next] (bool ok2)
            {
                auto& eng = sp->getEdit()->engine;
                const auto j2 = envelopeRange (eng, shortFile, 1.97, 2.03);
                check (ok2 && ref.first - j2.first > 6.0 && countCrossfadeClips (*st->track) == 0,
                       "Avec les petits fondus sans chevauchement (réglage « court »), le creux est de "_fr + txt (ref.first - j2.first, 1)
                         + " dB : le fondu enchaîné l'évite");

                auto& t2 = *st->track;
                sp->getEdit()->getUndoManager().beginNewTransaction ("Test");
                Lanes::setCompFadeSeconds (t2, 0.010);

                // Changer le montage : les fondus suivent ; sans raccord, plus de bout ajouté et plus de fondu
                Lanes::activateRange (t2, 1, { te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (2.0) });
                const auto moved = kept (t2);
                const int afterMove = countCrossfadeClips (t2);
                sp->getEdit()->getUndoManager().beginNewTransaction ("Toute la prise");
                Lanes::activateWholeLane (t2, 0);
                const int whole = countCrossfadeClips (t2);
                float fadeOutA = -1.0f;

                for (auto c : Lanes::getClipsOnLane (t2, 0))
                    if (auto a = dynamic_cast<te::AudioClipBase*> (c))
                        fadeOutA = (float) a->getFadeOut().inSeconds();

                check (moved == "0:0.000-1.000 1:1.000-4.000" && afterMove == 1 && whole == 0 && fadeOutA == 0.0f,
                       "Les fondus suivent le montage (raccord déplacé à 1 s : "_fr + moved + ") ; prise entière : aucun bout ajouté, aucun fondu laissé");

                // Annuler revient au raccord à 1 s, avec son fondu
                sp->getEdit()->undo();
                check (kept (t2) == "0:0.000-1.000 1:1.000-4.000" && countCrossfadeClips (t2) == 1,
                       "Annuler remet le raccord et son fondu enchaîné ("_fr + kept (t2) + ")");
                next();
            });
        });
    });

    //==============================================================================
    // ep2) Récupérer une prise supprimée
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->track;
        edit.getUndoManager().beginNewTransaction ("Supprimer une prise");
        const int takeB = Lanes::getTakesOnLane (t, 1).getFirst();
        Lanes::deleteTake (t, 1, takeB);
        const auto afterDelete = kept (t);
        const auto deleted = Lanes::getDeletedTakes (t);

        check (Lanes::getNumLanes (t) == 1 && afterDelete == "0:0.000-4.000" && deleted.size() == 1
                 && std::abs (deleted[0].range.getEnd().inSeconds() - 4.0) < 0.01,
               "Supprimer une prise : elle part du montage ("_fr + afterDelete + ") mais reste récupérable (« "
                 + (deleted.isEmpty() ? juce::String() : deleted[0].name) + " », supprimée le " + (deleted.isEmpty() ? juce::String() : deleted[0].when) + ")");

        // Enregistré dans le projet : la prise supprimée se récupère aussi après réouverture
        auto copy = te::Edit::createEdit (copyOptions (edit));
        int inCopy = -1;

        if (copy != nullptr)
            for (auto ct : te::getAudioTracks (*copy))
                if (ct->itemID == t.itemID)
                    inCopy = Lanes::getDeletedTakes (*ct).size();

        copy.reset();
        check (inCopy == 1, "La prise supprimée est gardée dans le projet (retrouvée après réouverture)"_fr);

        edit.getUndoManager().beginNewTransaction ("Récupérer une prise");
        const bool restored = Lanes::restoreDeletedTake (t, deleted.isEmpty() ? -1 : deleted[0].index);
        int clipsOnLane1 = 0, activeOnLane1 = 0;

        for (auto c : Lanes::getClipsOnLane (t, 1))
        {
            ++clipsOnLane1;

            if (Lanes::isActive (*c))
                ++activeOnLane1;
        }

        check (restored && Lanes::getNumLanes (t) == 2 && clipsOnLane1 == 1 && activeOnLane1 == 0 && Lanes::getDeletedTakes (t).isEmpty()
                 && kept (t) == "0:0.000-4.000",
               "Récupérer la prise : elle revient dans un couloir, sans changer ce qu'on entend ("_fr + kept (t) + ") ; on choisit ensuite ses passages");

        // Et elle redevient jouable comme les autres
        Lanes::activateRange (t, 1, { te::TimePosition::fromSeconds (3.0), te::TimePosition::fromSeconds (4.0) });

        check (kept (t) == "0:0.000-3.000 1:3.000-4.000" && countCrossfadeClips (t) == 1,
               "La prise récupérée se choisit comme les autres ("_fr + kept (t) + ", avec son fondu enchaîné)");
        next();
    });

    //==============================================================================
    // ep3) Les repères
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& tc = edit.getTransport();
        const int before = Markers::getAll (edit).size();
        auto& cm = sp->getCommandManager();

        tc.setPosition (te::TimePosition::fromSeconds (1.0));
        cm.invokeDirectly (CommandIDs::addMarker, false);
        tc.setPosition (te::TimePosition::fromSeconds (3.0));
        cm.invokeDirectly (CommandIDs::addMarker, false);
        auto all = Markers::getAll (edit);

        check (all.size() == before + 2 && Markers::getName (*all.getLast()).startsWith ("Rep")
                 && std::abs (Markers::getTime (*all.getLast()).inSeconds() - 3.0) < 0.001,
               "Touche M : un repère à la tête de lecture ("_fr + Markers::describe (edit) + ")");

        // Aller de l'un à l'autre (Maj+N, Maj+B)
        tc.setPosition (0_tp);
        cm.invokeDirectly (CommandIDs::nextMarker, false);
        const double p1 = tc.getPosition().inSeconds();
        cm.invokeDirectly (CommandIDs::nextMarker, false);
        const double p2 = tc.getPosition().inSeconds();
        cm.invokeDirectly (CommandIDs::previousMarker, false);
        const double p3 = tc.getPosition().inSeconds();
        check (std::abs (p1 - 1.0) < 0.001 && std::abs (p2 - 3.0) < 0.001 && std::abs (p3 - 1.0) < 0.001,
               "Maj+N / Maj+B : repère suivant, suivant, précédent ("_fr + txt (p1) + " s, " + txt (p2) + " s, " + txt (p3) + " s)");

        // Renommer, puis déplacer à la souris dans la règle
        all = Markers::getAll (edit);
        auto* first = all[before];
        edit.getUndoManager().beginNewTransaction ("Renommer");
        Markers::rename (*first, "Respiration");

        auto* view = sp->getArrangeView();
        auto& vs = view->getViewState();
        auto& ruler = view->getRuler();
        const bool snapWas = vs.snapEnabled;
        vs.snapEnabled = false;
        vs.setViewStart (0.0);
        const juce::Point<float> from (vs.timeToX (1.0) + 6.0f, (float) ruler.getHeight() - 7.0f);
        const juce::Point<float> to (vs.timeToX (1.5) + 6.0f, from.y);
        const bool onLabel = ruler.markerAt (from) == first;
        dragMouse (ruler, from, to);
        const double movedTo = Markers::getTime (*first).inSeconds();

        // Un simple clic sur le repère : la tête de lecture y va
        tc.setPosition (0_tp);
        const juce::Point<float> at (vs.timeToX (movedTo) + 6.0f, from.y);
        clickMouse (ruler, at);
        const double clickedTo = tc.getPosition().inSeconds();
        vs.snapEnabled = snapWas;

        check (onLabel && Markers::getName (*first) == "Respiration" && std::abs (movedTo - 1.5) < 0.01 && std::abs (clickedTo - movedTo) < 0.001,
               "Dans la règle : glisser le repère « Respiration » le déplace ("_fr + txt (movedTo) + " s), un clic dessus y amène la tête de lecture ("
                 + txt (clickedTo) + " s)");

        // Enregistrés dans le projet
        auto copy = te::Edit::createEdit (copyOptions (edit));
        const auto described = copy != nullptr ? Markers::describe (*copy) : juce::String();
        copy.reset();
        check (described == Markers::describe (edit) && described.contains ("Respiration"),
               "Les repères sont enregistrés dans le projet ("_fr + described + ")");

        // Capture de la fenêtre projet avec ses repères
        view->repaint();

        juce::Timer::callAfterDelay (300, [sp, st, check, outDir, before, next]
        {
            auto& e = *sp->getEdit();
            const bool captured = saveSnapshot (*sp->getArrangeView(), outDir.getChildFile ("capture-fx-reperes.png"));

            // Supprimer, puis Annuler
            auto all2 = Markers::getAll (e);
            e.getUndoManager().beginNewTransaction ("Supprimer le repère");
            Markers::remove (*all2.getLast());
            const int afterRemove = Markers::getAll (e).size();
            e.undo();
            const int afterUndo = Markers::getAll (e).size();
            check (captured && afterRemove == before + 1 && afterUndo == before + 2,
                   "Supprimer un repère, puis Annuler le remet (capture-fx-reperes.png)"_fr);

            // Ménage
            for (auto m : Markers::getAll (e))
                Markers::remove (*m);

            next();
        });
    });

    //==============================================================================
    // ep4) Décaler finement les clips
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto f = folder.getChildFile ("Clip decalage.wav");
        writeTone (f, 440.0, 1.0, 0.2f, 1);
        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        auto t = te::getAudioTracks (edit).getLast();
        t->setName ("Test décalage"_fr);
        te::Clip* clip = nullptr;

        if (auto c = EditHelpers::insertAudioFile (*t, f, te::TimePosition::fromSeconds (2.0)))
        {
            Lanes::placeNewClip (*t, *c);
            clip = c.get();
        }

        if (clip == nullptr)
        {
            check (false, "Décalage fin : le clip de test se crée"_fr);
            next();
            return;
        }

        auto& sm = sp->getSelectionManager();
        sm.selectOnly (clip);
        auto& cm = sp->getCommandManager();
        cm.invokeDirectly (CommandIDs::nudgeRight, false);
        auto findClip = [t] () -> te::Clip* { for (auto c : t->getClips()) if (! c->isMuted() && ! Lanes::isCrossfadeClip (*c)) return c; return nullptr; };
        const double s1 = findClip() != nullptr ? findClip()->getPosition().getStart().inSeconds() : -1.0;
        cm.invokeDirectly (CommandIDs::nudgeLeft, false);
        cm.invokeDirectly (CommandIDs::nudgeLeft, false);
        const double s2 = findClip() != nullptr ? findClip()->getPosition().getStart().inSeconds() : -1.0;

        auto& vs = sp->getArrangeView()->getViewState();
        const double gridStep = vs.getGridBeats() * vs.getSecondsPerBeat();
        cm.invokeDirectly (CommandIDs::nudgeRightGrid, false);
        const double s3 = findClip() != nullptr ? findClip()->getPosition().getStart().inSeconds() : -1.0;

        check (std::abs (s1 - 2.010) < 1.0e-4 && std::abs (s2 - 1.990) < 1.0e-4 && std::abs (s3 - (1.990 + gridStep)) < 1.0e-4,
               "Cmd+flèches : le clip avance ou recule de 10 ms ("_fr + txt (s1, 3) + " s, puis " + txt (s2, 3) + " s) ; avec Maj, d'un pas de grille ("
                 + txt (s3, 3) + " s, pas de " + txt (gridStep * 1000.0, 0) + " ms)");

        // Annuler revient en arrière, un décalage à la fois
        edit.undo();
        const double s4 = findClip() != nullptr ? findClip()->getPosition().getStart().inSeconds() : -1.0;
        check (std::abs (s4 - 1.990) < 1.0e-4, "Annuler défait le dernier décalage ("_fr + txt (s4, 3) + " s)");

        sm.deselectAll();
        Tracks::deleteTracks (edit, { t });
        next();
    });

    //==============================================================================
    // ep5) Les raccourcis clavier personnalisables
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& cm = sp->getCommandManager();
        auto* km = cm.getKeyMappings();
        const auto describedN = Shortcuts::describe (juce::KeyPress ('n', juce::ModifierKeys::shiftModifier, 0));
        const auto describedSpace = Shortcuts::describe (juce::KeyPress (juce::KeyPress::spaceKey));

        check (describedN.containsIgnoreCase ("N") && (describedN.contains ("Maj") || describedN.contains (juce::String::charToString (0x21e7)))
                 && (describedSpace == "Espace" || describedSpace == juce::String::charToString (0x2423)),
               "Les touches sont décrites en français (« "_fr + describedN + " », « " + describedSpace + " »)");

        // Changer la touche de « Poser un repère » : K au lieu de M
        km->removeKeyPress (CommandIDs::addMarker, 0);
        km->addKeyPress (CommandIDs::addMarker, juce::KeyPress ('k'));
        Shortcuts::save (cm);

        // Comme au prochain lancement : touches d'origine, puis celles de l'utilisateur
        km->resetToDefaultMappings();
        const bool defaultM = km->containsMapping (CommandIDs::addMarker, juce::KeyPress ('m'));
        Shortcuts::load (cm);
        const bool hasK = km->containsMapping (CommandIDs::addMarker, juce::KeyPress ('k'));
        const bool stillM = km->containsMapping (CommandIDs::addMarker, juce::KeyPress ('m'));
        const bool othersKept = km->containsMapping (CommandIDs::nextMarker, juce::KeyPress ('n', juce::ModifierKeys::shiftModifier, 0));

        check (defaultM && hasK && ! stillM && othersKept,
               "Une touche changée (K pour « Poser un repère ») est gardée et revient au lancement suivant, les autres ne bougent pas"_fr);

        // Revenir aux touches d'origine
        Shortcuts::resetToDefaults (cm);
        km->resetToDefaultMappings();
        Shortcuts::load (cm);
        check (km->containsMapping (CommandIDs::addMarker, juce::KeyPress ('m')) && ! km->containsMapping (CommandIDs::addMarker, juce::KeyPress ('k')),
               "« Revenir aux touches d'origine » remet M (et l'oublie pour les lancements suivants)"_fr);

        // La fenêtre, en français
        cm.invokeDirectly (CommandIDs::editShortcuts, false);

        juce::Timer::callAfterDelay (600, [sp, check, outDir, next]
        {
            juce::Component* window = nullptr;

            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (auto* c = juce::Desktop::getInstance().getComponent (i); c != nullptr && c->getName() == "Raccourcis clavier")
                    window = c;

            bool french = false;

            if (window != nullptr)
            {
                std::function<void (juce::Component&)> scan = [&] (juce::Component& c)
                {
                    if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == "Revenir aux touches d'origine"_fr)
                        french = true;

                    for (auto* child : c.getChildren())
                        scan (*child);
                };

                scan (*window);
            }

            const bool captured = window != nullptr && saveSnapshot (*window, outDir.getChildFile ("capture-fx-raccourcis.png"));
            check (window != nullptr && french && captured,
                   "Studio > Raccourcis clavier... ouvre la fenêtre des touches, en français (capture-fx-raccourcis.png)"_fr);

            if (auto* dw = dynamic_cast<juce::DialogWindow*> (window))
                dw->exitModalState (0);

            juce::Timer::callAfterDelay (200, next);
        });
    });

    // Ménage : la piste des raccords
    steps.push_back ([sp, st] (std::function<void()> next)
    {
        if (sp != nullptr && st->track != nullptr)
            Tracks::deleteTracks (*sp->getEdit(), { st->track.get() });

        st->track = nullptr;
        next();
    });
}
