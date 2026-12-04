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

    /** Fréquence d'un son pur entre deux instants (en comptant les passages par zéro). */
    double frequencyBetween (te::Engine& engine, const juce::File& file, double t1, double t2)
    {
        auto& fm = engine.getAudioFileFormatManager().readFormatManager;
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

        if (reader == nullptr)
            return 0.0;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const auto s2 = juce::jmin (reader->lengthInSamples, (juce::int64) (t2 * reader->sampleRate));

        if (s2 <= s1 + 100)
            return 0.0;

        juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) (s2 - s1));
        reader->read (&buffer, 0, (int) (s2 - s1), s1, true, true);

        int crossings = 0;
        auto* d = buffer.getReadPointer (0);

        for (int i = 1; i < buffer.getNumSamples(); ++i)
            if (d[i - 1] < 0.0f && d[i] >= 0.0f)
                ++crossings;

        return crossings / ((double) (s2 - s1) / reader->sampleRate);
    }

    /** Des étapes qui s'enchaînent : chaque étape appelle next() quand elle a fini. */
    struct Steps  : public std::enable_shared_from_this<Steps>
    {
        std::vector<std::function<void (std::function<void()>)>> list;
        size_t index = 0;

        void run()
        {
            if (index >= list.size())
                return;

            auto& step = list[index++];
            auto self = shared_from_this();
            step ([self] { juce::MessageManager::callAsync ([self] { self->run(); }); });
        }
    };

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

        bool sendsAtZero = true;

        for (auto t : VocalSession::getVocalTracks (*edit))
            for (int bus = 0; bus < 2; ++bus)
                if (auto send = VocalSession::getSend (*t, bus))
                    sendsAtZero = sendsAtZero && send->getGainDb() <= -90.0f;

        report->check (sendsAtZero, when + "envois à zéro au départ (pas de reverb ni de delay sans le vouloir)"_fr);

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

            tc.stop (false, false);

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

            // Envoie du son "chanté" dans la carte simulée (fréquence choisie échantillon par échantillon)
            double phase2 = 0.0;

            auto pump = [&] (juce::int64 numSamples, std::function<double (juce::int64)> freqAt)
            {
                juce::MidiBuffer mb;

                for (juce::int64 done = 0; done < numSamples;)
                {
                    const int n = (int) std::min ((juce::int64) 512, numSamples - done);
                    juce::AudioBuffer<float> b (2, n);

                    for (int i = 0; i < n; ++i)
                    {
                        const float v = 0.25f * (float) std::sin (phase2);
                        phase2 += juce::MathConstants<double>::twoPi * freqAt (done + i) / 44100.0;
                        b.setSample (0, i, v);
                        b.setSample (1, i, v);
                    }

                    hosted.processBlock (b, mb);
                    mb.clear();
                    done += n;
                }
            };

            // 8. Rechanter au même endroit (avec un décompte d'un temps) : l'ancienne prise est gardée
            {
                edit->setCountInMode (te::Edit::CountIn::oneBeat);
                tc.setPosition (0_tp);
                pump (2048, [] (juce::int64) { return 0.0; });   // le temps que la tête de lecture se place

                auto snap = Takes::takeSnapshot (*edit);
                tc.record (false, false);

                // Décompte (1 temps + le demi-temps d'élan du moteur) en silence, puis on chante 2 secondes à 220 Hz
                const auto preRoll = (juce::int64) std::llround (1.5 * 60.0 / EditHelpers::getBpm (*edit) * 44100.0);
                const auto sung = (juce::int64) numBlocks * 512;
                pump (preRoll + sung, [preRoll] (juce::int64 i) { return i < preRoll ? 0.0 : 220.0; });
                tc.stop (false, false);
                edit->setCountInMode (te::Edit::CountIn::none);
                Takes::adoptRecordedTakes (*edit, snap);

                auto clips = leadTrack->getClips();
                report->check (clips.size() == 1 && Takes::getNumTakes (*clips[0]) == 2 && Takes::getActiveTake (*clips[0]) == 1,
                               "Rechanter au même endroit : 2 prises gardées, la nouvelle est jouée"_fr);

            }

            // 9. Enregistrement en boucle (1 mesure) : 3 passages = 3 prises de plus
            {
                auto& ts = edit->tempoSequence;
                const auto loopEnd = ts.toTime (te::BeatPosition::fromBeats ((double) EditHelpers::getTimeSigNumerator (*edit)));
                tc.setLoopRange ({ 0_tp, loopEnd });
                tc.looping = true;

                tc.setPosition (0_tp);
                pump (2048, [] (juce::int64) { return 0.0; });

                auto snap = Takes::takeSnapshot (*edit);
                tc.record (false, false);
                const auto loopSamples = (juce::int64) std::llround (loopEnd.inSeconds() * 44100.0);
                pump (loopSamples * 3 - 600, [loopSamples] (juce::int64 i)
                {
                    const double freqs[] = { 440.0, 550.0, 660.0 };
                    return freqs[std::min ((juce::int64) 2, i / loopSamples)];
                });
                tc.stop (false, false);
                tc.looping = false;
                Takes::adoptRecordedTakes (*edit, snap);

                auto clips = leadTrack->getClips();
                juce::StringArray names;

                if (clips.size() == 1)
                    for (int k = 0; k < Takes::getNumTakes (*clips[0]); ++k)
                        names.add (Takes::getTakeFile (*clips[0], k).getFileName());

                report->check (clips.size() == 1 && Takes::getNumTakes (*clips[0]) == 5 && Takes::getActiveTake (*clips[0]) == 4,
                               "Boucle : 3 passages = 3 prises de plus, 5 prises en tout ("_fr + names.joinIntoString (", ") + ")");
                report->check (std::abs (tc.getLoopRange().getEnd().inSeconds() - loopEnd.inSeconds()) < 0.001,
                               "Zone de boucle : 1 mesure ("_fr + juce::String (loopEnd.inSeconds(), 3) + " s)");
            }

            edit->setCountInMode (previousCountIn);
        }
    }

    if (arrangeView != nullptr)
        arrangeView->zoomToFitProject();

    // 10. Captures, rendus audio (prises, morceaux de prises, mix, voix seule), réouverture
    auto sp = juce::Component::SafePointer<MainComponent> (this);
    auto steps = std::make_shared<Steps>();

    // Rendu de la session entre 0 et 4 secondes, avec ou sans le beat
    auto renderSession = [sp] (const juce::File& dest, bool withBeat, std::function<void (bool, juce::String)> done)
    {
        auto& edit = *sp->edit;
        auto beatTrack = VocalSession::findTrack (edit, VocalSession::Role::beat);

        if (beatTrack != nullptr)
            beatTrack->setMute (! withBeat);

        te::Renderer::Parameters p (edit);
        p.destFile = dest;
        p.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 24;
        p.sampleRateForAudio = 44100.0;
        p.blockSizeForAudio = 512;
        p.time = te::TimeRange (0_tp, te::TimePosition::fromSeconds (4.0));
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        p.checkNodesForAudio = false;

        renderAsync (p, [sp, beatTrack, done] (bool ok, juce::String error)
        {
            if (sp != nullptr && beatTrack != nullptr)
                beatTrack->setMute (false);

            done (ok, error);
        });
    };

    auto leadClip = [sp] () -> te::Clip*
    {
        auto lead = VocalSession::findTrack (*sp->edit, R::lead);
        return lead != nullptr && ! lead->getClips().isEmpty() ? lead->getClips().getFirst() : nullptr;
    };

    auto freqText = [] (double f) { return juce::String (juce::roundToInt (f)) + " Hz"; };

    // a) attendre la sauvegarde automatique, puis capture avec les couloirs de prises ouverts
    steps->list.push_back ([sp, report, outDir] (std::function<void()> next)
    {
        juce::Timer::callAfterDelay (2500, [sp, report, outDir, next]
        {
            if (sp == nullptr)
                return;

            report->check (sp->projectFile.loadFileAsString().contains ("Lead - Prise 1.wav"),
                           "Session sauvegardée automatiquement après la prise (la prise est dans le fichier .docart)"_fr);
            report->check (sp->edit != nullptr && sp->edit->clickTrackEnabled.get(), "Métronome allumé (touche C)"_fr);

            if (auto lead = VocalSession::findTrack (*sp->edit, R::lead))
            {
                sp->arrangeView->getViewState().setLanesOpen (*lead, true);
                report->check (sp->arrangeView->getViewState().getNumLanesShown (*lead) == 5, "Couloirs de prises ouverts sous le Lead (5 couloirs)"_fr);
            }

            sp->arrangeView->zoomToFitProject();
            juce::Timer::callAfterDelay (1500, [sp, report, outDir, next]
            {
                if (sp == nullptr)
                    return;

                report->check (saveSnapshot (*sp, outDir.getChildFile ("capture.png")), "Capture de la session (capture.png)");
                next();
            });
        });
    });

    // b) la prise jouée est la dernière (660 Hz)
    steps->list.push_back ([sp, report, renderSession, outDir, freqText] (std::function<void()> next)
    {
        auto leadFile = outDir.getChildFile ("lead prise jouee.wav");
        renderSession (leadFile, false, [sp, report, leadFile, freqText, next] (bool ok, juce::String)
        {
            const double f = frequencyBetween (sp->engine, leadFile, 0.3, 2.3);
            report->check (ok && std::abs (f - 660.0) < 15.0, "Prise jouée : la dernière (attendu 660 Hz, mesuré "_fr + freqText (f) + ")");
            next();
        });
    });

    // c) choisir la prise 1 (330 Hz)
    steps->list.push_back ([sp, report, renderSession, outDir, leadClip, freqText] (std::function<void()> next)
    {
        auto leadFile = outDir.getChildFile ("lead prise 1.wav");
        if (auto c = leadClip())
        {
            Takes::setActiveTake (*c, 0);


        }

        renderSession (leadFile, false, [sp, report, leadFile, freqText, next] (bool ok, juce::String)
        {
            const double f = frequencyBetween (sp->engine, leadFile, 0.3, 1.8);
            report->check (ok && std::abs (f - 330.0) < 15.0, "Choisir la prise 1 (attendu 330 Hz, mesuré "_fr + freqText (f) + ")");
            next();
        });
    });

    // c2) la prise 2 a été chantée avec de l'avance dans son fichier : elle doit rester bien calée (220 Hz dès le début)
    steps->list.push_back ([sp, report, renderSession, outDir, leadClip, freqText] (std::function<void()> next)
    {
        auto leadFile = outDir.getChildFile ("lead prise 2.wav");

        if (auto c = leadClip())
            Takes::setActiveTake (*c, 1);

        renderSession (leadFile, false, [sp, report, leadFile, freqText, next] (bool ok, juce::String)
        {
            const double f = frequencyBetween (sp->engine, leadFile, 0.3, 1.8);
            report->check (ok && std::abs (f - 220.0) < 15.0, "Choisir la prise 2, bien calée (attendu 220 Hz, mesuré "_fr + freqText (f) + ")");
            next();
        });
    });

    // d) garder les meilleurs morceaux : prise 3 partout, puis prise 4 de 1,0 s à 1,8 s
    steps->list.push_back ([sp, report, renderSession, outDir, freqText] (std::function<void()> next)
    {
        auto leadFile = outDir.getChildFile ("lead morceaux.wav");
        auto lead = VocalSession::findTrack (*sp->edit, R::lead);

        if (lead != nullptr)
        {
            sp->edit->getUndoManager().beginNewTransaction ("Choisir la prise");
            Takes::useTakeEverywhere (*lead, 2);
            Takes::useTakeForRange (*lead, 3, { te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (1.8) });
            report->check (lead->getClips().size() == 3, "Morceau de prise : le clip est coupé en 3 morceaux"_fr);
        }

        renderSession (leadFile, false, [sp, report, leadFile, freqText, next] (bool ok, juce::String)
        {
            const double a = frequencyBetween (sp->engine, leadFile, 0.2, 0.9);
            const double b = frequencyBetween (sp->engine, leadFile, 1.1, 1.7);
            const double c = frequencyBetween (sp->engine, leadFile, 1.9, 2.5);
            report->check (ok && std::abs (a - 440.0) < 15.0 && std::abs (b - 550.0) < 15.0 && std::abs (c - 440.0) < 15.0,
                           "Morceaux : prise 3, puis prise 4, puis prise 3 (mesuré "_fr + freqText (a) + ", " + freqText (b) + ", " + freqText (c) + ")");
            next();
        });
    });

    // e) enregistrer, rouvrir : les prises et les choix sont gardés
    steps->list.push_back ([sp, report] (std::function<void()> next)
    {
        te::EditFileOperations (*sp->edit).save (false, true, false);
        sp->openProjectFile (sp->projectFile);

        juce::Array<int> actives;
        bool allHaveTakes = true;

        if (auto lead = VocalSession::findTrack (*sp->edit, R::lead))
        {
            for (auto c : lead->getClips())
            {
                actives.add (Takes::getActiveTake (*c) + 1);
                allHaveTakes = allHaveTakes && Takes::getNumTakes (*c) == 5;
            }
        }

        report->check (allHaveTakes && actives == juce::Array<int> { 3, 4, 3 },
                       "Après réouverture : 3 morceaux, 5 prises chacun, prises 3 / 4 / 3 gardées"_fr);
        next();
    });

    // f) mix complet
    steps->list.push_back ([sp, report, renderSession, outDir] (std::function<void()> next)
    {
        auto mixFile = outDir.getChildFile ("mix test.wav");

        renderSession (mixFile, true, [sp, report, mixFile, next] (bool ok, juce::String error)
        {
            const float mixPeak = peakBetween (sp->engine, mixFile, 0.0, 4.0);
            report->check (ok && mixPeak > 0.05f, "Rendu du mix : niveau crête "_fr + juce::String (mixPeak, 3) + (ok ? "" : " (" + error + ")"));
            next();
        });
    });

    // g) voix seule avec l'envoi Reverb du Lead monté : la voix passe par le Bus Voix, et la traîne suit la fin de la voix
    steps->list.push_back ([sp, report, renderSession, outDir] (std::function<void()> next)
    {
        auto lead = VocalSession::findTrack (*sp->edit, R::lead);
        double leadEnd = 0.0;

        if (lead != nullptr)
        {
            if (auto send = VocalSession::getSend (*lead, 0))
                send->setGainDb (-12.0f);

            for (auto c : lead->getClips())
                leadEnd = juce::jmax (leadEnd, c->getPosition().getEnd().inSeconds());
        }

        auto voiceFile = outDir.getChildFile ("voix seule test.wav");

        renderSession (voiceFile, false, [sp, report, voiceFile, leadEnd, next] (bool ok, juce::String error)
        {
            const float voicePeak = peakBetween (sp->engine, voiceFile, 0.2, 1.8);
            const float tailPeak = peakBetween (sp->engine, voiceFile, leadEnd + 0.15, 3.95);

            report->check (ok && voicePeak > 0.05f, "Voix seule : le Lead sort bien par le Bus Voix (crête "_fr
                                                      + juce::String (voicePeak, 3) + (ok ? ")" : ", " + error + ")"));
            report->check (tailPeak > 0.0005f && tailPeak < voicePeak,
                           "Voix seule : traîne de la Reverb après la fin de la voix (crête "_fr + juce::String (tailPeak, 4) + ")");
            next();
        });
    });

    // h) rapport
    steps->list.push_back ([sp, report, outDir, onDone] (std::function<void()>)
    {
        if (sp != nullptr && sp->edit != nullptr)
            sp->edit->getTransport().ensureContextAllocated();

        auto text = report->lines.joinIntoString ("\n") + "\n\n" + (report->ok ? "SELFTEST OK" : "SELFTEST ECHEC") + "\n";
        outDir.getChildFile ("report.txt").replaceWithText (text);
        onDone (report->ok, text);
    });

    steps->run();
}
