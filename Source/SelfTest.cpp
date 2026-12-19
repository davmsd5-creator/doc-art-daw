// =============================================================================
//  Test automatique de DOC ART STUDIO (V1, étapes 1 à 3)
//  Lancé avec :  "DOC ART STUDIO" --selftest <dossier>
//  Il vérifie la session voix sans carte son et écrit report.txt + des captures.
// =============================================================================

#include "MainComponent.h"
#include "Commands.h"
#include "AddTrackDialog.h"
#include "SelfTestKit.h"
#include "ProjectSafety.h"
#include <tracktion_graph/tracktion_graph.h>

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
        juce::File progressFile;   // écrit au fur et à mesure : si le studio s'arrête, on sait où

        void check (bool condition, const juce::String& what)
        {
            add ((condition ? "[OK]    " : "[ECHEC] ") + what);
            ok = ok && condition;
        }

        void info (const juce::String& what)    { add ("        " + what); }

        void add (const juce::String& line)
        {
            lines.add (line);

            if (progressFile != juce::File())
                progressFile.appendText (line + "\n", false, false, "\n");
        }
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

    /** Fait tourner la carte son simulée pendant `seconds` secondes (en silence). */
    void pumpSilence (te::Engine& engine, double seconds)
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

    /** Position de la tête de lecture du moteur audio (en secondes), lue directement dans le moteur. */
    double playheadSeconds (te::Edit& edit)
    {
        if (auto* epc = edit.getTransport().getCurrentPlaybackContext())
            if (auto* ph = epc->getNodePlayHead())
                return (double) ph->getPosition() / epc->getSampleRate();

        return -1.0;
    }

    //==============================================================================
    // Les prises en couloirs
    /** Le premier morceau de la prise numéro `take` sur la piste. */
    te::Clip* findTake (te::AudioTrack& t, int take)
    {
        for (int lane = 0; lane < Lanes::getNumLanes (t); ++lane)
            for (auto c : Lanes::getClipsOnLane (t, lane))
                if (Lanes::getTakeNumber (*c) == take)
                    return c;

        return nullptr;
    }

    int laneOfTake (te::AudioTrack& t, int take)
    {
        auto c = findTake (t, take);
        return c != nullptr ? Lanes::getLane (*c) : -1;
    }

    /** La prise qu'on entend à cet instant (-1 : rien, 0 : un son qui n'est pas une prise). */
    int takeHeardAt (te::AudioTrack& t, double seconds)
    {
        for (auto c : t.getClips())
            if (! c->isMuted() && ! Lanes::isCrossfadeClip (*c)
                 && seconds >= c->getPosition().getStart().inSeconds() && seconds < c->getPosition().getEnd().inSeconds())
                return Lanes::getTakeNumber (*c);

        return -1;
    }

    /** Les morceaux gardés d'une prise : « 0.00-1.00 1.80-2.61 ». */
    juce::String keptPieces (te::AudioTrack& t, int take)
    {
        const int lane = laneOfTake (t, take);

        if (lane < 0)
            return "-";

        juce::StringArray parts;

        for (auto c : Lanes::getClipsOnLane (t, lane))
            if (Lanes::isActive (*c))
                parts.add (juce::String (c->getPosition().getStart().inSeconds(), 2) + "-" + juce::String (c->getPosition().getEnd().inSeconds(), 2));

        return parts.isEmpty() ? juce::String ("-") : parts.joinIntoString (" ");
    }

    juce::StringArray laneNames (te::AudioTrack& t)
    {
        juce::StringArray names;

        for (int lane = 0; lane < Lanes::getNumLanes (t); ++lane)
            names.add (Lanes::getLaneName (t, lane));

        return names;
    }

    /** Le moteur audio joue exactement les morceaux gardés (aucune prise écoutée seule). */
    bool engineMatchesComp (te::AudioTrack& t)
    {
        for (auto c : t.getClips())
            if (! Lanes::isCrossfadeClip (*c) && c->isMuted() == Lanes::isActive (*c))
                return false;

        return true;
    }


    /** Journal du transport (test avec la vraie carte son) : note chaque changement d'état de la lecture,
        dans l'appli, dans le moteur audio et pour la carte son, pour comprendre une panne sur une autre machine. */
    struct TransportTracer  : public te::TransportControl::Listener,
                              private juce::ChangeListener,
                              private juce::Timer
    {
        /** Compte les démarrages et arrêts de la carte son. */
        struct DeviceWatcher  : public juce::AudioIODeviceCallback
        {
            void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                                   const juce::AudioIODeviceCallbackContext&) override
            {
                for (int i = 0; i < numOut; ++i)
                    if (out[i] != nullptr)
                        juce::FloatVectorOperations::clear (out[i], n);
            }

            void audioDeviceAboutToStart (juce::AudioIODevice*) override   { ++starts; }
            void audioDeviceStopped() override                              { ++stops; }

            std::atomic<int> starts { 0 }, stops { 0 };
        };

        TransportTracer (te::Edit& e, std::function<juce::uint64()> numCallbacks)
            : edit (e), getNumCallbacks (std::move (numCallbacks))
        {
            edit.getTransport().addListener (this);
            edit.engine.getDeviceManager().addChangeListener (this);
            edit.engine.getDeviceManager().deviceManager.addAudioCallback (&deviceWatcher);
            lastStarts = deviceWatcher.starts.load();
            lastStops = deviceWatcher.stops.load();
            start = juce::Time::getMillisecondCounterHiRes();
            lastCalls = getNumCallbacks();
            lastCallTime = elapsed();
            startTimer (20);
        }

        ~TransportTracer() override
        {
            detach();
        }

        /** À appeler avant que la session du test ne soit fermée. */
        void detach()
        {
            stopTimer();

            if (attached)
            {
                edit.getTransport().removeListener (this);
                edit.engine.getDeviceManager().removeChangeListener (this);
                edit.engine.getDeviceManager().deviceManager.removeAudioCallback (&deviceWatcher);
            }

            attached = false;
        }

        void changeListenerCallback (juce::ChangeBroadcaster*) override   { note ("appareils du moteur changes"); }

        double elapsed() const   { return juce::Time::getMillisecondCounterHiRes() - start; }

        void note (const juce::String& what)
        {
            if (lines.size() < 1500)
                lines.add (juce::String (juce::roundToInt (elapsed())).paddedLeft (' ', 6) + " ms  " + what);
        }

        void playbackContextChanged() override   { note ("contexte de lecture refait"); }
        void startVideo() override               { note ("lecture demarre"); }
        void stopVideo() override                { note ("lecture s'arrete"); }

        void timerCallback() override
        {
            auto& tc = edit.getTransport();
            const auto now = elapsed();

            // La carte son a-t-elle été arrêtée ou redémarrée ?
            if (const int st = deviceWatcher.stops.load(); st != lastStops)
            {
                note ("carte son arretee (" + juce::String (st - lastStops) + " fois)");
                lastStops = st;
            }

            if (const int st = deviceWatcher.starts.load(); st != lastStarts)
            {
                note ("carte son (re)demarree (" + juce::String (st - lastStarts) + " fois)");
                lastStarts = st;
            }

            // La carte son appelle-t-elle toujours le moteur ?
            const auto calls = getNumCallbacks();

            if (calls != lastCalls)
            {
                if (stalled)
                    note ("carte son : repart apres " + juce::String (juce::roundToInt (now - lastCallTime)) + " ms sans appel");

                stalled = false;
                lastCalls = calls;
                lastCallTime = now;
            }
            else if (! stalled && now - lastCallTime > 120.0)
            {
                stalled = true;
                note ("carte son : plus aucun appel depuis 120 ms");
            }

            // Etat (sans les positions, qui changent tout le temps)
            juce::String key;
            key << "transport " << (tc.isPlaying() ? "LECTURE" : "stop") << (tc.isRecording() ? " ENREG" : "")
                << (tc.looping.get() ? " boucle " + juce::String (tc.getLoopRange().getStart().inSeconds(), 2)
                                       + "-" + juce::String (tc.getLoopRange().getEnd().inSeconds(), 2) : juce::String());

            double playheadPos = -1.0;

            if (auto* epc = tc.getCurrentPlaybackContext())
            {
                if (epc != lastContext)
                {
                    key << " [nouveau contexte]";
                    lastContext = epc;
                }

                if (auto* ph = epc->getNodePlayHead())
                {
                    const double sr = epc->getSampleRate();
                    const auto r = ph->getLoopRange();

                    if (ph != lastPlayHead)
                    {
                        key << " [nouvelle tete]";
                        lastPlayHead = ph;
                    }

                    key << (epc->isPlaybackGraphAllocated() ? "" : " [graphe absent]");
                    key << " | moteur " << (ph->isPlaying() ? "LECTURE" : "stop") << (ph->isLooping() ? " boucle" : "")
                        << (ph->isRollingIntoLoop() ? " avant-boucle" : "")
                        << " zone " << juce::String ((double) r.getStart() / sr, 3) << "-" << juce::String ((double) r.getEnd() / sr, 3);

                    if (sr > 0)
                        playheadPos = (double) ph->getPosition() / sr;
                }
                else
                {
                    key << " | moteur : pas de tete de lecture";
                }
            }
            else
            {
                key << " | pas de contexte de lecture";
            }

            const auto pos = " | pos " + juce::String (tc.getPosition().inSeconds(), 3)
                             + " / tete " + juce::String (playheadPos, 3);

            if (key != lastKey)
            {
                lastKey = key;
                note (key + pos);
            }
            else if (tc.isPlaying() && ++ticks % 10 == 0)
            {
                note ("  " + pos);
            }
        }

        te::Edit& edit;
        DeviceWatcher deviceWatcher;
        int lastStarts = 0, lastStops = 0;
        bool attached = true;
        std::function<juce::uint64()> getNumCallbacks;
        double start = 0.0, lastCallTime = 0.0;
        juce::uint64 lastCalls = 0;
        bool stalled = false;
        int ticks = 0;
        void* lastContext = nullptr;
        void* lastPlayHead = nullptr;
        juce::String lastKey;
        juce::StringArray lines;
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
    outDir.createDirectory();
    report->progressFile = outDir.getChildFile ("report-en-cours.txt");
    report->progressFile.replaceWithText ({});

    // Le témoin « session ouverte » du test ne touche pas à celui du vrai studio
    ProjectSafety::setMarkerFolderForTests (outDir.getChildFile ("Témoin"_fr));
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
    settings.vocalTemplate = true;      // le modèle « Production vocale », demandé (un projet neuf est vide par défaut)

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
    auto takeFiles = std::make_shared<std::map<int, juce::File>>();   // les fichiers des prises 1 à 5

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

        // La carte simulée du moteur force toutes ses entrées en mono : on remet nos entrées,
        // comme sur une vraie carte son (Entrée 1, Entrée 2 et la paire stéréo Entrée 1 + 2)
        dm.applyWaveDeviceLayout (dm.getCurrentWaveDeviceLayout());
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
                                   && wip->getMergeMode() == te::WaveInputDevice::getMergeModes()[0];
            modes.add (wip->getName() + " : écoute "_fr + juce::String ((int) wip->getMonitorMode()) + ", " + wip->getMergeMode());
        }

        report->check (monitorOffByDefault, "Entrées : écoute éteinte par défaut, nouvelles prises par-dessus les anciennes (rien n'est effacé)"_fr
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
            auto snap7 = Lanes::takeSnapshot (*edit);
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
            Lanes::adoptRecording (*edit, snap7);

            auto take1 = findTake (*leadTrack, 1);
            report->check (take1 != nullptr && Lanes::getNumLanes (*leadTrack) == 2 && leadTrack->getClips().size() == 2,
                           "Prise 1 : dans son propre couloir, la voix de test d'avant est gardée (couloirs : "_fr
                             + laneNames (*leadTrack).joinIntoString (", ") + ")");
            report->check (take1 != nullptr && Lanes::isActive (*take1) && takeHeardAt (*leadTrack, 1.0) == 1,
                           "Prise 1 : c'est la nouvelle prise qu'on entend"_fr);

            if (auto wc = dynamic_cast<te::WaveAudioClip*> (take1))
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

            // 8. Rechanter au même endroit (avec un décompte d'un temps) : un nouveau couloir, l'ancienne prise est gardée
            {
                edit->setCountInMode (te::Edit::CountIn::oneBeat);
                tc.setPosition (0_tp);
                pump (2048, [] (juce::int64) { return 0.0; });   // le temps que la tête de lecture se place

                auto snap = Lanes::takeSnapshot (*edit);
                tc.record (false, false);

                // Décompte (1 temps + le demi-temps d'élan du moteur) en silence, puis on chante 2 secondes à 220 Hz
                const auto preRoll = (juce::int64) std::llround (1.5 * 60.0 / EditHelpers::getBpm (*edit) * 44100.0);
                const auto sung = (juce::int64) numBlocks * 512;
                pump (preRoll + sung, [preRoll] (juce::int64 i) { return i < preRoll ? 0.0 : 220.0; });
                tc.stop (false, false);
                edit->setCountInMode (te::Edit::CountIn::none);
                Lanes::adoptRecording (*edit, snap);

                auto t1 = findTake (*leadTrack, 1);
                auto t2 = findTake (*leadTrack, 2);
                report->check (t1 != nullptr && t2 != nullptr && Lanes::getNumLanes (*leadTrack) == 3 && laneOfTake (*leadTrack, 2) == 2
                                 && takeHeardAt (*leadTrack, 1.0) == 2 && ! Lanes::isActive (*t1),
                               "Rechanter au même endroit : la prise 2 arrive dans un nouveau couloir et elle est jouée, la prise 1 est gardée"_fr);
            }

            // 9. Enregistrement en boucle (1 mesure) : 3 passages = 3 prises, chacune dans son couloir
            {
                auto& ts = edit->tempoSequence;
                const auto loopEnd = ts.toTime (te::BeatPosition::fromBeats ((double) EditHelpers::getTimeSigNumerator (*edit)));
                tc.setLoopRange ({ 0_tp, loopEnd });
                tc.looping = true;

                tc.setPosition (0_tp);
                pump (2048, [] (juce::int64) { return 0.0; });

                auto snap = Lanes::takeSnapshot (*edit);
                tc.record (false, false);
                const auto loopSamples = (juce::int64) std::llround (loopEnd.inSeconds() * 44100.0);
                pump (loopSamples * 3 - 600, [loopSamples] (juce::int64 i)
                {
                    const double freqs[] = { 440.0, 550.0, 660.0 };
                    return freqs[std::min ((juce::int64) 2, i / loopSamples)];
                });
                tc.stop (false, false);
                tc.looping = false;
                Lanes::adoptRecording (*edit, snap);

                bool allFiles = true;

                for (int k = 1; k <= 5; ++k)
                {
                    auto c = findTake (*leadTrack, k);
                    auto f = c != nullptr ? c->getSourceFileReference().getFile() : juce::File();
                    allFiles = allFiles && f.existsAsFile();
                    (*takeFiles)[k] = f;
                }

                report->check (Lanes::getNumLanes (*leadTrack) == 6 && allFiles
                                 && laneOfTake (*leadTrack, 3) == 3 && laneOfTake (*leadTrack, 4) == 4 && laneOfTake (*leadTrack, 5) == 5,
                               "Boucle : 3 passages = 3 prises, chacune dans son couloir ("_fr + laneNames (*leadTrack).joinIntoString (", ") + ")");
                report->check (takeHeardAt (*leadTrack, 0.5) == 5 && takeHeardAt (*leadTrack, 2.4) == 5,
                               "Boucle : le dernier passage complet est joué sur toute la boucle (prise 5)"_fr);
                report->check (std::abs (tc.getLoopRange().getEnd().inSeconds() - loopEnd.inSeconds()) < 0.001,
                               "Zone de boucle : 1 mesure ("_fr + juce::String (loopEnd.inSeconds(), 3) + " s)");
            }

            edit->setCountInMode (previousCountIn);
        }
    }

    if (arrangeView != nullptr)
        arrangeView->zoomToFitProject();

    // 10. Captures, boucle, couloirs de prises (garder, écouter seule, masquer, déplacer, copier, supprimer), rendus audio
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

            // Le rendu libère la lecture de la session : on la remet, comme dans le logiciel
            // (sinon la session n'a plus d'entrées de carte son)
            if (sp != nullptr && sp->edit != nullptr)
                sp->edit->getTransport().ensureContextAllocated();

            done (ok, error);
        });
    };

    auto leadOf = [sp] () -> te::AudioTrack* { return sp != nullptr && sp->edit != nullptr ? VocalSession::findTrack (*sp->edit, R::lead) : nullptr; };
    auto freqText = [] (double f) { return juce::String (juce::roundToInt (f)) + " Hz"; };
    auto near = [] (double f, double expected) { return std::abs (f - expected) < 15.0; };

    // Rendu du Lead seul, puis vérification de la fréquence entendue entre deux instants
    auto renderAndCheck = [renderSession, sp, report, outDir, freqText, near] (const juce::String& fileName, const juce::String& what,
                                                                             double t1, double t2, double expected, std::function<void()> next)
    {
        auto f = outDir.getChildFile (fileName);

        renderSession (f, false, [sp, report, f, what, t1, t2, expected, freqText, near, next] (bool ok, juce::String)
        {
            const double measured = frequencyBetween (sp->engine, f, t1, t2);
            report->check (ok && near (measured, expected), what + " (attendu "_fr + freqText (expected) + ", mesuré "_fr + freqText (measured) + ")");
            next();
        });
    };

    // La commande Annuler, comme au clavier
    auto undoCommand = [sp] { sp->commandManager.invokeDirectly (CommandIDs::undo, false); };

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
                report->check (sp->arrangeView->getViewState().getNumLanesShown (*lead) == 6, "Couloirs de prises ouverts sous le Lead (6 couloirs)"_fr);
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

    // a2) La boucle façon Cubase, dans le moteur audio (zone de 2 s à 4 s)
    {
        auto secs = [] (double s) { return te::TimePosition::fromSeconds (s); };
        auto near = [] (double a, double b) { return std::abs (a - b) < 0.06; };
        auto txt = [] (double s) { return juce::String (s, 2) + " s"; };
        auto settle = [] (std::function<void()> next) { juce::Timer::callAfterDelay (180, next); };

        // Journal du transport pendant ces tests (pour comprendre un échec sur une autre machine)
        auto loopTrace = std::make_shared<std::shared_ptr<TransportTracer>>();
        auto traceNote = [loopTrace, sp] (const juce::String& what)
        {
            if (*loopTrace != nullptr && sp != nullptr && sp->edit != nullptr)
            {
                auto& t = sp->edit->getTransport();
                auto* epc = t.getCurrentPlaybackContext();
                (*loopTrace)->note (what + " | transport " + juce::String (t.getPosition().inSeconds(), 3)
                                    + (t.isPlaying() ? " LECTURE" : " stop") + " / tete " + juce::String (playheadSeconds (*sp->edit), 3)
                                    + (epc != nullptr && epc->isPlaybackGraphAllocated() ? "" : " [graphe absent]")
                                    + (epc != nullptr && epc->getPendingPositionChange().has_value() ? " [position en attente]" : "")
                                    + " | charge " + juce::String (juce::roundToInt (sp->engine.getDeviceManager().getCpuUsage() * 100.0)) + " %");
            }
        };

        // Boucle allumée sans zone : la commande Lecture éteint la boucle et joue quand même
        steps->list.push_back ([sp, report, secs, settle, loopTrace] (std::function<void()> next)
        {
            *loopTrace = std::make_shared<TransportTracer> (*sp->edit, [] { return (juce::uint64) 0; });
            auto& tc = sp->edit->getTransport();
            tc.stop (false, false);
            tc.setLoopRange ({ secs (2.0), secs (2.0) });
            tc.looping = true;
            tc.setPosition (secs (0.5));
            pumpSilence (sp->engine, 0.05);
            sp->commandManager.invokeDirectly (CommandIDs::playStop, false);
            pumpSilence (sp->engine, 0.5);
            report->check (tc.isPlaying() && ! tc.looping.get() && std::abs (playheadSeconds (*sp->edit) - 1.0) < 0.06,
                           "Boucle sans zone : Lecture marche quand même (la boucle est éteinte)"_fr);
            tc.stop (false, false);
            settle (next);
        });

        // Clic dans la règle pendant que le moteur audio ne tourne pas (carte son en pause, appareils en
        // reconstruction...) : le clic n'est pas perdu, Lecture part bien de là
        steps->list.push_back ([sp, secs] (std::function<void()> next)
        {
            auto& tc = sp->edit->getTransport();
            tc.stop (false, false);
            tc.looping = false;
            tc.setPosition (secs (1.5));
            juce::Timer::callAfterDelay (450, next);   // sans faire tourner le moteur
        });

        steps->list.push_back ([sp, report, near, txt, settle] (std::function<void()> next)
        {
            auto& tc = sp->edit->getTransport();
            const double before = tc.getPosition().inSeconds();
            tc.play (false);
            pumpSilence (sp->engine, 0.5);
            const double p = playheadSeconds (*sp->edit);
            report->check (near (before, 1.5) && near (p, 2.0),
                           "Clic dans la règle quand le moteur ne tourne pas : il n'est pas perdu, Lecture part de là (attendu 1,50 puis 2,00 s, mesuré "_fr
                             + txt (before) + " puis " + txt (p) + ")");
            tc.stop (false, false);
            settle (next);
        });

        // Avant la zone, boucle éteinte : la lecture avance normalement
        steps->list.push_back ([sp, secs, settle, traceNote] (std::function<void()> next)
        {
            auto& tc = sp->edit->getTransport();
            tc.stop (false, false);
            tc.looping = false;
            tc.setLoopRange ({ secs (2.0), secs (4.0) });
            traceNote ("TEST avant curseur");
            tc.setPosition (secs (0.5));
            traceNote ("TEST curseur a 0,5 s");
            pumpSilence (sp->engine, 0.05);
            traceNote ("TEST apres 0,05 s");
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, settle, traceNote] (std::function<void()> next)
        {
            auto& tc = sp->edit->getTransport();
            traceNote ("TEST avant Lecture");
            tc.play (false);
            traceNote ("TEST apres Lecture");
            pumpSilence (sp->engine, 0.5);
            traceNote ("TEST apres 0,5 s");
            const double p = playheadSeconds (*sp->edit);
            report->check (tc.isPlaying() && near (p, 1.0), "Boucle : lecture normale avant la zone (attendu 1,00 s, mesuré "_fr + txt (p) + ")");

            // On allume la boucle pendant la lecture, la tête est avant la zone
            tc.looping = true;
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, settle] (std::function<void()> next)
        {
            const double p = playheadSeconds (*sp->edit);
            report->check (near (p, 1.0), "Boucle : l'allumer pendant la lecture ne déplace pas la tête de lecture (attendu 1,00 s, mesuré "_fr + txt (p) + ")");

            // 4 s de plus : 1 -> 2 (entrée dans la zone) -> 4 (retour à 2) -> 3
            pumpSilence (sp->engine, 4.0);
            const double p2 = playheadSeconds (*sp->edit);
            report->check (near (p2, 3.0), "Boucle : avant la zone, la lecture entre dans la boucle et revient au début de la zone (attendu 3,00 s, mesuré "_fr + txt (p2) + ")");

            // On éteint la boucle pendant qu'elle tourne
            sp->edit->getTransport().looping = false;
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, settle] (std::function<void()> next)
        {
            const double p = playheadSeconds (*sp->edit);
            report->check (near (p, 3.0), "Boucle : l'éteindre ne déplace pas la tête de lecture (attendu 3,00 s, mesuré "_fr + txt (p) + ")");

            pumpSilence (sp->engine, 2.0);
            const double p2 = playheadSeconds (*sp->edit);
            report->check (near (p2, 5.0), "Boucle éteinte : la lecture continue normalement après la zone (attendu 5,00 s, mesuré "_fr + txt (p2) + ")");

            // On rallume la boucle alors que la tête est après la zone
            sp->edit->getTransport().looping = true;
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, secs, settle] (std::function<void()> next)
        {
            const double p = playheadSeconds (*sp->edit);
            pumpSilence (sp->engine, 1.0);
            const double p2 = playheadSeconds (*sp->edit);
            report->check (near (p, 5.0) && near (p2, 6.0), "Boucle : après la zone, la lecture continue sans boucler (attendu 5,00 puis 6,00 s, mesuré "_fr
                                                               + txt (p) + " puis " + txt (p2) + ")");

            // Clic dans la règle avant la zone pendant la lecture (boucle allumée)
            sp->edit->getTransport().setPosition (secs (1.5));
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, secs, settle] (std::function<void()> next)
        {
            pumpSilence (sp->engine, 3.0);   // 1,5 -> 2 -> 4 (retour à 2) -> 2,5
            const double p = playheadSeconds (*sp->edit);
            report->check (near (p, 2.5), "Boucle : un clic avant la zone pendant la lecture est respecté, puis la boucle tourne (attendu 2,50 s, mesuré "_fr + txt (p) + ")");

            // Lancer la lecture alors que le curseur est après la zone
            auto& tc = sp->edit->getTransport();
            tc.stop (false, false);
            tc.setPosition (secs (5.0));
            pumpSilence (sp->engine, 0.05);
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, secs, settle] (std::function<void()> next)
        {
            auto& tc = sp->edit->getTransport();
            tc.play (false);
            pumpSilence (sp->engine, 0.5);
            const double p = playheadSeconds (*sp->edit);
            report->check (tc.isPlaying() && near (p, 5.5), "Boucle : lancer la lecture après la zone ne ramène pas dans la boucle (attendu 5,50 s, mesuré "_fr + txt (p) + ")");

            // Lancer la lecture dans la zone : ça boucle
            tc.stop (false, false);
            tc.setPosition (secs (3.0));
            pumpSilence (sp->engine, 0.05);
            settle (next);
        });

        steps->list.push_back ([sp, report, near, txt, settle, loopTrace] (std::function<void()> next)
        {
            auto& tc = sp->edit->getTransport();
            tc.play (false);
            pumpSilence (sp->engine, 1.5);   // 3 -> 4 (retour à 2) -> 2,5
            const double p = playheadSeconds (*sp->edit);
            report->check (near (p, 2.5), "Boucle : lancée dans la zone, la lecture revient au début de la zone à la fin (attendu 2,50 s, mesuré "_fr + txt (p) + ")");

            tc.stop (false, false);
            tc.looping = false;
            tc.setPosition (0_tp);
            pumpSilence (sp->engine, 0.05);

            // Journal du transport, seulement si un de ces tests a échoué
            if (*loopTrace != nullptr)
            {
                (*loopTrace)->detach();

                if (! report->ok)
                {
                    report->info ("--- Journal du transport (tests de la boucle) ---");

                    for (auto& l : (*loopTrace)->lines)
                        report->info (l);
                }

                loopTrace->reset();
            }

            settle (next);
        });
    }

    // b) la prise jouée est la dernière (660 Hz)
    steps->list.push_back ([renderAndCheck] (std::function<void()> next)
    {
        renderAndCheck ("lead prise jouee.wav", "Prise jouée : la plus récente (prise 5)"_fr, 0.3, 2.3, 660.0, next);
    });

    // c) garder toute la prise 1 (330 Hz)
    steps->list.push_back ([leadOf, renderAndCheck] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            lead->edit.getUndoManager().beginNewTransaction ("Garder la prise");
            Lanes::activateWholeLane (*lead, laneOfTake (*lead, 1));
        }

        renderAndCheck ("lead prise 1.wav", "Garder toute la prise 1"_fr, 0.3, 1.8, 330.0, next);
    });

    // c2) la prise 2 a été chantée avec de l'avance dans son fichier : elle doit rester bien calée (220 Hz dès le début)
    steps->list.push_back ([leadOf, renderAndCheck] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            lead->edit.getUndoManager().beginNewTransaction ("Garder la prise");
            Lanes::activateWholeLane (*lead, laneOfTake (*lead, 2));
        }

        renderAndCheck ("lead prise 2.wav", "Garder la prise 2, bien calée"_fr, 0.3, 1.8, 220.0, next);
    });

    // c3) écouter une prise seule (S) : on entend la prise 5, puis on revient au montage sans l'avoir changé
    steps->list.push_back ([leadOf, renderAndCheck, report] (std::function<void()> next)
    {
        auto lead = leadOf();

        if (lead != nullptr)
            Lanes::setSoloLane (*lead, laneOfTake (*lead, 5));

        renderAndCheck ("lead prise 5 seule.wav", "Écouter la prise 5 seule (S)"_fr, 0.3, 1.8, 660.0, [leadOf, report, next]
        {
            if (auto l = leadOf())
            {
                Lanes::setSoloLane (*l, -1);
                auto t2 = findTake (*l, 2);
                report->check (takeHeardAt (*l, 1.0) == 2 && t2 != nullptr && Lanes::isActive (*t2) && engineMatchesComp (*l),
                               "Revenir au montage : la prise 2 est toujours celle qui est gardée"_fr);
            }

            next();
        });
    });

    // d) garder les meilleurs passages : prise 3 partout, puis prise 4 de 1,0 s à 1,8 s
    steps->list.push_back ([leadOf, report, renderSession, outDir, freqText, near, sp] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            lead->edit.getUndoManager().beginNewTransaction ("Garder la prise");
            Lanes::activateWholeLane (*lead, laneOfTake (*lead, 3));
            lead->edit.getUndoManager().beginNewTransaction ("Garder un passage");
            Lanes::activateRange (*lead, laneOfTake (*lead, 4), { te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (1.8) });

            report->check (keptPieces (*lead, 3) == "0.00-1.00 1.80-2.61" && keptPieces (*lead, 4) == "1.00-1.80"
                             && Lanes::getNumLanes (*lead) == 6 && engineMatchesComp (*lead),
                           "Passages gardés : prise 3 ("_fr + keptPieces (*lead, 3) + "), prise 4 (" + keptPieces (*lead, 4)
                             + "), les 6 prises restent dans leurs couloirs");
        }

        auto leadFile = outDir.getChildFile ("lead passages.wav");

        renderSession (leadFile, false, [sp, report, leadFile, freqText, near, next] (bool ok, juce::String)
        {
            const double a = frequencyBetween (sp->engine, leadFile, 0.2, 0.9);
            const double b = frequencyBetween (sp->engine, leadFile, 1.1, 1.7);
            const double c = frequencyBetween (sp->engine, leadFile, 1.9, 2.5);
            report->check (ok && near (a, 440.0) && near (b, 550.0) && near (c, 440.0),
                           "On entend : prise 3, puis prise 4, puis prise 3 (mesuré "_fr + freqText (a) + ", " + freqText (b) + ", " + freqText (c) + ")");
            next();
        });
    });

    // d2) clic sur un morceau, masquer / afficher, monter / descendre un couloir, annuler
    steps->list.push_back ([leadOf, report, undoCommand] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            // Clic sur le morceau du milieu de la prise 3 : elle est de nouveau gardée en entier (et recollée)
            lead->edit.getUndoManager().beginNewTransaction ("Garder un morceau");
            Lanes::activateSegmentAt (*lead, laneOfTake (*lead, 3), te::TimePosition::fromSeconds (1.4));
            report->check (keptPieces (*lead, 3) == "0.00-2.61" && Lanes::getClipsOnLane (*lead, laneOfTake (*lead, 3)).size() == 1,
                           "Clic sur un morceau : la prise 3 est gardée en entier, ses morceaux sont recollés"_fr);

            undoCommand();
            report->check (keptPieces (*lead, 3) == "0.00-1.00 1.80-2.61" && keptPieces (*lead, 4) == "1.00-1.80" && engineMatchesComp (*lead),
                           "Annuler : les passages choisis reviennent"_fr);

            // Masquer la prise 1, puis tout réafficher
            lead->edit.getUndoManager().beginNewTransaction ("Masquer");
            Lanes::setLaneHidden (*lead, laneOfTake (*lead, 1), true);
            const int shownWhenHidden = Lanes::getShownLanes (*lead).size();
            Lanes::showAllLanes (*lead);
            report->check (shownWhenHidden == 5 && Lanes::getShownLanes (*lead).size() == 6 && takeHeardAt (*lead, 1.4) == 4,
                           "Masquer un couloir puis l'afficher : la prise reste là et le son ne change pas"_fr);

            // Monter la prise 5 d'un cran, puis la redescendre
            lead->edit.getUndoManager().beginNewTransaction ("Monter le couloir");
            const bool moved = Lanes::moveLane (*lead, laneOfTake (*lead, 5), -1);
            const bool movedOk = moved && laneOfTake (*lead, 5) == 4 && laneOfTake (*lead, 4) == 5 && Lanes::getLaneName (*lead, 4) == "Prise 5";
            Lanes::moveLane (*lead, laneOfTake (*lead, 5), 1);
            report->check (movedOk && laneOfTake (*lead, 5) == 5 && takeHeardAt (*lead, 1.4) == 4,
                           "Monter puis descendre un couloir (l'ordre des prises change, le son non)"_fr);
        }

        next();
    });

    // e) enregistrer, rouvrir : les couloirs, les prises et les passages choisis sont gardés (et on les entend)
    steps->list.push_back ([sp, leadOf, report, renderSession, outDir, freqText, near] (std::function<void()> next)
    {
        te::EditFileOperations (*sp->edit).save (false, true, false);
        sp->openProjectFile (sp->projectFile);

        if (auto lead = leadOf())
            report->check (Lanes::getNumLanes (*lead) == 6 && keptPieces (*lead, 3) == "0.00-1.00 1.80-2.61" && keptPieces (*lead, 4) == "1.00-1.80"
                             && engineMatchesComp (*lead),
                           "Après réouverture : 6 couloirs ("_fr + laneNames (*lead).joinIntoString (", ") + "), passages gardés");

        auto leadFile = outDir.getChildFile ("lead apres reouverture.wav");

        renderSession (leadFile, false, [sp, report, leadFile, freqText, near, next] (bool ok, juce::String)
        {
            const double a = frequencyBetween (sp->engine, leadFile, 0.2, 0.9);
            const double b = frequencyBetween (sp->engine, leadFile, 1.1, 1.7);
            report->check (ok && near (a, 440.0) && near (b, 550.0), "Après réouverture, on entend le même montage (mesuré "_fr
                                                                       + freqText (a) + ", " + freqText (b) + ")");
            next();
        });
    });

    // e2) copier un passage de la prise 4 vers une nouvelle piste, puis annuler
    steps->list.push_back ([sp, leadOf, report, undoCommand, takeFiles] (std::function<void()> next)
    {
        auto lead = leadOf();

        if (lead == nullptr)
        {
            next();
            return;
        }

        sp->edit->getUndoManager().beginNewTransaction ("Copier vers une nouvelle piste");
        auto nt = Lanes::sendToNewTrack (*lead, laneOfTake (*lead, 4),
                                         te::TimeRange (te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (1.8)), false);

        bool ok = nt != nullptr;
        juce::String details;

        if (nt != nullptr)
        {
            auto tracks = EditHelpers::getTracks (*sp->edit);
            auto clips = nt->getClips();
            const bool below = tracks.indexOf (nt) == tracks.indexOf (lead) + 1;
            const bool toBus = nt->getOutput().getDestinationTrack() == VocalSession::findTrack (*sp->edit, R::bus);
            const bool oneClip = clips.size() == 1 && std::abs (clips[0]->getPosition().getStart().inSeconds() - 1.0) < 0.01
                                   && std::abs (clips[0]->getPosition().getEnd().inSeconds() - 1.8) < 0.01
                                   && clips[0]->getSourceFileReference().getFile() == (*takeFiles)[4] && ! clips[0]->isMuted();
            const bool sends = VocalSession::getSend (*nt, 0) != nullptr && VocalSession::getSend (*nt, 1) != nullptr;
            ok = below && toBus && oneClip && sends && VocalSession::getRole (*nt) == R::voice;
            details = nt->getName() + (below ? ", juste sous le Lead" : ", MAL PLACEE") + (toBus ? ", sortie Bus Voix" : ", MAUVAISE SORTIE")
                        + (oneClip ? ", passage 1,0-1,8 s" : ", PASSAGE FAUX") + (sends ? ", envois Reverb et Delay" : ", SANS ENVOIS");
        }

        report->check (ok && keptPieces (*lead, 4) == "1.00-1.80" && Lanes::getNumLanes (*lead) == 6,
                       "Copier un passage vers une nouvelle piste : "_fr + details + " ; l'original reste dans son couloir");

        const auto newID = nt != nullptr ? nt->itemID : te::EditItemID();
        undoCommand();
        report->check (te::findAudioTrackForID (*sp->edit, newID) == nullptr && Lanes::getNumLanes (*lead) == 6,
                       "Annuler : la nouvelle piste disparaît"_fr);
        next();
    });

    // e3) déplacer toute la prise 1 vers une nouvelle piste, puis annuler
    steps->list.push_back ([sp, leadOf, report, undoCommand, takeFiles] (std::function<void()> next)
    {
        auto lead = leadOf();

        if (lead == nullptr)
        {
            next();
            return;
        }

        sp->edit->getUndoManager().beginNewTransaction ("Déplacer vers une nouvelle piste"_fr);
        auto nt = Lanes::sendToNewTrack (*lead, laneOfTake (*lead, 1), std::nullopt, true);

        bool allTake1 = nt != nullptr && ! nt->getClips().isEmpty();

        if (nt != nullptr)
            for (auto c : nt->getClips())
                allTake1 = allTake1 && c->getSourceFileReference().getFile() == (*takeFiles)[1] && ! c->isMuted();

        report->check (allTake1 && findTake (*lead, 1) == nullptr && Lanes::getNumLanes (*lead) == 5
                         && takeHeardAt (*lead, 0.5) == 3 && takeHeardAt (*lead, 1.4) == 4 && engineMatchesComp (*lead),
                       "Déplacer toute la prise 1 vers une nouvelle piste : elle quitte les couloirs du Lead, le montage ne change pas"_fr);

        undoCommand();
        report->check (findTake (*lead, 1) != nullptr && Lanes::getNumLanes (*lead) == 6 && engineMatchesComp (*lead),
                       "Annuler : la prise 1 revient dans son couloir"_fr);
        next();
    });

    // e4) supprimer la prise 4 (gardée de 1,0 à 1,8 s) : la prise la plus récente qui reste prend le relais, puis annuler
    steps->list.push_back ([sp, leadOf, report, renderSession, outDir, freqText, near, undoCommand] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            sp->edit->getUndoManager().beginNewTransaction ("Supprimer la prise");
            Lanes::deleteLane (*lead, laneOfTake (*lead, 4));
            report->check (findTake (*lead, 4) == nullptr && Lanes::getNumLanes (*lead) == 5 && takeHeardAt (*lead, 1.4) == 5,
                           "Supprimer la prise 4 : son couloir disparaît, la prise 5 (la plus récente) prend sa place"_fr);
        }

        auto leadFile = outDir.getChildFile ("lead sans prise 4.wav");

        renderSession (leadFile, false, [sp, leadOf, report, leadFile, freqText, near, undoCommand, next] (bool ok, juce::String)
        {
            const double b = frequencyBetween (sp->engine, leadFile, 1.1, 1.7);
            report->check (ok && near (b, 660.0), "Sans la prise 4, on entend la prise 5 à cet endroit (mesuré "_fr + freqText (b) + ")");

            undoCommand();

            if (auto lead = leadOf())
                report->check (findTake (*lead, 4) != nullptr && keptPieces (*lead, 4) == "1.00-1.80" && Lanes::getNumLanes (*lead) == 6
                                 && engineMatchesComp (*lead),
                               "Annuler : la prise 4 revient, avec son passage gardé"_fr);
            next();
        });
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
                if (! c->isMuted())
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

            if (auto l = VocalSession::findTrack (*sp->edit, R::lead))
                if (auto send = VocalSession::getSend (*l, 0))
                    send->setGainDb (-100.0f);

            next();
        });
    });

    // h) supprimer les morceaux non gardés : il ne reste que les prises 3 et 4, et le son ne change pas
    steps->list.push_back ([sp, leadOf, report, renderSession, outDir, freqText, near] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            sp->edit->getUndoManager().beginNewTransaction ("Supprimer les prises non gardées"_fr);
            const int removed = Lanes::deleteUnusedTakes (*lead);
            report->check (removed > 0 && Lanes::getNumLanes (*lead) == 2 && findTake (*lead, 1) == nullptr && findTake (*lead, 5) == nullptr,
                           "Supprimer les morceaux non gardés : il reste 2 couloirs ("_fr + laneNames (*lead).joinIntoString (", ") + ")");
        }

        auto leadFile = outDir.getChildFile ("lead nettoye.wav");

        renderSession (leadFile, false, [sp, report, leadFile, freqText, near, next] (bool ok, juce::String)
        {
            const double a = frequencyBetween (sp->engine, leadFile, 0.2, 0.9);
            const double b = frequencyBetween (sp->engine, leadFile, 1.1, 1.7);
            const double c = frequencyBetween (sp->engine, leadFile, 1.9, 2.5);
            report->check (ok && near (a, 440.0) && near (b, 550.0) && near (c, 440.0),
                           "Après le ménage, on entend le même montage (mesuré "_fr + freqText (a) + ", " + freqText (b) + ", " + freqText (c) + ")");
            next();
        });
    });

    // i) importer un son par-dessus les prises : il va dans un nouveau couloir et il est joué, puis annuler
    steps->list.push_back ([sp, leadOf, report, outDir, undoCommand] (std::function<void()> next)
    {
        if (auto lead = leadOf())
        {
            sp->importFiles ({ outDir.getChildFile ("voix test.wav").getFullPathName() }, lead, 0_tp, false);
            report->check (Lanes::getNumLanes (*lead) == 3 && takeHeardAt (*lead, 1.0) == 0 && engineMatchesComp (*lead),
                           "Importer un son par-dessus les prises : nouveau couloir, et c'est lui qu'on entend"_fr);

            undoCommand();
            report->check (Lanes::getNumLanes (*lead) == 2 && takeHeardAt (*lead, 1.4) == 4 && engineMatchesComp (*lead),
                           "Annuler l'import : le montage revient"_fr);
        }

        next();
    });

    // i2) couplet et refrain sur la même piste : plusieurs prises par couloir, et on agit sur une seule prise à la fois
    steps->list.push_back ([sp, report, takeFiles] (std::function<void()> next)
    {
        auto choirs = VocalSession::findTrack (*sp->edit, R::choirs);

        if (choirs == nullptr)
        {
            next();
            return;
        }

        // Comme 4 enregistrements : couplet (0 s), refrain (4 s), couplet rechanté, refrain rechanté
        auto record = [sp, choirs] (const juce::File& f, double at)
        {
            auto snap = Lanes::takeSnapshot (*sp->edit);
            EditHelpers::insertAudioFile (*choirs, f, te::TimePosition::fromSeconds (at));
            Lanes::adoptRecording (*sp->edit, snap);
        };

        record ((*takeFiles)[1], 0.0);
        record ((*takeFiles)[3], 4.0);
        record ((*takeFiles)[2], 0.0);
        record ((*takeFiles)[4], 4.0);

        report->check (Lanes::getNumLanes (*choirs) == 2 && laneNames (*choirs).joinIntoString (" / ") == "Prises 1, 2 / Prises 3, 4"
                         && takeHeardAt (*choirs, 1.0) == 3 && takeHeardAt (*choirs, 5.0) == 4,
                       "Couplet et refrain : 2 couloirs ("_fr + laneNames (*choirs).joinIntoString (" / ") + "), les prises rechantées sont jouées");

        sp->edit->getUndoManager().beginNewTransaction ("Garder la prise");
        Lanes::activateWholeTake (*choirs, 0, 2);
        report->check (takeHeardAt (*choirs, 1.0) == 3 && takeHeardAt (*choirs, 5.0) == 2,
                       "Garder toute la prise 2 (refrain) : le couplet ne change pas"_fr);

        sp->edit->getUndoManager().beginNewTransaction ("Supprimer la prise");
        Lanes::deleteTake (*choirs, 1, 3);
        report->check (findTake (*choirs, 3) == nullptr && findTake (*choirs, 4) != nullptr && Lanes::getNumLanes (*choirs) == 2
                         && takeHeardAt (*choirs, 1.0) == 1 && takeHeardAt (*choirs, 5.0) == 2 && engineMatchesComp (*choirs),
                       "Supprimer seulement la prise 3 : la prise 4 reste dans le couloir, la prise 1 reprend le couplet"_fr);
        next();
    });

    // j) sessions des versions précédentes : leurs prises deviennent des couloirs, ce qu'on entendait est gardé
    steps->list.push_back ([sp, report, takeFiles] (std::function<void()> next)
    {
        auto dbl = VocalSession::findTrack (*sp->edit, R::doubleVoice);
        auto backs = VocalSession::findTrack (*sp->edit, R::backs);
        const auto f1 = (*takeFiles)[1], f2 = (*takeFiles)[2], f3 = (*takeFiles)[3], f4 = (*takeFiles)[4];

        if (dbl != nullptr && backs != nullptr)
        {
            // Étape 3 : un clip avec sa liste de prises (DOCART_TAKES), la prise 2 jouée
            if (auto c = EditHelpers::insertAudioFile (*dbl, f2, 0_tp))
            {
                juce::ValueTree list ("DOCART_TAKES");

                for (auto& f : { f1, f2 })
                {
                    juce::ValueTree take ("DOCART_TAKE");
                    te::SourceFileReference (*sp->edit, take, "source").setToFile (f, te::SourceFileReference::PathStyle::chooseBest, false);
                    take.setProperty ("anchor", 0.0, nullptr);
                    list.appendChild (take, nullptr);
                }

                c->state.appendChild (list, nullptr);
            }

            // Moteur audio : un enregistrement en boucle d'une vieille session (liste de prises du moteur), la prise 4 jouée
            if (auto c = EditHelpers::insertAudioFile (*backs, f4, 0_tp))
            {
                c->addTake (f3);
                c->addTake (f4);
            }

            Lanes::prepareEdit (*sp->edit);

            auto heardFile = [] (te::AudioTrack& t, double time)
            {
                for (auto c : t.getClips())
                    if (! c->isMuted() && time >= c->getPosition().getStart().inSeconds() && time < c->getPosition().getEnd().inSeconds())
                        return c->getSourceFileReference().getFile();

                return juce::File();
            };

            auto noOldLists = [] (te::AudioTrack& t)
            {
                for (auto c : t.getClips())
                    if (c->state.getChildWithName ("DOCART_TAKES").isValid() || c->state.getChildWithName (te::IDs::TAKES).isValid())
                        return false;

                return true;
            };

            report->check (Lanes::getNumLanes (*dbl) == 2 && heardFile (*dbl, 1.0) == f2 && noOldLists (*dbl) && engineMatchesComp (*dbl),
                           "Ancienne session (étape 3) : ses 2 prises deviennent 2 couloirs, la prise qu'on entendait est gardée"_fr);
            report->check (Lanes::getNumLanes (*backs) == 2 && heardFile (*backs, 1.0) == f4 && noOldLists (*backs) && engineMatchesComp (*backs),
                           "Ancienne boucle du moteur : chaque passage dans son couloir, le passage qu'on entendait est gardé"_fr);
        }

        next();
    });

    // l) Étape 4 : les pistes (ajouter, sorties vers un groupe, envois vers un effet, dossiers, réorganiser,
    //    dupliquer, supprimer, annuler, sans limite), avec des rendus audio pour vérifier où va vraiment le son
    {
        using NT = Tracks::NewType;

        auto findByName = [sp] (const juce::String& name) -> te::Track*
        {
            for (auto& item : Tracks::getTracksInOrder (*sp->edit, false))
                if (item.track->getName() == name)
                    return item.track;

            return nullptr;
        };

        auto audioByName = [findByName] (const juce::String& name) { return dynamic_cast<te::AudioTrack*> (findByName (name)); };

        auto orderNames = [sp]
        {
            juce::StringArray names;

            for (auto& item : Tracks::getTracksInOrder (*sp->edit, false))
                names.add (item.track->getName());

            return names;
        };

        auto childNames = [sp] (te::Track* folder)
        {
            juce::StringArray names;

            if (auto f = dynamic_cast<te::FolderTrack*> (folder))
                for (auto c : Tracks::getChildren (*sp->edit, f))
                    names.add (c->getName());

            return names;
        };

        // Rendu de 0 à 4 s en n'écoutant que la piste `onlyName` (les autres pistes à clips coupées), puis crête du son
        auto renderOnly = [sp, renderSession, outDir] (const juce::String& onlyName, const juce::String& fileName, std::function<void (float)> done)
        {
            juce::ReferenceCountedArray<te::AudioTrack> muted;

            for (auto t : te::getAudioTracks (*sp->edit))
            {
                if (Tracks::canHoldClips (*t) && t->getName() != onlyName && ! t->isMuted (false))
                {
                    t->setMute (true);
                    muted.add (t);
                }
            }

            auto f = outDir.getChildFile (fileName);

            renderSession (f, false, [sp, muted, f, done] (bool ok, juce::String)
            {
                for (auto t : muted)
                    t->setMute (false);

                done (ok ? peakBetween (sp->engine, f, 0.2, 3.8) : -1.0f);
            });
        };

        auto level = [] (float peak) { return juce::String (juce::Decibels::gainToDecibels (peak, -100.0f), 1) + " dB"; };

        // l1) « Ajouter une piste » : 3 voix mono, une piste stéréo, un groupe, une piste d'effet (delay), un dossier
        steps->list.push_back ([sp, report, outDir, audioByName, findByName, orderNames] (std::function<void()> next)
        {
            auto& edit = *sp->edit;
            auto& vs = sp->arrangeView->getViewState();
            edit.getTransport().ensureContextAllocated();
            edit.dispatchPendingUpdatesSynchronously();
            vs.setSelectedTrack (VocalSession::findTrack (edit, R::lead));
            const int tracksBefore = te::getAudioTracks (edit).size();

            juce::StringArray ins;

            for (auto in : EditHelpers::getWaveInputs (edit))
                ins.add (EditHelpers::getInputName (in) + " (" + juce::String (EditHelpers::getInputNumChannels (in)) + ")");

            report->info ("Entrées de la carte simulée : "_fr + ins.joinIntoString (", "));

            auto addWith = [sp, &edit, &vs, outDir] (NT type, const juce::String& name, int count, juce::Colour colour,
                                                       std::function<void (AddTrackDialog&)> extra, bool snapshot)
            {
                juce::Array<te::Track*> got;
                AddTrackDialog dlg (edit, vs.getSelectedItem(), [&got, sp] (juce::Array<te::Track*> created)
                {
                    got = created;
                    sp->tracksAdded (created);
                });

                dlg.chooseType (type);
                dlg.nameEditor.setText (name, false);

                if (dlg.nameEditor.onTextChange)     // comme si on avait tapé le nom
                    dlg.nameEditor.onTextChange();

                dlg.countSlider.setValue ((double) count, juce::sendNotificationSync);
                dlg.colourChoice.setSelectedColour (colour);

                if (extra)
                    extra (dlg);

                if (snapshot)
                    saveSnapshot (dlg, outDir.getChildFile ("capture-ajouter.png"));

                dlg.add();
                return got;
            };

            auto voices = addWith (NT::audioMono, "Chœur"_fr, 3, Theme::trackColour (4), {}, true);
            auto names = orderNames();
            const int leadIndex = names.indexOf ("Lead");

            report->check (voices.size() == 3 && names[leadIndex + 1] == "Chœur 1"_fr && names[leadIndex + 2] == "Chœur 2"_fr
                             && names[leadIndex + 3] == "Chœur 3"_fr && te::getAudioTracks (edit).size() == tracksBefore + 3,
                           "Ajouter une piste : 3 pistes audio mono « Chœur 1, 2, 3 » ajoutées sous le Lead (piste sélectionnée)"_fr);

            bool voicesOk = voices.size() == 3;
            auto bus = VocalSession::findTrack (edit, R::bus);

            for (auto t : voices)
            {
                auto at = dynamic_cast<te::AudioTrack*> (t);
                voicesOk = voicesOk && at != nullptr && ! EditHelpers::isStereoTrack (*at)
                             && EditHelpers::getTrackInput (*at) != nullptr
                             && EditHelpers::getInputNumChannels (EditHelpers::getTrackInput (*at)) == 1
                             && at->getOutput().getDestinationTrack() == bus && at->getColour() == Theme::trackColour (4)
                             && VocalSession::getRole (*at) == R::voice;
            }

            report->check (voicesOk, "Les 3 voix : mono, sur une entrée mono, vers le Bus Voix, avec la couleur choisie"_fr);

            vs.setSelectedTrack (findByName ("Chœur 3"_fr));
            auto synth = addWith (NT::audioStereo, "Synthé"_fr, 1, {}, {}, false);
            auto s1 = synth.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (synth.getFirst());

            report->check (s1 != nullptr && EditHelpers::isStereoTrack (*s1)
                             && EditHelpers::getInputNumChannels (EditHelpers::getTrackInput (*s1)) == 2
                             && s1->getOutput().getDestinationTrack() == nullptr && s1->getName() == "Synthé"_fr,
                           "Piste audio stéréo « Synthé » : stéréo, sur une paire d'entrées ("_fr
                             + (s1 != nullptr ? EditHelpers::getInputName (EditHelpers::getTrackInput (*s1)) : juce::String()) + "), vers le Master");

            auto groups = addWith (NT::group, "Groupe Chœurs"_fr, 1, {}, {}, false);
            auto g1 = groups.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (groups.getFirst());

            report->check (g1 != nullptr && Tracks::isGroupTrack (*g1) && VocalSession::getRole (*g1) == R::group
                             && g1->getOutput().getDestinationTrack() == nullptr && vs.getMainHeightFor (*g1) == vs.compactHeight,
                           "Piste groupe « Groupe Chœurs » : rôle groupe, vers le Master, ligne compacte (pas de clips)"_fr);

            int delayId = 1;
            auto effects = EditHelpers::getBuiltInEffects();

            for (int i = 0; i < (int) effects.size(); ++i)
                if (effects[(size_t) i].xmlType == "docartDelay")
                    delayId = i + 2;

            auto fx = addWith (NT::fx, "Écho"_fr, 1, {}, [delayId] (AddTrackDialog& d) { d.effectBox.setSelectedId (delayId); }, false);
            auto f1 = fx.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (fx.getFirst());
            bool hasDelay = false;

            if (f1 != nullptr)
                for (auto p : f1->pluginList)
                    if (p->getPluginType() == "docartDelay")
                        hasDelay = true;

            report->check (f1 != nullptr && Tracks::getFxBus (*f1) == 2 && hasDelay && edit.getAuxBusName (2) == "Écho"_fr
                             && f1->getOutput().getDestinationTrack() == bus,
                           "Piste d'effet « Écho » : reçoit le bus d'envoi 3 (libre), un delay dedans, vers le Bus Voix"_fr);

            vs.setSelectedTrack (VocalSession::findTrack (edit, R::lead));
            auto folders = addWith (NT::folder, "Les chœurs"_fr, 1, Theme::trackColour (5), {}, false);

            report->check (folders.size() == 1 && Tracks::isFolder (*folders.getFirst()) && folders.getFirst()->getName() == "Les chœurs"_fr
                             && orderNames()[leadIndex + 1] == "Les chœurs"_fr,
                           "Dossier « Les chœurs » ajouté sous le Lead"_fr);

            report->check (outDir.getChildFile ("capture-ajouter.png").existsAsFile(), "Capture de la fenêtre « Ajouter une piste » (capture-ajouter.png)"_fr);
            next();
        });

        // l2) Sortie vers un groupe : on l'entend par le groupe, et plus du tout quand le groupe est coupé
        steps->list.push_back ([sp, report, audioByName, renderOnly, level, takeFiles] (std::function<void()> next)
        {
            auto& edit = *sp->edit;
            auto group = audioByName ("Groupe Chœurs"_fr);
            auto bus = VocalSession::findTrack (edit, R::bus);
            bool routed = group != nullptr;

            edit.getUndoManager().beginNewTransaction ("Sorties");

            for (auto name : { "Chœur 1"_fr, "Chœur 2"_fr, "Chœur 3"_fr })
                if (auto t = audioByName (name))
                    routed = routed && Tracks::setOutput (*t, group) && t->getOutput().getDestinationTrack() == group;

            report->check (routed && Tracks::getSources (*group).size() == 3,
                           "Sortie : Chœur 1, 2 et 3 envoient leur son dans « Groupe Chœurs »"_fr);

            // Pas de boucle : le groupe va dans le Bus Voix, donc le Bus Voix ne peut pas aller dans le groupe
            Tracks::setOutput (*group, bus);
            report->check (group->getOutput().getDestinationTrack() == bus && ! Tracks::getPossibleOutputs (*bus).contains (group)
                             && ! Tracks::setOutput (*bus, group),
                           "Pas de boucle possible : le Bus Voix ne peut pas sortir vers un groupe qui sort déjà vers lui"_fr);

            auto ch1 = audioByName ("Chœur 1"_fr);
            EditHelpers::insertAudioFile (*ch1, (*takeFiles)[1], 0_tp);

            renderOnly ("Chœur 1"_fr, "pistes-groupe.wav", [report, group, ch1, level, renderOnly, next] (float peak)
            {
                report->check (peak > 0.05f, "Rendu : Chœur 1 -> Groupe Chœurs -> Bus Voix -> Master, on l'entend ("_fr + level (peak) + ")");

                group->setMute (true);

                renderOnly ("Chœur 1"_fr, "pistes-groupe-coupe.wav", [report, group, ch1, level, renderOnly, next] (float silent)
                {
                    report->check (silent >= 0.0f && silent < 0.001f,
                                   "Rendu : groupe coupé (M), Chœur 1 ne s'entend plus : le son passe bien par le groupe ("_fr + level (silent) + ")");

                    // Comme dans Cubase : mettre en solo (S) une piste qui va dans le groupe ne rallume pas le groupe coupé
                    if (ch1 != nullptr)
                        ch1->setSolo (true);

                    renderOnly ("Chœur 1"_fr, "pistes-groupe-coupe-solo.wav", [report, group, ch1, level, next] (float soloed)
                    {
                        report->check (ch1 != nullptr && soloed >= 0.0f && soloed < 0.001f,
                                       "Rendu : groupe coupé (M) et Chœur 1 en solo (S) : le groupe reste coupé, comme dans Cubase ("_fr + level (soloed) + ")");

                        if (ch1 != nullptr)
                            ch1->setSolo (false);

                        group->setMute (false);
                        next();
                    });
                });
            });
        });

        // l3) Envoi vers la piste d'effet : on entend l'écho seul (le groupe est coupé), puis plus rien quand l'envoi est coupé
        steps->list.push_back ([sp, report, audioByName, renderOnly, level] (std::function<void()> next)
        {
            auto group = audioByName ("Groupe Chœurs"_fr);
            auto ch1 = audioByName ("Chœur 1"_fr);
            auto fx = audioByName ("Écho"_fr);
            const int bus = fx != nullptr ? Tracks::getFxBus (*fx) : -1;

            group->setMute (true);
            sp->edit->getUndoManager().beginNewTransaction ("Envoi");
            Tracks::setSendDb (*ch1, bus, 0.0f);

            report->check (std::abs (Tracks::getSendDb (*ch1, bus)) < 0.01f && Tracks::getSendingTracks (*sp->edit, bus).contains (ch1),
                           "Envoi : Chœur 1 envoie vers la piste d'effet « Écho » à 0 dB"_fr);

            renderOnly ("Chœur 1"_fr, "pistes-effet.wav", [sp, report, group, ch1, bus, level, renderOnly, next] (float peak)
            {
                report->check (peak > 0.01f, "Rendu : l'écho de Chœur 1 s'entend par la piste d'effet, même groupe coupé ("_fr + level (peak) + ")");

                Tracks::setSendDb (*ch1, bus, -100.0f);

                renderOnly ("Chœur 1"_fr, "pistes-effet-coupe.wav", [report, group, level, next] (float silent)
                {
                    report->check (silent >= 0.0f && silent < 0.001f, "Rendu : envoi coupé, plus d'écho ("_fr + level (silent) + ")");
                    group->setMute (false);
                    next();
                });
            });
        });

        // l4) Dossiers : ranger, ouvrir / fermer, glisser une piste sur un dossier, monter / descendre, sortir du dossier
        steps->list.push_back ([sp, report, audioByName, findByName, childNames, orderNames] (std::function<void()> next)
        {
            auto& edit = *sp->edit;
            auto& vs = sp->arrangeView->getViewState();
            auto folder = dynamic_cast<te::FolderTrack*> (findByName ("Les chœurs"_fr));

            edit.getUndoManager().beginNewTransaction ("Ranger");

            for (auto name : { "Chœur 1"_fr, "Chœur 2"_fr, "Chœur 3"_fr, "Groupe Chœurs"_fr })
                if (auto t = findByName (name))
                    Tracks::moveTrack (*t, folder, nullptr);

            report->check (childNames (folder) == juce::StringArray { "Chœur 1"_fr, "Chœur 2"_fr, "Chœur 3"_fr, "Groupe Chœurs"_fr }
                             && Tracks::getDepth (*findByName ("Chœur 2"_fr)) == 1,
                           "Dossier : Chœur 1, 2, 3 et Groupe Chœurs rangés dans « Les chœurs »"_fr);

            report->check (audioByName ("Chœur 1"_fr)->getOutput().getDestinationTrack() == audioByName ("Groupe Chœurs"_fr)
                             && audioByName ("Groupe Chœurs"_fr)->getOutput().getDestinationTrack() == VocalSession::findTrack (edit, R::bus),
                           "Après le rangement : Chœur 1 envoie toujours dans Groupe Chœurs, qui va toujours dans le Bus Voix"_fr);

            const auto rowsOpen = vs.getRows().size();
            Tracks::setCollapsed (*folder, true);
            const auto rowsClosed = vs.getRows().size();
            Tracks::setCollapsed (*folder, false);

            report->check (rowsOpen == rowsClosed + 4 && vs.getRows().size() == rowsOpen,
                           "Dossier fermé : ses 4 pistes sont cachées ; rouvert : elles reviennent"_fr);

            // Glisser « Synthé » sur le dossier (au milieu de sa ligne) : il va dedans, à la fin
            auto synth = findByName ("Synthé"_fr);
            int folderMiddle = -1;

            for (auto& r : vs.getRows())
                if (r.item == folder)
                    folderMiddle = r.y - vs.scrollY + r.mainHeight / 2;

            auto& headers = sp->arrangeView->getHeaders();
            auto drop = headers.findDropTarget (*synth, folderMiddle);
            headers.headerDropped (*synth, { 40, folderMiddle });

            report->check (drop.valid && drop.into == folder && childNames (folder).strings.getLast() == "Synthé"_fr,
                           "Glisser l'en-tête de « Synthé » sur le dossier : il est rangé dedans, à la fin"_fr);

            // Monter puis redescendre Chœur 3
            Tracks::moveUp (*findByName ("Chœur 3"_fr));
            const bool upOk = childNames (folder)[1] == "Chœur 3"_fr;
            Tracks::moveDown (*findByName ("Chœur 3"_fr));

            report->check (upOk && childNames (folder)[2] == "Chœur 3"_fr, "Monter puis descendre une piste dans le dossier"_fr);

            // Sortir « Synthé » du dossier : juste sous le dossier
            edit.getUndoManager().beginNewTransaction ("Sortir");
            auto top = Tracks::getTopLevelTracks (edit);
            const int fi = top.indexOf (folder);
            Tracks::moveTrack (*findByName ("Synthé"_fr), nullptr, fi + 1 < top.size() ? top[fi + 1] : nullptr);
            auto names = orderNames();

            report->check (Tracks::getDepth (*findByName ("Synthé"_fr)) == 0 && names[names.indexOf ("Groupe Chœurs"_fr) + 1] == "Synthé"_fr,
                           "Sortir « Synthé » du dossier : il revient juste sous le dossier"_fr);

            // On ne range pas un dossier dans lui-même
            report->check (! Tracks::moveTrack (*folder, folder, nullptr) && ! Tracks::canGoInto (*folder, *folder),
                           "Un dossier ne peut pas être rangé dans lui-même"_fr);

            next();
        });

        // l5) Le son des pistes rangées dans un dossier passe toujours par le groupe ; le mute du dossier coupe tout
        steps->list.push_back ([sp, report, findByName, renderOnly, level] (std::function<void()> next)
        {
            renderOnly ("Chœur 1"_fr, "pistes-dossier.wav", [sp, report, findByName, renderOnly, level, next] (float peak)
            {
                report->check (peak > 0.05f, "Rendu : Chœur 1, rangé dans le dossier, s'entend toujours par son groupe ("_fr + level (peak) + ")");

                auto folder = findByName ("Les chœurs"_fr);
                folder->setMute (true);

                renderOnly ("Chœur 1"_fr, "pistes-dossier-coupe.wav", [report, folder, level, next] (float silent)
                {
                    report->check (silent >= 0.0f && silent < 0.001f, "Rendu : dossier coupé (M), plus rien ne sort de ses pistes ("_fr + level (silent) + ")");
                    folder->setMute (false);
                    next();
                });
            });
        });

        // l6) Dupliquer : une piste (mêmes clips, même sortie), une piste d'effet (son propre bus), un dossier entier
        steps->list.push_back ([sp, report, audioByName, findByName, childNames, undoCommand] (std::function<void()> next)
        {
            auto& edit = *sp->edit;

            auto ch1 = audioByName ("Chœur 1"_fr);
            auto copy = dynamic_cast<te::AudioTrack*> (Tracks::duplicate (*ch1));
            auto folder = findByName ("Les chœurs"_fr);

            report->check (copy != nullptr && copy->getName() == "Chœur 1 (copie)"_fr && childNames (folder)[1] == "Chœur 1 (copie)"_fr
                             && copy->getClips().size() == ch1->getClips().size()
                             && copy->getOutput().getDestinationTrack() == audioByName ("Groupe Chœurs"_fr),
                           "Dupliquer Chœur 1 : la copie est juste dessous, avec ses clips et la même sortie (Groupe Chœurs)"_fr);

            auto fx = audioByName ("Écho"_fr);
            auto fxCopy = dynamic_cast<te::AudioTrack*> (Tracks::duplicate (*fx));

            report->check (fxCopy != nullptr && Tracks::getFxBus (*fxCopy) >= 0 && Tracks::getFxBus (*fxCopy) != Tracks::getFxBus (*fx),
                           "Dupliquer la piste d'effet : la copie a son propre bus (l'effet n'est pas doublé)"_fr);

            const int subsBefore = folder->getAllSubTracks (true).size();
            auto folderCopy = Tracks::duplicate (*folder);

            report->check (folderCopy != nullptr && Tracks::isFolder (*folderCopy) && folderCopy->getAllSubTracks (true).size() == subsBefore,
                           "Dupliquer le dossier : la copie contient les mêmes pistes ("_fr + juce::String (subsBefore) + ")");

            // On annule les trois copies
            undoCommand();
            undoCommand();
            undoCommand();

            report->check (findByName ("Chœur 1 (copie)"_fr) == nullptr && findByName ("Écho (copie)"_fr) == nullptr
                             && findByName ("Les chœurs (copie)"_fr) == nullptr && childNames (findByName ("Les chœurs"_fr)).size() == 4,
                           "Annuler (x3) : les trois copies disparaissent"_fr);

            juce::ignoreUnused (edit);
            next();
        });

        // l7) Sauvegarder et rouvrir : dossiers, sorties vers le groupe, piste d'effet et pistes stéréo sont gardés
        steps->list.push_back ([sp, report, audioByName, findByName, childNames] (std::function<void()> next)
        {
            auto& edit = *sp->edit;
            Tracks::setSendDb (*audioByName ("Chœur 1"_fr), Tracks::getFxBus (*audioByName ("Écho"_fr)), -6.0f);

            const auto file = sp->projectFile;
            te::EditFileOperations (edit).save (false, true, false);
            sp->openProjectFile (file);

            auto group = audioByName ("Groupe Chœurs"_fr);
            auto fx = audioByName ("Écho"_fr);
            auto folder = findByName ("Les chœurs"_fr);
            bool outputs = group != nullptr;

            for (auto name : { "Chœur 1"_fr, "Chœur 2"_fr, "Chœur 3"_fr })
                outputs = outputs && audioByName (name) != nullptr && audioByName (name)->getOutput().getDestinationTrack() == group;

            report->check (folder != nullptr && childNames (folder) == juce::StringArray { "Chœur 1"_fr, "Chœur 2"_fr, "Chœur 3"_fr, "Groupe Chœurs"_fr },
                           "Après réouverture : le dossier et ses 4 pistes"_fr);
            report->check (outputs && group->getOutput().getDestinationTrack() == VocalSession::findTrack (*sp->edit, R::bus),
                           "Après réouverture : Chœur 1, 2, 3 vont toujours dans Groupe Chœurs, qui va dans le Bus Voix"_fr);
            report->check (fx != nullptr && Tracks::getFxBus (*fx) == 2
                             && std::abs (Tracks::getSendDb (*audioByName ("Chœur 1"_fr), 2) + 6.0f) < 0.1f
                             && audioByName ("Synthé"_fr) != nullptr && EditHelpers::isStereoTrack (*audioByName ("Synthé"_fr)),
                           "Après réouverture : la piste d'effet, l'envoi de Chœur 1 (-6 dB) et la piste stéréo sont là"_fr);
            next();
        });

        // l8) Supprimer (groupe, piste d'effet, dossier) puis annuler
        steps->list.push_back ([sp, report, audioByName, findByName, childNames, undoCommand] (std::function<void()> next)
        {
            auto& edit = *sp->edit;
            auto bus = VocalSession::findTrack (edit, R::bus);

            Tracks::deleteTracks (edit, { audioByName ("Groupe Chœurs"_fr) });
            report->check (audioByName ("Groupe Chœurs"_fr) == nullptr && audioByName ("Chœur 2"_fr)->getOutput().getDestinationTrack() == bus,
                           "Supprimer le groupe : ses pistes partent là où il allait (le Bus Voix)"_fr);

            undoCommand();
            report->check (audioByName ("Groupe Chœurs"_fr) != nullptr
                             && audioByName ("Chœur 2"_fr)->getOutput().getDestinationTrack() == audioByName ("Groupe Chœurs"_fr),
                           "Annuler : le groupe revient, Chœur 2 y envoie de nouveau son son"_fr);

            const int bus2 = Tracks::getFxBus (*audioByName ("Écho"_fr));
            Tracks::deleteTracks (edit, { audioByName ("Écho"_fr) });
            report->check (audioByName ("Écho"_fr) == nullptr && VocalSession::getSend (*audioByName ("Chœur 1"_fr), bus2) == nullptr,
                           "Supprimer la piste d'effet : l'envoi de Chœur 1 vers elle est retiré"_fr);

            undoCommand();
            report->check (audioByName ("Écho"_fr) != nullptr && std::abs (Tracks::getSendDb (*audioByName ("Chœur 1"_fr), bus2) + 6.0f) < 0.1f,
                           "Annuler : la piste d'effet et l'envoi de Chœur 1 (-6 dB) reviennent"_fr);

            Tracks::deleteTracks (edit, { findByName ("Les chœurs"_fr) });
            report->check (findByName ("Les chœurs"_fr) == nullptr && findByName ("Chœur 1"_fr) == nullptr,
                           "Supprimer le dossier : il part avec ses pistes"_fr);

            undoCommand();
            report->check (findByName ("Les chœurs"_fr) != nullptr && childNames (findByName ("Les chœurs"_fr)).size() == 4
                             && audioByName ("Chœur 1"_fr)->getOutput().getDestinationTrack() == audioByName ("Groupe Chœurs"_fr),
                           "Annuler : le dossier revient avec ses 4 pistes, et les sorties sont justes"_fr);

            // Renommer la piste d'effet : son bus d'envoi prend le nouveau nom ; changer une couleur
            Tracks::rename (*audioByName ("Écho"_fr), "Écho court"_fr);
            Tracks::setColour (*findByName ("Les chœurs"_fr), Theme::trackColour (2));
            report->check (audioByName ("Écho court"_fr) != nullptr && edit.getAuxBusName (bus2) == "Écho court"_fr
                             && findByName ("Les chœurs"_fr)->getColour() == Theme::trackColour (2),
                           "Renommer la piste d'effet (son envoi suit) et changer la couleur du dossier"_fr);
            next();
        });

        // l9) Capture de la fenêtre projet avec le dossier, le groupe, la piste d'effet et la piste stéréo
        steps->list.push_back ([sp, report, outDir, findByName] (std::function<void()> next)
        {
            auto& vs = sp->arrangeView->getViewState();
            vs.setSelectedTrack (findByName ("Les chœurs"_fr));
            vs.setScrollY (0);
            sp->arrangeView->zoomToFitProject();

            juce::Timer::callAfterDelay (1200, [sp, report, outDir, next]
            {
                if (sp == nullptr)
                    return;

                report->check (saveSnapshot (*sp, outDir.getChildFile ("capture-pistes.png")), "Capture des pistes (capture-pistes.png)");
                next();
            });
        });

        // l10) Sans limite : 401 pistes d'un coup (le moteur s'arrêtait à 400), puis Annuler
        steps->list.push_back ([sp, report, undoCommand] (std::function<void()> next)
        {
            auto& edit = *sp->edit;
            const int before = te::getAudioTracks (edit).size();

            Tracks::NewTracks o;
            o.type = Tracks::NewType::audioMono;
            o.name = "Test";
            o.count = 401;
            o.inputName = "-";
            auto created = Tracks::addTracks (edit, o, nullptr);

            report->check (created.size() == 401 && te::getAudioTracks (edit).size() == before + 401,
                           "Sans limite : 401 pistes ajoutées d'un coup ("_fr + juce::String (te::getAudioTracks (edit).size()) + " pistes au total)");

            undoCommand();
            report->check (te::getAudioTracks (edit).size() == before, "Annuler : les 401 pistes disparaissent"_fr);
            next();
        });
    }

    // Pour travailler plus vite (sur l'ordinateur du développeur) : DOCART_SELFTEST_GROUPS=Fx,Automation
    // ne lance que ces groupes de tests (les étapes de base tournent toujours). La fabrication sur GitHub lance tout.
    const auto onlyGroups = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("DOCART_SELFTEST_GROUPS", {}), ",", {});
    auto wantGroup = [onlyGroups] (const juce::String& name) { return onlyGroups.isEmpty() || onlyGroups.contains (name); };

    // Étape 5 : éditer (scinder, déplacer, copier, rallonger, fondus, volume des clips, sections...)
    if (wantGroup ("Editing"))
        SelfTestKit::addEditingTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // Étape 6 : la console (faders, inserts, envois, sorties, Master, vumètres, plugins)
    if (wantGroup ("Mixer"))
        SelfTestKit::addMixerTests (*this, steps->list,
                                    [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                    [report] (const juce::String& what) { report->info (what); }, outDir);

    // Étape 7 : exporter (mix, pistes séparées, zones, formats, fenêtre « Exporter »)
    if (wantGroup ("Export"))
        SelfTestKit::addExportTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // V2, étape 1 : la chaîne voix « DOC ART Voix »
    if (wantGroup ("VoiceChain"))
        SelfTestKit::addVoiceChainTests (*this, steps->list,
                                         [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                         [report] (const juce::String& what) { report->info (what); }, outDir);

    // V2, étape 2 : la justesse en direct « DOC ART Justesse »
    if (wantGroup ("PitchCorrect"))
        SelfTestKit::addPitchCorrectTests (*this, steps->list,
                                           [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                           [report] (const juce::String& what) { report->info (what); }, outDir);

    // V2, étape 3 : mes réglages
    if (wantGroup ("Preset"))
        SelfTestKit::addPresetTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // V3, étape 1 : accorder (l'éditeur de notes)
    if (wantGroup ("Tuning"))
        SelfTestKit::addTuningTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // V3, étape 2 : retoucher les notes
    if (wantGroup ("NoteEditing"))
        SelfTestKit::addNoteEditingTests (*this, steps->list,
                                          [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                          [report] (const juce::String& what) { report->info (what); }, outDir);

    // V3, étape 3 : harmonies et MIDI
    if (wantGroup ("Harmony"))
        SelfTestKit::addHarmonyTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // V4, étape 1 : aligner une doublure sur le lead
    if (wantGroup ("Align"))
        SelfTestKit::addAlignTests (*this, steps->list,
                                    [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                    [report] (const juce::String& what) { report->info (what); }, outDir);

    // V4, étape 2 : les respirations
    if (wantGroup ("Breath"))
        SelfTestKit::addBreathTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // V5, étape 1 : le tempo et la tonalité du beat
    if (wantGroup ("BeatAnalysis"))
        SelfTestKit::addBeatAnalysisTests (*this, steps->list,
                                           [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                           [report] (const juce::String& what) { report->info (what); }, outDir);

    // V5, étape 2 : proposer un mix des voix
    if (wantGroup ("Mix"))
        SelfTestKit::addMixTests (*this, steps->list,
                                  [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                  [report] (const juce::String& what) { report->info (what); }, outDir);

    // V5, étape 3 : le master pour le streaming
    if (wantGroup ("Master"))
        SelfTestKit::addMasterTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6 : les effets DOC ART
    if (wantGroup ("Fx"))
        SelfTestKit::addFxTests (*this, steps->list,
                                 [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                 [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6, étape 4 : l'automation
    if (wantGroup ("Automation"))
        SelfTestKit::addAutomationTests (*this, steps->list,
                                         [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                         [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6, étape 5 : prises et édition
    if (wantGroup ("EditPro"))
        SelfTestKit::addEditProTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6, étape 6 : plugins externes et chaînes d'effets
    if (wantGroup ("Plugins"))
        SelfTestKit::addPluginTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6, étape 7 : sécurité des projets
    if (wantGroup ("Projet"))
        SelfTestKit::addProjectTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6, étape 8 : l'export pro
    if (wantGroup ("ExportPro"))
        SelfTestKit::addExportProTests (*this, steps->list,
                                        [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                        [report] (const juce::String& what) { report->info (what); }, outDir);

    // V6, étape 9 : le moteur
    if (wantGroup ("Moteur"))
        SelfTestKit::addEngineTests (*this, steps->list,
                                     [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                     [report] (const juce::String& what) { report->info (what); }, outDir);

    // Bibliothèque : presets, collections, chaînes vocales (cahier des charges V6, §15, §21, §24)
    if (wantGroup ("Bibliotheque"))
        SelfTestKit::addLibraryTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // Phase 2A : projet neuf vide, hauteur des pistes, prises en boucle
    if (wantGroup ("Fondations"))
        SelfTestKit::addFoundationTests (*this, steps->list,
                                         [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                         [report] (const juce::String& what) { report->info (what); }, outDir);

    // Phase 2B : couper les silences après l'enregistrement
    if (wantGroup ("Silences"))
        SelfTestKit::addSilenceTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // Correction B : menus, formes d'onde, export MP3, écoute dans « Accorder »
    if (wantGroup ("CorrectionB"))
        SelfTestKit::addCorrectionBTests (*this, steps->list,
                                          [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                          [report] (const juce::String& what) { report->info (what); }, outDir);

    // Inspecteur de piste, à gauche (Alt+I)
    if (wantGroup ("Inspecteur"))
        SelfTestKit::addInspectorTests (*this, steps->list,
                                        [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                        [report] (const juce::String& what) { report->info (what); }, outDir);

    // Console (F3) : tranches, réglages de la voie (E), Master
    if (wantGroup ("Console"))
        SelfTestKit::addConsoleTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    if (wantGroup ("Routage"))
        SelfTestKit::addRoutingTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    if (wantGroup ("AutomationComplete"))
        SelfTestKit::addAutomationFullTests (*this, steps->list,
                                             [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                             [report] (const juce::String& what) { report->info (what); }, outDir);

    if (wantGroup ("Phase5"))
        SelfTestKit::addBrowserTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // Phase 6 : Comp Pro
    if (wantGroup ("Phase6"))
        SelfTestKit::addCompProTests (*this, steps->list,
                                      [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                      [report] (const juce::String& what) { report->info (what); }, outDir);

    // Phase 6, suite : la famille Dynamique
    if (wantGroup ("Dynamique"))
        SelfTestKit::addDynamicsTests (*this, steps->list,
                                       [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                       [report] (const juce::String& what) { report->info (what); }, outDir);

    // Phase 7 : la famille Multibande
    if (wantGroup ("Multibande"))
        SelfTestKit::addMultibandTests (*this, steps->list,
                                        [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                        [report] (const juce::String& what) { report->info (what); }, outDir);

    // Phase 8 : la famille Égaliseurs
    if (wantGroup ("Egaliseurs"))
        SelfTestKit::addEqTests (*this, steps->list,
                                 [report] (bool ok, const juce::String& what) { report->check (ok, what); },
                                 [report] (const juce::String& what) { report->info (what); }, outDir);

    // k) rapport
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

//==============================================================================
// Test avec la vraie carte son (pas la carte simulée) : on passe par les vraies commandes,
// comme quand on clique sur Lecture ou Enregistrer. Lancé avec --devicetest <dossier>.
//==============================================================================
void MainComponent::runDeviceTest (const juce::File& outDir, std::function<void (bool, juce::String)> onDone)
{
    using R = VocalSession::Role;

    selfTestMode = true;
    auto report = std::make_shared<Report>();
    report->info ("DOC ART STUDIO " JUCE_APPLICATION_VERSION_STRING " - test avec la vraie carte son - " + juce::SystemStats::getOperatingSystemName());

    outDir.deleteRecursively();
    outDir.createDirectory();

    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
    {
        report->info ("Aucune carte son sur cette machine : test sauté."_fr);
        auto text = report->lines.joinIntoString ("\n") + "\n\nDEVICETEST OK\n";
        outDir.getChildFile ("report-device.txt").replaceWithText (text);
        onDone (true, text);
        return;
    }

    report->info ("Carte son : "_fr + device->getName() + ", " + juce::String (device->getCurrentSampleRate()) + " Hz, tampon "
                    + juce::String (device->getCurrentBufferSizeSamples()) + ", entrées actives : "_fr
                    + juce::String (device->getActiveInputChannels().countNumberOfSetBits()) + ", sorties actives : "
                    + juce::String (device->getActiveOutputChannels().countNumberOfSetBits()));
    // 48 kHz comme la carte son de DOC ART, si la carte le permet
    if (! deviceTestFromMenu && device->getAvailableSampleRates().contains (48000.0) && device->getCurrentSampleRate() != 48000.0)
    {
        auto setup = engine.getDeviceManager().deviceManager.getAudioDeviceSetup();
        setup.sampleRate = 48000.0;
        engine.getDeviceManager().deviceManager.setAudioDeviceSetup (setup, true);
        device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
        report->info ("Fréquence passée à "_fr + juce::String (device != nullptr ? device->getCurrentSampleRate() : 0.0) + " Hz");
    }

    report->check (device != nullptr && device->isPlaying(), "La carte son tourne"_fr);

    VocalSession::Settings settings;
    settings.name = "Session carte son";
    settings.bpm = 120.0;
    settings.vocalTemplate = true;
    report->check (createSession (settings, outDir), "Nouvelle session"_fr);

    if (edit == nullptr)
    {
        onDone (false, report->lines.joinIntoString ("\n"));
        return;
    }

    auto beatFile = outDir.getChildFile ("beat 120 bpm.wav");
    writeTestAudio (beatFile, false, 8.0);
    importFiles ({ beatFile.getFullPathName() }, nullptr, 0_tp, false);

    auto sp = juce::Component::SafePointer<MainComponent> (this);
    auto steps = std::make_shared<Steps>();
    auto tracer = std::make_shared<TransportTracer> (*edit, [sp] { return sp != nullptr ? sp->inputMonitor.getNumCallbacks() : (juce::uint64) 0; });
    onMessageShown = [tracer] (const juce::String& m) { tracer->note ("MESSAGE : " + m); };
    auto command = [sp, tracer] (int id)
    {
        tracer->note (id == CommandIDs::playStop ? "COMMANDE Lecture/Stop" : (id == CommandIDs::record ? "COMMANDE Enregistrer" : "COMMANDE"));
        sp->commandManager.invokeDirectly (id, false);
    };
    auto wait = [] (int ms, std::function<void()> next) { juce::Timer::callAfterDelay (ms, next); };
    auto positionText = [] (te::TransportControl& tc) { return juce::String (tc.getPosition().inSeconds(), 2) + " s"; };

    // 1. Lecture (bouton Lecture / barre d'espace)
    steps->list.push_back ([sp, command, wait] (std::function<void()> next)
    {
        sp->edit->getTransport().setPosition (0_tp);
        wait (300, [sp, command, wait, next] { command (CommandIDs::playStop); wait (1500, next); });
    });

    steps->list.push_back ([sp, report, command, wait, positionText] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        report->check (tc.isPlaying() && tc.getPosition() > 0.2s, "Lecture : ça joue (position "_fr + positionText (tc) + ")");
        if (tc.isPlaying()) command (CommandIDs::playStop);
        wait (500, [sp, report, next]
        {
            report->check (! sp->edit->getTransport().isPlaying(), "Lecture : Stop arrête la lecture"_fr);
            next();
        });
    });

    // 1a. Pendant la lecture, le moteur reconstruit ses appareils (comme quand un appareil MIDI, un casque ou
    //     une carte son apparaît, ou que la carte son redémarre) : la lecture doit continuer
    steps->list.push_back ([sp, command, wait, tracer] (std::function<void()> next)
    {
        sp->edit->getTransport().setPosition (0_tp);

        wait (300, [sp, command, wait, tracer, next]
        {
            command (CommandIDs::playStop);

            wait (500, [sp, wait, tracer, next]
            {
                if (auto* epc = sp->edit->getTransport().getCurrentPlaybackContext())
                {
                    tracer->note ("TEST : le moteur reconstruit ses appareils");
                    const te::EditPlaybackContext::ScopedDeviceListReleaser rebuild (*epc, true);
                    sp->edit->restartPlayback();
                }

                wait (1200, next);
            });
        });
    });

    steps->list.push_back ([sp, report, command, wait, positionText] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        report->check (tc.isPlaying() && tc.getPosition() > 1.0s,
                       "Lecture : continue quand le moteur reconstruit ses appareils (position "_fr + positionText (tc) + ")");
        if (tc.isPlaying()) command (CommandIDs::playStop);
        wait (500, next);
    });

    // 1b. Boucle allumée mais sans zone (ou une zone trop petite) : Lecture doit quand même marcher
    steps->list.push_back ([sp, command, wait] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        tc.setLoopRange ({ te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (1.0) });
        tc.looping = true;
        tc.setPosition (0_tp);
        wait (300, [command, wait, next] { command (CommandIDs::playStop); wait (1200, next); });
    });

    steps->list.push_back ([sp, report, command, wait, positionText] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        report->check (tc.isPlaying() && ! tc.looping.get() && tc.getPosition() > 0.2s,
                       "Boucle sans zone : Lecture marche quand même, la boucle est éteinte (position "_fr + positionText (tc) + ")");
        if (tc.isPlaying()) command (CommandIDs::playStop);
        wait (500, next);
    });

    // 1c. Comme sur la capture de DOC ART : boucle de 0 à 2 s (1 mesure à 120), tête au début, piste Double armée
    steps->list.push_back ([sp, command, wait] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        sp->edit->setCountInMode (te::Edit::CountIn::oneBeat);

        if (auto dbl = VocalSession::findTrack (*sp->edit, R::doubleVoice))
            if (! EditHelpers::getWaveInputs (*sp->edit).isEmpty())
                EditHelpers::setArmed (*dbl, true);

        tc.setLoopRange ({ 0_tp, te::TimePosition::fromSeconds (2.0) });
        tc.looping = true;
        tc.setPosition (0_tp);
        wait (300, [command, wait, next] { command (CommandIDs::playStop); wait (1300, next); });
    });

    steps->list.push_back ([sp, report, command, wait, positionText] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        report->check (tc.isPlaying() && tc.getPosition() > 0.0s && tc.getPosition() < 2.05s,
                       "Boucle de 0 à 2 s, tête au début : ça joue (position "_fr + positionText (tc) + ")");
        if (tc.isPlaying()) command (CommandIDs::playStop);
        wait (500, [sp, report, command, wait, next]
        {
            // Enregistrer dans cette boucle (piste Double armée, décompte d'un temps)
            sp->edit->getTransport().setPosition (0_tp);
            wait (300, [sp, report, command, wait, next]
            {
                command (CommandIDs::record);
                wait (2500, [sp, report, command, wait, next]
                {
                    report->check (sp->edit->getTransport().isRecording(), "Boucle de 0 à 2 s : l'enregistrement est lancé"_fr);
                    if (sp->edit->getTransport().isRecording()) command (CommandIDs::record);
                    wait (2500, [sp, next]
                    {
                        sp->edit->getTransport().looping = false;
                        sp->edit->setCountInMode (te::Edit::CountIn::none);

                        if (auto dbl = VocalSession::findTrack (*sp->edit, R::doubleVoice))
                            EditHelpers::setArmed (*dbl, false);

                        next();
                    });
                });
            });
        });
    });

    // 2. Lecture avec la boucle allumée (zone de 1 à 3 s), en partant d'avant la zone
    steps->list.push_back ([sp, command, wait] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        tc.setLoopRange ({ te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (3.0) });
        tc.looping = true;
        tc.setPosition (0_tp);
        wait (300, [command, wait, next] { command (CommandIDs::playStop); wait (2500, next); });
    });

    steps->list.push_back ([sp, report, command, wait, positionText] (std::function<void()> next)
    {
        auto& tc = sp->edit->getTransport();
        const double p = tc.getPosition().inSeconds();
        report->check (tc.isPlaying() && p >= 0.9 && p < 3.05, "Boucle : ça joue et ça reste dans la zone (position "_fr + positionText (tc) + ")");
        if (tc.isPlaying()) command (CommandIDs::playStop);
        wait (500, [sp, next] { sp->edit->getTransport().looping = false; next(); });
    });

    // 3. Enregistrer (bouton Enregistrer) : la piste voix s'arme toute seule
    steps->list.push_back ([sp, report, command, wait] (std::function<void()> next)
    {
        if (EditHelpers::getWaveInputs (*sp->edit).isEmpty())
        {
            report->info ("Pas d'entrée sur cette carte son : enregistrement pas testé."_fr);
            next();
            return;
        }

        sp->edit->setCountInMode (te::Edit::CountIn::none);
        sp->edit->getTransport().setPosition (0_tp);
        wait (300, [sp, report, command, wait, next]
        {
            command (CommandIDs::record);
            wait (2000, [sp, report, command, wait, next]
            {
                auto& tc = sp->edit->getTransport();
                report->check (tc.isRecording(), "Enregistrer : l'enregistrement est lancé"_fr);
                if (sp->edit->getTransport().isRecording()) command (CommandIDs::record);   // deuxième appui : stop
                wait (2500, [sp, report, next]
                {
                    auto lead = VocalSession::findTrack (*sp->edit, R::lead);
                    report->check (lead != nullptr && findTake (*lead, 1) != nullptr, "Enregistrer : la prise 1 est sur la piste Lead"_fr);
                    next();
                });
            });
        });
    });

    // 3b. Boucle trop courte pour enregistrer en boucle (1 s) : on enregistre quand même, sans la boucle
    steps->list.push_back ([sp, report, command, wait] (std::function<void()> next)
    {
        if (EditHelpers::getWaveInputs (*sp->edit).isEmpty())
        {
            next();
            return;
        }

        auto& tc = sp->edit->getTransport();
        tc.setLoopRange ({ te::TimePosition::fromSeconds (4.0), te::TimePosition::fromSeconds (5.0) });
        tc.looping = true;
        tc.setPosition (te::TimePosition::fromSeconds (4.0));

        wait (300, [sp, report, command, wait, next]
        {
            command (CommandIDs::record);
            wait (1500, [sp, report, command, wait, next]
            {
                auto& t = sp->edit->getTransport();
                report->check (t.isRecording() && ! t.looping.get(), "Boucle de 1 s : l'enregistrement démarre quand même (sans la boucle)"_fr);
                if (sp->edit->getTransport().isRecording()) command (CommandIDs::record);
                wait (2000, next);
            });
        });
    });

    // 4. Enregistrer avec la boucle allumée (zone de 2 s) : 2 passages
    steps->list.push_back ([sp, report, command, wait] (std::function<void()> next)
    {
        if (EditHelpers::getWaveInputs (*sp->edit).isEmpty())
        {
            next();
            return;
        }

        auto& tc = sp->edit->getTransport();
        tc.setLoopRange ({ 0_tp, te::TimePosition::fromSeconds (2.0) });
        tc.looping = true;
        tc.setPosition (0_tp);

        wait (300, [sp, report, command, wait, next]
        {
            command (CommandIDs::record);
            wait (4500, [sp, report, command, wait, next]
            {
                report->check (sp->edit->getTransport().isRecording(), "Enregistrer en boucle : l'enregistrement est lancé"_fr);
                if (sp->edit->getTransport().isRecording()) command (CommandIDs::record);
                wait (2500, [sp, report, next]
                {
                    sp->edit->getTransport().looping = false;
                    auto lead = VocalSession::findTrack (*sp->edit, R::lead);
                    report->check (lead != nullptr && Lanes::getNumLanes (*lead) >= 2,
                                   "Enregistrer en boucle : les passages sont dans leurs couloirs ("_fr
                                     + (lead != nullptr ? laneNames (*lead).joinIntoString (", ") : juce::String()) + ")");
                    next();
                });
            });
        });
    });

    // 5. Rapport (avec le journal du transport)
    steps->list.push_back ([sp, report, outDir, onDone, tracer] (std::function<void()>)
    {
        if (sp != nullptr)
            sp->onMessageShown = nullptr;

        tracer->detach();
        report->info ("--- Journal du transport ---");

        for (auto& l : tracer->lines)
            report->info (l);

        auto text = report->lines.joinIntoString ("\n") + "\n\n" + (report->ok ? "DEVICETEST OK" : "DEVICETEST ECHEC") + "\n";
        outDir.getChildFile ("report-device.txt").replaceWithText (text);
        onDone (report->ok, text);
    });

    steps->run();
}

//==============================================================================
void MainComponent::runDiagnosticTest (const juce::File& outDir, std::function<void (bool, juce::String)> onDone)
{
    // Une session « à soi », ouverte avant le test
    outDir.deleteRecursively();
    VocalSession::Settings settings;
    settings.name = "Ma session";
    settings.vocalTemplate = true;

    if (! createSession (settings, outDir))
    {
        onDone (false, "DIAGNOSTICTEST ECHEC : session impossible a creer");
        return;
    }

    const auto mine = projectFile;
    auto sp = juce::Component::SafePointer<MainComponent> (this);

    startDeviceTestFromMenu ([sp, mine, onDone] (bool, juce::String report)
    {
        juce::Timer::callAfterDelay (1500, [sp, mine, onDone, report]
        {
            if (sp == nullptr)
                return;

            const bool back = sp->projectFile == mine && sp->edit != nullptr;
            const bool shown = juce::TopLevelWindow::getNumTopLevelWindows() > 1;
            const bool ok = back && shown;

            onDone (ok, report + "\n" + (back ? "[OK]    La session est rouverte" : "[ECHEC] La session n'est pas rouverte")
                          + "\n" + (shown ? "[OK]    Le rapport est affiche" : "[ECHEC] Le rapport n'est pas affiche")
                          + "\n" + (ok ? "DIAGNOSTICTEST OK" : "DIAGNOSTICTEST ECHEC"));
        });
    });
}
