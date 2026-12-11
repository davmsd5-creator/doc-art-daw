// =============================================================================
//  Test automatique de l'étape 7 : exporter
//  Zones (tout, boucle, section), mix et pistes séparées (avec effets, sèches),
//  formats (16 / 24 bits, 44,1 / 48 kHz), normaliser, noms de fichiers,
//  session ouverte jamais modifiée, fenêtre « Exporter » (Cmd+E).
// =============================================================================

#include "SelfTestKit.h"
#include "Export.h"

using namespace SelfTestKit;

namespace
{
    struct ExportTestState
    {
        te::EditItemID trackID;
        std::unique_ptr<Export::Job> job;
        Export::Result result;
        bool done = false;
    };

    struct WavInfo
    {
        bool ok = false;
        double sampleRate = 0.0;
        int bits = 0, channels = 0;
        juce::int64 length = 0;
    };

    WavInfo readInfo (te::Engine& engine, const juce::File& f)
    {
        WavInfo w;
        std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

        if (r != nullptr)
        {
            w.ok = true;
            w.sampleRate = r->sampleRate;
            w.bits = (int) r->bitsPerSample;
            w.channels = (int) r->numChannels;
            w.length = r->lengthInSamples;
        }

        return w;
    }

    /** Attend qu'une condition soit vraie (au plus `timeoutMs`), puis continue. */
    void waitFor (std::function<bool()> condition, int timeoutMs, std::function<void (bool)> then)
    {
        if (condition() || timeoutMs <= 0)
        {
            then (condition());
            return;
        }

        juce::Timer::callAfterDelay (100, [condition, timeoutMs, then] { waitFor (condition, timeoutMs - 100, then); });
    }
}

void SelfTestKit::addExportTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<ExportTestState>();
    auto exportDir = outDir.getChildFile ("exports");
    exportDir.deleteRecursively();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };
    auto level = [] (float v) { return juce::String (v, 3); };

    /** Lance un export et attend la fin. */
    auto runExport = [sp, st] (Export::Options o, std::function<void()> then)
    {
        st->done = false;
        st->job = std::make_unique<Export::Job> (*sp->getEdit(), sp->getSessionFile(), o);
        st->job->start ([st] (const Export::Result& r) { st->result = r; st->done = true; });

        waitFor ([st] { return st->done; }, 60000, [st, then] (bool) { st->job.reset(); then(); });
    };

    auto fileNamed = [st] (const juce::String& name)
    {
        for (auto& f : st->result.files)
            if (f.getFileName() == name)
                return f;

        return juce::File();
    };

    //==============================================================================
    // x1) Une piste « Export » (330 Hz, crête 0,5) qui va dans le Bus Voix, fader à -6 dB ; les zones
    steps.push_back ([sp, st, check, track] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto tone = sp->getSessionFile().getParentDirectory().getChildFile ("Export 330.wav");
        writeTone (tone, 330.0, 4.0, 0.5f);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Export";
        o.inputName = "-";
        auto bus = VocalSession::findTrack (edit, VocalSession::Role::bus);

        if (bus != nullptr)
            o.outputTrack = bus->itemID;

        auto created = Tracks::addTracks (edit, o, nullptr);

        if (! created.isEmpty())
        {
            st->trackID = created[0]->itemID;

            if (auto t = dynamic_cast<te::AudioTrack*> (created[0]))
            {
                if (auto c = EditHelpers::insertAudioFile (*t, tone, 0_tp))
                    Lanes::placeNewClip (*t, *c);

                Tracks::setOutput (*t, bus);
                t->getVolumePlugin()->setVolumeDb (-6.0f);
            }
        }

        check (track() != nullptr && track()->getOutput().getDestinationTrack() == bus,
               "Étape 7 : piste « Export » ajoutée, elle va dans le Bus Voix (fader à -6 dB)"_fr);

        Export::Options w;
        double end = 0.0;

        for (auto t : te::getAudioTracks (edit))
            for (auto c : t->getClips())
                if (! c->isMuted())
                    end = juce::jmax (end, c->getPosition().getEnd().inSeconds());

        auto whole = Export::getRange (edit, w);
        check (whole.getStart() == 0_tp && std::abs (whole.getEnd().inSeconds() - (end + 2.0)) < 0.01,
               "Zone « tout le morceau » : du début à la fin du dernier son, plus 2 s ("_fr + Export::describeRange (edit, w) + ")");

        edit.getTransport().setLoopRange ({ te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (3.0) });
        w.range = Export::Range::loop;
        auto loop = Export::getRange (edit, w);
        check (std::abs (loop.getStart().inSeconds() - 1.0) < 0.001 && std::abs (loop.getEnd().inSeconds() - 3.0) < 0.001,
               "Zone « la boucle » : de 1 s à 3 s"_fr);

        auto intro = Sections::getAt (edit, 0_tp);
        w.range = Export::Range::section;
        w.section = intro != nullptr ? intro->itemID : te::EditItemID();
        check (intro != nullptr && Export::getRange (edit, w) == intro->getEditTimeRange(), "Zone « une section » : l'Intro"_fr);
        next();
    });

    // x2) Mix + piste séparée avec effets (boucle de 1 à 3 s, WAV 24 bits, 48 kHz)
    steps.push_back ([sp, st, check, track, runExport, fileNamed, level, exportDir] (std::function<void()> next)
    {
        track()->setSolo (true);   // le mix : seulement la piste Export (par le Bus Voix)

        Export::Options o;
        o.mix = true;
        o.stems = true;
        o.stemTracks = { st->trackID };
        o.range = Export::Range::loop;
        o.bitDepth = 24;
        o.sampleRate = 48000.0;
        o.folder = exportDir;
        o.baseName = "Test";

        runExport (o, [sp, st, check, track, fileNamed, level, next]
        {
            track()->setSolo (false);
            auto& engine = sp->getEngine();
            auto mix = fileNamed ("Test - Mix.wav"), stem = fileNamed ("Test - Export.wav");
            auto mi = readInfo (engine, mix), si = readInfo (engine, stem);

            check (st->result.ok && mix.existsAsFile() && stem.existsAsFile(),
                   "Export : « Test - Mix.wav » et « Test - Export.wav » écrits"_fr + (st->result.error.isNotEmpty() ? " (" + st->result.error + ")" : juce::String()));
            check (mi.ok && mi.sampleRate == 48000.0 && mi.bits == 24 && mi.channels == 2 && std::abs (mi.length - 96000) < 1100,
                   "Format du mix : 48 kHz, 24 bits, stéréo, 2 s ("_fr + juce::String (mi.sampleRate) + " Hz, " + juce::String (mi.bits) + " bits, "
                     + juce::String (mi.length) + " échantillons)"_fr);

            const float mixPeak = peakBetween (engine, mix, 0.2, 1.8), stemPeak = peakBetween (engine, stem, 0.2, 1.8);
            check (std::abs (mixPeak - 0.25f) < 0.02f && std::abs (frequencyBetween (engine, mix, 0.2, 1.8) - 330.0) < 12.0,
                   "Mix : la piste passe par le Bus Voix, fader à -6 dB (crête "_fr + level (mixPeak) + ", 330 Hz)");
            check (si.ok && std::abs (stemPeak - 0.25f) < 0.02f,
                   "Piste séparée avec effets : son fader compte, même si elle va dans un groupe (crête "_fr + level (stemPeak) + ")");
            next();
        });
    });

    // x3) Piste séparée sèche (sans effets ni fader), coupée dans la session : elle est quand même exportée
    steps.push_back ([sp, st, check, track, runExport, fileNamed, level, exportDir] (std::function<void()> next)
    {
        track()->setMute (true);

        Export::Options o;
        o.mix = false;
        o.stems = true;
        o.stemTracks = { st->trackID };
        o.stemMode = Export::StemMode::dry;
        o.range = Export::Range::loop;
        o.folder = exportDir;
        o.baseName = "Test";

        runExport (o, [sp, st, check, track, fileNamed, level, next]
        {
            auto& engine = sp->getEngine();
            auto stem = fileNamed ("Test - Export 2.wav");
            auto si = readInfo (engine, stem);
            const float p = peakBetween (engine, stem, 0.2, 1.8);

            check (st->result.ok && stem.existsAsFile(), "Deuxième export : nouveau nom « Test - Export 2.wav », le premier n'est pas écrasé"_fr);
            check (si.ok && si.channels == 1 && std::abs (p - 0.5f) < 0.02f,
                   "Piste séparée sèche : le son du clip seul, en mono (crête "_fr + level (p) + ", " + juce::String (si.channels) + " canal)");
            check (track()->isMuted (false) && track()->getOutput().getDestinationTrack() != nullptr,
                   "La session ouverte n'a pas changé (piste toujours coupée, toujours vers le Bus Voix)"_fr);
            track()->setMute (false);
            next();
        });
    });

    // x4) Mix normalisé, WAV 16 bits, 44,1 kHz, sur une section
    steps.push_back ([sp, st, check, track, runExport, fileNamed, level, exportDir] (std::function<void()> next)
    {
        track()->setSolo (true);
        auto& edit = *sp->getEdit();
        auto intro = Sections::getAt (edit, 0_tp);

        Export::Options o;
        o.mix = true;
        o.range = Export::Range::section;
        o.section = intro != nullptr ? intro->itemID : te::EditItemID();
        o.bitDepth = 16;
        o.sampleRate = 44100.0;
        o.normaliseMix = true;
        o.folder = exportDir;
        o.baseName = "Normalise";
        const double expected = intro != nullptr ? intro->getEditTimeRange().getLength().inSeconds() : 0.0;

        runExport (o, [sp, st, check, track, fileNamed, level, expected, next]
        {
            track()->setSolo (false);
            auto& engine = sp->getEngine();
            auto mix = fileNamed ("Normalise - Mix.wav");
            auto mi = readInfo (engine, mix);
            const float p = peakBetween (engine, mix, 0.0, 4.0);

            check (mi.ok && mi.bits == 16 && mi.sampleRate == 44100.0 && std::abs ((double) mi.length / 44100.0 - expected) < 0.03,
                   "Mix de la section Intro en 16 bits, 44,1 kHz ("_fr + juce::String ((double) mi.length / 44100.0, 2) + " s)");
            check (std::abs (p - 0.891f) < 0.02f, "Mix normalisé : crête à -1 dB ("_fr + level (p) + ")");
            next();
        });
    });

    // x5) La fenêtre « Exporter » (Cmd+E) : choix de départ, puis export par le bouton
    steps.push_back ([sp, check, outDir] (std::function<void()> next)
    {
        sp->getCommandManager().invokeDirectly (CommandIDs::exportAudio, false);

        juce::Timer::callAfterDelay (500, [sp, check, outDir, next]
        {
            auto* panel = sp->getExportPanel();
            check (panel != nullptr && panel->isShowing(), "Cmd+E : la fenêtre « Exporter » s'ouvre"_fr);

            if (panel == nullptr)
            {
                next();
                return;
            }

            auto o = panel->getOptions();
            auto lead = VocalSession::findTrack (*sp->getEdit(), VocalSession::Role::lead);
            check (o.stemTracks.contains (lead->itemID) && o.folder.getFileName() == "Exports" && o.baseName == sp->getSessionFile().getFileNameWithoutExtension(),
                   "Au départ : les voix cochées, dossier « Exports » de la session, nom de la session"_fr);

            check (saveSnapshot (*panel, outDir.getChildFile ("capture-export.png")), "Capture de la fenêtre Exporter (capture-export.png)"_fr);

            for (auto t : Export::getStemCandidates (*sp->getEdit()))
                panel->setStemChecked (*t, t->getName() == "Export");

            panel->getMixToggle().setToggleState (true, juce::sendNotificationSync);
            panel->getStemsToggle().setToggleState (true, juce::sendNotificationSync);
            panel->getRangeBox().setSelectedId (2, juce::sendNotificationSync);
            panel->getNormaliseToggle().setToggleState (false, juce::sendNotificationSync);
            panel->setFolder (outDir.getChildFile ("exports-fenetre"));
            panel->setBaseName ("Fenetre");

            auto finished = std::make_shared<bool> (false);
            panel->onFinished = [finished] (const Export::Result&) { *finished = true; };
            panel->startExport();

            waitFor ([finished] { return *finished; }, 60000, [sp, check, next] (bool)
            {
                auto* p = sp->getExportPanel();
                const auto& r = p->getLastResult();
                check (r.ok && r.files.size() == 2 && r.files[0].getFileName() == "Fenetre - Mix.wav" && r.files[1].getFileName() == "Fenetre - Export.wav",
                       "Bouton « Exporter » : le mix et la piste cochée ("_fr + juce::String (r.files.size()) + " fichiers)");

                if (auto* dw = p->findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState (0);

                juce::Timer::callAfterDelay (300, [sp, check, next]
                {
                    check (sp->getExportPanel() == nullptr, "Fermer : la fenêtre se ferme"_fr);
                    next();
                });
            });
        });
    });
}
