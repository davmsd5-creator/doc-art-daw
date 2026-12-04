#pragma once

#include "ArrangeView.h"
#include "MixerView.h"
#include "TopBar.h"
#include "Dialogs.h"

//==============================================================================
/** La poignée entre la fenêtre projet et la console : on la glisse pour changer la hauteur. */
class PanelDivider  : public juce::Component
{
public:
    PanelDivider()      { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

    std::function<void (int deltaY)> onDrag;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bg);
        g.setColour (isMouseOver() ? Theme::gold : Theme::surface4);
        g.fillRoundedRectangle (getLocalBounds().withSizeKeepingCentre (44, 3).toFloat(), 1.5f);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    void mouseDown (const juce::MouseEvent&) override   { lastY = 0; }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int dy = e.getDistanceFromDragStartY() - lastY;
        lastY = e.getDistanceFromDragStartY();

        if (onDrag)
            onDrag (dy);
    }

private:
    int lastY = 0;
};

//==============================================================================
/** Le cœur de l'application : le projet ouvert, les menus, les raccourcis et toutes les fenêtres. */
class MainComponent  : public juce::Component,
                       public juce::ApplicationCommandTarget,
                       public juce::MenuBarModel,
                       private juce::ChangeListener,
                       private juce::Timer
{
public:
    MainComponent (te::Engine&, juce::ApplicationCommandManager&, DocArtUIBehaviour&);
    ~MainComponent() override;

    /** Au démarrage : ouvre le fichier demandé, sinon le dernier projet, sinon en crée un. */
    void openStartupProject (const juce::String& commandLine);

    /** Ouvre un fichier .docart (en proposant d'enregistrer le projet actuel). */
    void openProjectWithPrompt (const juce::File&);

    /** Quitter : propose d'enregistrer, puis appelle la fonction donnée. */
    void tryToQuit (std::function<void()> quitNow);

    /** Test automatique (lancé avec --selftest) : crée un projet, importe, ajoute des effets,
        coupe, exporte, enregistre, recharge... et écrit un rapport. */
    void runSelfTest (const juce::File& outputFolder, std::function<void (bool ok, juce::String report)> onDone);

    std::function<void (const juce::String&)> onTitleChanged;

    //==============================================================================
    void paint (juce::Graphics&) override;
    void resized() override;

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
    void prepareInputs();

    void createNewProject (const juce::String& name, juce::File parentFolder = {});
    bool openProjectFile (const juce::File&);
    void saveCurrentProject();
    void saveCurrentProjectAs();
    void askToCreateNewProject();
    void askToOpenProject();
    void maybeSaveChanges (std::function<void (bool proceed)>);

    void importAudioWithChooser();
    void importFiles (const juce::StringArray& files, int startTrackIndex, te::TimePosition);
    void addTrack();
    void deleteTrack (te::AudioTrack&);
    void renameClip (te::Clip&);
    void toggleRecord();
    void toggleLoopMode();
    void setLoopToSelection();
    void showExportWindow();
    void showStudioSetup();
    void showPluginManager();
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

    std::unique_ptr<te::Edit> edit;
    juce::File projectFile;
    std::unique_ptr<ArrangeView> arrangeView;
    std::unique_ptr<MixerView> mixerView;

    TopBar topBar { commandManager };
    StatusBar statusBar { engine };
    PanelDivider divider;
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    juce::TooltipWindow tooltipWindow { this, 700 };
    std::unique_ptr<juce::FileChooser> fileChooser;

    bool mixerVisible = true, selfTestMode = false;
    int mixerHeight = 330;
    bool wasRecording = false, lastModified = false;
    juce::String lastTitle;
};
