// =============================================================================
//  Test automatique de la V4, étape 3 : le bruit, « DOC ART Nettoyage »
//  Un souffle de fond (-50 dB) tout du long, et une note de 2 à 3 s. Réduction
//  20 dB : le souffle baisse d'au moins 12 dB, la note ne bouge pas, et elle
//  tombe au même moment (retard compensé). Réduction 0, porte éteinte : le son
//  passe tel quel. La porte seule : le souffle entre les phrases baisse de
//  30 dB. Réglages tout prêts, fenêtre, sauvegarde.
// =============================================================================

#include "SelfTestKit.h"

using namespace SelfTestKit;

namespace
{
    struct DenoiseTestState
    {
        te::EditItemID trackID;
        te::Plugin::Ptr plugin;
        juce::File noisy;
        int renders = 0;
    };

    DenoisePlugin* denoiseOf (const te::Plugin::Ptr& p)     { return dynamic_cast<DenoisePlugin*> (p.get()); }

    /** Un souffle (bruit blanc, RMS -50 dB) de 0 à 4 s, et une note à 440 Hz (crête 0,25) de 2 à 3 s. */
    bool writeNoisy (const juce::File& f)
    {
        constexpr double sr = 44100.0;
        const int total = (int) (4.0 * sr);
        juce::AudioBuffer<float> b (1, total);
        juce::Random random (42);
        const float noiseAmp = 0.00316f * std::sqrt (3.0f);     // RMS -50 dB (bruit uniforme)

        for (int i = 0; i < total; ++i)
            b.setSample (0, i, (random.nextFloat() * 2.0f - 1.0f) * noiseAmp);

        const int s0 = (int) (2.0 * sr), n = (int) (1.0 * sr), fade = (int) (0.005 * sr);

        for (int i = 0; i < n; ++i)
        {
            const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
            b.addSample (0, s0 + i, 0.25f * env * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    float rmsOf (te::Engine& engine, const juce::File& f, double t1, double t2)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

        if (reader == nullptr)
            return 0.0f;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const int n = (int) ((t2 - t1) * reader->sampleRate);
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, s1, true, true);
        return b.getRMSLevel (0, 0, n);
    }

    double firstAbove (te::Engine& engine, const juce::File& f, double t1, double t2, float threshold)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

        if (reader == nullptr)
            return -1.0;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const int n = (int) ((t2 - t1) * reader->sampleRate);
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, s1, true, true);

        for (int i = 0; i < n; ++i)
            if (std::abs (b.getSample (0, i)) > threshold)
                return t1 + i / reader->sampleRate;

        return -1.0;
    }

    juce::String dbText (float ratio)    { return juce::String (juce::Decibels::gainToDecibels (ratio), 1) + " dB"; }
}

void SelfTestKit::addDenoiseTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<DenoiseTestState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };

    auto render = [sp, st, track, outDir] (std::function<void (juce::File)> then)
    {
        auto f = outDir.getChildFile ("rendu-nettoyage-" + juce::String (++st->renders) + ".wav");
        renderTracks (*sp->getEdit(), { track() }, 4.0, f, [sp, f, then] (bool) { if (sp != nullptr) then (f); });
    };

    //==============================================================================
    // n1) L'effet dans la console ; réduction 20 dB : le souffle baisse, la note reste, au même moment
    steps.push_back ([sp, st, check, track, render] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        st->noisy = sp->getSessionFile().getParentDirectory().getChildFile ("Nettoyage souffle.wav");
        writeNoisy (st->noisy);

        bool listed = false;

        for (auto& fx : EditHelpers::getBuiltInEffects())
            listed = listed || fx.xmlType == DenoisePlugin::xmlTypeName;

        check (listed, "V4, étape 3 : « DOC ART Nettoyage » est dans les effets intégrés de la console"_fr);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Nettoyage test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st->trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        auto t = track();

        if (auto c = EditHelpers::insertAudioFile (*t, st->noisy, 0_tp))
            Lanes::placeNewClip (*t, *c);

        edit.getUndoManager().beginNewTransaction ("Ajouter un effet");
        st->plugin = edit.getPluginCache().createNewPlugin (DenoisePlugin::xmlTypeName, {});
        Mixer::insertAt (t->pluginList, st->plugin, 0);
        auto* d = denoiseOf (st->plugin);
        check (d != nullptr && Mixer::getInserts (t->pluginList).contains (st->plugin.get()), "« DOC ART Nettoyage » ajouté dans la case 1 de la piste"_fr);

        if (d == nullptr)
        {
            next();
            return;
        }

        check (std::abs (d->getLatencySeconds() * 1000.0 - 46.4) < 1.0, "Retard annoncé au studio : "_fr + juce::String (d->getLatencySeconds() * 1000.0, 1) + " ms");

        d->reduction->setParameter (20.0f, juce::sendNotificationSync);
        d->sensitivity->setParameter (6.0f, juce::sendNotificationSync);
        d->gateRange->setParameter (0.0f, juce::sendNotificationSync);

        render ([sp, st, check, next] (juce::File f)
        {
            auto& e = sp->getEngine();
            const float noiseIn = rmsOf (e, st->noisy, 1.5, 1.9), noiseOut = rmsOf (e, f, 1.5, 1.9);
            const float toneIn = rmsOf (e, st->noisy, 2.3, 2.7), toneOut = rmsOf (e, f, 2.3, 2.7);
            const double onsetIn = firstAbove (e, st->noisy, 1.9, 2.2, 0.05f), onsetOut = firstAbove (e, f, 1.9, 2.2, 0.05f);

            check (noiseOut < noiseIn * 0.25f, "Réduction 20 dB : le souffle baisse de "_fr + dbText (noiseOut / juce::jmax (1.0e-9f, noiseIn)) + " (au moins 12 dB attendus)");
            check (std::abs (juce::Decibels::gainToDecibels (toneOut / juce::jmax (1.0e-9f, toneIn))) < 1.0f,
                   "La note ne bouge pas ("_fr + dbText (toneOut / juce::jmax (1.0e-9f, toneIn)) + ")");
            check (std::abs (onsetOut - onsetIn) < 0.005, "Le retard de l'effet est compensé : la note tombe au même moment (écart "_fr
                                                          + juce::String (juce::roundToInt ((onsetOut - onsetIn) * 1000.0)) + " ms)");
            next();
        });
    });

    // n2) Réduction 0, porte éteinte : le son passe tel quel ; la porte seule : le souffle entre les phrases baisse de 30 dB
    steps.push_back ([sp, st, check, render] (std::function<void()> next)
    {
        auto* d = denoiseOf (st->plugin);
        d->reduction->setParameter (0.0f, juce::sendNotificationSync);

        render ([sp, st, check, render, next] (juce::File f)
        {
            auto& e = sp->getEngine();
            const float noiseIn = rmsOf (e, st->noisy, 1.0, 1.9), noiseOut = rmsOf (e, f, 1.0, 1.9);
            const float toneIn = rmsOf (e, st->noisy, 2.3, 2.7), toneOut = rmsOf (e, f, 2.3, 2.7);
            check (std::abs (noiseOut / noiseIn - 1.0f) < 0.03f && std::abs (toneOut / toneIn - 1.0f) < 0.03f,
                   "Réduction 0, porte éteinte : le son passe tel quel (souffle "_fr + dbText (noiseOut / noiseIn) + ", note " + dbText (toneOut / toneIn) + ")");

            auto* d2 = denoiseOf (st->plugin);

            for (auto& pr : DenoisePlugin::getPresets())
                if (pr.name.startsWith ("Porte seule"))
                    d2->applyPreset (pr);

            check (d2->gateRange->getCurrentValue() == 30.0f && d2->reduction->getCurrentValue() == 0.0f,
                   "Réglage tout prêt « Porte seule (silence entre les phrases) »"_fr);

            render ([sp, st, check, next] (juce::File f2)
            {
                auto& e2 = sp->getEngine();
                const float before = rmsOf (e2, st->noisy, 1.0, 1.9), after = rmsOf (e2, f2, 1.0, 1.9);
                const float toneBefore = rmsOf (e2, st->noisy, 2.3, 2.7), toneAfter = rmsOf (e2, f2, 2.3, 2.7);
                const float drop = juce::Decibels::gainToDecibels (after / juce::jmax (1.0e-9f, before));
                check (drop < -26.0f && drop > -34.0f, "La porte : entre les phrases, le souffle baisse de "_fr + juce::String (drop, 1) + " dB (30 attendus)");
                check (std::abs (juce::Decibels::gainToDecibels (toneAfter / toneBefore)) < 0.5f, "La porte laisse passer la note"_fr);
                next();
            });
        });
    });

    // n3) La fenêtre, la sauvegarde, puis on retire la piste de test
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto d = denoiseOf (st->plugin);
        d->reduction->setParameter (17.5f, juce::sendNotificationSync);
        d->showWindowExplicitly();

        juce::Timer::callAfterDelay (500, [sp, st, check, outDir, next]
        {
            if (sp == nullptr)
                return;

            auto d2 = denoiseOf (st->plugin);
            juce::Component* window = nullptr;

            for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
                if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                    if (w->getName() == d2->getName() && w->isShowing())
                        window = w;

            check (window != nullptr, "La fenêtre de « DOC ART Nettoyage » s'ouvre"_fr);

            if (window != nullptr)
                check (saveSnapshot (*window, outDir.getChildFile ("capture-nettoyage.png")), "Capture de la fenêtre du nettoyage (capture-nettoyage.png)"_fr);

            d2->hideWindowForShutdown();
            sp->getCommandManager().invokeDirectly (CommandIDs::saveSession, false);
            const auto text = sp->getSessionFile().loadFileAsString();
            check (text.contains (DenoisePlugin::xmlTypeName) && text.contains ("dnReduction=\"17.5"),
                   "Sauvegarde : l'effet et ses réglages sont dans la session"_fr);

            auto& edit = *sp->getEdit();
            edit.getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (edit, { te::findAudioTrackForID (edit, st->trackID) });
            next();
        });
    });
}
