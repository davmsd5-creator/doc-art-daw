#pragma once

#include "EditHelpers.h"

//==============================================================================
/** Ouvre un composant dans une petite fenêtre (non bloquante). */
inline void showPanelWindow (const juce::String& title, juce::Component* content, juce::Component* parent, bool resizable = true)
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = title;
    o.dialogBackgroundColour = Theme::surface1;
    o.content.setOwned (content);
    o.componentToCentreAround = parent;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = resizable;
    o.useBottomRightCornerResizer = false;
    o.launchAsync();
}

//==============================================================================
/** Configuration du studio : choix de la carte son, fréquence, tampon, entrées. */
class StudioSetupPanel  : public juce::Component
{
public:
    explicit StudioSetupPanel (te::Engine& e)
        : engine (e),
          selector (e.getDeviceManager().deviceManager, 0, 256, 0, 256, false, false, true, false)
    {
        addAndMakeVisible (selector);

        title.setText ("Carte son", juce::dontSendNotification);
        title.setFont (Theme::font (16.0f, true));
        addAndMakeVisible (title);

        help.setText ("Choisis ta carte son (interface audio), puis une taille de tampon basse (128 ou 256) "
                      "pour enregistrer sans retard. Monte-la (512 ou 1024) si le son craque pendant le mixage.",
                      juce::dontSendNotification);
        help.setFont (Theme::font (13.0f));
        help.setColour (juce::Label::textColourId, Theme::textDim);
        addAndMakeVisible (help);

        stereoInputs.setButtonText ("Entrées en paires stéréo (1+2, 3+4...) au lieu d'entrées mono"_fr);
        stereoInputs.setToggleState (AppSettings::get()->getBool ("stereoInputs", false), juce::dontSendNotification);
        stereoInputs.onClick = [this]
        {
            AppSettings::get()->setBool ("stereoInputs", stereoInputs.getToggleState());
            engine.getDeviceManager().rescanWaveDeviceList();
        };
        addAndMakeVisible (stereoInputs);

        copyFiles.setButtonText ("Copier les fichiers importés dans le dossier du projet (recommandé)"_fr);
        copyFiles.setToggleState (AppSettings::get()->getBool ("copyImportedFiles", true), juce::dontSendNotification);
        copyFiles.onClick = [this] { AppSettings::get()->setBool ("copyImportedFiles", copyFiles.getToggleState()); };
        addAndMakeVisible (copyFiles);

        setSize (600, 640);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (18);
        title.setBounds (r.removeFromTop (26));
        help.setBounds (r.removeFromTop (46));
        r.removeFromTop (6);
        copyFiles.setBounds (r.removeFromBottom (26));
        stereoInputs.setBounds (r.removeFromBottom (26));
        r.removeFromBottom (8);
        selector.setBounds (r);
    }

private:
    te::Engine& engine;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label title, help;
    juce::ToggleButton stereoInputs, copyFiles;
};

//==============================================================================
/** Gestionnaire de plugins : recherche des VST3 / AU installés sur l'ordinateur. */
class PluginManagerPanel  : public juce::Component
{
public:
    explicit PluginManagerPanel (te::Engine& e)
        : engine (e),
          list (e.getPluginManager().pluginFormatManager,
                e.getPluginManager().knownPluginList,
                e.getTemporaryFileManager().getTempFile ("PluginScanDeadMansPedal"),
                std::addressof (e.getPropertyStorage().getPropertiesFile()),
                true)
    {
        title.setText ("Tes plugins", juce::dontSendNotification);
        title.setFont (Theme::font (16.0f, true));
        addAndMakeVisible (title);

        help.setText ("Clique sur un bouton de recherche : DOC ART STUDIO trouve les plugins installés sur ton "_fr
                      "ordinateur (Waves, FabFilter, Antares...). Si un plugin plante, la recherche continue sans lui.",
                      juce::dontSendNotification);
        help.setFont (Theme::font (13.0f));
        help.setColour (juce::Label::textColourId, Theme::textDim);
        addAndMakeVisible (help);

        auto& fm = engine.getPluginManager().pluginFormatManager;

        for (auto* format : fm.getFormats())
        {
            const auto name = format->getName();

            if (! (name.containsIgnoreCase ("VST3") || name.containsIgnoreCase ("AudioUnit") || name.containsIgnoreCase ("LADSPA")))
                continue;

            auto label = name.containsIgnoreCase ("AudioUnit") ? juce::String ("Rechercher les plugins AU")
                                                               : "Rechercher les plugins " + name;
            auto* b = scanButtons.add (new juce::TextButton (label));
            b->setColour (juce::TextButton::buttonColourId, Theme::gold);
            b->setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            b->onClick = [this, format] { list.scanFor (*format); };
            addAndMakeVisible (b);
        }

        addAndMakeVisible (list);
        setSize (820, 600);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        title.setBounds (r.removeFromTop (24));
        help.setBounds (r.removeFromTop (40));
        r.removeFromTop (6);

        auto buttons = r.removeFromTop (32);

        for (auto* b : scanButtons)
        {
            b->setBounds (buttons.removeFromLeft (230));
            buttons.removeFromLeft (8);
        }

        r.removeFromTop (10);
        list.setBounds (r);
    }

private:
    te::Engine& engine;
    juce::PluginListComponent list;
    juce::Label title, help;
    juce::OwnedArray<juce::TextButton> scanButtons;
};

//==============================================================================
/** Exporter le mixage : choix du format, de la qualité, de la zone et du volume final. */
class ExportPanel  : public juce::Component,
                     private juce::Timer
{
public:
    ExportPanel (te::Edit& e, juce::File defaultFile)
        : edit (e), destination (std::move (defaultFile))
    {
        title.setText ("Exporter le mixage", juce::dontSendNotification);
        title.setFont (Theme::font (17.0f, true));
        addAndMakeVisible (title);

        auto setupLabel = [this] (juce::Label& l, const juce::String& text)
        {
            l.setText (text, juce::dontSendNotification);
            l.setFont (Theme::font (13.5f));
            l.setColour (juce::Label::textColourId, Theme::textDim);
            addAndMakeVisible (l);
        };

        setupLabel (formatLabel, "Format");
        setupLabel (rateLabel, "Fréquence"_fr);
        setupLabel (rangeLabel, "Zone");
        setupLabel (levelLabel, "Volume final");
        setupLabel (fileLabel, "Fichier");

        format.addItem ("WAV 24 bits (studio, recommandé)"_fr, 1);
        format.addItem ("WAV 16 bits (CD, plateformes)", 2);
        format.addItem ("WAV 32 bits flottant", 3);
        format.addItem ("AIFF 24 bits", 4);
        format.addItem ("FLAC 24 bits (compressé sans perte)"_fr, 5);
        format.setSelectedId (1);
        format.onChange = [this] { updateExtension(); };
        addAndMakeVisible (format);

        rate.addItem ("44 100 Hz", 1);
        rate.addItem ("48 000 Hz", 2);
        rate.addItem ("96 000 Hz", 3);
        rate.setSelectedId (1);
        addAndMakeVisible (rate);

        range.addItem ("Tout le projet", 1);
        range.addItem ("Zone de boucle", 2);
        range.setSelectedId (edit.getTransport().looping.get() ? 2 : 1);
        addAndMakeVisible (range);

        level.addItem ("Tel quel", 1);
        level.addItem ("Normaliser les crêtes à -1 dB"_fr, 2);
        level.addItem ("Streaming : -14 LUFS (YouTube, Spotify...)", 3);
        level.setSelectedId (1);
        addAndMakeVisible (level);

        fileButton.onClick = [this] { chooseFile(); };
        addAndMakeVisible (fileButton);

        exportButton.setColour (juce::TextButton::buttonColourId, Theme::gold);
        exportButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
        exportButton.onClick = [this] { startExport(); };
        addAndMakeVisible (exportButton);

        cancelButton.onClick = [this]
        {
            if (renderHandle != nullptr)
                renderHandle->cancel();
            else
                closeWindow();
        };
        addAndMakeVisible (cancelButton);

        status.setFont (Theme::font (13.0f));
        status.setColour (juce::Label::textColourId, Theme::textDim);
        addAndMakeVisible (status);
        addChildComponent (progressBar);

        revealButton.onClick = [this] { lastExportedFile.revealToUser(); };
        addChildComponent (revealButton);

        updateExtension();
        setSize (560, 420);
    }

    ~ExportPanel() override
    {
        stopTimer();
        renderHandle.reset();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20);
        title.setBounds (r.removeFromTop (30));
        r.removeFromTop (10);

        auto row = [&] (juce::Label& l, juce::Component& c)
        {
            auto line = r.removeFromTop (30);
            l.setBounds (line.removeFromLeft (110));
            c.setBounds (line);
            r.removeFromTop (10);
        };

        row (formatLabel, format);
        row (rateLabel, rate);
        row (rangeLabel, range);
        row (levelLabel, level);
        row (fileLabel, fileButton);

        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (34);
        exportButton.setBounds (bottom.removeFromRight (140));
        bottom.removeFromRight (10);
        cancelButton.setBounds (bottom.removeFromRight (110));
        revealButton.setBounds (bottom.removeFromLeft (170));

        r.removeFromBottom (10);
        progressBar.setBounds (r.removeFromBottom (22));
        status.setBounds (r.removeFromBottom (24));
    }

private:
    void updateExtension()
    {
        const auto ext = format.getSelectedId() == 4 ? ".aif" : (format.getSelectedId() == 5 ? ".flac" : ".wav");
        destination = destination.withFileExtension (ext);
        fileButton.setButtonText (destination.getFullPathName());
    }

    void chooseFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Enregistrer le mixage sous...", destination,
                                                       "*" + destination.getFileExtension());

        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                              [sp = juce::Component::SafePointer<ExportPanel> (this)] (const juce::FileChooser& fc)
                              {
                                  if (sp != nullptr && fc.getResult() != juce::File())
                                  {
                                      sp->destination = fc.getResult();
                                      sp->updateExtension();
                                  }
                              });
    }

    void startExport()
    {
        auto& afm = edit.engine.getAudioFileFormatManager();
        juce::AudioFormat* audioFormat = afm.getWavFormat();
        int bitDepth = 24;

        switch (format.getSelectedId())
        {
            case 2:  bitDepth = 16; break;
            case 3:  bitDepth = 32; break;
            case 4:  audioFormat = afm.getAiffFormat(); break;
            case 5:  audioFormat = afm.getFlacFormat(); break;
            default: break;
        }

        te::TimeRange time;

        if (range.getSelectedId() == 2 && edit.getTransport().getLoopRange().getLength() > 0_td)
            time = edit.getTransport().getLoopRange();
        else
            time = te::TimeRange (0_tp, EditHelpers::getProjectEnd (edit));

        if (time.getLength() <= 0_td)
        {
            status.setText ("Le projet est vide : il n'y a rien à exporter."_fr, juce::dontSendNotification);
            return;
        }

        destination.getParentDirectory().createDirectory();

        if (destination.existsAsFile())
            destination.deleteFile();

        te::Renderer::Parameters p (edit);
        p.destFile = destination;
        p.audioFormat = audioFormat;
        p.bitDepth = bitDepth;
        p.sampleRateForAudio = rate.getSelectedId() == 2 ? 48000.0 : (rate.getSelectedId() == 3 ? 96000.0 : 44100.0);
        p.blockSizeForAudio = 512;
        p.time = time;
        p.endAllowance = range.getSelectedId() == 1 ? te::TimeDuration::fromSeconds (4.0) : te::TimeDuration();
        p.usePlugins = true;
        p.useMasterPlugins = true;
        p.canRenderInMono = false;
        p.ditheringEnabled = bitDepth == 16;
        p.checkNodesForAudio = false;

        if (level.getSelectedId() == 2)
        {
            p.shouldNormalise = true;
            p.normaliseToLevelDb = -1.0f;
        }
        else if (level.getSelectedId() == 3)
        {
            p.shouldNormaliseByLUFS = true;
            p.normaliseToLevelDb = -14.0f;
            p.limitTruePeak = true;
            p.truePeakCeilingDb = -1.0f;
        }

        edit.getTransport().stop (false, false);

        exportButton.setEnabled (false);
        revealButton.setVisible (false);
        progressBar.setVisible (true);
        progress = 0.0;
        status.setText ("Export en cours...", juce::dontSendNotification);

        auto sp = juce::Component::SafePointer<ExportPanel> (this);

        renderHandle = te::EditRenderer::render (p, [sp] (tl::expected<juce::File, std::string> result)
        {
            juce::MessageManager::callAsync ([sp, result]
            {
                if (sp != nullptr)
                    sp->exportFinished (result);
            });
        });

        startTimerHz (15);
    }

    void exportFinished (const tl::expected<juce::File, std::string>& result)
    {
        stopTimer();
        renderHandle.reset();
        exportButton.setEnabled (true);
        progressBar.setVisible (false);

        // Le rendu a mis la lecture en pause : on relance le moteur (écoute des entrées, vumètres)
        edit.getTransport().ensureContextAllocated();

        if (result.has_value() && result->existsAsFile())
        {
            lastExportedFile = *result;
            status.setText ("Export terminé : "_fr + lastExportedFile.getFileName()
                              + "  (" + juce::File::descriptionOfSizeInBytes (lastExportedFile.getSize()) + ")",
                            juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, Theme::play);
            revealButton.setVisible (true);
        }
        else
        {
            auto err = result.has_value() ? juce::String ("le fichier n'a pas été créé"_fr) : juce::String (result.error());

            if (err == "Cancelled")
                err = "annulé"_fr;

            status.setText ("Export impossible : " + err, juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, Theme::record);
        }
    }

    void timerCallback() override
    {
        if (renderHandle != nullptr)
            progress = renderHandle->getProgress();
    }

    void closeWindow()
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0);

        if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
            w->closeButtonPressed();
    }

    te::Edit& edit;
    juce::File destination, lastExportedFile;
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<te::EditRenderer::Handle> renderHandle;
    double progress = 0.0;

    juce::Label title, formatLabel, rateLabel, rangeLabel, levelLabel, fileLabel, status;
    juce::ComboBox format, rate, range, level;
    juce::TextButton fileButton, exportButton { "Exporter" }, cancelButton { "Fermer" },
                     revealButton { "Afficher le fichier" };
    juce::ProgressBar progressBar { progress };
};
