// =============================================================================
//  Test automatique de la V6, étape 8 : l'export pro
//  Groupes et retours d'effet exportés seuls, pistes séparées remises en place entre deux rendus,
//  formats WAV / AIFF / FLAC, 44,1 à 96 kHz, mix sans les effets du Master, zones entre repères,
//  dossier à part, mesure des niveaux (LUFS, True Peak) et rapport d'export, fenêtre « Exporter ».
// =============================================================================

#include "SelfTestKit.h"
#include "Export.h"
#include "Markers.h"
#include "Tracks.h"
#include "Mixer.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace
{
    struct ProState
    {
        te::EditItemID a, b, group, fx, eq;
        te::EditItemID m1, m2;
        std::unique_ptr<Export::Job> job;
        Export::Result result;
        bool done = false;
    };

    struct FileInfo
    {
        bool ok = false;
        double sampleRate = 0.0;
        int bits = 0, channels = 0;
        juce::int64 length = 0;
        juce::String format;
    };

    FileInfo readFileInfo (const juce::File& f)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        FileInfo w;

        if (std::unique_ptr<juce::AudioFormatReader> r { fm.createReaderFor (f) })
        {
            w.ok = true;
            w.sampleRate = r->sampleRate;
            w.bits = (int) r->bitsPerSample;
            w.channels = (int) r->numChannels;
            w.length = r->lengthInSamples;
            w.format = r->getFormatName();
        }

        return w;
    }

    juce::String amp (double v)     { return juce::String (v, 3); }
}

void SelfTestKit::addExportProTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<ProState>();
    auto exportDir = outDir.getChildFile ("exports-pro");
    exportDir.deleteRecursively();

    auto find = [sp] (te::EditItemID id) { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), id) : nullptr; };

    /** Dans la copie exportée : seules les pistes du test jouent (le reste de la session est coupé). */
    auto onlyProTracks = [st] (te::Edit& copy)
    {
        for (auto t : te::getAudioTracks (copy))
            if (t->itemID != st->a && t->itemID != st->b && t->itemID != st->group && t->itemID != st->fx)
                t->setMute (true);

        // Sur le Master, seulement l'EQ du test (les effets laissés par les autres tests sont éteints)
        for (auto p : Mixer::getInserts (copy.getMasterPluginList()))
            if (p->itemID != st->eq)
                p->setEnabled (false);
    };

    /** Lance un export et attend la fin. */
    auto runExport = [sp, st] (Export::Options o, std::function<void()> then)
    {
        st->done = false;
        st->result = {};
        st->job = std::make_unique<Export::Job> (*sp->getEdit(), sp->getSessionFile(), o);
        st->job->start ([st] (const Export::Result& r) { st->result = r; st->done = true; });

        waitFor ([st] { return st->done; }, 90.0, [st, then] (bool) { st->job.reset(); then(); });
    };

    auto fileEnding = [st] (const juce::String& ending)
    {
        for (auto& f : st->result.files)
            if (f.getFileName().endsWith (ending))
                return f;

        return juce::File();
    };

    //==============================================================================
    // ep1) Deux pistes (330 Hz à 0,5 et 550 Hz à 0,25) dans un groupe à -6 dB, la première envoie à -6 dB vers une piste d'effet
    steps.push_back ([sp, st, check, find] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto toneA = folder.getChildFile ("Pro 330.wav");
        auto toneB = folder.getChildFile ("Pro 550.wav");
        writeTone (toneA, 330.0, 4.0, 0.5f);
        writeTone (toneB, 550.0, 4.0, 0.25f);

        auto add = [&edit] (Tracks::NewType type, const juce::String& name) -> te::AudioTrack*
        {
            Tracks::NewTracks o;
            o.type = type;
            o.name = name;
            o.inputName = "-";
            o.outputToMaster = true;
            auto created = Tracks::addTracks (edit, o, nullptr);
            return created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created[0]);
        };

        auto group = add (Tracks::NewType::group, "Groupe Pro");
        auto fx = add (Tracks::NewType::fx, "Effet Pro");
        auto a = add (Tracks::NewType::audioMono, "Pro A");
        auto b = add (Tracks::NewType::audioMono, "Pro B");

        if (group == nullptr || fx == nullptr || a == nullptr || b == nullptr)
        {
            check (false, "Étape 8 : les pistes du test se créent (deux pistes, un groupe, une piste d'effet)"_fr);
            next();
            return;
        }

        st->a = a->itemID;
        st->b = b->itemID;
        st->group = group->itemID;
        st->fx = fx->itemID;

        for (auto [t, f] : { std::pair<te::AudioTrack*, juce::File> { a, toneA }, { b, toneB } })
            if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
                Lanes::placeNewClip (*t, *c);

        Tracks::setOutput (*a, group);
        Tracks::setOutput (*b, group);
        Tracks::setOutput (*group, nullptr);
        Tracks::setOutput (*fx, nullptr);
        b->getVolumePlugin()->setVolumeDb (-6.0f);
        group->getVolumePlugin()->setVolumeDb (-6.0f);

        // L'effet de la piste d'effet : aucun (son retour = exactement ce qu'on lui envoie)
        for (auto p : Mixer::getInserts (fx->pluginList))
            p->deleteFromParent();

        const int bus = Tracks::getFxBus (*fx);
        Tracks::setSendDb (*a, bus, -6.0f);

        // Sur le Master : DOC ART EQ, sortie à -12 dB (pour le mix avec ou sans les effets du Master)
        auto eq = edit.getPluginCache().createNewPlugin (FxEqPlugin::xmlTypeName, {});

        if (auto* native = dynamic_cast<NativePlugin*> (eq.get()))
        {
            Mixer::insertAt (edit.getMasterPluginList(), eq, 0);
            native->getParameterById ("out")->setParameter (-12.0f, juce::sendNotificationSync);
            st->eq = eq->itemID;
        }

        // Deux repères : à 1 s et à 2,5 s
        if (auto m = Markers::add (edit, te::TimePosition::fromSeconds (1.0), "Couplet"))
            st->m1 = m->itemID;

        if (auto m = Markers::add (edit, te::TimePosition::fromSeconds (2.5), "Refrain"))
            st->m2 = m->itemID;

        edit.getTransport().setLoopRange ({ te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (3.0) });

        const auto candidates = Export::getStemCandidates (edit);
        check (bus >= 0 && a->getOutput().getDestinationTrack() == group && Tracks::getSendDb (*a, bus) > -6.5f && st->eq.isValid()
                 && st->m1.isValid() && st->m2.isValid(),
               "Étape 8 : « Pro A » (330 Hz) et « Pro B » (550 Hz, -6 dB) vont dans « Groupe Pro » (-6 dB) ; « Pro A » envoie à -6 dB vers « Effet Pro » ; DOC ART EQ à -12 dB sur le Master ; deux repères"_fr);

        check (candidates.contains (group) && candidates.contains (fx) && candidates.contains (a)
                 && Export::getStemKind (*group) == Export::StemKind::group && Export::getStemKind (*fx) == Export::StemKind::fxReturn
                 && Export::getStemLabel (*group) == "Groupe Pro (groupe)" && Export::getStemLabel (*fx) == "Effet Pro (retour d'effet)",
               "Proposés pour l'export séparé : les pistes, le groupe (« "_fr + Export::getStemLabel (*group) + " ») et le retour d'effet (« "_fr
                 + Export::getStemLabel (*fx) + " »)"_fr);

        auto plan = Export::planStem (*fx);
        check (plan.tracksToDo.size() == 2 && plan.tracksToDo.contains (fx) && plan.tracksToDo.contains (group)
                 && plan.silenced.size() == 1 && plan.silenced.getFirst() == group,
               "Retour d'effet seul : on rend « Effet Pro » et le groupe d'où part l'envoi, dont le son direct est coupé"_fr);

        juce::ignoreUnused (find);
        next();
    });

    //==============================================================================
    // ep2) Une piste, son groupe et le retour d'effet exportés seuls, dans le même export
    steps.push_back ([sp, st, check, find, runExport, fileEnding, onlyProTracks, exportDir] (std::function<void()> next)
    {
        Export::Options o;
        o.mix = false;
        o.stems = true;
        o.stemTracks = { st->a, st->group, st->fx };
        o.range = Export::Range::loop;
        o.folder = exportDir;
        o.baseName = "Stems";
        o.writeReport = false;
        o.prepareCopy = onlyProTracks;

        runExport (o, [sp, st, check, find, fileEnding, next]
        {
            auto& engine = sp->getEdit()->engine;
            auto fa = fileEnding ("Pro A.wav"), fg = fileEnding ("Groupe Pro.wav"), ff = fileEnding ("Effet Pro.wav");
            check (st->result.ok && fa.existsAsFile() && fg.existsAsFile() && ff.existsAsFile(),
                   "Export séparé : la piste, le groupe et le retour d'effet ("_fr + juce::String (st->result.files.size()) + " fichiers)");

            const double a330 = toneAmplitude (engine, fa, 330.0, 0.2, 1.8), a550 = toneAmplitude (engine, fa, 550.0, 0.2, 1.8);
            check (std::abs (a330 - 0.5) < 0.03 && a550 < 0.01,
                   "« Pro A » seule : son 330 Hz à 0,5 (sans le groupe) : "_fr + amp (a330) + ", rien de « Pro B » : "_fr + amp (a550));

            const double g330 = toneAmplitude (engine, fg, 330.0, 0.2, 1.8), g550 = toneAmplitude (engine, fg, 550.0, 0.2, 1.8);
            check (std::abs (g330 - 0.25) < 0.02 && std::abs (g550 - 0.0627) < 0.01,
                   "Le groupe seul : les deux pistes passées par son volume (-6 dB) : 330 Hz "_fr + amp (g330) + " (0,25 attendu), 550 Hz "
                     + amp (g550) + " (0,063 attendu) ; « Pro A » y est bien revenue après son propre rendu"_fr);

            const double f330 = toneAmplitude (engine, ff, 330.0, 0.2, 1.8), f550 = toneAmplitude (engine, ff, 550.0, 0.2, 1.8);
            check (std::abs (f330 - 0.25) < 0.02 && f550 < 0.005,
                   "Le retour d'effet seul : seulement ce qui lui est envoyé (330 Hz à "_fr + amp (f330) + ", envoi à -6 dB), sans le son direct du groupe (550 Hz : "_fr
                     + amp (f550) + ")");

            auto a = find (st->a);
            auto g = find (st->group);
            auto fx = find (st->fx);
            check (a != nullptr && g != nullptr && fx != nullptr && a->getOutput().getDestinationTrack() == g && g->getOutput().getDestinationTrack() == nullptr
                     && ! g->getOutput().outputsToNone() && ! a->isMuted (false) && ! g->isMuted (false),
                   "La session ouverte n'a pas bougé : « Pro A » va toujours dans le groupe, le groupe au Master"_fr);
            next();
        });
    });

    //==============================================================================
    // ep3) Le groupe « sec » : le son des clips, sans aucun effet ni volume
    steps.push_back ([sp, st, check, runExport, fileEnding, onlyProTracks, exportDir] (std::function<void()> next)
    {
        Export::Options o;
        o.mix = false;
        o.stems = true;
        o.stemTracks = { st->group, st->fx };
        o.stemMode = Export::StemMode::dry;
        o.range = Export::Range::loop;
        o.folder = exportDir;
        o.baseName = "Sec";
        o.writeReport = false;
        o.prepareCopy = onlyProTracks;

        runExport (o, [sp, st, check, fileEnding, next]
        {
            auto& engine = sp->getEdit()->engine;
            auto fg = fileEnding ("Groupe Pro.wav"), ff = fileEnding ("Effet Pro.wav");
            const double g330 = toneAmplitude (engine, fg, 330.0, 0.2, 1.8), g550 = toneAmplitude (engine, fg, 550.0, 0.2, 1.8);
            check (st->result.ok && std::abs (g330 - 0.5) < 0.03 && std::abs (g550 - 0.25) < 0.02,
                   "Le groupe sec : les clips tels quels (330 Hz "_fr + amp (g330) + ", 550 Hz " + amp (g550) + ")");

            const double f330 = toneAmplitude (engine, ff, 330.0, 0.2, 1.8);
            check (std::abs (f330 - 0.25) < 0.02, "Le retour d'effet garde son effet même en « sèches » (330 Hz "_fr + amp (f330) + ")");
            next();
        });
    });

    //==============================================================================
    // ep4) Les formats : AIFF 24 bits, FLAC 16 bits 44,1 kHz, WAV 96 kHz ; le même son dans chacun
    steps.push_back ([sp, st, check, runExport, onlyProTracks, exportDir] (std::function<void()> next)
    {
        auto results = std::make_shared<juce::Array<juce::File>>();

        auto runFormat = std::make_shared<std::function<void (int)>>();
        *runFormat = [sp, st, check, runExport, onlyProTracks, exportDir, results, runFormat, next] (int i)
        {
            if (i >= 3)
            {
                auto& engine = sp->getEdit()->engine;
                const auto aiff = readFileInfo ((*results)[0]), flac = readFileInfo ((*results)[1]), wav96 = readFileInfo ((*results)[2]);

                check (aiff.ok && (*results)[0].hasFileExtension ("aif") && aiff.format.containsIgnoreCase ("AIFF") && aiff.bits == 24 && aiff.sampleRate == 48000.0
                         && std::abs (aiff.length - 96000) < 1100,
                       "AIFF : « "_fr + (*results)[0].getFileName() + " », "_fr + aiff.format + ", " + juce::String (aiff.bits) + " bits, "
                         + juce::String (aiff.sampleRate / 1000.0, 1) + " kHz, " + juce::String ((double) aiff.length / juce::jmax (1.0, aiff.sampleRate), 2) + " s");

                check (flac.ok && (*results)[1].hasFileExtension ("flac") && flac.format.containsIgnoreCase ("FLAC") && flac.bits == 16 && flac.sampleRate == 44100.0
                         && std::abs ((double) flac.length / 44100.0 - 2.0) < 0.02 && (*results)[1].getSize() < (*results)[0].getSize(),
                       "FLAC : « "_fr + (*results)[1].getFileName() + " », 16 bits, 44,1 kHz, "_fr
                         + juce::String ((*results)[1].getSize() / 1024) + " Ko (AIFF : " + juce::String ((*results)[0].getSize() / 1024) + " Ko)");

                const double f96 = frequencyBetween (engine, (*results)[2], 0.2, 1.8);
                check (wav96.ok && wav96.sampleRate == 96000.0 && wav96.bits == 24 && std::abs (wav96.length - 192000) < 2200 && std::abs (f96 - 330.0) < 12.0,
                       "WAV 96 kHz : vrai rendu à 96 kHz ("_fr + juce::String (wav96.length) + " échantillons pour 2 s, son à "_fr + juce::String (f96, 0) + " Hz)");

                const double s1 = toneAmplitude (engine, (*results)[0], 550.0, 0.2, 1.8);
                const double s2 = toneAmplitude (engine, (*results)[1], 550.0, 0.2, 1.8);
                const double s3 = toneAmplitude (engine, (*results)[2], 550.0, 0.2, 1.8);
                check (s1 > 0.01 && std::abs (s1 - s2) < 0.003 && std::abs (s1 - s3) < 0.003,
                       "Le même son dans les trois formats (550 Hz : "_fr + amp (s1) + " / " + amp (s2) + " / " + amp (s3) + ")");
                next();
                return;
            }

            Export::Options o;
            o.mix = true;
            o.range = Export::Range::loop;
            o.folder = exportDir;
            o.writeReport = false;
            o.prepareCopy = onlyProTracks;
            o.fileType = i == 0 ? Export::FileType::aiff : i == 1 ? Export::FileType::flac : Export::FileType::wav;
            o.bitDepth = i == 1 ? 16 : 24;
            o.sampleRate = i == 0 ? 48000.0 : i == 1 ? 44100.0 : 96000.0;
            o.baseName = i == 0 ? "Format AIFF" : i == 1 ? "Format FLAC" : "Format 96k";

            runExport (o, [st, results, runFormat, i]
            {
                results->add (st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst());
                (*runFormat) (i + 1);
            });
        };

        // Le 32 bits flottant n'existe qu'en WAV : demandé en FLAC, l'export passe en 24 bits
        check (Export::getBitDepths (Export::FileType::flac) == juce::Array<int> { 16, 24 } && Export::getBitDepths (Export::FileType::wav).contains (32)
                 && Export::getSampleRates() == juce::Array<int> { 44100, 48000, 88200, 96000 },
               "Formats proposés : WAV (16, 24, 32 bits flottant), AIFF et FLAC (16, 24 bits) ; 44,1 / 48 / 88,2 / 96 kHz"_fr);

        (*runFormat) (0);
    });

    //==============================================================================
    // ep5) Le mix avec et sans les effets du Master
    steps.push_back ([sp, st, check, runExport, onlyProTracks, exportDir] (std::function<void()> next)
    {
        auto withMaster = std::make_shared<juce::File>();

        Export::Options o;
        o.mix = true;
        o.range = Export::Range::loop;
        o.folder = exportDir;
        o.writeReport = false;
        o.prepareCopy = onlyProTracks;
        o.baseName = "Avec Master";

        runExport (o, [sp, st, check, runExport, onlyProTracks, exportDir, withMaster, next]
        {
            *withMaster = st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst();

            Export::Options o2;
            o2.mix = true;
            o2.mixMasterEffects = false;
            o2.range = Export::Range::loop;
            o2.folder = exportDir;
            o2.writeReport = false;
            o2.prepareCopy = onlyProTracks;
            o2.baseName = "Sans Master";

            runExport (o2, [sp, st, check, withMaster, next]
            {
                auto& engine = sp->getEdit()->engine;
                auto without = st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst();
                const double w = toneAmplitude (engine, *withMaster, 550.0, 0.2, 1.8);
                const double n = toneAmplitude (engine, without, 550.0, 0.2, 1.8);
                const double ratioDb = w > 0.0 && n > 0.0 ? 20.0 * std::log10 (w / n) : 0.0;

                check (st->result.ok && std::abs (ratioDb + 12.0) < 0.5,
                       "Mix sans les effets du Master : l'EQ du Master (-12 dB) n'y est plus (écart "_fr + juce::String (ratioDb, 1) + " dB entre les deux mix)");

                bool eqStillOn = false;

                for (auto p : sp->getEdit()->getMasterPluginList())
                    if (p->itemID == st->eq)
                        eqStillOn = p->isEnabled();

                check (eqStillOn, "La session garde l'EQ du Master allumé (l'export ne l'éteint que dans sa copie)"_fr);
                next();
            });
        });
    });

    //==============================================================================
    // ep6) Les zones entre repères
    steps.push_back ([sp, st, check, runExport, onlyProTracks, exportDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        Export::Options o;
        o.mix = true;
        o.range = Export::Range::markers;
        o.markerFrom = st->m1;
        o.markerTo = st->m2;
        o.folder = exportDir;
        o.writeReport = false;
        o.prepareCopy = onlyProTracks;
        o.baseName = "Repères"_fr;

        const auto r = Export::getRange (edit, o);
        auto toEnd = o;
        toEnd.markerFrom = st->m2;
        toEnd.markerTo = {};
        const auto r2 = Export::getRange (edit, toEnd);

        check (std::abs (r.getStart().inSeconds() - 1.0) < 0.001 && std::abs (r.getEnd().inSeconds() - 2.5) < 0.001
                 && std::abs (r2.getStart().inSeconds() - 2.5) < 0.001 && r2.getEnd().inSeconds() > 4.0,
               "Zones « du repère Couplet au repère Refrain » (1 à 2,5 s) et « du repère Refrain à la fin » (jusqu'à "_fr
                 + juce::String (r2.getEnd().inSeconds(), 1) + " s, queue des effets comprise)");

        runExport (o, [sp, st, check, next]
        {
            auto f = st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst();
            const auto w = readFileInfo (f);
            check (st->result.ok && w.ok && std::abs ((double) w.length / w.sampleRate - 1.5) < 0.01,
                   "Export entre deux repères : "_fr + juce::String ((double) w.length / juce::jmax (1.0, w.sampleRate), 3) + " s (1,5 attendu)");
            next();
        });
    });

    //==============================================================================
    // ep7) Un dossier à part, la mesure des niveaux et le rapport d'export
    steps.push_back ([sp, st, check, runExport, onlyProTracks, exportDir] (std::function<void()> next)
    {
        Export::Options o;
        o.mix = true;
        o.stems = true;
        o.stemTracks = { st->group, st->fx };
        o.range = Export::Range::loop;
        o.folder = exportDir;
        o.ownFolder = true;
        o.writeReport = true;
        o.prepareCopy = onlyProTracks;
        o.baseName = "Ma chanson";

        runExport (o, [sp, st, check, next]
        {
            const auto& r = st->result;
            const auto today = juce::Time::getCurrentTime().formatted ("%Y-%m-%d");
            const bool inOwnFolder = r.folder.getParentDirectory().getFileName() == "exports-pro"
                                     && r.folder.getFileName().startsWith ("Ma chanson - " + today);
            bool allInside = r.files.size() == 3;

            for (auto& f : r.files)
                allInside = allInside && f.getParentDirectory() == r.folder;

            check (r.ok && inOwnFolder && allInside, "Dossier à part : « "_fr + r.folder.getFileName() + " », les 3 fichiers dedans"_fr);

            const auto measured = Loudness::analyseFile (r.files.isEmpty() ? juce::File() : r.files.getFirst());
            check (r.mixLevel.ok && measured.ok && std::abs (r.mixLevel.integrated - measured.integrated) < 0.05f
                     && r.mixLevel.truePeak >= r.mixLevel.samplePeak - 0.05f && r.summary.contains ("LUFS") && r.summary.contains ("dBTP"),
                   "Le mix est mesuré après l'export : « "_fr + r.summary + " »"_fr);

            const auto text = r.report.loadFileAsString();
            check (r.report.existsAsFile() && r.report.getParentDirectory() == r.folder && text.contains ("Format : WAV 24 bits, 48 kHz")
                     && text.contains ("Ma chanson - Mix.wav : le mix, avec les effets du Master") && text.contains ("Ma chanson - Groupe Pro.wav : groupe, avec ses effets")
                     && text.contains ("Ma chanson - Effet Pro.wav : retour d'effet") && text.contains ("LUFS (intégré)"_fr) && text.contains ("dBTP"),
                   "Le rapport d'export : « "_fr + r.report.getFileName() + " », avec le format, chaque fichier, ce qu'il contient et ses niveaux"_fr);
            next();
        });
    });

    //==============================================================================
    // ep8) La fenêtre « Exporter » : formats, groupes et retours d'effet, zones entre repères, tout cocher
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        sp->getCommandManager().invokeDirectly (CommandIDs::exportAudio, false);

        juce::Timer::callAfterDelay (500, [sp, st, check, outDir, next]
        {
            auto* panel = sp->getExportPanel();

            if (panel == nullptr)
            {
                check (false, "Cmd+E : la fenêtre « Exporter » s'ouvre"_fr);
                next();
                return;
            }

            auto& type = panel->getTypeBox();
            auto& bits = panel->getFormatBox();
            auto& rates = panel->getRateBox();
            check (type.getNumItems() == 4 && rates.getNumItems() == 4 && rates.indexOfItemId (96000) >= 0 && bits.indexOfItemId (32) >= 0,
                   "Fenêtre : WAV, MP3, AIFF, FLAC ; 44,1 à 96 kHz ; le 32 bits flottant en WAV"_fr);

            type.setSelectedId ((int) Export::FileType::flac + 1, juce::sendNotificationSync);
            check (bits.indexOfItemId (32) < 0 && bits.getNumItems() == 2, "En FLAC, le 32 bits flottant disparaît (16 ou 24 bits)"_fr);

            int markerItems = 0;

            for (int i = 0; i < panel->getRangeBox().getNumItems(); ++i)
                if (panel->getRangeBox().getItemId (i) >= 1000)
                    ++markerItems;

            check (markerItems == 2, "Zones : « du repère Couplet au repère Refrain » et « du repère Refrain à la fin »"_fr);

            panel->getRangeBox().setSelectedId (1000, juce::sendNotificationSync);
            bits.setSelectedId (24, juce::sendNotificationSync);
            panel->getAllStemsButton().onClick();
            panel->getMixMasterBox().setSelectedId (2, juce::sendNotificationSync);
            panel->getOwnFolderToggle().setToggleState (true, juce::sendNotificationSync);

            const auto o = panel->getOptions();
            check (o.stems && o.stemTracks.size() == panel->getNumStemChoices() && o.stemTracks.contains (st->group) && o.stemTracks.contains (st->fx)
                     && o.fileType == Export::FileType::flac && o.bitDepth == 24 && o.range == Export::Range::markers && o.markerFrom == st->m1
                     && o.markerTo == st->m2 && ! o.mixMasterEffects && o.ownFolder && o.writeReport,
                   "« Tout » coche les "_fr + juce::String (o.stemTracks.size()) + " pistes, groupes et retours d'effet ; les choix de la fenêtre arrivent dans l'export"_fr);

            check (saveSnapshot (*panel, outDir.getChildFile ("capture-export-pro.png")), "Capture de la fenêtre Exporter (capture-export-pro.png)"_fr);

            if (auto* dw = panel->findParentComponentOfClass<juce::DialogWindow>())
                dw->exitModalState (0);

            juce::Timer::callAfterDelay (300, next);
        });
    });

    juce::ignoreUnused (info);
}
