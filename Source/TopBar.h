#pragma once

#include "Commands.h"
#include "EditHelpers.h"

//==============================================================================
/** Case de valeur réglable (tempo, mesure) : glisser vers le haut/bas ou double-cliquer pour taper. */
class ValueBox  : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    explicit ValueBox (const juce::String& captionText)  : caption (captionText)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        editor.setJustification (juce::Justification::centred);
        editor.setFont (Theme::font (16.0f, true));
        editor.setSelectAllWhenFocused (true);
        editor.onReturnKey = [this] { commitEditor(); };
        editor.onEscapeKey = [this] { editor.setVisible (false); };
        editor.onFocusLost = [this] { commitEditor(); };
        addChildComponent (editor);
    }

    std::function<juce::String()> getValueText;
    std::function<void (int steps, bool fine)> onDragSteps;
    std::function<void (const juce::String&)> onTextEntered;

    void refresh()
    {
        auto t = getValueText ? getValueText() : juce::String();

        if (t != lastText)
        {
            lastText = t;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff0b0b0d));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (isMouseOver() ? Theme::surface4 : Theme::border);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        auto area = getLocalBounds().reduced (6, 3);
        g.setColour (Theme::textFaint);
        g.setFont (Theme::captionFont());
        g.drawText (caption, area.removeFromTop (13), juce::Justification::centred, false);

        if (! editor.isVisible())
        {
            g.setColour (Theme::text);
            g.setFont (Theme::font (17.0f, true));
            g.drawText (lastText, area, juce::Justification::centred, false);
        }
    }

    void resized() override
    {
        editor.setBounds (getLocalBounds().reduced (4).withTrimmedTop (13));
    }

    void mouseEnter (const juce::MouseEvent&) override   { repaint(); }
    void mouseExit (const juce::MouseEvent&) override    { repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        lastDragY = e.y;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int pixelsPerStep = e.mods.isShiftDown() ? 12 : 5;
        const int steps = (lastDragY - e.y) / pixelsPerStep;

        if (steps != 0 && onDragSteps)
        {
            onDragSteps (steps, e.mods.isShiftDown());
            lastDragY -= steps * pixelsPerStep;
            refresh();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        editor.setText (lastText, false);
        editor.setVisible (true);
        editor.grabKeyboardFocus();
        repaint();
    }

private:
    void commitEditor()
    {
        if (! editor.isVisible())
            return;

        editor.setVisible (false);

        if (onTextEntered)
            onTextEntered (editor.getText());

        refresh();
        repaint();
    }

    juce::String caption, lastText;
    juce::TextEditor editor;
    int lastDragY = 0;
};

//==============================================================================
/** Le grand compteur : mesures . temps . doubles-croches et minutes:secondes. */
class PositionDisplay  : public juce::Component,
                         public juce::SettableTooltipClient,
                         private juce::Timer
{
public:
    PositionDisplay()
    {
        setTooltip ("Position de la tête de lecture (mesure . temps . double-croche . tic)"_fr);
        startTimerHz (25);
    }

    void setEdit (te::Edit* e)      { edit = e; refresh(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colour (0xff0b0b0d));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        auto area = getLocalBounds().reduced (8, 4);
        g.setColour (recording ? Theme::record : Theme::goldBright);
        g.setFont (Theme::font (juce::jlimit (15.0f, 21.0f, (float) getWidth() / 8.8f), true));
        g.drawFittedText (barsText, area.removeFromTop (26), juce::Justification::centred, 1, 0.8f);

        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.5f));
        g.drawText (timeText, area, juce::Justification::centred, false);
    }

private:
    void timerCallback() override   { refresh(); }

    void refresh()
    {
        if (edit == nullptr)
            return;

        auto& transport = edit->getTransport();
        auto pos = transport.getPosition();
        auto b = EditHelpers::formatBarsBeats (*edit, pos);
        auto t = EditHelpers::formatTime (pos.inSeconds());
        const bool rec = transport.isRecording();

        if (b != barsText || t != timeText || rec != recording)
        {
            barsText = b;
            timeText = t;
            recording = rec;
            repaint();
        }
    }

    te::Edit* edit = nullptr;
    juce::String barsText, timeText;
    bool recording = false;
};

//==============================================================================
/** La barre du haut : logo, annuler/rétablir, grille, transport, compteur, tempo, mesure, outils. */
class TopBar  : public juce::Component,
                private juce::Timer
{
public:
    explicit TopBar (juce::ApplicationCommandManager& cm)  : commands (cm)
    {
        auto setup = [this] (IconButton& b, int commandID, const juce::String& tip)
        {
            b.setTooltip (tip);
            b.onClick = [this, commandID] { commands.invokeDirectly (commandID, true); };
            addAndMakeVisible (b);
        };

        setup (undoButton, CommandIDs::undo, "Annuler (Cmd+Z)");
        setup (redoButton, CommandIDs::redo, "Rétablir (Cmd+Maj+Z)"_fr);
        setup (snapButton, CommandIDs::toggleSnap, "Grille magnétique : les clips se calent sur les temps (J)"_fr);

        setup (toStartButton, CommandIDs::goToStart, "Revenir au début (Début / ,)"_fr);
        setup (playButton, CommandIDs::playStop, "Lecture / Stop (Barre d'espace)");
        setup (stopButton, CommandIDs::stop, "Stop (0 du pavé numérique)"_fr);
        setup (recordButton, CommandIDs::record, "Enregistrer (R ou * du pavé numérique)"_fr);
        setup (loopButton, CommandIDs::toggleLoop, "Boucle (L ou / du pavé numérique)"_fr);
        setup (clickButton, CommandIDs::toggleMetronome, "Métronome (C)"_fr);

        setup (importButton, CommandIDs::importAudio, "Importer des fichiers audio (Cmd+I)");
        setup (exportButton, CommandIDs::exportMix, "Exporter le mixage en WAV (Cmd+E)");
        setup (mixerButton, CommandIDs::toggleMixer, "Console de mixage (F3)");
        setup (pluginsButton, CommandIDs::pluginManager, "Gestionnaire de plugins (VST3 / AU)");
        setup (settingsButton, CommandIDs::studioSetup, "Configuration du studio : carte son, entrées, sorties"_fr);

        playButton.setOnColour (Theme::play);
        recordButton.setOnColour (Theme::record);
        recordButton.setIconColourWhenOff (Theme::record.withAlpha (0.85f));
        stopButton.setIconColourWhenOff (Theme::text);

        tempoBox.setTooltip ("Tempo : glisse vers le haut ou le bas, ou double-clique pour taper (Maj = réglage fin)"_fr);
        signatureBox.setTooltip ("Signature rythmique : double-clique pour taper (ex. 4/4, 3/4, 6/8)");
        addAndMakeVisible (tempoBox);
        addAndMakeVisible (signatureBox);
        addAndMakeVisible (position);

        startTimerHz (12);
    }

    void setEdit (te::Edit* newEdit, const juce::String& projectName, bool modified)
    {
        edit = newEdit;
        position.setEdit (edit);
        setProjectName (projectName, modified);

        if (edit == nullptr)
            return;

        tempoBox.getValueText = [this] { return juce::String (EditHelpers::getBpm (*edit), 2); };
        tempoBox.onDragSteps = [this] (int steps, bool fine)
        {
            edit->getUndoManager().beginNewTransaction ("Tempo");
            EditHelpers::setBpm (*edit, EditHelpers::getBpm (*edit) + steps * (fine ? 0.01 : 1.0));
        };
        tempoBox.onTextEntered = [this] (const juce::String& text)
        {
            auto v = text.replaceCharacter (',', '.').getDoubleValue();

            if (v >= 20.0 && v <= 300.0)
            {
                edit->getUndoManager().beginNewTransaction ("Tempo");
                EditHelpers::setBpm (*edit, v);
            }
        };

        signatureBox.getValueText = [this] { return EditHelpers::getTimeSigText (*edit); };
        signatureBox.onDragSteps = [this] (int steps, bool)
        {
            if (auto ts = edit->tempoSequence.getTimeSig (0))
            {
                edit->getUndoManager().beginNewTransaction ("Mesure");
                ts->numerator = juce::jlimit (1, 16, ts->numerator.get() + steps);
            }
        };
        signatureBox.onTextEntered = [this] (const juce::String& text)
        {
            auto parts = juce::StringArray::fromTokens (text, "/", {});

            if (parts.size() == 2)
            {
                const int num = parts[0].trim().getIntValue();
                const int den = parts[1].trim().getIntValue();

                if (num >= 1 && num <= 16 && (den == 2 || den == 4 || den == 8 || den == 16))
                    if (auto ts = edit->tempoSequence.getTimeSig (0))
                    {
                        edit->getUndoManager().beginNewTransaction ("Mesure");
                        ts->setStringTimeSig (juce::String (num) + "/" + juce::String (den));
                    }
            }
        };

        tempoBox.refresh();
        signatureBox.refresh();
        timerCallback();
    }

    void setProjectName (const juce::String& name, bool modified)
    {
        projectName = name;
        projectModified = modified;
        repaint (logoArea);
    }

    void setMixerVisible (bool v)       { mixerButton.setToggleState (v, juce::dontSendNotification); }
    void setSnapEnabled (bool v)        { snapButton.setToggleState (v, juce::dontSendNotification); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface2);
        g.setColour (Theme::bg);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        // Logo
        auto r = logoArea.reduced (14, 10);
        g.setColour (Theme::gold);
        g.setFont (Theme::font (15.0f, true).withExtraKerningFactor (0.12f));
        g.drawText ("DOC ART", r.removeFromTop (18), juce::Justification::centredLeft, false);
        g.setColour (Theme::text);
        g.setFont (Theme::font (11.0f, true).withExtraKerningFactor (0.3f));
        g.drawText ("STUDIO", r.removeFromTop (14), juce::Justification::centredLeft, false);
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (11.5f));
        g.drawText (projectName + (projectModified ? "  *" : ""), r, juce::Justification::centredLeft, true);

        // séparateurs
        g.setColour (Theme::border);

        for (auto x : separators)
            g.fillRect (x, 12, 1, getHeight() - 24);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 10);
        separators.clear();

        // La barre s'adapte à la largeur de la fenêtre (petit écran = boutons plus compacts)
        const int w = getWidth();
        const bool wide = w >= 1340;
        const bool compact = w < 1180;
        const int logoW = compact ? 118 : 170;

        logoArea = getLocalBounds().removeFromLeft (logoW);
        r.removeFromLeft (logoW - 8);

        const int h = r.getHeight();
        const int sq = h;   // boutons carrés

        importButton.setLabel (wide ? "Importer" : "");
        exportButton.setLabel (wide ? "Exporter" : "");
        mixerButton.setLabel (wide ? "Mixage" : "");

        auto place = [&] (juce::Component& c, int width, int gapAfter = 4)
        {
            c.setBounds (r.removeFromLeft (width));
            r.removeFromLeft (gapAfter);
        };

        auto placeRight = [&] (juce::Component& c, int width, int gapBefore = 4)
        {
            c.setBounds (r.removeFromRight (width));
            r.removeFromRight (gapBefore);
        };

        undoButton.setVisible (! compact);
        redoButton.setVisible (! compact);

        if (! compact)
        {
            place (undoButton, sq);
            place (redoButton, sq, 10);
            separators.add (r.getX() - 6);
        }

        place (snapButton, sq, compact ? 10 : 14);
        separators.add (r.getX() - (compact ? 6 : 8));

        placeRight (settingsButton, sq);
        placeRight (pluginsButton, sq);
        placeRight (mixerButton, wide ? 96 : sq, 10);
        placeRight (exportButton, wide ? 104 : sq);
        placeRight (importButton, wide ? 104 : sq, compact ? 8 : 12);
        separators.add (r.getRight() + (compact ? 4 : 6));

        // Bloc central : transport + compteur + tempo + mesure
        const int buttonW = compact ? juce::jmin (sq, 38) : sq;
        const int buttonGap = compact ? 4 : 6;
        const int transportW = 6 * buttonW + 5 * buttonGap;
        const int tempoW = compact ? 80 : 88, sigW = compact ? 62 : 70;
        const int gaps = 14 + 10 + 8;
        const int counterW = juce::jlimit (124, 196, r.getWidth() - transportW - tempoW - sigW - gaps);
        const int blockW = transportW + counterW + tempoW + sigW + gaps;
        auto block = r.withSizeKeepingCentre (juce::jmin (blockW, r.getWidth()), h);

        for (auto* b : { &toStartButton, &playButton, &stopButton, &recordButton, &loopButton, &clickButton })
        {
            b->setBounds (block.removeFromLeft (buttonW));
            block.removeFromLeft (buttonGap);
        }

        block.removeFromLeft (14 - buttonGap);
        position.setBounds (block.removeFromLeft (counterW));
        block.removeFromLeft (10);
        tempoBox.setBounds (block.removeFromLeft (tempoW));
        block.removeFromLeft (8);
        signatureBox.setBounds (block.removeFromLeft (sigW));
    }

private:
    void timerCallback() override
    {
        if (edit == nullptr)
            return;

        auto& transport = edit->getTransport();
        playButton.setToggleState (transport.isPlaying(), juce::dontSendNotification);
        recordButton.setToggleState (transport.isRecording(), juce::dontSendNotification);
        loopButton.setToggleState (transport.looping.get(), juce::dontSendNotification);
        clickButton.setToggleState (edit->clickTrackEnabled.get(), juce::dontSendNotification);
        undoButton.setEnabled (edit->getUndoManager().canUndo());
        redoButton.setEnabled (edit->getUndoManager().canRedo());
        tempoBox.refresh();
        signatureBox.refresh();
    }

    juce::ApplicationCommandManager& commands;
    te::Edit* edit = nullptr;
    juce::String projectName;
    bool projectModified = false;
    juce::Rectangle<int> logoArea;
    juce::Array<int> separators;

    IconButton undoButton { "undo", Icons::undo() }, redoButton { "redo", Icons::redo() },
               snapButton { "snap", Icons::magnet() },
               toStartButton { "toStart", Icons::toStart() }, playButton { "play", Icons::play() },
               stopButton { "stop", Icons::stop() }, recordButton { "record", Icons::record() },
               loopButton { "loop", Icons::loop() }, clickButton { "click", Icons::metronome() },
               importButton { "import", Icons::importAudio() }, exportButton { "export", Icons::exportAudio() },
               mixerButton { "mixer", Icons::mixer() }, pluginsButton { "plugins", Icons::plug() },
               settingsButton { "settings", Icons::gear() };

    PositionDisplay position;
    ValueBox tempoBox { "TEMPO" }, signatureBox { "MESURE" };
};

//==============================================================================
/** La barre d'état en bas : messages, carte son, latence, charge du processeur. */
class StatusBar  : public juce::Component,
                   private juce::Timer
{
public:
    explicit StatusBar (te::Engine& e)  : engine (e)
    {
        startTimerHz (2);
    }

    void showMessage (const juce::String& m)
    {
        message = m;
        messageTime = juce::Time::getMillisecondCounter();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface2);
        g.setColour (Theme::bg);
        g.fillRect (0, 0, getWidth(), 1);

        auto r = getLocalBounds().reduced (12, 0);
        g.setFont (Theme::font (12.0f));

        // Charge processeur
        const float cpu = engine.getDeviceManager().getCpuUsage();
        auto cpuArea = r.removeFromRight (120);
        g.setColour (Theme::textFaint);
        g.drawText ("CPU", cpuArea.removeFromLeft (30), juce::Justification::centredLeft, false);
        auto bar = cpuArea.removeFromLeft (50).withSizeKeepingCentre (50, 6).toFloat();
        g.setColour (Theme::surface4);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (cpu > 0.8f ? Theme::record : (cpu > 0.5f ? Theme::solo : Theme::play));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.02f, 1.0f, cpu)), 3.0f);
        g.setColour (Theme::textDim);
        g.drawText (juce::String (juce::roundToInt (cpu * 100.0f)) + " %", cpuArea.withTrimmedLeft (6), juce::Justification::centredLeft, false);

        // Carte son
        juce::String deviceText = "Aucune carte son";

        if (auto* dev = engine.getDeviceManager().deviceManager.getCurrentAudioDevice())
        {
            const double sr = dev->getCurrentSampleRate();
            const int bs = dev->getCurrentBufferSizeSamples();
            const double latencyMs = sr > 0 ? (dev->getOutputLatencyInSamples() + bs) * 1000.0 / sr : 0.0;
            deviceText = dev->getName() + "   " + juce::String (sr / 1000.0, 1) + " kHz   "
                           + juce::String (bs) + " échantillons   latence "_fr + juce::String (latencyMs, 1) + " ms";
        }

        r.removeFromRight (18);
        g.setColour (Theme::textDim);
        g.drawText (deviceText, r.removeFromRight (juce::jmin (560, r.getWidth() / 2)), juce::Justification::centredRight, true);

        // Message
        const bool recent = juce::Time::getMillisecondCounter() - messageTime < 8000;
        g.setColour (recent ? Theme::text : Theme::textFaint);
        g.drawText (recent && message.isNotEmpty() ? message : juce::String ("Prêt"_fr), r, juce::Justification::centredLeft, true);
    }

private:
    void timerCallback() override   { repaint(); }

    te::Engine& engine;
    juce::String message;
    juce::uint32 messageTime = 0;
};
