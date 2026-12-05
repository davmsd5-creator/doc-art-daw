#pragma once

#include "ArrangeView.h"
#include "TransportBar.h"
#include "StartScreen.h"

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

    std::function<void (const juce::String&)> onTitleChanged;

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
    void doLoopSelection();
    Lanes::Snapshot snapshotBeforeRecording;
    void startRecordingNow();
    void showCountInMenu();
    void onRecordingStopped();
    void showStudioSetup();
    void showAbout();

    juce::File getProjectFolder() const     { return projectFile.getParentDirectory(); }
    juce::String getProjectName() const     { return projectFile.getFileNameWithoutExtension(); }
    void updateTitle();
    void showMessage (const juce::String&);

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    //==============================================================================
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
