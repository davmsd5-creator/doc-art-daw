#include "Export.h"
#include "Master.h"
#include "Dialogs.h"
#include "Markers.h"
#include "Mixer.h"

namespace Export
{

static te::TimePosition at (double s)      { return te::TimePosition::fromSeconds (juce::jmax (0.0, s)); }

//==============================================================================
juce::String getFileTypeName (FileType t)
{
    switch (t)
    {
        case FileType::aiff:    return "AIFF";
        case FileType::flac:    return "FLAC";
        case FileType::wav:
        default:                return "WAV";
    }
}

juce::String getExtension (FileType t)
{
    switch (t)
    {
        case FileType::aiff:    return ".aif";
        case FileType::flac:    return ".flac";
        case FileType::wav:
        default:                return ".wav";
    }
}

juce::Array<int> getBitDepths (FileType t)
{
    if (t == FileType::wav)
        return { 16, 24, 32 };

    return { 16, 24 };      // l'AIFF et le FLAC n'ont pas de 32 bits flottant
}

juce::Array<int> getSampleRates()
{
    return { 44100, 48000, 88200, 96000 };
}

static juce::String rateText (double rate)
{
    const auto khz = rate / 1000.0;
    return (std::abs (khz - std::round (khz)) < 0.01 ? juce::String ((int) std::round (khz)) : juce::String (khz, 1).replace (".", ",")) + " kHz";
}

static juce::String bitsText (int bits)
{
    return bits >= 32 ? juce::String ("32 bits flottant") : juce::String (bits) + " bits";
}

juce::String describeFormat (const Options& o)
{
    return getFileTypeName (o.fileType) + " " + bitsText (o.bitDepth) + ", " + rateText (o.sampleRate);
}

static double getSongEnd (te::Edit& edit)
{
    // Jusqu'à la fin du dernier son joué (les prises non gardées ne comptent pas)
    double end = 0.0;

    for (auto t : te::getAudioTracks (edit))
        for (auto c : t->getClips())
            if (! c->isMuted())
                end = juce::jmax (end, c->getPosition().getEnd().inSeconds());

    return end;
}

static te::MarkerClip* findMarker (te::Edit& edit, te::EditItemID id)
{
    if (! id.isValid())
        return nullptr;

    for (auto m : Markers::getAll (edit))
        if (m->itemID == id)
            return m;

    return nullptr;
}

te::TimeRange getRange (te::Edit& edit, const Options& o)
{
    switch (o.range)
    {
        case Range::loop:
        {
            auto r = edit.getTransport().getLoopRange();
            return r.getLength().inSeconds() >= 0.1 ? r : te::TimeRange();
        }

        case Range::section:
        {
            for (auto s : Sections::getAll (edit))
                if (s->itemID == o.section)
                    return s->getEditTimeRange();

            return {};
        }

        case Range::markers:
        {
            // D'un repère au suivant choisi (ou jusqu'à la fin du morceau, queue des effets comprise)
            auto from = findMarker (edit, o.markerFrom);

            if (from == nullptr)
                return {};

            const double start = Markers::getTime (*from).inSeconds();
            double end = 0.0;

            if (auto to = findMarker (edit, o.markerTo))
                end = Markers::getTime (*to).inSeconds();
            else if (getSongEnd (edit) > 0.0)
                end = getSongEnd (edit) + juce::jmax (0.0, o.tailSeconds);

            return end - start >= 0.05 ? te::TimeRange (at (start), at (end)) : te::TimeRange();
        }

        case Range::wholeSong:
        default:
        {
            const double end = getSongEnd (edit);

            if (end <= 0.0)
                return {};

            return { 0_tp, at (end + juce::jmax (0.0, o.tailSeconds)) };
        }
    }
}

juce::String describeRange (te::Edit& edit, const Options& o)
{
    auto r = getRange (edit, o);

    if (r.getLength().inSeconds() <= 0.0)
        return o.range == Range::loop ? "pas de boucle" : "rien à exporter"_fr;

    const int b1 = Sections::barOf (edit, r.getStart());
    const int b2 = Sections::barOf (edit, at (r.getEnd().inSeconds() - 0.01));
    return "mesures "_fr + juce::String (b1) + " à "_fr + juce::String (b2) + " (" + EditHelpers::formatTime (r.getLength().inSeconds(), false) + ")";
}

//==============================================================================
static bool sendsToBus (te::AudioTrack& t, int bus)
{
    for (auto p : t.pluginList)
        if (auto send = dynamic_cast<te::AuxSendPlugin*> (p))
            if (send->isEnabled() && send->getBusNumber() == bus)
                return true;

    return false;
}

static juce::Array<te::AudioTrack*> getDirectInputs (te::AudioTrack& t)
{
    juce::Array<te::AudioTrack*> list;

    for (auto other : te::getAudioTracks (t.edit))
        if (other != &t && other->getOutput().getDestinationTrack() == &t)
            list.add (other);

    return list;
}

/** Vrai si la piste fait du son : ses clips, ce qui sort dedans, ou (retour d'effet) ce qu'on lui envoie. */
static bool makesSound (te::AudioTrack& t, int depth = 0)
{
    if (depth > 8)
        return false;

    for (auto c : t.getClips())
        if (! c->isMuted())
            return true;

    for (auto in : getDirectInputs (t))
        if (makesSound (*in, depth + 1))
            return true;

    const int bus = Tracks::getFxBus (t);

    if (bus >= 0)
        for (auto other : te::getAudioTracks (t.edit))
            if (other != &t && sendsToBus (*other, bus) && makesSound (*other, depth + 1))
                return true;

    return false;
}

StemKind getStemKind (const te::AudioTrack& t)
{
    auto& at = const_cast<te::AudioTrack&> (t);

    if (Tracks::getFxBus (at) >= 0)
        return StemKind::fxReturn;

    if (Tracks::isGroupTrack (at) || ! getDirectInputs (at).isEmpty())
        return StemKind::group;

    return StemKind::track;
}

juce::String getStemLabel (const te::AudioTrack& t)
{
    switch (getStemKind (t))
    {
        case StemKind::group:       return t.getName() + " (groupe)";
        case StemKind::fxReturn:    return t.getName() + " (retour d'effet)";
        case StemKind::track:
        default:                    return t.getName();
    }
}

juce::Array<te::AudioTrack*> getStemCandidates (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto& item : Tracks::getTracksInOrder (edit, false))
    {
        auto at = dynamic_cast<te::AudioTrack*> (item.track);

        if (at == nullptr)
            continue;

        if (Tracks::canHoldClips (*at) && getStemKind (*at) == StemKind::track)
        {
            for (auto c : at->getClips())
            {
                if (! c->isMuted())
                {
                    list.add (at);
                    break;
                }
            }
        }
        else if (makesSound (*at))
        {
            list.add (at);      // un groupe ou un retour d'effet qui reçoit du son
        }
    }

    return list;
}

juce::Array<te::AudioTrack*> getDefaultStemTracks (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : getStemCandidates (edit))
        if (getStemKind (*t) == StemKind::track && VocalSession::isVocal (VocalSession::getRole (*t)))
            list.add (t);

    return list;
}

StemPlan planStem (te::AudioTrack& stem)
{
    auto& edit = stem.edit;
    StemPlan plan;
    plan.tracksToDo.add (&stem);    // les pistes qui sortent dedans (un groupe) sont rendues avec elle

    // Un retour d'effet : il lui faut les pistes qui lui envoient du son. On rend le haut de leur chemin
    // (la piste qui va au Master) en coupant sa sortie : ses envois passent, son son direct non.
    juce::Array<int> buses;

    if (const int bus = Tracks::getFxBus (stem); bus >= 0)
        buses.add (bus);

    for (int i = 0; i < buses.size(); ++i)
    {
        for (auto t : te::getAudioTracks (edit))
        {
            if (t == &stem || ! sendsToBus (*t, buses[i]))
                continue;

            te::AudioTrack* top = t;
            bool intoStem = false;

            for (int guard = 0; guard < 64; ++guard)
            {
                if (const int b = Tracks::getFxBus (*top); b >= 0)
                    buses.addIfNotAlreadyThere (b);     // une piste d'effet sur le chemin : elle aussi doit recevoir

                auto dest = top->getOutput().getDestinationTrack();

                if (dest == nullptr)
                    break;

                if (dest == &stem)
                {
                    intoStem = true;
                    break;
                }

                top = dest;
            }

            if (intoStem || plan.tracksToDo.contains (top))
                continue;

            plan.tracksToDo.add (top);
            plan.silenced.add (top);
        }
    }

    return plan;
}

juce::File getDefaultFolder (const juce::File& sessionFile)
{
    return sessionFile.getParentDirectory().getChildFile ("Exports");
}

juce::File getUniqueFile (const juce::File& folder, const juce::String& name, const juce::String& extension)
{
    const auto legal = juce::File::createLegalFileName (name).trim();
    auto f = folder.getChildFile (legal + extension);

    for (int i = 2; f.exists() && i < 1000; ++i)
        f = folder.getChildFile (legal + " " + juce::String (i) + extension);

    return f;
}

//==============================================================================
Job::Job (te::Edit& e, const juce::File& session, Options o)
    : edit (e), sessionFile (session), options (std::move (o))
{
}

Job::~Job()
{
    *alive = false;
    handle.reset();     // arrête le rendu en cours (et attend la fin de son fil)
    copy.reset();
}

float Job::getProgress() const
{
    if (tasks.empty())
        return 0.0f;

    const float current = handle != nullptr ? handle->getProgress() : 0.0f;
    return juce::jlimit (0.0f, 1.0f, ((float) taskIndex + current) / (float) tasks.size());
}

void Job::cancel()
{
    *alive = false;
    handle.reset();
    alive = std::make_shared<bool> (true);
    finish (false, "Export annulé"_fr);
}

void Job::start (std::function<void (const Result&)> onDone)
{
    callback = std::move (onDone);
    result = {};
    running = true;

    range = getRange (edit, options);

    if (range.getLength().inSeconds() <= 0.0)
    {
        finish (false, options.range == Range::loop ? "Il n'y a pas de boucle : glisse sur la règle pour choisir une zone."_fr
                                                    : "Rien à exporter : la session n'a pas encore de son."_fr);
        return;
    }

    if (! getBitDepths (options.fileType).contains (options.bitDepth))
        options.bitDepth = 24;      // le 32 bits flottant n'existe qu'en WAV

    if (! getSampleRates().contains (juce::roundToInt (options.sampleRate)))
        options.sampleRate = 48000.0;

    if (options.baseName.trim().isEmpty())
        options.baseName = sessionFile.getFileNameWithoutExtension();

    folder = options.folder != juce::File() ? options.folder : getDefaultFolder (sessionFile);

    if (options.ownFolder)
    {
        // Un dossier à part pour cet export : « Ma chanson - 2026-12-13 22h40 » (puis « ... 2 » s'il existe déjà)
        const auto name = juce::File::createLegalFileName (options.baseName.trim() + " - "
                                                             + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %Hh%M"));
        auto sub = folder.getChildFile (name);

        for (int i = 2; sub.exists() && i < 1000; ++i)
            sub = folder.getChildFile (name + " " + juce::String (i));

        folder = sub;
    }

    if (! folder.createDirectory() || ! folder.hasWriteAccess())
    {
        finish (false, "Impossible d'écrire dans le dossier "_fr + folder.getFullPathName());
        return;
    }

    result.folder = folder;
    tasks.clear();
    fileLabels.clear();

    if (options.mix)
        tasks.push_back ({ options.mixName.isNotEmpty() ? options.mixName : juce::String ("Mix"), {}, StemKind::track });

    if (options.stems)
        for (auto id : options.stemTracks)
            if (auto t = te::findAudioTrackForID (edit, id))
                tasks.push_back ({ t->getName(), id, getStemKind (*t) });

    if (tasks.empty())
    {
        finish (false, "Choisis au moins le mix ou une piste à exporter."_fr);
        return;
    }

    // Une copie de la session, pour ne jamais toucher à celle qui est ouverte
    edit.flushState();

    te::Edit::Options eo { edit.engine, edit.state.createCopy(), te::ProjectItemID::createNewID (te::ProjectID {}) };
    eo.role = te::Edit::forRendering;
    eo.numUndoLevelsToStore = 0;
    eo.numAudioTracks = 0;
    const auto file = sessionFile;
    eo.editFileRetriever = [file] { return file; };
    eo.filePathResolver = [file] (const juce::String& p) { return EditHelpers::resolveProjectPath (file, p); };
    copy = te::Edit::createEdit (std::move (eo));

    if (copy == nullptr)
    {
        finish (false, "La session n'a pas pu être préparée pour l'export."_fr);
        return;
    }

    if (options.prepareCopy)
        options.prepareCopy (*copy);

    // Le mix sans les effets du Master (pour un mastering) : ses inserts sont éteints, son volume reste
    if (options.mix && ! options.mixMasterEffects)
        for (auto p : Mixer::getInserts (copy->getMasterPluginList()))
            p->setEnabled (false);

    taskIndex = 0;
    stemsPrepared = false;
    runNext();
}

StemPlan Job::prepareStem (te::AudioTrack& stem)
{
    auto plan = planStem (stem);
    savedStates.clear();

    auto save = [this] (te::Track& t)
    {
        SavedState s;
        s.track = t.itemID;
        s.muted = t.isMuted (false);

        if (auto at = dynamic_cast<te::AudioTrack*> (&t))
        {
            if (auto d = at->getOutput().getDestinationTrack())
                s.dest = d->itemID;
            else
                s.device = at->getOutput().getOutputDeviceID();
        }

        savedStates.push_back (s);
    };

    // Elle sort directement (sans son groupe), et on l'entend même si elle était coupée
    save (stem);
    stem.getOutput().setOutputToDefaultDevice (false);
    stem.setMute (false);

    for (auto f = stem.getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
    {
        save (*f);
        f->setMute (false);
    }

    // Un retour d'effet : les pistes qui lui envoient du son passent, mais leur son direct est coupé.
    // Le rendu additionne toutes les pistes rendues qui ne sortent pas dans une autre : on ajoute donc, tout au bout
    // de leurs effets (après les envois), un volume à -100 dB, retiré après le rendu.
    for (auto t : plan.silenced)
    {
        auto plugin = copy->getPluginCache().createNewPlugin (te::VolumeAndPanPlugin::xmlTypeName, {});

        if (auto vol = dynamic_cast<te::VolumeAndPanPlugin*> (plugin.get()))
        {
            vol->setVolumeDb (-100.0f);
            t->pluginList.insertPlugin (plugin, -1, nullptr);
            silencers.push_back (plugin);
        }
    }

    return plan;
}

void Job::restoreStem()
{
    if (copy == nullptr)
        return;

    for (auto& p : silencers)
        p->deleteFromParent();

    silencers.clear();

    for (auto it = savedStates.rbegin(); it != savedStates.rend(); ++it)
    {
        auto t = te::findTrackForID (*copy, it->track);

        if (t == nullptr)
            continue;

        if (auto at = dynamic_cast<te::AudioTrack*> (t))
        {
            if (it->dest.isValid())
                at->getOutput().setOutputToTrack (te::findAudioTrackForID (*copy, it->dest));
            else
                at->getOutput().setOutputToDeviceID (it->device);
        }

        t->setMute (it->muted);
    }

    savedStates.clear();
}

void Job::runNext()
{
    if (! running)
        return;

    if (taskIndex >= tasks.size())
    {
        measureAndReport();
        return;
    }

    auto task = tasks[taskIndex];
    currentTask = task.name;
    te::AudioTrack* stemTrack = nullptr;
    StemPlan plan;

    if (task.track.isValid())
    {
        // Les pistes séparées sont rendues sans solo (chacune est rendue seule de toute façon)
        if (! stemsPrepared)
        {
            stemsPrepared = true;

            for (auto t : te::getAllTracks (*copy))
                t->setSolo (false);
        }

        stemTrack = te::findAudioTrackForID (*copy, task.track);

        if (stemTrack == nullptr)
        {
            ++taskIndex;
            runNext();
            return;
        }

        plan = prepareStem (*stemTrack);
    }

    auto& formats = copy->engine.getAudioFileFormatManager();
    auto* format = options.fileType == FileType::aiff ? formats.getAiffFormat()
                 : options.fileType == FileType::flac ? formats.getFlacFormat()
                                                      : formats.getWavFormat();

    if (format == nullptr)
    {
        finish (false, "Le format "_fr + getFileTypeName (options.fileType) + " n'est pas disponible sur cet ordinateur."_fr);
        return;
    }

    te::Renderer::Parameters p (*copy);
    p.destFile = getUniqueFile (folder, options.baseName + " - " + task.name, getExtension (options.fileType));
    p.audioFormat = format;
    p.bitDepth = options.bitDepth;
    p.sampleRateForAudio = options.sampleRate;
    p.blockSizeForAudio = 512;
    p.time = range;
    p.checkNodesForAudio = false;
    p.ditheringEnabled = options.bitDepth == 16;

    juce::String label;

    if (stemTrack == nullptr)
    {
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        // Avec DOC ART Master allumé, c'est lui qui règle le volume final (-14 LUFS) : on ne normalise pas
        p.shouldNormalise = options.normaliseMix && ! hasActiveMasterPlugin (*copy);
        p.normaliseToLevelDb = -1.0f;
        label = options.mixMasterEffects ? "le mix, avec les effets du Master"
                                         : "le mix, sans les effets du Master (pour le mastering)";
    }
    else
    {
        // Un retour d'effet n'a pas de version sèche : c'est le son de l'effet
        const bool withEffects = options.stemMode == StemMode::withEffects || task.kind == StemKind::fxReturn;
        p.tracksToDo = te::toBitSet (plan.tracksToDo);
        p.usePlugins = withEffects;
        p.useMasterPlugins = false;
        p.canRenderInMono = ! withEffects;

        label = task.kind == StemKind::fxReturn ? "retour d'effet (le son de l'effet seul)"_fr
              : task.kind == StemKind::group    ? (withEffects ? "groupe, avec ses effets" : "groupe, sec (le son des clips)")
                                                : (withEffects ? "piste, avec ses effets" : "piste, sèche (le son des clips)"_fr);
    }

    auto file = p.destFile;
    std::weak_ptr<bool> weakAlive = alive;

    handle = te::EditRenderer::render (p, [this, weakAlive, file, label] (tl::expected<juce::File, std::string> r)
    {
        juce::MessageManager::callAsync ([this, weakAlive, file, label, r]
        {
            auto a = weakAlive.lock();

            if (a == nullptr || ! *a)
                return;

            handle.reset();
            restoreStem();

            if (! r.has_value())
            {
                finish (false, "Le rendu de « "_fr + currentTask + " » a échoué : "_fr + juce::String (r.error()));
                return;
            }

            result.files.add (file);
            fileLabels.add (label);
            ++taskIndex;
            runNext();
        });
    });
}

//==============================================================================
static juce::String levelLine (const Loudness::Analysis& a, bool isMix)
{
    if (! a.ok)
        return "pas de mesure";

    juce::String s = Loudness::lufsText (a.integrated) + " (intégré), crête vraie "_fr + Loudness::dbtpText (a.truePeak)
                     + ", crête "_fr + (a.samplePeak > -99.0f ? juce::String (a.samplePeak, 1).replace (".", ",") + " dBFS" : juce::String ("-"))
                     + ", durée "_fr + EditHelpers::formatTime (a.seconds, false);

    if (a.truePeak > 0.0f)
        s << "  - attention : au-dessus de 0 dBTP, le son peut saturer (surtout une fois converti en MP3 / AAC)";
    else if (isMix && a.truePeak > -1.0f)
        s << "  - pour le streaming, vise -1 dBTP au plus";

    return s;
}

void Job::measureAndReport()
{
    // Les niveaux des fichiers écrits (LUFS, True Peak), mesurés en arrière-plan, puis le rapport
    measuring = true;
    currentTask = "mesure des niveaux";

    const auto files = result.files;
    std::weak_ptr<bool> weakAlive = alive;

    juce::Thread::launch ([this, weakAlive, files]
    {
        std::vector<Loudness::Analysis> levels;

        for (auto& f : files)
        {
            if (auto a = weakAlive.lock(); a == nullptr || ! *a)
                return;

            levels.push_back (Loudness::analyseFile (f));
        }

        juce::MessageManager::callAsync ([this, weakAlive, levels]
        {
            auto a = weakAlive.lock();

            if (a == nullptr || ! *a)
                return;

            measuring = false;
            const bool hasMix = options.mix && ! levels.empty();

            if (hasMix)
            {
                result.mixLevel = levels.front();
                result.summary = "Mix : "_fr + Loudness::lufsText (result.mixLevel.integrated) + ", crête vraie "_fr
                                 + Loudness::dbtpText (result.mixLevel.truePeak);
            }

            if (options.writeReport)
            {
                juce::String r;
                r << "DOC ART STUDIO - rapport d'export" << juce::newLine << juce::newLine
                  << "Session : " << sessionFile.getFileNameWithoutExtension() << juce::newLine
                  << "Date : " << juce::Time::getCurrentTime().formatted ("%d/%m/%Y %H:%M") << juce::newLine;

                const juce::String zone = options.range == Range::loop ? "la boucle"
                                        : options.range == Range::section ? "une section"
                                        : options.range == Range::markers ? "entre deux repères"_fr
                                                                          : "tout le morceau";
                r << "Zone : " << zone << ", de " << EditHelpers::formatTime (range.getStart().inSeconds(), false)
                  << " à "_fr << EditHelpers::formatTime (range.getEnd().inSeconds(), false)
                  << " (" << EditHelpers::formatTime (range.getLength().inSeconds(), false) << ")" << juce::newLine
                  << "Format : " << describeFormat (options) << (options.bitDepth == 16 ? " (avec dither)" : "") << juce::newLine;

                if (options.mix && options.normaliseMix)
                    r << "Mix normalisé : crête à -1 dB (sauf avec DOC ART Master allumé)"_fr << juce::newLine;

                r << juce::newLine << "Fichiers (" << result.files.size() << ") :" << juce::newLine;

                for (int i = 0; i < result.files.size(); ++i)
                {
                    r << "- " << result.files[i].getFileName() << " : " << fileLabels[i] << juce::newLine;

                    if (i < (int) levels.size())
                        r << "    " << levelLine (levels[(size_t) i], hasMix && i == 0) << juce::newLine;
                }

                r << juce::newLine << "Les fichiers séparés commencent tous au même instant : ils se recalent tels quels dans n'importe quel logiciel."_fr
                  << juce::newLine;

                auto report = getUniqueFile (folder, "Rapport d'export", ".txt");

                if (report.replaceWithText (r, false, false, "\n"))
                    result.report = report;
            }

            finish (true, {});
        });
    });
}

void Job::finish (bool ok, const juce::String& error)
{
    if (! running)
        return;

    running = false;
    measuring = false;
    result.ok = ok;
    result.error = error;
    handle.reset();
    copy.reset();

    if (callback)
        callback (result);
}

} // namespace Export

//==============================================================================
// La fenêtre « Exporter »
//==============================================================================
namespace
{
    void styleCombo (juce::ComboBox& c)
    {
        c.setColour (juce::ComboBox::backgroundColourId, Theme::surface3);
        c.setColour (juce::ComboBox::textColourId, Theme::text);
        c.setColour (juce::ComboBox::outlineColourId, Theme::border);
    }

    void styleButton (juce::TextButton& b, bool primary = false)
    {
        b.setColour (juce::TextButton::buttonColourId, primary ? Theme::gold : Theme::surface3);
        b.setColour (juce::TextButton::textColourOffId, primary ? juce::Colours::black : Theme::text);
    }

    void styleToggle (juce::ToggleButton& t)
    {
        t.setColour (juce::ToggleButton::textColourId, Theme::text);
        t.setColour (juce::ToggleButton::tickColourId, Theme::gold);
    }
}

ExportPanel::ExportPanel (te::Edit& e, const juce::File& session) : edit (e), sessionFile (session)
{
    auto* settings = AppSettings::get();

    mixToggle.setButtonText ("Le mix : toutes les pistes, comme tu l'entends");
    mixToggle.setToggleState (settings == nullptr || settings->getBool ("exportMix", true), juce::dontSendNotification);
    stemsToggle.setButtonText ("Séparément :"_fr);
    stemsToggle.setToggleState (settings != nullptr && settings->getBool ("exportStems", false), juce::dontSendNotification);
    normaliseToggle.setButtonText (hasActiveMasterPlugin (edit) ? "Normaliser le mix : non, DOC ART Master règle le volume (-14 LUFS)"_fr
                                                                : "Normaliser le mix (crête à -1 dB)"_fr);
    normaliseToggle.setToggleState (settings != nullptr && settings->getBool ("exportNormalise", false), juce::dontSendNotification);
    ownFolderToggle.setButtonText ("Ranger cet export dans un dossier à part (nom et date)"_fr);
    ownFolderToggle.setToggleState (settings != nullptr && settings->getBool ("exportOwnFolder", false), juce::dontSendNotification);
    reportToggle.setButtonText ("Écrire le rapport d'export : réglages, fichiers, niveaux mesurés (LUFS, crêtes)"_fr);
    reportToggle.setToggleState (settings == nullptr || settings->getBool ("exportReport", true), juce::dontSendNotification);

    for (auto* t : { &mixToggle, &stemsToggle, &normaliseToggle, &ownFolderToggle, &reportToggle })
    {
        styleToggle (*t);
        t->onClick = [this] { updateEnablement(); };
        addAndMakeVisible (*t);
    }

    // Le mix avec ou sans les effets du Master (pour l'envoyer à un ingénieur de mastering)
    mixMasterBox.addItem ("avec les effets du Master", 1);
    mixMasterBox.addItem ("sans les effets du Master (pour le mastering)", 2);
    mixMasterBox.setSelectedId (settings != nullptr && settings->getInt ("exportMixMaster", 1) == 2 ? 2 : 1, juce::dontSendNotification);
    mixMasterBox.setTooltip ("Sans les effets du Master : DOC ART Master, le limiteur et les autres effets du Master sont retirés du fichier ; le volume du Master reste."_fr);

    stemModeBox.addItem ("avec leurs effets (inserts, volume, panoramique)", 1);
    stemModeBox.addItem ("sèches (le son des clips seulement)"_fr, 2);
    stemModeBox.setSelectedId (settings != nullptr ? juce::jlimit (1, 2, settings->getInt ("exportStemMode", 1)) : 1, juce::dontSendNotification);

    // Les pistes, les groupes et les retours d'effet : les voix cochées au départ
    const auto defaults = Export::getDefaultStemTracks (edit);

    for (auto t : Export::getStemCandidates (edit))
    {
        auto* tb = stemToggles.add (new juce::ToggleButton (Export::getStemLabel (*t)));
        styleToggle (*tb);
        tb->setColour (juce::ToggleButton::tickColourId, EditHelpers::getTrackColour (*t));
        tb->setToggleState (defaults.contains (t), juce::dontSendNotification);
        tb->onClick = [this] { updateEnablement(); };

        if (Export::getStemKind (*t) == Export::StemKind::group)
            tb->setTooltip ("Le groupe : les pistes qui y sortent, passées par ses effets"_fr);
        else if (Export::getStemKind (*t) == Export::StemKind::fxReturn)
            tb->setTooltip ("Le son de l'effet seul (sa réverbe, son delay...), sans le son direct des pistes qui lui envoient du son"_fr);

        stemsHolder.addAndMakeVisible (tb);
        stemIDs.add (t->itemID);
    }

    stemsViewport.setViewedComponent (&stemsHolder, false);
    stemsViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (stemsViewport);

    allStemsButton.setButtonText ("Tout");
    allStemsButton.setTooltip ("Cocher toutes les pistes, tous les groupes et tous les retours d'effet (export multipiste)");
    allStemsButton.onClick = [this]
    {
        for (auto* tb : stemToggles)
            tb->setToggleState (true, juce::dontSendNotification);

        stemsToggle.setToggleState (true, juce::dontSendNotification);
        updateEnablement();
    };
    noStemsButton.setButtonText ("Aucune");
    noStemsButton.setTooltip ("Tout décocher"_fr);
    noStemsButton.onClick = [this]
    {
        for (auto* tb : stemToggles)
            tb->setToggleState (false, juce::dontSendNotification);

        updateEnablement();
    };

    // La zone
    Export::Options o;
    o.range = Export::Range::wholeSong;
    rangeBox.addItem ("Tout le morceau : "_fr + Export::describeRange (edit, o) + ", avec 2 s pour la queue des effets", 1);
    o.range = Export::Range::loop;
    rangeBox.addItem ("La boucle : " + Export::describeRange (edit, o), 2);
    rangeBox.setItemEnabled (2, Export::getRange (edit, o).getLength().inSeconds() > 0.0);

    int id = 3;

    for (auto s : Sections::getAll (edit))
    {
        o.range = Export::Range::section;
        o.section = s->itemID;
        rangeBox.addItem ("La section « "_fr + s->getName() + " » : "_fr + Export::describeRange (edit, o), id++);
        sectionIDs.add (s->itemID);
    }

    // D'un repère au suivant, et du dernier à la fin
    const auto markers = Markers::getAll (edit);

    for (int i = 0; i < markers.size(); ++i)
    {
        o.range = Export::Range::markers;
        o.markerFrom = markers[i]->itemID;
        o.markerTo = i + 1 < markers.size() ? markers[i + 1]->itemID : te::EditItemID();

        if (Export::getRange (edit, o).getLength().inSeconds() <= 0.0)
            continue;

        const auto from = "« "_fr + Markers::getName (*markers[i]) + " »"_fr;
        const auto text = i + 1 < markers.size() ? "Du repère "_fr + from + " au repère « "_fr + Markers::getName (*markers[i + 1]) + " » : "_fr
                                                 : "Du repère "_fr + from + " à la fin : "_fr;
        rangeBox.addItem (text + Export::describeRange (edit, o), 1000 + markerRanges.size());
        markerRanges.add ({ o.markerFrom, o.markerTo });
    }

    rangeBox.setSelectedId (1, juce::dontSendNotification);

    // Le format
    for (auto t : { Export::FileType::wav, Export::FileType::aiff, Export::FileType::flac })
        typeBox.addItem (Export::getFileTypeName (t), (int) t + 1);

    typeBox.setSelectedId (settings != nullptr ? juce::jlimit (1, 3, settings->getInt ("exportType", 1)) : 1, juce::dontSendNotification);
    typeBox.setTooltip ("WAV : le plus courant. AIFF : la même qualité, format Apple. FLAC : la même qualité en fichiers deux fois plus légers (sans perte)."_fr);
    typeBox.onChange = [this] { updateBitDepths(); updateEnablement(); };

    formatBox.setTooltip ("16 bits : CD (avec dither). 24 bits : conseillé pour tout le reste. 32 bits flottant : pour continuer à travailler les fichiers."_fr);
    updateBitDepths();

    for (auto rate : Export::getSampleRates())
        rateBox.addItem (rate % 1000 == 0 ? juce::String (rate / 1000) + " kHz" : juce::String (rate / 1000.0, 1).replace (".", ",") + " kHz", rate);

    const int deviceRate = juce::roundToInt (edit.engine.getDeviceManager().getSampleRate());
    const int savedRate = settings != nullptr ? settings->getInt ("exportSampleRate", 0) : 0;
    rateBox.setSelectedId (Export::getSampleRates().contains (savedRate) ? savedRate : (deviceRate == 44100 ? 44100 : 48000), juce::dontSendNotification);

    for (auto* c : { &stemModeBox, &rangeBox, &formatBox, &rateBox, &typeBox, &mixMasterBox })
    {
        styleCombo (*c);
        addAndMakeVisible (*c);
    }

    nameEditor.setText (sessionFile.getFileNameWithoutExtension(), juce::dontSendNotification);
    nameEditor.setColour (juce::TextEditor::backgroundColourId, Theme::surface2);
    nameEditor.setColour (juce::TextEditor::textColourId, Theme::text);
    nameEditor.setColour (juce::TextEditor::outlineColourId, Theme::border);
    addAndMakeVisible (nameEditor);

    folder = Export::getDefaultFolder (sessionFile);
    folderLabel.setColour (juce::Label::textColourId, Theme::textDim);
    folderLabel.setFont (Theme::font (12.0f));
    addAndMakeVisible (folderLabel);
    setFolder (folder);

    folderButton.setButtonText ("Choisir...");
    folderButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Dossier de l'export", folder.exists() ? folder : sessionFile.getParentDirectory());
        juce::Component::SafePointer<ExportPanel> sp (this);

        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [sp] (const juce::FileChooser& fc)
        {
            if (sp != nullptr && fc.getResult() != juce::File())
                sp->setFolder (fc.getResult());
        });
    };

    exportButton.setButtonText ("Exporter");
    exportButton.onClick = [this] { startExport(); };
    closeButton.setButtonText ("Fermer");
    closeButton.onClick = [this]
    {
        if (job != nullptr && job->isRunning())
        {
            job.reset();
            statusLabel.setText ("Export annulé."_fr, juce::dontSendNotification);
            updateEnablement();
            return;
        }

        if (onCloseRequested)
            onCloseRequested();
        else if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0);
    };
    revealButton.setButtonText ("Afficher le dossier");
    revealButton.onClick = [this]
    {
        if (! lastResult.files.isEmpty())
            lastResult.files.getFirst().revealToUser();
        else
            folder.revealToUser();
    };

    styleButton (folderButton);
    styleButton (exportButton, true);
    styleButton (closeButton);
    styleButton (revealButton);
    styleButton (allStemsButton);
    styleButton (noStemsButton);

    for (auto* b : { &folderButton, &exportButton, &closeButton, &allStemsButton, &noStemsButton })
        addAndMakeVisible (*b);

    addChildComponent (revealButton);
    addChildComponent (progressBar);
    progressBar.setColour (juce::ProgressBar::foregroundColourId, Theme::gold);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, Theme::surface2);
    statusLabel.setColour (juce::Label::textColourId, Theme::text);
    statusLabel.setFont (Theme::font (12.5f));
    statusLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (statusLabel);

    setSize (680, 720);
    updateEnablement();
}

ExportPanel::~ExportPanel()
{
    stopTimer();
    job.reset();
}

void ExportPanel::setFolder (const juce::File& f)
{
    folder = f;
    folderLabel.setText (f.getFullPathName(), juce::dontSendNotification);
    folderLabel.setTooltip (f.getFullPathName());
}

void ExportPanel::setStemChecked (te::AudioTrack& t, bool checked)
{
    const int i = stemIDs.indexOf (t.itemID);

    if (auto* tb = stemToggles[i])
        tb->setToggleState (checked, juce::dontSendNotification);

    updateEnablement();
}

void ExportPanel::updateBitDepths()
{
    const auto type = (Export::FileType) juce::jlimit (0, 2, typeBox.getSelectedId() - 1);
    const int wanted = formatBox.getSelectedId() > 0 ? formatBox.getSelectedId()
                                                     : (AppSettings::get() != nullptr ? AppSettings::get()->getInt ("exportBitDepth", 24) : 24);
    formatBox.clear (juce::dontSendNotification);

    for (auto bits : Export::getBitDepths (type))
        formatBox.addItem (bits == 16 ? juce::String ("16 bits (CD, avec dither)")
                         : bits == 24 ? "24 bits (conseillé)"_fr
                                      : juce::String ("32 bits flottant"), bits);

    formatBox.setSelectedId (Export::getBitDepths (type).contains (wanted) ? wanted : 24, juce::dontSendNotification);
}

Export::Options ExportPanel::getOptions() const
{
    Export::Options o;
    o.mix = mixToggle.getToggleState();
    o.mixMasterEffects = mixMasterBox.getSelectedId() != 2;
    o.stems = stemsToggle.getToggleState();
    o.stemMode = stemModeBox.getSelectedId() == 2 ? Export::StemMode::dry : Export::StemMode::withEffects;

    for (int i = 0; i < stemToggles.size(); ++i)
        if (stemToggles[i]->getToggleState())
            o.stemTracks.add (stemIDs[i]);

    const int r = rangeBox.getSelectedId();

    if (r >= 1000 && r - 1000 < markerRanges.size())
    {
        o.range = Export::Range::markers;
        o.markerFrom = markerRanges[r - 1000].first;
        o.markerTo = markerRanges[r - 1000].second;
    }
    else
    {
        o.range = r == 2 ? Export::Range::loop : (r >= 3 && r - 3 < sectionIDs.size() ? Export::Range::section : Export::Range::wholeSong);

        if (o.range == Export::Range::section)
            o.section = sectionIDs[r - 3];
    }

    o.fileType = (Export::FileType) juce::jlimit (0, 2, typeBox.getSelectedId() - 1);
    o.bitDepth = formatBox.getSelectedId() > 0 ? formatBox.getSelectedId() : 24;
    o.sampleRate = rateBox.getSelectedId() > 0 ? (double) rateBox.getSelectedId() : 48000.0;
    o.normaliseMix = normaliseToggle.getToggleState();
    o.folder = folder;
    o.ownFolder = ownFolderToggle.getToggleState();
    o.writeReport = reportToggle.getToggleState();
    o.baseName = nameEditor.getText().trim();
    return o;
}

void ExportPanel::updateEnablement()
{
    const bool busy = isExporting();
    const bool stems = stemsToggle.getToggleState();

    for (auto* tb : stemToggles)
        tb->setEnabled (stems && ! busy);

    stemModeBox.setEnabled (stems && ! busy);
    allStemsButton.setEnabled (! busy && ! stemToggles.isEmpty());
    noStemsButton.setEnabled (stems && ! busy);
    normaliseToggle.setEnabled (mixToggle.getToggleState() && ! busy && ! hasActiveMasterPlugin (edit));
    mixMasterBox.setEnabled (mixToggle.getToggleState() && ! busy && ! Mixer::getInserts (edit.getMasterPluginList()).isEmpty());

    for (juce::Component* c : { (juce::Component*) &mixToggle, (juce::Component*) &stemsToggle, (juce::Component*) &rangeBox,
                                (juce::Component*) &formatBox, (juce::Component*) &rateBox, (juce::Component*) &typeBox,
                                (juce::Component*) &nameEditor, (juce::Component*) &folderButton,
                                (juce::Component*) &ownFolderToggle, (juce::Component*) &reportToggle })
        c->setEnabled (! busy);

    const auto o = getOptions();
    exportButton.setEnabled (! busy && (o.mix || (o.stems && ! o.stemTracks.isEmpty())));
    closeButton.setButtonText (busy ? "Annuler" : "Fermer");
    progressBar.setVisible (busy);
}

void ExportPanel::startExport()
{
    if (isExporting())
        return;

    const auto o = getOptions();

    if (auto* settings = AppSettings::get())
    {
        settings->setBool ("exportMix", o.mix);
        settings->setInt ("exportMixMaster", o.mixMasterEffects ? 1 : 2);
        settings->setBool ("exportStems", o.stems);
        settings->setBool ("exportNormalise", o.normaliseMix);
        settings->setInt ("exportStemMode", o.stemMode == Export::StemMode::dry ? 2 : 1);
        settings->setInt ("exportType", (int) o.fileType + 1);
        settings->setInt ("exportBitDepth", o.bitDepth);
        settings->setInt ("exportSampleRate", juce::roundToInt (o.sampleRate));
        settings->setBool ("exportOwnFolder", o.ownFolder);
        settings->setBool ("exportReport", o.writeReport);
    }

    lastResult = {};
    revealButton.setVisible (false);
    progress = 0.0;
    statusLabel.setText ("Préparation de l'export..."_fr, juce::dontSendNotification);

    job = std::make_unique<Export::Job> (edit, sessionFile, o);
    juce::Component::SafePointer<ExportPanel> sp (this);

    job->start ([sp] (const Export::Result& r)
    {
        if (sp != nullptr)
            juce::MessageManager::callAsync ([sp, r] { if (sp != nullptr) sp->showDone (r); });
    });

    updateEnablement();

    if (job != nullptr && job->isRunning())
        startTimerHz (10);
}

void ExportPanel::timerCallback()
{
    if (job == nullptr || ! job->isRunning())
    {
        stopTimer();
        return;
    }

    progress = job->getProgress();
    statusLabel.setText ("Export : " + job->getCurrentTask() + "...", juce::dontSendNotification);
}

void ExportPanel::showDone (const Export::Result& r)
{
    stopTimer();
    lastResult = r;
    progress = r.ok ? 1.0 : 0.0;

    if (r.ok)
    {
        juce::StringArray names;

        for (auto& f : r.files)
            names.add (f.getFileName());

        juce::String text = "Export terminé : "_fr + juce::String (r.files.size()) + (r.files.size() > 1 ? " fichiers" : " fichier")
                            + " dans « "_fr + r.folder.getFileName() + " »"_fr;

        if (r.summary.isNotEmpty())
            text << ". " << r.summary;

        if (r.report.existsAsFile())
            text << ". Rapport : " << r.report.getFileName();

        text << juce::newLine << names.joinIntoString (", ");
        statusLabel.setText (text, juce::dontSendNotification);
        statusLabel.setTooltip (names.joinIntoString ("\n"));
        revealButton.setVisible (true);
    }
    else
    {
        statusLabel.setText (r.error, juce::dontSendNotification);
    }

    job.reset();
    updateEnablement();

    if (onFinished)
        onFinished (r);
}

void ExportPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);

    const char* captions[] = { "QUOI", "ZONE", "FORMAT", "NOM DES FICHIERS ET DOSSIER" };

    for (int i = 0; i < 4; ++i)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::captionFont());
        g.drawText (captions[i], 20, captionY[i], 300, 14, juce::Justification::centredLeft, false);
    }
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (20, 0);
    captionY[0] = 16;
    r.removeFromTop (34);

    auto mixRow = r.removeFromTop (26);
    mixMasterBox.setBounds (mixRow.removeFromRight (290).reduced (0, 1));
    mixToggle.setBounds (mixRow);
    r.removeFromTop (4);

    auto stemsRow = r.removeFromTop (26);
    stemsToggle.setBounds (stemsRow.removeFromLeft (130));
    noStemsButton.setBounds (stemsRow.removeFromRight (70).reduced (0, 1));
    stemsRow.removeFromRight (6);
    allStemsButton.setBounds (stemsRow.removeFromRight (54).reduced (0, 1));
    stemsRow.removeFromRight (10);
    stemModeBox.setBounds (stemsRow.reduced (0, 1));
    r.removeFromTop (6);

    auto list = r.removeFromTop (196);
    stemsViewport.setBounds (list.withTrimmedLeft (26));
    const int colWidth = (stemsViewport.getWidth() - 16) / 2;
    int y = 0;

    for (int i = 0; i < stemToggles.size(); ++i)
    {
        stemToggles[i]->setBounds ((i % 2) * colWidth, y, colWidth, 24);

        if (i % 2 == 1)
            y += 24;
    }

    stemsHolder.setSize (stemsViewport.getWidth() - 12, y + 24);

    r.removeFromTop (8);
    captionY[1] = r.getY() + 2;
    r.removeFromTop (18);
    rangeBox.setBounds (r.removeFromTop (28));
    r.removeFromTop (12);
    captionY[2] = r.getY() + 2;
    r.removeFromTop (18);

    auto fmt = r.removeFromTop (28);
    typeBox.setBounds (fmt.removeFromLeft (110));
    fmt.removeFromLeft (10);
    formatBox.setBounds (fmt.removeFromLeft (230));
    fmt.removeFromLeft (10);
    rateBox.setBounds (fmt.removeFromLeft (110));
    r.removeFromTop (6);
    normaliseToggle.setBounds (r.removeFromTop (24));
    r.removeFromTop (10);
    captionY[3] = r.getY() + 2;
    r.removeFromTop (18);

    nameEditor.setBounds (r.removeFromTop (28));
    r.removeFromTop (6);
    auto folderRow = r.removeFromTop (26);
    folderButton.setBounds (folderRow.removeFromRight (100));
    folderLabel.setBounds (folderRow);
    r.removeFromTop (4);
    ownFolderToggle.setBounds (r.removeFromTop (24));
    reportToggle.setBounds (r.removeFromTop (24));

    auto bottom = getLocalBounds().reduced (20, 14).removeFromBottom (32);
    exportButton.setBounds (bottom.removeFromRight (130));
    bottom.removeFromRight (8);
    closeButton.setBounds (bottom.removeFromRight (100));
    bottom.removeFromRight (8);
    revealButton.setBounds (bottom.removeFromRight (150));

    auto status = getLocalBounds().reduced (20, 14).withTrimmedBottom (40).removeFromBottom (50);
    progressBar.setBounds (status.removeFromTop (10));
    statusLabel.setBounds (status);
}
