// =============================================================================
//  Test automatique de la V3, étape 1 : accorder (l'éditeur de notes)
//  Une « voix » de 3 notes (440, 470 et 330 Hz) est analysée : 3 notes, chacune à
//  la bonne hauteur. Dans la fenêtre « Accorder » (ouverte par double-clic sur le
//  clip), « Caler sur la gamme » en La mineur donne La, Si, Mi ; appliquer fabrique
//  une version accordée (le fichier d'origine reste intact) : on mesure la hauteur
//  du rendu. Annuler / rétablir, rouvrir (les corrections reviennent), glisser une
//  note à la souris, les flèches, lisser, la prise d'origine, la sauvegarde.
// =============================================================================

#include "SelfTestKit.h"
#include "Tuning.h"

using namespace SelfTestKit;

namespace
{
    struct TuningTestState
    {
        te::EditItemID trackID, clipID;
        juce::File voice, firstTuned;
        juce::String originalSource;
        juce::int64 originalSize = 0;
        int oldRoot = 9, renders = 0;
        bool oldMinor = true;
    };

    struct Segment
    {
        double frequency, seconds;
        float amplitude;        // 0 = silence
    };

    /** Une « voix » simple : un son riche (3 harmoniques) par note, avec des fondus de 10 ms (sauf `legato`). */
    bool writeVoice (const juce::File& f, const std::vector<Segment>& segments, double vibratoCents = 0.0, bool legato = false)
    {
        constexpr double sr = 44100.0;
        int total = 0;

        for (auto& s : segments)
            total += (int) (s.seconds * sr);

        juce::AudioBuffer<float> b (1, total);
        b.clear();
        double phase = 0.0;
        int pos = 0;

        for (auto& s : segments)
        {
            const int n = (int) (s.seconds * sr);
            const int fadeLength = legato ? 0 : (int) (0.01 * sr);

            if (s.amplitude > 0.0f)
            {
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / sr;
                    const double cents = vibratoCents * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t);
                    phase += juce::MathConstants<double>::twoPi * s.frequency * std::pow (2.0, cents / 1200.0) / sr;
                    const float env = fadeLength > 0 ? juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fadeLength) : 1.0f;
                    const float v = (float) (std::sin (phase) + 0.3 * std::sin (2.0 * phase) + 0.15 * std::sin (3.0 * phase));
                    b.setSample (0, pos + i, s.amplitude * env * v / 1.15f);
                }
            }
            else if (! legato)
            {
                phase = 0.0;
            }

            pos += n;
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    /** Le plus grand écart entre deux fichiers, entre t1 et t2 (secondes). */
    float maxDifference (const juce::File& a, const juce::File& b, double t1, double t2)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> ra (fm.createReaderFor (a)), rb (fm.createReaderFor (b));

        if (ra == nullptr || rb == nullptr)
            return 1.0f;

        const auto s1 = (juce::int64) (t1 * ra->sampleRate);
        const int n = (int) ((t2 - t1) * ra->sampleRate);
        juce::AudioBuffer<float> ba (1, n), bb (1, n);
        ra->read (&ba, 0, n, s1, true, false);
        rb->read (&bb, 0, n, s1, true, false);
        float m = 0.0f;

        for (int i = 0; i < n; ++i)
            m = juce::jmax (m, std::abs (ba.getSample (0, i) - bb.getSample (0, i)));

        return m;
    }

    juce::int64 lengthOf (const juce::File& f)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        return r != nullptr ? r->lengthInSamples : -1;
    }

    juce::String midiText (float m)     { return Tuning::noteName (m) + " (" + juce::String (m, 2) + ")"; }
}

void SelfTestKit::addTuningTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<TuningTestState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };
    auto clip = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*sp->getEdit(), st->clipID)) : nullptr; };
    auto command = [sp] (int id) { sp->getCommandManager().invokeDirectly (id, false); };
    auto hz = [] (double v) { return juce::String (v, 1) + " Hz"; };

    auto editorReady = [sp] { return sp != nullptr && sp->getNoteEditor() != nullptr && sp->getNoteEditor()->isReady(); };

    /** Rend la piste de test (0 à 2,8 s) et mesure la hauteur au milieu de chaque note. */
    auto renderNotes = [sp, st, track, outDir] (std::function<void (double, double, double, juce::File)> then)
    {
        auto f = outDir.getChildFile ("rendu-accorder-" + juce::String (++st->renders) + ".wav");

        renderTracks (*sp->getEdit(), { track() }, 2.8, f, [sp, f, then] (bool)
        {
            if (sp == nullptr)
                return;

            auto& e = sp->getEngine();
            then (frequencyBetween (e, f, 0.45, 0.75), frequencyBetween (e, f, 1.2, 1.5), frequencyBetween (e, f, 1.95, 2.25), f);
        });
    };

    //==============================================================================
    // a1) L'analyse seule : 3 notes à la bonne hauteur ; vibrato, legato, silence
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto folder = sp->getSessionFile().getParentDirectory();
        st->voice = folder.getChildFile ("Accorder voix.wav");
        writeVoice (st->voice, { { 0, 0.3, 0 }, { 440, 0.6, 0.4f }, { 0, 0.15, 0 }, { 470, 0.6, 0.4f }, { 0, 0.15, 0 }, { 330, 0.6, 0.4f }, { 0, 0.4, 0 } });

        auto a = Tuning::analyseFile (st->voice, 0.0, 2.8);
        check (a.ok && a.notes.size() == 3, "V3 : une voix de 3 notes est analysée : "_fr + juce::String ((int) a.notes.size()) + " notes (3 attendues)");

        if (a.notes.size() == 3)
        {
            const float expected[] = { 69.0f, 70.14f, 64.02f };
            const double starts[] = { 0.3, 1.05, 1.8 }, ends[] = { 0.9, 1.65, 2.4 };
            bool pitchOk = true, timeOk = true;
            juce::String text;

            for (size_t i = 0; i < 3; ++i)
            {
                auto& n = a.notes[i];
                pitchOk = pitchOk && std::abs (n.detected - expected[i]) < 0.08f;
                timeOk = timeOk && std::abs (n.start - starts[i]) < 0.04 && std::abs (n.end - ends[i]) < 0.04;
                text << midiText (n.detected) << " de " << juce::String (n.start, 2) << " à "_fr << juce::String (n.end, 2) << " s ; ";
            }

            check (pitchOk, "Hauteur de chaque note à 8 cents près : "_fr + text);
            check (timeOk, "Début et fin de chaque note à 40 ms près"_fr);
        }

        auto vibrato = folder.getChildFile ("Accorder vibrato.wav");
        writeVoice (vibrato, { { 0, 0.2, 0 }, { 440, 1.2, 0.4f }, { 0, 0.3, 0 } }, 35.0);
        auto av = Tuning::analyseFile (vibrato, 0.0, 1.7);
        check (av.notes.size() == 1 && std::abs (av.notes[0].detected - 69.0f) < 0.1f,
               "Une note avec du vibrato (35 cents) reste une seule note, sur La ("_fr + juce::String ((int) av.notes.size()) + " note)");

        auto legato = folder.getChildFile ("Accorder legato.wav");
        writeVoice (legato, { { 0, 0.2, 0 }, { 440, 0.5, 0.4f }, { 523.25, 0.5, 0.4f }, { 0, 0.3, 0 } }, 0.0, true);
        auto al = Tuning::analyseFile (legato, 0.0, 1.5);
        check (al.notes.size() == 2 && std::abs (al.notes[0].detected - 69.0f) < 0.1f && std::abs (al.notes[1].detected - 72.0f) < 0.1f,
               "Deux notes chantées sans pause (La puis Do) : deux notes ("_fr + juce::String ((int) al.notes.size()) + ")");

        auto silence = folder.getChildFile ("Accorder silence.wav");
        writeVoice (silence, { { 0, 1.0, 0 } });
        auto as = Tuning::analyseFile (silence, 0.0, 1.0);
        check (as.ok && as.notes.empty(), "Du silence : aucune note"_fr);

        std::vector<Tuning::Note> ns { { 0.3, 0.9, 69.02f, 69.0f, 0.5f } };
        auto back = Tuning::notesFromString (Tuning::notesToString (ns));
        check (back.size() == 1 && std::abs (back[0].target - 69.0f) < 1.0e-3f && std::abs (back[0].straighten - 0.5f) < 1.0e-3f
                 && std::abs (back[0].start - 0.3) < 1.0e-4,
               "Les corrections se rangent dans le clip et se relisent"_fr);
        next();
    });

    // a2) Une piste avec la voix ; double-clic sur le clip : la fenêtre « Accorder » s'ouvre et analyse la prise
    steps.push_back ([sp, st, check, track, clip, editorReady] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        st->oldRoot = VocalSession::getKeyRoot (edit);
        st->oldMinor = VocalSession::isMinor (edit);
        VocalSession::setKey (edit, 9, true);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Accorder test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st->trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        if (auto t = track())
        {
            if (auto c = EditHelpers::insertAudioFile (*t, st->voice, 0_tp))
            {
                Lanes::placeNewClip (*t, *c);
                st->clipID = c->itemID;
            }
        }

        auto c = clip();
        check (c != nullptr && Tuning::canTune (*c).isEmpty() && ! Tuning::isTuned (*c), "Le clip de voix peut être accordé"_fr);

        if (c == nullptr)
        {
            next();
            return;
        }

        st->originalSource = c->getSourceFileReference().source.get();
        st->originalSize = st->voice.getSize();

        juce::Timer::callAfterDelay (400, [sp, st, check, track, clip, editorReady, next]
        {
            if (sp == nullptr)
                return;

            auto& vs = sp->getArrangeView()->getViewState();
            juce::Point<float> at { -1000.0f, -1000.0f };

            for (auto& r : vs.getRows())
                if (r.item == track())
                    at = { vs.timeToX (0.7), (float) (r.y - vs.scrollY) + 40.0f };

            auto& canvas = sp->getArrangeView()->getCanvas();
            sendMouse (canvas, MouseAction::down, at, at);
            sendMouse (canvas, MouseAction::up, at, at);
            sendMouse (canvas, MouseAction::doubleClick, at, at);

            // La commande part juste après le clic (comme depuis un menu) : on attend la fenêtre
            waitFor ([sp] { return sp != nullptr && sp->getNoteEditor() != nullptr; }, 3.0, [sp, check, clip, editorReady, next] (bool)
            {
            auto* ne = sp != nullptr ? sp->getNoteEditor() : nullptr;
            check (ne != nullptr && ne->getClip() == clip(), "Double-clic sur le clip : la fenêtre « Accorder » s'ouvre"_fr);

            if (ne == nullptr)
            {
                next();
                return;
            }

            waitFor (editorReady, 20.0, [sp, check, next] (bool ok)
            {
                check (ok, "La prise est analysée (dans un autre fil : la fenêtre reste utilisable pendant ce temps)"_fr);
                auto* e = sp != nullptr ? sp->getNoteEditor() : nullptr;

                if (e != nullptr)
                {
                    auto& n = e->getNotes();
                    juce::String text;

                    for (auto& note : n)
                        text << midiText (note.detected) << " ";

                    check (n.size() == 3 && ! e->hasUnappliedChanges(), "La fenêtre montre les 3 notes chantées : "_fr + text);
                }

                next();
            });
            });
        });
    });

    // a3) « Caler sur la gamme » (La mineur) : La, Si, Mi ; « Appliquer » : version accordée, fichier d'origine intact ; on écoute
    steps.push_back ([sp, st, check, clip, renderNotes, hz, outDir] (std::function<void()> next)
    {
        auto* ne = sp->getNoteEditor();

        if (ne == nullptr || ! ne->isReady())
        {
            check (false, "La fenêtre « Accorder » est prête"_fr);
            next();
            return;
        }

        ne->clearSelection();
        ne->getAmountSlider().setValue (100.0);
        ne->quantiseSelection();
        auto& n = ne->getNotes();
        check (n.size() == 3 && n[0].target == 69.0f && n[1].target == 71.0f && n[2].target == 64.0f && ne->hasUnappliedChanges(),
               "« Caler sur la gamme » en La mineur : La 4, Si 4, Mi 4 (470 Hz, entre La# et Si, va sur Si : La# n'est pas dans la gamme)"_fr);

        if (auto* dw = ne->findParentComponentOfClass<juce::DialogWindow>())
            check (saveSnapshot (*dw, outDir.getChildFile ("capture-accorder.png")), "Capture de la fenêtre « Accorder » (capture-accorder.png)"_fr);

        const bool ok = ne->apply();
        auto c = clip();
        const auto tuned = c != nullptr ? c->getSourceFileReference().getFile() : juce::File();
        const auto audioFolder = sp->getSessionFile().getParentDirectory().getChildFile ("Audio");

        check (ok && c != nullptr && Tuning::isTuned (*c) && tuned.existsAsFile() && tuned.getFileName().contains ("accord")
                 && tuned.getParentDirectory() == audioFolder && ! ne->hasUnappliedChanges(),
               "« Appliquer à la prise » : le clip joue « "_fr + tuned.getFileName() + " », rangé dans le dossier Audio de la session"_fr);
        check (st->voice.getSize() == st->originalSize && c != nullptr && Tuning::getOriginalFile (*c) == st->voice,
               "Le fichier d'origine n'est pas touché et reste connu du clip"_fr);
        check (lengthOf (tuned) == lengthOf (st->voice), "La version accordée a exactement la même durée que la prise"_fr);

        const float before = maxDifference (tuned, st->voice, 0.0, 0.25), after = maxDifference (tuned, st->voice, 2.5, 2.8);
        check (before < 1.0e-5f && after < 1.0e-5f, "Hors des notes corrigées, le son est recopié à l'identique (écarts "_fr
                                                    + juce::String (before, 6) + " et " + juce::String (after, 6) + ")");
        st->firstTuned = tuned;

        renderNotes ([sp, check, hz, next] (double f1, double f2, double f3, juce::File f)
        {
            check (std::abs (f1 - 440.0) < 2.0 && std::abs (f2 - 493.9) < 2.5 && std::abs (f3 - 329.6) < 2.0,
                   "Rendu de la piste : "_fr + hz (f1) + ", " + hz (f2) + ", " + hz (f3) + " (440 / 493,9 / 329,6 attendus)");

            auto& e = sp->getEngine();
            const float gap1 = peakBetween (e, f, 0.93, 1.02), gap2 = peakBetween (e, f, 1.70, 1.76), level = peakBetween (e, f, 1.2, 1.5);
            check (gap1 < 0.02f && gap2 < 0.02f && level > 0.3f, "Les pauses restent des pauses et le volume des notes est gardé (pauses "_fr
                                                                    + juce::String (gap1, 3) + " / " + juce::String (gap2, 3) + ", note " + juce::String (level, 2) + ")");
            next();
        });
    });

    // a4) Annuler / rétablir
    steps.push_back ([sp, st, check, clip, command] (std::function<void()> next)
    {
        command (CommandIDs::undo);
        auto c = clip();
        check (c != nullptr && ! Tuning::isTuned (*c) && c->getSourceFileReference().source.get() == st->originalSource,
               "Annuler : le clip rejoue la prise d'origine"_fr);

        command (CommandIDs::redo);
        c = clip();
        check (c != nullptr && Tuning::isTuned (*c) && c->getSourceFileReference().getFile() == st->firstTuned,
               "Rétablir : la version accordée revient"_fr);
        next();
    });

    // a5) Rouvrir : les corrections reviennent ; glisser une note à la souris, les flèches, lisser, appliquer
    steps.push_back ([sp, st, check, clip, editorReady, renderNotes, hz] (std::function<void()> next)
    {
        sp->closeNoteEditor (false);
        check (sp->getNoteEditor() == nullptr, "La fenêtre « Accorder » se ferme"_fr);

        if (auto c = clip())
            sp->showNoteEditor (*c);

        waitFor (editorReady, 20.0, [sp, check, renderNotes, hz, next] (bool ok)
        {
            auto* ne = sp != nullptr ? sp->getNoteEditor() : nullptr;

            if (! ok || ne == nullptr)
            {
                check (false, "La fenêtre « Accorder » se rouvre"_fr);
                next();
                return;
            }

            auto& n = ne->getNotes();
            check (n.size() == 3 && n[1].target == 71.0f && std::abs (n[1].detected - 70.14f) < 0.08f && n[2].target == 64.0f,
                   "Rouverte : les corrections sont retrouvées, et la hauteur chantée vient bien de la prise d'origine ("_fr + midiText (n.size() > 1 ? n[1].detected : 0.0f) + ")");

            if (n.size() != 3)
            {
                next();
                return;
            }

            // Glisser la 3e note de 2 demi-tons vers le haut
            const auto b1 = ne->getNoteBounds (0), b3 = ne->getNoteBounds (2);
            const float pixelsPerSemitone = (b3.getCentreY() - b1.getCentreY()) / 5.0f;
            const auto from = b3.getCentre();
            dragMouse (*ne, from, from.translated (0.0f, -2.0f * pixelsPerSemitone));
            check (n[2].target == 66.0f && n[1].target == 71.0f && ne->getSelection().size() == 1,
                   "Glisser la note à la souris : Mi 4 devient Fa# 4 (au demi-ton près), les autres ne bougent pas ("_fr + midiText (n[2].target) + ")");

            ne->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
            check (n[2].target == 65.0f, "Flèche vers le bas : un demi-ton plus bas, Fa 4 ("_fr + midiText (n[2].target) + ")");

            ne->keyPressed (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0));
            ne->keyPressed (juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0));
            check (std::abs (n[2].target - 65.0f) < 1.0e-4f, "Alt + flèches : par 10 cents (aller-retour)"_fr);

            ne->getStraightenSlider().setValue (100.0, juce::sendNotificationSync);
            check (n[2].straighten == 1.0f && n[0].straighten == 0.0f && n[1].straighten == 0.0f,
                   "« Lisser le vibrato » ne touche que la note choisie"_fr);

            check (ne->apply(), "Appliquer à nouveau (une nouvelle version, l'ancienne reste pour Annuler)"_fr);

            renderNotes ([check, hz, next] (double f1, double f2, double f3, juce::File)
            {
                check (std::abs (f1 - 440.0) < 2.0 && std::abs (f2 - 493.9) < 2.5 && std::abs (f3 - 349.2) < 2.0,
                       "Rendu : "_fr + hz (f1) + ", " + hz (f2) + ", " + hz (f3) + " (la 3e note est maintenant Fa 349,2 Hz)");
                next();
            });
        });
    });

    // a6) La session garde la version accordée et les corrections ; réouverte, le clip est toujours accordé
    steps.push_back ([sp, st, check, command] (std::function<void()> next)
    {
        command (CommandIDs::saveSession);
        const auto text = sp->getSessionFile().loadFileAsString();
        check (text.contains ("docartOriginalSource") && text.contains ("docartTuningNotes") && text.contains ("accord"),
               "Sauvegarde : la session garde la version accordée et les corrections"_fr);

        auto reopened = EditHelpers::createEditForFile (sp->getEngine(), sp->getSessionFile(), true);
        bool restored = false;

        if (reopened != nullptr)
            if (auto c = te::findClipForID (*reopened, st->clipID))
                restored = Tuning::isTuned (*c) && c->getSourceFileReference().getFile().existsAsFile()
                             && Tuning::getOriginalFile (*c) == st->voice && Tuning::getSavedNotes (*c).size() == 3;

        check (restored, "Session rouverte : le clip joue toujours sa version accordée, la prise d'origine et les 3 corrections sont retrouvées"_fr);
        next();
    });

    // a7) « Prise d'origine » ; fermer la fenêtre applique ce qui ne l'est pas encore ; nettoyage
    steps.push_back ([sp, st, check, clip, command, renderNotes, hz] (std::function<void()> next)
    {
        auto* ne = sp->getNoteEditor();

        if (ne == nullptr)
        {
            check (false, "La fenêtre « Accorder » est ouverte"_fr);
            next();
            return;
        }

        check (ne->revert(), "« Prise d'origine » dans la fenêtre"_fr);
        auto c = clip();
        auto& n = ne->getNotes();
        bool reset = n.size() == 3;

        for (auto& note : n)
            reset = reset && ! note.isCorrected();

        check (c != nullptr && ! Tuning::isTuned (*c) && c->getSourceFileReference().source.get() == st->originalSource && reset,
               "Le clip rejoue la prise d'origine, les notes sont remises comme chantées"_fr);

        renderNotes ([sp, st, check, clip, command, hz, next] (double f1, double f2, double f3, juce::File)
        {
            check (std::abs (f1 - 440.0) < 2.0 && std::abs (f2 - 470.0) < 2.5 && std::abs (f3 - 330.0) < 2.0,
                   "Rendu de la prise d'origine : "_fr + hz (f1) + ", " + hz (f2) + ", " + hz (f3));

            // Une correction pas encore appliquée est appliquée quand on ferme la fenêtre
            if (auto* e = sp->getNoteEditor())
            {
                e->clearSelection();
                e->quantiseSelection();
            }

            sp->closeNoteEditor (true);
            auto c2 = clip();
            check (sp->getNoteEditor() == nullptr && c2 != nullptr && Tuning::isTuned (*c2),
                   "Fermer la fenêtre applique les corrections pas encore appliquées"_fr);

            command (CommandIDs::undo);
            c2 = clip();
            check (c2 != nullptr && ! Tuning::isTuned (*c2), "Et Annuler les enlève"_fr);

            // Alt+A sans clip choisi : un message, pas de fenêtre
            sp->getSelectionManager().deselectAll();
            command (CommandIDs::tuneClip);
            check (sp->getNoteEditor() == nullptr, "Alt+A sans clip choisi : pas de fenêtre (un message explique quoi faire)"_fr);

            auto& edit = *sp->getEdit();
            VocalSession::setKey (edit, st->oldRoot, st->oldMinor);
            edit.getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (edit, { te::findAudioTrackForID (edit, st->trackID) });
            next();
        });
    });
}

//==============================================================================
// V3, étape 2 : retoucher les notes (couper, recoller, début et fin, volume, transitions, timbre)
//==============================================================================
namespace
{
    struct RetouchState
    {
        te::EditItemID trackID, clipID;
        int oldRoot = 9, renders = 0;
        bool oldMinor = true;
    };

    /** Une piste « Retoucher test » avec ce fichier à 0 s (l'ancienne piste de test est enlevée) ; renvoie le clip. */
    te::WaveAudioClip* makeTrackWithClip (te::Edit& edit, const juce::File& f, RetouchState& st)
    {
        if (auto old = te::findAudioTrackForID (edit, st.trackID))
        {
            edit.getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (edit, { old });
        }

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Retoucher test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st.trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        if (auto t = te::findAudioTrackForID (edit, st.trackID))
        {
            if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
            {
                Lanes::placeNewClip (*t, *c);
                st.clipID = c->itemID;
                return c.get();
            }
        }

        return nullptr;
    }

    /** La hauteur chantée (médiane) autour de `t` dans un fichier. */
    float pitchAround (const juce::File& f, double t)
    {
        auto a = Tuning::analyseFile (f, juce::jmax (0.0, t - 0.015), 0.03);
        std::vector<float> v;

        for (auto& fr : a.frames)
            if (fr.midi >= 0.0f)
                v.push_back (fr.midi);

        if (v.empty())
            return -1.0f;

        std::sort (v.begin(), v.end());
        return v[v.size() / 2];
    }

    /** Une voyelle : des harmoniques de `f0` avec une résonance (formant) vers `formant` Hz. */
    bool writeVowel (const juce::File& f, double f0, double formant, double seconds)
    {
        constexpr double sr = 44100.0;
        const int pre = (int) (0.2 * sr), n = (int) (seconds * sr), total = pre + n + (int) (0.3 * sr);
        juce::AudioBuffer<float> b (1, total);
        b.clear();
        std::vector<double> amps;

        for (int k = 1; k * f0 < 4000.0; ++k)
        {
            const double d = (k * f0 - formant) / 150.0;
            amps.push_back (0.03 + 1.0 / (1.0 + d * d));
        }

        double peak = 0.0;
        std::vector<double> raw ((size_t) n);

        for (int i = 0; i < n; ++i)
        {
            double v = 0.0;

            for (size_t k = 0; k < amps.size(); ++k)
                v += amps[k] * std::sin (juce::MathConstants<double>::twoPi * f0 * (double) (k + 1) * i / sr);

            raw[(size_t) i] = v;
            peak = juce::jmax (peak, std::abs (v));
        }

        const int fade = (int) (0.01 * sr);

        for (int i = 0; i < n; ++i)
        {
            const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
            b.setSample (0, pre + i, (float) (0.4 * raw[(size_t) i] / peak) * env);
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }
}

void SelfTestKit::addNoteEditingTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<RetouchState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };
    auto clip = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*sp->getEdit(), st->clipID)) : nullptr; };
    auto editorReady = [sp] { return sp != nullptr && sp->getNoteEditor() != nullptr && sp->getNoteEditor()->isReady(); };
    auto hz = [] (double v) { return juce::String (v, 1) + " Hz"; };
    auto editor = [sp] { return sp != nullptr ? sp->getNoteEditor() : nullptr; };

    /** Ouvre la fenêtre « Accorder » sur le clip de test et attend l'analyse. */
    auto openEditor = [sp, clip, editorReady] (std::function<void (NoteEditor*)> then)
    {
        sp->closeNoteEditor (false);

        if (auto c = clip())
            sp->showNoteEditor (*c);

        waitFor (editorReady, 20.0, [sp, then] (bool ok) { then (ok && sp != nullptr ? sp->getNoteEditor() : nullptr); });
    };

    /** Rend la piste de test et passe le fichier. */
    auto renderTrack = [sp, st, track, outDir] (double seconds, std::function<void (juce::File)> then)
    {
        auto f = outDir.getChildFile ("rendu-retoucher-" + juce::String (++st->renders) + ".wav");
        renderTracks (*sp->getEdit(), { track() }, seconds, f, [sp, f, then] (bool) { if (sp != nullptr) then (f); });
    };

    //==============================================================================
    // r1) Une note longue : Alt + clic la coupe en deux ; la 2e moitié monte de 2 demi-tons ; on écoute
    steps.push_back ([sp, st, check, openEditor, renderTrack, hz] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        st->oldRoot = VocalSession::getKeyRoot (edit);
        st->oldMinor = VocalSession::isMinor (edit);
        VocalSession::setKey (edit, 9, true);

        auto f = sp->getSessionFile().getParentDirectory().getChildFile ("Retoucher longue.wav");
        writeVoice (f, { { 0, 0.2, 0 }, { 440, 1.2, 0.4f }, { 0, 0.4, 0 } });
        check (makeTrackWithClip (edit, f, *st) != nullptr, "V3, étape 2 : une piste avec une note longue (La, 1,2 s)"_fr);

        openEditor ([sp, check, renderTrack, hz, next] (NoteEditor* ne)
        {
            if (ne == nullptr || ne->getNotes().size() != 1)
            {
                check (false, "La fenêtre « Accorder » montre une seule note ("_fr + juce::String (ne != nullptr ? (int) ne->getNotes().size() : -1) + ")");
                next();
                return;
            }

            const auto b = ne->getNoteBounds (0);
            const juce::Point<float> at { ne->timeToX (0.8), b.getCentreY() };
            sendMouse (*ne, MouseAction::down, at, at, juce::ModifierKeys::altModifier);
            sendMouse (*ne, MouseAction::up, at, at, juce::ModifierKeys::altModifier);

            auto& n = ne->getNotes();
            check (n.size() == 2 && std::abs (n[0].end - 0.8) < 0.01 && std::abs (n[1].start - 0.8) < 0.01
                     && std::abs (n[0].detected - 69.0f) < 0.1f && std::abs (n[1].detected - 69.0f) < 0.1f,
                   "Alt + clic au milieu de la note : deux notes, coupées à 0,8 s, chacune sur La ("_fr + juce::String ((int) n.size()) + " notes)");

            if (n.size() != 2)
            {
                next();
                return;
            }

            ne->selectNote (1, false);
            ne->transposeSelection (2.0f, true);
            check (n[1].target == 71.0f && std::abs (n[0].target - n[0].detected) < 0.01f, "La 2e moitié monte à Si 4, la 1re ne bouge pas"_fr);
            check (ne->apply(), "Appliquer"_fr);

            renderTrack (1.8, [sp, check, hz, next] (juce::File f)
            {
                const double f1 = frequencyBetween (sp->getEngine(), f, 0.35, 0.7), f2 = frequencyBetween (sp->getEngine(), f, 0.9, 1.3);
                check (std::abs (f1 - 440.0) < 2.0 && std::abs (f2 - 493.9) < 2.5,
                       "Rendu : 1re moitié "_fr + hz (f1) + ", 2e moitié "_fr + hz (f2) + " (440 et 493,9 attendus)");
                next();
            });
        });
    });

    // r2) Glisser le début de la 2e note de 0,8 à 1 s : entre les deux, plus de correction
    steps.push_back ([sp, check, editor, renderTrack, hz] (std::function<void()> next)
    {
        auto* ne = editor();

        if (ne == nullptr || ne->getNotes().size() != 2)
        {
            check (false, "Deux notes dans la fenêtre « Accorder »"_fr);
            next();
            return;
        }

        const auto b = ne->getNoteBounds (1);
        dragMouse (*ne, { b.getX() + 2.0f, b.getCentreY() }, { ne->timeToX (1.0), b.getCentreY() });
        auto& n = ne->getNotes();
        check (std::abs (n[1].start - 1.0) < 0.015 && std::abs (n[0].end - 0.8) < 0.01 && n[1].target == 71.0f,
               "Glisser le bord gauche de la 2e note jusqu'à 1 s : elle commence à "_fr + juce::String (n[1].start, 3) + " s, toujours sur Si");

        ne->apply();

        renderTrack (1.8, [sp, check, hz, next] (juce::File f)
        {
            const double f1 = frequencyBetween (sp->getEngine(), f, 0.83, 0.97), f2 = frequencyBetween (sp->getEngine(), f, 1.05, 1.35);
            check (std::abs (f1 - 440.0) < 3.0 && std::abs (f2 - 493.9) < 2.5,
                   "Rendu : entre 0,8 et 1 s, la voix n'est plus corrigée ("_fr + hz (f1) + "), après 1 s : "_fr + hz (f2));
            next();
        });
    });

    // r3) Le volume d'une note : la 2e à -6 dB ; le réglage suit la note choisie ; c'est gardé dans le clip
    steps.push_back ([sp, check, clip, editor, renderTrack, outDir] (std::function<void()> next)
    {
        auto* ne = editor();

        if (ne == nullptr || ne->getNotes().size() != 2)
        {
            check (false, "Deux notes dans la fenêtre « Accorder »"_fr);
            next();
            return;
        }

        ne->selectNote (1, false);
        ne->getGainSlider().setValue (-6.0, juce::sendNotificationSync);
        auto& n = ne->getNotes();
        check (n[1].gainDb == -6.0f && n[0].gainDb == 0.0f, "Volume de la 2e note à -6 dB, la 1re ne change pas"_fr);

        ne->selectNote (0, false);
        const bool first = ne->getGainSlider().getValue() == 0.0;
        ne->selectNote (1, false);
        check (first && ne->getGainSlider().getValue() == -6.0, "Le réglage de volume suit la note choisie (0 dB, puis -6 dB)"_fr);

        if (auto* dw = ne->findParentComponentOfClass<juce::DialogWindow>())
            check (saveSnapshot (*dw, outDir.getChildFile ("capture-retoucher.png")), "Capture : couper, recoller, volume, transitions (capture-retoucher.png)"_fr);

        ne->apply();

        renderTrack (1.8, [sp, check, clip, next] (juce::File f)
        {
            const float l1 = peakBetween (sp->getEngine(), f, 0.35, 0.7), l2 = peakBetween (sp->getEngine(), f, 1.05, 1.35);
            check (l1 > 0.35f && std::abs (l2 / juce::jmax (0.001f, l1) - 0.501f) < 0.05f,
                   "Rendu : la 2e note a deux fois moins de volume ("_fr + juce::String (l1, 3) + " puis " + juce::String (l2, 3) + ")");

            auto c = clip();
            const auto saved = c != nullptr ? Tuning::getSavedNotes (*c) : std::vector<Tuning::Note>();
            check (saved.size() == 2 && saved[1].gainDb == -6.0f, "Le volume de la note est gardé dans le clip"_fr);

            const auto old = Tuning::notesFromString ("0.2 0.8 69 69 0");
            check (old.size() == 1 && old[0].gainDb == 0.0f, "Les corrections enregistrées avant l'étape 2 se relisent (volume 0 dB)"_fr);
            next();
        });
    });

    // r4) Recoller : Cmd+A puis G ; une seule note comme chantée : le clip rejoue la prise d'origine
    steps.push_back ([check, clip, editor] (std::function<void()> next)
    {
        auto* ne = editor();

        if (ne == nullptr || ne->getNotes().size() != 2)
        {
            check (false, "Deux notes dans la fenêtre « Accorder »"_fr);
            next();
            return;
        }

        ne->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
        check (ne->getSelection().size() == 2, "Cmd+A : les deux notes sont choisies"_fr);

        ne->keyPressed (juce::KeyPress ('g'));
        auto& n = ne->getNotes();
        check (n.size() == 1 && std::abs (n[0].start - 0.2) < 0.03 && std::abs (n[0].end - 1.4) < 0.03,
               "G : les deux notes sont recollées en une seule ("_fr + juce::String ((int) n.size()) + " note)");

        ne->resetSelection();
        ne->apply();
        auto c = clip();
        check (c != nullptr && ! Tuning::isTuned (*c), "Une seule note, comme chantée : le clip rejoue la prise d'origine"_fr);
        next();
    });

    // r5) Les transitions : La puis Do chantés sans pause ; La monte à Si ; nettes (5 ms) puis douces (200 ms)
    steps.push_back ([sp, st, check, clip, openEditor] (std::function<void()> next)
    {
        auto f = sp->getSessionFile().getParentDirectory().getChildFile ("Retoucher legato.wav");
        writeVoice (f, { { 0, 0.2, 0 }, { 440, 0.5, 0.4f }, { 523.25, 0.5, 0.4f }, { 0, 0.3, 0 } }, 0.0, true);
        makeTrackWithClip (*sp->getEdit(), f, *st);

        openEditor ([check, clip, next] (NoteEditor* ne)
        {
            if (ne == nullptr || ne->getNotes().size() != 2)
            {
                check (false, "Deux notes collées dans la fenêtre (La puis Do)"_fr);
                next();
                return;
            }

            ne->selectNote (0, false);
            ne->transposeSelection (2.0f, true);
            ne->getGlideSlider().setValue (5.0, juce::sendNotificationSync);
            ne->apply();
            auto c = clip();
            const auto sharp = c != nullptr ? c->getSourceFileReference().getFile() : juce::File();
            const float s1 = pitchAround (sharp, 0.66), s2 = pitchAround (sharp, 0.74);

            ne->getGlideSlider().setValue (200.0, juce::sendNotificationSync);
            ne->apply();
            c = clip();
            const auto soft = c != nullptr ? c->getSourceFileReference().getFile() : juce::File();
            const float before = pitchAround (soft, 0.60), g1 = pitchAround (soft, 0.74), g2 = pitchAround (soft, 0.77), after = pitchAround (soft, 0.82);

            check (std::abs (s1 - 71.0f) < 0.15f && std::abs (s2 - 72.0f) < 0.15f,
                   "Transitions nettes (5 ms) : Si puis Do, sans glissé ("_fr + midiText (s1) + ", " + midiText (s2) + ")");
            check (std::abs (before - 71.0f) < 0.1f && g1 > 71.45f && g1 < 71.9f && g2 > g1 && g2 < 71.97f && std::abs (after - 72.0f) < 0.1f,
                   "Transitions douces (200 ms) : la voix glisse de Si à Do ("_fr + midiText (before) + ", puis " + midiText (g1) + ", "
                     + midiText (g2) + ", " + midiText (after) + ")");
            check (c != nullptr && std::abs (Tuning::getSavedGlide (*c) - 200.0f) < 0.01f, "La durée des transitions est gardée dans le clip"_fr);
            next();
        });
    });

    // r6) Le timbre : une voyelle à 200 Hz avec une résonance vers 800 Hz, montée de 5 demi-tons
    steps.push_back ([sp, st, check, clip, openEditor] (std::function<void()> next)
    {
        auto f = sp->getSessionFile().getParentDirectory().getChildFile ("Retoucher voyelle.wav");
        writeVowel (f, 200.0, 800.0, 1.0);
        makeTrackWithClip (*sp->getEdit(), f, *st);

        openEditor ([sp, st, check, clip, next] (NoteEditor* ne)
        {
            if (ne != nullptr && ne->getNotes().size() == 1)
            {
                const float sungMidi = ne->getNotes()[0].detected;
                ne->selectAll();
                ne->transposeSelection (5.0f, false);
                ne->apply();

                auto c = clip();
                const auto tuned = c != nullptr ? c->getSourceFileReference().getFile() : juce::File();
                auto a = Tuning::analyseFile (tuned, 0.35, 0.7);
                std::vector<float> v;

                for (auto& fr : a.frames)
                    if (fr.midi >= 0.0f)
                        v.push_back (fr.midi);

                std::sort (v.begin(), v.end());
                const float pitch = v.empty() ? -1.0f : v[v.size() / 2];
                const double f0 = 200.0 * std::pow (2.0, 5.0 / 12.0);
                const double h3 = toneAmplitude (sp->getEngine(), tuned, 3.0 * f0, 0.4, 1.0);
                const double h4 = toneAmplitude (sp->getEngine(), tuned, 4.0 * f0, 0.4, 1.0);

                check (std::abs (pitch - (sungMidi + 5.0f)) < 0.1f, "+5 demi-tons : la voyelle monte de 200 à 267 Hz ("_fr + midiText (pitch) + ")");
                check (h3 > 1.5 * h4, "Le timbre est gardé : la résonance reste vers 800 Hz (harmonique à 801 Hz : "_fr
                                      + juce::String (h3, 3) + ", à 1068 Hz : "_fr + juce::String (h4, 3) + ")");
            }
            else
            {
                check (false, "Une seule note pour la voyelle"_fr);
            }

            sp->closeNoteEditor (false);
            auto& edit = *sp->getEdit();
            VocalSession::setKey (edit, st->oldRoot, st->oldMinor);
            edit.getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (edit, { te::findAudioTrackForID (edit, st->trackID) });
            next();
        });
    });
}

//==============================================================================
// V3, étape 3 : harmonies et MIDI
//==============================================================================
namespace
{
    struct HarmonyState
    {
        te::EditItemID trackID, clipID, harmonyID;
        int oldRoot = 9, renders = 0, tracksBefore = 0;
        bool oldMinor = true;
    };
}

void SelfTestKit::addHarmonyTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<HarmonyState>();

    auto clip = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*sp->getEdit(), st->clipID)) : nullptr; };
    auto editorReady = [sp] { return sp != nullptr && sp->getNoteEditor() != nullptr && sp->getNoteEditor()->isReady(); };
    auto hz = [] (double v) { return juce::String (v, 1) + " Hz"; };

    // h1) Les notes d'une harmonie, dans la gamme
    steps.push_back ([check] (std::function<void()> next)
    {
        // La mineur : La -> Do (tierce), Si -> Ré, Mi -> Sol ; Si + quinte -> Fa (dans la gamme) ; octave = 12 demi-tons
        check (Tuning::moveInScale (69, 9, true, 2) == 72 && Tuning::moveInScale (71, 9, true, 2) == 74 && Tuning::moveInScale (64, 9, true, 2) == 67,
               "V3, étape 3 : tierce au-dessus en La mineur : La > Do, Si > Ré, Mi > Sol"_fr);
        check (Tuning::moveInScale (69, 9, true, -2) == 65 && Tuning::moveInScale (64, 9, true, -2) == 60,
               "Tierce en dessous : La > Fa, Mi > Do"_fr);
        check (Tuning::moveInScale (71, 9, true, 4) == 77 && Tuning::moveInScale (69, 9, true, 7) == 81 && Tuning::moveInScale (69, 9, true, -7) == 57,
               "Quinte au-dessus : Si > Fa (dans la gamme) ; octaves : La 4 > La 5 et La 3"_fr);
        check (Tuning::moveInScale (64, 0, false, 2) == 67 && Tuning::moveInScale (71, 0, false, 2) == 74,
               "Do majeur : Mi > Sol, Si > Ré"_fr);

        std::vector<Tuning::Note> ns { { 0.3, 0.9, 69.1f, 69.1f, 0.0f, 0.0f } };
        auto h = Tuning::makeHarmony (ns, 9, true, Tuning::Interval::thirdAbove);
        check (h.size() == 1 && std::abs (h[0].target - 72.1f) < 1.0e-4f,
               "L'harmonie garde la justesse de la note chantée (La +10 cents > Do +10 cents)"_fr);
        next();
    });

    // h2) Une voix de 3 notes calée en La mineur ; « Harmonie à la tierce au-dessus » : une nouvelle piste sous la voix
    steps.push_back ([sp, st, check, clip, editorReady, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        st->oldRoot = VocalSession::getKeyRoot (edit);
        st->oldMinor = VocalSession::isMinor (edit);
        VocalSession::setKey (edit, 9, true);

        auto voice = sp->getSessionFile().getParentDirectory().getChildFile ("Accorder voix.wav");

        if (! voice.existsAsFile())
            writeVoice (voice, { { 0, 0.3, 0 }, { 440, 0.6, 0.4f }, { 0, 0.15, 0 }, { 470, 0.6, 0.4f }, { 0, 0.15, 0 }, { 330, 0.6, 0.4f }, { 0, 0.4, 0 } });

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Harmonie test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st->trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        if (auto t = te::findAudioTrackForID (edit, st->trackID))
        {
            if (auto c = EditHelpers::insertAudioFile (*t, voice, 0_tp))
            {
                Lanes::placeNewClip (*t, *c);
                st->clipID = c->itemID;
            }
        }

        st->tracksBefore = te::getAllTracks (edit).size();

        if (auto c = clip())
            sp->showNoteEditor (*c);

        waitFor (editorReady, 20.0, [sp, st, check, outDir, next] (bool ok)
        {
            auto* ne = ok && sp != nullptr ? sp->getNoteEditor() : nullptr;

            if (ne == nullptr || ne->getNotes().size() != 3)
            {
                check (false, "La voix de 3 notes est prête dans « Accorder »"_fr);
                next();
                return;
            }

            ne->clearSelection();
            ne->quantiseSelection();
            auto* harmony = ne->createHarmony (Tuning::Interval::thirdAbove);
            auto& edit2 = *sp->getEdit();
            auto all = te::getAllTracks (edit2);
            auto* lead = te::findAudioTrackForID (edit2, st->trackID);

            check (harmony != nullptr && all.size() == st->tracksBefore + 1 && all.indexOf (harmony) == all.indexOf (lead) + 1
                     && harmony->getName() == "Harmonie test - tierce au-dessus",
                   "« Harmonie à la tierce au-dessus » : une nouvelle piste juste sous la voix (« "_fr
                     + (harmony != nullptr ? harmony->getName() : juce::String()) + " »)"_fr);

            if (harmony == nullptr)
            {
                next();
                return;
            }

            st->harmonyID = harmony->itemID;
            auto clips = harmony->getClips();
            auto* hc = clips.isEmpty() ? nullptr : clips.getFirst();
            const auto saved = hc != nullptr ? Tuning::getSavedNotes (*hc) : std::vector<Tuning::Note>();

            check (hc != nullptr && hc->getPosition().time == lead->getClips().getFirst()->getPosition().time
                     && Tuning::isTuned (*hc) && saved.size() == 3
                     && saved[0].target == 72.0f && saved[1].target == 74.0f && saved[2].target == 67.0f,
                   "Son clip est à la même place que la voix, avec les notes Do 5, Ré 5, Sol 4"_fr);

            auto* vol = harmony->getVolumePlugin();
            check (vol != nullptr && std::abs (vol->getVolumeDb() + 4.0f) < 0.01f && harmony->getOutput().getDestinationTrack() == lead->getOutput().getDestinationTrack(),
                   "La piste d'harmonie est à -4 dB et va vers la même sortie que la voix"_fr);

            if (auto* dw = ne->findParentComponentOfClass<juce::DialogWindow>())
                check (saveSnapshot (*dw, outDir.getChildFile ("capture-harmonie.png")), "Capture de la fenêtre avec le bouton Harmonie (capture-harmonie.png)"_fr);

            next();
        });
    });

    // h3) On écoute l'harmonie : Do, Ré, Sol ; annuler / rétablir
    steps.push_back ([sp, st, check, hz, outDir] (std::function<void()> next)
    {
        auto* harmony = te::findAudioTrackForID (*sp->getEdit(), st->harmonyID);

        if (harmony == nullptr)
        {
            check (false, "La piste d'harmonie existe"_fr);
            next();
            return;
        }

        auto f = outDir.getChildFile ("rendu-harmonie.wav");

        renderTracks (*sp->getEdit(), { harmony }, 2.8, f, [sp, st, check, hz, f, next] (bool)
        {
            if (sp == nullptr)
                return;

            auto& e = sp->getEngine();
            const double f1 = frequencyBetween (e, f, 0.45, 0.75), f2 = frequencyBetween (e, f, 1.2, 1.5), f3 = frequencyBetween (e, f, 1.95, 2.25);
            check (std::abs (f1 - 523.25) < 2.5 && std::abs (f2 - 587.33) < 2.5 && std::abs (f3 - 392.0) < 2.0,
                   "Rendu de l'harmonie : "_fr + hz (f1) + ", " + hz (f2) + ", " + hz (f3) + " (Do 523,3 / Ré 587,3 / Sol 392 attendus)"_fr);

            const float level = peakBetween (e, f, 1.2, 1.5);
            check (level > 0.2f && level < 0.3f, "Volume de l'harmonie : -4 dB sous la voix ("_fr + juce::String (level, 3) + ")");

            auto& edit = *sp->getEdit();
            sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
            check (te::findAudioTrackForID (edit, st->harmonyID) == nullptr && te::getAllTracks (edit).size() == st->tracksBefore,
                   "Annuler : la piste d'harmonie disparaît (une seule action)"_fr);

            sp->getCommandManager().invokeDirectly (CommandIDs::redo, false);
            auto* back = te::findAudioTrackForID (edit, st->harmonyID);
            check (back != nullptr && ! back->getClips().isEmpty(), "Rétablir : elle revient avec son clip"_fr);
            next();
        });
    });

    // h4) Le clip d'harmonie se retouche dans « Accorder » (les notes de l'harmonie, la voix d'origine dessous)
    steps.push_back ([sp, st, check, editorReady] (std::function<void()> next)
    {
        auto* harmony = te::findAudioTrackForID (*sp->getEdit(), st->harmonyID);
        auto* hc = harmony != nullptr && ! harmony->getClips().isEmpty() ? harmony->getClips().getFirst() : nullptr;

        if (hc == nullptr)
        {
            check (false, "Le clip d'harmonie existe"_fr);
            next();
            return;
        }

        sp->showNoteEditor (*hc);

        waitFor (editorReady, 20.0, [sp, check, next] (bool ok)
        {
            auto* ne = ok && sp != nullptr ? sp->getNoteEditor() : nullptr;
            const bool good = ne != nullptr && ne->getNotes().size() == 3 && ne->getNotes()[0].target == 72.0f
                                && std::abs (ne->getNotes()[1].detected - 70.14f) < 0.08f;
            check (good, "Double-clic sur le clip d'harmonie : ses notes (Do, Ré, Sol) se retouchent, sur la voix chantée d'origine"_fr);
            next();
        });
    });

    // h5) Les notes en MIDI : 3 notes, au tempo de la session, à leur place dans le morceau
    steps.push_back ([sp, st, check, clip, editorReady, outDir] (std::function<void()> next)
    {
        if (auto c = clip())
            sp->showNoteEditor (*c);

        waitFor (editorReady, 20.0, [sp, st, check, outDir, next] (bool ok)
        {
            auto* ne = ok && sp != nullptr ? sp->getNoteEditor() : nullptr;

            if (ne == nullptr)
            {
                check (false, "La fenêtre « Accorder » de la voix se rouvre"_fr);
                next();
                return;
            }

            ne->clearSelection();
            ne->quantiseSelection();
            auto midiFile = outDir.getChildFile ("notes-voix.mid");
            check (ne->exportMidiTo (midiFile) && midiFile.existsAsFile(), "« MIDI... » : les notes sont enregistrées dans un fichier MIDI"_fr);

            juce::MidiFile mf;
            juce::FileInputStream in (midiFile);
            juce::Array<int> pitches;
            double firstSeconds = -1.0, bpmRead = 0.0;

            if (in.openedOk() && mf.readFrom (in))
            {
                mf.convertTimestampTicksToSeconds();

                for (int t = 0; t < mf.getNumTracks(); ++t)
                {
                    auto* seq = mf.getTrack (t);

                    for (int i = 0; i < seq->getNumEvents(); ++i)
                    {
                        auto& m = seq->getEventPointer (i)->message;

                        if (m.isTempoMetaEvent())
                            bpmRead = 60.0 / m.getTempoSecondsPerQuarterNote();

                        if (m.isNoteOn())
                        {
                            if (pitches.isEmpty())
                                firstSeconds = m.getTimeStamp();

                            pitches.add (m.getNoteNumber());
                        }
                    }
                }
            }

            const double bpm = EditHelpers::getBpm (*sp->getEdit());
            check (pitches == juce::Array<int> { 69, 71, 64 } && std::abs (bpmRead - bpm) < 0.01 && std::abs (firstSeconds - 0.295) < 0.02,
                   "Le fichier MIDI : La, Si, Mi, au tempo de la session ("_fr + juce::String (bpmRead, 1) + " BPM), la 1re note à "_fr
                     + juce::String (firstSeconds, 3) + " s");

            const auto defaultFile = Tuning::getDefaultMidiFile (*ne->getClip());
            check (defaultFile.getParentDirectory().getFileName() == "Exports" && defaultFile.hasFileExtension ("mid"),
                   "Le fichier MIDI est proposé dans le dossier Exports de la session ("_fr + defaultFile.getFileName() + ")");

            // Nettoyage
            sp->closeNoteEditor (false);
            auto& edit = *sp->getEdit();
            VocalSession::setKey (edit, st->oldRoot, st->oldMinor);
            edit.getUndoManager().beginNewTransaction ("Supprimer les pistes");
            Tracks::deleteTracks (edit, { te::findAudioTrackForID (edit, st->harmonyID), te::findAudioTrackForID (edit, st->trackID) });
            next();
        });
    });
}
