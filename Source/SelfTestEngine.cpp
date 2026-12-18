// =============================================================================
//  Test automatique de la V6, étape 9 : le moteur
//  Charge du processeur et décrochages, tampon et latence de la carte son,
//  lissage des réglages (pas de clic), enregistrement de plusieurs pistes à la fois,
//  test de charge : 48 pistes avec trois effets DOC ART chacune, lecture et rendu mesurés.
// =============================================================================

#include "SelfTestKit.h"
#include "EngineMonitor.h"
#include "Export.h"
#include "Tracks.h"
#include "Mixer.h"
#include "Lanes.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"
#include <tracktion_graph/tracktion_graph.h>

using namespace SelfTestKit;

namespace
{
    struct EngineState
    {
        juce::Array<te::EditItemID> recordTracks;
        std::vector<te::EditItemID> loadTracks;
        std::unique_ptr<Export::Job> job;
        Export::Result result;
        bool done = false;
        double renderSeconds = 0.0;
    };
}

void SelfTestKit::addEngineTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<EngineState>();

    //==============================================================================
    // m1) Surveillance du moteur : tampon, latence, charge, décrochages, textes affichés
    steps.push_back ([sp, check, info] (std::function<void()> next)
    {
        auto& engine = sp->getEngine();
        const auto snap = EngineMonitor::snapshot (engine);

        check (snap.hasDevice && snap.bufferSamples > 0 && snap.sampleRate > 0.0,
               "Moteur : carte son vue par la surveillance ("_fr + snap.deviceName + ", tampon "
                 + juce::String (snap.bufferSamples) + ", " + EngineMonitor::comma (snap.sampleRate / 1000.0, 1) + " kHz)");
        check (std::abs (snap.roundTripMs - (snap.inputMs + snap.outputMs)) < 0.001
                 && std::abs (snap.bufferMs - EngineMonitor::samplesToMs (snap.bufferSamples, snap.sampleRate)) < 0.001,
               "Moteur : latence aller-retour = entrée + sortie ("_fr + EngineMonitor::comma (snap.roundTripMs, 1) + " ms)");
        check (std::abs (EngineMonitor::samplesToMs (256, 48000.0) - 5.333) < 0.001
                 && EngineMonitor::comma (5.333, 1) == "5,3",
               "Moteur : 256 échantillons à 48 kHz = 5,3 ms (virgule française)"_fr);
        check (snap.cpuPercent >= 0 && snap.xruns >= 0,
               "Moteur : charge et décrochages lisibles ("_fr + juce::String (snap.cpuPercent) + " %, "
                 + juce::String (snap.xruns) + " décrochages)");
        check (EngineMonitor::transportText (snap, 0).contains ("%")
                 && EngineMonitor::detailText (snap).contains ("tampon")
                 && EngineMonitor::detailText (snap).contains ("Latence"),
               "Moteur : textes de la barre de transport et de la fenêtre Carte son"_fr);
        info ("Moteur : "_fr + EngineMonitor::detailText (snap).replaceCharacter ('\n', ' '));

        // Lissage des réglages : un saut de 0 à 1 glisse en ~20 ms, sans dépasser la cible
        Fx::ParamSmoother smoother;
        smoother.reset (0.0f);
        const float after20ms = smoother.next (1.0f, 882, 44100.0);        // 20 ms
        float value = after20ms;
        bool monotonic = after20ms > 0.55f && after20ms < 0.72f;

        for (int i = 0; i < 20; ++i)
        {
            const float v = smoother.next (1.0f, 512, 44100.0);
            monotonic = monotonic && v >= value && v <= 1.0f;
            value = v;
        }

        check (monotonic && value > 0.99f,
               "Moteur : un réglage qui saute glisse sans clic ("_fr + juce::String (after20ms, 2)
                 + " après 20 ms, " + juce::String (value, 3) + " après ~250 ms)");
        next();
    });

    //==============================================================================
    // m2) Enregistrement de plusieurs pistes à la fois : 4 entrées simultanées, 4 fréquences
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& engine = sp->getEngine();
        auto& dm = engine.getDeviceManager();
        dm.setCpuLimitBeforeMuting (1000.0);
        auto& hosted = dm.getHostedAudioDeviceInterface();

        te::HostedAudioDeviceInterface::Parameters hp;
        hp.sampleRate = 44100.0;
        hp.blockSize = 512;
        hp.inputChannels = 8;
        hp.outputChannels = 2;
        hosted.initialise (hp);
        hosted.prepareToPlay (44100.0, 512);
        dm.applyWaveDeviceLayout (dm.getCurrentWaveDeviceLayout());
        dm.dispatchPendingUpdates();

        for (auto* wip : dm.getWaveInputDevices())
            wip->setMonitorMode (te::InputDevice::MonitorMode::automatic);

        EditHelpers::prepareWaveInputs (engine);
        sp->reopenSessionForTest();       // la session voit les 8 entrées
        auto& edit = *sp->getEdit();
        edit.getTransport().ensureContextAllocated();
        edit.dispatchPendingUpdatesSynchronously();

        auto monoInputs = EditHelpers::getWaveInputsFor (edit, false);
        check (monoInputs.size() >= 6,
               "Multipiste : carte simulée à 8 entrées ("_fr + juce::String (monoInputs.size()) + " entrées mono)");

        if (monoInputs.size() < 6)
        {
            next();
            return;
        }

        // Quatre pistes, branchées sur les entrées 3, 4, 5 et 6 (les canaux 1 et 2 sont les sorties)
        const double freqs[4] = { 220.0, 330.0, 440.0, 550.0 };
        juce::Array<te::AudioTrack*> tracks;

        for (int i = 0; i < 4; ++i)
        {
            Tracks::NewTracks o;
            o.type = Tracks::NewType::audioMono;
            o.name = "Multi " + juce::String (i + 1);
            o.inputName = "-";
            o.outputToMaster = true;
            auto created = Tracks::addTracks (edit, o, nullptr);
            auto* t = created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created[0]);

            if (t != nullptr)
            {
                EditHelpers::setTrackInput (*t, monoInputs[2 + i]);
                EditHelpers::setArmed (*t, true);
                tracks.add (t);
                st->recordTracks.add (t->itemID);
            }
        }

        edit.dispatchPendingUpdatesSynchronously();
        int armed = 0;

        for (auto* t : tracks)
            if (EditHelpers::isArmed (*t))
                ++armed;

        check (tracks.size() == 4 && armed == 4,
               "Multipiste : 4 pistes armées en même temps sur 4 entrées différentes"_fr);

        [[maybe_unused]] const auto previousCountIn = edit.getCountInMode();
        edit.setCountInMode (te::Edit::CountIn::none);
        [[maybe_unused]] const bool clickWas = edit.clickTrackEnabled.get();
        edit.clickTrackEnabled = false;

        // État propre, quoi qu'aient laissé les groupes de tests précédents
        for (auto t : te::getAudioTracks (edit))
        {
            t->setMute (false);
            t->setSolo (false);

            if (! st->recordTracks.contains (t->itemID))
                EditHelpers::setArmed (*t, false);
        }

        auto& tc = edit.getTransport();
        tc.looping = false;
        tc.setPosition (0_tp);
        edit.dispatchPendingUpdatesSynchronously();
        edit.getTransport().ensureContextAllocated();
        tc.record (false, false);
        check (tc.isRecording(), "Multipiste : enregistrement lancé"_fr);
        juce::Timer::callAfterDelay (1000, next);    // le moteur prépare l'enregistrement multipiste
    });

    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& engine = sp->getEngine();
        auto& edit = *sp->getEdit();
        auto& hosted = engine.getDeviceManager().getHostedAudioDeviceInterface();
        const double freqs[4] = { 220.0, 330.0, 440.0, 550.0 };
        juce::Array<te::AudioTrack*> tracks;

        for (auto id : st->recordTracks)
            if (auto* t = te::findAudioTrackForID (edit, id))
                tracks.add (t);

        auto snap = Lanes::takeSnapshot (edit);
        auto& tc = edit.getTransport();

        // On envoie le son par morceaux, en laissant le fil principal respirer entre chaque :
        // dans une grosse session, le moteur reconstruit son graphe d'enregistrement en arrière-plan
        auto phases = std::make_shared<std::array<double, 4>>();
        auto blocksDone = std::make_shared<int> (0);
        const int numBlocks = (int) std::ceil (3.0 * 44100.0 / 512.0);    // 3 s : on vérifie le milieu, le graphe a le temps de démarrer
        auto pump = std::make_shared<std::function<void()>>();

        *pump = [sp, phases, blocksDone, numBlocks, freqs, pump, next]
        {
            auto& hosted2 = sp->getEngine().getDeviceManager().getHostedAudioDeviceInterface();
            juce::AudioBuffer<float> block (8, 512);
            juce::MidiBuffer midi;
            const int chunk = juce::jmin (22, numBlocks - *blocksDone);    // ~0,25 s par morceau

            for (int b = 0; b < chunk; ++b)
            {
                block.clear();

                for (int i = 0; i < 512; ++i)
                    for (int c = 0; c < 4; ++c)
                    {
                        block.setSample (2 + c, i, 0.2f * (float) std::sin ((*phases)[(size_t) c]));
                        (*phases)[(size_t) c] += juce::MathConstants<double>::twoPi * freqs[c] / 44100.0;
                    }

                hosted2.processBlock (block, midi);
                midi.clear();
                ++*blocksDone;
            }

            if (*blocksDone < numBlocks)
                juce::Timer::callAfterDelay (60, *pump);
            else
                next();
        };

        (*pump)();    // la vérification se fait dans l'étape suivante, une fois tout le son envoyé
    });

    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& engine = sp->getEngine();
        auto& edit = *sp->getEdit();
        const double freqs[4] = { 220.0, 330.0, 440.0, 550.0 };
        juce::Array<te::AudioTrack*> tracks;

        for (auto id : st->recordTracks)
            if (auto* t = te::findAudioTrackForID (edit, id))
                tracks.add (t);

        auto snap = Lanes::takeSnapshot (edit);
        auto& tc = edit.getTransport();
        tc.stop (false, false);
        Lanes::adoptRecording (edit, snap);

        for (int i = 0; i < tracks.size(); ++i)
        {
            auto* t = tracks[i];
            EditHelpers::setArmed (*t, false);
            te::WaveAudioClip* clip = nullptr;

            for (auto c : t->getClips())
                if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                    clip = wc;

            bool ok = clip != nullptr;
            double heard = 0.0;
            float peak = 0.0f;

            if (ok)
            {
                auto f = clip->getSourceFileReference().getFile();
                heard = frequencyBetween (engine, f, 1.0, 2.8);
                peak = peakBetween (engine, f, 1.0, 2.8);
                ok = std::abs (heard - freqs[i]) < freqs[i] * 0.03 && peak > 0.14f && peak < 0.26f;
            }

            check (ok, "Multipiste : la piste "_fr + juce::String (i + 1) + " a enregistré son entrée ("
                         + juce::String (heard, 0) + " Hz, crête " + juce::String (peak, 2)
                         + ", attendu " + juce::String (freqs[i], 0) + " Hz à 0,20)");
        }

        edit.setCountInMode (te::Edit::CountIn::oneBar);
        edit.clickTrackEnabled = false;
        info ("Multipiste : 4 entrées enregistrées en même temps pendant 3 s"_fr);
        next();
    });

    //==============================================================================
    // m3) Test de charge : 48 pistes, trois effets DOC ART chacune, lecture mesurée
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto tone = folder.getChildFile ("Charge 440.wav");
        writeTone (tone, 440.0, 3.0, 0.05f);
        auto prepared = EditHelpers::prepareAudioFileForProject (sp->getEngine(), tone, folder);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Charge";
        o.count = 48;
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);

        int plugins = 0;
        const char* fxTypes[3] = { FxEqPlugin::xmlTypeName, FxCompPlugin::xmlTypeName, FxGatePlugin::xmlTypeName };

        for (auto* base : created)
        {
            auto* t = dynamic_cast<te::AudioTrack*> (base);

            if (t == nullptr)
                continue;

            st->loadTracks.push_back (t->itemID);
            EditHelpers::insertAudioFile (*t, prepared, 0_tp);
            t->getVolumePlugin()->setVolumeDb (-18.0f);

            for (int s = 0; s < 3; ++s)
                if (auto p = edit.getPluginCache().createNewPlugin (fxTypes[s], {}))
                {
                    Mixer::insertAt (t->pluginList, p, s);
                    ++plugins;
                }
        }

        check (st->loadTracks.size() == 48 && plugins == 144,
               "Charge : 48 pistes avec trois effets DOC ART chacune ("_fr + juce::String (plugins) + " effets)");

        // Seules les pistes de charge jouent pendant la mesure
        for (auto t : te::getAudioTracks (edit))
            t->setMute (std::find (st->loadTracks.begin(), st->loadTracks.end(), t->itemID) == st->loadTracks.end());

        edit.clickTrackEnabled = false;
        edit.dispatchPendingUpdatesSynchronously();
        edit.getTransport().ensureContextAllocated();

        auto& tc = edit.getTransport();
        tc.looping = false;
        tc.setPosition (0_tp);
        tc.play (false);
        juce::Timer::callAfterDelay (400, next);    // le moteur prépare la lecture (graphe de 48 pistes)
    });

    steps.push_back ([sp, check, info] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& hosted = sp->getEngine().getDeviceManager().getHostedAudioDeviceInterface();
        juce::MidiBuffer midi;
        const double start = juce::Time::getMillisecondCounterHiRes();

        for (int b = 0; b < (int) std::ceil (2.0 * 44100.0 / 512.0); ++b)
        {
            juce::AudioBuffer<float> block (8, 512);
            block.clear();
            hosted.processBlock (block, midi);
            midi.clear();
        }

        const double elapsed = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        double played = -1.0;

        if (auto* epc = edit.getTransport().getCurrentPlaybackContext())
            if (auto* ph = epc->getNodePlayHead())
                played = (double) ph->getPosition() / epc->getSampleRate();

        edit.getTransport().stop (false, false);
        const auto snap = EngineMonitor::snapshot (sp->getEngine());

        check (played > 1.5,
               "Charge : lecture de 48 pistes + 144 effets, la tête avance ("_fr + juce::String (played, 2) + " s)");
        check (elapsed < 20.0,
               "Charge : 2 s de lecture calculées en "_fr + juce::String (elapsed, 2) + " s (processeur "
                 + juce::String (snap.cpuPercent) + " %, décrochages " + juce::String (snap.xruns) + ")");
        info ("Charge : lecture 48 pistes, "_fr + juce::String (elapsed, 2) + " s de calcul pour 2 s de son");
        next();
    });

    //==============================================================================
    // m4) Test de charge, rendu : le mix des 48 pistes exporté, temps mesuré
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        Export::Options o;
        o.mix = true;
        o.stems = false;
        o.range = Export::Range::wholeSong;
        o.tailSeconds = 0.5;
        o.writeReport = false;
        o.folder = outDir.getChildFile ("charge");
        o.folder.deleteRecursively();
        o.baseName = "Charge";
        o.prepareCopy = [st] (te::Edit& copy)
        {
            for (auto t : te::getAudioTracks (copy))
                if (std::find (st->loadTracks.begin(), st->loadTracks.end(), t->itemID) == st->loadTracks.end())
                    t->setMute (true);

            for (auto p : Mixer::getInserts (copy.getMasterPluginList()))
                p->setEnabled (false);
        };

        st->done = false;
        const double start = juce::Time::getMillisecondCounterHiRes();
        st->job = std::make_unique<Export::Job> (*sp->getEdit(), sp->getSessionFile(), o);
        st->job->start ([st, start] (const Export::Result& r)
        {
            st->result = r;
            st->renderSeconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
            st->done = true;
        });

        waitFor ([st] { return st->done; }, 120.0, [sp, st, check, info, next] (bool)
        {
            st->job.reset();
            const bool ok = st->result.ok && ! st->result.files.isEmpty();
            float peak = 0.0f;

            if (ok)
                peak = peakBetween (sp->getEngine(), st->result.files[0], 0.2, 2.8);

            check (ok, "Charge : rendu du mix des 48 pistes terminé"_fr
                         + (ok ? juce::String() : " (" + st->result.error + ")"));
            check (peak > 0.03f && peak < 0.98f,
                   "Charge : le mix rendu sonne, sans saturer (crête "_fr + juce::String (peak, 3) + ")");
            check (st->renderSeconds < 60.0,
                   "Charge : 3 s de mix (48 pistes, 144 effets) rendues en "_fr
                     + juce::String (st->renderSeconds, 2) + " s");
            info ("Charge : rendu en "_fr + juce::String (st->renderSeconds, 2) + " s pour 3 s de son ("
                    + juce::String (3.0 / juce::jmax (0.01, st->renderSeconds), 1) + " fois le temps réel)");
            next();
        });
    });

    //==============================================================================
    // m5) Capture : la barre de transport avec l'indicateur processeur / décrochages
    steps.push_back ([sp, check, outDir] (std::function<void()> next)
    {
        for (auto t : te::getAudioTracks (*sp->getEdit()))
            t->setMute (false);

        sp->resized();
        juce::Timer::callAfterDelay (600, [sp, check, outDir, next]
        {
            if (sp == nullptr)
                return;

            check (saveSnapshot (*sp, outDir.getChildFile ("capture-moteur.png")),
                   "Capture du moteur (capture-moteur.png, indicateur processeur dans la barre du haut)"_fr);
            next();
        });
    });
}
