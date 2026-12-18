// =============================================================================
//  Test automatique de la phase 2B : couper les silences après l'enregistrement
//  Une prise de 6 s : bruit de fond (-60 dB), phrase A (avec une petite pause de
//  150 ms au milieu), long silence, phrase B finie par une consonne douce (-40 dB)
//  puis une fin de phrase qui s'éteint (-50 dB, sous le seuil), long silence. Seuls les trois longs silences sont proposés ; la voix (pause et
//  consonne comprises) n'est jamais coupée ; aperçu sans rien changer ; réglages ;
//  Annuler ; Appliquer avec fondus anti-clic ; Cmd+Z ; proposition après une prise.
// =============================================================================

#include "SelfTestKit.h"
#include "SilenceCut.h"
#include "EngineSetup.h"
#include "ClipEdit.h"

using namespace SelfTestKit;

namespace
{
    constexpr double sampleRate = 44100.0, takeLength = 6.0, clipStart = 2.0;

    struct SilenceTestState
    {
        te::EditItemID trackID;
        juce::File take, noise;
        juce::int64 takeSize = 0;
        juce::Time takeModified;
        bool proposalBefore = true;
        int renders = 0;
    };

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** La prise de test (voir en haut du fichier). */
    bool writeTake (const juce::File& f)
    {
        const int total = (int) (takeLength * sampleRate);
        juce::AudioBuffer<float> b (1, total);
        juce::Random random (2026);

        for (int i = 0; i < total; ++i)
            b.setSample (0, i, (random.nextFloat() * 2.0f - 1.0f) * 0.0017f);     // bruit de fond vers -60 dB

        auto addTone = [&b] (double start, double seconds, double hz, float amplitude)
        {
            const int s0 = (int) (start * sampleRate), n = (int) (seconds * sampleRate), fade = (int) (0.005 * sampleRate);

            for (int i = 0; i < n; ++i)
            {
                const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
                b.addSample (0, s0 + i, amplitude * env * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sampleRate));
            }
        };

        addTone (0.80, 0.40, 440.0, 0.3f);      // phrase A, première partie
        addTone (1.35, 0.45, 494.0, 0.3f);      // phrase A, après une pause de 150 ms
        addTone (3.20, 1.00, 392.0, 0.3f);      // phrase B
        addTone (4.20, 0.20, 3000.0, 0.014f);   // sa consonne douce, vers -40 dB (au-dessus du seuil de -45 dB)
        addTone (4.40, 0.35, 220.0, 0.0045f);   // puis la fin de phrase qui s'éteint, vers -50 dB (sous le seuil)
        return writeWav (f, b);
    }

    bool writeNoiseOnly (const juce::File& f)
    {
        juce::AudioBuffer<float> b (1, (int) (3.0 * sampleRate));
        juce::Random random (7);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (random.nextFloat() * 2.0f - 1.0f) * 0.0017f);

        return writeWav (f, b);
    }

    float rmsBetween (te::Engine& engine, const juce::File& f, double t1, double t2)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

        if (reader == nullptr)
            return -1.0f;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const int n = (int) ((t2 - t1) * reader->sampleRate);
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, s1, true, true);
        return b.getRMSLevel (0, 0, n);
    }

    bool near (double a, double b, double tolerance = 0.03)     { return std::abs (a - b) < tolerance; }

    juce::String describeRanges (const std::vector<te::TimeRange>& ranges)
    {
        juce::StringArray s;

        for (auto& r : ranges)
            s.add (juce::String (r.getStart().inSeconds(), 2) + "-" + juce::String (r.getEnd().inSeconds(), 2));

        return s.joinIntoString (", ");
    }

    juce::String describeClips (te::AudioTrack& t)
    {
        juce::StringArray s;

        for (auto c : t.getClips())
            s.add (juce::String (c->getPosition().getStart().inSeconds(), 2) + "-" + juce::String (c->getPosition().getEnd().inSeconds(), 2));

        return s.joinIntoString (", ");
    }

    const juce::PopupMenu::Item* findItem (const juce::PopupMenu& m, const juce::String& start)
    {
        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.startsWith (start))
                return &it.getItem();

        return nullptr;
    }
}

void SelfTestKit::addSilenceTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<SilenceTestState>();
    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };
    auto panel = [sp] { return sp != nullptr ? sp->getSilencePanelForTest() : nullptr; };

    //==============================================================================
    // s1) L'analyse seule : les trois longs silences, jamais dans la voix ; un clip sans voix n'est pas touché
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        info ("--- Phase 2B : couper les silences ---");

        VocalSession::Settings s;
        s.name = "Silences 2B";
        s.bpm = 120.0;
        auto dir = outDir.getChildFile ("Silences 2B");
        dir.deleteRecursively();
        sp->createSessionForTest (s, dir);

        st->proposalBefore = SilenceCut::isProposedAfterRecording();

        // Le réglage par défaut (jamais touché) : pas de fenêtre automatique après un enregistrement
        if (auto a = AppSettings::get())
            a->getProps().removeValue ("silenceAskAfterRecording");

        check (! SilenceCut::isProposedAfterRecording(),
               "Par défaut, « Me le proposer après chaque enregistrement » est décoché"_fr);
        SilenceCut::saveSettings ({});          // les réglages par défaut

        st->take = dir.getChildFile ("Prise silences.wav");
        st->noise = dir.getChildFile ("Prise sans voix.wav");
        check (writeTake (st->take) && writeNoiseOnly (st->noise), "Phase 2B : les prises de test sont écrites"_fr);
        st->takeSize = st->take.getSize();
        st->takeModified = st->take.getLastModificationTime();

        const SilenceCut::Settings settings;
        const auto env = SilenceCut::measure (st->take, 0.0, takeLength);
        const auto voice = SilenceCut::findVoice (env, settings, takeLength);
        juce::StringArray where;

        for (auto& v : voice)
            where.add (juce::String (v.getStart(), 2) + "-" + juce::String (v.getEnd(), 2));

        check (voice.size() == 2 && near (voice[0].getStart(), 0.70) && near (voice[0].getEnd(), 2.00)
                 && near (voice[1].getStart(), 3.10) && near (voice[1].getEnd(), 4.95),
               "Réglages par défaut (-45 dB, marges 100 / 200 ms) : deux phrases gardées, 0,70-2,00 et 3,10-4,95 s ("_fr
                 + where.joinIntoString (", ") + ")");

        // Jamais de coupe dans la voix : chaque mesure au-dessus du seuil est gardée avec ses deux marges
        int outside = 0;

        for (size_t i = 0; i < env.db.size(); ++i)
        {
            if (env.db[i] <= settings.thresholdDb)
                continue;

            const auto t = (double) i * SilenceCut::Settings::hop;
            const juce::Range<double> needed (juce::jmax (0.0, t - settings.marginBefore), juce::jmin (takeLength, t + SilenceCut::Settings::hop + settings.marginAfter));
            bool kept = false;

            for (auto& v : voice)
                kept = kept || v.contains (needed) || (needed.getStart() >= v.getStart() - 1.0e-9 && needed.getEnd() <= v.getEnd() + 1.0e-9);

            outside += kept ? 0 : 1;
        }

        check (outside == 0, "Jamais de coupe dans la voix : chaque instant au-dessus du seuil est gardé avec ses marges ("_fr
                               + juce::String (outside) + " hors zone)");
        check (voice.size() == 2 && voice[0].contains (1.27), "La petite pause de 150 ms au milieu de la phrase n'est pas coupée"_fr);
        check (voice.size() == 2 && voice[1].contains (4.35), "La consonne douce (-40 dB) en fin de phrase est gardée"_fr);
        check (voice.size() == 2 && voice[1].getEnd() >= 4.75 + settings.marginAfter - 0.03,
               "Précision : la fin de phrase qui s'éteint sous le seuil (-50 dB) est suivie jusqu'au bout, plus la marge après ("_fr
                 + juce::String (voice.size() == 2 ? voice[1].getEnd() : 0.0, 2) + " s)");
        check (SilenceCut::Settings::hop <= 0.005, "Précision : le niveau est mesuré toutes les 5 ms"_fr);

        auto noiseVoice = SilenceCut::findVoice (SilenceCut::measure (st->noise, 0.0, 3.0), settings, 3.0);
        check (noiseVoice.empty(), "Une prise sans voix au-dessus du seuil : aucune voix trouvée"_fr);
        next();
    });

    //==============================================================================
    // s2) Alt+S sur le clip : la fenêtre d'aperçu s'ouvre, les zones hachurées sont montrées, rien ne change
    steps.push_back ([sp, st, check, track, panel, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* t = EditHelpers::addAudioTrack (edit, nullptr, "Voix");
        st->trackID = t != nullptr ? t->itemID : te::EditItemID();
        te::Clip* clip = nullptr;

        if (t != nullptr)
            if (auto c = EditHelpers::insertAudioFile (*t, st->take, te::TimePosition::fromSeconds (clipStart)))
                clip = c.get();

        if (clip == nullptr || sp->getArrangeView() == nullptr)
        {
            check (false, "Phase 2B : la piste de test a son clip"_fr);
            next();
            return;
        }

        auto* km = sp->getCommandManager().getKeyMappings();
        check (km != nullptr && km->getKeyPressesAssignedToCommand (CommandIDs::cutSilences).contains (juce::KeyPress ('s', juce::ModifierKeys::altModifier, 0)),
               "Raccourci : Alt+S ouvre « Couper les silences »"_fr);

        sp->getSelectionManager().selectOnly (clip);
        sp->getCommandManager().invokeDirectly (CommandIDs::cutSilences, false);
        auto* p = panel();
        auto& vs = sp->getArrangeView()->getViewState();

        if (p == nullptr)
        {
            check (false, "Alt+S : la fenêtre « Couper les silences » s'ouvre"_fr);
            next();
            return;
        }

        const auto& plan = p->getPlan();
        std::vector<te::TimeRange> cuts;

        for (auto& cp : plan.clips)
            for (auto& c : cp.cut)
                cuts.push_back (c);

        check (plan.numCuts == 3 && cuts.size() == 3
                 && near (cuts[0].getStart().inSeconds(), clipStart) && near (cuts[0].getEnd().inSeconds(), clipStart + 0.70)
                 && near (cuts[1].getStart().inSeconds(), clipStart + 2.00) && near (cuts[1].getEnd().inSeconds(), clipStart + 3.10)
                 && near (cuts[2].getStart().inSeconds(), clipStart + 4.95) && near (cuts[2].getEnd().inSeconds(), clipStart + takeLength),
               "Alt+S : la fenêtre s'ouvre et propose 3 silences : le début, entre les phrases, la fin ("_fr + describeRanges (cuts) + ")");
        check (vs.silencePreview.size() == 3, "Aperçu : les 3 zones à couper sont hachurées sur la piste ("_fr + juce::String ((int) vs.silencePreview.size()) + ")");
        check (p->getSummaryText().startsWith ("3 silences"), "Le résumé l'explique : « "_fr + p->getSummaryText() + " »"_fr);
        check (t->getClips().size() == 1 && near (t->getClips()[0]->getPosition().getLength().inSeconds(), takeLength, 0.001)
                 && edit.getUndoManager().getUndoDescription() != "Couper les silences",
               "Aperçu seulement : le clip n'a pas changé ("_fr + describeClips (*t) + ")");

        sp->getArrangeView()->repaint();
        check (saveSnapshot (*sp->getArrangeView(), outDir.getChildFile ("capture-silences-apercu.png")),
               "Capture : l'aperçu des silences à couper (capture-silences-apercu.png)"_fr);
        next();
    });

    //==============================================================================
    // s3) Les réglages changent l'aperçu
    steps.push_back ([sp, check, track, panel] (std::function<void()> next)
    {
        auto* p = panel();

        if (p == nullptr)
        {
            check (false, "Réglages : la fenêtre est ouverte"_fr);
            next();
            return;
        }

        auto& vs = sp->getArrangeView()->getViewState();
        auto firstCutStart = [p] { for (auto& cp : p->getPlan().clips) for (auto& c : cp.cut) if (c.getStart().inSeconds() > clipStart + 1.0) return c.getStart().inSeconds(); return 0.0; };

        // Seuil sous le bruit de fond : tout devient « voix », rien n'est proposé, Appliquer est grisé
        p->getThresholdSlider().setValue (-70.0, juce::sendNotificationSync);
        check (p->getPlan().numCuts == 0 && vs.silencePreview.empty() && ! p->getApplyButton().isEnabled(),
               "Seuil à -70 dB (sous le bruit de fond) : plus rien à couper, « Appliquer » grisé ("_fr + p->getSummaryText() + ")");
        p->getThresholdSlider().setValue (-45.0, juce::sendNotificationSync);

        // Marge après : 500 ms → le silence entre les phrases commence plus tard
        p->getMarginAfterSlider().setValue (500.0, juce::sendNotificationSync);
        const auto later = firstCutStart();
        check (near (later, clipStart + 2.30), "Marge après à 500 ms : la coupe commence 500 ms après la phrase ("_fr + juce::String (later - clipStart, 2) + " s)");
        p->getMarginAfterSlider().setValue (200.0, juce::sendNotificationSync);

        // Marge avant : 300 ms → le début gardé commence plus tôt
        p->getMarginBeforeSlider().setValue (300.0, juce::sendNotificationSync);
        double firstEnd = 0.0;

        for (auto& cp : p->getPlan().clips)
            if (! cp.cut.empty())
                firstEnd = cp.cut.front().getEnd().inSeconds();

        check (near (firstEnd, clipStart + 0.50), "Marge avant à 300 ms : la voix est gardée dès 300 ms avant la phrase ("_fr + juce::String (firstEnd - clipStart, 2) + " s)");
        p->getMarginBeforeSlider().setValue (100.0, juce::sendNotificationSync);

        // Silence minimum : 1 s → le silence du début (0,7 s) reste
        p->getMinimumSlider().setValue (1000.0, juce::sendNotificationSync);
        check (p->getPlan().numCuts == 2, "Silence minimum à 1 s : le silence du début (0,7 s) n'est plus proposé, les deux autres oui ("_fr + juce::String (p->getPlan().numCuts) + ")");
        p->getMinimumSlider().setValue (300.0, juce::sendNotificationSync);

        // Marges à zéro : la pause de 150 ms au milieu de la phrase n'est toujours pas coupée
        p->getMarginBeforeSlider().setValue (0.0, juce::sendNotificationSync);
        p->getMarginAfterSlider().setValue (0.0, juce::sendNotificationSync);
        bool inPhrase = false;

        for (auto& cp : p->getPlan().clips)
            for (auto& c : cp.cut)
                inPhrase = inPhrase || c.overlaps ({ te::TimePosition::fromSeconds (clipStart + 0.80), te::TimePosition::fromSeconds (clipStart + 1.80) });

        check (! inPhrase && p->getPlan().numCuts == 3, "Marges à zéro : la pause de 150 ms dans la phrase n'est jamais coupée"_fr);
        p->getMarginBeforeSlider().setValue (100.0, juce::sendNotificationSync);
        p->getMarginAfterSlider().setValue (200.0, juce::sendNotificationSync);

        check (track()->getClips().size() == 1, "Pendant les réglages, le clip n'a toujours pas changé"_fr);

        // Annuler (Échap) : la fenêtre se ferme, l'aperçu disparaît, rien n'a changé
        p->getCancelButton().triggerClick();
        juce::Timer::callAfterDelay (300, [sp, check, track, next]
        {
            check (sp->getSilencePanelForTest() == nullptr && sp->getArrangeView()->getViewState().silencePreview.empty()
                     && track()->getClips().size() == 1,
                   "Annuler : la fenêtre se ferme, l'aperçu disparaît, le clip est intact"_fr);
            next();
        });
    });

    //==============================================================================
    // s4) Clic droit sur le clip → « Couper les silences... » → Appliquer : 2 morceaux gardés avec fondus anti-clic
    steps.push_back ([sp, st, check, track, panel] (std::function<void()> next)
    {
        auto* t = track();
        auto* clip = t != nullptr && t->getClips().size() == 1 ? t->getClips()[0] : nullptr;

        if (clip == nullptr)
        {
            check (false, "Appliquer : le clip est là"_fr);
            next();
            return;
        }

        sp->getSelectionManager().deselectAll();
        auto menu = sp->getArrangeView()->getCanvas().showClipMenu (*clip, clipStart + 1.0, false);
        auto* item = findItem (menu, "Couper les silences");
        check (item != nullptr && item->text.contains ("Alt+S"), "Menu du clic droit sur le clip : « Couper les silences... (Alt+S) »"_fr);

        if (item != nullptr && item->action != nullptr)
            item->action();

        // Le menu passe par la commande Alt+S (envoyée juste après le clic) : on attend la fenêtre
        waitFor ([panel] { return panel() != nullptr; }, 2.0, [sp, st, check, t, panel, next] (bool)
        {
        auto* p = panel();

            if (p == nullptr)
            {
                check (false, "Menu du clip : la fenêtre « Couper les silences » s'ouvre"_fr);
                next();
                return;
            }

            check (p->getPlan().numCuts == 3, "Menu du clip : la même proposition (3 silences)"_fr);
            p->applyCuts();

            auto clips = t->getClips();
            auto fadeIn = [] (te::Clip* c) { return ClipEdit::getFadeIn (*c); };
            auto fadeOut = [] (te::Clip* c) { return ClipEdit::getFadeOut (*c); };
            const bool two = clips.size() == 2;

            check (two && near (clips[0]->getPosition().getStart().inSeconds(), clipStart + 0.70) && near (clips[0]->getPosition().getEnd().inSeconds(), clipStart + 2.00)
                     && near (clips[1]->getPosition().getStart().inSeconds(), clipStart + 3.10) && near (clips[1]->getPosition().getEnd().inSeconds(), clipStart + 4.95),
                   "Appliquer : les 3 silences sont enlevés, les 2 phrases restent à leur place ("_fr + describeClips (*t) + ")");
            check (two && near (fadeIn (clips[0]), 0.010, 0.001) && near (fadeOut (clips[0]), 0.010, 0.001)
                     && near (fadeIn (clips[1]), 0.010, 0.001) && near (fadeOut (clips[1]), 0.010, 0.001),
                   "Fondus anti-clic de 10 ms à chaque coupe"_fr);
            check (two && near (clips[0]->getPosition().getOffset().inSeconds(), clips[0]->getPosition().getStart().inSeconds() - clipStart, 0.001)
                     && near (clips[1]->getPosition().getOffset().inSeconds(), clips[1]->getPosition().getStart().inSeconds() - clipStart, 0.001),
                   "Chaque morceau joue le bon passage de la prise (pas de décalage)"_fr);
            check (st->take.getSize() == st->takeSize && st->take.getLastModificationTime() == st->takeModified,
                   "Le fichier enregistré n'est jamais modifié : seuls les clips sont coupés"_fr);
            check (sp->getArrangeView()->getViewState().silencePreview.empty(), "Après Appliquer, l'aperçu hachuré disparaît"_fr);
            check (sp->getEdit()->getUndoManager().getUndoDescription() == "Couper les silences", "Une seule action à annuler : « Couper les silences »"_fr);

            // Cmd+Z tout de suite après Appliquer (comme en vrai) : la prise redevient entière, sans fondus
            sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
            auto whole = t->getClips();
            check (whole.size() == 1 && near (whole[0]->getPosition().getStart().inSeconds(), clipStart, 0.001)
                     && near (whole[0]->getPosition().getLength().inSeconds(), takeLength, 0.001)
                     && ClipEdit::getFadeIn (*whole[0]) < 0.0001 && ClipEdit::getFadeOut (*whole[0]) < 0.0001,
                   "Cmd+Z : la prise redevient entière, sans fondus ("_fr + describeClips (*t) + ")");

            // Cmd+Maj+Z : la coupe revient (pour écouter le rendu)
            sp->getCommandManager().invokeDirectly (CommandIDs::redo, false);
            auto again = t->getClips();
            check (again.size() == 2 && near (again[0]->getPosition().getStart().inSeconds(), clipStart + 0.70)
                     && near (again[1]->getPosition().getEnd().inSeconds(), clipStart + 4.95),
                   "Cmd+Maj+Z : la coupe des silences revient ("_fr + describeClips (*t) + ")");

            juce::Timer::callAfterDelay (300, [sp, check, next]
            {
                check (sp->getSilencePanelForTest() == nullptr, "Après Appliquer, la fenêtre se ferme"_fr);
                next();
            });
        });
    });

    // s5) Le rendu : la voix est intacte, les silences coupés sont muets
    steps.push_back ([sp, st, check, info, track, outDir] (std::function<void()> next)
    {
        auto f = outDir.getChildFile ("Silences 2B").getChildFile ("rendu-silences.wav");
        renderTracks (*sp->getEdit(), { track() }, clipStart + takeLength + 0.5, f, [sp, st, check, info, next, f] (bool ok)
        {
            // Information (pas un test) : la dernière étape d'annulation après le rendu
            auto& um = sp->getEdit()->getUndoManager();
            info ("Information : après le rendu, dernière étape d'annulation : « "_fr
                  + (um.getUndoDescription().isEmpty() ? juce::String ("(sans nom)") : um.getUndoDescription()) + " »"_fr);

            auto& e = sp->getEngine();
            const float voiceBefore = peakBetween (e, st->take, 1.45, 1.70), voiceAfter = peakBetween (e, f, clipStart + 1.45, clipStart + 1.70);
            const float voiceB = peakBetween (e, st->take, 3.4, 4.0), voiceBAfter = peakBetween (e, f, clipStart + 3.4, clipStart + 4.0);
            const float gap = rmsBetween (e, f, clipStart + 2.1, clipStart + 3.0), start = rmsBetween (e, f, clipStart + 0.05, clipStart + 0.6);
            const float end = rmsBetween (e, f, clipStart + 5.05, clipStart + 5.9);

            check (ok && std::abs (voiceAfter - voiceBefore) < 0.01f && std::abs (voiceBAfter - voiceB) < 0.01f,
                   "Rendu : les phrases sonnent comme avant (crêtes "_fr + juce::String (voiceAfter, 3) + " / " + juce::String (voiceBefore, 3) + ")");
            check (ok && gap < 1.0e-5f && start < 1.0e-5f && end < 1.0e-5f,
                   "Rendu : les silences coupés sont muets (bruit de fond enlevé) : "_fr + juce::String (gap, 6) + " / " + juce::String (start, 6) + " / " + juce::String (end, 6));
            next();
        });
    });

    // s6) Pour la suite : la prise entière reprend sa place (sans passer par Cmd+Z, déjà vérifié juste après Appliquer)
    steps.push_back ([sp, st, track] (std::function<void()> next)
    {
        if (auto* t = track())
        {
            Lanes::deleteClips (*sp->getEdit(), t->getClips());
            EditHelpers::insertAudioFile (*t, st->take, te::TimePosition::fromSeconds (clipStart));
        }

        next();
    });

    // s7) Une prise sans voix : jamais effacée, même proposée
    steps.push_back ([sp, st, check, track, panel] (std::function<void()> next)
    {
        auto* t = track();

        if (t == nullptr)
        {
            check (false, "Phase 2B : la piste de test est là"_fr);
            next();
            return;
        }
        te::Clip* noiseClip = nullptr;

        if (auto c = EditHelpers::insertAudioFile (*t, st->noise, te::TimePosition::fromSeconds (20.0)))
            noiseClip = c.get();

        if (noiseClip == nullptr)
        {
            check (false, "La prise sans voix est posée"_fr);
            next();
            return;
        }

        sp->openSilencePanel ({ noiseClip }, false);
        auto* p = panel();
        check (p != nullptr && p->getPlan().numCuts == 0 && p->getPlan().clipsWithoutVoice == 1 && ! p->getApplyButton().isEnabled(),
               "Une prise sans voix au-dessus du seuil n'est jamais effacée : rien à couper, « Appliquer » grisé"_fr);

        if (p != nullptr)
            p->cancel();

        juce::Timer::callAfterDelay (300, [sp, check, t, noiseClip, next]
        {
            check (sp->getSilencePanelForTest() == nullptr && noiseClip->getParent() != nullptr, "Annuler : la prise sans voix est toujours là"_fr);
            Lanes::deleteClips (*sp->getEdit(), { noiseClip });
            juce::ignoreUnused (t);
            next();
        });
    });

    //==============================================================================
    // s8) Après un enregistrement : pas de fenêtre par défaut ; si l'option est cochée, pour la nouvelle prise seulement
    steps.push_back ([sp, st, check, track, panel] (std::function<void()> next)
    {
        auto* t = track();

        if (t == nullptr)
        {
            check (false, "Phase 2B : la piste de test est là"_fr);
            next();
            return;
        }
        // Par défaut : une prise enregistrée n'ouvre aucune fenêtre (l'élan n'est pas coupé)
        sp->setSilenceProposalInTests (true);
        sp->simulateRecordingForTest ([t, st] { EditHelpers::insertAudioFile (*t, st->take, te::TimePosition::fromSeconds (30.0)); });

        juce::Timer::callAfterDelay (1300, [sp, st, check, t, panel, next]
        {
        check (panel() == nullptr, "Par défaut, aucune fenêtre ne s'ouvre après un enregistrement"_fr);

        // Option cochée par l'utilisateur : la fenêtre est proposée pour la nouvelle prise
        SilenceCut::setProposedAfterRecording (true);
        sp->simulateRecordingForTest ([t, st] { EditHelpers::insertAudioFile (*t, st->take, te::TimePosition::fromSeconds (50.0)); });

        waitFor ([panel] { return panel() != nullptr; }, 3.0, [sp, check, panel, next] (bool opened)
        {
            auto* p = panel();
            bool onlyNew = false;

            if (p != nullptr && p->getPlan().clips.size() == 1)
                if (auto c = te::findClipForID (*sp->getEdit(), p->getPlan().clips[0].clip))
                    onlyNew = near (c->getPosition().getStart().inSeconds(), 50.0, 0.001);

            check (opened && onlyNew && p->getPlan().numCuts == 3,
                   "Option cochée : après l'enregistrement, la fenêtre s'ouvre pour la nouvelle prise seulement (3 silences proposés)"_fr);

            // Rien n'est appliqué sans accord : on ferme
            if (p != nullptr)
                p->cancel();

            juce::Timer::callAfterDelay (300, next);
        });
        });
    });

    // s9) Option décochée : plus de proposition après l'enregistrement
    steps.push_back ([sp, st, check, track, panel] (std::function<void()> next)
    {
        auto* t = track();

        if (t == nullptr)
        {
            check (false, "Phase 2B : la piste de test est là"_fr);
            next();
            return;
        }
        check (t->getClips().size() == 3, "Fermée sans appliquer : les nouvelles prises sont entières ("_fr + describeClips (*t) + ")");

        SilenceCut::setProposedAfterRecording (false);
        sp->simulateRecordingForTest ([t, st] { EditHelpers::insertAudioFile (*t, st->take, te::TimePosition::fromSeconds (40.0)); });

        juce::Timer::callAfterDelay (1300, [sp, st, check, panel, next]
        {
            check (panel() == nullptr, "Option « Me le proposer après chaque enregistrement » décochée : plus de fenêtre"_fr);
            SilenceCut::setProposedAfterRecording (st->proposalBefore);
            sp->setSilenceProposalInTests (false);
            next();
        });
    });
}
