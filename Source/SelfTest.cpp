// =============================================================================
//  Test automatique de DOC ART STUDIO (V1, étapes 1 et 2)
//  Lancé avec :  "DOC ART STUDIO" --selftest <dossier>
//  Il vérifie la session voix sans carte son et écrit report.txt + des captures.
// =============================================================================

#include "MainComponent.h"

namespace
{
    /** Un beat de test (grosse caisse sur les temps, stéréo) ou une "voix" de test (note tenue avec vibrato, mono). */
    bool writeTestAudio (const juce::File& f, bool voice, double seconds)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;

        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions()
                                                  .withSampleRate (44100.0)
                                                  .withNumChannels (voice ? 1 : 2)
                                                  .withBitsPerSample (24));

        if (writer == nullptr)
            return false;

        const int sr = 44100, len = (int) (sr * seconds);
        juce::AudioBuffer<float> buffer (voice ? 1 : 2, len);
        double phase = 0.0;

        for (int i = 0; i < len; ++i)
        {
            const double t = i / (double) sr;
            float v;

            if (voice)
            {
                const double freq = 220.0 * std::pow (2.0, 0.3 / 12.0 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t));
                phase += juce::MathConstants<double>::twoPi * freq / sr;
                const double env = juce::jmin (1.0, t * 20.0) * juce::jmin (1.0, (seconds - t) * 20.0);
                v = (float) (0.45 * env * (std::sin (phase) + 0.3 * std::sin (2.0 * phase) + 0.12 * std::sin (3.0 * phase)));
            }
            else
            {
                const double bt = std::fmod (t, 60.0 / 92.0);
                const double freq = 50.0 + 120.0 * std::exp (-bt * 30.0);
                v = (float) (0.8 * std::exp (-bt * 18.0) * std::sin (juce::MathConstants<double>::twoPi * freq * bt));
            }

            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, v);
        }

        return writer->writeFromAudioSampleBuffer (buffer, 0, len);
    }

    struct Report
    {
        juce::StringArray lines;
        bool ok = true;

        void check (bool condition, const juce::String& what)
        {
            lines.add ((condition ? "[OK]    " : "[ECHEC] ") + what);
            ok = ok && condition;
        }

        void info (const juce::String& what)    { lines.add ("        " + what); }
    };

    bool saveSnapshot (juce::Component& c, const juce::File& file)
    {
        auto shot = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        file.deleteFile();
        juce::FileOutputStream fos (file);
        juce::PNGImageFormat png;
        return fos.openedOk() && png.writeImageToStream (shot, fos);
    }

    /** Niveau crête d'un fichier audio entre deux instants (en secondes). */
    float peakBetween (te::Engine& engine, const juce::File& file, double t1, double t2)
    {
        auto& fm = engine.getAudioFileFormatManager().readFormatManager;
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

        if (reader == nullptr)
            return -1.0f;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const auto s2 = juce::jmin (reader->lengthInSamples, (juce::int64) (t2 * reader->sampleRate));

        if (s2 <= s1)
            return 0.0f;

        juce::Range<float> levels[2];
        reader->readMaxLevels (s1, s2 - s1, levels, (int) juce::jmin (2u, reader->numChannels));
        return juce::jmax (levels[0].getEnd(), -levels[0].getStart());
    }

    /** Rendu en tâche de fond, puis appel de la fonction donnée sur le fil principal. */
    void renderAsync (const te::Renderer::Parameters& p, std::function<void (bool ok, juce::String error)> done)
    {
        auto holder = std::make_shared<std::shared_ptr<te::EditRenderer::Handle>>();

        *holder = te::EditRenderer::render (p, [holder, done] (tl::expected<juce::File, std::string> result)
        {
            juce::MessageManager::callAsync ([holder, done, result]
            {
                holder->reset();
                done (result.has_value(), result.has_value() ? juce::String() : juce::String (result.error()));
            });
        });
    }
}

void MainComponent::runSelfTest (const juce::File& outDir, std::function<void (bool, juce::String)> onDone)
{
    using R = VocalSession::Role;

    selfTestMode = true;
    auto report = std::make_shared<Report>();
    report->info ("DOC ART STUDIO " JUCE_APPLICATION_VERSION_STRING " - " + VocalSession::getStageText()
                    + " - " + juce::SystemStats::getOperatingSystemName());

    outDir.deleteRecursively();
    outDir.createDirectory();

    // 0. Écran d'accueil
    report->check (startScreen.isVisible(), "Écran d'accueil affiché au démarrage"_fr);
    report->check (saveSnapshot (*this, outDir.getChildFile ("capture-accueil.png")), "Capture de l'écran d'accueil"_fr);

    // 1. Lecture du tempo dans le nom des fichiers
    report->check (VocalSession::findBpmInFileName ("beat afro 102 bpm") == 102.0
                     && VocalSession::findBpmInFileName ("Kizomba_98BPM_Am") == 98.0
                     && VocalSession::findBpmInFileName ("BPM 120 instru") == 120.0
                     && VocalSession::findBpmInFileName ("beat 2024 final") == 0.0
                     && VocalSession::findBpmInFileName ("amapiano 112.5bpm") == 112.5,
                   "Tempo lu dans le nom du fichier (102 / 98 / 120 / aucun / 112.5)");

    // 2. Nouvelle session voix
    VocalSession::Settings settings;
    settings.name = "Session test";
    settings.bpm = 98.0;
    settings.keyRoot = 9;
    settings.minor = true;

    report->check (createSession (settings, outDir), "Création d'une session voix"_fr);
    auto file = outDir.getChildFile ("Session test").getChildFile ("Session test.docart");
    report->check (edit != nullptr && projectFile == file && file.existsAsFile(), "Fichier de session enregistré (.docart)"_fr);

    if (edit == nullptr)
    {
        onDone (false, report->lines.joinIntoString ("\n"));
        return;
    }

    auto checkSession = [this, report] (const juce::String& when)
    {
        auto tracks = VocalSession::getAllTracks (*edit);
        juce::StringArray names;

        for (auto t : tracks)
            names.add (t->getName());

        const juce::StringArray expected { "Beat", "Lead", "Double", "Backs", "Chœurs"_fr, "Ad-libs", "Reverb", "Delay", "Bus Voix" };
        report->check (names == expected, when + "9 pistes dans l'ordre (" + names.joinIntoString (", ") + ")");

        const R roles[] = { R::beat, R::lead, R::doubleVoice, R::backs, R::choirs, R::adlibs, R::reverb, R::delay, R::bus };
        bool rolesOk = tracks.size() == 9;

        for (int i = 0; rolesOk && i < 9; ++i)
            rolesOk = VocalSession::getRole (*tracks[i]) == roles[i];

        report->check (rolesOk, when + "rôle de chaque piste (LEAD, BACKS...)"_fr);

        auto bus = VocalSession::findTrack (*edit, R::bus);
        bool routingOk = bus != nullptr && bus->getOutput().getDestinationTrack() == nullptr;

        for (auto t : VocalSession::getVocalTracks (*edit))
            routingOk = routingOk && t->getOutput().getDestinationTrack() == bus;

        for (auto r : { R::reverb, R::delay })
            if (auto t = VocalSession::findTrack (*edit, r))
                routingOk = routingOk && t->getOutput().getDestinationTrack() == bus;

        if (auto beat = VocalSession::findTrack (*edit, R::beat))
            routingOk = routingOk && beat->getOutput().getDestinationTrack() == nullptr;

        report->check (routingOk, when + "branchements : voix, Reverb et Delay vers le Bus Voix, Bus Voix et Beat vers le Master");

        bool sendsOk = VocalSession::getVocalTracks (*edit).size() == 5;

        for (auto t : VocalSession::getVocalTracks (*edit))
        {
            auto rv = VocalSession::getSend (*t, 0);
            auto dl = VocalSession::getSend (*t, 1);
            sendsOk = sendsOk && rv != nullptr && dl != nullptr
                       && t->pluginList.indexOf (rv) > t->pluginList.indexOf (t->getVolumePlugin());
        }

        report->check (sendsOk, when + "envois Reverb et Delay sur les 5 pistes voix (après le volume)"_fr);

        auto hasReturn = [] (te::AudioTrack* t, int bus, auto* effectType) -> bool
        {
            if (t == nullptr)
                return false;

            bool ret = false, fx = false;

            for (auto p : t->pluginList)
            {
                if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p))
                    ret = ret || r->busNumber.get() == bus;

                fx = fx || dynamic_cast<decltype (effectType)> (p) != nullptr;
            }

            return ret && fx;
        };

        report->check (hasReturn (VocalSession::findTrack (*edit, R::reverb), 0, (te::ReverbPlugin*) nullptr)
                         && hasReturn (VocalSession::findTrack (*edit, R::delay), 1, (te::DelayPlugin*) nullptr),
                       when + "retours d'effets : Reverb et Delay prêts"_fr);
    };

    checkSession ("Session : ");
    report->check (std::abs (EditHelpers::getBpm (*edit) - 98.0) < 0.001, "Tempo 98 BPM");
    report->check (VocalSession::getKeyName (*edit) == "La mineur", "Tonalité : "_fr + VocalSession::getKeyName (*edit));

    // 3. Import du beat (le nom du fichier contient 92 BPM)
    auto beatFile = outDir.getChildFile ("beat test 92 bpm.wav");
    auto voiceFile = outDir.getChildFile ("voix test.wav");
    report->check (writeTestAudio (beatFile, false, 4.0) && writeTestAudio (voiceFile, true, 2.0), "Création des sons de test"_fr);

    auto beat = VocalSession::findTrack (*edit, R::beat);
    importFiles ({ beatFile.getFullPathName() }, nullptr, 0_tp, false);
    report->check (beat != nullptr && beat->getClips().size() == 1, "Import : le beat arrive sur la piste Beat");
    report->check (file.getParentDirectory().getChildFile ("Audio").getChildFile ("beat test 92 bpm.wav").existsAsFile(),
                   "Import : le beat est copié dans le dossier de la session"_fr);
    report->check (std::abs (EditHelpers::getBpm (*edit) - 92.0) < 0.001,
                   "Import : tempo repris du nom du fichier (" + juce::String (EditHelpers::getBpm (*edit), 2) + " BPM)");

    int delayMs = 0;

    if (auto dt = VocalSession::findTrack (*edit, R::delay))
        for (auto p : dt->pluginList)
            if (auto d = dynamic_cast<te::DelayPlugin*> (p))
                delayMs = d->lengthMs.get();

    report->check (delayMs == juce::roundToInt (60000.0 / 92.0 * 0.75), "Delay recalé sur le tempo : "_fr + juce::String (delayMs) + " ms");

    // Une "voix" sur le Lead, pour vérifier le chemin Lead -> Bus Voix -> Master et les envois
    auto lead = VocalSession::findTrack (*edit, R::lead);

    if (lead != nullptr)
    {
        auto prepared = EditHelpers::prepareAudioFileForProject (engine, voiceFile, getProjectFolder());
        report->check (EditHelpers::insertAudioFile (*lead, prepared, 0_tp) != nullptr, "Une prise de test sur la piste Lead");
    }

    // 4. Tempo, tonalité, annuler
    edit->getUndoManager().beginNewTransaction ("Tonalité"_fr);
    VocalSession::setKey (*edit, 7, false);
    report->check (VocalSession::getKeyName (*edit) == "Sol majeur", "Changer la tonalité (Sol majeur)"_fr);
    edit->getUndoManager().undo();
    report->check (VocalSession::getKeyName (*edit) == "La mineur", "Annuler le changement de tonalité"_fr);

    // 5. Lecture (sans carte son, la tête de lecture doit quand même bouger si un appareil existe)
    report->info ("Carte son : "_fr + (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr
                                         ? engine.getDeviceManager().deviceManager.getCurrentAudioDevice()->getName()
                                         : juce::String ("aucune")));

    // 6. Enregistrement puis réouverture
    te::EditFileOperations (*edit).save (false, true, false);
    openProjectFile (file);
    report->check (edit != nullptr, "Réouverture de la session"_fr);

    if (edit == nullptr)
    {
        onDone (false, report->lines.joinIntoString ("\n"));
        return;
    }

    checkSession ("Après réouverture : "_fr);
    report->check (std::abs (EditHelpers::getBpm (*edit) - 92.0) < 0.001, "Après réouverture : tempo 92 BPM"_fr);
    report->check (VocalSession::getKeyName (*edit) == "La mineur", "Après réouverture : tonalité La mineur"_fr);

    beat = VocalSession::findTrack (*edit, R::beat);
    report->check (beat != nullptr && beat->getClips().size() == 1, "Après réouverture : le beat est là"_fr);

    // 7. Enregistrement avec une carte son simulée (2 entrées) : armer, écouter, enregistrer 2 secondes
    {
        auto& dm = engine.getDeviceManager();
        dm.setCpuLimitBeforeMuting (1000.0);
        auto& hosted = dm.getHostedAudioDeviceInterface();

        te::HostedAudioDeviceInterface::Parameters hp;
        hp.sampleRate = 44100.0;
        hp.blockSize = 512;
        hp.inputChannels = 2;
        hp.outputChannels = 2;
        hosted.initialise (hp);
        hosted.prepareToPlay (44100.0, 512);
        dm.dispatchPendingUpdates();

        // Une vraie carte son arrive en écoute « automatique » (la carte simulée, elle, arrive en écoute « allumée »)
        for (auto* wip : dm.getWaveInputDevices())
            wip->setMonitorMode (te::InputDevice::MonitorMode::automatic);

        EditHelpers::prepareWaveInputs (engine);

        openProjectFile (file);   // la session voit maintenant les entrées de la carte simulée
        edit->getTransport().ensureContextAllocated();
        edit->dispatchPendingUpdatesSynchronously();

        auto inputs = EditHelpers::getWaveInputs (*edit);
        report->check (inputs.size() >= 1, "Carte son simulée : "_fr + juce::String (inputs.size()) + " entrées"_fr);

        bool monitorOffByDefault = true;
        juce::StringArray modes;

        for (auto* wip : engine.getDeviceManager().getWaveInputDevices())
        {
            monitorOffByDefault = monitorOffByDefault && wip->getMonitorMode() == te::InputDevice::MonitorMode::off
                                   && wip->getMergeMode() == te::WaveInputDevice::getMergeModes()[1];
            modes.add (wip->getName() + " : écoute "_fr + juce::String ((int) wip->getMonitorMode()) + ", " + wip->getMergeMode());
        }

        report->check (monitorOffByDefault, "Entrées : écoute éteinte par défaut, mode « remplacer » pour les prises"_fr
                                              + (monitorOffByDefault ? juce::String() : " (" + modes.joinIntoString (" | ") + ")"));

        auto leadTrack = VocalSession::findTrack (*edit, R::lead);

        if (leadTrack != nullptr && ! inputs.isEmpty())
        {
            EditHelpers::setArmed (*leadTrack, true);
            edit->dispatchPendingUpdatesSynchronously();
            report->check (EditHelpers::isArmed (*leadTrack) && EditHelpers::getTrackInput (*leadTrack) != nullptr,
                           "Armer la piste Lead (entrée : "_fr + EditHelpers::getInputName (EditHelpers::getTrackInput (*leadTrack)) + ")");

            EditHelpers::setMonitoring (*leadTrack, true);
            const bool monitorOn = EditHelpers::isMonitoring (*leadTrack);
            EditHelpers::setMonitoring (*leadTrack, false);
            report->check (monitorOn && ! EditHelpers::isMonitoring (*leadTrack), "Écoute : allumer puis éteindre"_fr);

            const auto previousCountIn = edit->getCountInMode();
            edit->setCountInMode (te::Edit::CountIn::none);
            edit->clickTrackEnabled = true;

            auto& tc = edit->getTransport();
            tc.setPosition (0_tp);
            tc.record (false, false);
            report->check (tc.isRecording(), "Enregistrement lancé"_fr);

            // 2 secondes de "voix" : un son à 330 Hz, crête 0,25, sur l'entrée 1
            juce::AudioBuffer<float> block (2, 512);
            juce::MidiBuffer midi;
            double phase = 0.0;
            const int numBlocks = (int) std::ceil (2.0 * 44100.0 / 512.0);

            for (int b = 0; b < numBlocks; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float v = 0.25f * (float) std::sin (phase);
                    phase += juce::MathConstants<double>::twoPi * 330.0 / 44100.0;
                    block.setSample (0, i, v);
                    block.setSample (1, i, v);
                }

                hosted.processBlock (block, midi);
                midi.clear();
            }

            tc.stop (false, true);
            edit->setCountInMode (previousCountIn);

            auto clips = leadTrack->getClips();
            report->check (clips.size() == 1, "Prise : un seul clip sur le Lead (la nouvelle prise remplace l'ancienne), trouvé : "_fr
                                                + juce::String (clips.size()));

            if (auto wc = clips.size() == 1 ? dynamic_cast<te::WaveAudioClip*> (clips[0]) : nullptr)
            {
                auto f = wc->getSourceFileReference().getFile();
                report->check (f.getFileName() == "Lead - Prise 1.wav" && f.getParentDirectory() == getProjectFolder().getChildFile ("Audio"),
                               "Prise rangée dans le dossier Audio de la session : "_fr + f.getFileName());

                const double expected = numBlocks * 512 / 44100.0;
                const double len = wc->getPosition().getLength().inSeconds();
                report->check (std::abs (len - expected) < 0.05, "Durée de la prise : "_fr + juce::String (len, 3) + " s (attendu "_fr
                                                                    + juce::String (expected, 3) + " s)");

                const float pk = peakBetween (engine, f, 0.1, 1.9);
                report->check (pk > 0.2f && pk < 0.3f, "Niveau de la prise : crête "_fr + juce::String (pk, 3) + " (attendu 0,25)");
            }

            onRecordingStopped();   // comme après un vrai enregistrement : sauvegarde automatique
        }
    }

    if (arrangeView != nullptr)
        arrangeView->zoomToFitProject();

    // 8. Capture de la session, puis rendus audio (mix complet, puis voix seule pour tester les branchements)
    auto sp = juce::Component::SafePointer<MainComponent> (this);

    juce::Timer::callAfterDelay (2500, [sp, report, outDir, onDone]
    {
        if (sp == nullptr)
            return;

        // La sauvegarde automatique a écrit la nouvelle prise dans le fichier de la session
        report->check (sp->projectFile.loadFileAsString().contains ("source=\"Audio/Lead - Prise 1.wav\""),
                       "Session sauvegardée automatiquement après la prise (la prise est dans le fichier .docart)"_fr);
        report->check (sp->edit != nullptr && sp->edit->clickTrackEnabled.get(), "Métronome allumé (touche C)"_fr);
        report->check (saveSnapshot (*sp, outDir.getChildFile ("capture.png")), "Capture de la session (capture.png)");

        auto& edit = *sp->edit;
        auto mixFile = outDir.getChildFile ("mix test.wav");

        te::Renderer::Parameters p (edit);
        p.destFile = mixFile;
        p.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 24;
        p.sampleRateForAudio = 44100.0;
        p.blockSizeForAudio = 512;
        p.time = te::TimeRange (0_tp, te::TimePosition::fromSeconds (4.0));
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        p.checkNodesForAudio = false;

        renderAsync (p, [sp, report, outDir, onDone, mixFile, p] (bool ok, juce::String error)
        {
            if (sp == nullptr)
                return;

            auto& engine = sp->engine;
            const float mixPeak = peakBetween (engine, mixFile, 0.0, 4.0);
            report->check (ok && mixPeak > 0.05f, "Rendu du mix : niveau crête "_fr + juce::String (mixPeak, 3) + (ok ? "" : " (" + error + ")"));

            // Voix seule : on coupe le beat, le Lead doit sortir par le Bus Voix, avec la traîne Reverb/Delay après la note
            auto beatTrack = VocalSession::findTrack (*sp->edit, VocalSession::Role::beat);

            if (beatTrack != nullptr)
                beatTrack->setMute (true);

            auto voiceFile = outDir.getChildFile ("voix seule test.wav");
            auto p2 = p;
            p2.destFile = voiceFile;

            renderAsync (p2, [sp, report, outDir, onDone, voiceFile, beatTrack] (bool ok2, juce::String error2)
            {
                if (sp == nullptr)
                    return;

                if (beatTrack != nullptr)
                    beatTrack->setMute (false);

                auto& engine2 = sp->engine;
                const float voicePeak = peakBetween (engine2, voiceFile, 0.2, 1.8);
                const float tailPeak = peakBetween (engine2, voiceFile, 2.15, 3.9);

                report->check (ok2 && voicePeak > 0.05f, "Voix seule : le Lead sort bien par le Bus Voix (crête "_fr
                                                           + juce::String (voicePeak, 3) + (ok2 ? ")" : ", " + error2 + ")"));
                report->check (tailPeak > 0.0005f && tailPeak < voicePeak,
                               "Voix seule : traîne Reverb / Delay après la fin de la note (crête "_fr + juce::String (tailPeak, 4) + ")");

                if (sp->edit != nullptr)
                    sp->edit->getTransport().ensureContextAllocated();

                auto text = report->lines.joinIntoString ("\n") + "\n\n" + (report->ok ? "SELFTEST OK" : "SELFTEST ECHEC") + "\n";
                outDir.getChildFile ("report.txt").replaceWithText (text);
                onDone (report->ok, text);
            });
        });
    });
}
