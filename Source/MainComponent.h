#pragma once

#include "ArrangeView.h"
#include "MixerView.h"
#include "TrackInspector.h"
#include "Export.h"
#include "TransportBar.h"
#include "StartScreen.h"
#include "Tuning.h"
#include "Align.h"
#include "Clean.h"
#include "BeatAnalysis.h"
#include "Browser.h"
#include "AutoMix.h"
#include "AutoMaster.h"
#include "SilencePanel.h"

//==============================================================================
/** Le cœur de l'application : la session ouverte, l'écran d'accueil, les menus et les raccourcis. */
class MainComponent  : public juce::Component,
                       public juce::ApplicationCommandTarget,
                       public juce::MenuBarModel,
                       public juce::FileDragAndDropTarget,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    MainComponent (te::Engine&, juce::ApplicationCommandManager&, DocArtUIBehaviour&);
    ~MainComponent() override;

    /** Au démarrage : ouvre le fichier demandé, sinon affiche l'écran d'accueil. */
    void openStartupProject (const juce::String& commandLine);

    /** Ouvre un fichier .docart (en proposant d'enregistrer la session actuelle). */
    void openProjectWithPrompt (const juce::File&);

    /** Quitter : propose d'enregistrer, puis appelle la fonction donnée. */
    void tryToQuit (std::function<void()> quitNow);

    /** Test automatique (lancé avec --selftest) : vérifie la session voix et écrit un rapport. */
    void runSelfTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);

    /** Test avec la vraie carte son (lancé avec --devicetest) : Lecture, boucle, Enregistrer, par les vraies commandes. */
    void runDeviceTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);

    /** Test du diagnostic du menu Studio (lancé avec --diagnostictest) : avec une session ouverte, le test de la
        carte son doit rouvrir cette session et afficher le rapport. */
    void runDiagnosticTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);

    std::function<void (const juce::String&)> onTitleChanged;

    // Accès pour les tests automatiques
    te::Edit* getEdit() const                                   { return edit.get(); }
    Automation::Writer* getAutomationWriter() const             { return automationWriter.get(); }
    ArrangeView* getArrangeView() const                         { return arrangeView.get(); }
    MixerView* getMixerView() const                             { return mixerView.get(); }
    ExportPanel* getExportPanel() const                         { return exportPanel.getComponent(); }
    bool isMixerShown() const                                   { return mixerShown; }
    TransportBar& getTransportBar()                             { return transportBar; }
    bool isInspectorShown() const                               { return inspectorShown; }
    TrackInspector* getInspector() const                        { return inspector.get(); }
    void setInspectorShown (bool);
    te::SelectionManager& getSelectionManager()                 { return selectionManager; }
    juce::ApplicationCommandManager& getCommandManager()        { return commandManager; }
    te::Engine& getEngine()                                     { return engine; }
    juce::File getSessionFile() const                           { return projectFile; }
    bool reopenSessionForTest()                                 { return openProjectFile (projectFile); }

    // Pour le test automatique de la phase 2A (projet vide, hauteur des pistes, prises en boucle)
    bool createSessionForTest (const VocalSession::Settings& s, juce::File parent) { return createSession (s, parent); }
    bool openSessionForTest (const juce::File& f)               { return openProjectFile (f); }
    juce::File getProjectFileForTest() const                    { return projectFile; }
    StartScreen& getStartScreenForTest()                        { return startScreen; }
    MediaBrowserPanel::Actions makeBrowserActionsForTest()      { return makeBrowserActions(); }

    /** Comme un vrai enregistrement : l'état d'avant est noté, `record` pose la prise, puis l'arrêt est traité
        exactement comme après la touche Stop (rangement dans les couloirs 0,7 s plus tard, sauvegarde). */
    void simulateRecordingForTest (std::function<void()> record)
    {
        snapshotBeforeRecording = Lanes::takeSnapshot (*edit);
        record();
        onRecordingStopped();
    }
    NoteEditor* getNoteEditor() const                           { return noteEditor.getComponent(); }
    const BeatAnalysis::Result& getLastBeatAnalysis() const     { return lastBeatAnalysis; }
    const AutoMix::Plan& getLastMixPlan() const                 { return lastMixPlan; }
    AutoMaster::Panel* getMasterPanel() const                   { return masterPanel.getComponent(); }
    void closeMasterPanel();

    /** Couper les silences (phase 2B) : ouvre la fenêtre d'aperçu pour ces clips. `afterRecording` : proposée après une prise. */
    void openSilencePanel (const juce::Array<te::Clip*>& clips, bool afterRecording);
    void closeSilencePanel();
    SilencePanel* getSilencePanelForTest() const                { return silencePanel.getComponent(); }
    /** Les tests n'ont pas la proposition après enregistrement, sauf s'ils la demandent. */
    void setSilenceProposalInTests (bool shouldPropose)         { silenceProposalInTests = shouldPropose; }

    /** Ouvre l'éditeur de notes « Accorder » pour ce clip (une seule fenêtre à la fois). */
    void showNoteEditor (te::Clip&);
    /** Ferme l'éditeur de notes ; `applyChanges` : applique d'abord les corrections pas encore appliquées. */
    void closeNoteEditor (bool applyChanges);

    //==============================================================================
    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    juce::ApplicationCommandTarget* getNextCommandTarget() override     { return juce::JUCEApplication::getInstance(); }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int topLevelMenuIndex, const juce::String& menuName) override;
    void menuItemSelected (int, int) override {}

private:
    //==============================================================================
    void setEdit (std::unique_ptr<te::Edit>, const juce::File& projectFile);
    void closeEdit();
    void showStartScreen();

    bool createSession (const VocalSession::Settings&, juce::File parentFolder = {});
    bool openProjectFile (const juce::File&);
    void saveCurrentProject();
    void changeTrackHeights (int direction, bool allTracks);     // Alt (+ Cmd) + flèche haut / bas
    void saveCurrentProjectAs();
    void askToOpenProject();
    void maybeSaveChanges (std::function<void (bool proceed)>);

    void importBeatWithChooser();
    void importFiles (const juce::StringArray& files, te::AudioTrack* target, te::TimePosition, bool replaceExisting,
                      bool newUndoStep = true);
    void offerTempoFromFileName (const juce::File& original);
    /** Écoute le beat (tempo et tonalité) et propose de régler la session comme lui (V5). */
    void offerBeatAnalysis (const juce::File& original, const juce::File& audio, bool fromMenu);
    void analyseBeatFromMenu();
    BeatAnalysis::Result lastBeatAnalysis;
    /** Proposer un mix des voix (V5) : volumes, panoramiques, effets, envois, expliqués. */
    void proposeVocalMix();
    AutoMix::Plan lastMixPlan;

    // Le master pour le streaming (V5, étape 3)
    void showMasterPanel();
    juce::Component::SafePointer<AutoMaster::Panel> masterPanel;
    juce::Component::SafePointer<SilencePanel> silencePanel;
    bool silenceProposalInTests = false;
    void cutSilencesOnSelection();
    void askForTempo();
    void showKeyMenu();

    void toggleRecord();
    void doToggleLoop();
    void deleteSelectedClips();

    // Les pistes (étape 4)
    te::Track* getSelectedTrackItem() const;
    void showAddTrackDialog();
    void tracksAdded (const juce::Array<te::Track*>&);
    void duplicateSelectedTrack();
    void renameSelectedTrack();
    void moveSelectedTrack (bool up);
    void deleteSelectedTrack();

    // Éditer (étape 5)
    void splitClipsAtPlayhead();
    void duplicateSelectedClips();
    void copySelectedClips (bool cut);
    void pasteClipsAtPlayhead();
    void selectEveryClip();
    void toggleGridSnap();
    void addMarkerAtPlayhead();
    void goToMarker (bool next);
    void nudgeSelectedClips (int direction, bool byGrid);
    void showShortcutsEditor();

    // Sécurité des projets (V6, étape 7)
    void autosaveNow();
    void offerRecovery (const juce::File& projectFile, const juce::File& autosave, bool afterCrash);
    bool recoverFromAutosave (const juce::File& projectFile, const juce::File& autosave);
    void saveNewProjectVersion();
    void askForMissingFilesFolder();
    void gatherProjectAudioFiles();
    void reportProblemsAfterOpen();
    void normaliseSelectedClips();
    void addSectionAtPlayhead();

    /** La boucle est allumée mais sa zone est trop courte : on l'éteint (sinon Lecture ou Enregistrer ne démarrent pas). */
    void makeLoopPlayable (bool forRecording);

    /** Si Lecture ou Enregistrer n'a pas démarré à cause de la carte son, on le dit dans la barre d'état. */
    void checkTransportStarted (bool recording);

public:
    /** Sur Mac : demande l'accès au micro dès l'ouverture (sans lui, une carte son avec entrées ne démarre pas). */
    void checkMicrophonePermission();

    /** Importer des fichiers comme par glisser-déposer (aussi pour le test automatique). */
    void importFilesForTest (const juce::StringArray& files, te::AudioTrack* target, te::TimePosition time, bool replaceExisting)
    {
        importFiles (files, target, time, replaceExisting);
    }

private:
    // Surveillance de la carte son : elle doit nous appeler sans arrêt, sinon rien n'avance
    void checkAudioDeviceRunning();
    bool isAudioDeviceRunning() const;
    void showAudioDeviceProblem();
    void restartAudioDevice (bool tellUser);
    juce::uint64 lastAudioCallbacks = 0;
    juce::uint32 lastAudioCallbackTime = 0;
    bool audioDeviceRunning = true;

    // Surveillance de la lecture : une fois lancée, elle doit avancer (sinon on la relance, puis on explique)
    void checkPlaybackRunning();
    void recoverPlayback();
    void showPlaybackProblem (bool wasRecording);
    te::TimePosition lastPlaybackPosition;
    juce::uint32 playbackStuckSince = 0;
    int playbackRecoverySteps = 0;

    // Test de la carte son lancé depuis le menu Studio (diagnostic sur la machine de l'utilisateur)
    void runDeviceTestFromMenu();
    /** Lance le test de la carte son (sans la question de départ), rouvre la session, puis montre le rapport. */
    void startDeviceTestFromMenu (std::function<void (bool ok, juce::String report)> whenShown);
    void showDiagnosticReport (bool ok, const juce::String& report, const juce::File& savedFile);
    bool deviceTestFromMenu = false;
    void doLoopSelection();
    Lanes::Snapshot snapshotBeforeRecording;
    void startRecordingNow();
    void showCountInMenu();
    void onRecordingStopped();
    void showStudioSetup();
    void showLibraryPanel();
    void showBrowserPanel();
    PresetLibraryPanel::Actions makeLibraryActions();
    MediaBrowserPanel::Actions makeBrowserActions();
    void showAbout();

    juce::File getProjectFolder() const     { return projectFile.getParentDirectory(); }
    juce::File getProjectFile() const       { return projectFile; }
    juce::String getProjectName() const     { return projectFile.getFileNameWithoutExtension(); }
    void updateTitle();
    void showMessage (const juce::String&);
    std::function<void (const juce::String&)> onMessageShown;   // test avec la vraie carte son : journal des messages

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    //==============================================================================
    te::Engine& engine;
    juce::ApplicationCommandManager& commandManager;
    DocArtUIBehaviour& uiBehaviour;
    te::SelectionManager selectionManager { engine };

    InputLevelMonitor inputMonitor { engine.getDeviceManager().deviceManager };

    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<Automation::Writer> automationWriter;   // le retour à la courbe d'avant (Touch, Latch)
    juce::TimedCallback autosaveTimer { [this] { autosaveNow(); } };   // sauvegarde automatique (V6, étape 7)
    juce::File projectFile;
    std::unique_ptr<ArrangeView> arrangeView;
    std::unique_ptr<TrackInspector> inspector;  // l'inspecteur de piste, à gauche (Alt+I)
    bool inspectorShown = true;
    std::unique_ptr<MixerView> mixerView;      // la console (F3)
    bool mixerShown = false;
    void setMixerShown (bool);

    juce::Component::SafePointer<ExportPanel> exportPanel;   // la fenêtre « Exporter » (Cmd+E)
    void showExportDialog();
    void closeExportDialog();

    juce::Component::SafePointer<NoteEditor> noteEditor;     // la fenêtre « Accorder » (Alt+A, double-clic sur un clip)
    void tuneSelectedClip();
    void alignSelectedOnLead();                              // Aligner sur le lead (Alt+L)
    void reduceSelectedBreaths (float gainDb);               // Baisser les respirations (Alt+B : -12 dB)

    TransportBar transportBar { commandManager };
    StatusBar statusBar { engine };
    StartScreen startScreen;
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    juce::TooltipWindow tooltipWindow { this, 600 };
    std::unique_ptr<juce::FileChooser> fileChooser;

    bool selfTestMode = false, lastModified = false, wasRecording = false;
    juce::String lastTitle;
};
