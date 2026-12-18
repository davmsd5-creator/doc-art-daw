#pragma once

#include "Commands.h"
#include "VocalSession.h"
#include "EngineMonitor.h"

//==============================================================================
/** Une petite case cliquable : légende en haut (TEMPO), valeur en dessous (98.00). */
class ValueBox  : public juce::Button
{
public:
    ValueBox (const juce::String& captionText) : juce::Button (captionText), caption (captionText)
    {
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void setValue (const juce::String& v)
    {
        if (v != value)
        {
            value = v;
            repaint();
        }
    }

    /** En rouge quand ça va mal (décrochages audio, processeur saturé). */
    void setAlert (bool shouldAlert)
    {
        if (shouldAlert != alert)
        {
            alert = shouldAlert;
            repaint();
        }
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? Theme::surface4 : (over && isEnabled() ? Theme::surface3 : Theme::surface2));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        auto inner = getLocalBounds().reduced (10, 5);
        g.setColour (Theme::textFaint);
        g.setFont (Theme::captionFont());
        g.drawText (caption, inner.removeFromTop (13), juce::Justification::centredLeft, false);
        g.setColour (alert ? Theme::record.brighter (0.25f) : (isEnabled() ? Theme::text : Theme::textFaint));
        g.setFont (Theme::font (16.0f, true));
        g.drawText (value, inner, juce::Justification::centredLeft, true);
    }

private:
    juce::String caption, value;
    bool alert = false;
};

//==============================================================================
/** La barre du haut : nom de la session, transport, position, tempo, tonalité et boutons principaux. */
class TransportBar  : public juce::Component,
                      private juce::Timer
{
public:
    explicit TransportBar (juce::ApplicationCommandManager& cm) : commandManager (cm)
    {
        auto setup = [this] (juce::Button& b, juce::CommandID id, const juce::String& tip)
        {
            b.setTooltip (tip);
            b.onClick = [this, id] { commandManager.invokeDirectly (id, true); };
            addAndMakeVisible (b);
        };

        setup (toStartButton, CommandIDs::goToStart, "Revenir au début (,)"_fr);
        setup (playButton, CommandIDs::playStop, "Lecture / Stop (barre d'espace)");
        setup (stopButton, CommandIDs::stop, "Stop");
        setup (recordButton, CommandIDs::record, "Enregistrer (R) : les pistes armées enregistrent, après le décompte"_fr);
        setup (metronomeButton, CommandIDs::toggleMetronome, "Métronome (C)"_fr);
        setup (loopButton, CommandIDs::toggleLoop, "Boucle (L) : glisse sur la règle pour choisir la zone. En boucle, chaque passage enregistré donne une prise."_fr);
        setup (countInBox, CommandIDs::countInMenu, "Décompte avant l'enregistrement, volume du métronome"_fr);
        setup (tempoBox, CommandIDs::setTempo, "Changer le tempo du projet");
        setup (keyBox, CommandIDs::setKey, "Changer la tonalité du morceau"_fr);
        setup (importButton, CommandIDs::importBeat, "Importer le beat (Cmd+I)");
        setup (setupButton, CommandIDs::studioSetup, "Carte son et entrées"_fr);
        setup (inspectorButton, CommandIDs::toggleInspector, "Inspecteur de piste (Alt+I) : les réglages de la piste choisie, à gauche"_fr);
        setup (mixerButton, CommandIDs::toggleMixer, "Console (F3) : volumes, effets VST3 / AU, envois, sorties"_fr);
        setup (exportButton, CommandIDs::exportAudio, "Exporter le mix et les pistes en WAV (Cmd+E)");
        setup (saveButton, CommandIDs::saveSession, "Enregistrer la session (Cmd+S)");
        setup (homeButton, CommandIDs::goHome, "Accueil : nouvelle session, sessions récentes"_fr);
        setup (cpuBox, CommandIDs::studioSetup,
               "Charge du processeur et décrochages audio depuis l'ouverture. Clique pour la carte son : "
               "monte le tampon si ça décroche pendant le mixage."_fr);

        playButton.setOnColour (Theme::play);
        recordButton.setOnColour (Theme::record);
        recordButton.setIconColourWhenOff (Theme::record.withAlpha (0.85f));
        importButton.setLabel ("Importer le beat");
        signatureBox.setEnabled (false);
        signatureBox.setTooltip ("Mesure du morceau");
        addAndMakeVisible (signatureBox);

        setEdit (nullptr);
        startTimerHz (20);
    }

    /** Le bouton de la console est allumé quand la console est affichée. */
    void setMixerShown (bool shown)     { mixerButton.setToggleState (shown, juce::dontSendNotification); }

    /** Le bouton de l'inspecteur est allumé quand l'inspecteur est affiché. */
    void setInspectorShown (bool shown) { inspectorButton.setToggleState (shown, juce::dontSendNotification); }
    juce::Button& getInspectorButton()  { return inspectorButton; }

    /** Le moteur, pour l'indicateur de charge et de décrochages (étape 9). */
    void setEngine (te::Engine* e)      { engine = e; updateCpu (true); }

    void setEdit (te::Edit* e)
    {
        edit = e;

        for (auto* c : getChildren())
            if (c != &homeButton && c != &setupButton && c != &cpuBox)
                c->setEnabled (edit != nullptr);

        signatureBox.setEnabled (false);
        updateValues();
        repaint();
    }

    void setSessionName (const juce::String& name, bool modified)
    {
        sessionName = name;
        sessionModified = modified;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
        g.setColour (Theme::border);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        // Logo + nom de la session
        auto r = logoArea;
        const auto logoFont = Theme::font (17.0f, true).withExtraKerningFactor (0.05f);
        g.setFont (logoFont);
        g.setColour (Theme::gold);
        auto line = r.removeFromTop (r.getHeight() / 2 + 2);
        g.drawText ("DOC ART", line, juce::Justification::bottomLeft, false);
        g.setColour (Theme::text);
        g.drawText ("STUDIO", line.withTrimmedLeft (juce::GlyphArrangement::getStringWidthInt (logoFont, "DOC ART ")),
                    juce::Justification::bottomLeft, false);

        g.setFont (Theme::font (12.5f));
        g.setColour (Theme::textDim);
        g.drawText (edit != nullptr ? (sessionName + (sessionModified ? "  *" : "")) : juce::String ("Studio voix"),
                    r.withTrimmedTop (2), juce::Justification::topLeft, true);

        // Compteur de position
        auto c = counterArea.toFloat();
        g.setColour (recording ? Theme::record.withAlpha (0.12f) : Theme::bg);
        g.fillRoundedRectangle (c, 6.0f);
        g.setColour (recording ? Theme::record : Theme::border);
        g.drawRoundedRectangle (c.reduced (0.5f), 6.0f, recording ? 1.5f : 1.0f);

        auto inner = counterArea.reduced (12, 5);
        g.setColour (edit == nullptr ? Theme::textFaint : (recording ? Theme::record.brighter (0.3f) : Theme::goldBright));
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 21.0f, juce::Font::bold));
        g.drawText (barsText, inner.removeFromTop (inner.getHeight() * 6 / 10), juce::Justification::centredLeft, false);
        g.setColour (Theme::textDim);
        g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain));
        g.drawText (timeText, inner, juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 9);
        const bool compact = getWidth() < 1520;   // laisse la place à l'indicateur processeur (étape 9)
        const bool veryCompact = getWidth() < 1230;

        logoArea = veryCompact ? juce::Rectangle<int>() : r.removeFromLeft (170);
        r.removeFromLeft (veryCompact ? 0 : 8);

        homeButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (6);
        saveButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (6);
        setupButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (6);
        mixerButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (6);
        inspectorButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (6);
        exportButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (10);
        importButton.setLabel (compact ? juce::String() : juce::String ("Importer le beat"));
        importButton.setBounds (r.removeFromRight (compact ? 44 : 168));
        r.removeFromRight (10);

        toStartButton.setBounds (r.removeFromLeft (44));
        r.removeFromLeft (4);
        playButton.setBounds (r.removeFromLeft (52));
        r.removeFromLeft (4);
        stopButton.setBounds (r.removeFromLeft (44));
        r.removeFromLeft (4);
        recordButton.setBounds (r.removeFromLeft (48));
        r.removeFromLeft (4);
        loopButton.setBounds (r.removeFromLeft (44));
        r.removeFromLeft (12);

        counterArea = r.removeFromLeft (150);
        r.removeFromLeft (10);
        tempoBox.setBounds (r.removeFromLeft (80));
        r.removeFromLeft (6);
        signatureBox.setVisible (! compact);

        if (! compact)
        {
            signatureBox.setBounds (r.removeFromLeft (64));
            r.removeFromLeft (6);
        }

        keyBox.setBounds (r.removeFromLeft (112));
        r.removeFromLeft (10);
        metronomeButton.setBounds (r.removeFromLeft (42));
        r.removeFromLeft (6);
        countInBox.setBounds (r.removeFromLeft (juce::jmin (100, r.getWidth())));
        r.removeFromLeft (6);
        cpuBox.setVisible (! veryCompact);
        cpuBox.setBounds (r.removeFromLeft (juce::jmin (138, r.getWidth())));
    }

private:
    void updateValues()
    {
        if (edit == nullptr)
        {
            barsText = "--.--.---";
            timeText = "--:--.---";
            tempoBox.setValue ("--");
            keyBox.setValue ("--");
            signatureBox.setValue ("--");
            countInBox.setValue ("--");
            playButton.setToggleState (false, juce::dontSendNotification);
            recordButton.setToggleState (false, juce::dontSendNotification);
            metronomeButton.setToggleState (false, juce::dontSendNotification);
            loopButton.setToggleState (false, juce::dontSendNotification);
            recording = false;
            return;
        }

        auto& transport = edit->getTransport();
        auto pos = transport.getPosition();
        auto newBars = EditHelpers::formatBarsBeats (*edit, pos);
        auto newTime = EditHelpers::formatTime (pos.inSeconds());

        if (newBars != barsText || newTime != timeText)
        {
            barsText = newBars;
            timeText = newTime;
            repaint (counterArea);
        }

        tempoBox.setValue (juce::String (EditHelpers::getBpm (*edit), 2));
        signatureBox.setValue (EditHelpers::getTimeSigText (*edit));
        keyBox.setValue (VocalSession::getKeyName (*edit));
        playButton.setToggleState (transport.isPlaying() && ! transport.isRecording(), juce::dontSendNotification);
        playButton.setIcon (transport.isPlaying() ? Icons::stop() : Icons::play());
        recordButton.setToggleState (transport.isRecording(), juce::dontSendNotification);
        metronomeButton.setToggleState (edit->clickTrackEnabled.get(), juce::dontSendNotification);
        loopButton.setToggleState (transport.looping.get(), juce::dontSendNotification);
        countInBox.setValue (getCountInText (edit->getCountInMode()));

        if (transport.isRecording() != recording)
        {
            recording = transport.isRecording();
            repaint();
        }
    }

public:
    static juce::String getCountInText (te::Edit::CountIn mode)
    {
        switch (mode)
        {
            case te::Edit::CountIn::oneBar:   return "1 mesure";
            case te::Edit::CountIn::twoBar:   return "2 mesures";
            case te::Edit::CountIn::oneBeat:  return "1 temps";
            case te::Edit::CountIn::twoBeat:  return "2 temps";
            case te::Edit::CountIn::none:     break;
        }

        return "Aucun";
    }

private:

    void updateCpu (bool force = false)
    {
        if (engine == nullptr)
            return;

        const auto snap = EngineMonitor::snapshot (*engine);

        // Nouveau départ du compteur quand la carte son change (ou quand le compteur repart à zéro)
        if (snap.deviceName != cpuDeviceName || snap.xruns < xrunBaseline)
        {
            cpuDeviceName = snap.deviceName;
            xrunBaseline = snap.xruns;
        }

        const int dropped = juce::jmax (0, snap.xruns - xrunBaseline);
        cpuBox.setValue (EngineMonitor::transportText (snap, dropped));
        cpuBox.setAlert (dropped > 0 || snap.cpuPercent >= 85);
        juce::ignoreUnused (force);
    }

    void timerCallback() override
    {
        updateValues();

        if (++cpuTicks >= 10)       // l'indicateur se rafraîchit 2 fois par seconde, pas 20
        {
            cpuTicks = 0;
            updateCpu();
        }
    }

    juce::ApplicationCommandManager& commandManager;
    te::Engine* engine = nullptr;
    te::Edit* edit = nullptr;
    juce::String cpuDeviceName;
    int xrunBaseline = 0, cpuTicks = 0;
    juce::String sessionName, barsText, timeText;
    bool sessionModified = false, recording = false;

    IconButton toStartButton { "debut", Icons::toStart() }, playButton { "lecture", Icons::play() },
               stopButton { "stop", Icons::stop() }, recordButton { "enregistrer", Icons::record() },
               metronomeButton { "metronome", Icons::metronome() }, loopButton { "boucle", Icons::loop() },
               importButton { "importer", Icons::importAudio() }, setupButton { "carteSon", Icons::gear() },
               saveButton { "sauver", Icons::save() }, homeButton { "accueil", Icons::folder() },
               mixerButton { "console", Icons::mixer() }, inspectorButton { "inspecteur", Icons::inspector() }, exportButton { "exporter", Icons::exportAudio() };
    ValueBox tempoBox { "TEMPO" }, signatureBox { "MESURE" }, keyBox { "TONALITÉ"_fr }, countInBox { "DÉCOMPTE"_fr },
             cpuBox { "PROCESSEUR" };

    juce::Rectangle<int> logoArea, counterArea;
};
