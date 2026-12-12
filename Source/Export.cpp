#include "Export.h"
#include "Master.h"
#include "Dialogs.h"

namespace Export
{

static te::TimePosition at (double s)      { return te::TimePosition::fromSeconds (juce::jmax (0.0, s)); }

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

        case Range::wholeSong:
        default:
        {
            // Jusqu'à la fin du dernier son joué (les prises non gardées ne comptent pas), plus la queue des effets
            double end = 0.0;

            for (auto t : te::getAudioTracks (edit))
                for (auto c : t->getClips())
                    if (! c->isMuted())
                        end = juce::jmax (end, c->getPosition().getEnd().inSeconds());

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

juce::Array<te::AudioTrack*> getStemCandidates (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto& item : Tracks::getTracksInOrder (edit, false))
    {
        auto at = dynamic_cast<te::AudioTrack*> (item.track);

        if (at == nullptr || ! Tracks::canHoldClips (*at))
            continue;

        for (auto c : at->getClips())
        {
            if (! c->isMuted())
            {
                list.add (at);
                break;
            }
        }
    }

    return list;
}

juce::Array<te::AudioTrack*> getDefaultStemTracks (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : getStemCandidates (edit))
        if (VocalSession::isVocal (VocalSession::getRole (*t)))
            list.add (t);

    return list;
}

juce::File getDefaultFolder (const juce::File& sessionFile)
{
    return sessionFile.getParentDirectory().getChildFile ("Exports");
}

juce::File getUniqueFile (const juce::File& folder, const juce::String& name)
{
    const auto legal = juce::File::createLegalFileName (name).trim();
    auto f = folder.getChildFile (legal + ".wav");

    for (int i = 2; f.exists() && i < 1000; ++i)
        f = folder.getChildFile (legal + " " + juce::String (i) + ".wav");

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

    folder = options.folder != juce::File() ? options.folder : getDefaultFolder (sessionFile);

    if (! folder.createDirectory() || ! folder.hasWriteAccess())
    {
        finish (false, "Impossible d'écrire dans le dossier "_fr + folder.getFullPathName());
        return;
    }

    if (options.baseName.trim().isEmpty())
        options.baseName = sessionFile.getFileNameWithoutExtension();

    tasks.clear();

    if (options.mix)
        tasks.push_back ({ options.mixName.isNotEmpty() ? options.mixName : juce::String ("Mix"), {} });

    if (options.stems)
        for (auto id : options.stemTracks)
            if (auto t = te::findAudioTrackForID (edit, id))
                tasks.push_back ({ t->getName(), id });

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

    taskIndex = 0;
    stemsPrepared = false;
    runNext();
}

void Job::runNext()
{
    if (! running)
        return;

    if (taskIndex >= tasks.size())
    {
        finish (true, {});
        return;
    }

    auto task = tasks[taskIndex];
    currentTask = task.name;
    te::AudioTrack* stemTrack = nullptr;

    if (task.track.isValid())
    {
        // Les pistes séparées : chacune sort directement (sans son groupe), et on l'entend même si elle était coupée
        if (! stemsPrepared)
        {
            stemsPrepared = true;

            for (auto t : te::getAllTracks (*copy))
                t->setSolo (false);

            for (auto& tk : tasks)
            {
                if (auto t = te::findAudioTrackForID (*copy, tk.track))
                {
                    t->getOutput().setOutputToDefaultDevice (false);
                    t->setMute (false);

                    for (auto f = t->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
                        f->setMute (false);
                }
            }
        }

        stemTrack = te::findAudioTrackForID (*copy, task.track);

        if (stemTrack == nullptr)
        {
            ++taskIndex;
            runNext();
            return;
        }
    }

    te::Renderer::Parameters p (*copy);
    p.destFile = getUniqueFile (folder, options.baseName + " - " + task.name);
    p.audioFormat = copy->engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = options.bitDepth;
    p.sampleRateForAudio = options.sampleRate;
    p.blockSizeForAudio = 512;
    p.time = range;
    p.checkNodesForAudio = false;
    p.ditheringEnabled = options.bitDepth == 16;

    if (stemTrack == nullptr)
    {
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        // Avec DOC ART Master allumé, c'est lui qui règle le volume final (-14 LUFS) : on ne normalise pas
        p.shouldNormalise = options.normaliseMix && ! hasActiveMasterPlugin (*copy);
        p.normaliseToLevelDb = -1.0f;
    }
    else
    {
        p.tracksToDo = te::toBitSet (juce::Array<te::Track*> { stemTrack });
        p.usePlugins = options.stemMode == StemMode::withEffects;
        p.useMasterPlugins = false;
        p.canRenderInMono = options.stemMode == StemMode::dry;
    }

    auto file = p.destFile;
    std::weak_ptr<bool> weakAlive = alive;

    handle = te::EditRenderer::render (p, [this, weakAlive, file] (tl::expected<juce::File, std::string> r)
    {
        juce::MessageManager::callAsync ([this, weakAlive, file, r]
        {
            auto a = weakAlive.lock();

            if (a == nullptr || ! *a)
                return;

            handle.reset();

            if (! r.has_value())
            {
                finish (false, "Le rendu de « "_fr + currentTask + " » a échoué : "_fr + juce::String (r.error()));
                return;
            }

            result.files.add (file);
            ++taskIndex;
            runNext();
        });
    });
}

void Job::finish (bool ok, const juce::String& error)
{
    if (! running)
        return;

    running = false;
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

    mixToggle.setButtonText ("Le mix : toutes les pistes, comme tu l'entends (effets, groupes, Master)");
    mixToggle.setToggleState (settings == nullptr || settings->getBool ("exportMix", true), juce::dontSendNotification);
    stemsToggle.setButtonText ("Les pistes séparées :"_fr);
    stemsToggle.setToggleState (settings != nullptr && settings->getBool ("exportStems", false), juce::dontSendNotification);
    normaliseToggle.setButtonText (hasActiveMasterPlugin (edit) ? "Normaliser le mix : non, DOC ART Master règle le volume (-14 LUFS)"_fr
                                                                : "Normaliser le mix (crête à -1 dB)"_fr);
    normaliseToggle.setToggleState (settings != nullptr && settings->getBool ("exportNormalise", false), juce::dontSendNotification);

    for (auto* t : { &mixToggle, &stemsToggle, &normaliseToggle })
    {
        styleToggle (*t);
        t->onClick = [this] { updateEnablement(); };
        addAndMakeVisible (*t);
    }

    stemModeBox.addItem ("avec leurs effets (inserts, volume, panoramique)", 1);
    stemModeBox.addItem ("sèches (le son des clips seulement)"_fr, 2);
    stemModeBox.setSelectedId (settings != nullptr ? juce::jlimit (1, 2, settings->getInt ("exportStemMode", 1)) : 1, juce::dontSendNotification);

    // Les pistes : les voix cochées au départ
    const auto defaults = Export::getDefaultStemTracks (edit);

    for (auto t : Export::getStemCandidates (edit))
    {
        auto* tb = stemToggles.add (new juce::ToggleButton (t->getName()));
        styleToggle (*tb);
        tb->setColour (juce::ToggleButton::tickColourId, EditHelpers::getTrackColour (*t));
        tb->setToggleState (defaults.contains (t), juce::dontSendNotification);
        stemsHolder.addAndMakeVisible (tb);
        stemIDs.add (t->itemID);
    }

    stemsViewport.setViewedComponent (&stemsHolder, false);
    stemsViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (stemsViewport);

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

    rangeBox.setSelectedId (1, juce::dontSendNotification);

    formatBox.addItem ("WAV 16 bits (CD)", 16);
    formatBox.addItem ("WAV 24 bits (conseillé)"_fr, 24);
    formatBox.addItem ("WAV 32 bits flottant", 32);
    formatBox.setSelectedId (settings != nullptr ? settings->getInt ("exportBitDepth", 24) : 24, juce::dontSendNotification);

    if (formatBox.getSelectedId() == 0)
        formatBox.setSelectedId (24, juce::dontSendNotification);

    rateBox.addItem ("44,1 kHz", 44100);
    rateBox.addItem ("48 kHz", 48000);
    const int deviceRate = juce::roundToInt (edit.engine.getDeviceManager().getSampleRate());
    const int savedRate = settings != nullptr ? settings->getInt ("exportSampleRate", 0) : 0;
    rateBox.setSelectedId (savedRate == 44100 || savedRate == 48000 ? savedRate : (deviceRate == 44100 ? 44100 : 48000), juce::dontSendNotification);

    for (auto* c : { &stemModeBox, &rangeBox, &formatBox, &rateBox })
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

    for (auto* b : { &folderButton, &exportButton, &closeButton })
        addAndMakeVisible (*b);

    addChildComponent (revealButton);
    addChildComponent (progressBar);
    progressBar.setColour (juce::ProgressBar::foregroundColourId, Theme::gold);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, Theme::surface2);
    statusLabel.setColour (juce::Label::textColourId, Theme::text);
    statusLabel.setFont (Theme::font (12.5f));
    addAndMakeVisible (statusLabel);

    setSize (640, 650);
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

Export::Options ExportPanel::getOptions() const
{
    Export::Options o;
    o.mix = mixToggle.getToggleState();
    o.stems = stemsToggle.getToggleState();
    o.stemMode = stemModeBox.getSelectedId() == 2 ? Export::StemMode::dry : Export::StemMode::withEffects;

    for (int i = 0; i < stemToggles.size(); ++i)
        if (stemToggles[i]->getToggleState())
            o.stemTracks.add (stemIDs[i]);

    const int r = rangeBox.getSelectedId();
    o.range = r == 2 ? Export::Range::loop : (r >= 3 ? Export::Range::section : Export::Range::wholeSong);

    if (r >= 3)
        o.section = sectionIDs[r - 3];

    o.bitDepth = formatBox.getSelectedId() > 0 ? formatBox.getSelectedId() : 24;
    o.sampleRate = rateBox.getSelectedId() > 0 ? (double) rateBox.getSelectedId() : 48000.0;
    o.normaliseMix = normaliseToggle.getToggleState();
    o.folder = folder;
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
    normaliseToggle.setEnabled (mixToggle.getToggleState() && ! busy && ! hasActiveMasterPlugin (edit));

    for (juce::Component* c : { (juce::Component*) &mixToggle, (juce::Component*) &stemsToggle, (juce::Component*) &rangeBox,
                                (juce::Component*) &formatBox, (juce::Component*) &rateBox, (juce::Component*) &nameEditor,
                                (juce::Component*) &folderButton })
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
        settings->setBool ("exportStems", o.stems);
        settings->setBool ("exportNormalise", o.normaliseMix);
        settings->setInt ("exportStemMode", o.stemMode == Export::StemMode::dry ? 2 : 1);
        settings->setInt ("exportBitDepth", o.bitDepth);
        settings->setInt ("exportSampleRate", juce::roundToInt (o.sampleRate));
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

        statusLabel.setText ("Export terminé : "_fr + juce::String (r.files.size()) + (r.files.size() > 1 ? " fichiers" : " fichier")
                               + " dans " + folder.getFileName() + " (" + names.joinIntoString (", ") + ")", juce::dontSendNotification);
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

    auto caption = [&g] (const juce::String& text, int y)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::captionFont());
        g.drawText (text, 20, y, 300, 14, juce::Justification::centredLeft, false);
    };

    caption ("QUOI", 16);
    caption ("ZONE", 302);
    caption ("FORMAT", 360);
    caption ("NOM DES FICHIERS ET DOSSIER", 446);
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (20, 0);
    r.removeFromTop (34);
    mixToggle.setBounds (r.removeFromTop (26));
    r.removeFromTop (4);

    auto stemsRow = r.removeFromTop (26);
    stemsToggle.setBounds (stemsRow.removeFromLeft (190));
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
    r.removeFromTop (18);
    rangeBox.setBounds (r.removeFromTop (28));
    r.removeFromTop (12);
    r.removeFromTop (18);

    auto fmt = r.removeFromTop (28);
    formatBox.setBounds (fmt.removeFromLeft (230));
    fmt.removeFromLeft (10);
    rateBox.setBounds (fmt.removeFromLeft (120));
    r.removeFromTop (6);
    normaliseToggle.setBounds (r.removeFromTop (24));
    r.removeFromTop (10);
    r.removeFromTop (18);

    nameEditor.setBounds (r.removeFromTop (28));
    r.removeFromTop (6);
    auto folderRow = r.removeFromTop (26);
    folderButton.setBounds (folderRow.removeFromRight (100));
    folderLabel.setBounds (folderRow);

    auto bottom = getLocalBounds().reduced (20, 14).removeFromBottom (32);
    exportButton.setBounds (bottom.removeFromRight (130));
    bottom.removeFromRight (8);
    closeButton.setBounds (bottom.removeFromRight (100));
    bottom.removeFromRight (8);
    revealButton.setBounds (bottom.removeFromRight (150));

    auto status = getLocalBounds().reduced (20, 14).withTrimmedBottom (40).removeFromBottom (36);
    progressBar.setBounds (status.removeFromTop (10));
    statusLabel.setBounds (status);
}
