// =============================================================================
//  Test automatique de DOC ART STUDIO
//  Lancé avec :  "DOC ART STUDIO" --selftest <dossier>
//  Il vérifie les fonctions principales sans carte son et écrit report.txt.
// =============================================================================

#include "MainComponent.h"

namespace
{
    /** Écrit un petit son de test : une grosse caisse à 120 BPM (WAV stéréo) ou une basse (FLAC mono). */
    bool writeTestAudio (const juce::File& f, bool bass)
    {
        std::unique_ptr<juce::AudioFormat> format;

        if (bass)
            format = std::make_unique<juce::FlacAudioFormat>();
        else
            format = std::make_unique<juce::WavAudioFormat>();

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);

        auto writer = format->createWriterFor (out, juce::AudioFormatWriterOptions()
                                                      .withSampleRate (44100.0)
                                                      .withNumChannels (bass ? 1 : 2)
                                                      .withBitsPerSample (bass ? 16 : 24));

        if (writer == nullptr)
            return false;

        const int sr = 44100, len = sr * 4;
        juce::AudioBuffer<float> buffer (bass ? 1 : 2, len);

        for (int i = 0; i < len; ++i)
        {
            const double t = i / (double) sr;
            float v;

            if (bass)
            {
                v = (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 55.0 * t));
            }
            else
            {
                const double bt = std::fmod (t, 0.5);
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
}

void MainComponent::runSelfTest (const juce::File& outDir, std::function<void (bool, juce::String)> onDone)
{
    selfTestMode = true;
    auto report = std::make_shared<Report>();
    report->info ("DOC ART STUDIO " DOCART_VERSION " - " + juce::SystemStats::getOperatingSystemName());

    outDir.deleteRecursively();
    outDir.createDirectory();

    // 1. Projet de test (comme Fichier > Nouveau projet)
    createNewProject ("Projet test", outDir);
    auto projectFolder = outDir.getChildFile ("Projet test");
    auto file = projectFolder.getChildFile ("Projet test.docart");
    report->check (edit != nullptr && projectFile == file && file.existsAsFile(), "Création d'un projet"_fr);
    report->check (edit != nullptr && EditHelpers::getTracks (*edit).size() == 1
                     && EditHelpers::getTracks (*edit).getFirst()->getName() == "Audio 1", "Nouveau projet : une piste « Audio 1 »"_fr);

    if (edit == nullptr)
    {
        onDone (false, report->lines.joinIntoString ("\n"));
        return;
    }

    // 2. Sons de test : WAV + FLAC (le FLAC teste la conversion en WAV à l'import)
    auto wav = outDir.getChildFile ("beat test.wav");
    auto flac = outDir.getChildFile ("basse test.flac");
    report->check (writeTestAudio (wav, false) && writeTestAudio (flac, true), "Création des sons de test"_fr);

    // 3. Import : le premier fichier va sur la piste vide, le second sur une nouvelle piste
    importFiles ({ wav.getFullPathName(), flac.getFullPathName() }, 0, 0_tp);
    auto tracks = EditHelpers::getTracks (*edit);
    report->check (tracks.size() == 2, "Import : 2 pistes (" + juce::String (tracks.size()) + ")");

    if (tracks.size() < 2)
    {
        onDone (false, report->lines.joinIntoString ("\n"));
        return;
    }

    report->check (tracks[0]->getClips().size() == 1 && tracks[1]->getClips().size() == 1, "Import : un clip par piste");
    report->check (tracks[0]->getName() == "beat test", "Import : la piste prend le nom du fichier");
    report->check (projectFolder.getChildFile ("Audio").getChildFile ("basse test.wav").existsAsFile(),
                   "Import : FLAC converti en WAV dans le dossier Audio du projet");

    const auto clipLength = tracks[0]->getClips().getFirst()->getPosition().getLength().inSeconds();
    report->check (std::abs (clipLength - 4.0) < 0.01, "Import : durée du clip = 4 s ("_fr + juce::String (clipLength, 3) + ")");

    // 4. Effets intégrés en insert
    for (auto type : { te::EqualiserPlugin::xmlTypeName, te::CompressorPlugin::xmlTypeName, te::ReverbPlugin::xmlTypeName })
        if (auto p = edit->getPluginCache().createNewPlugin (type, {}))
            EditHelpers::insertPlugin (tracks[0]->pluginList, p, 99);

    auto inserts = EditHelpers::getInsertPlugins (tracks[0]->pluginList);
    report->check (inserts.size() == 3, "Effets : 3 inserts sur la piste 1");
    report->check (tracks[0]->pluginList.indexOf (inserts.getLast()) < tracks[0]->pluginList.indexOf (tracks[0]->getVolumePlugin()),
                   "Effets : placés avant le volume (pré-fader)"_fr);

    // 5. Édition : couper, dupliquer, annuler, fondus, volume, tempo
    edit->getTransport().setPosition (te::TimePosition::fromSeconds (1.0));
    selectionManager.selectOnly (tracks[0]->getClips().getFirst());
    const int numSplit = EditHelpers::splitAtPlayhead (*edit, selectionManager, nullptr);
    report->check (numSplit == 1 && tracks[0]->getClips().size() == 2, "Couper un clip à la tête de lecture"_fr);

    edit->getUndoManager().undo();
    report->check (tracks[0]->getClips().size() == 1, "Annuler");
    edit->getUndoManager().redo();
    report->check (tracks[0]->getClips().size() == 2, "Rétablir"_fr);

    selectionManager.selectOnly (tracks[1]->getClips().getFirst());
    EditHelpers::duplicateSelectedClips (*edit, selectionManager);
    report->check (tracks[1]->getClips().size() == 2
                     && std::abs (tracks[1]->getClips()[1]->getPosition().getStart().inSeconds() - 4.0) < 0.01,
                   "Dupliquer un clip (placé juste après)"_fr);

    if (auto* ac = dynamic_cast<te::AudioClipBase*> (tracks[1]->getClips().getFirst()))
    {
        ac->setFadeIn (te::TimeDuration::fromSeconds (0.25));
        report->check (std::abs (ac->getFadeIn().inSeconds() - 0.25) < 0.001, "Fondu d'entrée"_fr);
    }

    tracks[1]->getVolumePlugin()->setVolumeDb (-6.0f);
    tracks[1]->getVolumePlugin()->setPan (-0.5f);
    report->check (std::abs (tracks[1]->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.1f, "Volume de piste");

    EditHelpers::setBpm (*edit, 98.0);
    report->check (std::abs (EditHelpers::getBpm (*edit) - 98.0) < 0.001, "Tempo 98 BPM");

    // 6. Plugins de l'ordinateur : recherche (dans un processus à part), chargement, fenêtre
    {
        auto& pm = engine.getPluginManager();
        auto& known = pm.knownPluginList;
        const auto pedal = outDir.getChildFile ("scan-pedal.txt");
        const auto scanStart = juce::Time::getMillisecondCounter();
        int numScanned = 0;

        for (auto* format : pm.pluginFormatManager.getFormats())
        {
            const auto name = format->getName();

            if (! (name.containsIgnoreCase ("VST3") || name.containsIgnoreCase ("AudioUnit")))
                continue;

            juce::PluginDirectoryScanner scanner (known, *format, format->getDefaultLocationsToSearch(), true, pedal, false);
            juce::String current;

            while (juce::Time::getMillisecondCounter() - scanStart < 90000)
            {
                ++numScanned;

                if (! scanner.scanNextFile (true, current))
                    break;
            }
        }

        juce::StringArray found;

        for (auto& d : known.getTypes())
            found.add (d.name + " (" + EditHelpers::getPluginFormatLabel (d) + ")");

        report->info ("Plugins : " + juce::String (known.getNumTypes()) + " trouvés"_fr
                        + (found.isEmpty() ? juce::String() : " - " + found.joinIntoString (", ").substring (0, 300)));

        // On charge un effet externe sur la piste 1 (le nôtre "Test Gain", ou un effet Apple sur Mac)
        juce::PluginDescription chosen;
        bool hasChoice = false;

        for (auto& d : known.getTypes())
        {
            if (d.isInstrument)
                continue;

            const bool preferred = d.name.containsIgnoreCase ("Test Gain") || d.name.containsIgnoreCase ("AUDelay")
                                    || d.name.containsIgnoreCase ("AUMatrixReverb") || d.name.containsIgnoreCase ("AUPeakLimiter");

            if (! hasChoice || preferred)
            {
                chosen = d;
                hasChoice = true;

                if (preferred)
                    break;
            }
        }

        if (hasChoice)
        {
            auto plugin = edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, chosen);
            auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin.get());
            report->check (ext != nullptr && ext->getAudioPluginInstance() != nullptr,
                           "Plugin externe chargé : "_fr + chosen.name + " (" + EditHelpers::getPluginFormatLabel (chosen) + ")");

            if (ext != nullptr && ext->getAudioPluginInstance() != nullptr)
            {
                EditHelpers::insertPlugin (tracks[0]->pluginList, plugin, 99);
                plugin->showWindowExplicitly();
                const bool windowOpen = plugin->windowState != nullptr && plugin->windowState->isWindowShowing();
                report->check (windowOpen, "Fenêtre du plugin ouverte"_fr);

                if (windowOpen)
                    plugin->windowState->closeWindowExplicitly();
            }
        }
        else
        {
            report->info ("Aucun plugin d'effet installé sur cette machine : test du chargement sauté"_fr);
        }
    }

    // 7. Enregistrement puis rechargement du projet
    te::EditFileOperations (*edit).save (false, true, false);
    report->check (file.existsAsFile(), "Enregistrement du fichier .docart");

    openProjectFile (file);
    tracks = EditHelpers::getTracks (*edit);
    report->check (tracks.size() == 2 && tracks[0]->getClips().size() == 2 && tracks[1]->getClips().size() == 2,
                   "Rechargement : pistes et clips retrouvés"_fr);
    {
        const int numInserts = tracks.size() == 2 ? EditHelpers::getInsertPlugins (tracks[0]->pluginList).size() : 0;
        report->check (numInserts >= 3, "Rechargement : effets retrouvés ("_fr + juce::String (numInserts) + ")");
    }
    report->check (std::abs (EditHelpers::getBpm (*edit) - 98.0) < 0.001, "Rechargement : tempo retrouvé"_fr);

    if (tracks.size() == 2)
        if (auto* wc = dynamic_cast<te::WaveAudioClip*> (tracks[1]->getClips().getFirst()))
            report->check (wc->getAudioFile().getFile().existsAsFile(), "Rechargement : fichiers audio trouvés (chemins relatifs)"_fr);

    if (arrangeView != nullptr)
        arrangeView->zoomToFitProject();

    // 8. Capture d'écran, puis export du mixage (en tâche de fond)
    auto sp = juce::Component::SafePointer<MainComponent> (this);

    juce::Timer::callAfterDelay (2500, [sp, report, outDir, onDone]
    {
        if (sp == nullptr)
            return;

        auto shot = sp->createComponentSnapshot (sp->getLocalBounds(), true, 1.0f);
        auto shotFile = outDir.getChildFile ("capture.png");
        shotFile.deleteFile();

        {
            juce::FileOutputStream fos (shotFile);
            juce::PNGImageFormat png;
            report->check (fos.openedOk() && png.writeImageToStream (shot, fos), "Capture d'écran (capture.png)"_fr);
        }

        auto mixFile = outDir.getChildFile ("mixage test.wav");
        auto& edit = *sp->edit;

        te::Renderer::Parameters p (edit);
        p.destFile = mixFile;
        p.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 24;
        p.sampleRateForAudio = 44100.0;
        p.blockSizeForAudio = 512;
        p.time = te::TimeRange (0_tp, EditHelpers::getProjectEnd (edit));
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        p.checkNodesForAudio = false;
        report->info ("Export de " + juce::String (p.time.getLength().inSeconds(), 2) + " s...");

        auto handleHolder = std::make_shared<std::shared_ptr<te::EditRenderer::Handle>>();

        *handleHolder = te::EditRenderer::render (p, [sp, report, mixFile, outDir, onDone, handleHolder] (tl::expected<juce::File, std::string> result)
        {
            juce::MessageManager::callAsync ([sp, report, mixFile, outDir, onDone, handleHolder, result]
            {
                handleHolder->reset();

                if (sp == nullptr)
                {
                    onDone (false, "La fenêtre a été fermée pendant le test"_fr);
                    return;
                }

                report->check (result.has_value(), "Export : rendu terminé"_fr
                                                     + (result.has_value() ? juce::String() : " (" + juce::String (result.error()) + ")"));

                auto& fm = sp->engine.getAudioFileFormatManager().readFormatManager;
                std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (mixFile));
                report->check (reader != nullptr, "Export : fichier WAV lisible");

                if (reader != nullptr)
                {
                    const double secs = (double) reader->lengthInSamples / reader->sampleRate;
                    juce::Range<float> levels[2];
                    reader->readMaxLevels (0, reader->lengthInSamples, levels, (int) juce::jmin (2u, reader->numChannels));
                    const float peak = juce::jmax (levels[0].getEnd(), -levels[0].getStart());
                    report->check (reader->numChannels == 2, "Export : stéréo"_fr);
                    report->check (secs > 7.0 && secs < 9.0, "Export : durée "_fr + juce::String (secs, 2) + " s");
                    report->check (peak > 0.05f && peak < 1.5f, "Export : niveau crête "_fr + juce::String (peak, 3));
                }

                if (sp->edit != nullptr)
                    sp->edit->getTransport().ensureContextAllocated();

                auto text = report->lines.joinIntoString ("\n") + "\n\n" + (report->ok ? "SELFTEST OK" : "SELFTEST ECHEC") + "\n";
                outDir.getChildFile ("report.txt").replaceWithText (text);
                onDone (report->ok, text);
            });
        });
    });
}
