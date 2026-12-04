#pragma once

#include "VocalSession.h"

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

/** Petite fenêtre qui demande un texte (nom, tempo...). */
inline void askForText (const juce::String& title, const juce::String& message, const juce::String& initialText,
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

inline void showInfo (const juce::String& title, const juce::String& message,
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

        help.setText ("Choisis ta carte son (interface audio). Pour chanter sans retard dans le casque, "
                      "prends un tampon bas (128 ou 256). Monte-le (512 ou 1024) si le son craque pendant le mixage.",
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

        copyFiles.setButtonText ("Copier les fichiers importés dans le dossier de la session (recommandé)"_fr);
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
/** La barre d'état en bas : messages + carte son utilisée + charge du processeur. */
class StatusBar  : public juce::Component,
                   private juce::Timer
{
public:
    explicit StatusBar (te::Engine& e) : engine (e)
    {
        startTimer (1000);
    }

    void showMessage (const juce::String& m)
    {
        message = m;
        messageTime = juce::Time::getMillisecondCounter();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
        g.setColour (Theme::border);
        g.fillRect (0, 0, getWidth(), 1);

        auto r = getLocalBounds().reduced (12, 0);
        g.setFont (Theme::font (12.5f));

        g.setColour (Theme::textDim);
        g.drawText (deviceText, r.removeFromRight (460), juce::Justification::centredRight, true);

        g.setColour (Theme::text);
        g.drawText (message, r, juce::Justification::centredLeft, true);
    }

private:
    void timerCallback() override
    {
        auto& dm = engine.getDeviceManager().deviceManager;
        juce::String t;

        if (auto* d = dm.getCurrentAudioDevice())
        {
            t << d->getName() << "  |  " << juce::String (d->getCurrentSampleRate() / 1000.0, 1) << " kHz"
              << "  |  " "tampon " << d->getCurrentBufferSizeSamples()
              << "  |  " "processeur " << juce::roundToInt (dm.getCpuUsage() * 100.0) << " %";
        }
        else
        {
            t = "Aucune carte son : clique sur la roue dentée"_fr;
        }

        if (t != deviceText)
        {
            deviceText = t;
            repaint();
        }

        if (message.isNotEmpty() && juce::Time::getMillisecondCounter() - messageTime > 9000)
        {
            message.clear();
            repaint();
        }
    }

    te::Engine& engine;
    juce::String message, deviceText;
    juce::uint32 messageTime = 0;
};
