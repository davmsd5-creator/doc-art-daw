#pragma once

#include "ArrangeView.h"
#include "TransportBar.h"
#include "StartScreen.h"
#include "ClipEditing.h"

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

    void openStartupProject (const juce::String& commandLine);
    void openProjectWithPrompt (const juce::File&);
    void tryToQuit (std::function<void()> quitNow);
    void runSelfTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);
    void runDeviceTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);
    void runDiagnosticTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);

    std::function<void (const juce::String&)> onTitleChanged;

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
    void setEdit (std::unique_ptr<te::Edit>, const juce::File& projectFile);
    void closeEdit();
    void showStartScreen();

    bool createSession (const VocalSession::Settings&, juce::File parentFolder = {});
    bool openProjectFile (const juce::File&);
    void saveCurrentProject();
    void saveCurrentProjectAs();
    void askToOpenProject();
    void maybeSaveChanges (std::function<void (bool proceed)>);

    void importBeatWithChooser();
    void importFiles (const juce::StringArray& files, te::AudioTrack* target, te::TimePosition, bool replaceExisting);
    void offerTempoFromFileName (const juce::File& original);
    void askForTempo();
    void showKeyMenu();

    void toggleRecord();
    void doToggleLoop();
    void deleteSelectedClips();

    te::Track* getSelectedTrackItem() const;
    void showAddTrackDialog();
    void tracksAdded (const juce::Array<te::Track*>&);
    void duplicateSelectedTrack();
    void renameSelectedTrack();
    void moveSelectedTrack (bool up);
    void deleteSelectedTrack();

    void splitSelectedAtPlayhead();
    void duplicateSelectedClips();
    void nudgeSelectedClips (bool left);
    void fadeSelectedClips (bool fadeIn);
    void editSelectedClipGain();
    void addSectionMarker();

    void makeLoopPlayable (bool forRecording);
    void checkTransportStarted (bool recording);

public:
    void checkMicrophonePermission();

private:
    void checkAudioDeviceRunning();
    bool isAudioDeviceRunning() const;
    void showAudioDeviceProblem();
    void restartAudioDevice (bool tellUser);
    juce::uint64 lastAudioCallbacks = 0;
    juce::uint32 lastAudioCallbackTime = 0;
    bool audioDeviceRunning = true;

    void checkPlaybackRunning();
    void recoverPlayback();
    void showPlaybackProblem (bool wasRecording);
    te::TimePosition lastPlaybackPosition;
    juce::uint32 playbackStuckSince = 0;
    int playbackRecoverySteps = 0;

    void runDeviceTestFromMenu();
    void startDeviceTestFromMenu (std::function<void (bool ok, juce::String report)> whenShown);
    void showDiagnosticReport (bool ok, const juce::String& report, const juce::File& savedFile);
    bool deviceTestFromMenu = false;
    void doLoopSelection();
    Lanes::Snapshot snapshotBeforeRecording;
    void startRecordingNow();
    void showCountInMenu();
    void onRecordingStopped();
    void showStudioSetup();
    void showAbout();

    juce::File getProjectFolder() const     { return projectFile.getParentDirectory(); }
    juce::File getProjectFile() const       { return projectFile; }
    juce::String getProjectName() const     { return projectFile.getFileNameWithoutExtension(); }
    void updateTitle();
    void showMessage (const juce::String&);
    std::function<void (const juce::String&)> onMessageShown;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    te::Engine& engine;
    juce::ApplicationCommandManager& commandManager;
    DocArtUIBehaviour& uiBehaviour;
    te::SelectionManager selectionManager { engine };

    InputLevelMonitor inputMonitor { engine.getDeviceManager().deviceManager };

    std::unique_ptr<te::Edit> edit;
    juce::File projectFile;
    std::unique_ptr<ArrangeView> arrangeView;

    TransportBar transportBar { commandManager };
    StatusBar statusBar { engine };
    StartScreen startScreen;
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    juce::TooltipWindow tooltipWindow { this, 600 };
    std::unique_ptr<juce::FileChooser> fileChooser;

    bool selfTestMode = false, lastModified = false, wasRecording = false;
    juce::String lastTitle;
};
