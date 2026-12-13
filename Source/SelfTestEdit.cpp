// =============================================================================
//  Test automatique de l'étape 5 : éditer
//  Scinder, déplacer, copier, rallonger, raccourcir, fondus, volume des clips,
//  normaliser, presse-papiers, cadre de sélection, grille, prises, sections.
//  On passe par les vraies commandes (raccourcis) et par la souris, puis on
//  écoute le rendu pour vérifier le son.
// =============================================================================

#include "SelfTestKit.h"

using namespace SelfTestKit;

namespace
{
    struct EditTestState
    {
        te::EditItemID track1, track2, comping;
        juce::File tone440, tone660;
        int renderCount = 0;
    };

    te::Clip* clipStartingAt (te::AudioTrack* t, double seconds)
    {
        if (t == nullptr)
            return nullptr;

        for (auto c : t->getClips())
            if (! c->isMuted() && ! Lanes::isCrossfadeClip (*c) && std::abs (c->getPosition().getStart().inSeconds() - seconds) < 0.006)
                return c;

        return nullptr;
    }

    juce::Array<te::Clip*> playedClips (te::AudioTrack* t)
    {
        juce::Array<te::Clip*> list;

        if (t != nullptr)
            for (auto c : t->getClips())
                if (! c->isMuted() && ! Lanes::isCrossfadeClip (*c))
                    list.add (c);

        std::sort (list.begin(), list.end(), [] (te::Clip* a, te::Clip* b)
                   { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return list;
    }

    /** « 0.00-1.00, 2.50-4.00 » : les clips joués de la piste. */
    juce::String describeClips (te::AudioTrack* t)
    {
        juce::StringArray parts;

        for (auto c : playedClips (t))
            parts.add (juce::String (c->getPosition().getStart().inSeconds(), 2) + "-" + juce::String (c->getPosition().getEnd().inSeconds(), 2));

        return parts.joinIntoString (", ");
    }

    bool near (double a, double b, double tolerance = 0.012)    { return std::abs (a - b) <= tolerance; }
}

void SelfTestKit::addEditingTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<EditTestState>();

    auto track = [sp] (te::EditItemID id) { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), id) : nullptr; };
    auto command = [sp] (int id) { sp->getCommandManager().invokeDirectly (id, false); };
    auto viewState = [sp] () -> EditViewState& { return sp->getArrangeView()->getViewState(); };

    /** Un point dans la zone des pistes : à `seconds`, à `yInClip` pixels sous le haut du clip de la piste. */
    auto canvasPoint = [sp] (te::AudioTrack* t, double seconds, float yInClip) -> juce::Point<float>
    {
        auto& vs = sp->getArrangeView()->getViewState();

        for (auto& r : vs.getRows())
            if (r.item == t)
                return { vs.timeToX (seconds), (float) (r.y - vs.scrollY) + 3.0f + yInClip };

        return { -1000.0f, -1000.0f };
    };

    /** Rendu des pistes de test, puis vérifications sur le fichier. */
    auto render = [sp, st, outDir, track] (juce::Array<te::EditItemID> ids, double seconds, std::function<void (juce::File)> then)
    {
        juce::Array<te::Track*> tracks;

        for (auto id : ids)
            if (auto t = track (id))
                tracks.add (t);

        auto f = outDir.getChildFile ("rendu-edition-" + juce::String (++st->renderCount) + ".wav");

        renderTracks (*sp->getEdit(), tracks, seconds, f, [sp, f, then] (bool)
        {
            if (sp != nullptr)
                then (f);
        });
    };

    auto peak = [sp] (const juce::File& f, double t1, double t2) { return peakBetween (sp->getEngine(), f, t1, t2); };
    auto freq = [sp] (const juce::File& f, double t1, double t2) { return frequencyBetween (sp->getEngine(), f, t1, t2); };
    auto level = [] (float v) { return juce::String (v, 3); };

    //==============================================================================
    // e1) Deux pistes de test (sortie Master) et un son de 4 s à 440 Hz (crête 0,5)
    steps.push_back ([sp, st, check, info, track, viewState, command] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        st->tone440 = folder.getChildFile ("Edition 440.wav");
        st->tone660 = folder.getChildFile ("Edition 660.wav");
        check (writeTone (st->tone440, 440.0, 4.0, 0.5f) && writeTone (st->tone660, 660.0, 4.0, 0.5f),
               "Étape 5 : sons de test écrits (440 Hz et 660 Hz, 4 s)"_fr);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Édition"_fr;
        o.count = 2;
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);

        Tracks::NewTracks o2 = o;
        o2.name = "Comping";
        o2.count = 1;
        auto created2 = Tracks::addTracks (edit, o2, nullptr);

        if (created.size() == 2 && created2.size() == 1)
        {
            st->track1 = created[0]->itemID;
            st->track2 = created[1]->itemID;
            st->comping = created2[0]->itemID;
        }

        auto t1 = track (st->track1);
        check (t1 != nullptr && track (st->track2) != nullptr && track (st->comping) != nullptr,
               "Pistes de test « Édition 1 », « Édition 2 » et « Comping » ajoutées"_fr);

        if (t1 == nullptr)
        {
            next();
            return;
        }

        edit.getUndoManager().beginNewTransaction ("Importer");

        if (auto c = EditHelpers::insertAudioFile (*t1, st->tone440, 0_tp))
            Lanes::placeNewClip (*t1, *c);

        check (describeClips (t1) == "0.00-4.00", "Son importé sur Édition 1 : un clip de 0 à 4 s ("_fr + describeClips (t1) + ")");

        // Zoom précis (80 pixels par seconde), les pistes de test visibles
        auto& vs = viewState();
        vs.viewStart = 0.0;
        vs.setPixelsPerSecond (80.0);
        vs.scrollToShow (*track (st->comping), sp->getArrangeView()->getCanvas().getHeight());
        vs.scrollToShow (*t1, sp->getArrangeView()->getCanvas().getHeight());

        // Grille éteinte (touche J) pour placer au millimètre
        check (vs.snapEnabled, "Calage sur la grille allumé au départ"_fr);
        command (CommandIDs::toggleSnap);
        check (! vs.snapEnabled, "Touche J : calage sur la grille éteint"_fr);
        juce::Timer::callAfterDelay (300, next);
    });

    // e2) Scinder au curseur (Alt+X) : deux clips, le son passe sans creux
    steps.push_back ([sp, st, check, track, command, render, peak, freq, level] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        auto& sm = sp->getSelectionManager();
        sm.selectOnly (clipStartingAt (t1, 0.0));
        sp->getEdit()->getTransport().setPosition (te::TimePosition::fromSeconds (1.0));
        command (CommandIDs::splitAtPlayhead);

        auto right = clipStartingAt (t1, 1.0);
        check (describeClips (t1) == "0.00-1.00, 1.00-4.00" && right != nullptr && Lanes::startsAtUserCut (*right)
                 && near (right->getPosition().getOffset().inSeconds(), 1.0),
               "Scinder au curseur (Alt+X) : deux clips, le second reprend le son à 1 s ("_fr + describeClips (t1) + ")");
        check (right != nullptr && ClipEdit::getFadeIn (*right) == 0.0 && ClipEdit::getFadeOut (*clipStartingAt (t1, 0.0)) == 0.0,
               "Pas de fondu ajouté à la coupe (le son continue sans creux)"_fr);

        render ({ st->track1 }, 4.5, [check, peak, freq, level, next] (juce::File f)
        {
            check (peak (f, 0.97, 1.03) > 0.45f && std::abs (freq (f, 0.2, 0.8) - 440.0) < 15.0,
                   "Rendu : le son passe la coupe sans creux (crête autour de 1 s : "_fr + level (peak (f, 0.97, 1.03)) + ")");
            next();
        });
    });

    // e3) Annuler / Rétablir la coupe
    steps.push_back ([st, check, track, command] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        command (CommandIDs::undo);
        check (describeClips (t1) == "0.00-4.00", "Annuler : le clip est de nouveau entier ("_fr + describeClips (t1) + ")");
        command (CommandIDs::redo);
        check (describeClips (t1) == "0.00-1.00, 1.00-4.00", "Rétablir : la coupe revient ("_fr + describeClips (t1) + ")");
        next();
    });

    // e4) Alt + clic sur le clip : scinder à cet endroit (comme les ciseaux)
    steps.push_back ([sp, st, check, track, canvasPoint] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        auto& canvas = sp->getArrangeView()->getCanvas();
        clickMouse (canvas, canvasPoint (t1, 2.5, 45.0f), juce::ModifierKeys::altModifier);
        check (describeClips (t1) == "0.00-1.00, 1.00-2.50, 2.50-4.00",
               "Alt + clic sur le clip : scindé à 2,5 s ("_fr + describeClips (t1) + ")");
        next();
    });

    // e5) Glisser un clip : il se déplace (le passage de 1 à 2,5 s part à 5 s), puis Annuler / Rétablir
    steps.push_back ([sp, st, check, track, canvasPoint, command, render, peak, freq, level] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        auto& canvas = sp->getArrangeView()->getCanvas();
        sp->getSelectionManager().deselectAll();
        dragMouse (canvas, canvasPoint (t1, 1.75, 45.0f), canvasPoint (t1, 5.75, 45.0f));

        check (describeClips (t1) == "0.00-1.00, 2.50-4.00, 5.00-6.50",
               "Glisser le clip : il part de 1 s à 5 s ("_fr + describeClips (t1) + ")");

        command (CommandIDs::undo);
        const auto afterUndo = describeClips (t1);
        command (CommandIDs::redo);
        check (afterUndo == "0.00-1.00, 1.00-2.50, 2.50-4.00" && describeClips (t1) == "0.00-1.00, 2.50-4.00, 5.00-6.50",
               "Annuler puis Rétablir le déplacement"_fr);

        render ({ st->track1 }, 7.0, [check, peak, freq, level, next] (juce::File f)
        {
            check (peak (f, 1.2, 2.3) < 0.02f && peak (f, 5.2, 6.3) > 0.45f && std::abs (freq (f, 5.2, 6.3) - 440.0) < 15.0,
                   "Rendu : plus de son à l'ancienne place ("_fr + level (peak (f, 1.2, 2.3)) + "), le son est à la nouvelle ("_fr
                     + level (peak (f, 5.2, 6.3)) + ")");
            next();
        });
    });

    // e6) Alt + glisser : copie (l'original reste), puis glisser la copie sur l'autre piste
    steps.push_back ([sp, st, check, track, canvasPoint] (std::function<void()> next)
    {
        auto t1 = track (st->track1), t2 = track (st->track2);
        auto& canvas = sp->getArrangeView()->getCanvas();
        sp->getSelectionManager().deselectAll();
        dragMouse (canvas, canvasPoint (t1, 3.25, 45.0f), canvasPoint (t1, 7.75, 45.0f), juce::ModifierKeys::altModifier);

        check (describeClips (t1) == "0.00-1.00, 2.50-4.00, 5.00-6.50, 7.00-8.50",
               "Alt + glisser : copie à 7 s, l'original reste à 2,5 s ("_fr + describeClips (t1) + ")");

        sp->getSelectionManager().deselectAll();
        auto from = canvasPoint (t1, 7.75, 45.0f);
        auto to = canvasPoint (t2, 7.75, 45.0f);
        dragMouse (canvas, from, to);

        check (describeClips (t1) == "0.00-1.00, 2.50-4.00, 5.00-6.50" && describeClips (t2) == "7.00-8.50",
               "Glisser vers la piste du dessous : le clip passe sur Édition 2, au même moment ("_fr + describeClips (t2) + ")");
        next();
    });

    // e7) Raccourcir par le bord, puis rallonger (le son du fichier revient)
    steps.push_back ([sp, st, check, track, canvasPoint, render, peak, level] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        auto& canvas = sp->getArrangeView()->getCanvas();
        sp->getSelectionManager().deselectAll();
        dragMouse (canvas, canvasPoint (t1, 1.0, 50.0f) - juce::Point<float> (2.0f, 0.0f), canvasPoint (t1, 0.5, 50.0f));
        check (describeClips (t1) == "0.00-0.50, 2.50-4.00, 5.00-6.50", "Glisser le bord droit : le clip finit à 0,5 s ("_fr + describeClips (t1) + ")");

        auto a = clipStartingAt (t1, 0.0);
        sp->getEdit()->getUndoManager().beginNewTransaction ("Rallonger");
        ClipEdit::trimEnd (*a, te::TimePosition::fromSeconds (3.0));
        check (describeClips (t1) == "0.00-2.50, 2.50-4.00, 5.00-6.50",
               "Rallonger : le son du fichier revient, jusqu'au clip suivant de son couloir (2,5 s) ("_fr + describeClips (t1) + ")");

        dragMouse (canvas, canvasPoint (t1, 2.5, 50.0f) + juce::Point<float> (2.0f, 0.0f), canvasPoint (t1, 3.0, 50.0f));
        auto c = clipStartingAt (t1, 3.0);
        check (c != nullptr && near (c->getPosition().getOffset().inSeconds(), 3.0) && describeClips (t1) == "0.00-2.50, 3.00-4.00, 5.00-6.50",
               "Glisser le bord gauche : le clip commence à 3 s, son son reste à sa place ("_fr + describeClips (t1) + ")");

        render ({ st->track1 }, 7.0, [check, peak, level, next] (juce::File f)
        {
            check (peak (f, 1.2, 2.3) > 0.45f && peak (f, 2.6, 2.9) < 0.02f,
                   "Rendu : le son revenu entre 1,2 et 2,3 s (" + level (peak (f, 1.2, 2.3)) + "), silence entre 2,6 et 2,9 s ("
                     + level (peak (f, 2.6, 2.9)) + ")");
            next();
        });
    });

    // e8) Fondus : glisser la poignée en haut à gauche (fondu d'entrée), forme et fondu de sortie (menu)
    steps.push_back ([sp, st, check, track, canvasPoint, render, peak, level] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        auto& canvas = sp->getArrangeView()->getCanvas();
        auto a = clipStartingAt (t1, 0.0);
        sp->getSelectionManager().selectOnly (a);

        auto handle = canvasPoint (t1, 0.0, 20.5f) + juce::Point<float> (4.0f, 0.0f);
        juce::Rectangle<float> bounds;
        auto hit = canvas.clipAt (handle, &bounds);
        check (hit == a && canvas.getClipZone (*a, bounds, handle) == ArrangeCanvas::ClipZone::fadeIn,
               "La poignée du fondu d'entrée est en haut à gauche du clip"_fr);

        dragMouse (canvas, handle, canvasPoint (t1, 0.3, 20.5f));
        check (near (ClipEdit::getFadeIn (*a), 0.3, 0.02), "Glisser la poignée : fondu d'entrée de "_fr + juce::String (ClipEdit::getFadeIn (*a), 3) + " s");

        sp->getEdit()->getUndoManager().beginNewTransaction ("Fondu de sortie");
        ClipEdit::setFadeOut (*a, 0.5);
        ClipEdit::setFadeOutShape (*a, te::AudioFadeCurve::convex);
        ClipEdit::setFadeInShape (*a, te::AudioFadeCurve::sCurve);
        check (near (ClipEdit::getFadeOut (*a), 0.5) && ClipEdit::getFadeOutShape (*a) == te::AudioFadeCurve::convex
                 && ClipEdit::getFadeInShape (*a) == te::AudioFadeCurve::sCurve,
               "Fondu de sortie de 0,5 s, formes choisies (douce, en S)"_fr);

        render ({ st->track1 }, 3.0, [check, peak, level, next] (juce::File f)
        {
            check (peak (f, 0.0, 0.03) < 0.1f && peak (f, 0.35, 0.5) > 0.45f && peak (f, 2.46, 2.5) < 0.2f,
                   "Rendu : le son monte au début ("_fr + level (peak (f, 0.0, 0.03)) + "), plein ensuite (" + level (peak (f, 0.35, 0.5))
                     + "), s'éteint à la fin du clip ("_fr + level (peak (f, 2.46, 2.5)) + ")");
            next();
        });
    });

    // e9) Volume du clip : glisser la poignée du milieu vers le bas (-6 dB), puis Normaliser
    steps.push_back ([sp, st, check, track, canvasPoint, command, render, peak, level] (std::function<void()> next)
    {
        auto t1 = track (st->track1);
        auto& canvas = sp->getArrangeView()->getCanvas();
        auto c = clipStartingAt (t1, 3.0);
        sp->getSelectionManager().selectOnly (c);

        auto handle = canvasPoint (t1, 3.5, 20.5f);
        juce::Rectangle<float> bounds;
        canvas.clipAt (handle, &bounds);
        check (canvas.getClipZone (*c, bounds, handle) == ArrangeCanvas::ClipZone::gain, "La poignée du volume est en haut au milieu du clip"_fr);

        dragMouse (canvas, handle, handle + juce::Point<float> (0.0f, 24.0f));
        check (near (ClipEdit::getGainDb (*c), -6.0, 0.1), "Glisser la poignée vers le bas : volume du clip "_fr + ClipEdit::formatGain (ClipEdit::getGainDb (*c)));

        render ({ st->track1 }, 4.5, [sp, st, check, track, command, render, peak, level, next] (juce::File f)
        {
            check (std::abs (peak (f, 3.2, 3.8) - 0.25f) < 0.03f, "Rendu : le clip à -6 dB sonne moitié moins fort ("_fr + level (peak (f, 3.2, 3.8)) + ")");

            auto t1b = track (st->track1);
            auto clip = clipStartingAt (t1b, 3.0);
            sp->getSelectionManager().selectOnly (clip);
            command (CommandIDs::normaliseClips);
            check (clip != nullptr && near (ClipEdit::getGainDb (*clip), 5.02, 0.1),
                   "Normaliser : volume du clip "_fr + (clip != nullptr ? ClipEdit::formatGain (ClipEdit::getGainDb (*clip)) : juce::String()) + " (crête à -1 dB)"_fr);

            render ({ st->track1 }, 4.5, [check, peak, level, next] (juce::File f2)
            {
                check (std::abs (peak (f2, 3.2, 3.8) - 0.891f) < 0.03f, "Rendu après Normaliser : crête de "_fr + level (peak (f2, 3.2, 3.8)) + " (-1 dB = 0,891)");
                next();
            });
        });
    });

    // e10) Copier, Coller, Dupliquer, Couper (raccourcis)
    steps.push_back ([sp, st, check, track, command] (std::function<void()> next)
    {
        auto t1 = track (st->track1), t2 = track (st->track2);
        auto& sm = sp->getSelectionManager();
        auto& vs = sp->getArrangeView()->getViewState();
        auto a = clipStartingAt (t1, 0.0);
        sm.selectOnly (a);
        command (CommandIDs::copyClips);

        vs.setSelectedTrack (t2);
        sp->getEdit()->getTransport().setPosition (te::TimePosition::fromSeconds (10.0));
        command (CommandIDs::pasteClips);
        auto pasted = clipStartingAt (t2, 10.0);
        check (pasted != nullptr && describeClips (t2) == "7.00-8.50, 10.00-12.50" && near (ClipEdit::getFadeIn (*pasted), 0.3, 0.02),
               "Copier puis Coller sur Édition 2 à 10 s : même longueur, mêmes fondus ("_fr + describeClips (t2) + ")");

        sm.selectOnly (pasted);
        command (CommandIDs::duplicateClips);
        check (describeClips (t2) == "7.00-8.50, 10.00-12.50, 12.50-15.00", "Dupliquer : la copie arrive juste après ("_fr + describeClips (t2) + ")");

        sm.selectOnly (clipStartingAt (t2, 12.5));
        command (CommandIDs::cutClips);
        check (describeClips (t2) == "7.00-8.50, 10.00-12.50", "Couper : le clip part dans le presse-papiers ("_fr + describeClips (t2) + ")");

        sp->getEdit()->getTransport().setPosition (te::TimePosition::fromSeconds (16.0));
        command (CommandIDs::pasteClips);
        check (describeClips (t2) == "7.00-8.50, 10.00-12.50, 16.00-18.50", "Coller le clip coupé à 16 s ("_fr + describeClips (t2) + ")");

        command (CommandIDs::selectAllClips);
        check (ClipEdit::getSelected (sm).size() == ClipEdit::getAllPlayedClips (*sp->getEdit()).size() && ClipEdit::getSelected (sm).size() >= 6,
               "Tout sélectionner : "_fr + juce::String (ClipEdit::getSelected (sm).size()) + " clips");
        next();
    });

    // e11) Cadre de sélection, suppression, calage sur la grille
    steps.push_back ([sp, st, check, track, canvasPoint, command, viewState] (std::function<void()> next)
    {
        auto t1 = track (st->track1), t2 = track (st->track2);
        auto& canvas = sp->getArrangeView()->getCanvas();
        auto& sm = sp->getSelectionManager();
        sm.deselectAll();

        dragMouse (canvas, canvasPoint (t1, 4.5, 8.0f), canvasPoint (t2, 7.5, 60.0f));
        auto sel = ClipEdit::getSelected (sm);
        check (sel.size() == 2 && sel.contains (clipStartingAt (t1, 5.0)) && sel.contains (clipStartingAt (t2, 7.0)),
               "Cadre de sélection sur deux pistes : 2 clips sélectionnés ("_fr + juce::String (sel.size()) + ")");

        sm.selectOnly (clipStartingAt (t2, 16.0));
        command (CommandIDs::deleteSelection);
        check (describeClips (t2) == "7.00-8.50, 10.00-12.50", "Supprimer (touche Suppr) ("_fr + describeClips (t2) + ")");
        command (CommandIDs::undo);
        check (describeClips (t2) == "7.00-8.50, 10.00-12.50, 16.00-18.50", "Annuler la suppression"_fr);

        // Grille allumée : le début du clip se cale sur la grille
        command (CommandIDs::toggleSnap);
        auto& vs = viewState();
        sm.deselectAll();
        dragMouse (canvas, canvasPoint (t1, 5.75, 45.0f), canvasPoint (t1, 6.12, 45.0f));
        auto moved = playedClips (t1).getLast();
        const double grid = vs.getGridBeats() * vs.getSecondsPerBeat();
        const double units = moved->getPosition().getStart().inSeconds() / grid;
        check (vs.snapEnabled && std::abs (units - std::round (units)) < 0.01 && moved->getPosition().getStart().inSeconds() > 5.01,
               "Grille allumée : le clip glissé se cale sur la grille (début à "_fr + juce::String (moved->getPosition().getStart().inSeconds(), 3)
                 + " s, grille de " + juce::String (grid, 3) + " s)");
        next();
    });

    // e12) Les prises (couloirs) et l'édition : rallonger ou raccourcir déplace la limite entre deux prises
    steps.push_back ([sp, st, check, track, render, freq, peak] (std::function<void()> next)
    {
        auto t = track (st->comping);
        auto& edit = *sp->getEdit();
        edit.getUndoManager().beginNewTransaction ("Prises");

        if (auto c = EditHelpers::insertAudioFile (*t, st->tone440, 0_tp))
            Lanes::placeNewClip (*t, *c);

        if (auto c = EditHelpers::insertAudioFile (*t, st->tone660, 0_tp))
            Lanes::placeNewClip (*t, *c);

        Lanes::playLaneOn (*t, 0, { 0_tp, te::TimePosition::fromSeconds (2.0) });
        check (Lanes::getNumLanes (*t) == 2 && describeClips (t) == "0.00-2.00, 2.00-4.00",
               "Deux prises en couloirs : la 1re jouée de 0 à 2 s, la 2e de 2 à 4 s ("_fr + describeClips (t) + ")");

        render ({ st->comping }, 4.2, [sp, st, check, track, render, freq, peak, next] (juce::File f)
        {
            check (std::abs (freq (f, 0.5, 1.5) - 440.0) < 15.0 && std::abs (freq (f, 2.5, 3.5) - 660.0) < 15.0, "Rendu : 440 Hz puis 660 Hz"_fr);

            auto t2 = track (st->comping);
            auto first = clipStartingAt (t2, 0.0);
            sp->getEdit()->getUndoManager().beginNewTransaction ("Rallonger");
            ClipEdit::trimEnd (*first, te::TimePosition::fromSeconds (3.0));
            check (describeClips (t2) == "0.00-3.00, 3.00-4.00", "Rallonger la 1re prise : elle est jouée jusqu'à 3 s ("_fr + describeClips (t2) + ")");

            render ({ st->comping }, 4.2, [sp, st, check, track, render, freq, peak, next] (juce::File f2)
            {
                check (std::abs (freq (f2, 2.2, 2.8) - 440.0) < 15.0 && std::abs (freq (f2, 3.2, 3.8) - 660.0) < 15.0,
                       "Rendu : la limite entre les prises est passée à 3 s"_fr);

                auto t3 = track (st->comping);
                sp->getEdit()->getUndoManager().beginNewTransaction ("Raccourcir");
                ClipEdit::trimEnd (*clipStartingAt (t3, 0.0), te::TimePosition::fromSeconds (1.0));
                check (describeClips (t3) == "0.00-1.00, 1.00-4.00", "Raccourcir la 1re prise : la 2e prend le relais dès 1 s ("_fr + describeClips (t3) + ")");

                // Une coupe faite à la main reste, même quand les prises sont rangées
                auto second = clipStartingAt (t3, 1.0);
                ClipEdit::split ({ second }, te::TimePosition::fromSeconds (2.0));
                Lanes::playLaneOn (*t3, 0, { 0_tp, te::TimePosition::fromSeconds (0.5) });
                check (clipStartingAt (t3, 2.0) != nullptr, "Une coupe faite à la main reste après un choix de prise ("_fr + describeClips (t3) + ")");

                render ({ st->comping }, 4.2, [check, freq, peak, next] (juce::File f3)
                {
                    check (std::abs (freq (f3, 1.2, 2.8) - 660.0) < 15.0 && peak (f3, 1.97, 2.03) > 0.45f,
                           "Rendu : la 2e prise de 1 à 4 s, sans creux à la coupe"_fr);
                    next();
                });
            });
        });
    });

    // e13) Les sections : ajouter (commande et souris), renommer, déplacer, rallonger, boucler, supprimer, sauvegarder
    steps.push_back ([sp, check, command, viewState] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& vs = viewState();
        auto& lane = sp->getArrangeView()->getSectionsLane();
        auto& sm = sp->getSelectionManager();
        vs.viewStart = 0.0;
        vs.setPixelsPerSecond (13.0);

        for (auto s : Sections::getAll (edit))
            Sections::remove (*s);

        edit.getTransport().setPosition (0_tp);
        command (CommandIDs::addSection);
        check (Sections::describe (edit) == "Intro 1-8", "Ajouter une section à la tête de lecture : « "_fr + Sections::describe (edit) + " »"_fr);

        auto barX = [&edit, &vs] (double bar) { return vs.timeToX (Sections::timeOfBar (edit, bar)); };
        const float y = 12.0f;
        dragMouse (lane, { barX (8.0) + 2.0f, y }, { barX (16.0), y });
        check (Sections::describe (edit) == "Intro 1-8, Couplet 1 9-16", "Glisser sur la bande des sections : « "_fr + Sections::describe (edit) + " »"_fr);

        auto verse = Sections::getAt (edit, Sections::timeOfBar (edit, 10.0));
        edit.getUndoManager().beginNewTransaction ("Renommer la section");
        Sections::rename (*verse, "Refrain");
        check (verse->getName() == "Refrain" && verse->getColour() == juce::Colour (0xffe2a52b), "Renommer en « Refrain » : la section devient dorée"_fr);

        dragMouse (lane, { barX (12.0), y }, { barX (20.0), y });
        check (Sections::describe (edit) == "Intro 1-8, Refrain 17-24", "Glisser la section : elle part aux mesures 17 à 24 (« "_fr + Sections::describe (edit) + " »)"_fr);

        dragMouse (lane, { barX (24.0) - 2.0f, y }, { barX (28.0), y });
        check (Sections::describe (edit) == "Intro 1-8, Refrain 17-28", "Glisser le bord : la section va jusqu'à la mesure 28 (« "_fr + Sections::describe (edit) + " »)"_fr);

        check (Sections::add (edit, { Sections::timeOfBar (edit, 3.0), Sections::timeOfBar (edit, 20.0) }) == nullptr
                 && Sections::describe (edit) == "Intro 1-8, Refrain 17-28",
               "Les sections ne se chevauchent pas"_fr);

        auto intro = Sections::getAt (edit, 0_tp);
        sm.selectOnly (intro);
        command (CommandIDs::loopSelection);
        auto& transport = edit.getTransport();
        check (transport.looping.get() && transport.getLoopRange() == intro->getEditTimeRange(), "Touche P sur une section : la boucle prend sa place"_fr);
        transport.looping = false;

        sm.selectOnly (intro);
        command (CommandIDs::deleteSelection);
        check (Sections::describe (edit) == "Refrain 17-28", "Supprimer la section (touche Suppr)"_fr);
        command (CommandIDs::undo);
        check (Sections::describe (edit) == "Intro 1-8, Refrain 17-28", "Annuler : la section revient"_fr);

        command (CommandIDs::saveSession);
        const auto text = sp->getSessionFile().loadFileAsString();
        check (text.contains ("ARRANGERCLIP") && text.contains ("Refrain") && text.contains ("docartCut"),
               "Sauvegarde : les sections et les coupes sont dans le fichier de la session"_fr);
        next();
    });

    // e14) Capture : fondus, volume du clip, sections
    steps.push_back ([sp, st, check, track, viewState, outDir] (std::function<void()> next)
    {
        auto& vs = viewState();
        auto t1 = track (st->track1);
        vs.viewStart = 0.0;
        vs.setPixelsPerSecond (60.0);
        vs.scrollToShow (*t1, sp->getArrangeView()->getCanvas().getHeight());
        sp->getSelectionManager().selectOnly (clipStartingAt (t1, 0.0));

        juce::Timer::callAfterDelay (900, [sp, check, outDir, next]
        {
            if (sp == nullptr)
                return;

            check (saveSnapshot (*sp, outDir.getChildFile ("capture-edition.png")), "Capture de l'édition (capture-edition.png)"_fr);
            next();
        });
    });
}
