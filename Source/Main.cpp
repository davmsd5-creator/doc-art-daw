// =============================================================================
//  DOC ART STUDIO - le studio voix de DOC ART
//  Point de départ du programme : fenêtre principale, moteur audio, menus.
// =============================================================================

#include "MainComponent.h"
#include "Shortcuts.h"
#include "Fx/FxEffects.h"

//==============================================================================
class MainWindow  : public juce::DocumentWindow
{
public:
    MainWindow (te::Engine& engine, juce::ApplicationCommandManager& cm, DocArtUIBehaviour& ui, const juce::String& commandLine)
        : juce::DocumentWindow ("DOC ART STUDIO", Theme::bg, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);

        main = new MainComponent (engine, cm, ui);
        main->onTitleChanged = [this] (const juce::String& t) { setName (t); };
        setContentOwned (main, true);

        cm.registerAllCommandsForTarget (main);
        cm.registerAllCommandsForTarget (juce::JUCEApplication::getInstance());
        cm.setFirstCommandTarget (main);
        Shortcuts::load (cm);   // les touches choisies par l'utilisateur (Studio > Raccourcis clavier)
        addKeyListener (cm.getKeyMappings());

       #if JUCE_MAC
        juce::PopupMenu appleMenu;
        appleMenu.addCommandItem (&cm, CommandIDs::about);
        appleMenu.addSeparator();
        appleMenu.addCommandItem (&cm, CommandIDs::studioSetup);
        juce::MenuBarModel::setMacMainMenu (main, &appleMenu);
       #endif

        setResizable (true, false);
        setResizeLimits (1040, 660, 10000, 10000);

        auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                      ? juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt()
                      : juce::Rectangle<int> (0, 0, 1440, 900);

        centreWithSize (juce::jmin (1480, area.getWidth() - 40), juce::jmin (920, area.getHeight() - 40));
        setVisible (true);

        if (commandLine.contains ("--selftest") || commandLine.contains ("--devicetest") || commandLine.contains ("--diagnostictest"))
            startSelfTest (commandLine);
        else
        {
            main->openStartupProject (commandLine);
            main->checkMicrophonePermission();
        }
    }

    static juce::File& crashLogFile()
    {
        static juce::File f;
        return f;
    }

    /** --selftest [dossier] : test automatique, utilisé par la fabrication sur GitHub. */
    void startSelfTest (const juce::String& commandLine)
    {
        auto args = juce::StringArray::fromTokens (commandLine, true);
        const bool deviceTest = args.contains ("--devicetest");
        const bool diagnosticTest = args.contains ("--diagnostictest");
        auto index = args.indexOf (deviceTest ? "--devicetest" : (diagnosticTest ? "--diagnostictest" : "--selftest"));
        auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("DocArtStudioSelfTest");

        if (index >= 0 && index + 1 < args.size())
        {
            auto path = args[index + 1].unquoted();

            if (juce::File::isAbsolutePath (path))
                folder = juce::File (path);
        }

        // Si le studio plante pendant le test : la pile des appels (l'endroit exact du code) va dans le rapport en cours,
        // que la fabrication affiche (sur Windows, les noms viennent du fichier .pdb fabriqué à côté du programme).
        crashLogFile() = folder.getChildFile ("report-en-cours.txt");
        juce::SystemStats::setApplicationCrashHandler ([] (void*)
        {
            crashLogFile().appendText ("\n*** PLANTAGE : pile des appels ***\n" + juce::SystemStats::getStackBacktrace() + "\n",
                                       false, false, "\n");
        });

        juce::Timer::callAfterDelay (800, [this, folder, deviceTest, diagnosticTest]
        {
            auto done = [] (bool ok, juce::String report)
            {
                std::cout << report << std::endl;
                juce::JUCEApplication::getInstance()->setApplicationReturnValue (ok ? 0 : 1);
                juce::JUCEApplication::getInstance()->quit();
            };

            if (diagnosticTest)
                main->runDiagnosticTest (folder, done);
            else if (deviceTest)
                main->runDeviceTest (folder, done);
            else
                main->runSelfTest (folder, done);
        });
    }

    ~MainWindow() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #endif
    }

    MainComponent& getMainComponent()   { return *main; }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

private:
    MainComponent* main = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

//==============================================================================
class DocArtApplication  : public juce::JUCEApplication
{
public:
    DocArtApplication() = default;

    const juce::String getApplicationName() override       { return "DOC ART STUDIO"; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return true; }   // nécessaire pour la recherche des plugins

    void initialise (const juce::String& commandLine) override
    {
        // Lancé comme "chercheur de plugins" : ce processus ne fait que ça
        if (te::PluginManager::startChildProcessPluginScan (commandLine))
            return;

        settings = std::make_unique<AppSettings>();
        installFrenchTranslations();

        lookAndFeel = std::make_unique<DocArtLookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());

        auto ui = std::make_unique<DocArtUIBehaviour>();
        uiBehaviour = ui.get();
        engine = std::make_unique<te::Engine> (getApplicationName(), std::move (ui), std::make_unique<DocArtEngineBehaviour>());

        // Les effets DOC ART (V2) : la chaîne voix, la justesse en direct
        engine->getPluginManager().createBuiltInType<VoiceChainPlugin>();
        engine->getPluginManager().createBuiltInType<PitchCorrectPlugin>();
        engine->getPluginManager().createBuiltInType<DenoisePlugin>();
        engine->getPluginManager().createBuiltInType<MasterPlugin>();
        Fx::registerNativePlugins (*engine);

        commandManager = std::make_unique<juce::ApplicationCommandManager>();
        AppCommands::manager = commandManager.get();
        mainWindow = std::make_unique<MainWindow> (*engine, *commandManager, *uiBehaviour, commandLine);
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        AppCommands::manager = nullptr;
        commandManager = nullptr;
        engine = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        lookAndFeel = nullptr;
        settings = nullptr;
    }

    void systemRequestedQuit() override
    {
        if (mainWindow == nullptr)
        {
            quit();
            return;
        }

        mainWindow->getMainComponent().tryToQuit ([] { juce::JUCEApplication::getInstance()->quit(); });
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        // Double-clic sur un fichier .docart dans le Finder / l'Explorateur
        auto arg = commandLine.unquoted().trim();

        if (mainWindow != nullptr && arg.endsWithIgnoreCase (".docart") && juce::File::isAbsolutePath (arg))
            mainWindow->getMainComponent().openProjectWithPrompt (juce::File (arg));
    }

private:
    std::unique_ptr<AppSettings> settings;
    std::unique_ptr<DocArtLookAndFeel> lookAndFeel;
    std::unique_ptr<te::Engine> engine;
    DocArtUIBehaviour* uiBehaviour = nullptr;
    std::unique_ptr<juce::ApplicationCommandManager> commandManager;
    std::unique_ptr<MainWindow> mainWindow;
};

//==============================================================================
START_JUCE_APPLICATION (DocArtApplication)
