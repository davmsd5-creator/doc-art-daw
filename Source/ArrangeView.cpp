#include "ArrangeView.h"
#include "Dialogs.h"
#include "Commands.h"

//==============================================================================
// Outils de dessin de la grille (mesures et temps)
//==============================================================================
namespace
{
    struct GridLine
    {
        float x;
        bool isBar;
        int barNumber;   // 1, 2, 3...
    };

    std::vector<GridLine> getGridLines (const EditViewState& vs, int width)
    {
        std::vector<GridLine> lines;
        auto& ts = vs.edit.tempoSequence;
        const double grid = vs.getGridBeats();
        const double barBeats = (double) EditHelpers::getTimeSigNumerator (vs.edit);
        const double startBeat = juce::jmax (0.0, ts.toBeats (te::TimePosition::fromSeconds (vs.xToTime (0.0f))).inBeats());
        const double endBeat = ts.toBeats (te::TimePosition::fromSeconds (vs.xToTime ((float) width))).inBeats();

        for (double b = std::floor (startBeat / grid) * grid; b <= endBeat + grid && lines.size() < 4000; b += grid)
        {
            const float x = vs.timeToX (ts.toTime (te::BeatPosition::fromBeats (b)));
            const double barIndex = b / barBeats;
            const bool isBar = std::abs (barIndex - std::round (barIndex)) < 1.0e-6;
            lines.push_back ({ x, isBar, (int) std::round (barIndex) + 1 });
        }

        return lines;
    }

    //==============================================================================
    /** La touche pour annuler, selon le système. */
    juce::String undoKeys()
    {
       #if JUCE_MAC
        return "Cmd+Z";
       #else
        return "Ctrl+Z";
       #endif
    }

    /** Un petit œil (bouton « masquer le couloir »). */
    void drawEye (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
    {
        const auto c = r.getCentre();
        const float w = r.getWidth() * 0.8f, h = r.getHeight() * 0.62f;
        juce::Path p;
        p.startNewSubPath (c.x - w * 0.5f, c.y);
        p.quadraticTo (c.x, c.y - h, c.x + w * 0.5f, c.y);
        p.quadraticTo (c.x, c.y + h, c.x - w * 0.5f, c.y);
        p.closeSubPath();
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (1.2f));
        g.fillEllipse (c.x - 2.2f, c.y - 2.2f, 4.4f, 4.4f);
    }

    /** Le menu d'un couloir de prises (clic droit sur son nom, ou sur une prise dans le couloir).
        `passage` : le morceau visé (le passage choisi en glissant, ou le morceau sous la souris).
        `take` : la prise cliquée (-1 : tout le couloir, quand on clique sur le nom du couloir). */
    void showLaneMenu (EditViewState& viewState, te::AudioTrack& track, int lane, std::optional<te::TimeRange> passage,
                       int take, juce::Component& target)
    {
        juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
        juce::Component::SafePointer<juce::Component> alive (&target);
        auto* vs = &viewState;

        // Chaque action passe par ici : le composant existe encore, la piste aussi
        auto act = [alive, vs, t] (const juce::String& undoName, std::function<juce::String()> f)
        {
            return [alive, vs, t, undoName, f]
            {
                if (alive == nullptr || te::findAudioTrackForID (t->edit, t->itemID) == nullptr)
                    return;

                if (undoName.isNotEmpty())
                    t->edit.getUndoManager().beginNewTransaction (undoName);

                const auto message = f();

                if (message.isNotEmpty() && vs->showMessage)
                    vs->showMessage (message);

                vs->notify();
            };
        };

        // Une seule prise dans le couloir : on parle de « la prise », sinon du « couloir »
        const auto takesOnLane = Lanes::getTakesOnLane (track, lane);
        const bool singleTake = takesOnLane.size() <= 1;

        if (singleTake && take < 0 && ! takesOnLane.isEmpty())
            take = takesOnLane.getFirst();

        const auto laneName = Lanes::getLaneName (track, lane);
        const auto takeName = take > 0 ? "Prise " + juce::String (take) : laneName;
        const bool soloed = Lanes::getSoloLane (track) == lane;
        const int numLanes = Lanes::getNumLanes (track);
        const auto passageText = [t] (te::TimeRange r)
        {
            return EditHelpers::formatBarsBeats (t->edit, r.getStart()) + " à "_fr + EditHelpers::formatBarsBeats (t->edit, r.getEnd());
        };

        juce::PopupMenu m;
        m.addSectionHeader (track.getName() + " - " + (take >= 0 ? takeName : laneName));

        const auto listenText = singleTake ? "Écouter cette prise seule (S)"_fr : "Écouter ce couloir seul (S)"_fr;
        m.addItem (soloed ? "Revenir au montage (arrêter d'écouter seul)"_fr : listenText,
                   act ({}, [t, lane, soloed, laneName]
                   {
                       Lanes::setSoloLane (*t, soloed ? -1 : lane);
                       return soloed ? "Tu écoutes de nouveau ton montage."_fr
                                     : "Tu écoutes « "_fr + laneName + " » seule. Ton montage n'a pas changé : reclique sur S pour y revenir."_fr;
                   }));

        if (passage)
            m.addItem ("Garder ce passage ("_fr + passageText (*passage) + ")",
                       act ("Garder un passage", [t, lane, p = *passage, takeName, passageText]
                       {
                           return Lanes::activateRange (*t, lane, p) ? takeName + " gardée de "_fr + passageText (p)
                                                                       : juce::String ("Pas de son dans ce couloir à cet endroit."_fr);
                       }));

        if (take >= 0)
            m.addItem ("Garder toute la "_fr + takeName,
                       act ("Garder la prise", [t, lane, take, takeName]
                       {
                           Lanes::activateWholeTake (*t, lane, take);
                           return takeName + " gardée en entier."_fr;
                       }));
        else
            m.addItem ("Garder tout le couloir (" + laneName + ")",
                       act ("Garder le couloir", [t, lane, laneName]
                       {
                           Lanes::activateWholeLane (*t, lane);
                           return laneName + " gardé en entier."_fr;
                       }));

        m.addSeparator();

        auto sendItem = [&] (const juce::String& text, bool move, std::optional<te::TimeRange> p)
        {
            m.addItem (text, act (move ? "Déplacer vers une nouvelle piste"_fr : "Copier vers une nouvelle piste", [t, lane, p, move, take, vs]
            {
                auto nt = Lanes::sendToNewTrack (*t, lane, p, move, take);

                if (nt == nullptr)
                    return juce::String ("Rien à copier à cet endroit."_fr);

                vs->setSelectedTrack (nt);
                return "« "_fr + nt->getName() + (move ? " » est sur une nouvelle piste (elle a quitté les couloirs)."_fr
                                                       : " » est copiée sur une nouvelle piste (l'original reste dans son couloir)."_fr);
            }));
        };

        const auto whole = take >= 0 ? "toute la "_fr + takeName : "tout le couloir"_fr;

        if (passage)
        {
            sendItem ("Copier ce passage vers une nouvelle piste", false, passage);
            sendItem ("Déplacer ce passage vers une nouvelle piste"_fr, true, passage);
        }

        sendItem ("Copier " + whole + " vers une nouvelle piste", false, {});
        sendItem ("Déplacer "_fr + whole + " vers une nouvelle piste", true, {});

        m.addSeparator();
        m.addItem ("Monter le couloir", lane > 0, false, act ("Monter le couloir", [t, lane] { Lanes::moveLane (*t, lane, -1); return juce::String(); }));
        m.addItem ("Descendre le couloir", lane < numLanes - 1, false, act ("Descendre le couloir", [t, lane] { Lanes::moveLane (*t, lane, 1); return juce::String(); }));
        m.addItem ("Masquer ce couloir",
                   act ("Masquer le couloir", [t, lane, laneName]
                   {
                       Lanes::setLaneHidden (*t, lane, true);
                       return "« "_fr + laneName + " » masqué (rien n'est effacé). Pour le revoir : clic droit sur la piste, « Afficher les prises masquées »."_fr;
                   }));

        m.addSeparator();

        if (take >= 0)
            m.addItem ("Supprimer la "_fr + takeName,
                       act ("Supprimer la prise", [t, lane, take, takeName]
                       {
                           Lanes::deleteTake (*t, lane, take);
                           return takeName + " supprimée. Pour la récupérer : "_fr + undoKeys() + ".";
                       }));

        if (! singleTake)
            m.addItem ("Supprimer tout le couloir (" + laneName + ")",
                       act ("Supprimer le couloir", [t, lane, laneName]
                       {
                           Lanes::deleteLane (*t, lane);
                           return laneName + " supprimé. Pour le récupérer : "_fr + undoKeys() + ".";
                       }));

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target).withMousePosition());
    }
}

//==============================================================================
// Règle du temps
//==============================================================================
TimeRuler::TimeRuler (EditViewState& vs) : viewState (vs)
{
    viewState.addListener (this);
    startTimerHz (30);
}

TimeRuler::~TimeRuler()
{
    viewState.removeListener (this);
}

void TimeRuler::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface2);
    g.setColour (Theme::border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    auto lines = getGridLines (viewState, getWidth());

    // Espace entre deux numéros de mesure : on en saute si c'est trop serré
    float barWidth = 1000.0f;

    for (size_t i = 1; i < lines.size(); ++i)
        if (lines[i].isBar)
            for (size_t j = i + 1; j < lines.size(); ++j)
                if (lines[j].isBar) { barWidth = lines[j].x - lines[i].x; break; }

    int labelEvery = 1;

    while (barWidth * (float) labelEvery < 38.0f && labelEvery < 256)
        labelEvery *= 2;

    g.setFont (Theme::font (11.5f, true));

    for (auto& l : lines)
    {
        if (l.isBar)
        {
            const bool labelled = ((l.barNumber - 1) % labelEvery) == 0;
            g.setColour (labelled ? Theme::textDim : Theme::textFaint.withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float> (l.x, labelled ? 6.0f : 16.0f, 1.0f, (float) getHeight()));

            if (labelled)
            {
                g.setColour (Theme::text.withAlpha (0.85f));
                g.drawText (juce::String (l.barNumber), juce::Rectangle<float> (l.x + 4.0f, 3.0f, 40.0f, 14.0f),
                            juce::Justification::centredLeft, false);
            }
        }
        else
        {
            g.setColour (Theme::textFaint.withAlpha (0.35f));
            g.fillRect (juce::Rectangle<float> (l.x, (float) getHeight() - 7.0f, 1.0f, 6.0f));
        }
    }

    // Zone de boucle
    {
        auto& transport = viewState.edit.getTransport();
        auto loop = transport.getLoopRange();

        if (loop.getLength() > te::TimeDuration::fromSeconds (0.01))
        {
            const float x1 = viewState.timeToX (loop.getStart());
            const float x2 = viewState.timeToX (loop.getEnd());
            const bool on = transport.looping.get();
            g.setColour ((on ? Theme::gold : Theme::textFaint).withAlpha (on ? 0.22f : 0.12f));
            g.fillRect (juce::Rectangle<float> (x1, 0.0f, x2 - x1, (float) getHeight() - 1.0f));
            g.setColour (on ? Theme::gold : Theme::textFaint.withAlpha (0.6f));
            g.fillRect (juce::Rectangle<float> (x1, 0.0f, x2 - x1, 4.0f));
        }
    }

    // Tête de lecture
    const float x = viewState.timeToX (viewState.edit.getTransport().getPosition());

    if (x >= -8.0f && x <= (float) getWidth() + 8.0f)
    {
        juce::Path tri;
        tri.addTriangle (x - 6.0f, (float) getHeight() - 11.0f, x + 6.0f, (float) getHeight() - 11.0f, x, (float) getHeight() - 1.0f);
        g.setColour (Theme::gold);
        g.fillPath (tri);
    }
}

void TimeRuler::movePlayhead (float x)
{
    auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (x)));
    viewState.edit.getTransport().setPosition (t);
}

void TimeRuler::mouseDown (const juce::MouseEvent& e)
{
    draggingLoop = false;
    movePlayhead ((float) e.x);
}

void TimeRuler::mouseDrag (const juce::MouseEvent& e)
{
    // Glisser sur la règle : on dessine la zone de boucle (calée sur la grille)
    if (! draggingLoop && std::abs (e.getDistanceFromDragStartX()) < 6)
        return;

    draggingLoop = true;
    auto t1 = viewState.snapToGrid (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.getMouseDownX()))));
    auto t2 = viewState.snapToGrid (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x))));

    if (t2 < t1)
        std::swap (t1, t2);

    // Calée sur la grille, une petite zone peut devenir vide : on garde au moins un pas de grille
    if (t2 - t1 < te::TimeDuration::fromSeconds (0.05))
    {
        auto& ts = viewState.edit.tempoSequence;
        t2 = ts.toTime (te::BeatPosition::fromBeats (ts.toBeats (t1).inBeats() + viewState.getGridBeats()));
    }

    viewState.edit.getTransport().setLoopRange ({ t1, t2 });
    repaint();
}

void TimeRuler::mouseUp (const juce::MouseEvent&)
{
    if (! draggingLoop)
        return;

    draggingLoop = false;
    auto& transport = viewState.edit.getTransport();

    if (transport.getLoopRange().getLength() < te::TimeDuration::fromSeconds (0.05))
        return;

    transport.looping = true;

    if (viewState.showMessage)
    {
        auto r = transport.getLoopRange();
        viewState.showMessage ("Boucle de "_fr + EditHelpers::formatBarsBeats (viewState.edit, r.getStart()) + " à "_fr
                                 + EditHelpers::formatBarsBeats (viewState.edit, r.getEnd())
                                 + " : chaque passage enregistré donne une prise. Touche L pour allumer / éteindre la boucle."_fr);
    }
}

void TimeRuler::timerCallback()
{
    auto& transport = viewState.edit.getTransport();

    if (transport.getLoopRange() != lastLoopRange || transport.looping.get() != lastLooping)
    {
        lastLoopRange = transport.getLoopRange();
        lastLooping = transport.looping.get();
        repaint();

        if (auto* p = getParentComponent())
            p->repaint();
    }

    const float x = viewState.timeToX (viewState.edit.getTransport().getPosition());

    if (std::abs (x - lastPlayheadX) > 0.5f)
    {
        repaint (juce::Rectangle<int> ((int) lastPlayheadX - 8, 0, 16, getHeight()));
        repaint (juce::Rectangle<int> ((int) x - 8, 0, 16, getHeight()));
        lastPlayheadX = x;
    }
}

//==============================================================================
// En-tête de piste
//==============================================================================
TrackHeader::TrackHeader (EditViewState& vs, te::AudioTrack& t)
    : viewState (vs), trackPtr (&t), track (t)
{
    armButton.setTooltip ("Armer la piste pour enregistrer : elle enregistre quand tu appuies sur Enregistrer (R)");
    monitorButton.setTooltip ("Écoute : t'entendre au casque à travers le logiciel. "
                              "Laisse-la éteinte si ta carte son a un bouton « direct monitor »."_fr);
    muteButton.setTooltip ("Muet (couper le son de la piste)");
    soloButton.setTooltip ("Solo (n'écouter que cette piste)"_fr);
    inputButton.setTooltip ("Entrée de la carte son où est branché ton micro"_fr);
    monitorButton.setFlat (true);

    armButton.onClick = [this]
    {
        const bool arm = ! EditHelpers::isArmed (track);

        if (arm && EditHelpers::getWaveInputs (track.edit).isEmpty())
        {
            if (viewState.showMessage)
                viewState.showMessage ("Aucune entrée trouvée : branche ta carte son, puis choisis-la avec la roue dentée."_fr);

            return;
        }

        EditHelpers::setArmed (track, arm);
        viewState.setSelectedTrack (&track);

        if (arm && viewState.showMessage)
            viewState.showMessage ("« "_fr + track.getName() + " » est armée sur "_fr + EditHelpers::getInputName (EditHelpers::getTrackInput (track))
                                     + " : appuie sur Enregistrer (R) pour chanter."_fr);

        updateFromModel();
    };

    monitorButton.onClick = [this]
    {
        const bool on = ! EditHelpers::isMonitoring (track);

        if (on && EditHelpers::getWaveInputs (track.edit).isEmpty())
        {
            if (viewState.showMessage)
                viewState.showMessage ("Aucune entrée trouvée : branche ta carte son, puis choisis-la avec la roue dentée."_fr);

            return;
        }

        EditHelpers::setMonitoring (track, on);

        if (on && viewState.showMessage)
            viewState.showMessage ("Écoute allumée : tu t'entends à travers le logiciel. Mets un casque pour éviter le larsen."_fr);

        updateFromModel();
    };

    muteButton.onClick = [this] { track.setMute (! track.isMuted (false)); updateFromModel(); };
    soloButton.onClick = [this] { track.setSolo (! track.isSolo (false)); updateFromModel(); };
    inputButton.onClick = [this] { showInputMenu(); };

    lanesButton.setTooltip ("Afficher les prises en couloirs sous la piste : clique sur un morceau pour le garder, "
                            "glisse sur un passage pour garder seulement ce passage, S pour écouter une prise seule."_fr);
    lanesButton.onClick = [this] { viewState.setLanesOpen (track, ! viewState.isLanesOpen (track)); updateFromModel(); };
    addChildComponent (lanesButton);

    addAndMakeVisible (muteButton);
    addAndMakeVisible (soloButton);

    if (canRecord())
    {
        addAndMakeVisible (armButton);
        addAndMakeVisible (monitorButton);
        addAndMakeVisible (inputButton);
    }

    setTooltip (VocalSession::getRoleHint (VocalSession::getRole (track)));
    updateFromModel();
    startTimerHz (8);
}

TrackHeader::~TrackHeader()
{
    stopTimer();
}

bool TrackHeader::canRecord() const
{
    const auto role = VocalSession::getRole (track);
    return VocalSession::isVocal (role) || role == VocalSession::Role::other;
}

void TrackHeader::updateFromModel()
{
    muteButton.setToggleState (track.isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (track.isSolo (false), juce::dontSendNotification);

    if (canRecord())
    {
        armButton.setToggleState (EditHelpers::isArmed (track), juce::dontSendNotification);
        monitorButton.setToggleState (EditHelpers::isMonitoring (track), juce::dontSendNotification);
    }

    // Bouton des couloirs de prises
    const int numLanes = Lanes::getNumLanes (track);
    const int shownLanes = viewState.getNumLanesShown (track);
    const bool open = viewState.isLanesOpen (track);
    const auto lanesText = juce::String::fromUTF8 (open ? "\xe2\x96\xbe " : "\xe2\x96\xb8 ") + juce::String (numLanes) + " couloirs"
                             + (Lanes::getSoloLane (track) >= 0 ? " (S)" : "");

    if (numLanes != lastNumLanes || shownLanes != lastShownLanes || lanesButton.getButtonText() != lanesText)
    {
        const bool layoutChanged = (numLanes != lastNumLanes || shownLanes != lastShownLanes) && open;
        lastNumLanes = numLanes;
        lastShownLanes = shownLanes;
        lanesButton.setButtonText (lanesText);
        lanesButton.setVisible (numLanes >= 2);

        if (numLanes < 2 && open)
            viewState.setLanesOpen (track, false);
        else if (layoutChanged)
            viewState.notify();

        resized();
        repaint();
    }

    // Noms des prises, prise écoutée seule, prises gardées : on redessine les couloirs si ça change
    if (const auto laneState = getLaneStateText(); laneState != lastLaneState)
    {
        lastLaneState = laneState;
        repaint();
    }

    const auto name = track.getName();
    const auto output = VocalSession::getOutputName (track);
    auto in = EditHelpers::getTrackInput (track);
    const auto input = in != nullptr ? EditHelpers::getInputName (in) : juce::String ("Choisir l'entrée"_fr);

    if (input != inputButton.text)
    {
        inputButton.text = input;
        inputButton.repaint();
    }

    if (name != lastName || output != lastOutput)
    {
        lastName = name;
        lastOutput = output;
        repaint();
    }
}

void TrackHeader::timerCallback()
{
    updateFromModel();
}

void TrackHeader::updateMeter()
{
    if (! canRecord() || viewState.inputMonitor == nullptr)
        return;

    const bool active = EditHelpers::isArmed (track) || EditHelpers::isMonitoring (track);
    float peak = 0.0f;

    if (active)
        for (auto ch : EditHelpers::getInputDeviceChannels (track))
            peak = juce::jmax (peak, viewState.inputMonitor->getLastPeak (ch));

    if (peak >= 0.98f)
        clipTime = juce::Time::getMillisecondCounter();

    const float newLevel = juce::jmax (peak, meterLevel * 0.78f);

    if (std::abs (newLevel - meterLevel) > 0.001f || (active && peak > 0.0f) || clipTime != 0)
    {
        meterLevel = newLevel < 0.0005f ? 0.0f : newLevel;
        repaint (meterArea.expanded (2));
    }
}

void TrackHeader::InputButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? Theme::surface4 : (over ? Theme::surface3 : Theme::bg));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (Theme::border);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);

    auto inner = getLocalBounds().reduced (6, 0);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (11.0f));
    g.drawText (juce::String::fromUTF8 ("\xe2\x96\xbe"), inner.removeFromRight (10), juce::Justification::centred, false);
    g.setColour (Theme::text.withAlpha (0.85f));
    g.drawText (text, inner, juce::Justification::centredLeft, true);
}

void TrackHeader::showInputMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Entrée de la carte son pour "_fr + track.getName());

    auto current = EditHelpers::getTrackInput (track);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);

    for (auto in : EditHelpers::getWaveInputs (track.edit))
    {
        const auto name = EditHelpers::getInputName (in);

        m.addItem (name, true, in == current, [t, name]
        {
            for (auto i : EditHelpers::getWaveInputs (t->edit))
                if (EditHelpers::getInputName (i) == name)
                    EditHelpers::setTrackInput (*t, i);
        });
    }

    if (EditHelpers::getWaveInputs (track.edit).isEmpty())
        m.addItem ("Aucune entrée trouvée"_fr, false, false, [] {});

    m.addItem ("Aucune entrée"_fr, true, current == nullptr, [t] { EditHelpers::setTrackInput (*t, nullptr); });
    m.addSeparator();
    m.addItem ("Configurer la carte son...", [] { if (AppCommands::manager != nullptr) AppCommands::manager->invokeDirectly (CommandIDs::studioSetup, true); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inputButton));
}

int TrackHeader::getMainHeight() const
{
    return viewState.getMainHeightFor (track);
}

void TrackHeader::paint (juce::Graphics& g)
{
    // Couloirs de prises (sous la piste) : nom de la prise, S pour l'écouter seule, l'œil pour la masquer
    const int mainH = getMainHeight();
    const int lanes = viewState.getNumLanesShown (track);

    if (lanes > 0)
    {
        g.setColour (Theme::surface1);
        g.fillRect (0, mainH, getWidth(), getHeight() - mainH);

        const auto shown = Lanes::getShownLanes (track);
        const int solo = Lanes::getSoloLane (track);
        const auto colour = EditHelpers::getTrackColour (track);

        for (int k = 0; k < lanes && k < shown.size(); ++k)
        {
            const int lane = shown[k];
            const bool soloed = solo == lane;
            const bool used = Lanes::isLaneUsed (track, lane);
            auto r = getLaneRowBounds (k);

            if (soloed)
            {
                g.setColour (Theme::solo.withAlpha (0.14f));
                g.fillRect (r);
            }

            g.setColour (Theme::border.withAlpha (0.6f));
            g.fillRect (r.removeFromBottom (1));
            g.setColour (colour.withAlpha (used ? 0.9f : 0.3f));
            g.fillRect (r.removeFromLeft (5).reduced (0, 4));

            // S : écouter cette prise seule
            auto soloArea = getLaneSoloBounds (k).toFloat();
            g.setColour (soloed ? Theme::solo : Theme::surface3);
            g.fillRoundedRectangle (soloArea, 4.0f);
            g.setColour (soloed ? juce::Colours::black : Theme::textDim);
            g.setFont (Theme::font (11.5f, true));
            g.drawText ("S", soloArea.toNearestInt(), juce::Justification::centred, false);

            // L'œil : masquer le couloir
            drawEye (g, getLaneHideBounds (k).toFloat(), Theme::textFaint);

            g.setColour (used ? Theme::text : Theme::textDim);
            g.setFont (Theme::font (12.0f, used));
            auto nameArea = r.withTrimmedLeft (11).withRight (getLaneHideBounds (k).getX() - 6);
            g.drawText (Lanes::getLaneName (track, lane) + (soloed ? juce::String (" - seule") : juce::String()),
                        nameArea, juce::Justification::centredLeft, true);
        }

        g.reduceClipRegion (0, 0, getWidth(), mainH);
    }

    const auto role = VocalSession::getRole (track);
    const bool selected = viewState.selectedTrackID == track.itemID;
    const bool compact = VocalSession::isReturnOrBus (role);
    const bool armed = canRecord() && armButton.getToggleState();
    const auto colour = EditHelpers::getTrackColour (track);

    g.setColour (selected ? Theme::surface3 : (compact ? Theme::surface1 : Theme::surface2));
    g.fillRect (0, 0, getWidth(), mainH);

    if (armed)
    {
        g.setColour (Theme::record.withAlpha (0.08f));
        g.fillRect (0, 0, getWidth(), mainH);
    }

    g.setColour (Theme::border);
    g.fillRect (0, mainH - 1, getWidth(), 1);

    // Bande de couleur (rouge si la piste est armée)
    g.setColour (armed ? Theme::record : colour);
    g.fillRect (0, 0, compact ? 3 : 5, mainH - 1);

    auto drawBadge = [&] (juce::Rectangle<int> area) -> int
    {
        const auto label = VocalSession::getRoleLabel (role);
        g.setFont (Theme::captionFont());
        const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label) + 12;
        auto badge = area.removeFromLeft (w).withSizeKeepingCentre (w, 16).toFloat();
        g.setColour (colour.withAlpha (0.18f));
        g.fillRoundedRectangle (badge, 4.0f);
        g.setColour (colour.brighter (0.25f));
        g.drawText (label, badge.toNearestInt(), juce::Justification::centred, false);
        return w;
    };

    if (compact)
    {
        auto r = getLocalBounds().withTrimmedLeft (12).withTrimmedRight (64);
        g.setColour (Theme::text.withAlpha (0.9f));
        g.setFont (Theme::font (13.0f, true));
        const int nameW = juce::jmin (r.getWidth() - 80, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), track.getName()) + 10);
        g.drawText (track.getName(), r.removeFromLeft (nameW), juce::Justification::centredLeft, true);
        drawBadge (r);
        return;
    }

    const int buttonsWidth = canRecord() ? 106 : 54;
    auto row1 = juce::Rectangle<int> (14, 7, getWidth() - 14 - buttonsWidth - 14, 22);
    g.setColour (Theme::text);
    g.setFont (Theme::font (15.0f, true));
    g.drawText (track.getName(), row1, juce::Justification::centredLeft, true);

    auto row2 = juce::Rectangle<int> (14, 33, getWidth() - 28, 18);
    row2.removeFromLeft (drawBadge (row2) + 8);

    if (VocalSession::isVocal (role) || role == VocalSession::Role::other)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (11.5f));
        g.drawText (juce::String::fromUTF8 ("\xe2\x86\x92 ") + lastOutput, row2, juce::Justification::centredLeft, true);
    }

    // Vumètre d'entrée (actif quand la piste est armée ou en écoute)
    if (canRecord() && ! meterArea.isEmpty())
    {
        auto m = meterArea.toFloat();
        g.setColour (juce::Colour (0xff0b0c0e));
        g.fillRoundedRectangle (m, 2.0f);

        if (meterLevel > 0.0f)
        {
            const float db = juce::Decibels::gainToDecibels (meterLevel, -60.0f);
            const float proportion = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            auto filled = m.withWidth (m.getWidth() * proportion);
            juce::ColourGradient grad (Theme::meterGreen, m.getX(), 0.0f, Theme::meterRed, m.getRight(), 0.0f, false);
            grad.addColour (0.75, Theme::meterGreen);
            grad.addColour (0.9, Theme::meterYellow);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (filled, 2.0f);
        }

        if (clipTime != 0 && juce::Time::getMillisecondCounter() - clipTime < 2000)
        {
            g.setColour (Theme::meterRed);
            g.fillRoundedRectangle (m.removeFromRight (8.0f), 2.0f);
        }
        else
        {
            clipTime = 0;
        }
    }
}

void TrackHeader::resized()
{
    const bool compact = VocalSession::isReturnOrBus (VocalSession::getRole (track));

    if (compact)
    {
        auto r = getLocalBounds().withHeight (getMainHeight()).removeFromRight (60).withSizeKeepingCentre (46, 20);
        muteButton.setBounds (r.removeFromLeft (20));
        r.removeFromLeft (6);
        soloButton.setBounds (r.removeFromLeft (20));
        meterArea = {};
        return;
    }

    auto r = juce::Rectangle<int> (0, 7, getWidth() - 12, 22);
    soloButton.setBounds (r.removeFromRight (22));
    r.removeFromRight (4);
    muteButton.setBounds (r.removeFromRight (22));

    if (canRecord())
    {
        r.removeFromRight (4);
        monitorButton.setBounds (r.removeFromRight (22));
        r.removeFromRight (4);
        armButton.setBounds (r.removeFromRight (22));

        auto row3 = juce::Rectangle<int> (14, getMainHeight() - 22, getWidth() - 26, 16);
        inputButton.setBounds (row3.removeFromLeft (112));
        row3.removeFromLeft (8);
        meterArea = row3.withSizeKeepingCentre (row3.getWidth(), 6);
        lanesButton.setBounds (getWidth() - 12 - 100, 33, 100, 18);
    }
    else
    {
        meterArea = {};
    }
}

//==============================================================================
juce::Rectangle<int> TrackHeader::getLaneRowBounds (int row) const
{
    return { 0, getMainHeight() + row * viewState.laneHeight, getWidth(), viewState.laneHeight };
}

juce::Rectangle<int> TrackHeader::getLaneSoloBounds (int row) const
{
    auto r = getLaneRowBounds (row);
    return { r.getRight() - 12 - 22, r.getCentreY() - 9, 22, 18 };
}

juce::Rectangle<int> TrackHeader::getLaneHideBounds (int row) const
{
    auto s = getLaneSoloBounds (row);
    return { s.getX() - 8 - 20, s.getY(), 20, s.getHeight() };
}

int TrackHeader::getLaneRowAt (int y) const
{
    const int mainH = getMainHeight();

    if (y < mainH)
        return -1;

    const int row = (y - mainH) / viewState.laneHeight;
    return row < viewState.getNumLanesShown (track) ? row : -1;
}

juce::String TrackHeader::getLaneStateText()
{
    if (viewState.getNumLanesShown (track) == 0)
        return {};

    juce::String text;
    text << Lanes::getSoloLane (track) << "|";

    for (auto lane : Lanes::getShownLanes (track))
        text << lane << (Lanes::isLaneUsed (track, lane) ? "+" : "-") << Lanes::getLaneName (track, lane) << "|";

    return text;
}

void TrackHeader::mouseMove (const juce::MouseEvent& e)
{
    // L'aide qui s'affiche dépend de l'endroit survolé
    juce::String tip = VocalSession::getRoleHint (VocalSession::getRole (track));

    if (const int row = getLaneRowAt (e.y); row >= 0)
    {
        if (getLaneSoloBounds (row).expanded (3).contains (e.getPosition()))
            tip = "Écouter cette prise seule (ton montage ne change pas). Reclique pour revenir au montage."_fr;
        else if (getLaneHideBounds (row).expanded (3).contains (e.getPosition()))
            tip = "Masquer ce couloir (la prise est gardée, tu peux la réafficher avec un clic droit sur la piste)."_fr;
        else
            tip = "Clic : garder toute cette prise. Clic droit : écouter, copier, déplacer, monter, descendre, supprimer..."_fr;
    }

    if (tip != getTooltip())
        setTooltip (tip);
}

void TrackHeader::mouseDown (const juce::MouseEvent& e)
{
    viewState.setSelectedTrack (&track);

    if (! e.mods.isPopupMenu())
        return;

    // Clic droit sur un couloir : le menu de la prise
    if (const int row = getLaneRowAt (e.y); row >= 0)
    {
        const auto shown = Lanes::getShownLanes (track);

        if (row < shown.size())
            showLaneMenu (viewState, track, shown[row], {}, -1, *this);

        return;
    }

    if (e.y >= getMainHeight())
        return;

    auto sp = juce::Component::SafePointer<TrackHeader> (this);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    auto* vs = &viewState;

    juce::PopupMenu m;
    m.addSectionHeader (track.getName());
    m.addItem ("Renommer...", [sp] { if (sp != nullptr) sp->rename(); });

    if (canRecord())
        m.addItem ("Choisir l'entrée..."_fr, [sp] { if (sp != nullptr) sp->showInputMenu(); });

    // Les prises de la piste
    if (Lanes::hasLanes (track))
    {
        m.addSeparator();
        m.addItem (viewState.isLanesOpen (track) ? "Cacher les couloirs de prises" : "Afficher les couloirs de prises",
                   [sp, t, vs] { if (sp != nullptr) vs->setLanesOpen (*t, ! vs->isLanesOpen (*t)); });

        if (const int hidden = Lanes::getNumHiddenLanes (track); hidden > 0)
            m.addItem ("Afficher les prises masquées ("_fr + juce::String (hidden) + ")", [sp, t, vs]
            {
                if (sp == nullptr)
                    return;

                t->edit.getUndoManager().beginNewTransaction ("Afficher les prises");
                Lanes::showAllLanes (*t);
                vs->setLanesOpen (*t, true);
            });

        if (Lanes::getSoloLane (track) >= 0)
            m.addItem ("Revenir au montage (arrêter d'écouter une prise seule)"_fr, [sp, t] { if (sp != nullptr) Lanes::setSoloLane (*t, -1); });

        m.addItem ("Supprimer les morceaux de prises non gardés"_fr, [sp, t, vs]
        {
            if (sp == nullptr)
                return;

            t->edit.getUndoManager().beginNewTransaction ("Supprimer les prises non gardées"_fr);
            const int n = Lanes::deleteUnusedTakes (*t);

            if (vs->showMessage)
                vs->showMessage (juce::String (n) + " morceaux non gardés supprimés de la piste (les fichiers restent dans le dossier Audio). "
                                 "Pour revenir en arrière : "_fr + undoKeys() + ".");
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void TrackHeader::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || ! e.mouseWasClicked())
        return;

    const int row = getLaneRowAt (e.y);
    const auto shown = Lanes::getShownLanes (track);

    if (row < 0 || row >= shown.size())
        return;

    const int lane = shown[row];
    const auto name = Lanes::getLaneName (track, lane);

    // S : écouter cette prise seule (le montage ne change pas)
    if (getLaneSoloBounds (row).expanded (3).contains (e.getPosition()))
    {
        const bool soloed = Lanes::getSoloLane (track) == lane;
        Lanes::setSoloLane (track, soloed ? -1 : lane);

        if (viewState.showMessage)
            viewState.showMessage (soloed ? "Tu écoutes de nouveau ton montage."_fr
                                          : "Tu écoutes la "_fr + name + " seule. Ton montage n'a pas changé : reclique sur S pour y revenir."_fr);
        repaint();
        return;
    }

    // L'œil : masquer le couloir (la prise est gardée)
    if (getLaneHideBounds (row).expanded (3).contains (e.getPosition()))
    {
        track.edit.getUndoManager().beginNewTransaction ("Masquer le couloir");
        Lanes::setLaneHidden (track, lane, true);

        if (viewState.showMessage)
            viewState.showMessage (name + " masquée (elle est gardée). Pour la revoir : clic droit sur la piste, « Afficher les prises masquées »."_fr);

        viewState.notify();
        return;
    }

    // Clic sur le nom : garder toute la prise
    track.edit.getUndoManager().beginNewTransaction ("Garder la prise");
    Lanes::activateWholeLane (track, lane);

    if (viewState.showMessage)
        viewState.showMessage ((Lanes::getTakesOnLane (track, lane).size() <= 1 ? name + " gardée en entier sur "_fr
                                                                                : "Couloir « "_fr + name + " » gardé en entier sur "_fr)
                                 + track.getName() + ".");
}

void TrackHeader::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < getMainHeight())
        rename();
}

void TrackHeader::rename()
{
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);

    askForText ("Renommer la piste", "Nouveau nom :", track.getName(), "Renommer", [t] (juce::String name)
    {
        if (name.isNotEmpty())
        {
            t->edit.getUndoManager().beginNewTransaction ("Renommer la piste");
            t->setName (name);
        }
    });
}

//==============================================================================
// Colonne des en-têtes
//==============================================================================
TrackHeadersPanel::TrackHeadersPanel (EditViewState& vs) : viewState (vs)
{
    viewState.addListener (this);
    rebuild();
    startTimerHz (20);
}

void TrackHeadersPanel::timerCallback()
{
    if (viewState.inputMonitor != nullptr)
        viewState.inputMonitor->poll();

    for (auto* h : headers)
        h->updateMeter();
}

TrackHeadersPanel::~TrackHeadersPanel()
{
    viewState.removeListener (this);
}

void TrackHeadersPanel::rebuild()
{
    headers.clear();

    for (auto t : EditHelpers::getTracks (viewState.edit))
        addAndMakeVisible (headers.add (new TrackHeader (viewState, *t)));

    resized();
    repaint();
}

void TrackHeadersPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);
    g.setColour (Theme::border);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());
}

void TrackHeadersPanel::resized()
{
    auto rows = viewState.getRows();

    for (auto* h : headers)
    {
        for (auto& row : rows)
        {
            if (row.track == &h->getTrack())
            {
                h->setBounds (0, row.y - viewState.scrollY, getWidth() - 1, row.height);
                break;
            }
        }
    }
}

void TrackHeadersPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    viewState.setScrollY (viewState.scrollY - juce::roundToInt (w.deltaY * 300.0f));
}

//==============================================================================
// Zone des pistes
//==============================================================================
ArrangeCanvas::ArrangeCanvas (EditViewState& vs)
    : viewState (vs), edit (vs.edit)
{
    viewState.addListener (this);
    setOpaque (true);
    startTimerHz (30);
}

ArrangeCanvas::~ArrangeCanvas()
{
    viewState.removeListener (this);
}

const EditViewState::Row* ArrangeCanvas::rowAt (const std::vector<EditViewState::Row>& rows, float y) const
{
    const float contentY = y + (float) viewState.scrollY;

    for (auto& r : rows)
        if (contentY >= (float) r.y && contentY < (float) (r.y + r.height))
            return &r;

    return nullptr;
}

juce::Rectangle<float> ArrangeCanvas::getClipBounds (te::Clip& c, const EditViewState::Row& row) const
{
    auto pos = c.getPosition();
    const float x1 = viewState.timeToX (pos.getStart());
    const float x2 = viewState.timeToX (pos.getEnd());
    const float y = (float) (row.y - viewState.scrollY);
    return { x1, y + 3.0f, juce::jmax (2.0f, x2 - x1), (float) row.mainHeight - 6.0f };
}

juce::Rectangle<float> ArrangeCanvas::getEmptyBeatZone (const EditViewState::Row& row) const
{
    const float x = juce::jmax (8.0f, viewState.timeToX (0.0) + 8.0f);
    const float y = (float) (row.y - viewState.scrollY);
    const float w = juce::jmin (460.0f, (float) getWidth() - x - 12.0f);
    return { x, y + 6.0f, juce::jmax (120.0f, w), (float) row.mainHeight - 12.0f };
}

void ArrangeCanvas::paintGrid (juce::Graphics& g)
{
    for (auto& l : getGridLines (viewState, getWidth()))
    {
        g.setColour (l.isBar ? juce::Colour (0xff24262b) : juce::Colour (0xff1a1b1f));
        g.fillRect (juce::Rectangle<float> (l.x, 0.0f, 1.0f, (float) getHeight()));
    }
}

void ArrangeCanvas::paint (juce::Graphics& g)
{
    g.fillAll (Theme::lane);

    auto rows = viewState.getRows();

    // Fond des pistes
    for (auto& row : rows)
    {
        const int y = row.y - viewState.scrollY;

        if (y > getHeight() || y + row.height < 0)
            continue;

        const bool selected = viewState.selectedTrackID == row.track->itemID;
        const bool isDropTarget = dragActive && dropTrack == row.track;

        g.setColour (isDropTarget ? Theme::gold.withAlpha (0.10f)
                                  : (selected ? Theme::laneSelected : (row.compact ? juce::Colour (0xff111214) : Theme::lane)));
        g.fillRect (0, y, getWidth(), row.mainHeight);

        for (int k = 0; k < row.numLanes; ++k)
        {
            g.setColour ((k % 2) == 0 ? juce::Colour (0xff101113) : juce::Colour (0xff131417));
            g.fillRect (0, y + row.mainHeight + k * viewState.laneHeight, getWidth(), viewState.laneHeight);
        }
    }

    paintGrid (g);
    paintLoop (g);

    // Séparations et explications des retours / du bus
    for (auto& row : rows)
    {
        const int y = row.y - viewState.scrollY;

        if (y > getHeight() || y + row.height < 0)
            continue;

        g.setColour (Theme::border.withAlpha (0.7f));
        g.fillRect (0, y + row.mainHeight - 1, getWidth(), 1);
        g.fillRect (0, y + row.height - 1, getWidth(), 1);

        if (row.compact)
        {
            const auto role = VocalSession::getRole (*row.track);
            juce::String text;

            if (role == VocalSession::Role::reverb)      text = juce::String::fromUTF8 ("\xe2\x86\x90 ") + "reçoit les envois « Reverb » de toutes les voix"_fr;
            else if (role == VocalSession::Role::delay)  text = juce::String::fromUTF8 ("\xe2\x86\x90 ") + "reçoit les envois « Delay » de toutes les voix"_fr;
            else                                         text = juce::String::fromUTF8 ("\xe2\x86\x90 ") + "toutes les voix et leurs effets arrivent ici, puis partent au Master"_fr;

            g.setColour (Theme::textFaint.withAlpha (0.8f));
            g.setFont (Theme::font (12.0f));
            g.drawText (text, juce::Rectangle<int> (12, y, getWidth() - 24, row.mainHeight), juce::Justification::centredLeft, true);
        }
    }

    // Clips
    for (auto& row : rows)
    {
        const int y = row.y - viewState.scrollY;

        if (y > getHeight() || y + row.height < 0 || row.compact)
            continue;

        const auto colour = EditHelpers::getTrackColour (*row.track);

        // Sur la piste : ce qui est joué (le montage, ou la prise écoutée seule)
        for (auto c : row.track->getClips())
        {
            if (c->isMuted())
                continue;

            auto r = getClipBounds (*c, row);

            if (r.getRight() < 0.0f || r.getX() > (float) getWidth())
                continue;

            paintClip (g, *c, r, colour, viewState.selectionManager.isSelected (c));
        }

        // Le beat n'est pas encore là : grande zone "Glisse ton beat ici"
        if (VocalSession::getRole (*row.track) == VocalSession::Role::beat && row.track->getClips().isEmpty())
        {
            auto zone = getEmptyBeatZone (row);
            juce::Path p;
            p.addRoundedRectangle (zone, 8.0f);

            g.setColour (Theme::gold.withAlpha (dragActive ? 0.16f : 0.06f));
            g.fillPath (p);

            juce::Path dashed;
            const float dashes[] = { 6.0f, 5.0f };
            juce::PathStrokeType (1.4f).createDashedStroke (dashed, p, dashes, 2);
            g.setColour (Theme::gold.withAlpha (0.75f));
            g.fillPath (dashed);

            auto text = zone.reduced (14.0f, 6.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (14.5f, true));
            g.drawText ("Glisse ton beat ici", text.removeFromTop (text.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (12.0f));
            g.drawText ("ou clique pour choisir le fichier (WAV, MP3, AIFF, FLAC, M4A)", text, juce::Justification::topLeft, true);
        }
    }

    for (auto& row : rows)
        if (row.numLanes > 0)
            paintLanes (g, row);

    paintRecordings (g, rows);

    // Repère de dépôt
    if (dragActive && dropX >= 0.0f)
    {
        g.setColour (Theme::gold);
        g.fillRect (juce::Rectangle<float> (dropX - 1.0f, 0.0f, 2.0f, (float) getHeight()));
    }

    // Tête de lecture
    const float x = viewState.timeToX (edit.getTransport().getPosition());

    if (x >= 0.0f && x <= (float) getWidth())
    {
        g.setColour (Theme::gold);
        g.fillRect (juce::Rectangle<float> (x - 0.5f, 0.0f, 1.5f, (float) getHeight()));
    }
}

void ArrangeCanvas::paintLoop (juce::Graphics& g)
{
    auto& transport = edit.getTransport();
    auto loop = transport.getLoopRange();

    if (loop.getLength() < te::TimeDuration::fromSeconds (0.01))
        return;

    const bool on = transport.looping.get();
    const float x1 = viewState.timeToX (loop.getStart());
    const float x2 = viewState.timeToX (loop.getEnd());

    if (on)
    {
        g.setColour (Theme::gold.withAlpha (0.045f));
        g.fillRect (juce::Rectangle<float> (x1, 0.0f, x2 - x1, (float) getHeight()));
    }

    g.setColour (on ? Theme::gold.withAlpha (0.55f) : Theme::textFaint.withAlpha (0.25f));
    g.fillRect (juce::Rectangle<float> (x1, 0.0f, 1.0f, (float) getHeight()));
    g.fillRect (juce::Rectangle<float> (x2 - 1.0f, 0.0f, 1.0f, (float) getHeight()));
}

void ArrangeCanvas::paintLanes (juce::Graphics& g, const EditViewState::Row& row)
{
    const int top = row.y - viewState.scrollY + row.mainHeight;
    const auto colour = EditHelpers::getTrackColour (*row.track);
    const auto shown = Lanes::getShownLanes (*row.track);
    const int solo = Lanes::getSoloLane (*row.track);

    for (int k = 0; k < row.numLanes && k < shown.size(); ++k)
    {
        const int lane = shown[k];
        const int y = top + k * viewState.laneHeight;

        if (y > getHeight() || y + viewState.laneHeight < 0)
            continue;

        if (solo == lane)
        {
            g.setColour (Theme::solo.withAlpha (0.07f));
            g.fillRect (0, y, getWidth(), viewState.laneHeight);
        }

        for (auto c : Lanes::getClipsOnLane (*row.track, lane))
        {
            const auto pos = c->getPosition();
            const float x1 = viewState.timeToX (pos.getStart());
            const float x2 = viewState.timeToX (pos.getEnd());

            if (x2 < 0.0f || x1 > (float) getWidth())
                continue;

            juce::Rectangle<float> r (x1, (float) (y + 3), juce::jmax (2.0f, x2 - x1), (float) viewState.laneHeight - 6.0f);
            const bool kept = Lanes::isActive (*c);
            const bool heard = ! c->isMuted();

            g.setColour (kept ? colour.withAlpha (0.30f) : juce::Colour (0xff202227));
            g.fillRoundedRectangle (r, 3.0f);

            if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
                paintWaveform (g, *wc, r.reduced (0.0f, 2.0f), kept ? colour.brighter (0.45f) : Theme::textFaint.withAlpha (0.55f));

            g.setColour (heard && solo == lane ? Theme::solo : (kept ? colour : Theme::border));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, kept || (heard && solo == lane) ? 1.4f : 1.0f);

            if (r.getWidth() > 56.0f)
            {
                g.setColour (kept ? Theme::text.withAlpha (0.85f) : Theme::textFaint);
                g.setFont (Theme::font (10.5f, kept));
                const int take = Lanes::getTakeNumber (*c);
                g.drawText (take > 0 ? "Prise " + juce::String (take) : c->getName(),
                            r.reduced (5.0f, 1.0f).removeFromTop (13.0f).toNearestInt(), juce::Justification::centredLeft, true);
            }
        }

        // Dernier passage choisi dans ce couloir
        if (laneSelection.lane == lane && laneSelection.trackID == row.track->itemID && ! laneDrag.active)
        {
            const float a = viewState.timeToX (laneSelection.range.getStart());
            const float b = viewState.timeToX (laneSelection.range.getEnd());
            g.setColour (Theme::gold.withAlpha (0.8f));
            g.drawRect (juce::Rectangle<float> (a, (float) y + 1.0f, juce::jmax (2.0f, b - a), (float) viewState.laneHeight - 2.0f), 1.2f);
        }
    }

    // Passage en train d'être choisi à la souris
    if (laneDrag.active && laneDrag.trackID == row.track->itemID && std::abs (laneDrag.endX - laneDrag.startX) >= 4.0f)
    {
        const int k = shown.indexOf (laneDrag.lane);

        if (k >= 0)
        {
            const float a = juce::jmin (laneDrag.startX, laneDrag.endX), b = juce::jmax (laneDrag.startX, laneDrag.endX);
            juce::Rectangle<float> r (a, (float) (top + k * viewState.laneHeight + 1), b - a, (float) viewState.laneHeight - 2.0f);
            g.setColour (Theme::gold.withAlpha (0.22f));
            g.fillRect (r);
            g.setColour (Theme::gold);
            g.drawRect (r, 1.5f);
        }
    }
}

bool ArrangeCanvas::laneHitTest (const std::vector<EditViewState::Row>& rows, juce::Point<float> p, te::AudioTrack*& track, int& lane) const
{
    auto* row = rowAt (rows, p.y);

    if (row == nullptr || row->numLanes == 0)
        return false;

    const float lanesTop = (float) (row->y - viewState.scrollY + row->mainHeight);

    if (p.y < lanesTop)
        return false;

    const auto shown = Lanes::getShownLanes (*row->track);
    const int k = juce::jlimit (0, row->numLanes - 1, (int) ((p.y - lanesTop) / (float) viewState.laneHeight));

    if (k >= shown.size())
        return false;

    lane = shown[k];
    track = row->track;
    return true;
}

void ArrangeCanvas::mouseDrag (const juce::MouseEvent& e)
{
    if (laneDrag.active)
    {
        laneDrag.endX = (float) e.x;
        repaint();
    }
}

void ArrangeCanvas::mouseUp (const juce::MouseEvent& e)
{
    if (! laneDrag.active)
        return;

    laneDrag.active = false;
    auto track = te::findAudioTrackForID (edit, laneDrag.trackID);

    if (track == nullptr)
    {
        repaint();
        return;
    }

    const auto name = Lanes::getLaneName (*track, laneDrag.lane);

    if (std::abs ((float) e.x - laneDrag.startX) < 4.0f)
    {
        // Clic : garder le morceau de la prise sous la souris
        edit.getUndoManager().beginNewTransaction ("Garder un morceau");
        laneSelection = {};

        const auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (laneDrag.startX)));
        auto clicked = Lanes::getClipAt (*track, laneDrag.lane, time);
        const int take = clicked != nullptr ? Lanes::getTakeNumber (*clicked) : 0;

        if (Lanes::activateSegmentAt (*track, laneDrag.lane, time) && viewState.showMessage)
            viewState.showMessage ((take > 0 ? "Prise " + juce::String (take) : name) + " gardée pour ce morceau. Glisse sur un passage pour "
                                     "n'en garder qu'une partie, clic droit pour plus de choix."_fr);
    }
    else
    {
        // Glisser : garder seulement ce passage
        const auto t1 = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (juce::jmin (laneDrag.startX, (float) e.x))));
        const auto t2 = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (juce::jmax (laneDrag.startX, (float) e.x))));
        edit.getUndoManager().beginNewTransaction ("Garder un passage");
        laneSelection = { track->itemID, laneDrag.lane, { t1, t2 } };

        if (! Lanes::activateRange (*track, laneDrag.lane, { t1, t2 }))
        {
            if (viewState.showMessage)
                viewState.showMessage ("Pas de son dans ce couloir à cet endroit."_fr);
        }
        else if (viewState.showMessage)
        {
            auto clicked = Lanes::getClipAt (*track, laneDrag.lane, t1 + (t2 - t1) * 0.5);
            const int take = clicked != nullptr ? Lanes::getTakeNumber (*clicked) : 0;
            viewState.showMessage ((take > 0 ? "Prise " + juce::String (take) : name) + " gardée de "_fr + EditHelpers::formatBarsBeats (edit, t1)
                                     + " à "_fr + EditHelpers::formatBarsBeats (edit, t2)
                                     + ". Clic droit sur ce passage : l'écouter, le copier ou le déplacer vers une nouvelle piste..."_fr);
        }
    }

    viewState.notify();
    repaint();
}

void ArrangeCanvas::paintRecordings (juce::Graphics& g, const std::vector<EditViewState::Row>& rows)
{
    auto& transport = edit.getTransport();
    auto* epc = transport.getCurrentPlaybackContext();

    if (! transport.isRecording() || epc == nullptr)
        return;

    const auto now = epc->getUnloopedPosition();

    for (auto& row : rows)
    {
        if (row.compact)
            continue;

        for (auto idi : edit.getEditInputDevices().getDevicesForTargetTrack (*row.track))
        {
            if (! idi->isRecording (row.track->itemID))
                continue;

            const auto punchIn = idi->getPunchInTime (row.track->itemID);

            if (now <= punchIn)
                continue;   // décompte en cours : la prise n'a pas encore commencé

            auto& thumb = recordingThumbs[row.track->itemID];

            if (thumb == nullptr)
            {
                auto file = idi->getRecordingFile (row.track->itemID);

                if (file.exists())
                    thumb = edit.engine.getRecordingThumbnailManager().getThumbnailFor (file);
            }

            // En boucle : on montre le passage en cours (une prise par passage)
            double t1 = punchIn.inSeconds(), t2 = now.inSeconds(), sourceStart = 0.0;
            int pass = 0;
            const auto loop = transport.getLoopRange();

            if (epc->isLooping() && loop.getLength() > te::TimeDuration::fromSeconds (0.05) && t2 > loop.getEnd().inSeconds())
            {
                const double length = loop.getLength().inSeconds();
                const double sinceStart = t2 - loop.getStart().inSeconds();
                const int loopsDone = (int) std::floor (sinceStart / length);
                pass = loopsDone + 1;
                t1 = loop.getStart().inSeconds();
                t2 = t1 + (sinceStart - loopsDone * length);
                sourceStart = loop.getStart().inSeconds() + loopsDone * length - punchIn.inSeconds();
            }
            else if (epc->isLooping())
            {
                pass = 1;
            }

            const float x1 = viewState.timeToX (t1);
            const float x2 = viewState.timeToX (t2);
            const float y = (float) (row.y - viewState.scrollY);
            juce::Rectangle<float> r (x1, y + 3.0f, juce::jmax (2.0f, x2 - x1), (float) row.mainHeight - 6.0f);

            g.setColour (Theme::record.withAlpha (0.25f));
            g.fillRoundedRectangle (r, 4.0f);

            auto header = r.removeFromTop (juce::jmin (16.0f, r.getHeight() * 0.3f));
            g.setColour (Theme::record.withAlpha (0.85f));
            g.fillRoundedRectangle (header.withHeight (header.getHeight() + 4.0f), 4.0f);
            g.setColour (juce::Colours::white);
            g.setFont (Theme::font (11.0f, true));
            g.drawText (juce::String::fromUTF8 ("\xe2\x97\x8f ") + "Enregistrement" + (pass > 0 ? " - prise " + juce::String (pass) : juce::String()),
                        header.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);

            if (thumb != nullptr && thumb->thumb != nullptr && t2 > t1)
            {
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                thumb->thumb->drawChannels (g, r.reduced (0.0f, 2.0f).toNearestInt(), sourceStart, sourceStart + (t2 - t1), 1.0f);
            }

            g.setColour (Theme::record);
            g.drawRoundedRectangle (r.withTop (header.getY()).reduced (0.5f), 4.0f, 1.4f);
        }
    }
}

void ArrangeCanvas::paintClip (juce::Graphics& g, te::Clip& c, juce::Rectangle<float> r, juce::Colour colour, bool selected)
{
    g.setColour (colour.withAlpha (selected ? 0.42f : 0.26f));
    g.fillRoundedRectangle (r, 4.0f);

    auto header = r.removeFromTop (juce::jmin (16.0f, r.getHeight() * 0.3f));
    g.setColour (colour.withAlpha (selected ? 0.95f : 0.75f));
    g.fillRoundedRectangle (header.withHeight (header.getHeight() + 4.0f), 4.0f);
    g.setColour (colour.withAlpha (selected ? 0.42f : 0.26f));
    g.fillRect (header.withTop (header.getBottom()).withHeight (4.0f));

    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.setFont (Theme::font (11.0f, true));
    auto label = c.getName();

    if (const int take = Lanes::getTakeNumber (c); take > 0)
        label = "Prise " + juce::String (take);

    g.drawText (label, header.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);

    if (auto wc = dynamic_cast<te::WaveAudioClip*> (&c))
        paintWaveform (g, *wc, r.reduced (0.0f, 2.0f), colour.brighter (0.35f));

    g.setColour (selected ? juce::Colours::white.withAlpha (0.9f) : colour.withAlpha (0.9f));
    g.drawRoundedRectangle (r.withTop (header.getY()).reduced (0.5f), 4.0f, selected ? 1.6f : 1.0f);
}

te::SmartThumbnail* ArrangeCanvas::getThumbnail (te::WaveAudioClip& clip)
{
    te::AudioFile af (clip.getPlaybackFile());

    if (! af.isValid())
        return nullptr;

    auto& entry = thumbnails[clip.itemID];

    if (entry.thumb == nullptr)
    {
        entry.thumb = std::make_unique<te::SmartThumbnail> (edit.engine, af, *this, &edit);
        entry.file = af.getFile();
    }
    else if (entry.file != af.getFile())
    {
        entry.thumb->setNewFile (af);
        entry.file = af.getFile();
    }

    return entry.thumb.get();
}

void ArrangeCanvas::paintWaveform (juce::Graphics& g, te::WaveAudioClip& clip, juce::Rectangle<float> area, juce::Colour colour)
{
    if (area.getHeight() < 4.0f)
        return;

    auto* thumb = getThumbnail (clip);

    if (thumb == nullptr)
        return;

    if (thumb->isGeneratingProxy())
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.0f));
        g.drawText ("Préparation... "_fr + juce::String (juce::roundToInt (thumb->getProxyProgress() * 100.0f)) + " %",
                    area, juce::Justification::centred, false);
        return;
    }

    auto visible = area.getIntersection (g.getClipBounds().toFloat());

    if (visible.getWidth() < 1.0f)
        return;

    const auto pos = clip.getPosition();
    const double speed = juce::jmax (0.01, clip.getSpeedRatio());
    const double offset = pos.getOffset().inSeconds();
    const double clipStart = pos.getStart().inSeconds();
    const double t1 = viewState.xToTime (visible.getX());
    const double t2 = viewState.xToTime (visible.getRight());
    const double s1 = juce::jmax (0.0, (t1 - clipStart + offset) * speed);
    const double s2 = juce::jmax (s1 + 0.0001, (t2 - clipStart + offset) * speed);

    g.setColour (colour.withAlpha (0.92f));
    const float gain = juce::Decibels::decibelsToGain (clip.getGainDB());
    thumb->drawChannels (g, visible.withY (area.getY()).withHeight (area.getHeight()).toNearestInt(),
                         te::TimeRange (te::TimePosition::fromSeconds (s1), te::TimePosition::fromSeconds (s2)), gain);
}

void ArrangeCanvas::mouseDown (const juce::MouseEvent& e)
{
    auto rows = viewState.getRows();

    // Dans un couloir de prise : clic = garder ce morceau, glisser = garder seulement ce passage, clic droit = menu de la prise
    {
        te::AudioTrack* laneTrack = nullptr;
        int lane = -1;

        if (laneHitTest (rows, e.position, laneTrack, lane))
        {
            viewState.setSelectedTrack (laneTrack);
            viewState.selectionManager.deselectAll();

            if (e.mods.isPopupMenu())
            {
                laneDrag.active = false;
                const auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x)));
                auto clicked = Lanes::getClipAt (*laneTrack, lane, time);
                std::optional<te::TimeRange> passage;

                if (laneSelection.trackID == laneTrack->itemID && laneSelection.lane == lane
                     && time >= laneSelection.range.getStart() && time <= laneSelection.range.getEnd())
                    passage = laneSelection.range;
                else if (clicked != nullptr)
                    passage = clicked->getEditTimeRange();

                showLaneMenu (viewState, *laneTrack, lane, passage, clicked != nullptr ? Lanes::getTakeNumber (*clicked) : -1, *this);
                return;
            }

            laneDrag = { laneTrack->itemID, lane, (float) e.x, (float) e.x, true };
            return;
        }
    }

    auto* row = rowAt (rows, (float) e.y);

    if (row == nullptr)
    {
        viewState.selectionManager.deselectAll();
        return;
    }

    viewState.setSelectedTrack (row->track);

    // Clic sur un clip (ce qui est joué) : on le sélectionne
    if (! row->compact)
    {
        for (auto c : row->track->getClips())
        {
            if (c->isMuted() || ! getClipBounds (*c, *row).contains (e.position))
                continue;

            viewState.selectionManager.selectOnly (c);

            if (e.mods.isPopupMenu())
            {
                te::Clip::Ptr clip (c);
                juce::ReferenceCountedObjectPtr<te::AudioTrack> t (row->track);
                juce::Component::SafePointer<ArrangeCanvas> sp (this);
                const int take = Lanes::getTakeNumber (*c);

                juce::PopupMenu m;
                m.addSectionHeader (take > 0 ? "Prise " + juce::String (take) : c->getName());

                if (Lanes::hasLanes (*row->track))
                {
                    m.addItem (viewState.isLanesOpen (*row->track) ? "Cacher les couloirs de prises" : "Afficher les couloirs de prises",
                               [sp, t] { if (sp != nullptr) sp->viewState.setLanesOpen (*t, ! sp->viewState.isLanesOpen (*t)); });
                    m.addSeparator();
                }

                m.addItem ("Supprimer le clip", [clip]
                {
                    clip->edit.getUndoManager().beginNewTransaction ("Supprimer le clip");
                    Lanes::deleteClips (clip->edit, { clip.get() });
                });
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
            }

            repaint();
            return;
        }

        // Clic dans la zone vide du beat : choisir le fichier
        if (VocalSession::getRole (*row->track) == VocalSession::Role::beat && row->track->getClips().isEmpty()
             && getEmptyBeatZone (*row).contains (e.position) && onImportBeatClicked)
        {
            onImportBeatClicked();
            return;
        }
    }

    viewState.selectionManager.deselectAll();
    repaint();
}

void ArrangeCanvas::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        viewState.zoom (w.deltaY > 0 ? 1.15 : 1.0 / 1.15, (float) e.x);
        return;
    }

    float dx = w.deltaX, dy = w.deltaY;

    if (e.mods.isShiftDown() && std::abs (dx) < 0.0001f)
        std::swap (dx, dy);

    if (std::abs (dx) > 0.0001f)
        viewState.setViewStart (viewState.viewStart - (double) dx * 300.0 / viewState.pixelsPerSecond);

    if (std::abs (dy) > 0.0001f)
        viewState.setScrollY (viewState.scrollY - juce::roundToInt (dy * 300.0f));
}

void ArrangeCanvas::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    viewState.zoom (scale, (float) e.x);
}

//==============================================================================
bool ArrangeCanvas::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (EditHelpers::isAudioFile (juce::File (f)))
            return true;

    return false;
}

void ArrangeCanvas::updateDropTarget (int x, int y)
{
    auto rows = viewState.getRows();
    auto* row = rowAt (rows, (float) y);
    dropTrack = nullptr;

    if (row != nullptr && ! row->compact)
        dropTrack = row->track;

    if (dropTrack == nullptr)
        dropTrack = VocalSession::findTrack (edit, VocalSession::Role::beat);

    auto t = viewState.snapToBar (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) x))));
    dropX = viewState.timeToX (t);
    repaint();
}

void ArrangeCanvas::fileDragEnter (const juce::StringArray&, int x, int y)    { dragActive = true; updateDropTarget (x, y); }
void ArrangeCanvas::fileDragMove (const juce::StringArray&, int x, int y)     { dragActive = true; updateDropTarget (x, y); }

void ArrangeCanvas::fileDragExit (const juce::StringArray&)
{
    dragActive = false;
    dropTrack = nullptr;
    dropX = -1.0f;
    repaint();
}

void ArrangeCanvas::filesDropped (const juce::StringArray& files, int x, int y)
{
    updateDropTarget (x, y);
    auto track = dropTrack;
    auto t = viewState.snapToBar (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) x))));

    dragActive = false;
    dropTrack = nullptr;
    dropX = -1.0f;
    repaint();

    if (onFilesDropped)
        onFilesDropped (files, track, t);
}

//==============================================================================
void ArrangeCanvas::timerCallback()
{
    auto& transport = edit.getTransport();
    const float x = viewState.timeToX (transport.getPosition());

    // La page suit la tête de lecture pendant la lecture
    if (transport.isPlaying() && (x > (float) getWidth() - 20.0f || x < 0.0f))
    {
        viewState.setViewStart (transport.getPosition().inSeconds() - 40.0 / viewState.pixelsPerSecond);
        return;
    }

    if (transport.isRecording())
    {
        if (++recordingRepaintCounter % 2 == 0)
            repaint();
    }
    else if (! recordingThumbs.empty())
    {
        recordingThumbs.clear();
        repaint();
    }

    if (std::abs (x - lastPlayheadX) > 0.5f)
    {
        repaint (juce::Rectangle<int> ((int) lastPlayheadX - 2, 0, 5, getHeight()));
        repaint (juce::Rectangle<int> ((int) x - 2, 0, 5, getHeight()));
        lastPlayheadX = x;
    }

    // Formes d'onde encore en préparation : on redessine jusqu'à ce qu'elles soient prêtes
    bool generating = false;

    for (auto& [id, entry] : thumbnails)
        if (entry.thumb != nullptr && entry.thumb->isGeneratingProxy())
            generating = true;

    if (generating || thumbnailsNeedCheck)
    {
        thumbnailsNeedCheck = generating;
        repaint();
    }
}

//==============================================================================
// Fenêtre projet
//==============================================================================
ArrangeView::ArrangeView (te::Edit& e, te::SelectionManager& sm)
    : edit (e), viewState (e, sm)
{
    addAndMakeVisible (ruler);
    addAndMakeVisible (headers);
    addAndMakeVisible (canvas);
    addAndMakeVisible (hScroll);
    addAndMakeVisible (vScroll);
    addAndMakeVisible (zoomInButton);
    addAndMakeVisible (zoomOutButton);

    zoomInButton.setTooltip ("Zoom avant (H)");
    zoomOutButton.setTooltip ("Zoom arrière (G)"_fr);
    zoomInButton.setFlat (true);
    zoomOutButton.setFlat (true);
    zoomInButton.onClick = [this] { viewState.zoom (1.5, viewState.timeToX (edit.getTransport().getPosition())); };
    zoomOutButton.onClick = [this] { viewState.zoom (1.0 / 1.5, viewState.timeToX (edit.getTransport().getPosition())); };

    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    viewState.addListener (this);
    edit.state.addListener (this);

    // La première piste voix est sélectionnée au départ
    if (auto lead = VocalSession::findTrack (edit, VocalSession::Role::lead))
        viewState.selectedTrackID = lead->itemID;
}

ArrangeView::~ArrangeView()
{
    edit.state.removeListener (this);
    viewState.removeListener (this);
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);

    // Coin en haut à gauche, au-dessus des en-têtes
    auto corner = juce::Rectangle<int> (0, 0, EditViewState::headerWidth, 30);
    g.setColour (Theme::surface2);
    g.fillRect (corner);
    g.setColour (Theme::border);
    g.fillRect (corner.removeFromBottom (1));
    g.setColour (Theme::textDim);
    g.setFont (Theme::captionFont());
    g.drawText ("PISTES", juce::Rectangle<int> (14, 0, 120, 30), juce::Justification::centredLeft, false);
}

void ArrangeView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (30);
    auto corner = top.removeFromLeft (EditViewState::headerWidth);
    zoomInButton.setBounds (corner.removeFromRight (34).reduced (4));
    zoomOutButton.setBounds (corner.removeFromRight (30).reduced (4));
    top.removeFromRight (10);
    ruler.setBounds (top);

    hScroll.setBounds (r.removeFromBottom (10).withTrimmedLeft (EditViewState::headerWidth).withTrimmedRight (10));
    vScroll.setBounds (r.removeFromRight (10));
    headers.setBounds (r.removeFromLeft (EditViewState::headerWidth));
    canvas.setBounds (r);

    updateScrollBars();
}

void ArrangeView::updateScrollBars()
{
    updatingScrollBars = true;

    const double visibleSeconds = canvas.getWidth() / viewState.pixelsPerSecond;
    const double end = juce::jmax (EditHelpers::getProjectEnd (edit).inSeconds() + visibleSeconds * 0.5,
                                   viewState.viewStart + visibleSeconds, 60.0);
    hScroll.setRangeLimits (0.0, end);
    hScroll.setCurrentRange (viewState.viewStart, visibleSeconds, juce::dontSendNotification);

    const int contentH = viewState.getContentHeight() + 40;
    vScroll.setRangeLimits (0.0, juce::jmax ((double) contentH, (double) canvas.getHeight()));
    vScroll.setCurrentRange ((double) viewState.scrollY, (double) canvas.getHeight(), juce::dontSendNotification);

    updatingScrollBars = false;
}

void ArrangeView::scrollBarMoved (juce::ScrollBar* bar, double newStart)
{
    if (updatingScrollBars)
        return;

    if (bar == &hScroll)
        viewState.setViewStart (newStart);
    else
        viewState.setScrollY (juce::roundToInt (newStart));
}

void ArrangeView::viewStateChanged()
{
    updateScrollBars();
}

void ArrangeView::zoomToFitProject()
{
    const double end = EditHelpers::getProjectEnd (edit).inSeconds();
    const double length = end > 1.0 ? end * 1.04 : 60.0;
    viewState.viewStart = 0.0;
    viewState.setPixelsPerSecond (juce::jmax (1.0, (canvas.getWidth() - 20) / length));
}

void ArrangeView::scrollToPlayhead()
{
    const double t = edit.getTransport().getPosition().inSeconds();
    const double visible = canvas.getWidth() / viewState.pixelsPerSecond;

    if (t < viewState.viewStart || t > viewState.viewStart + visible)
        viewState.setViewStart (t - visible * 0.1);
}

//==============================================================================
void ArrangeView::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    if (v.hasType (te::IDs::TRACK) && (id == te::IDs::name || id == te::IDs::colour))
        tracksChanged = true;
    else
        contentChanged = true;

    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (child.hasType (te::IDs::TRACK))
        tracksChanged = true;

    contentChanged = true;
    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int)
{
    if (child.hasType (te::IDs::TRACK))
        tracksChanged = true;

    contentChanged = true;
    triggerAsyncUpdate();
}

void ArrangeView::valueTreeChildOrderChanged (juce::ValueTree&, int, int)
{
    tracksChanged = true;
    triggerAsyncUpdate();
}

void ArrangeView::handleAsyncUpdate()
{
    if (tracksChanged)
    {
        tracksChanged = false;
        headers.rebuild();
    }

    if (contentChanged)
    {
        contentChanged = false;
        Lanes::syncEngine (edit);   // le moteur audio suit toujours le montage des prises (même après Annuler / Rétablir)
        canvas.editContentChanged();
        ruler.repaint();
        headers.resized();   // les couloirs de prises peuvent changer de taille
    }

    updateScrollBars();
}
