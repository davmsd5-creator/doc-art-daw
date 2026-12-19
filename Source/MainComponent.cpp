#include "MainComponent.h"
#include "Routing.h"
#include "AutomationActions.h"
#include "AddTrackDialog.h"
#include "Markers.h"
#include "Shortcuts.h"
#include "EffectChains.h"
#include "PresetLibrary.h"
#include "Mixer.h"
#include "ProjectSafety.h"
#include "HistoryPanel.h"
#include "Browser.h"

#ifndef DOCART_BUILD_NUMBER
 #define DOCART_BUILD_NUMBER 0
#endif

//==============================================================================
MainComponent::MainComponent (te::Engine& e, juce::ApplicationCommandManager& cm, DocArtUIBehaviour& ui)
    : engine (e), commandManager (cm), uiBehaviour (ui)
{
    uiBehaviour.onMessage = [this] (const juce::String& m) { showMessage (m); };

    // Pas de MIDI dans le studio pour l'instant : on ne cherche pas les appareils MIDI toutes les 4 secondes
    // (chaque changement trouvé obligeait le moteur à reconstruire ses appareils, ce qui coupait la lecture)
    engine.getDeviceManager().setMidiDeviceScanIntervalSeconds (0);

    transportBar.setEngine (&engine);
    addAndMakeVisible (transportBar);
    addAndMakeVisible (statusBar);
    addAndMakeVisible (startScreen);

    startScreen.onCreate = [this] (VocalSession::Settings s)
    {
        maybeSaveChanges ([sp = juce::Component::SafePointer<MainComponent> (this), s] (bool proceed)
        {
            if (sp != nullptr && proceed)
                sp->createSession (s);
        });
    };

    startScreen.onOpenRecent = [this] (juce::File f) { openProjectWithPrompt (f); };
    startScreen.onBrowse = [this] { askToOpenProject(); };
    startScreen.onBack = [this]
    {
        startScreen.setVisible (false);
        resized();
    };

   #if ! JUCE_MAC
    menuBar = std::make_unique<juce::MenuBarComponent> (this);
    addAndMakeVisible (*menuBar);
   #endif

    setApplicationCommandManagerToWatch (&commandManager);

    // Entrées : pas d'écoute automatique, prises en WAV 24 bits qui remplacent l'ancien son dessous
    EditHelpers::prepareWaveInputs (engine);
    engine.getDeviceManager().addChangeListener (this);
    engine.getPluginManager().knownPluginList.addChangeListener (this);

    // Premier lancement : décompte d'une mesure avant d'enregistrer
    if (AppSettings::get() != nullptr && ! AppSettings::get()->getBool ("countInDefaultSet", false))
    {
        engine.getPropertyStorage().setProperty (te::SettingID::countInMode, (int) te::Edit::CountIn::oneBar);
        AppSettings::get()->setBool ("countInDefaultSet", true);
    }

    setSize (1360, 860);
    startTimerHz (4);
}

MainComponent::~MainComponent()
{
    uiBehaviour.onMessage = nullptr;
    stopTimer();
    engine.getDeviceManager().removeChangeListener (this);
    engine.getPluginManager().knownPluginList.removeChangeListener (this);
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

    transportBar.setBounds (r.removeFromTop (62));
    statusBar.setBounds (r.removeFromBottom (26));

    if (startScreen.isVisible() || arrangeView == nullptr)
    {
        startScreen.setBounds (r);

        if (arrangeView != nullptr)
            arrangeView->setVisible (false);

        if (mixerView != nullptr)
            mixerView->setVisible (false);

        if (inspector != nullptr)
            inspector->setVisible (false);
    }
    else
    {
        if (mixerView != nullptr)
        {
            mixerView->setVisible (mixerShown);
            mixerView->setBounds (r);
        }

        // L'inspecteur, à gauche des pistes (la console a déjà toutes les tranches)
        if (inspector != nullptr)
        {
            inspector->setVisible (inspectorShown && ! mixerShown);

            if (inspector->isVisible())
                inspector->setBounds (r.removeFromLeft (TrackInspector::inspectorWidth));
        }

        arrangeView->setVisible (! mixerShown);
        arrangeView->setBounds (r);
    }

    transportBar.setMixerShown (mixerShown && ! startScreen.isVisible());
    transportBar.setInspectorShown (inspector != nullptr && inspector->isVisible());
}

void MainComponent::setInspectorShown (bool shouldShow)
{
    inspectorShown = shouldShow;

    // Gardé dans la session (sans passer par Cmd+Z) : un ancien projet sans ce réglage l'affiche
    if (edit != nullptr)
        edit->state.setProperty ("docartInspector", shouldShow ? 1 : 0, nullptr);

    if (shouldShow && mixerShown)
        mixerShown = false;

    resized();
    commandManager.commandStatusChanged();
}

void MainComponent::showExportDialog()
{
    if (edit == nullptr || exportPanel != nullptr)
        return;

    edit->getTransport().stop (false, false);

    auto* panel = new ExportPanel (*edit, projectFile);
    exportPanel = panel;
    panel->onFinished = [this] (const Export::Result& r)
    {
        showMessage (r.ok ? "Export terminé : "_fr + juce::String (r.files.size()) + (r.files.size() > 1 ? " fichiers" : " fichier")
                                + (r.summary.isNotEmpty() ? " - " + r.summary : juce::String())
                          : r.error);
    };

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (panel);
    o.dialogTitle = "Exporter le mix et les pistes";
    o.dialogBackgroundColour = Theme::surface1;
    o.componentToCentreAround = this;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::closeExportDialog()
{
    if (exportPanel != nullptr)
        if (auto* dw = exportPanel->findParentComponentOfClass<juce::DialogWindow>())
            delete dw;
}

//==============================================================================
// Accorder (V3) : l'éditeur de notes
//==============================================================================
void MainComponent::showNoteEditor (te::Clip& c)
{
    if (edit == nullptr || &c.edit != edit.get())
        return;

    if (auto reason = Tuning::canTune (c); reason.isNotEmpty())
    {
        showMessage (reason);
        return;
    }

    if (noteEditor != nullptr)
    {
        if (noteEditor->getClip() == &c)
        {
            if (auto* dw = noteEditor->findParentComponentOfClass<juce::DialogWindow>())
                dw->toFront (true);

            return;
        }

        closeNoteEditor (true);
    }

    auto* editor = new NoteEditor (*dynamic_cast<te::WaveAudioClip*> (&c));
    noteEditor = editor;
    editor->onMessage = [sp = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& text)
    {
        if (sp != nullptr)
            sp->showMessage (text);
    };

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (editor);
    o.dialogTitle = "Accorder - " + c.getName();
    o.dialogBackgroundColour = Theme::surface1;
    o.componentToCentreAround = this;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.useBottomRightCornerResizer = false;

    if (auto* dw = o.launchAsync())
    {
        dw->setResizeLimits (800, 500, 4000, 3000);
        editor->grabKeyboardFocus();
    }

    showMessage ("Accorder : glisse les notes (tu les entends bouger), N pour écouter, O pour comparer à l'origine, puis « Appliquer à la prise ». La prise d'origine est gardée."_fr);
}

void MainComponent::closeNoteEditor (bool applyChanges)
{
    if (noteEditor != nullptr)
    {
        noteEditor->setApplyOnClose (applyChanges);

        if (auto* dw = noteEditor->findParentComponentOfClass<juce::DialogWindow>())
            delete dw;
    }
}

void MainComponent::alignSelectedOnLead()
{
    if (edit == nullptr)
        return;

    auto* lead = VocalSession::findTrack (*edit, VocalSession::Role::lead);

    if (lead == nullptr)
    {
        showMessage ("Pas de piste Lead dans la session : clic droit sur un clip > Aligner sur une autre piste."_fr);
        return;
    }

    juce::Array<te::WaveAudioClip*> clips;

    for (auto c : ClipEdit::getSelected (selectionManager))
        if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
            if (wc->getTrack() != lead)
                clips.add (wc);

    if (clips.isEmpty())
    {
        showMessage ("Choisis les clips à caler sur le lead (doublures, chœurs, backs), puis Alt+L."_fr);
        return;
    }

    juce::MouseCursor::showWaitCursor();
    showMessage (Align::alignClips (clips, *lead, Align::getStrength()));
    juce::MouseCursor::hideWaitCursor();
}

void MainComponent::reduceSelectedBreaths (float gainDb)
{
    if (edit == nullptr)
        return;

    juce::Array<te::WaveAudioClip*> clips;

    for (auto c : ClipEdit::getSelected (selectionManager))
        if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
            clips.add (wc);

    if (clips.isEmpty())
    {
        showMessage ("Choisis d'abord les clips de voix dont il faut baisser les respirations, puis Alt+B."_fr);
        return;
    }

    juce::MouseCursor::showWaitCursor();
    auto r = Clean::reduceBreaths (*edit, clips, gainDb);
    juce::MouseCursor::hideWaitCursor();

    selectionManager.deselectAll();

    for (auto c : r.breathClips)
        selectionManager.addToSelection (c);

    showMessage (r.message);
}

void MainComponent::tuneSelectedClip()
{
    if (edit == nullptr)
        return;

    for (auto c : ClipEdit::getSelected (selectionManager))
    {
        if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr)
        {
            showNoteEditor (*c);
            return;
        }
    }

    showMessage ("Choisis d'abord le clip de voix à accorder (clic dessus), puis Alt+A. Ou double-clic sur le clip."_fr);
}

void MainComponent::setMixerShown (bool shouldShow)
{
    mixerShown = shouldShow && mixerView != nullptr;
    resized();
    commandManager.commandStatusChanged();
}

//==============================================================================
// Session
//==============================================================================
void MainComponent::closeEdit()
{
    if (edit == nullptr)
        return;

    closeExportDialog();
    closeNoteEditor (false);
    closeMasterPanel();
    closeSilencePanel();
    automationWriter.reset();
    autosaveTimer.stopTimer();
    ProjectSafety::markClosed();
    edit->getTransport().removeChangeListener (this);
    edit->getTransport().stop (false, true);

    for (auto* ws : te::PluginWindowState::getAllWindows (*edit))
        ws->hideWindowForShutdown();

    selectionManager.deselectAll();
    transportBar.setEdit (nullptr);
    mixerView.reset();
    inspector.reset();
    arrangeView.reset();

    uiBehaviour.currentEdit = nullptr;
    uiBehaviour.currentSelection = nullptr;
    edit.reset();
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
    Automation::prepareEdit (*edit);   // l'automation peut s'écrire (chaque piste choisit par son mode)
    automationWriter = std::make_unique<Automation::Writer> (*edit);

    // Sécurité : le témoin « session ouverte » et la sauvegarde automatique toutes les 2 minutes
    ProjectSafety::markOpen (projectFile);

    if (! selfTestMode)
        autosaveTimer.startTimer (ProjectSafety::autosaveMinutes * 60 * 1000);

    // Les prises sont enregistrées en WAV 24 bits
    for (auto* wip : engine.getDeviceManager().getWaveInputDevices())
        if (wip->getBitDepth() != 24)
            wip->setBitDepth (24);

    edit->getTransport().ensureContextAllocated();

    arrangeView = std::make_unique<ArrangeView> (*edit, selectionManager);
    arrangeView->getViewState().showMessage = [this] (const juce::String& m) { showMessage (m); };
    arrangeView->getViewState().inputMonitor = &inputMonitor;

    auto& canvas = arrangeView->getCanvas();
    canvas.onImportBeatClicked = [this] { importBeatWithChooser(); };
    canvas.onFilesDropped = [this] (const juce::StringArray& files, te::AudioTrack* track, te::TimePosition t)
    {
        // On importe juste après le glisser-déposer (le système doit d'abord terminer le dépôt)
        juce::ReferenceCountedObjectPtr<te::AudioTrack> trackPtr (track);

        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this), files, trackPtr, t]
        {
            if (sp != nullptr && sp->edit != nullptr)
                sp->importFiles (files, trackPtr.get(), t, false);
        });
    };

    addAndMakeVisible (*arrangeView);
    mixerView = std::make_unique<MixerView> (arrangeView->getViewState());
    addChildComponent (*mixerView);
    inspector = std::make_unique<TrackInspector> (arrangeView->getViewState());
    addChildComponent (*inspector);
    inspectorShown = (int) edit->state.getProperty ("docartInspector", 1) != 0;
    startScreen.setVisible (false);

    edit->getTransport().addChangeListener (this);
    transportBar.setEdit (edit.get());

    lastModified = false;
    wasRecording = false;
    mixerShown = false;
    resized();
    updateTitle();
    transportBar.setSessionName (getProjectName(), false);

    if (AppSettings::get() != nullptr && ! selfTestMode)
        AppSettings::get()->addRecentProject (projectFile);

    commandManager.commandStatusChanged();
}

void MainComponent::showStartScreen()
{
    if (edit != nullptr)
        edit->getTransport().stop (false, false);

    startScreen.refresh();
    startScreen.setBackButtonVisible (edit != nullptr);
    startScreen.setVisible (true);
    resized();
    startScreen.grabNameFocus();
}

void MainComponent::openStartupProject (const juce::String& commandLine)
{
    auto arg = commandLine.unquoted().trim();

    // Le studio s'est arrêté la dernière fois avec une session ouverte : on propose de la récupérer
    const auto unclosed = ProjectSafety::getUnclosedProject();
    ProjectSafety::markClosed();

    if (arg.endsWithIgnoreCase (".docart") && juce::File::isAbsolutePath (arg) && juce::File (arg).existsAsFile())
        if (openProjectFile (juce::File (arg)))
            return;

    showStartScreen();

    if (unclosed != juce::File())
    {
        const auto autosave = ProjectSafety::findNewerAutosave (unclosed);

        juce::Timer::callAfterDelay (400, [sp = juce::Component::SafePointer<MainComponent> (this), unclosed, autosave]
        {
            if (sp != nullptr)
                sp->offerRecovery (unclosed, autosave, true);
        });
    }
}

//==============================================================================
// Sécurité des projets (V6, étape 7)
void MainComponent::autosaveNow()
{
    if (edit == nullptr || projectFile == juce::File() || ! edit->hasChangedSinceSaved())
        return;

    // Pas pendant un enregistrement (on réessaie au prochain tour)
    if (edit->getTransport().isRecording())
        return;

    if (auto f = ProjectSafety::writeAutosave (*edit, projectFile); f != juce::File())
        DBG ("Sauvegarde automatique : " + f.getFullPathName());
}

void MainComponent::offerRecovery (const juce::File& file, const juce::File& autosave, bool afterCrash)
{
    const auto name = file.getFileNameWithoutExtension();

    if (autosave == juce::File())
    {
        // Pas de sauvegarde plus récente : la session enregistrée contient tout
        if (afterCrash)
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                            .withIconType (juce::MessageBoxIconType::InfoIcon)
                                            .withTitle ("DOC ART STUDIO s'est arrêté"_fr)
                                            .withMessage ("La dernière fois, le studio s'est arrêté pendant que « "_fr + name + " » était ouverte.\n"
                                                          "Rien n'a été perdu depuis le dernier enregistrement. La rouvrir ?"_fr)
                                            .withButton ("Rouvrir « "_fr + name + " »", 1)
                                            .withButton ("Plus tard", 0)
                                            .withAssociatedComponent (this),
                                          [sp = juce::Component::SafePointer<MainComponent> (this), file] (int result)
                                          {
                                              if (sp != nullptr && result == 1)
                                                  sp->openProjectFile (file);
                                          });
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle (afterCrash ? "Récupérer la session ?"_fr : "Une sauvegarde automatique plus récente"_fr)
                                    .withMessage ((afterCrash ? "La dernière fois, le studio s'est arrêté pendant que « "_fr + name + " » était ouverte.\n\n"
                                                              : "« "_fr + name + " » a une sauvegarde automatique plus récente que la version enregistrée.\n\n")
                                                  + "La sauvegarde automatique de "_fr + ProjectSafety::describeTime (autosave)
                                                  + " contient tes dernières modifications (la version enregistrée date de "_fr
                                                  + ProjectSafety::describeTime (file) + ").")
                                    .withButton ("Récupérer (sauvegarde de "_fr + ProjectSafety::describeTime (autosave) + ")", 1)
                                    .withButton ("Ouvrir la version enregistrée"_fr, 2)
                                    .withButton (afterCrash ? "Plus tard" : "Annuler", 0)
                                    .withAssociatedComponent (this),
                                  [sp = juce::Component::SafePointer<MainComponent> (this), file, autosave] (int result)
                                  {
                                      if (sp == nullptr)
                                          return;

                                      if (result == 1)
                                          sp->recoverFromAutosave (file, autosave);
                                      else if (result == 2)
                                      {
                                          ProjectSafety::discardNewerAutosaves (file);
                                          sp->openProjectFile (file);
                                      }
                                  });
}

bool MainComponent::recoverFromAutosave (const juce::File& file, const juce::File& autosave)
{
    auto recovered = ProjectSafety::loadAutosave (engine, autosave, file);

    if (recovered == nullptr)
    {
        showInfo ("Récupérer"_fr, "Cette sauvegarde automatique n'a pas pu être ouverte :\n"_fr + autosave.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    setEdit (std::move (recovered), file);
    Lanes::prepareEdit (*edit);
    edit->markAsChanged();   // à enregistrer : la session sur le disque est encore l'ancienne
    updateTitle();
    showMessage ("Session récupérée (sauvegarde automatique de "_fr + ProjectSafety::describeTime (autosave)
                   + "). Enregistre-la (Cmd+S) pour la garder."_fr);
    reportProblemsAfterOpen();
    return true;
}

void MainComponent::reportProblemsAfterOpen()
{
    if (edit == nullptr)
        return;

    juce::StringArray problems;

    // Des plugins VST3 / AU du projet introuvables sur cet ordinateur (leurs réglages restent dans le projet)
    if (const auto missing = EffectChains::findMissing (*edit); ! missing.isEmpty())
        problems.add ((missing.size() == 1 ? "Plugin introuvable sur cet ordinateur : "_fr : juce::String (missing.size()) + " plugins introuvables sur cet ordinateur : "_fr)
                        + EffectChains::describeMissing (missing)
                        + ". Leurs réglages restent dans le projet : installe-les puis lance Studio > Rechercher mes plugins, ils reviendront tout seuls."_fr);

    // Des fichiers audio introuvables (session copiée sans son dossier Audio, disque débranché...)
    const auto missingFiles = ProjectSafety::findMissingFiles (*edit);

    if (! missingFiles.isEmpty())
        problems.add ((missingFiles.size() == 1 ? "Un fichier audio est introuvable : "_fr : juce::String (missingFiles.size()) + " fichiers audio sont introuvables : "_fr)
                        + ProjectSafety::describeMissingFiles (missingFiles) + ". Fichier > Rechercher les fichiers audio manquants..."_fr);

    if (problems.isEmpty())
        return;

    showMessage (problems.joinIntoString ("  "));

    if (! missingFiles.isEmpty() && ! selfTestMode)
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                        .withIconType (juce::MessageBoxIconType::WarningIcon)
                                        .withTitle ("Fichiers audio introuvables"_fr)
                                        .withMessage (juce::String (missingFiles.size()) + " fichier(s) audio de la session sont introuvables :\n\n"_fr
                                                      + ProjectSafety::describeMissingFiles (missingFiles).replace (", ", "\n")
                                                      + "\n\nCes clips restent muets tant qu'ils ne sont pas retrouvés. Chercher dans un dossier ?"_fr)
                                        .withButton ("Rechercher...", 1)
                                        .withButton ("Plus tard", 0)
                                        .withAssociatedComponent (this),
                                      [sp = juce::Component::SafePointer<MainComponent> (this)] (int result)
                                      {
                                          if (sp != nullptr && result == 1)
                                              sp->askForMissingFilesFolder();
                                      });
}

void MainComponent::askForMissingFilesFolder()
{
    if (edit == nullptr)
        return;

    fileChooser = std::make_unique<juce::FileChooser> ("Où chercher les fichiers audio manquants ?"_fr,
                                                       juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [sp = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
    {
        if (sp == nullptr || sp->edit == nullptr || ! fc.getResult().isDirectory())
            return;

        const int before = ProjectSafety::findMissingFiles (*sp->edit).size();
        sp->edit->getUndoManager().beginNewTransaction ("Retrouver les fichiers audio"_fr);
        const int found = ProjectSafety::relinkMissingFiles (*sp->edit, fc.getResult(), sp->getProjectFolder());
        const int still = ProjectSafety::findMissingFiles (*sp->edit).size();

        sp->showMessage (found > 0 ? juce::String (found) + " fichier(s) retrouvé(s) sur " + juce::String (before)
                                       + " et copiés dans le dossier Audio de la session."
                                       + (still > 0 ? " Encore introuvables : " + juce::String (still) + "." : juce::String (" Tout est là."))
                                   : "Aucun des fichiers manquants n'est dans ce dossier."_fr);
    });
}

void MainComponent::gatherProjectAudioFiles()
{
    if (edit == nullptr)
        return;

    const auto external = ProjectSafety::findExternalFiles (*edit, getProjectFolder());

    if (external.isEmpty())
    {
        showMessage ("Tous les sons de la session sont déjà dans son dossier Audio."_fr);
        return;
    }

    edit->getUndoManager().beginNewTransaction ("Rassembler les fichiers audio"_fr);
    const int copied = ProjectSafety::gatherFiles (*edit, getProjectFolder());
    showMessage (juce::String (copied) + " son(s) copiés dans le dossier Audio de la session : elle se copie et s'envoie maintenant sans rien perdre."_fr);
}

void MainComponent::saveNewProjectVersion()
{
    if (edit == nullptr || projectFile == juce::File())
        return;

    // « Ma chanson » -> « Ma chanson-02 », « Ma chanson-02 » -> « Ma chanson-03 »..., dans le même dossier
    auto base = projectFile.getFileNameWithoutExtension();
    int number = 1;

    if (const auto dash = base.lastIndexOfChar ('-'); dash > 0 && base.substring (dash + 1).containsOnly ("0123456789") && base.substring (dash + 1).isNotEmpty())
    {
        number = base.substring (dash + 1).getIntValue();
        base = base.substring (0, dash);
    }

    juce::File newFile;

    do
    {
        ++number;
        newFile = projectFile.getSiblingFile (base + "-" + juce::String (number).paddedLeft ('0', 2) + ".docart");
    }
    while (newFile.exists());

    edit->flushState();

    if (! te::EditFileOperations (*edit).writeToFile (newFile, false))
    {
        showInfo ("Nouvelle version"_fr, "La nouvelle version n'a pas pu être enregistrée."_fr, juce::MessageBoxIconType::WarningIcon);
        return;
    }

    edit->resetChangedStatus();
    openProjectFile (newFile);
    showMessage ("Nouvelle version enregistrée : « "_fr + newFile.getFileNameWithoutExtension()
                   + " » (la précédente reste dans le dossier de la session, intacte)."_fr);
}

bool MainComponent::createSession (const VocalSession::Settings& settings, juce::File parentFolder)
{
    auto legalName = juce::File::createLegalFileName (settings.name.trim());

    if (legalName.isEmpty())
        legalName = "Session";

    if (parentFolder == juce::File())
        parentFolder = AppSettings::getProjectsFolder();

    parentFolder.createDirectory();
    auto folder = parentFolder.getChildFile (legalName);

    if (folder.exists())
        folder = folder.getNonexistentSibling (true);

    if (! folder.createDirectory())
    {
        showInfo ("Nouvelle session", "Impossible de créer le dossier :\n"_fr + folder.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    folder.getChildFile ("Audio").createDirectory();
    auto file = folder.getChildFile (folder.getFileName() + ".docart");
    auto newEdit = EditHelpers::createEditForFile (engine, file, false);

    if (newEdit == nullptr)
    {
        showInfo ("Nouvelle session", "La session n'a pas pu être créée."_fr, juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    // Un projet neuf est totalement vide (cahier des charges §2.5) : le modèle voix seulement si on le demande
    if (settings.vocalTemplate)
    {
        VocalSession::createTemplate (*newEdit, settings);
    }
    else
    {
        for (auto t : VocalSession::getAllTracks (*newEdit))
            newEdit->deleteTrack (t);

        EditHelpers::setBpm (*newEdit, settings.bpm);
        VocalSession::setKey (*newEdit, settings.keyRoot, settings.minor);
    }

    newEdit->getUndoManager().clearUndoHistory();
    setEdit (std::move (newEdit), file);

    te::EditFileOperations (*edit).save (false, true, false);
    showMessage (settings.vocalTemplate
                   ? "Session « "_fr + getProjectName() + " » créée avec le modèle Production vocale : glisse ton beat sur la piste Beat."_fr
                   : "Session « "_fr + getProjectName() + " » créée, vide : ajoute tes pistes (Projet > Ajouter une piste) ou glisse un fichier audio."_fr);
    return true;
}

bool MainComponent::openProjectFile (const juce::File& file)
{
    if (! file.existsAsFile())
    {
        showInfo ("Ouvrir", "Cette session est introuvable :\n" + file.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    auto newEdit = EditHelpers::createEditForFile (engine, file, true);

    if (newEdit == nullptr)
    {
        showInfo ("Ouvrir", "Cette session n'a pas pu être ouverte :\n"_fr + file.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
        return false;
    }

    setEdit (std::move (newEdit), file);
    Lanes::prepareEdit (*edit);
    showMessage ("Session ouverte : " + getProjectName());

    // Plugins ou fichiers audio introuvables : on le dit (et on propose de chercher les fichiers)
    reportProblemsAfterOpen();

    // Une sauvegarde automatique plus récente que la session enregistrée (le studio a été fermé sans enregistrer) : on la propose
    if (! selfTestMode)
        if (const auto newer = ProjectSafety::findNewerAutosave (file); newer != juce::File())
            juce::Timer::callAfterDelay (300, [sp = juce::Component::SafePointer<MainComponent> (this), file, newer]
            {
                if (sp != nullptr)
                    sp->offerRecovery (file, newer, false);
            });

    juce::Timer::callAfterDelay (60, [sp = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (sp != nullptr && sp->arrangeView != nullptr && EditHelpers::getProjectEnd (*sp->edit) > 1_tp)
            sp->arrangeView->zoomToFitProject();
    });

    return true;
}

void MainComponent::openProjectWithPrompt (const juce::File& file)
{
    if (file == projectFile && edit != nullptr)
    {
        startScreen.setVisible (false);
        resized();
        return;
    }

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
            sp->showMessage (ok ? "Session enregistrée"_fr : "La session n'a pas pu être enregistrée !"_fr);
            sp->updateTitle();
        }
    });
}

void MainComponent::saveCurrentProjectAs()
{
    if (edit == nullptr)
        return;

    askForText ("Enregistrer sous", "Nom de la copie de la session :", getProjectName() + " copie", "Enregistrer",
                [sp = juce::Component::SafePointer<MainComponent> (this)] (juce::String name)
    {
        if (sp == nullptr || sp->edit == nullptr || name.isEmpty())
            return;

        auto folder = AppSettings::getProjectsFolder().getChildFile (juce::File::createLegalFileName (name));

        if (folder.exists())
            folder = folder.getNonexistentSibling (true);

        if (! folder.createDirectory())
        {
            showInfo ("Enregistrer sous", "Impossible de créer le dossier :\n"_fr + folder.getFullPathName(), juce::MessageBoxIconType::WarningIcon);
            return;
        }

        // On copie les sons de la session, puis la session elle-même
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
        sp->showMessage ("Session enregistrée sous : "_fr + newFile.getFullPathName());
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

        sp->fileChooser = std::make_unique<juce::FileChooser> ("Ouvrir une session DOC ART STUDIO", folder, "*.docart");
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
                                    .withMessage ("La session « "_fr + getProjectName() + " » a été modifiée.\nVeux-tu enregistrer les modifications ?"_fr)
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
                                          // « Ne pas enregistrer » : les sauvegardes automatiques de ces changements ne seront pas proposées
                                          if (result == 2)
                                              ProjectSafety::discardNewerAutosaves (sp->projectFile);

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
// Import du beat
//==============================================================================
void MainComponent::importBeatWithChooser()
{
    if (edit == nullptr)
        return;

    fileChooser = std::make_unique<juce::FileChooser> ("Choisis ton beat",
                                                       juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       EditHelpers::getImportWildcard());

    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [sp = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
    {
        if (sp == nullptr || sp->edit == nullptr || ! fc.getResult().existsAsFile())
            return;

        auto files = juce::StringArray (fc.getResult().getFullPathName());
        auto beat = VocalSession::findTrack (*sp->edit, VocalSession::Role::beat);

        if (beat == nullptr || beat->getClips().isEmpty())
        {
            sp->importFiles (files, beat, 0_tp, false);
            return;
        }

        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                        .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                        .withTitle ("Importer le beat")
                                        .withMessage ("La piste Beat contient déjà un son. Que veux-tu faire ?"_fr)
                                        .withButton ("Remplacer le beat", 1)
                                        .withButton ("Ajouter sur une piste en plus", 2)
                                        .withButton ("Annuler", 0)
                                        .withAssociatedComponent (sp.getComponent()),
                                      [sp, files] (int result)
                                      {
                                          if (sp == nullptr || sp->edit == nullptr || result == 0)
                                              return;

                                          auto beatTrack = VocalSession::findTrack (*sp->edit, VocalSession::Role::beat);

                                          if (result == 1)
                                          {
                                              sp->importFiles (files, beatTrack, 0_tp, true);
                                          }
                                          else
                                          {
                                              auto extra = sp->edit->insertNewAudioTrack (te::TrackInsertPoint (nullptr, beatTrack), nullptr, true);

                                              if (extra != nullptr)
                                              {
                                                  extra->setColour (VocalSession::getRoleColour (VocalSession::Role::beat).darker (0.25f));
                                                  sp->importFiles (files, extra.get(), 0_tp, false);
                                              }
                                          }
                                      });
    });
}

void MainComponent::importFiles (const juce::StringArray& files, te::AudioTrack* target, te::TimePosition time, bool replaceExisting,
                                 bool newUndoStep)
{
    if (edit == nullptr || files.isEmpty())
        return;

    const bool projectWasEmpty = EditHelpers::getProjectEnd (*edit) <= 0_tp;
    auto beat = VocalSession::findTrack (*edit, VocalSession::Role::beat);

    if (target == nullptr)
        target = beat;

    if (target == nullptr)
    {
        target = EditHelpers::addAudioTrack (*edit, nullptr, "Beat");

        if (target != nullptr)
        {
            VocalSession::setRole (*target, VocalSession::Role::beat);
            target->setColour (VocalSession::getRoleColour (VocalSession::Role::beat));
            beat = target;
        }
    }

    if (target == nullptr)
        return;

    if (newUndoStep)
        edit->getUndoManager().beginNewTransaction ("Importer");

    if (replaceExisting)
        for (auto c : target->getClips())
            c->removeFromParent();

    juce::StringArray failures;
    juce::File firstImported, firstPrepared;
    te::AudioTrack* track = target;
    int numImported = 0;

    for (auto& path : files)
    {
        juce::File f (path);

        if (! EditHelpers::isAudioFile (f))
        {
            failures.add (f.getFileName());
            continue;
        }

        auto prepared = EditHelpers::prepareAudioFileForProject (engine, f, getProjectFolder());

        if (prepared == juce::File())
        {
            failures.add (f.getFileName());
            continue;
        }

        // Les fichiers suivants (pistes séparées du beat...) vont sur de nouvelles pistes juste en dessous
        if (numImported > 0)
        {
            auto extra = edit->insertNewAudioTrack (te::TrackInsertPoint (nullptr, track), nullptr, true);

            if (extra == nullptr)
            {
                failures.add (f.getFileName());
                continue;
            }

            extra->setName (f.getFileNameWithoutExtension());
            extra->setColour (EditHelpers::getTrackColour (*target).darker (0.25f));
            track = extra.get();
        }

        if (auto clip = EditHelpers::insertAudioFile (*track, prepared, time))
        {
            // Par-dessus un autre son : le nouveau va dans son propre couloir (rien n'est effacé)
            Lanes::placeNewClip (*track, *clip);

            if (numImported == 0)
            {
                firstImported = f;
                firstPrepared = prepared;
            }

            ++numImported;
        }
        else
        {
            failures.add (f.getFileName());
        }
    }

    if (numImported > 0)
    {
        showMessage (numImported > 1 ? juce::String (numImported) + " fichiers importés"_fr
                                     : "« "_fr + firstImported.getFileName() + " » importé sur la piste "_fr + target->getName());

        if (projectWasEmpty && arrangeView != nullptr)
            juce::Timer::callAfterDelay (50, [sp = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (sp != nullptr && sp->arrangeView != nullptr)
                    sp->arrangeView->zoomToFitProject();
            });

        // Le beat : son tempo (nom du fichier, ou à l'écoute) et sa tonalité (à l'écoute)
        if (target == beat)
            offerBeatAnalysis (firstImported, firstPrepared, false);
    }

    if (! failures.isEmpty())
        showInfo ("Importation", "Ces fichiers n'ont pas pu être importés :\n\n"_fr + failures.joinIntoString ("\n"),
                  juce::MessageBoxIconType::WarningIcon);
}

void MainComponent::offerTempoFromFileName (const juce::File& original)
{
    if (edit == nullptr)
        return;

    const double bpm = VocalSession::findBpmInFileName (original.getFileNameWithoutExtension());
    const double current = EditHelpers::getBpm (*edit);

    if (bpm <= 0.0 || std::abs (bpm - current) < 0.01)
        return;

    auto apply = [sp = juce::Component::SafePointer<MainComponent> (this), bpm]
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        sp->edit->getUndoManager().beginNewTransaction ("Tempo");
        EditHelpers::setBpm (*sp->edit, bpm);
        VocalSession::updateDelayTime (*sp->edit);
        sp->showMessage ("Tempo du projet : "_fr + juce::String (bpm, 2) + " BPM (lu dans le nom du beat)");
    };

    if (selfTestMode)
    {
        apply();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle ("Tempo du beat")
                                    .withMessage ("Le nom du fichier indique "_fr + juce::String (bpm, 2) + " BPM, et le projet est à "_fr
                                                    + juce::String (current, 2) + " BPM.\n\nMettre le projet à "_fr + juce::String (bpm, 2)
                                                    + " BPM ? La grille et le métronome suivront ton beat."_fr)
                                    .withButton ("Oui, " + juce::String (bpm, 2) + " BPM", 1)
                                    .withButton ("Non", 0)
                                    .withAssociatedComponent (this),
                                  [apply] (int result) { if (result == 1) apply(); });
}

//==============================================================================
// Outils intelligents (V5) : le tempo et la tonalité du beat
//==============================================================================
void MainComponent::offerBeatAnalysis (const juce::File& original, const juce::File& audio, bool fromMenu)
{
    if (edit == nullptr)
        return;

    juce::MouseCursor::showWaitCursor();
    lastBeatAnalysis = BeatAnalysis::analyse (audio);
    juce::MouseCursor::hideWaitCursor();

    const auto a = lastBeatAnalysis;
    const double nameBpm = VocalSession::findBpmInFileName (original.getFileNameWithoutExtension());
    const double heardBpm = a.ok && a.tempoConfidence >= 0.15f ? a.bpm : 0.0;
    const double bpm = nameBpm > 0.0 ? nameBpm : heardBpm;
    const double current = EditHelpers::getBpm (*edit);
    const bool tempoChange = bpm > 0.0 && std::abs (bpm - current) >= 0.01;
    const bool keyKnown = a.keyRoot >= 0;
    const bool keyChange = keyKnown && (a.keyRoot != VocalSession::getKeyRoot (*edit) || a.minor != VocalSession::isMinor (*edit));

    juce::String found;

    if (bpm > 0.0)
    {
        found << juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.001 ? 0 : 2) << " BPM";

        if (nameBpm > 0.0)
            found << (heardBpm > 0.0 && std::abs (heardBpm - nameBpm) < 1.0 ? " (nom du fichier, confirmé à l'écoute)"_fr : " (dans le nom du fichier)");
        else
            found << " (trouvé à l'écoute)"_fr;
    }

    if (keyKnown)
        found << (found.isEmpty() ? "" : ", ") << VocalSession::getKeyName (a.keyRoot, a.minor) << " (trouvée à l'écoute)"_fr;

    if (! tempoChange && ! keyChange)
    {
        if (fromMenu)
            showMessage (found.isEmpty() ? "Pas de tempo ni de tonalité nets dans ce beat."_fr
                                         : "Ton beat : "_fr + found + ". La session est déjà réglée comme lui."_fr);
        return;
    }

    auto apply = [sp = juce::Component::SafePointer<MainComponent> (this), bpm, tempoChange, keyChange, root = a.keyRoot, minor = a.minor] (bool withKey)
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        sp->edit->getUndoManager().beginNewTransaction ("Tempo et tonalité du beat"_fr);
        juce::StringArray done;

        if (tempoChange)
        {
            EditHelpers::setBpm (*sp->edit, bpm);
            VocalSession::updateDelayTime (*sp->edit);
            done.add (juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.001 ? 0 : 2) + " BPM");
        }

        if (withKey && keyChange)
        {
            VocalSession::setKey (*sp->edit, root, minor);
            done.add (VocalSession::getKeyName (root, minor));
        }

        if (! done.isEmpty())
            sp->showMessage ("Session réglée sur ton beat : "_fr + done.joinIntoString (", ") + ". Cmd+Z pour revenir.");
    };

    if (selfTestMode)
    {
        apply (true);
        return;
    }

    auto options = juce::MessageBoxOptions()
                     .withIconType (juce::MessageBoxIconType::QuestionIcon)
                     .withTitle ("Ton beat")
                     .withMessage ("Ton beat : "_fr + found + ".\n\nRégler la session comme lui ? La grille, le métronome, le delay et la gamme "
                                   "(Accorder, DOC ART Justesse) suivront."_fr)
                     .withButton ("Oui", 1);

    if (tempoChange && keyChange)
        options = options.withButton ("Seulement le tempo", 2);

    options = options.withButton ("Non", 0).withAssociatedComponent (this);

    juce::AlertWindow::showAsync (options, [apply] (int result)
    {
        if (result == 1)
            apply (true);
        else if (result == 2)
            apply (false);
    });
}

void MainComponent::proposeVocalMix()
{
    if (edit == nullptr)
        return;

    juce::MouseCursor::showWaitCursor();
    lastMixPlan = AutoMix::makePlan (*edit);
    juce::MouseCursor::hideWaitCursor();

    if (! lastMixPlan.ok)
    {
        showMessage (lastMixPlan.error);
        return;
    }

    auto applyMix = [sp = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        // Le plan est refait au moment d'appliquer (les pistes ont pu changer pendant que la fenêtre était ouverte)
        sp->lastMixPlan = AutoMix::makePlan (*sp->edit);
        AutoMix::apply (*sp->edit, sp->lastMixPlan);
        sp->showMessage ("Mix des voix appliqué : "_fr + juce::String ((int) sp->lastMixPlan.tracks.size())
                         + " pistes réglées. Cmd+Z pour tout remettre. Ajuste ensuite à l'oreille."_fr);
    };

    if (selfTestMode)
    {
        applyMix();
        return;
    }

    auto* panel = new AutoMix::ProposalPanel (lastMixPlan, {}, {});
    auto close = [sp = juce::Component::SafePointer<juce::Component> (panel)]
    {
        if (sp != nullptr)
            if (auto* dw = sp->findParentComponentOfClass<juce::DialogWindow>())
                dw->exitModalState (0);
    };

    panel->getApplyButton().onClick = [applyMix, close] { close(); applyMix(); };
    panel->setCancelAction (close);

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (panel);
    o.dialogTitle = "Proposer un mix des voix";
    o.dialogBackgroundColour = Theme::surface1;
    o.componentToCentreAround = this;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::showMasterPanel()
{
    if (edit == nullptr)
        return;

    if (masterPanel != nullptr)
    {
        masterPanel->toFront (true);
        return;
    }

    auto* panel = new AutoMaster::Panel (*edit, getSessionFile());
    masterPanel = panel;

    auto close = [sp = juce::Component::SafePointer<juce::Component> (panel)]
    {
        if (sp != nullptr)
            if (auto* dw = sp->findParentComponentOfClass<juce::DialogWindow>())
                dw->exitModalState (0);
    };

    panel->onClose = close;
    panel->onOpenMaster = [close, sp = juce::Component::SafePointer<MainComponent> (this)]
    {
        close();

        // La fenêtre de l'effet s'ouvre une fois celle-ci fermée (sinon elle serait bloquée derrière)
        juce::MessageManager::callAsync ([sp]
        {
            if (sp != nullptr && sp->edit != nullptr)
                if (auto* m = findMasterPlugin (*sp->edit))
                    m->showWindowExplicitly();
        });
    };

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (panel);
    o.dialogTitle = "Le master pour le streaming";
    o.dialogBackgroundColour = Theme::surface1;
    o.componentToCentreAround = this;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();

    panel->start();
}

void MainComponent::closeMasterPanel()
{
    if (masterPanel != nullptr)
        if (auto* dw = masterPanel->findParentComponentOfClass<juce::DialogWindow>())
            delete dw;
}

//==============================================================================
// Couper les silences (phase 2B)
//==============================================================================
void MainComponent::openSilencePanel (const juce::Array<te::Clip*>& clips, bool afterRecording)
{
    if (edit == nullptr || arrangeView == nullptr)
        return;

    auto eligible = SilenceCut::eligibleClips (clips);

    if (eligible.isEmpty())
    {
        if (! afterRecording)
            showMessage ("Rien à couper : choisis d'abord un clip de voix enregistré, puis Alt+S."_fr);

        return;
    }

    closeSilencePanel();
    auto* panel = new SilencePanel (*edit, arrangeView->getViewState(), eligible, afterRecording,
                                    [sp = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& text)
                                    {
                                        if (sp != nullptr)
                                            sp->showMessage (text);
                                    });
    silencePanel = panel;
    showPanelWindow ("Couper les silences", panel, this, false);
}

void MainComponent::closeSilencePanel()
{
    if (silencePanel != nullptr)
    {
        silencePanel->dismissQuietly();

        if (auto* dw = silencePanel->findParentComponentOfClass<juce::DialogWindow>())
            delete dw;
        else
            delete silencePanel.getComponent();
    }
}

void MainComponent::cutSilencesOnSelection()
{
    if (edit == nullptr)
        return;

    auto clips = ClipEdit::getSelected (selectionManager);

    // Aucun clip choisi : les clips joués de la piste sélectionnée
    if (clips.isEmpty())
        if (auto* at = dynamic_cast<te::AudioTrack*> (getSelectedTrackItem()))
            for (auto c : at->getClips())
                if (! c->isMuted())
                    clips.add (c);

    openSilencePanel (clips, false);
}

void MainComponent::analyseBeatFromMenu()
{
    if (edit == nullptr)
        return;

    auto* beat = VocalSession::findTrack (*edit, VocalSession::Role::beat);
    te::WaveAudioClip* clip = nullptr;

    if (beat != nullptr)
        for (auto c : beat->getClips())
            if (auto wc = dynamic_cast<te::WaveAudioClip*> (c); wc != nullptr && ! wc->isMuted())
                clip = wc;

    if (clip == nullptr)
    {
        showMessage ("Importe d'abord ton beat (Fichier > Importer le beat), puis Projet > Trouver le tempo et la tonalité du beat."_fr);
        return;
    }

    const auto f = clip->getSourceFileReference().getFile();
    offerBeatAnalysis (f, f, true);
}

void MainComponent::askForTempo()
{
    if (edit == nullptr)
        return;

    askForText ("Tempo", "Tempo du projet en BPM (ex. 98 ou 102.5) :", juce::String (EditHelpers::getBpm (*edit), 2), "OK",
                [sp = juce::Component::SafePointer<MainComponent> (this)] (juce::String text)
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        const double bpm = text.replaceCharacter (',', '.').getDoubleValue();

        if (bpm < 40.0 || bpm > 240.0)
        {
            showInfo ("Tempo", "Le tempo doit être entre 40 et 240 BPM."_fr, juce::MessageBoxIconType::WarningIcon);
            return;
        }

        sp->edit->getUndoManager().beginNewTransaction ("Tempo");
        EditHelpers::setBpm (*sp->edit, bpm);
        VocalSession::updateDelayTime (*sp->edit);
        sp->showMessage ("Tempo : " + juce::String (bpm, 2) + " BPM");
    });
}

void MainComponent::showKeyMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;
    const auto notes = VocalSession::getNoteNames();
    const int root = VocalSession::getKeyRoot (*edit);
    const bool minor = VocalSession::isMinor (*edit);

    for (int mode = 0; mode < 2; ++mode)
    {
        const bool isMinorMode = mode == 0;
        m.addSectionHeader (isMinorMode ? "Mineur" : "Majeur");

        for (int i = 0; i < notes.size(); ++i)
            m.addItem (VocalSession::getKeyName (i, isMinorMode), true, i == root && isMinorMode == minor,
                       [sp = juce::Component::SafePointer<MainComponent> (this), i, isMinorMode]
                       {
                           if (sp == nullptr || sp->edit == nullptr)
                               return;

                           sp->edit->getUndoManager().beginNewTransaction ("Tonalité"_fr);
                           VocalSession::setKey (*sp->edit, i, isMinorMode);
                           sp->showMessage ("Tonalité : "_fr + VocalSession::getKeyName (i, isMinorMode));
                       });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// Fenêtres
//==============================================================================
void MainComponent::showStudioSetup()
{
    showPanelWindow ("Configuration du studio", new StudioSetupPanel (engine), this);
}

void MainComponent::showLibraryPanel()
{
    showPanelWindow ("Bibliothèque : presets, collections, chaînes vocales"_fr,
                     new PresetLibraryPanel (makeLibraryActions()), this);
}

PresetLibraryPanel::Actions MainComponent::makeLibraryActions()
{
    PresetLibraryPanel::Actions actions;
    juce::Component::SafePointer<MainComponent> sp (this);

    actions.currentProject = [sp]
    {
        return sp != nullptr ? sp->projectFile.getFileNameWithoutExtension() : juce::String();
    };
    actions.showMessage = [sp] (const juce::String& m) { if (sp != nullptr) sp->showMessage (m); };

    actions.loadChain = [sp] (const juce::String& name, bool factory) -> juce::String
    {
        if (sp == nullptr || sp->edit == nullptr)
            return "Ouvre d'abord une session."_fr;

        auto* track = sp->arrangeView != nullptr ? sp->arrangeView->getViewState().getSelectedTrack() : nullptr;
        auto* audio = dynamic_cast<te::AudioTrack*> (track);

        if (audio == nullptr)
            return "Sélectionne d'abord la piste qui doit recevoir la chaîne."_fr;

        sp->edit->getUndoManager().beginNewTransaction ("Chaîne vocale : "_fr + name);
        const int added = factory ? EffectChains::loadFactoryChain (audio->pluginList, name, true)
                                  : EffectChains::load (audio->pluginList, name, true);
        return added > 0 ? "Chaîne « "_fr + name + " » chargée sur " + audio->getName() + " : "
                               + EffectChains::describe (audio->pluginList) + ". Annuler pour revenir."_fr
                         : "La chaîne « "_fr + name + " » n'a pas pu être chargée."_fr;
    };

    actions.loadPreset = [sp] (const juce::String& pluginKey, const juce::String& name, bool factory) -> juce::String
    {
        if (sp == nullptr || sp->edit == nullptr)
            return "Ouvre d'abord une session."_fr;

        auto* track = sp->arrangeView != nullptr ? sp->arrangeView->getViewState().getSelectedTrack() : nullptr;
        auto* audio = dynamic_cast<te::AudioTrack*> (track);

        if (audio == nullptr)
            return "Sélectionne d'abord une piste."_fr;

        for (auto* p : Mixer::getInserts (audio->pluginList))
            if (Presets::getKey (*p) == pluginKey)
            {
                const bool ok = factory ? PresetLibrary::applyFactoryPreset (*p, name)
                                        : Presets::load (*p, name);
                return ok ? "Preset « "_fr + name + " » chargé sur " + audio->getName() + ". Annuler pour revenir."_fr
                          : "Le preset « "_fr + name + " » n'a pas pu être chargé."_fr;
            }

        return "La piste " + audio->getName() + " n'a pas l'effet de ce preset (" + pluginKey
             + ") : ajoute-le dans la console, puis recharge le preset."_fr;
    };

    return actions;
}

MediaBrowserPanel::Actions MainComponent::makeBrowserActions()
{
    MediaBrowserPanel::Actions actions;
    const auto library = makeLibraryActions();
    juce::Component::SafePointer<MainComponent> sp (this);

    actions.loadPreset = library.loadPreset;
    actions.loadChain = library.loadChain;
    actions.showMessage = library.showMessage;
    actions.projectFolder = [sp] { return sp != nullptr && sp->projectFile != juce::File() ? sp->projectFile.getParentDirectory() : juce::File(); };
    actions.openProject = [sp] (const juce::File& f) { if (sp != nullptr) sp->openProjectWithPrompt (f); };

    actions.addAudio = [sp] (const juce::File& f, bool beat, bool reference) -> juce::String
    {
        if (sp == nullptr || sp->edit == nullptr)
            return "Ouvre d'abord une session."_fr;

        if (! f.existsAsFile())
            return "Fichier introuvable : "_fr + f.getFullPathName();

        auto& edit = *sp->edit;
        edit.getUndoManager().beginNewTransaction ("Ajouter depuis le Browser");

        if (beat)
        {
            auto beatTrack = VocalSession::findTrack (edit, VocalSession::Role::beat);

            if (beatTrack == nullptr || beatTrack->getClips().isEmpty())
            {
                sp->importFiles (juce::StringArray (f.getFullPathName()), beatTrack, 0_tp, false, false);
                return "Beat « "_fr + f.getFileName() + " » ajouté sur la piste Beat."_fr;
            }

            auto extra = edit.insertNewAudioTrack (te::TrackInsertPoint (nullptr, beatTrack), nullptr, true);

            if (extra == nullptr)
                return "Impossible d'ajouter une piste."_fr;

            extra->setName ("Beat " + f.getFileNameWithoutExtension());
            extra->setColour (VocalSession::getRoleColour (VocalSession::Role::beat).darker (0.25f));
            sp->importFiles (juce::StringArray (f.getFullPathName()), extra.get(), 0_tp, false, false);
            return "La piste Beat a déjà un son : « "_fr + f.getFileName() + " » ajouté sur une piste en plus (« "_fr + extra->getName() + " »)."_fr;
        }

        const auto name = (reference ? "Référence - "_fr : juce::String()) + f.getFileNameWithoutExtension();
        auto* track = EditHelpers::addAudioTrack (edit, nullptr, name);

        if (track == nullptr)
            return "Impossible d'ajouter une piste."_fr;

        sp->importFiles (juce::StringArray (f.getFullPathName()), track, 0_tp, false, false);

        if (reference)
        {
            track->setMute (true);
            return "Référence ajoutée sur la piste « "_fr + name + " », coupée (M) pour ne pas sortir dans le mix : "_fr
                   "rallume-la pour comparer. Cmd+Z pour l'enlever."_fr;
        }

        return "« "_fr + f.getFileName() + " » ajouté sur une nouvelle piste (« "_fr + name + " »). Cmd+Z pour l'enlever."_fr;
    };

    actions.addPlugin = [sp] (const MediaBrowser::Entry& e) -> juce::String
    {
        if (sp == nullptr || sp->edit == nullptr)
            return "Ouvre d'abord une session."_fr;

        auto* audio = dynamic_cast<te::AudioTrack*> (sp->arrangeView != nullptr ? sp->arrangeView->getViewState().getSelectedTrack() : nullptr);

        if (audio == nullptr)
            return "Sélectionne d'abord la piste qui doit recevoir l'effet."_fr;

        te::Plugin::Ptr p;

        if (e.factory)
        {
            p = sp->edit->getPluginCache().createNewPlugin (e.key, {});
        }
        else
        {
            for (auto& d : sp->engine.getPluginManager().knownPluginList.getTypes())
                if (d.createIdentifierString() == e.key)
                {
                    if (d.isInstrument)
                        return "« "_fr + e.name + " » est un instrument : les instruments viendront plus tard dans DOC ART STUDIO."_fr;

                    p = sp->edit->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, d);
                    break;
                }
        }

        if (p == nullptr)
            return "« "_fr + e.name + " » n'a pas pu être chargé."_fr;

        sp->edit->getUndoManager().beginNewTransaction ("Ajouter un effet : "_fr + e.name);
        Mixer::insertAt (audio->pluginList, p, Mixer::getInserts (audio->pluginList).size());
        return "« "_fr + e.name + " » ajouté en dernier effet sur "_fr + audio->getName() + ". Cmd+Z pour l'enlever.";
    };

    return actions;
}

void MainComponent::showBrowserPanel()
{
    showPanelWindow ("Browser et Média"_fr, new MediaBrowserPanel (engine, makeBrowserActions()), this);
}

void MainComponent::showAbout()
{
    showInfo ("DOC ART STUDIO",
              "Le studio voix de DOC ART.\n\n"_fr
              + VocalSession::getStageText() + "\nVersion " JUCE_APPLICATION_VERSION_STRING " (fabrication "
              + juce::String (DOCART_BUILD_NUMBER) + ")\n\n"
              "Moteur audio : Tracktion Engine (GPL v3) et JUCE (AGPL v3).\n"
              "Police : Inter (SIL Open Font License).\n"
              "Logiciel libre sous licence GPL v3.");
}

void MainComponent::showMessage (const juce::String& m)
{
    statusBar.showMessage (m);

    if (onMessageShown != nullptr)
        onMessageShown (m);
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
        transportBar.setSessionName (getProjectName(), modified);
    }
}

void MainComponent::timerCallback()
{
    checkAudioDeviceRunning();
    checkPlaybackRunning();

    const bool recordingNow = edit != nullptr && edit->getTransport().isRecording();

    if (wasRecording && ! recordingNow)
        onRecordingStopped();

    wasRecording = recordingNow;
    updateTitle();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &engine.getDeviceManager())
        EditHelpers::prepareWaveInputs (engine);

    // Une recherche de plugins vient d'en trouver : ceux qui manquaient dans le projet reviennent avec leurs réglages
    if (source == &engine.getPluginManager().knownPluginList && edit != nullptr && ! EffectChains::findMissing (*edit).isEmpty())
        if (const int back = EffectChains::reloadMissing (*edit); back > 0)
            showMessage (juce::String (back) + (back == 1 ? " plugin retrouvé : il est de retour avec ses réglages."_fr
                                                           : " plugins retrouvés : ils sont de retour avec leurs réglages."_fr));

    commandManager.commandStatusChanged();
}

//==============================================================================
// Enregistrement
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

    auto armed = EditHelpers::getArmedTracks (*edit);

    // Aucune piste armée : on arme la piste voix sélectionnée (ou le Lead)
    if (armed.isEmpty() && ! EditHelpers::getWaveInputs (*edit).isEmpty())
    {
        auto t = arrangeView->getViewState().getSelectedTrack();

        if (t == nullptr || ! (VocalSession::isVocal (VocalSession::getRole (*t)) || VocalSession::getRole (*t) == VocalSession::Role::other))
            t = VocalSession::findTrack (*edit, VocalSession::Role::lead);

        if (t != nullptr)
        {
            EditHelpers::setArmed (*t, true);
            arrangeView->getViewState().setSelectedTrack (t);
            armed = EditHelpers::getArmedTracks (*edit);
        }
    }

    if (armed.isEmpty())
    {
        showInfo ("Enregistrer",
                  "Aucune entrée de carte son n'est disponible.\n\nBranche ta carte son, puis choisis-la avec la roue dentée "
                  "(Configuration du studio). Ensuite, arme une piste voix avec le bouton R."_fr,
                  juce::MessageBoxIconType::WarningIcon);
        return;
    }

   #if JUCE_MAC
    // macOS demande l'autorisation d'utiliser le micro
    if (juce::RuntimePermissions::isRequired (juce::RuntimePermissions::recordAudio)
         && ! juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio))
    {
        juce::RuntimePermissions::request (juce::RuntimePermissions::recordAudio,
                                           [sp = juce::Component::SafePointer<MainComponent> (this)] (bool granted)
        {
            if (sp == nullptr)
                return;

            if (granted)
                sp->startRecordingNow();
            else
                showInfo ("Micro bloqué"_fr,
                          "Ton Mac ne laisse pas DOC ART STUDIO utiliser le micro.\n\nOuvre Réglages Système > Confidentialité et sécurité > Micro, "
                          "active DOC ART STUDIO, puis relance l'appli."_fr,
                          juce::MessageBoxIconType::WarningIcon);
        });
        return;
    }
   #endif

    startRecordingNow();
}

void MainComponent::makeLoopPlayable (bool forRecording)
{
    if (edit == nullptr)
        return;

    auto& transport = edit->getTransport();

    if (! transport.looping.get())
        return;

    const auto length = transport.getLoopRange().getLength();

    // Le moteur refuse de lire avec une zone vide, et d'enregistrer en boucle sur moins de 2 secondes
    if (length < te::TimeDuration::fromSeconds (0.1))
    {
        transport.looping = false;
        showMessage ("La boucle n'avait pas de zone : je l'ai éteinte. Glisse sur la règle pour choisir une zone."_fr);
    }
    else if (forRecording && length < te::TimeDuration::fromSeconds (2.0))
    {
        transport.looping = false;
        showMessage ("Zone de boucle trop courte pour enregistrer en boucle (moins de 2 secondes) : j'enregistre sans la boucle."_fr);
    }
}

void MainComponent::checkTransportStarted (bool recording)
{
    juce::Timer::callAfterDelay (900, [sp = juce::Component::SafePointer<MainComponent> (this), recording]
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        auto& transport = sp->edit->getTransport();

        if (recording ? transport.isRecording() : transport.isPlaying())
            return;

        // Pas démarré : si c'est la carte son, on le dit (sinon le moteur a déjà donné la raison)
        auto* device = sp->engine.getDeviceManager().deviceManager.getCurrentAudioDevice();

        if (device == nullptr)
            sp->showMessage ((recording ? "L'enregistrement n'a pas démarré : "_fr : "La lecture n'a pas démarré : "_fr)
                               + "aucune carte son n'est choisie. Ouvre la configuration du studio (roue dentée)."_fr);
        else if (! device->isPlaying() || ! sp->isAudioDeviceRunning())
            sp->showAudioDeviceProblem();
    });
}

//==============================================================================
// La carte son
//==============================================================================
bool MainComponent::isAudioDeviceRunning() const
{
    return audioDeviceRunning;
}

void MainComponent::checkAudioDeviceRunning()
{
    auto& dm = engine.getDeviceManager().deviceManager;
    auto* device = dm.getCurrentAudioDevice();
    const auto now = juce::Time::getMillisecondCounter();
    const auto calls = inputMonitor.getNumCallbacks();

    // La carte simulée des tests n'est appelée que pendant les tests : on ne la surveille pas
    if (device == nullptr || selfTestMode || dm.getCurrentAudioDeviceType() == "Hosted Device")
    {
        lastAudioCallbacks = calls;
        lastAudioCallbackTime = now;
        audioDeviceRunning = device != nullptr;
        return;
    }

    if (calls != lastAudioCallbacks)
    {
        lastAudioCallbacks = calls;
        lastAudioCallbackTime = now;

        if (! audioDeviceRunning)
        {
            audioDeviceRunning = true;
            showMessage ("La carte son tourne : « "_fr + device->getName() + " »."_fr);
        }

        return;
    }

    // Plus aucun appel depuis 2 secondes : la carte son ne tourne pas (le détail s'affiche quand on appuie sur Lecture ou Enregistrer)
    if (audioDeviceRunning && now - lastAudioCallbackTime > 2000)
    {
        audioDeviceRunning = false;
        showMessage ("La carte son « "_fr + device->getName() + " » ne tourne pas : ni lecture, ni enregistrement possibles. "
                     "Menu Studio > Relancer la carte son."_fr);
    }
}

void MainComponent::showAudioDeviceProblem()
{
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    const auto name = device != nullptr ? device->getName() : juce::String ("?");
    bool micBlocked = false;

   #if JUCE_MAC
    micBlocked = juce::RuntimePermissions::isRequired (juce::RuntimePermissions::recordAudio)
                  && ! juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio);
   #endif

    showMessage ("La carte son « "_fr + name + " » ne tourne pas : ni lecture, ni enregistrement possibles."_fr);

    juce::String text;
    text << "La carte son « "_fr << name << " » ne fait pas tourner DOC ART STUDIO : la lecture et l'enregistrement ne peuvent pas avancer.\n\n"_fr;

    if (micBlocked)
        text << "Sur ce Mac, DOC ART STUDIO n'a pas l'autorisation d'utiliser le micro. Comme ta carte son a des entrées, "
                "le Mac la bloque complètement.\n\nOuvre les réglages du micro, autorise DOC ART STUDIO, puis clique sur "
                "« Relancer la carte son »."_fr;
    else
        text << "Vérifie que la carte son est bien branchée et allumée, puis clique sur « Relancer la carte son ». "
                "Tu peux aussi en choisir une autre dans la configuration du studio."_fr;

    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                            .withTitle ("La carte son ne tourne pas")
                                            .withMessage (text)
                                            .withButton ("Relancer la carte son", 1);

    if (micBlocked)
        options = options.withButton ("Ouvrir les réglages du micro"_fr, 2);

    options = options.withButton ("Plus tard", 0);

    juce::AlertWindow::showAsync (options, [sp = juce::Component::SafePointer<MainComponent> (this), micBlocked] (int result)
    {
        if (sp == nullptr)
            return;

        if (result == 1)
            sp->restartAudioDevice (true);
        else if (micBlocked && result == 2)
            juce::URL ("x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone").launchInDefaultBrowser();
    });
}

void MainComponent::restartAudioDevice (bool tellUser)
{
    if (edit != nullptr)
        edit->getTransport().stop (false, false);

    auto& dm = engine.getDeviceManager().deviceManager;
    dm.closeAudioDevice();
    dm.restartLastAudioDevice();

    lastAudioCallbackTime = juce::Time::getMillisecondCounter();
    audioDeviceRunning = true;   // la surveillance redira si elle ne tourne toujours pas

    if (tellUser)
    {
        auto* device = dm.getCurrentAudioDevice();
        showMessage (device != nullptr ? "Carte son relancée : « "_fr + device->getName() + " »."_fr
                                       : "Aucune carte son n'a pu démarrer : choisis-en une dans la configuration du studio (roue dentée)."_fr);
    }
}

//==============================================================================
// Les pistes (étape 4) : ajouter, dupliquer, renommer, monter, descendre, supprimer
//==============================================================================
te::Track* MainComponent::getSelectedTrackItem() const
{
    return arrangeView != nullptr ? arrangeView->getViewState().getSelectedItem() : nullptr;
}

void MainComponent::changeTrackHeights (int direction, bool allTracks)
{
    if (edit == nullptr || arrangeView == nullptr)
        return;

    auto& vs = arrangeView->getViewState();
   #if JUCE_MAC
    const juce::String cmdName ("Cmd");
   #else
    const juce::String cmdName ("Ctrl");
   #endif
    const auto keys = (allTracks ? cmdName + "+Alt" : juce::String ("Alt")) + (direction > 0 ? "+flèche bas pour réduire"_fr : "+flèche haut pour agrandir"_fr);

    if (allTracks)
    {
        for (auto t : te::getAudioTracks (*edit))
            vs.stepTrackHeight (*t, direction);

        showMessage ((direction > 0 ? "Toutes les pistes agrandies d'un cran"_fr : "Toutes les pistes réduites d'un cran"_fr)
                       + " (gardé dans la session). "_fr + keys + ".");
        return;
    }

    auto* t = vs.getSelectedTrack();

    if (t == nullptr)
    {
        showMessage ("Choisis d'abord une piste (clic sur son nom), puis Alt + flèche haut ou bas pour sa hauteur."_fr);
        return;
    }

    vs.stepTrackHeight (*t, direction);
    showMessage ("Hauteur de « "_fr + t->getName() + " » : "_fr + juce::String (vs.getMainHeightFor (*t)) + " pixels (gardée dans la session). "_fr + keys + ".");
}

void MainComponent::showAddTrackDialog()
{
    if (edit == nullptr || arrangeView == nullptr)
        return;

    auto* dialog = new AddTrackDialog (*edit, getSelectedTrackItem(),
                                       [sp = juce::Component::SafePointer<MainComponent> (this)] (juce::Array<te::Track*> created)
                                       {
                                           if (sp != nullptr)
                                               sp->tracksAdded (created);
                                       });

    showPanelWindow ("Ajouter une piste", dialog, this, false);
}

void MainComponent::tracksAdded (const juce::Array<te::Track*>& created)
{
    if (edit == nullptr || arrangeView == nullptr)
        return;

    if (created.isEmpty())
    {
        showMessage ("Aucune piste ajoutée (32 pistes d'effet au plus : il n'y a plus de bus d'effet libre)."_fr);
        return;
    }

    auto& vs = arrangeView->getViewState();
    auto* first = created.getFirst();
    vs.setSelectedTrack (first);
    vs.scrollToShow (*first, arrangeView->getCanvas().getHeight());

    juce::String text = created.size() > 1 ? juce::String (created.size()) + " pistes ajoutées : « "_fr + first->getName() + " » à « "_fr
                                                   + created.getLast()->getName() + " »."_fr
                                             : "Piste « "_fr + first->getName() + " » ajoutée."_fr;

    if (Tracks::isFolder (*first))
        text << " Glisse des pistes sur son nom pour les ranger dedans."_fr;
    else if (Tracks::isGroupTrack (*first))
        text << " Pour y envoyer une piste : clic droit sur la piste, « Sortie »."_fr;
    else if (Tracks::isFxTrack (*first))
        text << " Pour y envoyer du son : clic droit sur une piste, « Envois vers les effets »."_fr;

    showMessage (text);
}

void MainComponent::duplicateSelectedTrack()
{
    auto t = getSelectedTrackItem();

    if (edit == nullptr || t == nullptr || edit->getTransport().isRecording())
        return;

    if (auto copy = Tracks::duplicate (*t))
    {
        arrangeView->getViewState().setSelectedTrack (copy);
        arrangeView->getViewState().scrollToShow (*copy, arrangeView->getCanvas().getHeight());
        showMessage ("« "_fr + copy->getName() + " » créée (mêmes clips, mêmes réglages)."_fr);
    }
}

void MainComponent::renameSelectedTrack()
{
    if (auto t = getSelectedTrackItem())
    {
        te::Track::Ptr track (t);
        askForText (Tracks::isFolder (*t) ? "Renommer le dossier" : "Renommer la piste", "Nouveau nom :", t->getName(), "Renommer",
                    [track] (juce::String name) { Tracks::rename (*track, name); });
    }
}

void MainComponent::moveSelectedTrack (bool up)
{
    if (auto t = getSelectedTrackItem())
    {
        const auto id = t->itemID;

        if (up ? Tracks::moveUp (*t) : Tracks::moveDown (*t))
            arrangeView->getViewState().setSelectedTrack (te::findTrackForID (*edit, id));
    }
}

void MainComponent::deleteSelectedTrack()
{
    auto t = getSelectedTrackItem();

    if (edit == nullptr || t == nullptr)
        return;

    if (edit->getTransport().isRecording())
    {
        showMessage ("Arrête d'abord l'enregistrement pour supprimer une piste."_fr);
        return;
    }

    te::Track::Ptr track (t);
    auto sp = juce::Component::SafePointer<MainComponent> (this);

    auto doDelete = [sp, track]
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        const auto name = track->getName();
        const bool folder = Tracks::isFolder (*track);
        sp->edit->getTransport().stop (false, false);
        Tracks::deleteTracks (*sp->edit, { track.get() });
        sp->arrangeView->getViewState().setSelectedTrack (nullptr);

       #if JUCE_MAC
        const juce::String undo ("Cmd+Z");
       #else
        const juce::String undo ("Ctrl+Z");
       #endif

        sp->showMessage ((folder ? "Dossier « "_fr : "Piste « "_fr) + name + " » supprimé"_fr + (folder ? "" : "e")
                           + ". Pour revenir en arrière : "_fr + undo + ".");
    };

    const auto content = Tracks::describeContent (*t);

    if (content.isEmpty())
    {
        doDelete();
        return;
    }

    const bool folder = Tracks::isFolder (*t);

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle ((folder ? "Supprimer le dossier « "_fr : "Supprimer la piste « "_fr) + t->getName() + " » ?"_fr)
                                    .withMessage ((folder ? "Le dossier contient : "_fr : "La piste contient : "_fr) + content
                                                    + ".\n\nLes fichiers audio restent dans le dossier de la session, et Annuler la fait revenir."_fr)
                                    .withButton ("Supprimer", 1)
                                    .withButton ("Annuler", 0)
                                    .withAssociatedComponent (this),
                                  [doDelete] (int result)
                                  {
                                      if (result == 1)
                                          doDelete();
                                  });
}

//==============================================================================
// Surveillance de la lecture : une fois lancée, la position doit avancer
//==============================================================================
void MainComponent::checkPlaybackRunning()
{
    if (edit == nullptr || selfTestMode)
    {
        playbackStuckSince = 0;
        return;
    }

    auto& tc = edit->getTransport();
    const auto now = juce::Time::getMillisecondCounter();
    const auto pos = tc.getPosition();

    if (! tc.isPlaying() || tc.isUserDragging())
    {
        playbackStuckSince = 0;
        lastPlaybackPosition = pos;
        return;
    }

    if (playbackStuckSince == 0 || pos != lastPlaybackPosition)
    {
        if (playbackStuckSince != 0)
            playbackRecoverySteps = 0;   // ça avance : tout va bien

        lastPlaybackPosition = pos;
        playbackStuckSince = now;
        return;
    }

    // Lecture lancée, mais la position n'a pas bougé depuis 1,5 seconde
    if (now - playbackStuckSince > 1500)
        recoverPlayback();
}

void MainComponent::recoverPlayback()
{
    auto& tc = edit->getTransport();
    const bool recording = tc.isRecording();
    const auto pos = tc.getPosition();

    ++playbackRecoverySteps;
    playbackStuckSince = juce::Time::getMillisecondCounter();

    // En enregistrement, ou si les relances n'ont rien donné : on arrête et on explique
    if (recording || playbackRecoverySteps > 2)
    {
        tc.stop (false, false);
        playbackRecoverySteps = 0;
        showPlaybackProblem (recording);
        return;
    }

    if (playbackRecoverySteps == 1)
    {
        // 1re relance : le moteur refait toute sa lecture (sans toucher à la carte son)
        showMessage ("La lecture était bloquée : je la relance."_fr);
        tc.stop (false, false);
        tc.freePlaybackContext();
        tc.ensureContextAllocated (true);
        tc.setPosition (pos);
        tc.play (false);
        return;
    }

    // 2e relance : on relance aussi la carte son
    showMessage ("La lecture était toujours bloquée : je relance la carte son."_fr);
    restartAudioDevice (false);

    juce::Timer::callAfterDelay (600, [sp = juce::Component::SafePointer<MainComponent> (this), pos]
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        auto& t = sp->edit->getTransport();
        t.setPosition (pos);
        t.play (false);
        sp->playbackStuckSince = 0;
    });
}

void MainComponent::showPlaybackProblem (bool wasRecording)
{
    // Si la carte son ne nous appelle plus, c'est elle (ou l'autorisation du micro sur Mac)
    if (! isAudioDeviceRunning() || juce::Time::getMillisecondCounter() - lastAudioCallbackTime > 1000)
    {
        showAudioDeviceProblem();
        return;
    }

    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    auto* epc = edit != nullptr ? edit->getTransport().getCurrentPlaybackContext() : nullptr;

    const auto deviceText = device != nullptr
                              ? device->getName() + ", " + juce::String (juce::roundToInt (device->getCurrentSampleRate()))
                                  + " Hz, tampon "_fr + juce::String (device->getCurrentBufferSizeSamples())
                              : juce::String ("aucune");

    juce::String text;
    text << (wasRecording ? "L'enregistrement est lancé mais n'avance pas."_fr : "La lecture est lancée mais n'avance pas : "
                                                                                 "je l'ai relancée, puis j'ai relancé la carte son."_fr)
         << "\n\nCe que le studio voit :\n"_fr
         << "- Carte son : "_fr << deviceText << "\n"
         << "- La carte son fait tourner le studio : oui\n"_fr
         << "- Moteur audio prêt : "_fr << (epc != nullptr && epc->isPlaybackGraphAllocated() ? "oui" : "non") << "\n\n"
         << "Lance « Tester la carte son » : le rapport montre exactement ce qui bloque."_fr;

    showMessage (wasRecording ? "L'enregistrement n'avance pas."_fr : "La lecture n'avance pas."_fr);

    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                            .withTitle (wasRecording ? "L'enregistrement n'avance pas"_fr : "La lecture n'avance pas"_fr)
                                            .withMessage (text)
                                            .withButton ("Tester la carte son"_fr, 1)
                                            .withButton ("Relancer la carte son", 2)
                                            .withButton ("Fermer", 0);

    juce::AlertWindow::showAsync (options, [sp = juce::Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (sp == nullptr)
            return;

        if (result == 1)
            sp->runDeviceTestFromMenu();
        else if (result == 2)
            sp->restartAudioDevice (true);
    });
}

//==============================================================================
// Test de la carte son depuis le menu Studio (diagnostic)
//==============================================================================
namespace
{
    /** Le rapport du test de la carte son, lisible et copiable. */
    struct DiagnosticView  : public juce::Component
    {
        DiagnosticView (const juce::String& summary, const juce::String& report, const juce::File& file)
        {
            title.setText (summary, juce::dontSendNotification);
            title.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
            addAndMakeVisible (title);

            where.setText ("Rapport enregistré ici : "_fr + file.getFullPathName(), juce::dontSendNotification);
            where.setFont (juce::Font (juce::FontOptions (13.0f)));
            addAndMakeVisible (where);

            text.setMultiLine (true);
            text.setReadOnly (true);
            text.setScrollbarsShown (true);
            text.setCaretVisible (false);
            text.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain)));
            text.setText (report, false);
            addAndMakeVisible (text);

            copy.onClick = [this, report]
            {
                juce::SystemClipboard::copyTextToClipboard (report);
                copy.setButtonText ("Rapport copié"_fr);
            };
            addAndMakeVisible (copy);

            show.onClick = [file] { file.revealToUser(); };
            addAndMakeVisible (show);

            setSize (820, 600);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14);
            title.setBounds (r.removeFromTop (30));
            where.setBounds (r.removeFromTop (24));
            r.removeFromTop (6);

            auto buttons = r.removeFromBottom (36);
            copy.setBounds (buttons.removeFromLeft (220).reduced (3));
            show.setBounds (buttons.removeFromLeft (220).reduced (3));

            r.removeFromBottom (8);
            text.setBounds (r);
        }

        juce::Label title, where;
        juce::TextEditor text;
        juce::TextButton copy { "Copier le rapport" }, show { "Montrer le fichier" };
    };
}

void MainComponent::runDeviceTestFromMenu()
{
    if (deviceTestFromMenu || (edit != nullptr && edit->getTransport().isRecording()))
        return;

    if (engine.getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
    {
        showInfo ("Tester la carte son"_fr, "Aucune carte son n'est choisie : ouvre la configuration du studio (roue dentée)."_fr,
                  juce::MessageBoxIconType::WarningIcon);
        return;
    }

    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon)
                                            .withTitle ("Tester la carte son"_fr)
                                            .withMessage ("Le studio va tester ta carte son pendant environ 40 secondes, avec une session de test : "
                                                          "lecture, boucle et enregistrement, avec les vrais boutons.\n\n"
                                                          "Baisse un peu le volume (le test joue un beat) et ne touche à rien pendant le test.\n\n"
                                                          "À la fin, ta session se rouvre et le rapport s'affiche. Il est aussi enregistré sur le Bureau."_fr)
                                            .withButton ("Lancer le test"_fr, 1)
                                            .withButton ("Annuler", 0);

    juce::AlertWindow::showAsync (options, [sp = juce::Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (sp == nullptr || result != 1)
            return;

        sp->maybeSaveChanges ([sp] (bool proceed)
        {
            if (sp != nullptr && proceed)
                sp->startDeviceTestFromMenu (nullptr);
        });
    });
}

void MainComponent::startDeviceTestFromMenu (std::function<void (bool ok, juce::String report)> whenShown)
{
    const auto previousProject = edit != nullptr ? projectFile : juce::File();
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("DOC ART STUDIO diagnostic");

    deviceTestFromMenu = true;
    startScreen.setVisible (false);
    resized();
    showMessage ("Test de la carte son en cours : ne touche à rien (environ 40 secondes)..."_fr);

    runDeviceTest (folder, [sp = juce::Component::SafePointer<MainComponent> (this), previousProject, folder, whenShown] (bool ok, juce::String report)
    {
        if (sp == nullptr)
            return;

        sp->deviceTestFromMenu = false;
        sp->selfTestMode = false;

        // On rouvre la session de DOC ART (ou l'accueil s'il n'y en avait pas)
        if (previousProject.existsAsFile())
        {
            sp->openProjectFile (previousProject);
        }
        else
        {
            sp->closeEdit();
            sp->showStartScreen();
        }

        auto file = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("DOC ART STUDIO - diagnostic.txt");

        if (! file.getParentDirectory().isDirectory() || ! file.replaceWithText (report))
        {
            file = folder.getSiblingFile ("DOC ART STUDIO - diagnostic.txt");
            file.replaceWithText (report);
        }

        sp->showDiagnosticReport (ok, report, file);

        if (whenShown != nullptr)
            whenShown (ok, report);
    });
}

void MainComponent::showDiagnosticReport (bool ok, const juce::String& report, const juce::File& savedFile)
{
    int problems = 0;

    for (auto& line : juce::StringArray::fromLines (report))
        if (line.startsWith ("[ECHEC]"))
            ++problems;

    const auto summary = ok ? juce::String ("Résultat : tout marche avec ta carte son."_fr)
                            : "Résultat : "_fr + juce::String (problems) + (problems > 1 ? " problèmes trouvés (lignes ECHEC)."_fr
                                                                                       : " problème trouvé (ligne ECHEC)."_fr);

    showMessage (summary);

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new DiagnosticView (summary, report, savedFile));
    o.dialogTitle = "Test de la carte son"_fr;
    o.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::checkMicrophonePermission()
{
   #if JUCE_MAC
    using P = juce::RuntimePermissions;

    if (! P::isRequired (P::recordAudio) || P::isGranted (P::recordAudio))
        return;

    // Le Mac demande l'accès au micro dès l'ouverture (sans lui, une carte son avec entrées ne démarre pas)
    P::request (P::recordAudio, [sp = juce::Component::SafePointer<MainComponent> (this)] (bool granted)
    {
        juce::MessageManager::callAsync ([sp, granted]
        {
            if (sp == nullptr)
                return;

            if (granted)
                sp->restartAudioDevice (false);   // la carte son a été ouverte avant l'autorisation : on la relance
            else
                sp->showAudioDeviceProblem();
        });
    });
   #endif
}

void MainComponent::deleteSelectedClips()
{
    if (edit == nullptr)
        return;

    auto clips = EditHelpers::getSelectedClips (selectionManager);

    if (clips.isEmpty())
        return;

    edit->getUndoManager().beginNewTransaction ("Supprimer");
    selectionManager.deselectAll();
    Lanes::deleteClips (*edit, clips);
}

//==============================================================================
// Éditer (étape 5)
//==============================================================================
void MainComponent::splitClipsAtPlayhead()
{
    edit->getUndoManager().beginNewTransaction ("Scinder");
    auto rights = ClipEdit::splitAtPlayhead (*edit, selectionManager, arrangeView->getViewState().getSelectedTrack());

    if (rights.isEmpty())
        showMessage ("Aucun clip à scinder sous la tête de lecture (sélectionne un clip, ou place la tête de lecture sur un clip)."_fr);
    else
        showMessage (juce::String (rights.size()) + (rights.size() > 1 ? " clips scindés à "_fr : " clip scindé à "_fr)
                     + EditHelpers::formatBarsBeats (*edit, edit->getTransport().getPosition()) + ".");
}

void MainComponent::duplicateSelectedClips()
{
    auto clips = ClipEdit::getSelected (selectionManager);

    if (clips.isEmpty())
        return;

    edit->getUndoManager().beginNewTransaction ("Dupliquer");
    auto copies = ClipEdit::duplicate (*edit, clips);
    selectionManager.deselectAll();

    for (auto c : copies)
        selectionManager.addToSelection (c);

    showMessage (copies.size() > 1 ? juce::String (copies.size()) + " clips dupliqués juste après eux."_fr : "Clip dupliqué juste après lui."_fr);
}

void MainComponent::copySelectedClips (bool cut)
{
    auto clips = ClipEdit::getSelected (selectionManager);

    if (clips.isEmpty())
        return;

    ClipEdit::copyToClipboard (clips);

    if (cut)
    {
        edit->getUndoManager().beginNewTransaction ("Couper");
        selectionManager.deselectAll();
        Lanes::deleteClips (*edit, clips);
    }

    showMessage (juce::String (clips.size()) + (clips.size() > 1 ? " clips " : " clip ") + (cut ? "coupé"_fr : "copié"_fr)
                 + (clips.size() > 1 ? "s" : "") + ". Place la tête de lecture et sélectionne une piste, puis Coller."_fr);
}

void MainComponent::pasteClipsAtPlayhead()
{
    auto target = arrangeView->getViewState().getSelectedTrack();

    if (target == nullptr || ! Tracks::canHoldClips (*target))
    {
        showMessage ("Sélectionne d'abord la piste où coller (une piste audio)."_fr);
        return;
    }

    edit->getUndoManager().beginNewTransaction ("Coller");
    auto pasted = ClipEdit::paste (*edit, *target, edit->getTransport().getPosition());
    selectionManager.deselectAll();

    for (auto c : pasted)
        selectionManager.addToSelection (c);

    if (! pasted.isEmpty())
        showMessage ("Collé à "_fr + EditHelpers::formatBarsBeats (*edit, edit->getTransport().getPosition()) + " sur " + target->getName() + ".");
}

void MainComponent::selectEveryClip()
{
    selectionManager.deselectAll();

    for (auto c : ClipEdit::getAllPlayedClips (*edit))
        selectionManager.addToSelection (c);
}

void MainComponent::toggleGridSnap()
{
    auto& vs = arrangeView->getViewState();
    arrangeView->setSnapEnabled (! vs.snapEnabled);
    showMessage (vs.snapEnabled ? "Calage sur la grille allumé : les clips se placent sur les temps (J pour l'éteindre)."_fr
                                : "Calage sur la grille éteint : les clips se placent au millimètre (J pour le rallumer)."_fr);
}

//==============================================================================
// Repères, décalage fin, raccourcis (V6, étape 5)
void MainComponent::addMarkerAtPlayhead()
{
    edit->getUndoManager().beginNewTransaction ("Poser un repère"_fr);
    const auto t = edit->getTransport().getPosition();

    if (auto m = Markers::add (*edit, t))
        showMessage ("« "_fr + Markers::getName (*m) + " » posé à "_fr + EditHelpers::formatBarsBeats (*edit, t).upToLastOccurrenceOf (" . ", false, false)
                       + ". Double-clic dessus dans la règle pour le renommer ; Maj+N / Maj+B pour aller d'un repère à l'autre."_fr);
}

void MainComponent::goToMarker (bool next)
{
    auto& tc = edit->getTransport();
    auto* m = next ? Markers::next (*edit, tc.getPosition()) : Markers::previous (*edit, tc.getPosition());

    if (m == nullptr)
    {
        showMessage (next ? "Pas de repère après la tête de lecture."_fr : "Pas de repère avant la tête de lecture."_fr);
        return;
    }

    tc.setPosition (Markers::getTime (*m));
    showMessage ("Repère "_fr + juce::String (Markers::getNumber (*m)) + " : " + Markers::getName (*m));
}

void MainComponent::nudgeSelectedClips (int direction, bool byGrid)
{
    auto clips = ClipEdit::getSelected (selectionManager);

    if (clips.isEmpty() || arrangeView == nullptr)
        return;

    auto& vs = arrangeView->getViewState();
    double step = 0.010;

    if (byGrid)
        step = vs.getGridBeats() * vs.getSecondsPerBeat();

    // Pas avant le début du morceau
    double earliest = 1.0e9;

    for (auto c : clips)
        earliest = juce::jmin (earliest, c->getPosition().getStart().inSeconds());

    double delta = step * (double) direction;

    if (earliest + delta < 0.0)
        delta = -earliest;

    if (std::abs (delta) < 1.0e-6)
        return;

    edit->getUndoManager().beginNewTransaction ("Décaler les clips"_fr);
    auto result = ClipEdit::move (*edit, clips, te::TimeDuration::fromSeconds (delta), 0, false);
    selectionManager.deselectAll();

    for (auto c : result)
        selectionManager.addToSelection (c);

    const double ms = delta * 1000.0;
    showMessage ("Décalé de "_fr + (ms > 0 ? "+" : "") + juce::String (ms, byGrid ? 0 : 0) + " ms"
                   + (byGrid ? " (un pas de grille)." : ". Cmd+Maj+flèches : d'un pas de grille."));
}

void MainComponent::showShortcutsEditor()
{
    Shortcuts::showEditor (commandManager, this);
}

void MainComponent::normaliseSelectedClips()
{
    auto clips = ClipEdit::getSelected (selectionManager);

    if (clips.isEmpty())
        return;

    edit->getUndoManager().beginNewTransaction ("Normaliser");
    int done = 0;

    for (auto c : clips)
        if (ClipEdit::normalise (*c, -1.0f))
            ++done;

    showMessage (done == 0 ? "Pas de son à normaliser dans la sélection."_fr
                           : (done > 1 ? juce::String (done) + " clips normalisés"_fr : juce::String ("Clip normalisé"_fr))
                               + " : leur crête arrive à -1 dB (volume du clip : "_fr + ClipEdit::formatGain (ClipEdit::getGainDb (*clips.getFirst())) + ").");
}

void MainComponent::addSectionAtPlayhead()
{
    edit->getUndoManager().beginNewTransaction ("Ajouter une section");

    if (auto c = Sections::addAtBar (*edit, edit->getTransport().getPosition()))
    {
        selectionManager.selectOnly (c);
        showMessage ("Section « "_fr + c->getName() + " » ajoutée (mesures "_fr + juce::String (Sections::barOf (*edit, c->getPosition().getStart()))
                     + " à "_fr + juce::String (Sections::barOf (*edit, c->getPosition().getEnd() - te::TimeDuration::fromSeconds (0.01)))
                     + "). Double-clic dessus pour la renommer."_fr);
    }
    else
    {
        showMessage ("Il y a déjà une section à la tête de lecture."_fr);
    }
}

void MainComponent::doToggleLoop()
{
    if (edit == nullptr)
        return;

    auto& transport = edit->getTransport();

    if (transport.looping.get())
    {
        transport.looping = false;
        showMessage ("Boucle éteinte"_fr);
        return;
    }

    // Pas encore de zone : 4 mesures à partir de la mesure de la tête de lecture
    if (transport.getLoopRange().getLength() < te::TimeDuration::fromSeconds (0.1))
    {
        auto& ts = edit->tempoSequence;
        const double barBeats = (double) EditHelpers::getTimeSigNumerator (*edit);
        const double startBeat = std::floor (ts.toBeats (transport.getPosition()).inBeats() / barBeats) * barBeats;
        transport.setLoopRange ({ ts.toTime (te::BeatPosition::fromBeats (startBeat)),
                                  ts.toTime (te::BeatPosition::fromBeats (startBeat + barBeats * 4.0)) });
    }

    transport.looping = true;
    showMessage ("Boucle allumée : la lecture boucle sur la zone (la tête de lecture ne saute pas). En enregistrement, "
                 "chaque passage donne une prise dans son couloir. Glisse sur la règle pour changer la zone."_fr);
}

void MainComponent::doLoopSelection()
{
    if (edit == nullptr)
        return;

    auto clips = EditHelpers::getSelectedClips (selectionManager);

    if (clips.isEmpty())
    {
        showMessage ("Sélectionne d'abord un clip : la boucle prendra sa place (touche P)."_fr);
        return;
    }

    auto range = clips.getFirst()->getEditTimeRange();

    for (auto c : clips)
        range = range.getUnionWith (c->getEditTimeRange());

    auto& transport = edit->getTransport();
    transport.setLoopRange (range);
    transport.looping = true;
    showMessage ("Boucle sur le clip sélectionné"_fr);
}

void MainComponent::startRecordingNow()
{
    if (edit == nullptr)
        return;

    playbackRecoverySteps = 0;
    playbackStuckSince = 0;

    auto& transport = edit->getTransport();
    juce::StringArray names;

    for (auto t : EditHelpers::getArmedTracks (*edit))
        names.add (t->getName());

    // Une zone de boucle trop courte bloquerait l'enregistrement : on enregistre sans la boucle
    makeLoopPlayable (true);

    if (! isAudioDeviceRunning())
    {
        showAudioDeviceProblem();
        return;
    }

    // On note ce qu'il y a déjà sur les pistes : la nouvelle prise ira dans son propre couloir, rien n'est effacé
    snapshotBeforeRecording = Lanes::takeSnapshot (*edit);
    transport.record (false, false);
    checkTransportStarted (true);

    if (transport.isRecording() || transport.isPlaying())
        showMessage (juce::String::fromUTF8 ("\xe2\x97\x8f ") + "Enregistrement sur "_fr + names.joinIntoString (", ")
                       + (edit->getNumCountInBeats() > 0 && ! transport.isPlaying() ? " après le décompte"_fr : juce::String()));
}

void MainComponent::onRecordingStopped()
{
    // L'état d'avant l'enregistrement est gardé avec cette prise : si une autre prise démarre tout de suite,
    // chacune est rangée avec le sien (cahier des charges §9.2 : prises répétées en boucle)
    auto snapshot = snapshotBeforeRecording;
    snapshotBeforeRecording = {};

    juce::Timer::callAfterDelay (700, [sp = juce::Component::SafePointer<MainComponent> (this), snapshot]
    {
        if (sp == nullptr || sp->edit == nullptr)
            return;

        // Chaque nouvelle prise (et chaque passage d'une boucle) va dans son propre couloir de la piste : aucune piste n'est créée.
        // Les couloirs ne s'ouvrent pas tout seuls (ils ressemblaient à de nouvelles pistes) : bouton « couloirs » de la piste.
        const int withLanes = Lanes::adoptRecording (*sp->edit, snapshot);

        // La prise est gardée tout de suite : on sauvegarde la session
        te::EditFileOperations (*sp->edit).save (false, true, false);
        sp->showMessage (withLanes > 0 ? "Nouvelle prise rangée dans les couloirs de prises de la piste (aucune piste créée), session sauvegardée. "
                                         "Bouton « couloirs » de la piste pour les voir : clic sur un morceau pour le garder, "
                                         "glisser pour garder un passage, S pour écouter une prise seule."_fr
                                       : "Prise enregistrée, session sauvegardée. Pas contente ? Cmd+Z l'efface."_fr);
        sp->updateTitle();

        // Phase 2B : proposer tout de suite de couper les silences de la nouvelle prise (aperçu, rien n'est appliqué sans accord)
        if (SilenceCut::isProposedAfterRecording() && (! sp->selfTestMode || sp->silenceProposalInTests))
        {
            juce::Array<te::Clip*> recorded;

            for (auto* t : te::getAudioTracks (*sp->edit))
                for (auto c : t->getClips())
                    if (! snapshot.clipIDsBefore.contains (c->itemID) && ! c->isMuted())
                        recorded.add (c);

            if (! SilenceCut::eligibleClips (recorded).isEmpty())
                sp->openSilencePanel (recorded, true);
        }
    });
}

void MainComponent::showCountInMenu()
{
    if (edit == nullptr)
        return;

    juce::PopupMenu m;
    m.addSectionHeader ("Décompte avant d'enregistrer"_fr);
    const auto current = edit->getCountInMode();

    const std::pair<te::Edit::CountIn, juce::String> modes[] = { { te::Edit::CountIn::none, "Aucun" },
                                                                  { te::Edit::CountIn::oneBeat, "1 temps" },
                                                                  { te::Edit::CountIn::twoBeat, "2 temps" },
                                                                  { te::Edit::CountIn::oneBar, "1 mesure" },
                                                                  { te::Edit::CountIn::twoBar, "2 mesures" } };

    for (auto& mode : modes)
        m.addItem (mode.second, true, current == mode.first, [sp = juce::Component::SafePointer<MainComponent> (this), mode]
        {
            if (sp != nullptr && sp->edit != nullptr)
            {
                sp->edit->setCountInMode (mode.first);
                sp->showMessage ("Décompte : "_fr + mode.second);
            }
        });

    m.addSectionHeader ("Métronome"_fr);
    m.addItem ("Métronome allumé (C)"_fr, true, edit->clickTrackEnabled.get(),
               [this] { commandManager.invokeDirectly (CommandIDs::toggleMetronome, true); });
    m.addItem ("Seulement pendant l'enregistrement", true, edit->clickTrackRecordingOnly.get(),
               [sp = juce::Component::SafePointer<MainComponent> (this)]
               {
                   if (sp != nullptr && sp->edit != nullptr)
                       sp->edit->clickTrackRecordingOnly = ! sp->edit->clickTrackRecordingOnly.get();
               });

    juce::PopupMenu volume;
    const std::pair<float, juce::String> volumes[] = { { 0.3f, "Faible" }, { 0.6f, "Moyen" }, { 1.0f, "Fort" } };

    for (auto& v : volumes)
        volume.addItem (v.second, true, std::abs (edit->getClickTrackVolume() - v.first) < 0.05f,
                        [sp = juce::Component::SafePointer<MainComponent> (this), v]
                        {
                            if (sp != nullptr && sp->edit != nullptr)
                                sp->edit->setClickTrackVolume (v.first);
                        });

    m.addSubMenu ("Volume du métronome"_fr, volume);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// Glisser-déposer sur la fenêtre (hors de la zone des pistes)
//==============================================================================
bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension (".docart") || (edit != nullptr && EditHelpers::isAudioFile (juce::File (f))))
            return true;

    return false;
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    for (auto& f : files)
    {
        if (juce::File (f).hasFileExtension (".docart"))
        {
            openProjectWithPrompt (juce::File (f));
            return;
        }
    }

    if (edit != nullptr)
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this), files]
        {
            if (sp != nullptr && sp->edit != nullptr)
                sp->importFiles (files, nullptr, 0_tp, false);
        });
}

//==============================================================================
// Commandes, raccourcis et menus
//==============================================================================
void MainComponent::getAllCommands (juce::Array<juce::CommandID>& c)
{
    using namespace CommandIDs;
    const juce::CommandID ids[] = { newSession, openSession, saveSession, saveSessionAs, showSessionFolder, goHome, importBeat,
                                    undo, redo, deleteSelection,
                                    playStop, stop, goToStart, record, toggleMetronome, countInMenu, toggleLoop, loopSelection,
                                    setTempo, setKey,
                                    addTrack, duplicateTrack, deleteTrack, renameTrack, moveTrackUp, moveTrackDown,
                                    splitAtPlayhead, duplicateClips, copyClips, cutClips, pasteClips, selectAllClips,
                                    toggleSnap, normaliseClips, addSection, toggleMixer, showPluginScanner, exportAudio, tuneClip, alignClips, reduceBreaths, analyseBeat, proposeMix, prepareMaster,
                                    showAutomation, toggleAutomationRead,
                                    addMarker, nextMarker, previousMarker, nudgeLeft, nudgeRight, nudgeLeftGrid, nudgeRightGrid, editShortcuts,
                                    saveNewVersion, showHistory, findMissingFiles, gatherAudioFiles, showPresetLibrary, showMediaBrowser,
                                    zoomIn, zoomOut, zoomToFit,
                                    trackHeightUp, trackHeightDown, allTracksHeightUp, allTracksHeightDown, cutSilences,
                                    waveZoomIn, waveZoomOut, waveZoomReset, toggleInspector, toggleChannelRack, groupSelectedTracks, deleteUnusedTracks, toggleTrackAutomation,
                                    studioSetup, restartAudio, deviceTest, about };
    c.addArray (ids, juce::numElementsInArray (ids));
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace CommandIDs;
    const auto cmd = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;
    const bool hasEdit = edit != nullptr;
    const bool working = hasEdit && ! startScreen.isVisible();

    switch (id)
    {
        case newSession:        info.setInfo ("Nouvelle session voix...", "Créer une nouvelle session"_fr, "Fichier", 0);
                                info.addDefaultKeypress ('n', cmd); break;
        case openSession:       info.setInfo ("Ouvrir une session...", "Ouvrir une session", "Fichier", 0);
                                info.addDefaultKeypress ('o', cmd); break;
        case saveSession:       info.setInfo ("Enregistrer", "Enregistrer la session", "Fichier", 0);
                                info.addDefaultKeypress ('s', cmd); info.setActive (hasEdit); break;
        case saveSessionAs:     info.setInfo ("Enregistrer sous...", "Enregistrer une copie de la session", "Fichier", 0);
                                info.addDefaultKeypress ('s', cmd | shift); info.setActive (hasEdit); break;
        case showSessionFolder: info.setInfo ("Afficher le dossier de la session", "Ouvrir le dossier de la session", "Fichier", 0);
                                info.setActive (hasEdit); break;
        case saveNewVersion:    info.setInfo ("Enregistrer une nouvelle version", "Enregistre la session sous « nom-02 », « nom-03 »... dans le même dossier"_fr, "Fichier", 0);
                                info.addDefaultKeypress ('s', cmd | juce::ModifierKeys::altModifier); info.setActive (hasEdit); break;
        case showHistory:       info.setInfo ("Historique des modifications...", "Toutes les modifications de la session : revenir à n'importe quel moment"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('h', cmd | shift); info.setActive (hasEdit); break;
        case findMissingFiles:  info.setInfo ("Rechercher les fichiers audio manquants...", "Retrouver dans un dossier les sons introuvables de la session"_fr, "Fichier", 0);
                                info.setActive (hasEdit && ! ProjectSafety::findMissingFiles (*edit).isEmpty()); break;
        case gatherAudioFiles:  info.setInfo ("Rassembler les fichiers audio dans la session", "Copie dans le dossier Audio de la session les sons rangés ailleurs"_fr, "Fichier", 0);
                                info.setActive (hasEdit); break;
        case goHome:            info.setInfo ("Accueil", "Écran d'accueil : nouvelle session, sessions récentes"_fr, "Fichier", 0); break;
        case importBeat:        info.setInfo ("Importer le beat...", "WAV, MP3, AIFF, M4A, FLAC...", "Fichier", 0);
                                info.addDefaultKeypress ('i', cmd); info.setActive (hasEdit); break;
        case exportAudio:       info.setInfo ("Exporter le mix et les pistes...", "Le mix et les pistes séparées en WAV"_fr, "Fichier", 0);
                                info.addDefaultKeypress ('e', cmd); info.setActive (working && ! edit->getTransport().isRecording()); break;

        case undo:              info.setInfo ("Annuler", "Annuler", "Édition"_fr, 0);
                                info.addDefaultKeypress ('z', cmd);
                                info.setActive (working && edit->getUndoManager().canUndo()); break;
        case redo:              info.setInfo ("Rétablir"_fr, "Rétablir"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('z', cmd | shift);
                               #if ! JUCE_MAC
                                info.addDefaultKeypress ('y', cmd);
                               #endif
                                info.setActive (working && edit->getUndoManager().canRedo()); break;
        case deleteSelection:   info.setInfo ("Supprimer", "Supprimer les clips sélectionnés"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::deleteKey, 0);
                                info.addDefaultKeypress (juce::KeyPress::backspaceKey, 0);
                                info.setActive (working && ! EditHelpers::getSelectedClips (selectionManager).isEmpty()); break;

        case splitAtPlayhead:   info.setInfo ("Scinder au curseur", "Scinde les clips sélectionnés (ou ceux de la piste) à la tête de lecture"_fr, "Audio", 0);
                                info.addDefaultKeypress ('x', juce::ModifierKeys::altModifier); info.setActive (working); break;
        case duplicateClips:    info.setInfo ("Dupliquer", "Duplique les clips sélectionnés juste après eux"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('d', cmd);
                                info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case copyClips:         info.setInfo ("Copier", "Copie les clips sélectionnés"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('c', cmd);
                                info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case cutClips:          info.setInfo ("Couper", "Copie puis retire les clips sélectionnés"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('x', cmd);
                                info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case pasteClips:        info.setInfo ("Coller", "Colle à la tête de lecture, sur la piste sélectionnée"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('v', cmd); info.setActive (working && ClipEdit::canPaste (*edit)); break;
        case selectAllClips:    info.setInfo ("Tout sélectionner"_fr, "Sélectionne tous les clips"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('a', cmd); info.setActive (working); break;
        case showAutomation:    info.setInfo ("Afficher l'automation de la piste", "Affiche ou cache les courbes d'automation (volume, panoramique, effets) sous la piste choisie"_fr, "Projet", 0);
                                info.addDefaultKeypress ('a', 0); info.setActive (working && (arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr) != nullptr);
                                info.setTicked (working && (arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr) != nullptr && arrangeView != nullptr
                                                  && arrangeView->getViewState().isAutomationOpen (*(arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr))); break;
        case toggleAutomationRead: info.setInfo ("Lire l'automation", "Joue les courbes d'automation de tout le projet (décoché : les réglages restent fixes)"_fr, "Projet", 0);
                                info.addDefaultKeypress ('a', cmd | juce::ModifierKeys::shiftModifier);
                                info.setActive (working); info.setTicked (working && Automation::isReading (*edit)); break;
        case toggleTrackAutomation:
        {
            auto* t = arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr;
            info.setInfo ("Automation de la piste allumée"_fr, "Coupe ou rallume toutes les courbes de la piste choisie, sans les effacer (Maj+A)"_fr, "Projet", 0);
            info.addDefaultKeypress ('a', juce::ModifierKeys::shiftModifier);
            info.setActive (working && t != nullptr);
            info.setTicked (working && t != nullptr && Automation::isTrackOn (*t));
            break;
        }
        case addMarker:         info.setInfo ("Poser un repère", "Pose un repère à la tête de lecture (on le renomme d'un double-clic dans la règle)"_fr, "Transport", 0);
                                info.addDefaultKeypress ('m', 0); info.addDefaultKeypress (juce::KeyPress::insertKey, 0); info.setActive (working); break;
        case nextMarker:        info.setInfo ("Repère suivant", "Va au repère suivant"_fr, "Transport", 0);
                                info.addDefaultKeypress ('n', shift); info.setActive (working && ! Markers::getAll (*edit).isEmpty()); break;
        case previousMarker:    info.setInfo ("Repère précédent"_fr, "Va au repère précédent"_fr, "Transport", 0);
                                info.addDefaultKeypress ('b', shift); info.setActive (working && ! Markers::getAll (*edit).isEmpty()); break;
        case nudgeLeft:         info.setInfo ("Décaler à gauche (10 ms)"_fr, "Avance les clips sélectionnés de 10 millisecondes"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::leftKey, cmd); info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case nudgeRight:        info.setInfo ("Décaler à droite (10 ms)"_fr, "Retarde les clips sélectionnés de 10 millisecondes"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::rightKey, cmd); info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case nudgeLeftGrid:     info.setInfo ("Décaler à gauche (un pas de grille)"_fr, "Avance les clips sélectionnés d'un pas de la grille"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::leftKey, cmd | shift); info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case nudgeRightGrid:    info.setInfo ("Décaler à droite (un pas de grille)"_fr, "Retarde les clips sélectionnés d'un pas de la grille"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::rightKey, cmd | shift); info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case editShortcuts:     info.setInfo ("Raccourcis clavier...", "Choisir ses propres touches pour chaque commande"_fr, "Studio", 0); break;
        case toggleSnap:        info.setInfo ("Calage sur la grille", "Les clips et les sections se placent sur la grille"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('j', 0); info.setActive (working);
                                info.setTicked (working && arrangeView != nullptr && arrangeView->getViewState().snapEnabled); break;
        case normaliseClips:    info.setInfo ("Normaliser les clips", "Règle le volume des clips sélectionnés pour que leur crête arrive à -1 dB"_fr, "Audio", 0);
                                info.setActive (working && ! ClipEdit::getSelected (selectionManager).isEmpty()); break;
        case addSection:        info.setInfo ("Ajouter une section", "Ajoute une section (couplet, refrain...) à la tête de lecture"_fr, "Projet", 0);
                                info.setActive (working); break;
        case tuneClip:          info.setInfo ("Accorder la prise...", "Éditeur de notes du clip choisi (façon VariAudio) : corriger la justesse note par note"_fr, "Audio", 0);
                                info.addDefaultKeypress ('a', juce::ModifierKeys::altModifier); info.setActive (working); break;
        case alignClips:        info.setInfo ("Aligner sur le lead", "Cale les clips choisis (doublures, chœurs, backs) sur le lead, comme VocAlign"_fr, "Audio", 0);
                                info.addDefaultKeypress ('l', juce::ModifierKeys::altModifier); info.setActive (working); break;
        case reduceBreaths:     info.setInfo ("Baisser les respirations", "Trouve les respirations des clips choisis et les baisse de 12 dB"_fr, "Audio", 0);
                                info.addDefaultKeypress ('b', juce::ModifierKeys::altModifier); info.setActive (working); break;
        case cutSilences:       info.setInfo ("Couper les silences...", "Enlève les silences entre les phrases des clips choisis, avec aperçu avant d'appliquer"_fr, "Audio", 0);
                                info.addDefaultKeypress ('s', juce::ModifierKeys::altModifier); info.setActive (working); break;
        case analyseBeat:       info.setInfo ("Trouver le tempo et la tonalité du beat"_fr, "Écoute le beat et propose de régler la session comme lui"_fr, "Projet", 0);
                                info.setActive (working); break;
        case proposeMix:        info.setInfo ("Proposer un mix des voix", "Volumes, panoramiques, effets et envois des voix, réglés et expliqués"_fr, "Projet", 0);
                                info.setActive (working); break;
        case prepareMaster:     info.setInfo ("Préparer le master pour le streaming..."_fr, "Le morceau à -14 LUFS, crête réelle sous -1 dBTP, expliqué, puis exporté"_fr, "Projet", 0);
                                info.setActive (working); break;

        case toggleInspector:   info.setInfo ("Inspecteur", "Inspecteur de piste à gauche : les réglages de la piste choisie (Alt+I)"_fr, "Fenêtre"_fr, 0);
                                info.addDefaultKeypress ('i', juce::ModifierKeys::altModifier); info.setActive (working);
                                info.setTicked (working && inspectorShown && ! mixerShown); break;
        case groupSelectedTracks: info.setInfo ("Créer un groupe pour les pistes sélectionnées..."_fr,
                                              "Un groupe nommé par toi : le son des pistes sélectionnées y va tout seul (Cmd+G)"_fr, "Projet", 0);
                                info.addDefaultKeypress ('g', cmd); info.setActive (working && arrangeView != nullptr
                                                                                      && ! RoutingActions::getSelectionForRouting (arrangeView->getViewState()).isEmpty()); break;
        case deleteUnusedTracks: info.setInfo ("Supprimer les pistes inutilisées..."_fr,
                                               "Pistes sans clip, groupes où rien n'arrive, groupes d'effets sans envoi, dossiers vides"_fr, "Projet", 0);
                                info.setActive (working); break;
        case toggleChannelRack: info.setInfo ("Réglages de la voie"_fr, "Console : inserts, EQ et envois de la piste choisie, en haut (E)"_fr, "Fenêtre"_fr, 0);
                                info.addDefaultKeypress ('e', 0); info.setActive (working);
                                info.setTicked (working && mixerShown && mixerView != nullptr && mixerView->isRackShown()); break;
        case toggleMixer:       info.setInfo ("Console", "Console : volumes, effets VST3 / AU, envois, sorties (F3)", "Fenêtre"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::F3Key, 0); info.setActive (working);
                                info.setTicked (working && mixerShown); break;
        case showPluginScanner: info.setInfo ("Rechercher mes plugins (VST3 / AU)...", "Trouver tes plugins VST3 et AU", "Studio", 0); break;
        case showPresetLibrary: info.setInfo ("Bibliothèque : presets, collections, chaînes vocales..."_fr,
                                              "Presets par rôle vocal, collections personnelles et chaînes d'effets"_fr, "Studio", 0); break;
        case showMediaBrowser:  info.setInfo ("Browser et Média..."_fr,
                                              "Sons, beats, plugins, presets, chaînes, références, projets récents, avec préécoute"_fr, "Studio", 0);
                                info.addDefaultKeypress ('f', 0); break;

        case playStop:          info.setInfo ("Lecture / Stop", "Lecture / Stop", "Transport", 0);
                                info.addDefaultKeypress (juce::KeyPress::spaceKey, 0);
                                info.setActive (working); break;
        case stop:              info.setInfo ("Stop", "Stop", "Transport", 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPad0, 0); info.setActive (working); break;
        case goToStart:         info.setInfo ("Revenir au début"_fr, "Revenir au début"_fr, "Transport", 0);
                                info.addDefaultKeypress (juce::KeyPress::homeKey, 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPadDecimalPoint, 0);
                                info.addDefaultKeypress (',', 0); info.setActive (working); break;

        case record:            info.setInfo ("Enregistrer", "Enregistrer sur les pistes armées"_fr, "Transport", 0);
                                info.addDefaultKeypress ('r', 0);
                                info.addDefaultKeypress (juce::KeyPress::numberPadMultiply, 0);
                                info.setActive (working);
                                info.setTicked (working && edit->getTransport().isRecording()); break;
        case toggleMetronome:   info.setInfo ("Métronome"_fr, "Allumer / éteindre le métronome"_fr, "Transport", 0);
                                info.addDefaultKeypress ('c', 0);
                                info.setActive (working);
                                info.setTicked (hasEdit && edit->clickTrackEnabled.get()); break;
        case countInMenu:       info.setInfo ("Décompte et métronome..."_fr, "Décompte avant l'enregistrement"_fr, "Transport", 0);
                                info.setActive (working); break;
        case toggleLoop:        info.setInfo ("Boucle", "Allumer / éteindre la boucle"_fr, "Transport", 0);
                                info.addDefaultKeypress ('l', 0);
                                info.setActive (working);
                                info.setTicked (hasEdit && edit->getTransport().looping.get()); break;
        case loopSelection:     info.setInfo ("Boucle sur le clip sélectionné"_fr, "La boucle prend la place du clip sélectionné"_fr, "Transport", 0);
                                info.addDefaultKeypress ('p', 0);
                                info.setActive (working); break;

        case setTempo:          info.setInfo ("Tempo...", "Changer le tempo du projet", "Projet", 0); info.setActive (hasEdit); break;
        case setKey:            info.setInfo ("Tonalité..."_fr, "Changer la tonalité du morceau"_fr, "Projet", 0); info.setActive (hasEdit); break;

        case addTrack:          info.setInfo ("Ajouter une piste...", "Audio mono ou stéréo, groupe, effet, dossier"_fr, "Projet", 0);
                                info.addDefaultKeypress ('t', cmd); info.setActive (working); break;
        case duplicateTrack:    info.setInfo ("Dupliquer la piste", "Dupliquer la piste sélectionnée (avec ses clips)"_fr, "Projet", 0);
                                info.addDefaultKeypress ('d', cmd | shift); info.setActive (working && getSelectedTrackItem() != nullptr); break;
        case deleteTrack:       info.setInfo ("Supprimer la piste", "Supprimer la piste sélectionnée"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::backspaceKey, cmd | shift);
                                info.addDefaultKeypress (juce::KeyPress::deleteKey, cmd | shift);
                                info.setActive (working && getSelectedTrackItem() != nullptr && ! edit->getTransport().isRecording()); break;
        case renameTrack:       info.setInfo ("Renommer la piste...", "Renommer la piste sélectionnée"_fr, "Projet", 0);
                                info.setActive (working && getSelectedTrackItem() != nullptr); break;
        case moveTrackUp:       info.setInfo ("Monter la piste", "Monter la piste sélectionnée d'un cran"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::upKey, cmd | shift);
                                info.setActive (working && getSelectedTrackItem() != nullptr && Tracks::canMoveUp (*getSelectedTrackItem())); break;
        case moveTrackDown:     info.setInfo ("Descendre la piste", "Descendre la piste sélectionnée d'un cran"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::downKey, cmd | shift);
                                info.setActive (working && getSelectedTrackItem() != nullptr && Tracks::canMoveDown (*getSelectedTrackItem())); break;
        case trackHeightUp:     info.setInfo ("Agrandir la piste"_fr, "Hauteur de la piste sélectionnée : un cran plus haute"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::upKey, juce::ModifierKeys::altModifier);
                                info.setActive (hasEdit && arrangeView != nullptr); break;
        case trackHeightDown:   info.setInfo ("Réduire la piste"_fr, "Hauteur de la piste sélectionnée : un cran plus basse"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::downKey, juce::ModifierKeys::altModifier);
                                info.setActive (hasEdit && arrangeView != nullptr); break;
        case allTracksHeightUp: info.setInfo ("Agrandir toutes les pistes", "Hauteur de toutes les pistes : un cran plus haute"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::upKey, cmd | juce::ModifierKeys::altModifier);
                                info.setActive (hasEdit && arrangeView != nullptr); break;
        case allTracksHeightDown: info.setInfo ("Réduire toutes les pistes"_fr, "Hauteur de toutes les pistes : un cran plus basse"_fr, "Projet", 0);
                                info.addDefaultKeypress (juce::KeyPress::downKey, cmd | juce::ModifierKeys::altModifier);
                                info.setActive (hasEdit && arrangeView != nullptr); break;

        case waveZoomIn:        info.setInfo ("Agrandir les formes d'onde (zoom vertical)", "Les formes d'onde plus hautes, sans changer la hauteur des pistes (aussi : Alt + molette)", "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::upKey, shift | juce::ModifierKeys::altModifier);
                                info.setActive (hasEdit && arrangeView != nullptr && arrangeView->getViewState().waveZoom < EditViewState::maxWaveZoom); break;
        case waveZoomOut:       info.setInfo ("Réduire les formes d'onde (zoom vertical)"_fr, "Les formes d'onde moins hautes, jusqu'à leur amplitude réelle"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress (juce::KeyPress::downKey, shift | juce::ModifierKeys::altModifier);
                                info.setActive (hasEdit && arrangeView != nullptr && arrangeView->getViewState().waveZoom > 1.0f); break;
        case waveZoomReset:     info.setInfo ("Formes d'onde à leur amplitude réelle"_fr, "Remet le zoom vertical des formes d'onde à 1"_fr, "Édition"_fr, 0);
                                info.setActive (hasEdit && arrangeView != nullptr && arrangeView->getViewState().waveZoom > 1.0f); break;
        case zoomIn:            info.setInfo ("Zoom avant", "Zoom avant", "Édition"_fr, 0);
                                info.addDefaultKeypress ('h', 0); info.setActive (working); break;
        case zoomOut:           info.setInfo ("Zoom arrière"_fr, "Zoom arrière"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('g', 0); info.setActive (working); break;
        case zoomToFit:         info.setInfo ("Voir toute la session", "Adapter le zoom à la session"_fr, "Édition"_fr, 0);
                                info.addDefaultKeypress ('f', shift); info.setActive (working); break;

        case studioSetup:       info.setInfo ("Configuration du studio...", "Carte son, entrées et sorties"_fr, "Studio", 0); break;
        case restartAudio:      info.setInfo ("Relancer la carte son", "Arrête puis redémarre la carte son"_fr, "Studio", 0); break;
        case deviceTest:        info.setInfo ("Tester la carte son (diagnostic)..."_fr, "Teste la lecture, la boucle et l'enregistrement avec ta carte son"_fr, "Studio", 0); break;
        case about:             info.setInfo ("À propos de DOC ART STUDIO"_fr, "À propos"_fr, "Aide", 0); break;
        default: break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    using namespace CommandIDs;

    switch (info.commandID)
    {
        case newSession:
            maybeSaveChanges ([sp = juce::Component::SafePointer<MainComponent> (this)] (bool proceed)
            {
                if (sp != nullptr && proceed)
                    sp->showStartScreen();
            });
            return true;

        case openSession:       askToOpenProject(); return true;
        case goHome:            showStartScreen(); return true;
        case studioSetup:       showStudioSetup(); return true;
        case restartAudio:      restartAudioDevice (true); return true;
        case deviceTest:        runDeviceTestFromMenu(); return true;
        case about:             showAbout(); return true;
        case showPluginScanner: MixerView::showPluginScanner (engine, this); return true;
        case showPresetLibrary: showLibraryPanel(); return true;
        case showMediaBrowser:  showBrowserPanel(); return true;
        default: break;
    }

    if (edit == nullptr)
        return false;

    auto& transport = edit->getTransport();
    auto& vs = arrangeView->getViewState();

    switch (info.commandID)
    {
        case saveSession:       saveCurrentProject(); break;
        case saveSessionAs:     saveCurrentProjectAs(); break;
        case saveNewVersion:    saveNewProjectVersion(); break;
        case showHistory:       if (edit != nullptr) showHistoryWindow (*edit, this); break;
        case findMissingFiles:  askForMissingFilesFolder(); break;
        case gatherAudioFiles:  gatherProjectAudioFiles(); break;
        case showSessionFolder: getProjectFolder().revealToUser(); break;
        case importBeat:        importBeatWithChooser(); break;
        case exportAudio:       showExportDialog(); break;

        case undo:              transport.stop (false, false); edit->getUndoManager().undo(); Lanes::syncEngine (*edit); break;
        case redo:              transport.stop (false, false); edit->getUndoManager().redo(); Lanes::syncEngine (*edit); break;
        case deleteSelection:   deleteSelectedClips(); break;
        case splitAtPlayhead:   splitClipsAtPlayhead(); break;
        case duplicateClips:    duplicateSelectedClips(); break;
        case copyClips:         copySelectedClips (false); break;
        case cutClips:          copySelectedClips (true); break;
        case pasteClips:        pasteClipsAtPlayhead(); break;
        case selectAllClips:    selectEveryClip(); break;
        case toggleSnap:        toggleGridSnap(); break;
        case addMarker:         addMarkerAtPlayhead(); break;
        case nextMarker:        goToMarker (true); break;
        case previousMarker:    goToMarker (false); break;
        case nudgeLeft:         nudgeSelectedClips (-1, false); break;
        case nudgeRight:        nudgeSelectedClips (1, false); break;
        case nudgeLeftGrid:     nudgeSelectedClips (-1, true); break;
        case nudgeRightGrid:    nudgeSelectedClips (1, true); break;
        case editShortcuts:     showShortcutsEditor(); break;
        case showAutomation:
            if (auto* t = (arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr); t != nullptr && arrangeView != nullptr)
            {
                auto& vs = arrangeView->getViewState();
                vs.setAutomationOpen (*t, ! vs.isAutomationOpen (*t));
            }
            break;
        case toggleTrackAutomation:
            if (auto* t = (arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr); t != nullptr)
                AutomationActions::toggleTrack (arrangeView->getViewState(), *t);
            break;
        case toggleAutomationRead:
            if (edit != nullptr)
            {
                Automation::setReading (*edit, ! Automation::isReading (*edit));
                showMessage (Automation::isReading (*edit) ? "Automation : les courbes sont jouées."_fr
                                                            : "Automation coupée : les courbes ne sont plus jouées (rien n'est effacé)."_fr);
            }
            break;
        case normaliseClips:    normaliseSelectedClips(); break;
        case addSection:        addSectionAtPlayhead(); break;
        case tuneClip:          tuneSelectedClip(); break;
        case alignClips:        alignSelectedOnLead(); break;
        case reduceBreaths:     reduceSelectedBreaths (-12.0f); break;
        case cutSilences:       cutSilencesOnSelection(); break;
        case analyseBeat:       analyseBeatFromMenu(); break;
        case proposeMix:        proposeVocalMix(); break;
        case prepareMaster:     showMasterPanel(); break;
        case toggleMixer:       setMixerShown (! mixerShown); break;
        case groupSelectedTracks:
            if (arrangeView != nullptr)
                RoutingActions::askCreateGroup (arrangeView->getViewState(), true);
            break;
        case deleteUnusedTracks:
            if (arrangeView != nullptr)
                RoutingActions::askDeleteUnused (arrangeView->getViewState());
            break;
        case toggleChannelRack:
            if (mixerView != nullptr)
            {
                // Console fermée : elle s'ouvre avec les réglages de la voie ; ouverte : on les affiche ou on les masque
                const bool show = ! (mixerShown && mixerView->isRackShown());

                if (! mixerShown)
                    setMixerShown (true);

                mixerView->setRackShown (show);
                commandManager.commandStatusChanged();
            }
            break;
        case toggleInspector:   setInspectorShown (! (inspectorShown && ! mixerShown)); break;

        case playStop:
            if (transport.isPlaying())
            {
                transport.stop (false, false);
            }
            else
            {
                makeLoopPlayable (false);
                playbackRecoverySteps = 0;
                playbackStuckSince = 0;
                transport.play (false);
                checkTransportStarted (false);

                if (! isAudioDeviceRunning())
                    showAudioDeviceProblem();
            }
            break;

        case stop:
            if (transport.isPlaying())
                transport.stop (false, false);
            else
                transport.setPosition (0_tp);
            break;

        case goToStart:
            transport.setPosition (0_tp);
            arrangeView->scrollToPlayhead();
            break;

        case record:            toggleRecord(); break;

        case toggleMetronome:
            edit->clickTrackEnabled = ! edit->clickTrackEnabled.get();
            showMessage (edit->clickTrackEnabled.get() ? "Métronome allumé"_fr : "Métronome éteint"_fr);
            break;

        case countInMenu:       showCountInMenu(); break;
        case toggleLoop:        doToggleLoop(); break;
        case loopSelection:     doLoopSelection(); break;
        case setTempo:          askForTempo(); break;
        case setKey:            showKeyMenu(); break;

        case addTrack:          showAddTrackDialog(); break;
        case duplicateTrack:    duplicateSelectedTrack(); break;
        case deleteTrack:       deleteSelectedTrack(); break;
        case renameTrack:       renameSelectedTrack(); break;
        case moveTrackUp:       moveSelectedTrack (true); break;
        case moveTrackDown:     moveSelectedTrack (false); break;
        case trackHeightUp:     changeTrackHeights (1, false); break;
        case waveZoomIn:        vs.waveZoomStep (1); break;
        case waveZoomOut:       vs.waveZoomStep (-1); break;
        case waveZoomReset:     vs.setWaveZoom (1.0f); break;
        case trackHeightDown:   changeTrackHeights (-1, false); break;
        case allTracksHeightUp: changeTrackHeights (1, true); break;
        case allTracksHeightDown: changeTrackHeights (-1, true); break;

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
    return { "Fichier", "Édition"_fr, "Projet", "Audio", "Média"_fr, "Transport", "Studio", "Espaces de travail", "Fenêtre"_fr, "Aide" };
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
            m.addCommandItem (cm, newSession);
            m.addCommandItem (cm, openSession);

            juce::PopupMenu recent;

            for (auto& path : AppSettings::get()->getRecentProjects())
            {
                juce::File f (path);

                if (f.existsAsFile())
                    recent.addItem (f.getFileNameWithoutExtension(), [sp = juce::Component::SafePointer<MainComponent> (this), f]
                    {
                        if (sp != nullptr)
                            sp->openProjectWithPrompt (f);
                    });
            }

            m.addSubMenu ("Sessions récentes"_fr, recent, recent.getNumItems() > 0);
            m.addCommandItem (cm, goHome);
            m.addSeparator();
            m.addCommandItem (cm, saveSession);
            m.addCommandItem (cm, saveSessionAs);
            m.addCommandItem (cm, saveNewVersion);

            // Les sauvegardes automatiques de la session (rien n'y tient la session : la barre de menus du Mac garde ses menus)
            if (edit != nullptr && projectFile != juce::File())
            {
                juce::PopupMenu autosaves;
                auto sp = juce::Component::SafePointer<MainComponent> (this);
                const auto file = projectFile;

                for (auto& f : ProjectSafety::getAutosaves (projectFile))
                    autosaves.addItem ("Sauvegarde de "_fr + ProjectSafety::describeTime (f), [sp, file, f]
                    {
                        if (sp != nullptr)
                            sp->maybeSaveChanges ([sp, file, f] (bool proceed) { if (sp != nullptr && proceed) sp->recoverFromAutosave (file, f); });
                    });

                if (autosaves.getNumItems() == 0)
                    autosaves.addItem ("(aucune pour l'instant : une toutes les 2 minutes quand la session change)"_fr, false, false, [] {});

                m.addSubMenu ("Revenir à une sauvegarde automatique"_fr, autosaves);
            }

            m.addCommandItem (cm, showSessionFolder);
            m.addSeparator();
            m.addCommandItem (cm, importBeat);
            m.addCommandItem (cm, exportAudio);
           #if ! JUCE_MAC
            m.addSeparator();
            m.addCommandItem (cm, juce::StandardApplicationCommandIDs::quit);
           #endif
            break;
        }

        case 1:
        {
            m.addCommandItem (cm, undo);
            m.addCommandItem (cm, redo);
            m.addCommandItem (cm, showHistory);
            m.addSeparator();
            m.addCommandItem (cm, cutClips);
            m.addCommandItem (cm, copyClips);
            m.addCommandItem (cm, pasteClips);
            m.addCommandItem (cm, duplicateClips);
            m.addCommandItem (cm, deleteSelection);
            m.addSeparator();
            m.addCommandItem (cm, selectAllClips);
            m.addCommandItem (cm, toggleSnap);
            m.addSeparator();
            m.addCommandItem (cm, nudgeLeft);
            m.addCommandItem (cm, nudgeRight);
            m.addCommandItem (cm, nudgeLeftGrid);
            m.addCommandItem (cm, nudgeRightGrid);
            m.addSeparator();

            juce::PopupMenu zoom;
            zoom.addCommandItem (cm, zoomIn);
            zoom.addCommandItem (cm, zoomOut);
            zoom.addCommandItem (cm, zoomToFit);
            zoom.addSeparator();
            zoom.addCommandItem (cm, trackHeightUp);
            zoom.addCommandItem (cm, trackHeightDown);
            zoom.addCommandItem (cm, allTracksHeightUp);
            zoom.addCommandItem (cm, allTracksHeightDown);
            zoom.addSeparator();
            zoom.addCommandItem (cm, waveZoomIn);
            zoom.addCommandItem (cm, waveZoomOut);
            zoom.addCommandItem (cm, waveZoomReset);
            m.addSubMenu ("Zoom", zoom);
            break;
        }

        case 2:
            m.addCommandItem (cm, addTrack);
            m.addCommandItem (cm, duplicateTrack);
            m.addCommandItem (cm, renameTrack);
            m.addCommandItem (cm, moveTrackUp);
            m.addCommandItem (cm, moveTrackDown);
            m.addCommandItem (cm, deleteTrack);
            m.addCommandItem (cm, groupSelectedTracks);
            m.addCommandItem (cm, deleteUnusedTracks);
            m.addSeparator();
            m.addCommandItem (cm, addSection);
            m.addCommandItem (cm, analyseBeat);
            m.addCommandItem (cm, proposeMix);
            m.addCommandItem (cm, prepareMaster);
            m.addSeparator();
            m.addCommandItem (cm, setTempo);
            m.addCommandItem (cm, setKey);
            m.addSeparator();
            m.addCommandItem (cm, showAutomation);
            m.addCommandItem (cm, toggleTrackAutomation);
            m.addCommandItem (cm, toggleAutomationRead);

            if (auto* t = (arrangeView != nullptr ? arrangeView->getViewState().getSelectedTrack() : nullptr))
            {
                // Sur Mac, la barre de menus garde ses menus : ils ne doivent pas tenir la piste (ni la session),
                // sinon la piste survit à sa session quand on en ouvre une autre (plantage à la réouverture)
                juce::PopupMenu modes;
                const auto id = t->itemID;
                auto sp = juce::Component::SafePointer<MainComponent> (this);
                const auto current = Automation::getMode (*t);

                for (auto mode : Automation::getModes())
                    modes.addItem (Automation::getModeName (mode), true, mode == current, [sp, id, mode]
                    {
                        if (sp != nullptr && sp->edit != nullptr)
                            if (auto* track = te::findAudioTrackForID (*sp->edit, id))
                                Automation::setMode (*track, mode);
                    });

                m.addSubMenu ("Mode d'automation de « "_fr + t->getName() + " »", modes);
            }
            break;

        case 3:
        {
            // Le travail sur le son des clips choisis : les mêmes fonctions qu'au clic droit sur un clip
            m.addCommandItem (cm, cutSilences);
            m.addCommandItem (cm, splitAtPlayhead);
            m.addSeparator();
            m.addCommandItem (cm, tuneClip);
            m.addCommandItem (cm, alignClips);
            m.addCommandItem (cm, reduceBreaths);
            m.addSeparator();

            // Sur Mac la barre de menus garde ses menus : rien n'y tient un clip, on relit le choix au moment du clic
            auto sp = juce::Component::SafePointer<MainComponent> (this);
            auto chosen = [sp]
            {
                juce::Array<te::Clip*> list;

                if (sp != nullptr && sp->edit != nullptr)
                    for (auto c : ClipEdit::getSelected (sp->selectionManager))
                        if (dynamic_cast<te::AudioClipBase*> (c) != nullptr)
                            list.add (c);

                return list;
            };

            const auto now = chosen();
            te::Clip* shown = now.isEmpty() ? nullptr : now.getFirst();
            m.addSubMenu ("Fondu d'entrée"_fr, ArrangeCanvas::makeFadeMenu (chosen, shown, true), shown != nullptr);
            m.addSubMenu ("Fondu de sortie", ArrangeCanvas::makeFadeMenu (chosen, shown, false), shown != nullptr);
            m.addSubMenu ("Volume du clip", ArrangeCanvas::makeGainMenu (chosen, shown), shown != nullptr);
            m.addCommandItem (cm, normaliseClips);
            break;
        }

        case 4:
            m.addCommandItem (cm, importBeat);
            m.addCommandItem (cm, showMediaBrowser);
            m.addCommandItem (cm, showPresetLibrary);
            m.addSeparator();
            m.addCommandItem (cm, gatherAudioFiles);
            m.addCommandItem (cm, findMissingFiles);
            m.addCommandItem (cm, showSessionFolder);
            break;

        case 5:
            m.addCommandItem (cm, playStop);
            m.addCommandItem (cm, stop);
            m.addCommandItem (cm, goToStart);
            m.addSeparator();
            m.addCommandItem (cm, record);
            m.addCommandItem (cm, toggleLoop);
            m.addCommandItem (cm, loopSelection);
            m.addCommandItem (cm, toggleMetronome);
            m.addCommandItem (cm, countInMenu);
            m.addSeparator();
            m.addCommandItem (cm, addMarker);
            m.addCommandItem (cm, nextMarker);
            m.addCommandItem (cm, previousMarker);

            if (edit != nullptr && ! Markers::getAll (*edit).isEmpty())
            {
                // Sur Mac, la barre de menus garde ses menus : rien n'y tient la session (elle peut être fermée entre-temps)
                juce::PopupMenu go;
                auto sp = juce::Component::SafePointer<MainComponent> (this);

                for (auto c : Markers::getAll (*edit))
                {
                    const auto time = Markers::getTime (*c);
                    go.addItem (juce::String (Markers::getNumber (*c)) + "  " + Markers::getName (*c) + "  ("
                                  + EditHelpers::formatBarsBeats (*edit, time).upToLastOccurrenceOf (" . ", false, false) + ")",
                                [sp, time] { if (sp != nullptr && sp->edit != nullptr) sp->edit->getTransport().setPosition (time); });
                }

                m.addSubMenu ("Aller au repère"_fr, go);
            }
            break;

        case 6:
            m.addCommandItem (cm, studioSetup);
            m.addCommandItem (cm, restartAudio);
            m.addCommandItem (cm, deviceTest);
            m.addSeparator();
            m.addCommandItem (cm, showPluginScanner);
            m.addCommandItem (cm, editShortcuts);
            break;

        case 7:
        {
            // Deux espaces de travail réels : le montage (pistes seules) et le mixage (pistes + console)
            auto sp = juce::Component::SafePointer<MainComponent> (this);
            const bool hasEdit = edit != nullptr;
            m.addItem (juce::PopupMenu::Item ("Montage : les pistes en grand (console cachée)"_fr)
                         .setTicked (hasEdit && ! mixerShown).setEnabled (hasEdit)
                         .setAction ([sp] { if (sp != nullptr) sp->setMixerShown (false); }));
            m.addItem (juce::PopupMenu::Item ("Mixage : les pistes et la console (F3)")
                         .setTicked (hasEdit && mixerShown).setEnabled (hasEdit)
                         .setAction ([sp] { if (sp != nullptr) sp->setMixerShown (true); }));
            m.addSeparator();
            m.addCommandItem (cm, zoomToFit);
            break;
        }

        case 8:
        {
            auto sp = juce::Component::SafePointer<MainComponent> (this);
            m.addCommandItem (cm, toggleInspector);
            m.addCommandItem (cm, toggleMixer);
            m.addCommandItem (cm, toggleChannelRack);
            m.addCommandItem (cm, showHistory);
            m.addCommandItem (cm, showMediaBrowser);
            m.addCommandItem (cm, showPresetLibrary);
            m.addSeparator();

            auto* window = dynamic_cast<juce::ResizableWindow*> (getTopLevelComponent());
            m.addItem (juce::PopupMenu::Item ("Plein écran"_fr).setTicked (window != nullptr && window->isFullScreen()).setEnabled (window != nullptr)
                         .setAction ([sp]
                         {
                             if (sp != nullptr)
                                 if (auto* w = dynamic_cast<juce::ResizableWindow*> (sp->getTopLevelComponent()))
                                     w->setFullScreen (! w->isFullScreen());
                         }));
            break;
        }

        case 9:
            m.addCommandItem (cm, editShortcuts);
            m.addSeparator();
            m.addCommandItem (cm, about);
            break;

        default:
            break;
    }

    return m;
}
