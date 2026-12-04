#include "MainComponent.h"

//==============================================================================
/** Petite fenêtre qui demande un texte (nom de projet, de clip...). */
static void askForText (const juce::String& title, const juce::String& message, const juce::String& initialText,
                        const juce::String& okText, std::function<void (juce::String)> onOk)
{
    auto* aw = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("text", initialText);
    aw->addButton (okText, 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Annuler", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    if (auto* ed = aw->getTextEditor ("text"))
        ed->setSelectAllWhenFocused (true);

    aw->enterModalState (true, juce::ModalCallbackFunction::create ([aw, onOk] (int result)
    {
        if (result == 1)
            onOk (aw->getTextEditorContents ("text").trim());
    }), true);
}

static void showInfo (const juce::String& title, const juce::String& message,
                      juce::MessageBoxIconType icon = juce::MessageBoxIconType::InfoIcon)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (icon)
                                    .withTitle (title)
                                    .withMessage (message)
                                    .withButton ("OK", 1),
                                  nullptr);
}

//==============================================================================
MainComponent::MainComponent (te::Engine& e, juce::ApplicationCommandManager& cm, DocArtUIBehaviour& ui)
    : engine (e), commandManager (cm), uiBehaviour (ui)
{
    addAndMakeVisible (topBar);
    addAndMakeVisible (statusBar);
    addAndMakeVisible (divider);

    divider.onDrag = [this] (int dy)
    {
        mixerHeight = juce::jlimit (180, juce::jmax (200, getHeight() - 300), mixerHeight - dy);
        resized();
    };

   #if ! JUCE_MAC
    menuBar = std::make_unique<juce::MenuBarComponent> (this);
    addAndMakeVisible (*menuBar);
   #endif

    setApplicationCommandManagerToWatch (&commandManager);
    topBar.setMixerVisible (mixerVisible);
    selectionManager.addChangeListener (this);

    setSize (1360, 860);
    startTimerHz (4);
}

MainComponent::~MainComponent()
{
    stopTimer();
    selectionManager.removeChangeListener (this);
    closeEdit();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();

    if (menuBar != nullptr)
        menuBar->setBounds (r.removeFromTop (24));

    topBar.setBounds (r.removeFromTop (64));
    statusBar.setBounds (r.removeFromBottom (26));

    if (mixerVisible && mixerView != nullptr)
    {
        mixerHeight = juce::jlimit (180, juce::jmax (200, r.getHeight() - 220), mixerHeight);
        mixerView->setBounds (r.removeFromBottom (mixerHeight));
        divider.setBounds (r.removeFromBottom (6));
        divider.setVisible (true);
        mixerView->setVisible (true);
    }
    else
    {
        divider.setVisible (false);

        if (mixerView != nullptr)
            mixerView->setVisible (false);
    }

    if (arrangeView != nullptr)
        arrangeView->setBounds (r);
}

//==============================================================================
// Projet
//==============================================================================
void MainComponent::closeEdit()
{
    if (edit == nullptr)
        return;

    edit->getTransport().stop (false, true);

    for (auto* ws : te::PluginWindowState::getAllWindows (*edit))
        ws->hideWindowForShutdown();

    selectionManager.deselectAll();
    topBar.setEdit (nullptr, {}, false);
    mixerView.reset();
    arrangeView.reset();

    uiBehaviour.currentEdit = nullptr;
    uiBehaviour.currentSelection = nullptr;
    edit.reset();
}

void MainComponent::prepareInputs()
{
    // Enregistrements en WAV 24 bits, écoute automatique quand la piste est armée
    for (auto* wip : engine.getDeviceManager().getWaveInputDevices())
    {
        if (wip->getBitDepth() != 24)
            wip->setBitDepth (24);
    }
}

void MainComponent::setEdit (std::unique_ptr<te::Edit> newEdit, const juce::File& file)
{
    closeEdit();

    edit = std::move (newEdit);
    projectFile = file;

    uiBehaviour.currentEdit = edit.get();
    uiBehaviour.currentSelection = &selectionManager;

    edit->playInStopEnabled = true;
    edit->alwaysUseRelativePaths = true;
    prepareInputs();
    edit->getTransport().ensureContextAllocated();

    arrangeView = std::make_unique<ArrangeView> (*edit, selectionManager);
    auto& vs = arrangeView->getViewState();
    vs.showMessage = [this] (const juce::String& m) { showMessage (m); };
    vs.snapEnabled = AppSettings::get()->getBool ("snap", true);
    topBar.setSnapEnabled (vs.snapEnabled);

    arrangeView->onAddTrack = [this] { addTrack(); };
    arrangeView->onDeleteTrack = [this] (te::AudioTrack& t) { deleteTrack (t); };

    auto& canvas = arrangeView->getCanvas();
    canvas.onRenameClip = [this] (te::Clip& c) { renameClip (c); };
    canvas.onFilesDropped = [this] (const juce::StringArray& files, int trackIndex, te::TimePosition t)
    {
        // On importe juste après le glisser-déposer (le système doit d'abord terminer le dépôt)
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this), files, trackIndex, t]
        {
            if (sp != nullptr)
                sp->importFiles (files, trackIndex, t);
        });
    };

    addAndMakeVisible (*arrangeView);

    mixerView = std::make_unique<MixerView> (*edit, vs);
    mixerView->onShowPluginManager = [this] { showPluginManager(); };
    addChildComponent (*mixerView);

    edit->getTransport().addChangeListener (this);

    lastModified = false;
    topBar.setEdit (edit.get(), getProjectName(), false);
    resized();
    updateTitle();

    if (AppSettings::get() != nullptr && ! selfTestMode)
        AppSettings::get()->addRecentProject (projectFile);

    commandManager.commandStatusChanged();
}

void MainComponent::openStartupProject (const juce::String& commandLine)
{
    auto arg = commandLine.unquoted().trim();

    if (arg.endsWithIgnoreCase (".docart") && juce::File::isAbsolutePath (arg) && juce::File (arg).existsAsFile())
        if (openProjectFile (juce::File (arg)))
            return;

    auto last = AppSettings::get()->getLastProject();

    if (last.existsAsFile() && openProjectFile (last))
        return;

    createNewProject ("Mon premier projet");
}

void MainComponent::createNewProject (const juce::String& name, juce::File projectsFolder)
{
    auto legalName = juce::File::createLegalFileName (name.trim());

    if (legalName.isEmpty())
        legalName = "Nouveau projet";

    if (projectsFolder == juce::File())
        projectsFolder = AppSettings::getProjectsFolder();

    projectsFolder.createDirectory();

    auto folder = projectsFolder.getChildFile (legalName);

    if (folder.exists())
        folder = folder.getNonexistentSibling (true);

    if (! folder.createDirectory())
    {
        showInfo ("Nouveau projet", "Impossible de créer le dossier :\n"_fr + folder.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return;
    }

    folder.getChildFile ("Audio").createDirectory();
    auto file = folder.getChildFile (folder.getFileName() + ".docart");

    auto newEdit = EditHelpers::createEditForFile (engine, file, false);

    if (newEdit == nullptr)
    {
        showInfo ("Nouveau projet", "Le projet n'a pas pu être créé."_fr, juce::MessageBoxIconType::WarningIcon);
        return;
    }

    // Une première piste prête à l'emploi
    if (EditHelpers::getTracks (*newEdit).isEmpty())
        EditHelpers::addAudioTrack (*newEdit, nullptr, "Audio 1");

    {
        int i = 0;

        for (auto t : EditHelpers::getTracks (*newEdit))
        {
            t->setName ("Audio " + juce::String (i + 1));
            t->setColour (Theme::trackColour (i));
            ++i;
        }
    }

    setEdit (std::move (newEdit), file);

    // La première piste reçoit la première entrée de la carte son (micro)
    {
        auto inputs = EditHelpers::getWaveInputs (*edit);
        auto tracks = EditHelpers::getTracks (*edit);

        if (! inputs.isEmpty() && ! tracks.isEmpty())
            EditHelpers::setTrackInput (*tracks.getFirst(), inputs.getFirst());
    }

    edit->getUndoManager().clearUndoHistory();
    te::EditFileOperations (*edit).save (false, true, false);
    showMessage ("Nouveau projet créé dans "_fr + folder.getFullPathName());
}

bool MainComponent::openProjectFile (const juce::File& file)
{
    if (! file.existsAsFile())
    {
        showInfo ("Ouvrir", "Ce projet est introuvable :\n" + file.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    auto newEdit = EditHelpers::createEditForFile (engine, file, true);

    if (newEdit == nullptr)
    {
        showInfo ("Ouvrir", "Ce projet n'a pas pu être ouvert :\n"_fr + file.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    setEdit (std::move (newEdit), file);
    showMessage ("Projet ouvert : " + getProjectName());
    return true;
}

void MainComponent::openProjectWithPrompt (const juce::File& file)
{
    if (file == projectFile)
        return;

    maybeSaveChanges ([sp = juce::Component::SafePointer<MainComponent> (this), file] (bool proceed)
    {
        if (sp != nullptr && proceed)
            sp->openProjectFile (file);
    });
}

void MainComponent::saveCurrentProject()
{
    if (edit == nullptr)
        return;

    te::EditFileOperations (*edit).save (true, true, false, [sp = juce::Component::SafePointer<MainComponent> (this)] (bool ok)
    {
        if (sp != nullptr)
        {
            sp->showMessage (ok ? "Projet enregistré"_fr : "Le projet n'a pas pu être enregistré !"_fr);
            sp->updateTitle();
        }
    });
}

void MainComponent::saveCurrentProjectAs()
{
    if (edit == nullptr)
        return;

    askForText ("Enregistrer sous", "Nom de la copie du projet :", getProjectName() + " copie", "Enregistrer",
                [sp = juce::Component::SafePointer<MainComponent> (this)] (juce::String name)
    {
        if (sp == nullptr || name.isEmpty())
            return;

        auto legalName = juce::File::createLegalFileName (name);
        auto folder = AppSettings::getProjectsFolder().getChildFile (legalName);

        if (folder.exists())
            folder = folder.getNonexistentSibling (true);

        if (! folder.createDirectory())
        {
            showInfo ("Enregistrer sous", "Impossible de créer le dossier :\n"_fr + folder.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
            return;
        }

        // On copie les sons du projet, puis le projet lui-même
        auto oldAudio = sp->getProjectFolder().getChildFile ("Audio");

        if (oldAudio.isDirectory())
            oldAudio.copyDirectoryTo (folder.getChildFile ("Audio"));
        else
            folder.getChildFile ("Audio").createDirectory();

        auto newFile = folder.getChildFile (folder.getFileName() + ".docart");
        sp->edit->flushState();

        if (! te::EditFileOperations (*sp->edit).writeToFile (newFile, false))
        {
            showInfo ("Enregistrer sous", "La copie n'a pas pu être enregistrée."_fr, juce::MessageBoxIconType::WarningIcon);
            return;
        }

        sp->edit->resetChangedStatus();
        sp->openProjectFile (newFile);
        sp->showMessage ("Projet enregistré sous : "_fr + newFile.getFullPathName());
    });
}

void MainComponent::askToCreateNewProject()
{
    maybeSaveChanges ([sp = juce::Component::SafePointer<MainComponent> (this)] (bool proceed)
    {
        if (sp == nullptr || ! proceed)
            return;

        int n = 1;
        auto folder = AppSettings::getProjectsFolder();

        while (folder.getChildFile ("Projet " + juce::String (n)).exists())
            ++n;

        askForText ("Nouveau projet", "Nom du projet :", "Projet " + juce::String (n), "Créer"_fr,
                    [sp] (juce::String name)
                    {
                        if (sp != nullptr && name.isNotEmpty())
                            sp->createNewProject (name);
                    });
    });
}

void MainComponent::askToOpenProject()
{
    maybeSaveChanges ([sp = juce::Component::SafePointer<MainComponent> (this)] (bool proceed)
    {
        if (sp == nullptr || ! proceed)
            return;

        auto folder = AppSettings::getProjectsFolder();
        folder.createDirectory();

        sp->fileChooser = std::make_unique<juce::FileChooser> ("Ouvrir un projet DOC ART STUDIO", folder, "*.docart");
        sp->fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [sp] (const juce::FileChooser& fc)
                                      {
                                          if (sp != nullptr && fc.getResult().existsAsFile())
                                              sp->openProjectFile (fc.getResult());
                                      });
    });
}

void MainComponent::maybeSaveChanges (std::function<void (bool)> callback)
{
    if (edit == nullptr || ! edit->hasChangedSinceSaved())
    {
        callback (true);
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle ("Enregistrer les modifications ?")
                                    .withMessage ("Le projet « "_fr + getProjectName() + " » a été modifié.\nVeux-tu enregistrer les modifications ?"_fr)
                                    .withButton ("Enregistrer", 1)
                                    .withButton ("Ne pas enregistrer", 2)
                                    .withButton ("Annuler", 0)
                                    .withAssociatedComponent (this),
                                  [sp = juce::Component::SafePointer<MainComponent> (this), callback] (int result)
                                  {
                                      if (sp == nullptr)
                                          return;

                                      if (result == 1)
                                      {
                                          te::EditFileOperations (*sp->edit).save (true, true, false);
                                          callback (true);
                                      }
                                      else
                                      {
                                          callback (result == 2);
                                      }
                                  });
}

void MainComponent::tryToQuit (std::function<void()> quitNow)
{
    if (edit != nullptr && edit->getTransport().isRecording())
        edit->getTransport().stop (false, false);

    maybeSaveChanges ([quitNow] (bool proceed)
    {
        if (proceed)
            quitNow();
    });
}

//==============================================================================
// Pistes, import, clips
//==============================================================================
void MainComponent::addTrack()
{
    if (edit == nullptr)
        return;

    edit->getUndoManager().beginNewTransaction ("Ajouter une piste");

    if (auto t = EditHelpers::addAudioTrack (*edit, nullptr))
    {
        // Comme dans Cubase : la nouvelle piste écoute déjà la première entrée de la carte son
        auto inputs = EditHelpers::getWaveInputs (*edit);

        if (! inputs.isEmpty())
            EditHelpers::setTrackInput (*t, inputs.getFirst());

        arrangeView->getViewState().setSelectedTrack (t);
        showMessage ("Piste « "_fr + t->getName() + " » ajoutée"_fr);
    }
}

void MainComponent::deleteTrack (te::AudioTrack& t)
{
    juce::ReferenceCountedObjectPtr<te::AudioTrack> track (&t);

    auto doDelete = [sp = juce::Component::SafePointer<MainComponent> (this), track]
    {
        if (sp == nullptr || sp->edit == nullptr || te::findAudioTrackForID (*sp->edit, track->itemID) == nullptr)
            return;

        sp->edit->getUndoManager().beginNewTransaction ("Supprimer la piste");
        sp->selectionManager.deselectAll();

        for (auto p : track->pluginList)
            if (p->windowState != nullptr)
                p->windowState->closeWindowExplicitly();

        sp->edit->deleteTrack (track.get());
        sp->showMessage ("Piste supprimée (Cmd+Z pour annuler)"_fr);
    };

    if (t.getClips().isEmpty())
    {
        doDelete();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle ("Supprimer la piste")
                                    .withMessage ("Supprimer la piste « "_fr + t.getName() + " » et ses clips ?"_fr)
                                    .withButton ("Supprimer", 1)
                                    .withButton ("Annuler", 0)
                                    .withAssociatedComponent (this),
                                  [doDelete] (int result) { if (result == 1) doDelete(); });
}

void MainComponent::renameClip (te::Clip& c)
{
    te::Clip::Ptr clip (&c);

    askForText ("Renommer le clip", "Nouveau nom :", clip->getName(), "Renommer", [clip] (juce::String name)
    {
        if (name.isNotEmpty())
        {
            clip->edit.getUndoManager().beginNewTransaction ("Renommer le clip");
            clip->setName (name);
        }
    });
}

void MainComponent::importAudioWithChooser()
{
    if (edit == nullptr)
        return;

    fileChooser = std::make_unique<juce::FileChooser> ("Importer des fichiers audio",
                                                       juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       EditHelpers::getImportWildcard());

    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectMultipleItems,
                              [sp = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
                              {
                                  if (sp == nullptr || sp->edit == nullptr)
                                      return;

                                  juce::StringArray files;

                                  for (auto& f : fc.getResults())
                                      files.add (f.getFullPathName());

                                  if (files.isEmpty())
                                      return;

                                  // Sur la piste sélectionnée si elle est vide, sinon sur de nouvelles pistes
                                  auto tracks = EditHelpers::getTracks (*sp->edit);
                                  int startIndex = tracks.size();

                                  if (auto sel = sp->arrangeView->getViewState().getSelectedTrack())
                                      if (sel->getClips().isEmpty())
                                          startIndex = tracks.indexOf (sel);

                                  sp->importFiles (files, startIndex, sp->edit->getTransport().getPosition());
                              });
}

void MainComponent::importFiles (const juce::StringArray& files, int startTrackIndex, te::TimePosition time)
{
    if (edit == nullptr || files.isEmpty())
        return;

    edit->getUndoManager().beginNewTransaction ("Importer");
    juce::StringArray failures;
    int trackIndex = juce::jmax (0, startTrackIndex);
    int numImported = 0;

    for (auto& path : files)
    {
        juce::File f (path);
        auto prepared = EditHelpers::prepareAudioFileForProject (engine, f, getProjectFolder());

        if (prepared == juce::File())
        {
            failures.add (f.getFileName());
            continue;
        }

        auto tracks = EditHelpers::getTracks (*edit);
        te::AudioTrack* track = nullptr;

        if (juce::isPositiveAndBelow (trackIndex, tracks.size()))
            track = tracks[trackIndex];
        else
            track = EditHelpers::addAudioTrack (*edit, nullptr, f.getFileNameWithoutExtension());

        if (track == nullptr)
        {
            failures.add (f.getFileName());
            continue;
        }

        // Une piste vide encore nommée "Audio N" prend le nom du fichier
        const auto trackName = track->getName();

        if (track->getClips().isEmpty()
             && (trackName.startsWith ("Audio ") || trackName.startsWith ("Track ") || trackName.startsWith ("Piste ")))
            track->setName (f.getFileNameWithoutExtension());

        if (EditHelpers::insertAudioFile (*track, prepared, time) != nullptr)
            ++numImported;
        else
            failures.add (f.getFileName());

        ++trackIndex;
    }

    if (numImported > 0)
    {
        showMessage (juce::String (numImported) + (numImported > 1 ? " fichiers importés"_fr : " fichier importé"_fr));

        // Si le projet était vide, on cadre tout de suite sur les nouveaux clips
        if (arrangeView != nullptr)
            juce::Timer::callAfterDelay (50, [sp = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (sp != nullptr && sp->arrangeView != nullptr && sp->arrangeView->getViewState().viewStart <= 0.0)
                    sp->arrangeView->zoomToFitProject();
            });
    }

    if (! failures.isEmpty())
        showInfo ("Importation", "Ces fichiers n'ont pas pu être importés :\n\n"_fr + failures.joinIntoString ("\n"),
                  juce::MessageBoxIconType::WarningIcon);
}

//==============================================================================
// Transport
//==============================================================================
void MainComponent::toggleRecord()
{
    if (edit == nullptr)
        return;

    auto& transport = edit->getTransport();

    if (transport.isRecording())
    {
        transport.stop (false, false);
        return;
    }

    bool anyArmed = false;

    for (auto t : EditHelpers::getTracks (*edit))
        anyArmed = anyArmed || EditHelpers::isArmed (*t);

    if (! anyArmed)
    {
        // Aucune piste armée : on arme la piste sélectionnée
        auto sel = arrangeView->getViewState().getSelectedTrack();

        if (sel == nullptr)
            sel = EditHelpers::addAudioTrack (*edit, nullptr, "Voix");

        if (sel != nullptr)
        {
            EditHelpers::setArmed (*sel, true);
            anyArmed = EditHelpers::isArmed (*sel);

            if (anyArmed)
                showMessage ("Piste « "_fr + sel->getName() + " » armée pour l'enregistrement"_fr);
        }

        if (! anyArmed)
        {
            showInfo ("Enregistrement", "Aucune entrée audio n'est disponible.\n\n"_fr
                                        "Branche ta carte son, puis choisis-la dans Studio > Configuration du studio.",
                      juce::MessageBoxIconType::WarningIcon);
            return;
        }
    }

    transport.record (false);
}

void MainComponent::toggleLoopMode()
{
    if (edit == nullptr)
        return;

    auto& transport = edit->getTransport();

    if (! transport.looping.get() && transport.getLoopRange().getLength() <= 0_td)
    {
        // Pas encore de zone : on boucle sur la sélection, sinon sur 4 mesures depuis la tête de lecture
        if (! EditHelpers::getSelectedClips (selectionManager).isEmpty())
        {
            setLoopToSelection();
            return;
        }

        auto& vs = arrangeView->getViewState();
        auto start = vs.snapTime (transport.getPosition(), true);
        auto startBeat = edit->tempoSequence.toBeats (start);
        auto end = edit->tempoSequence.toTime (startBeat + te::BeatDuration::fromBeats (4.0 * EditHelpers::getTimeSigNumerator (*edit)));
        transport.setLoopRange (te::TimeRange (start, end));
    }

    transport.looping = ! transport.looping.get();
}

void MainComponent::setLoopToSelection()
{
    auto clips = EditHelpers::getSelectedClips (selectionManager);

    if (clips.isEmpty() || edit == nullptr)
        return;

    auto range = clips.getFirst()->getPosition().time;

    for (auto c : clips)
        range = range.getUnionWith (c->getPosition().time);

    edit->getTransport().setLoopRange (range);
    edit->getTransport().looping = true;
    showMessage ("Boucle sur la sélection"_fr);
}

//==============================================================================
// Fenêtres
//==============================================================================
void MainComponent::showExportWindow()
{
    if (edit == nullptr)
        return;

    auto file = getProjectFolder().getChildFile ("Mixdowns").getChildFile (getProjectName() + ".wav");
    showPanelWindow ("Exporter le mixage", new ExportPanel (*edit, file), this, false);
}

void MainComponent::showStudioSetup()
{
    showPanelWindow ("Configuration du studio", new StudioSetupPanel (engine), this);
}

void MainComponent::showPluginManager()
{
    showPanelWindow ("Gestionnaire de plugins", new PluginManagerPanel (engine), this);
}

void MainComponent::showAbout()
{
    showInfo ("DOC ART STUDIO",
              "Version " DOCART_VERSION "\n\n"
              "Le DAW de DOC ART, inspiré des grands studios.\n"_fr
              "Moteur audio : Tracktion Engine (GPL v3) et JUCE (AGPL v3).\n"
              "Police : Inter (SIL Open Font License).\n\n"
              "Logiciel libre sous licence GPL v3.");
}

void MainComponent::showMessage (const juce::String& m)
{
    statusBar.showMessage (m);
}

void MainComponent::updateTitle()
{
    const bool modified = edit != nullptr && edit->hasChangedSinceSaved();
    auto title = juce::String ("DOC ART STUDIO");

    if (edit != nullptr)
        title << "  -  " << getProjectName() << (modified ? " *" : "");

    if (title != lastTitle)
    {
        lastTitle = title;

        if (onTitleChanged)
            onTitleChanged (title);
    }

    if (modified != lastModified)
    {
        lastModified = modified;
        topBar.setProjectName (getProjectName(), modified);
    }
}

void MainComponent::timerCallback()
{
    updateTitle();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (edit != nullptr && source == &edit->getTransport())
    {
        const bool recording = edit->getTransport().isRecording();

        if (wasRecording && ! recording)
        {
            // Fin d'enregistrement : on sauvegarde le projet pour ne pas perdre la prise
            juce::Timer::callAfterDelay (600, [sp = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (sp != nullptr && sp->edit != nullptr && ! sp->edit->getTransport().isRecording())
                {
                    te::EditFileOperations (*sp->edit).save (false, true, false);
                    sp->showMessage ("Prise enregistrée et projet sauvegardé"_fr);
                }
            });
        }

        wasRecording = recording;
    }

    commandManager.commandStatusChanged();
}

//==============================================================================
// Commandes, raccourcis et menus
//==============================================================================
void MainComponent::getAllCommands (juce::Array<juce::CommandID>& c)
{
    using namespace CommandIDs;
    const juce::CommandID ids[] = { newProject, openProject, saveProject, saveProjectAs, showProjectFolder, importAudio, exportMix,
                                    undo, redo, deleteSelection, splitAtPlayhead, duplicate, selectAllClips,
                                    addAudioTrack, deleteSelectedTrack,
                                    playStop, stop, record, goToStart, toggleLoop, toggleMetronome, toggleSnap, loopSelection,
                                    toggleMixer, zoomIn, zoomOut, zoomToFit,
                                    studioSetup, pluginManager, about };
    c.addArray (ids, juce::numElementsInArray (ids));
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace CommandIDs;
    const auto cmd = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;
    const bool hasEdit = edit != nullptr;
    const bool hasSelection = ! EditHelpers::getSelectedClips (selectionManager).isEmpty();

    switch (id)
    {
        case newProject:        info.setInfo ("Nouveau projet...", "Créer un nouveau projet"_fr, "Fichier", 0);
                                info.addDefaultKeypress ('n', cmd); break;
        case openProject:       info.setInfo ("Ouvrir un projet...", "Ouvrir un projet", "Fichier", 0);
                                info.addDefaultKeypress ('o', cmd); break;
        case saveProject:       info.setInfo ("Enregistrer", "Enregistrer le projet", "Fichier", 0);
                                info.addDefaultKeypress ('s', cmd); info.setActive (hasEdit); break;
        case saveProjectAs:     info.setInfo ("Enregistrer sous...", "Enregistrer une copie du projet", "Fichier", 0);
                                info.addDefaultKeypress ('s', cmd | shift); info.setActive (hasEdit); break;
        case showProjectFolder: info.setInfo ("Afficher le dossier du projet", "Ouvrir le dossier du projet", "Fichier", 0);
                                info.setActive (hasEdit); break;
        case importAudio:       info.setInfo ("Importer des fichiers audio...", "WAV, MP3, AIFF, M4A, FLAC...", "Fichier", 0);
                                info.addDefaultKeypress ('i', cmd); info.setActive (hasEdit); break;
        case exportMix:         info.setInfo ("Exporter le mixage...", "Exporter en WAV, AIFF ou FLAC", "Fichier", 0);
                                info.addDefaultKeypress ('e', cmd); info.setActive (hasEdit); break;

        case undo:              info.setInfo ("Annuler", "Annuler", "Édition"_fr, 0);
                                info.addDefaultKeypress ('z', cmd);
                                info.setActive (hasEdit && edit->getUndoManager().canUndo()); break;
        case redo:              info.setInfo ("Rétablir"_fr, "Rétablir"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('z', cmd | shift);
                               #if ! JUCE_MAC
                                info.addDefaultKeypress ('y', cmd);
                               #endif
                                info.setActive (hasEdit && edit->getUndoManager().canRedo()); break;
        case deleteSelection:   info.setInfo ("Supprimer", "Supprimer les clips sélectionnés"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::deleteKey, 0);
                                info.addDefaultKeypress (juce::KeyPress::backspaceKey, 0);
                                info.setActive (hasSelection); break;
        case splitAtPlayhead:   info.setInfo ("Couper à la tête de lecture"_fr, "Couper les clips à la tête de lecture"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('x', 0); info.setActive (hasEdit); break;
        case duplicate:         info.setInfo ("Dupliquer", "Dupliquer les clips sélectionnés"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('d', cmd); info.setActive (hasSelection); break;
        case selectAllClips:    info.setInfo ("Tout sélectionner"_fr, "Sélectionner tous les clips"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('a', cmd); info.setActive (hasEdit); break;

        case addAudioTrack:     info.setInfo ("Ajouter une piste audio", "Ajouter une piste audio", "Projet", 0);
                                info.addDefaultKeypress ('t', cmd); info.setActive (hasEdit); break;
        case deleteSelectedTrack: info.setInfo ("Supprimer la piste sélectionnée"_fr, "Supprimer la piste", "Projet", 0);
                                info.setActive (hasEdit && arrangeView != nullptr && arrangeView->getViewState().getSelectedTrack() != nullptr); break;

        case playStop:          info.setInfo ("Lecture / Stop", "Lecture / Stop", "Transport", 0);
                                info.addDefaultKeypress (juce::KeyPress::spaceKey, 0);
                                info.setActive (hasEdit); break;
        case stop:              info.setInfo ("Stop", "Stop", "Transport", 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPad0, 0); info.setActive (hasEdit); break;
        case record:            info.setInfo ("Enregistrer", "Enregistrer", "Transport", 0);
                                info.addDefaultKeypress ('r', 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPadMultiply, 0);
                                info.setActive (hasEdit);
                                info.setTicked (hasEdit && edit->getTransport().isRecording()); break;
        case goToStart:         info.setInfo ("Revenir au début"_fr, "Revenir au début"_fr, "Transport", 0);
                                info.addDefaultKeypress (juce::KeyPress::homeKey, 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPadDecimalPoint, 0);
                                info.addDefaultKeypress (',', 0); info.setActive (hasEdit); break;
        case toggleLoop:        info.setInfo ("Boucle", "Activer / désactiver la boucle"_fr, "Transport", 0);
                                info.addDefaultKeypress ('l', 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPadDivide, 0);
                                info.setActive (hasEdit);
                                info.setTicked (hasEdit && edit->getTransport().looping.get()); break;
        case loopSelection:     info.setInfo ("Boucler sur la sélection"_fr, "Boucler sur les clips sélectionnés"_fr, "Transport", 0);
                                info.addDefaultKeypress ('p', 0); info.setActive (hasSelection); break;
        case toggleMetronome:   info.setInfo ("Métronome"_fr, "Activer / désactiver le métronome"_fr, "Transport", 0);
                                info.addDefaultKeypress ('c', 0); info.setActive (hasEdit);
                                info.setTicked (hasEdit && edit->clickTrackEnabled.get()); break;
        case toggleSnap:        info.setInfo ("Grille magnétique"_fr, "Caler les clips sur les temps", "Édition"_fr, 0);
                                info.addDefaultKeypress ('j', 0); info.setActive (hasEdit);
                                info.setTicked (arrangeView != nullptr && arrangeView->getViewState().snapEnabled); break;

        case toggleMixer:       info.setInfo ("Console de mixage", "Afficher / masquer la console", "Affichage", 0);
                                info.addDefaultKeypress (juce::KeyPress::F3Key, 0); info.setTicked (mixerVisible); break;
        case zoomIn:            info.setInfo ("Zoom avant", "Zoom avant", "Affichage", 0);
                                info.addDefaultKeypress ('h', 0); info.setActive (hasEdit); break;
        case zoomOut:           info.setInfo ("Zoom arrière"_fr, "Zoom arrière"_fr, "Affichage", 0);
                                info.addDefaultKeypress ('g', 0); info.setActive (hasEdit); break;
        case zoomToFit:         info.setInfo ("Voir tout le projet", "Adapter le zoom au projet", "Affichage", 0);
                                info.addDefaultKeypress ('f', shift); info.setActive (hasEdit); break;

        case studioSetup:       info.setInfo ("Configuration du studio...", "Carte son, entrées et sorties"_fr, "Studio", 0); break;
        case pluginManager:     info.setInfo ("Gestionnaire de plugins...", "Rechercher les plugins VST3 / AU", "Studio", 0); break;
        case about:             info.setInfo ("À propos de DOC ART STUDIO"_fr, "À propos"_fr, "Aide", 0); break;
        default: break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    using namespace CommandIDs;

    switch (info.commandID)
    {
        case newProject:        askToCreateNewProject(); return true;
        case openProject:       askToOpenProject(); return true;
        case studioSetup:       showStudioSetup(); return true;
        case pluginManager:     showPluginManager(); return true;
        case about:             showAbout(); return true;
        case toggleMixer:       mixerVisible = ! mixerVisible; topBar.setMixerVisible (mixerVisible); resized(); return true;
        default: break;
    }

    if (edit == nullptr)
        return false;

    auto& transport = edit->getTransport();
    auto& vs = arrangeView->getViewState();

    switch (info.commandID)
    {
        case saveProject:       saveCurrentProject(); break;
        case saveProjectAs:     saveCurrentProjectAs(); break;
        case showProjectFolder: getProjectFolder().revealToUser(); break;
        case importAudio:       importAudioWithChooser(); break;
        case exportMix:         showExportWindow(); break;

        case undo:              transport.stop (false, false); edit->getUndoManager().undo(); break;
        case redo:              transport.stop (false, false); edit->getUndoManager().redo(); break;
        case deleteSelection:   EditHelpers::deleteSelectedClips (*edit, selectionManager); break;
        case splitAtPlayhead:
        {
            const int n = EditHelpers::splitAtPlayhead (*edit, selectionManager, vs.getSelectedTrack());
            showMessage (n > 0 ? "Clip coupé à la tête de lecture"_fr : "Aucun clip sous la tête de lecture"_fr);
            break;
        }
        case duplicate:         EditHelpers::duplicateSelectedClips (*edit, selectionManager); break;
        case selectAllClips:
        {
            selectionManager.deselectAll();

            for (auto t : EditHelpers::getTracks (*edit))
                for (auto c : t->getClips())
                    selectionManager.addToSelection (c);

            break;
        }

        case addAudioTrack:     addTrack(); break;
        case deleteSelectedTrack:
            if (auto t = vs.getSelectedTrack())
                deleteTrack (*t);
            break;

        case playStop:
            if (transport.isPlaying())
                transport.stop (false, false);
            else
                transport.play (false);
            break;

        case stop:
            if (transport.isPlaying())
                transport.stop (false, false);
            else
                transport.setPosition (0_tp);
            break;

        case record:            toggleRecord(); break;
        case goToStart:
            transport.setPosition (transport.looping.get() ? transport.getLoopRange().getStart() : 0_tp);
            arrangeView->scrollToPlayhead();
            break;
        case toggleLoop:        toggleLoopMode(); break;
        case loopSelection:     setLoopToSelection(); break;
        case toggleMetronome:
            edit->clickTrackEnabled = ! edit->clickTrackEnabled.get();
            showMessage (edit->clickTrackEnabled.get() ? "Métronome activé"_fr : "Métronome désactivé"_fr);
            break;
        case toggleSnap:
            vs.setSnapEnabled (! vs.snapEnabled);
            AppSettings::get()->setBool ("snap", vs.snapEnabled);
            topBar.setSnapEnabled (vs.snapEnabled);
            showMessage (vs.snapEnabled ? "Grille magnétique activée"_fr : "Grille magnétique désactivée"_fr);
            break;

        case zoomIn:            vs.zoom (1.5, vs.timeToX (transport.getPosition())); break;
        case zoomOut:           vs.zoom (1.0 / 1.5, vs.timeToX (transport.getPosition())); break;
        case zoomToFit:         arrangeView->zoomToFitProject(); break;
        default:                return false;
    }

    commandManager.commandStatusChanged();
    return true;
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "Fichier", "Édition"_fr, "Projet", "Transport", "Affichage", "Studio", "Aide" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    using namespace CommandIDs;
    juce::PopupMenu m;
    auto* cm = &commandManager;

    switch (index)
    {
        case 0:
        {
            m.addCommandItem (cm, newProject);
            m.addCommandItem (cm, openProject);

            juce::PopupMenu recent;
            auto list = AppSettings::get()->getRecentProjects();

            for (auto& path : list)
            {
                juce::File f (path);

                if (f.existsAsFile())
                    recent.addItem (f.getFileNameWithoutExtension(), [sp = juce::Component::SafePointer<MainComponent> (this), f]
                    {
                        if (sp != nullptr)
                            sp->openProjectWithPrompt (f);
                    });
            }

            m.addSubMenu ("Projets récents"_fr, recent, recent.getNumItems() > 0);
            m.addSeparator();
            m.addCommandItem (cm, saveProject);
            m.addCommandItem (cm, saveProjectAs);
            m.addCommandItem (cm, showProjectFolder);
            m.addSeparator();
            m.addCommandItem (cm, importAudio);
            m.addCommandItem (cm, exportMix);
           #if ! JUCE_MAC
            m.addSeparator();
            m.addCommandItem (cm, juce::StandardApplicationCommandIDs::quit);
           #endif
            break;
        }

        case 1:
            m.addCommandItem (cm, undo);
            m.addCommandItem (cm, redo);
            m.addSeparator();
            m.addCommandItem (cm, splitAtPlayhead);
            m.addCommandItem (cm, duplicate);
            m.addCommandItem (cm, deleteSelection);
            m.addCommandItem (cm, selectAllClips);
            m.addSeparator();
            m.addCommandItem (cm, toggleSnap);
            break;

        case 2:
            m.addCommandItem (cm, addAudioTrack);
            m.addCommandItem (cm, deleteSelectedTrack);
            break;

        case 3:
            m.addCommandItem (cm, playStop);
            m.addCommandItem (cm, stop);
            m.addCommandItem (cm, record);
            m.addCommandItem (cm, goToStart);
            m.addSeparator();
            m.addCommandItem (cm, toggleLoop);
            m.addCommandItem (cm, loopSelection);
            m.addCommandItem (cm, toggleMetronome);

            if (edit != nullptr)
            {
                juce::PopupMenu countIn;
                const auto mode = edit->getCountInMode();
                auto add = [&] (const juce::String& name, te::Edit::CountIn value)
                {
                    countIn.addItem (name, true, mode == value, [sp = juce::Component::SafePointer<MainComponent> (this), value]
                    {
                        if (sp != nullptr && sp->edit != nullptr)
                            sp->edit->setCountInMode (value);
                    });
                };

                add ("Aucun", te::Edit::CountIn::none);
                add ("1 mesure", te::Edit::CountIn::oneBar);
                add ("2 mesures", te::Edit::CountIn::twoBar);
                m.addSubMenu ("Décompte avant l'enregistrement"_fr, countIn);
            }
            break;

        case 4:
            m.addCommandItem (cm, toggleMixer);
            m.addSeparator();
            m.addCommandItem (cm, zoomIn);
            m.addCommandItem (cm, zoomOut);
            m.addCommandItem (cm, zoomToFit);
            break;

        case 5:
            m.addCommandItem (cm, studioSetup);
            m.addCommandItem (cm, pluginManager);
            break;

        case 6:
            m.addCommandItem (cm, about);
            break;

        default:
            break;
    }

    return m;
}
