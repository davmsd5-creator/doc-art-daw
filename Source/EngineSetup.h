#pragma once

#include "Theme.h"

//==============================================================================
/** Réglages de l'application (projets récents, options...), sauvegardés sur le disque. */
class AppSettings
{
public:
    AppSettings()
    {
        juce::PropertiesFile::Options o;
        o.applicationName     = "DOC ART STUDIO";
        o.filenameSuffix      = ".settings";
        o.folderName          = "DOC ART STUDIO";
        o.osxLibrarySubFolder = "Application Support";
        o.millisecondsBeforeSaving = 1000;
        props = std::make_unique<juce::PropertiesFile> (o);
        instance = this;
    }

    ~AppSettings()
    {
        props->saveIfNeeded();
        instance = nullptr;
    }

    static AppSettings* get()           { return instance; }
    juce::PropertiesFile& getProps()    { return *props; }

    //==============================================================================
    bool getBool (const juce::String& key, bool defaultValue) const   { return props->getBoolValue (key, defaultValue); }
    void setBool (const juce::String& key, bool v)                    { props->setValue (key, v); }
    int getInt (const juce::String& key, int defaultValue) const      { return props->getIntValue (key, defaultValue); }
    void setInt (const juce::String& key, int v)                      { props->setValue (key, v); }

    juce::StringArray getRecentProjects() const
    {
        juce::StringArray list;
        list.addTokens (props->getValue ("recentProjects"), "\n", {});
        list.removeEmptyStrings();
        return list;
    }

    void addRecentProject (const juce::File& f)
    {
        auto list = getRecentProjects();
        list.removeString (f.getFullPathName());
        list.insert (0, f.getFullPathName());

        while (list.size() > 10)
            list.remove (list.size() - 1);

        props->setValue ("recentProjects", list.joinIntoString ("\n"));
    }

    juce::File getLastProject() const
    {
        auto list = getRecentProjects();
        return list.isEmpty() ? juce::File() : juce::File (list[0]);
    }

    /** Dossier où sont rangés les projets : Documents/DOC ART STUDIO/Projets */
    static juce::File getProjectsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("DOC ART STUDIO").getChildFile ("Projets");
    }

private:
    std::unique_ptr<juce::PropertiesFile> props;
    inline static AppSettings* instance = nullptr;
};

//==============================================================================
/** Traduction en français des fenêtres standard (carte son, liste des plugins...). */
inline void installFrenchTranslations()
{
    const char* french = R"FR(language: French
countries: fr be ch lu mc ca

"Output:" = "Sortie :"
"Input:" = "Entrée :"
"Device:" = "Périphérique :"
"Audio device type:" = "Type de pilote audio :"
"Sample rate:" = "Fréquence d'échantillonnage :"
"Audio buffer size:" = "Taille du tampon audio :"
"Active output channels:" = "Sorties actives :"
"Active input channels:" = "Entrées actives :"
"Active MIDI inputs:" = "Entrées MIDI actives :"
"MIDI Output:" = "Sortie MIDI :"
"No MIDI inputs available" = "Aucune entrée MIDI disponible"
"(no audio input channels found)" = "(aucune entrée audio trouvée)"
"(no audio output channels found)" = "(aucune sortie audio trouvée)"
"Control Panel" = "Panneau de configuration"
"Opens the device's own control panel" = "Ouvre le panneau de réglages de la carte son"
"Reset Device" = "Réinitialiser"
"Resets the audio interface - sometimes needed after changing a device's properties in its custom control panel" = "Réinitialise la carte son (parfois utile après un changement dans son panneau de réglages)"
"Show advanced settings..." = "Afficher les réglages avancés..."
"Test" = "Tester"
"Testing" = "Test en cours"
"Plays a test tone" = "Joue un son de test"
"Error when trying to open audio device!" = "Impossible d'ouvrir la carte son !"
"none" = "aucun"
"Scan" = "Rechercher"
"Cancel" = "Annuler"
"OK" = "OK"
"Options..." = "Options..."
"Name" = "Nom"
"Format" = "Format"
"Category" = "Catégorie"
"Manufacturer" = "Fabricant"
"Description" = "Description"
"Clear list" = "Vider la liste"
"Remove selected plug-in from list" = "Retirer le plugin sélectionné de la liste"
"Remove plug-in from list" = "Retirer le plugin de la liste"
"Remove any plug-ins whose files no longer exist" = "Retirer les plugins dont les fichiers n'existent plus"
"Show folder containing selected plug-in" = "Afficher le dossier du plugin sélectionné"
"Show folder containing plug-in" = "Afficher le dossier du plugin"
"Remove all XFMTX plug-ins" = "Retirer tous les plugins XFMTX"
"Scan for new or updated XFMTX plug-ins" = "Rechercher les plugins XFMTX nouveaux ou mis à jour"
"Select folders to scan..." = "Choisir les dossiers à analyser..."
"Scanning for plug-ins..." = "Recherche des plugins..."
"Searching for all possible plug-in files..." = "Recherche de tous les fichiers de plugins..."
"Plugin Scanning" = "Recherche des plugins"
"Scan complete" = "Recherche terminée"
"The following files appeared to be plugin files, but failed to load correctly" = "Ces fichiers ressemblent à des plugins mais n'ont pas pu être chargés"
"The following files encountered fatal errors during validation" = "Ces fichiers ont provoqué une erreur grave pendant la vérification"
"Deactivated after failing to initialise correctly" = "Désactivé après un échec au démarrage"
"Recording" = "Prise"
"Take" = "Prise"
"Recording error - disk space is getting dangerously low!" = "Attention : le disque est presque plein, l'enregistrement risque de s'arrêter !"
"Recording is only possible  when at least one active input device is assigned to a track" = "Pour enregistrer, choisis d'abord une entrée audio sur une piste."
"Recording already in progress" = "Un enregistrement est déjà en cours"
"Input 123" = "Entrée 123"
"Output 123" = "Sortie 123"
"to" = "à"
"reset to defaults" = "Revenir aux touches d'origine"
"Reset to defaults" = "Revenir aux touches d'origine"
"Are you sure you want to reset all the key-mappings to their default state?" = "Remettre toutes les touches comme au départ ?"
"Reset" = "Remettre"
"Adds a new key-mapping" = "Ajouter une touche à cette commande"
"Click to change this key-mapping" = "Clique pour changer ou enlever cette touche"
"Change this key-mapping" = "Changer cette touche"
"Remove this key-mapping" = "Enlever cette touche"
"New key-mapping" = "Nouvelle touche"
"Please press a key combination now..." = "Appuie maintenant sur la touche (ou la combinaison de touches)..."
"Key" = "Touche"
"Currently assigned to \"CMDN\"" = "Déjà utilisée par « CMDN »"
"Change key-mapping" = "Changer la touche"
"This key is already assigned to the command \"CMDN\"" = "Cette touche est déjà utilisée par la commande « CMDN »"
"Do you want to re-assign it to this new command instead?" = "La donner plutôt à cette commande ?"
"Re-assign" = "La donner à cette commande"
)FR";

    juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (juce::String::fromUTF8 (french), false));
}

//==============================================================================
/** Réglages du moteur : recherche des plugins dans un processus séparé, entrées audio... */
class DocArtEngineBehaviour  : public te::EngineBehaviour
{
public:
    /** Si un plugin plante pendant la recherche, seul le petit processus de recherche s'arrête. */
    bool canScanPluginsOutOfProcess() override              { return true; }

    /** Les enregistrements vont dans le dossier Audio du projet : "Voix - Prise 1.wav"... */
    juce::File getFileForNewAudioRecording (te::Track& track, const juce::String& fileExtension) override
    {
        auto& edit = track.edit;

        if (! edit.editFileRetriever)
            return {};

        auto editFile = edit.editFileRetriever();

        if (editFile == juce::File())
            return {};

        auto folder = editFile.getParentDirectory().getChildFile ("Audio");
        auto base = juce::File::createLegalFileName (track.getName().trim()).trim();

        if (base.isEmpty())
            base = "Audio";

        for (int take = 1; take < 100000; ++take)
        {
            auto f = folder.getChildFile (base + " - Prise " + juce::String (take) + fileExtension);

            if (! f.exists())
                return f;
        }

        return {};
    }

    /** On décrit nous-mêmes les entrées, comme les bus d'entrée de Cubase : une entrée mono par prise
        (idéal pour un micro), puis les paires stéréo (1+2, 3+4...) pour les pistes stéréo. */
    bool isDescriptionOfWaveDevicesSupported() override     { return true; }

    void describeWaveDevices (std::vector<te::WaveDeviceDescription>& devices,
                              juce::AudioIODevice& device, bool isInput) override
    {
        devices.clear();
        const auto names = isInput ? device.getInputChannelNames() : device.getOutputChannelNames();
        const int numChannels = names.size();

        if (isInput)
        {
            for (int i = 0; i < numChannels; ++i)
                devices.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) i, 1, true));

            for (int i = 0; i + 1 < numChannels; i += 2)
                devices.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) i, 2, true));
        }
        else
        {
            for (int i = 0; i < numChannels; i += 2)
                devices.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) i,
                                                                               (uint32_t) juce::jmin (2, numChannels - i), true));
        }
    }

    /** Pistes sans limite (comme Cubase) : le moteur en accepte bien plus que ce qu'on utilisera jamais.
        Beaucoup de clips par piste (les couloirs de prises en créent) et de quoi envoyer vers beaucoup d'effets. */
    te::EditLimits getEditLimits() override
    {
        te::EditLimits limits;
        limits.maxNumTracks = 100000;
        limits.maxClipsInTrack = 100000;
        limits.maxPluginsOnTrack = 256;
        limits.maxNumMasterPlugins = 16;
        return limits;
    }
};

//==============================================================================
/** Fenêtre de réglages simple pour les effets intégrés (ceux qui n'ont pas d'interface à eux). */
class GenericPluginEditor  : public te::Plugin::EditorComponent,
                             private juce::Timer
{
public:
    GenericPluginEditor (te::Plugin& p)  : plugin (p)
    {
        for (auto* param : plugin.getAutomatableParameters())
        {
            auto* row = rows.add (new Row (*param));
            addAndMakeVisible (row->name);
            addAndMakeVisible (row->slider);
            addAndMakeVisible (row->value);
        }

        if (rows.isEmpty())
        {
            emptyLabel.setText ("Cet effet n'a pas de réglages."_fr, juce::dontSendNotification);
            emptyLabel.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (emptyLabel);
        }

        setSize (440, juce::jmax (90, 24 + rows.size() * 34));
        startTimerHz (10);
    }

    bool allowWindowResizing() override                         { return false; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        emptyLabel.setBounds (r);

        for (auto* row : rows)
        {
            auto line = r.removeFromTop (34);
            row->name.setBounds (line.removeFromLeft (130));
            row->value.setBounds (line.removeFromRight (80));
            row->slider.setBounds (line.reduced (6, 6));
        }
    }

private:
    struct Row
    {
        Row (te::AutomatableParameter& p)  : param (p)
        {
            name.setText (param.getParameterName(), juce::dontSendNotification);
            name.setFont (Theme::font (13.5f));
            name.setColour (juce::Label::textColourId, Theme::textDim);

            const auto range = param.getValueRange();
            slider.setSliderStyle (juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            slider.setRange (range.getStart(), range.getEnd(), 0.0);
            slider.setValue (param.getCurrentValue(), juce::dontSendNotification);
            slider.setWantsKeyboardFocus (false);

            if (auto def = param.getDefaultValue())
                slider.setDoubleClickReturnValue (true, *def);

            slider.onDragStart = [this] { param.getEdit().getUndoManager().beginNewTransaction (param.getParameterName()); };
            slider.onValueChange = [this] { param.setParameter ((float) slider.getValue(), juce::sendNotification); };

            value.setFont (Theme::font (13.0f));
            value.setJustificationType (juce::Justification::centredRight);
            update();
        }

        void update()
        {
            if (! slider.isMouseButtonDown())
                slider.setValue (param.getCurrentValue(), juce::dontSendNotification);

            value.setText (param.getCurrentValueAsStringWithLabel(), juce::dontSendNotification);
        }

        te::AutomatableParameter& param;
        juce::Label name, value;
        juce::Slider slider;
    };

    void timerCallback() override
    {
        for (auto* row : rows)
            row->update();
    }

    te::Plugin& plugin;
    juce::OwnedArray<Row> rows;
    juce::Label emptyLabel;
};

//==============================================================================
/** Accès aux raccourcis clavier depuis toutes les fenêtres (ex. la barre d'espace dans une fenêtre de plugin). */
struct AppCommands
{
    inline static juce::ApplicationCommandManager* manager = nullptr;
};

//==============================================================================
/** La fenêtre qui affiche l'interface d'un plugin (VST3, AU ou effet intégré). */
class PluginWindow  : public juce::DocumentWindow
{
public:
    PluginWindow (te::Plugin& p)
        : juce::DocumentWindow (p.getName(), Theme::surface1, juce::DocumentWindow::closeButton, true),
          plugin (p), windowState (*p.windowState)
    {
        setUsingNativeTitleBar (true);
        getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
        setResizeLimits (100, 50, 4000, 4000);

        recreateEditor();

        auto pos = plugin.windowState->choosePositionForPluginWindow();
        setBoundsConstrained (getLocalBounds() + pos);

        // Les fenêtres de plugins restent au-dessus de la fenêtre du projet
        setAlwaysOnTop (true);
        updateStoredBounds = true;

        // Les raccourcis (lecture, enregistrement...) marchent aussi depuis la fenêtre du plugin
        if (AppCommands::manager != nullptr)
            addKeyListener (AppCommands::manager->getKeyMappings());
    }

    ~PluginWindow() override
    {
        if (AppCommands::manager != nullptr)
            removeKeyListener (AppCommands::manager->getKeyMappings());

        updateStoredBounds = false;
        plugin.edit.flushPluginStateIfNeeded (plugin);
        setEditor (nullptr);
    }

    static std::unique_ptr<juce::Component> create (te::Plugin& plugin)
    {
        if (auto externalPlugin = dynamic_cast<te::ExternalPlugin*> (&plugin))
            if (externalPlugin->getAudioPluginInstance() == nullptr)
                return {};

        std::unique_ptr<PluginWindow> w;

        {
            struct Blocker : public juce::Component { void inputAttemptWhenModal() override {} };
            Blocker blocker;
            blocker.enterModalState (false);
            w = std::make_unique<PluginWindow> (plugin);
        }

        if (w == nullptr || w->editor == nullptr)
            return {};

        w->setVisible (true);
        w->toFront (true);
        return w;
    }

    void recreateEditor()
    {
        setEditor (nullptr);

        auto ed = plugin.createEditor();

        if (ed == nullptr)
            ed = std::make_unique<GenericPluginEditor> (plugin);

        setEditor (std::move (ed));
    }

    void recreateEditorAsync()
    {
        setEditor (nullptr);

        juce::Timer::callAfterDelay (50, [sp = juce::Component::SafePointer<PluginWindow> (this)]
        {
            if (sp != nullptr)
                sp->recreateEditor();
        });
    }

private:
    void setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEditor)
    {
        JUCE_AUTORELEASEPOOL
        {
            setConstrainer (nullptr);
            editor.reset();

            if (newEditor != nullptr)
            {
                editor = std::move (newEditor);
                setContentNonOwned (editor.get(), true);
            }

            setResizable (editor == nullptr || editor->allowWindowResizing(), false);

            if (editor != nullptr && editor->allowWindowResizing())
                setConstrainer (editor->getBoundsConstrainer());
        }
    }

    void moved() override
    {
        if (updateStoredBounds)
        {
            plugin.windowState->lastWindowBounds = getBounds();
            plugin.edit.pluginChanged (plugin);
        }
    }

    void closeButtonPressed() override              { windowState.closeWindowExplicitly(); }
    float getDesktopScaleFactor() const override    { return 1.0f; }

    te::Plugin& plugin;
    te::PluginWindowState& windowState;
    std::unique_ptr<te::Plugin::EditorComponent> editor;
    bool updateStoredBounds = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginWindow)
};

//==============================================================================
/** Fenêtre de progression pour les tâches longues du moteur. */
class EngineTaskRunner  : public juce::ThreadWithProgressWindow
{
public:
    EngineTaskRunner (te::ThreadPoolJobWithProgress& j)
        : juce::ThreadWithProgressWindow (j.getJobName().isNotEmpty() ? j.getJobName() : juce::String ("Traitement en cours..."),
                                          true, false),
          job (j)
    {
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            if (job.runJob() == juce::ThreadPoolJob::jobHasFinished)
                break;

            setProgress (job.getCurrentTaskProgress());
        }
    }

private:
    te::ThreadPoolJobWithProgress& job;
};

//==============================================================================
/** Comment le moteur affiche ses fenêtres (plugins, progression...). */
class DocArtUIBehaviour  : public te::UIBehaviour
{
public:
    std::unique_ptr<juce::Component> createPluginWindow (te::PluginWindowState& pws) override
    {
        if (auto ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
            return PluginWindow::create (ws->plugin);

        return {};
    }

    void recreatePluginWindowContentAsync (te::Plugin& p) override
    {
        if (auto* w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
            return w->recreateEditorAsync();

        te::UIBehaviour::recreatePluginWindowContentAsync (p);
    }

    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
    {
        EngineTaskRunner runner (job);
        runner.runThread();
    }

    te::Edit* getCurrentlyFocusedEdit() override                     { return currentEdit; }
    te::Edit* getLastFocusedEdit() override                          { return currentEdit; }
    te::SelectionManager* getCurrentlyFocusedSelectionManager() override { return currentSelection; }

    juce::Array<te::Edit*> getAllOpenEdits() override
    {
        juce::Array<te::Edit*> edits;

        if (currentEdit != nullptr)
            edits.add (currentEdit);

        return edits;
    }

    /** Les messages du moteur audio (lecture ou enregistrement refusés...) vont dans la barre d'état de l'appli. */
    void showWarningMessage (const juce::String& message) override    { showEngineMessage (message); }
    void showInfoMessage (const juce::String& message) override       { showEngineMessage (message); }

    std::function<void (const juce::String&)> onMessage;

    te::Edit* currentEdit = nullptr;
    te::SelectionManager* currentSelection = nullptr;

private:
    void showEngineMessage (const juce::String& message)
    {
        if (! juce::MessageManager::getInstance()->isThisTheMessageThread())
        {
            juce::MessageManager::callAsync ([this, message] { showEngineMessage (message); });
            return;
        }

        if (onMessage)
            onMessage (translate (message));
        else
            te::UIBehaviour::showInfoMessage (message);
    }

    static juce::String translate (const juce::String& m)
    {
        if (m.containsIgnoreCase ("Can't play in loop mode"))
            return juce::String::fromUTF8 ("Lecture impossible : la zone de boucle est trop petite. Glisse sur la règle pour la choisir, ou éteins la boucle (L).");

        if (m.containsIgnoreCase ("To record in loop mode"))
            return juce::String::fromUTF8 ("Pour enregistrer en boucle, la zone de boucle doit durer au moins 2 secondes. Agrandis-la sur la règle, ou éteins la boucle (L).");

        if (m.containsIgnoreCase ("Recording is only possible"))
            return juce::String::fromUTF8 ("Pour enregistrer, arme une piste voix (bouton R) avec une entrée de la carte son.");

        if (m.containsIgnoreCase ("either loop mode or punch"))
            return juce::String::fromUTF8 ("On ne peut pas enregistrer en boucle et en punch en même temps.");

        return m;
    }
};
