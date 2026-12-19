#pragma once

// =============================================================================
//  Outils des tests automatiques des étapes 5 et suivantes (--selftest).
//  Les étapes 1 à 4 ont les leurs dans SelfTest.cpp.
// =============================================================================

#include "MainComponent.h"
#include "Commands.h"

namespace SelfTestKit
{
    using Step  = std::function<void (std::function<void()>)>;
    using Check = std::function<void (bool, const juce::String&)>;
    using Info  = std::function<void (const juce::String&)>;

    /** Étape 5 : éditer (scinder, déplacer, copier, rallonger, fondus, volume des clips, presse-papiers, sections). */
    void addEditingTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Étape 6 : la console (faders, panoramique, inserts, envois, sorties, Master, vumètres, plugins). */
    void addMixerTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Étape 7 : exporter (mix, pistes séparées, zones, formats, fenêtre « Exporter »). */
    void addExportTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V2, étape 1 : la chaîne voix « DOC ART Voix ». */
    void addVoiceChainTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V2, étape 2 : la justesse en direct « DOC ART Justesse ». */
    void addPitchCorrectTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V2, étape 3 : mes réglages. */
    void addPresetTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V3, étape 1 : accorder (l'éditeur de notes). */
    void addTuningTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V3, étape 2 : retoucher les notes (couper, recoller, début et fin, volume, transitions, timbre). */
    void addNoteEditingTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V3, étape 3 : harmonies et MIDI. */
    void addHarmonyTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V4, étape 1 : aligner une doublure sur le lead. */
    void addAlignTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V4, étape 2 : les respirations. */
    void addBreathTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);


    /** V5, étape 1 : le tempo et la tonalité du beat. */
    void addBeatAnalysisTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V5, étape 2 : proposer un mix des voix. */
    void addMixTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V5, étape 3 : le master pour le streaming. */
    void addMasterTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6 : les effets DOC ART (architecture commune, puis chaque effet). */
    void addFxTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6, étape 4 : l'automation (couloirs, points, rendu, Touch / Latch / Écriture). */
    void addAutomationTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6, étape 5 : prises et édition (fondus enchaînés, prises supprimées, repères, décalage fin, raccourcis). */
    void addEditProTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6, étape 6 : plugins externes et chaînes d'effets (catégories, chaînes, plugins introuvables). */
    void addPluginTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6, étape 7 : sécurité des projets (sauvegarde automatique, récupération, fichiers manquants, historique, versions). */
    void addProjectTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6, étape 8 : l'export pro (groupes, retours d'effet, formats, zones entre repères, rapport). */
    void addExportProTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** V6, étape 9 : le moteur (charge, décrochages, latence, lissage, multipiste, test de charge). */
    void addEngineTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Bibliothèque : presets centraux, collections personnelles, chaînes vocales (cahier des charges V6). */
    void addLibraryTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase 2A : projet neuf vide, hauteur des pistes, prises en boucle sans pistes automatiques. */
    void addFoundationTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Corrections après le test Mac de la phase 2A (appelé par addFoundationTests) : boucle sur la règle,
        prises sur la piste, clic droit dans la zone vide, hauteur des pistes au clavier. */
    void addFoundationFixTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase 2B : couper les silences après l'enregistrement (aperçu, réglages, fondus, annulation). */
    void addSilenceTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Correction B : menus, formes d'onde, export MP3 et départs des pistes, écoute en direct dans « Accorder ». */
    void addCorrectionBTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase inspecteur : l'inspecteur de piste à gauche (suit la piste choisie, réglages réels, afficher / masquer). */
    void addInspectorTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase console : tranches, clic droit, réglages de la voie (inserts, EQ, envois), Master, projet vide. */
    void addConsoleTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase routage : plusieurs pistes sélectionnées, groupes, groupes d'effets, envois, aucune boucle, pistes inutilisées. */
    void addRoutingTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase automation complète : envois, groupes, dessin, réglage fin, couper / rallumer, effacer, copier, session. */
    void addAutomationFullTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase 5 : règle (formats), presets jamais écrasés sans confirmation, chaînes par style, Browser et Média, préécoute. */
    void addBrowserTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase 6 : Comp Pro (son mesuré, moteur réel, anciens projets, menus, réglages d'usine, fenêtre). */
    void addCompProTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Phase 6, suite : la famille Dynamique (18 effets, leur son mesuré, leurs réglages, leur fenêtre). */
    void addDynamicsTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);
    void addMultibandTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);
    void addEqTests (MainComponent&, std::vector<Step>&, Check, Info, juce::File outDir);

    /** Deux sons purs mélangés (ex. une voix à 440 Hz et un « s » à 8 kHz). */
    inline bool writeTwoTones (const juce::File& f, double f1, float a1, double f2, float a2, double seconds)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24));

        if (writer == nullptr)
            return false;

        const int len = (int) (44100.0 * seconds);
        juce::AudioBuffer<float> buffer (1, len);

        for (int i = 0; i < len; ++i)
            buffer.setSample (0, i, a1 * (float) std::sin (juce::MathConstants<double>::twoPi * f1 * i / 44100.0)
                                  + a2 * (float) std::sin (juce::MathConstants<double>::twoPi * f2 * i / 44100.0));

        return writer->writeFromAudioSampleBuffer (buffer, 0, len);
    }

    /** Amplitude d'une fréquence précise dans un fichier, entre deux instants (algorithme de Goertzel, canal gauche). */
    inline double toneAmplitude (te::Engine& engine, const juce::File& file, double frequency, double t1, double t2)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

        if (reader == nullptr)
            return -1.0;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const auto s2 = juce::jmin (reader->lengthInSamples, (juce::int64) (t2 * reader->sampleRate));
        const int n = (int) juce::jmax ((juce::int64) 0, s2 - s1);

        if (n < 64)
            return 0.0;

        juce::AudioBuffer<float> buffer ((int) reader->numChannels, n);
        reader->read (&buffer, 0, n, s1, true, true);

        const double w = juce::MathConstants<double>::twoPi * frequency / reader->sampleRate;
        const double coeff = 2.0 * std::cos (w);
        double q1 = 0.0, q2 = 0.0;
        auto* d = buffer.getReadPointer (0);

        for (int i = 0; i < n; ++i)
        {
            const double q0 = coeff * q1 - q2 + d[i];
            q2 = q1;
            q1 = q0;
        }

        const double power = q1 * q1 + q2 * q2 - coeff * q1 * q2;
        return 2.0 * std::sqrt (juce::jmax (0.0, power)) / n;
    }

    /** Niveau crête d'un seul canal (0 = gauche, 1 = droite). */
    inline float channelPeakBetween (te::Engine& engine, const juce::File& file, int channel, double t1, double t2)
    {
        auto& fm = engine.getAudioFileFormatManager().readFormatManager;
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

        if (reader == nullptr || channel >= (int) reader->numChannels)
            return -1.0f;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const auto s2 = juce::jmin (reader->lengthInSamples, (juce::int64) (t2 * reader->sampleRate));

        if (s2 <= s1)
            return 0.0f;

        juce::Range<float> levels[2];
        reader->readMaxLevels (s1, s2 - s1, levels, (int) juce::jmin (2u, reader->numChannels));
        return juce::jmax (levels[channel].getEnd(), -levels[channel].getStart());
    }

    /** Fait tourner la carte son simulée du test pendant `seconds` secondes (la lecture avance). */
    inline void pumpAudio (te::Engine& engine, double seconds)
    {
        auto& hosted = engine.getDeviceManager().getHostedAudioDeviceInterface();
        juce::MidiBuffer mb;
        const auto total = (juce::int64) std::llround (seconds * 44100.0);

        for (juce::int64 done = 0; done < total;)
        {
            const int n = (int) std::min ((juce::int64) 512, total - done);
            juce::AudioBuffer<float> b (2, n);
            b.clear();
            hosted.processBlock (b, mb);
            mb.clear();
            done += n;
        }
    }

    //==============================================================================
    /** Un son pur (sinus) en WAV 24 bits, 44,1 kHz. */
    inline bool writeTone (const juce::File& f, double frequency, double seconds, float amplitude, int numChannels = 1)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions()
                                                  .withSampleRate (44100.0)
                                                  .withNumChannels (numChannels)
                                                  .withBitsPerSample (24));

        if (writer == nullptr)
            return false;

        const int len = (int) (44100.0 * seconds);
        juce::AudioBuffer<float> buffer (numChannels, len);

        for (int i = 0; i < len; ++i)
        {
            const float v = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / 44100.0);

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.setSample (ch, i, v);
        }

        return writer->writeFromAudioSampleBuffer (buffer, 0, len);
    }

    /** Niveau crête d'un fichier audio entre deux instants (secondes). -1 si le fichier ne s'ouvre pas. */
    inline float peakBetween (te::Engine& engine, const juce::File& file, double t1, double t2)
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
        const int n = (int) juce::jmin (2u, reader->numChannels);
        reader->readMaxLevels (s1, s2 - s1, levels, n);

        float peak = 0.0f;

        for (int ch = 0; ch < n; ++ch)
            peak = juce::jmax (peak, levels[ch].getEnd(), -levels[ch].getStart());

        return peak;
    }

    /** Fréquence d'un son pur entre deux instants (passages par zéro). */
    inline double frequencyBetween (te::Engine& engine, const juce::File& file, double t1, double t2)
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

        // Les passages par zéro (en montant), placés au plus juste entre deux échantillons : du premier au dernier
        int crossings = 0;
        double first = -1.0, last = -1.0;
        auto* d = buffer.getReadPointer (0);

        for (int i = 1; i < buffer.getNumSamples(); ++i)
        {
            if (d[i - 1] < 0.0f && d[i] >= 0.0f)
            {
                const double at = (double) (i - 1) + (double) (-d[i - 1]) / (double) (d[i] - d[i - 1]);

                if (first < 0.0)
                    first = at;

                last = at;
                ++crossings;
            }
        }

        if (crossings < 2 || last <= first)
            return crossings / ((double) (s2 - s1) / reader->sampleRate);

        return (double) (crossings - 1) / ((last - first) / reader->sampleRate);
    }

    inline bool saveSnapshot (juce::Component& c, const juce::File& file)
    {
        auto shot = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        file.deleteFile();
        juce::FileOutputStream fos (file);
        juce::PNGImageFormat png;
        return fos.openedOk() && png.writeImageToStream (shot, fos);
    }

    /** Rendu (export) en arrière-plan, comme le fait le logiciel. */
    inline void renderAsync (const te::Renderer::Parameters& p, std::function<void (bool ok, juce::String error)> done)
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

    /** Rendu de quelques pistes seulement, de 0 à `seconds`. */
    inline void renderTracks (te::Edit& edit, const juce::Array<te::Track*>& tracks, double seconds, const juce::File& dest,
                              std::function<void (bool ok)> done)
    {
        const bool click = edit.clickTrackEnabled.get();
        edit.clickTrackEnabled = false;

        te::Renderer::Parameters p (edit);
        p.destFile = dest;
        p.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 24;
        p.sampleRateForAudio = 44100.0;
        p.blockSizeForAudio = 512;
        p.time = te::TimeRange (0_tp, te::TimePosition::fromSeconds (seconds));
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        p.checkNodesForAudio = false;
        if (! tracks.isEmpty())
            p.tracksToDo = te::toBitSet (tracks);

        te::Edit* e = &edit;

        renderAsync (p, [e, click, done] (bool ok, juce::String)
        {
            e->clickTrackEnabled = click;
            e->getTransport().ensureContextAllocated();
            done (ok);
        });
    }

    //==============================================================================
    /** Attend que `ready()` soit vrai (au plus `seconds`), puis `then (ok)`. */
    inline void waitFor (std::function<bool()> ready, double seconds, std::function<void (bool)> then)
    {
        if (ready())
        {
            then (true);
            return;
        }

        if (seconds <= 0.0)
        {
            then (false);
            return;
        }

        juce::Timer::callAfterDelay (50, [ready, seconds, then] { waitFor (ready, seconds - 0.05, then); });
    }

    //==============================================================================
    // La souris, comme si on cliquait vraiment
    enum class MouseAction { down, drag, up, doubleClick };

    inline void sendMouse (juce::Component& c, MouseAction action, juce::Point<float> pos, juce::Point<float> downPos,
                           juce::ModifierKeys extraMods = {}, bool rightButton = false)
    {
        const auto button = rightButton ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier;
        const auto mods = juce::ModifierKeys (extraMods.getRawFlags() | (action == MouseAction::up ? 0 : button));
        const auto now = juce::Time::getCurrentTime();
        const bool dragged = pos.getDistanceFrom (downPos) > 2.0f;

        juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &c, &c, now, downPos, now, action == MouseAction::doubleClick ? 2 : 1, dragged);

        switch (action)
        {
            case MouseAction::down:         c.mouseDown (e); break;
            case MouseAction::drag:         c.mouseDrag (e); break;
            case MouseAction::up:           c.mouseUp (e); break;
            case MouseAction::doubleClick:  c.mouseDoubleClick (e); break;
        }
    }

    /** Cliquer, glisser de `from` à `to`, lâcher. */
    inline void dragMouse (juce::Component& c, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = {})
    {
        sendMouse (c, MouseAction::down, from, from, mods);

        for (int i = 1; i <= 5; ++i)
            sendMouse (c, MouseAction::drag, from + (to - from) * ((float) i / 5.0f), from, mods);

        sendMouse (c, MouseAction::up, to, from, mods);
    }

    inline void clickMouse (juce::Component& c, juce::Point<float> at, juce::ModifierKeys mods = {})
    {
        sendMouse (c, MouseAction::down, at, at, mods);
        sendMouse (c, MouseAction::up, at, at, mods);
    }
}
