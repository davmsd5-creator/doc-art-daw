// =============================================================================
//  Test automatique de la V5, étape 3 : le master pour le streaming
//  m1) La mesure : signaux de l'EBU (Tech 3341) : sinus 1 kHz à -23 et -33 dBFS,
//      portes (-36 / -23 / -36 dBFS), crête réelle d'un sinus à fs/4 décalé de 45°.
//  m2) DOC ART Master hors ligne : rien ne dépasse le plafond (-1 dBTP), le retard
//      est retiré, transparent quand il n'y a rien à faire.
//  m3) Projet > Préparer le master pour le streaming : -14 LUFS, crête réelle sous
//      -1 dBTP, mesurés sur le vrai rendu ; export du master (WAV 24 bits) ;
//      la fenêtre de l'effet ; Annuler enlève tout.
// =============================================================================

#include "SelfTestKit.h"
#include "AutoMaster.h"

using namespace SelfTestKit;

namespace
{
    /** Un sinus stéréo (même signal à gauche et à droite), par morceaux de niveaux. */
    juce::AudioBuffer<float> stereoSine (double sr, double hz, std::initializer_list<std::pair<double, float>> parts, double phaseDeg = 0.0)
    {
        double total = 0.0;

        for (auto& p : parts)
            total += p.first;

        juce::AudioBuffer<float> b (2, (int) (total * sr));
        int pos = 0;

        for (auto& [seconds, dbfs] : parts)
        {
            const float amp = juce::Decibels::decibelsToGain (dbfs);
            const int n = (int) (seconds * sr);

            for (int i = 0; i < n && pos < b.getNumSamples(); ++i, ++pos)
            {
                const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * pos / sr + phaseDeg * juce::MathConstants<double>::pi / 180.0);
                b.setSample (0, pos, v);
                b.setSample (1, pos, v);
            }
        }

        return b;
    }

    /** Un petit « morceau » : kick toutes les 0,5 s, charleston, accord tenu. Crêtes vers -0,5 dBFS. */
    juce::AudioBuffer<float> testSong (double sr, double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));
        juce::Random random (7);

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const double beat = std::fmod (t, 0.5);
            const double kick = 0.85 * std::exp (-beat * 9.0) * std::sin (juce::MathConstants<double>::twoPi * (55.0 + 60.0 * std::exp (-beat * 30.0)) * beat);
            const double hat = std::fmod (t + 0.25, 0.5) < 0.03 ? 0.25 * (random.nextFloat() * 2.0f - 1.0f) : 0.0;
            const double chord = 0.05 * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t) + std::sin (juce::MathConstants<double>::twoPi * 277.2 * t)
                                         + std::sin (juce::MathConstants<double>::twoPi * 329.6 * t));
            b.setSample (0, i, (float) (kick + hat + chord));
            b.setSample (1, i, (float) (kick + 0.8 * hat + chord));
        }

        return b;
    }

    int peakIndex (const juce::AudioBuffer<float>& b)
    {
        int index = 0;
        float best = 0.0f;

        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > best)
            {
                best = std::abs (b.getSample (0, i));
                index = i;
            }

        return index;
    }

    juce::Component* findWindowNamed (const juce::String& name)
    {
        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                if (w->getName() == name && w->isShowing())
                    return w;

        return nullptr;
    }
}

void SelfTestKit::addMasterTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    // m1) La mesure, sur les signaux de référence de l'EBU
    steps.push_back ([check] (std::function<void()> next)
    {
        constexpr double sr = 48000.0;
        const auto a23 = Loudness::analyse (stereoSine (sr, 1000.0, { { 20.0, -23.0f } }), sr);
        const auto a33 = Loudness::analyse (stereoSine (sr, 1000.0, { { 20.0, -33.0f } }), sr);
        check (std::abs (a23.integrated + 23.0f) <= 0.1f && std::abs (a33.integrated + 33.0f) <= 0.1f,
               "V5, étape 3 : la loudness d'un sinus 1 kHz stéréo à -23 dBFS = "_fr + Loudness::lufsText (a23.integrated)
                 + ", à -33 dBFS = "_fr + Loudness::lufsText (a33.integrated) + " (EBU Tech 3341 : -23,0 et -33,0)");

        const auto gated = Loudness::analyse (stereoSine (sr, 1000.0, { { 10.0, -36.0f }, { 60.0, -23.0f }, { 10.0, -36.0f } }), sr, false);
        check (std::abs (gated.integrated + 23.0f) <= 0.1f,
               "La porte relative laisse de côté les passages calmes : "_fr + Loudness::lufsText (gated.integrated) + " (-23,0 attendu)");

        Loudness::Meter meter;
        meter.prepare (sr);
        const auto sine = stereoSine (sr, 1000.0, { { 20.0, -23.0f } });

        for (int pos = 0; pos < sine.getNumSamples(); pos += 512)
        {
            const float* chans[2] = { sine.getReadPointer (0, pos), sine.getReadPointer (1, pos) };
            meter.process (chans, 2, juce::jmin (512, sine.getNumSamples() - pos));
        }

        check (std::abs (meter.getIntegrated() + 23.0f) <= 0.1f && std::abs (meter.getMomentary() + 23.0f) <= 0.1f
                 && std::abs (meter.getShortTerm() + 23.0f) <= 0.1f,
               "Le vumètre en direct : intégrée "_fr + Loudness::lufsText (meter.getIntegrated()) + ", court terme "
                 + Loudness::lufsText (meter.getShortTerm()));

        const auto tp = Loudness::analyse (stereoSine (sr, sr / 4.0, { { 2.0, -6.0206f } }, 45.0), sr);
        check (std::abs (tp.samplePeak + 9.03f) <= 0.05f && std::abs (tp.truePeak + 6.02f) <= 0.2f,
               "La crête réelle : sinus à 12 kHz décalé de 45° : échantillons à "_fr + juce::String (tp.samplePeak, 2)
                 + " dBFS, crête réelle "_fr + juce::String (tp.truePeak, 2) + " dBTP (-6,02 attendu)");
        next();
    });

    // m2) DOC ART Master hors ligne
    steps.push_back ([check] (std::function<void()> next)
    {
        constexpr double sr = 44100.0;
        auto song = testSong (sr, 10.0);
        song.applyGain (0.3f);                  // un mix pas fini : crêtes vers -11 dBFS
        const auto in = Loudness::analyse (song, sr);

        MasterDsp::Settings s;
        s.gainDb = 14.0f;
        s.glue = 0.25f;
        s.ceilingDb = -1.0f;
        float limiting = 0.0f;
        const auto loud = MasterDsp::renderOffline (song, sr, s, &limiting);
        const auto out = Loudness::analyse (loud, sr);

        check (out.truePeak <= -0.95f && out.samplePeak <= -1.0f + 0.01f && out.integrated > in.integrated + 9.0f && limiting > 2.0f,
               "DOC ART Master, Gain +14 dB : crête réelle "_fr + Loudness::dbtpText (out.truePeak) + " (plafond -1), loudness "
                 + Loudness::lufsText (in.integrated) + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + Loudness::lufsText (out.integrated)
                 + ", limiteur " + juce::String (limiting, 1) + " dB");

        // Le retard du limiteur est retiré : un clic ressort au même endroit
        juce::AudioBuffer<float> click (2, (int) sr * 2);
        click.clear();
        click.setSample (0, 44100, 0.1f);
        click.setSample (1, 44100, 0.1f);
        MasterDsp::Settings flat;
        flat.glue = 0.0f;
        flat.lowCutHz = 10.0f;
        const auto clickOut = MasterDsp::renderOffline (click, sr, flat);
        check (std::abs (peakIndex (clickOut) - 44100) <= 1, "Le retard du limiteur (2 ms) est retiré : le clic ressort au même échantillon"_fr);

        // Rien à faire : le son ressort tel quel
        const auto quiet = stereoSine (sr, 1000.0, { { 3.0, -20.0f } });
        const auto quietOut = MasterDsp::renderOffline (quiet, sr, flat);
        const float diff = juce::Decibels::gainToDecibels (quietOut.getRMSLevel (0, 22050, 88200) / quiet.getRMSLevel (0, 22050, 88200));
        check (std::abs (diff) < 0.05f, "Sans gain, sans colle et loin du plafond, DOC ART Master laisse passer le son tel quel ("_fr
                                          + juce::String (diff, 3) + " dB)");
        next();
    });

    // m3) Projet > Préparer le master pour le streaming
    steps.push_back ([sp, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        check (findMasterPlugin (edit) == nullptr, "Au départ, pas de DOC ART Master sur le Master"_fr);

        sp->getCommandManager().invokeDirectly (CommandIDs::prepareMaster, false);
        check (sp->getMasterPanel() != nullptr, "Projet > Préparer le master pour le streaming : la fenêtre s'ouvre"_fr);

        waitFor ([sp] { return sp == nullptr || sp->getMasterPanel() == nullptr || sp->getMasterPanel()->isDone(); }, 180.0,
                 [sp, check, info, outDir, next] (bool finished)
        {
            if (sp == nullptr)
                return;

            auto* panel = sp->getMasterPanel();
            check (finished && panel != nullptr && panel->isDone(), "Le calcul du master se termine"_fr);

            if (panel == nullptr || ! panel->isDone())
            {
                sp->closeMasterPanel();
                next();
                return;
            }

            auto& edit = *sp->getEdit();
            const auto r = panel->getResult();
            auto* master = findMasterPlugin (edit);
            info ("Master : avant " + Loudness::lufsText (r.before.integrated) + " / " + Loudness::dbtpText (r.before.truePeak)
                    + ", après "_fr + Loudness::lufsText (r.after.integrated) + " / " + Loudness::dbtpText (r.after.truePeak)
                    + ", Gain " + juce::String (r.gainDb, 2) + " dB en " + juce::String (r.tries) + " essais, limiteur "
                    + juce::String (r.maxLimitingDb, 1) + " dB" + (r.error.isNotEmpty() ? " - " + r.error : juce::String()));

            info ("Annuler (après le calcul) : "_fr + edit.getUndoManager().getUndoDescription());
            check (r.ok && r.added && master != nullptr && master->isEnabled() && std::abs (master->gain->getCurrentValue() - r.gainDb) < 0.01f,
                   "DOC ART Master est ajouté à la fin des effets du Master, avec le Gain trouvé ("_fr + juce::String (r.gainDb, 2) + " dB)");
            check (r.ok && std::abs (r.after.integrated - AutoMaster::targetLufs) <= 0.5f,
                   "Le master mesuré sur le vrai rendu : "_fr + Loudness::lufsText (r.after.integrated) + " (objectif -14 LUFS)");
            check (r.ok && r.after.truePeak <= -0.9f, "Sa crête réelle : "_fr + Loudness::dbtpText (r.after.truePeak) + " (sous -1 dBTP)");
            check (edit.getMasterVolumePlugin() == nullptr || std::abs (edit.getMasterVolumePlugin()->getVolumeDb()) < 0.01f,
                   "Le fader du Master (qui agit après DOC ART Master) est à 0 dB"_fr
                     + (r.masterFaderReset ? " (remis depuis " + juce::String (r.masterFaderWasDb, 1) + " dB)" : juce::String()));

            const auto text = AutoMaster::explain (r);
            check (text.contains ("-14 LUFS") && text.contains ("crête réelle"_fr) && text.contains ("Spotify"),
                   "La fenêtre explique la loudness, la crête réelle et le rôle de chaque réglage"_fr);
            check (saveSnapshot (*panel, outDir.getChildFile ("capture-master.png")), "Capture de la fenêtre du master (capture-master.png)"_fr);

            // L'export : le normaliser est éteint (DOC ART Master règle le volume)
            {
                ExportPanel exportPanel (edit, sp->getSessionFile());
                check (! exportPanel.getNormaliseToggle().isEnabled() && exportPanel.getNormaliseToggle().getButtonText().contains ("DOC ART Master"),
                       "Exporter (Cmd+E) : « Normaliser le mix » est éteint, c'est DOC ART Master qui règle le volume"_fr);
            }

            auto exported = std::make_shared<juce::File>();
            auto exportDone = std::make_shared<bool> (false);
            panel->exportMaster (outDir, [exported, exportDone] (const juce::File& f) { *exported = f; *exportDone = true; });

            waitFor ([exportDone, sp] { return *exportDone || sp == nullptr; }, 90.0, [sp, check, info, exported, outDir, next] (bool)
            {
                if (sp == nullptr)
                    return;

                const auto a = Loudness::analyseFile (*exported);
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (*exported));
                check (exported->getFileName().endsWith ("- master.wav") && reader != nullptr && reader->bitsPerSample == 24
                         && (int) reader->sampleRate == 44100 && std::abs (a.integrated - AutoMaster::targetLufs) <= 0.5f && a.truePeak <= -0.9f,
                       "Exporter le master : « "_fr + exported->getFileName() + " », WAV 24 bits 44,1 kHz, "_fr
                         + Loudness::lufsText (a.integrated) + ", " + Loudness::dbtpText (a.truePeak));
                reader.reset();

                // La fenêtre de l'effet (une fois la fenêtre du master fermée)
                sp->closeMasterPanel();

                if (auto* m = findMasterPlugin (*sp->getEdit()))
                    m->showWindowExplicitly();

                juce::Timer::callAfterDelay (500, [sp, check, info, outDir, next]
                {
                    if (sp == nullptr)
                        return;

                    auto& edit2 = *sp->getEdit();
                    auto* m = findMasterPlugin (edit2);
                    auto* window = m != nullptr ? findWindowNamed (m->getName()) : nullptr;
                    check (window != nullptr && saveSnapshot (*window, outDir.getChildFile ("capture-master-effet.png")),
                           "La fenêtre de « DOC ART Master » s'ouvre : vumètres LUFS, crête réelle, limiteur (capture-master-effet.png)"_fr);

                    if (m != nullptr)
                        m->hideWindowForShutdown();

                    // Annuler : DOC ART Master et son Gain s'en vont (une seule action)
                    sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
                    check (findMasterPlugin (edit2) == nullptr, "Annuler : DOC ART Master s'en va du Master (ajout et Gain : une seule action)"_fr);
                    next();
                });
            });
        });
    });
}
