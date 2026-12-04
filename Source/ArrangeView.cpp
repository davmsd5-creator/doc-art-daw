#include "ArrangeView.h"

//==============================================================================
// TimeRuler
//==============================================================================
TimeRuler::TimeRuler (EditViewState& vs)  : viewState (vs)
{
    viewState.addListener (this);
    setMouseCursor (juce::MouseCursor::IBeamCursor);
    startTimerHz (30);
}

TimeRuler::~TimeRuler()
{
    viewState.removeListener (this);
}

void TimeRuler::paint (juce::Graphics& g)
{
    auto& edit = viewState.edit;
    auto& transport = edit.getTransport();
    const float h = (float) getHeight();

    g.fillAll (Theme::surface2);

    // Zone de boucle (moitié haute)
    const auto loop = transport.getLoopRange();

    if (loop.getLength() > 0_td)
    {
        const float x1 = viewState.timeToX (loop.getStart());
        const float x2 = viewState.timeToX (loop.getEnd());
        auto band = juce::Rectangle<float> (x1, 3.0f, juce::jmax (2.0f, x2 - x1), h * 0.40f);
        g.setColour (transport.looping.get() ? Theme::gold.withAlpha (0.6f) : Theme::textFaint.withAlpha (0.35f));
        g.fillRoundedRectangle (band, 2.5f);
    }

    // Graduations : mesures et temps
    auto& ts = edit.tempoSequence;
    const double grid = viewState.getGridBeats();
    const int numerator = EditHelpers::getTimeSigNumerator (edit);
    const double endTime = viewState.xToTime ((float) getWidth());
    const double pxPerBar = viewState.pixelsPerSecond * viewState.getSecondsPerBeat() * numerator;

    int labelEvery = 1;

    while (pxPerBar * labelEvery < 46.0 && labelEvery < 4096)
        labelEvery *= 2;

    const double startBeats = ts.toBeats (te::TimePosition::fromSeconds (viewState.viewStart)).inBeats();
    double beat = juce::jmax (0.0, std::floor (startBeats / grid) * grid);

    g.setFont (Theme::font (11.5f, true));

    for (int guard = 0; guard < 4000; ++guard, beat += grid)
    {
        const auto t = ts.toTime (te::BeatPosition::fromBeats (beat));

        if (t.inSeconds() > endTime)
            break;

        const float x = viewState.timeToX (t);
        const double barPos = beat / numerator;
        const bool isBar = std::abs (barPos - std::round (barPos)) < 1.0e-6;

        if (isBar)
        {
            const int barNumber = (int) std::llround (barPos) + 1;
            const bool labelled = ((barNumber - 1) % labelEvery) == 0;
            g.setColour (Theme::textDim.withAlpha (labelled ? 0.9f : 0.45f));
            g.fillRect (x, h - (labelled ? 13.0f : 7.0f), 1.0f, labelled ? 13.0f : 7.0f);

            if (labelled)
            {
                g.setColour (Theme::text.withAlpha (0.88f));
                g.drawText (juce::String (barNumber), (int) x + 4, (int) h - 18, 48, 14, juce::Justification::centredLeft, false);
            }
        }
        else if (grid * viewState.pixelsPerSecond * viewState.getSecondsPerBeat() >= 8.0)
        {
            g.setColour (Theme::textFaint.withAlpha (0.7f));
            g.fillRect (x, h - 4.0f, 1.0f, 4.0f);
        }
    }

    g.setColour (Theme::border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    // Tête de lecture
    const float px = viewState.timeToX (transport.getPosition());
    juce::Path tri;
    tri.addTriangle (px - 6.0f, h - 11.0f, px + 6.0f, h - 11.0f, px, h - 1.0f);
    g.setColour (Theme::goldBright);
    g.fillPath (tri);
}

void TimeRuler::mouseDown (const juce::MouseEvent& e)
{
    auto& transport = viewState.edit.getTransport();
    const auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x)));
    draggingLoop = e.y < getHeight() / 2;

    if (draggingLoop)
    {
        loopAnchor = viewState.snapTime (t, true);
    }
    else
    {
        transport.setUserDragging (true);
        transport.setPosition (viewState.snapTime (t));
    }

    repaint();
}

void TimeRuler::mouseDrag (const juce::MouseEvent& e)
{
    auto& transport = viewState.edit.getTransport();
    const auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x)));

    if (draggingLoop)
    {
        const auto t2 = viewState.snapTime (t, true);

        if (std::abs ((t2 - loopAnchor).inSeconds()) > 0.005)
        {
            transport.setLoopRange (te::TimeRange (juce::jmin (loopAnchor, t2), juce::jmax (loopAnchor, t2)));
            transport.looping = true;
        }
    }
    else
    {
        transport.setPosition (viewState.snapTime (t));
    }

    repaint();
}

void TimeRuler::mouseUp (const juce::MouseEvent&)
{
    if (! draggingLoop)
        viewState.edit.getTransport().setUserDragging (false);

    draggingLoop = false;
    repaint();
}

void TimeRuler::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < getHeight() / 2)
    {
        auto& transport = viewState.edit.getTransport();
        transport.looping = ! transport.looping.get();
        repaint();
    }
}

void TimeRuler::timerCallback()
{
    const float x = viewState.timeToX (viewState.edit.getTransport().getPosition());

    if (std::abs (x - lastPlayheadX) >= 0.5f)
    {
        lastPlayheadX = x;
        repaint();
    }
}

//==============================================================================
// TrackHeader
//==============================================================================
TrackHeader::TrackHeader (EditViewState& vs, te::AudioTrack& t)
    : viewState (vs), trackPtr (&t), track (t)
{
    nameLabel.setFont (Theme::font (13.5f, true));
    nameLabel.setColour (juce::Label::textColourId, Theme::text);
    nameLabel.setEditable (false, true, false);
    nameLabel.setMinimumHorizontalScale (0.75f);
    nameLabel.setTooltip ("Double-clic pour renommer la piste");
    nameLabel.onTextChange = [this]
    {
        auto newName = nameLabel.getText().trim();

        if (newName.isNotEmpty())
        {
            track.edit.getUndoManager().beginNewTransaction ("Renommer la piste");
            track.setName (newName);
        }
    };
    nameLabel.addMouseListener (this, false);
    addAndMakeVisible (nameLabel);

    muteButton.setTooltip ("Muet");
    muteButton.onClick = [this]
    {
        track.edit.getUndoManager().beginNewTransaction ("Muet");
        track.setMute (! track.isMuted (false));
        updateFromModel();
    };

    soloButton.setTooltip ("Solo");
    soloButton.onClick = [this]
    {
        track.edit.getUndoManager().beginNewTransaction ("Solo");
        track.setSolo (! track.isSolo (false));
        updateFromModel();
    };

    armButton.setIcon (Icons::record());
    armButton.setTooltip ("Armer la piste pour l'enregistrement");
    armButton.onClick = [this]
    {
        EditHelpers::setArmed (track, ! EditHelpers::isArmed (track));
        updateFromModel();
    };

    monitorButton.setIcon (Icons::headphones());
    monitorButton.setTooltip ("Écouter l'entrée en direct (monitoring)"_fr);
    monitorButton.onClick = [this]
    {
        EditHelpers::setMonitoring (track, ! EditHelpers::isMonitoring (track));
        updateFromModel();
    };

    for (auto* b : { &muteButton, &soloButton, &armButton, &monitorButton })
        addAndMakeVisible (b);

    inputButton.setTooltip ("Entrée audio de la piste (micro, guitare...)"_fr);
    inputButton.setWantsKeyboardFocus (false);
    inputButton.setMouseClickGrabsKeyboardFocus (false);
    inputButton.setColour (juce::TextButton::buttonColourId, Theme::surface1);
    inputButton.setColour (juce::TextButton::textColourOffId, Theme::textDim);
    inputButton.onClick = [this] { showInputMenu(); };
    addAndMakeVisible (inputButton);

    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volumeSlider.setRange (-60.0, 6.0, 0.1);
    volumeSlider.setSkewFactorFromMidPoint (-10.0);
    volumeSlider.setDoubleClickReturnValue (true, 0.0);
    volumeSlider.setPopupDisplayEnabled (true, true, nullptr);
    volumeSlider.textFromValueFunction = [] (double v) { return v <= -59.9 ? juce::String ("-inf dB") : juce::String (v, 1) + " dB"; };
    volumeSlider.setWantsKeyboardFocus (false);
    volumeSlider.setTooltip ("Volume de la piste (double-clic : 0 dB)");
    volumeSlider.onDragStart = [this] { track.edit.getUndoManager().beginNewTransaction ("Volume"); };
    volumeSlider.onValueChange = [this]
    {
        if (auto vol = track.getVolumePlugin())
            vol->setVolumeDb (volumeSlider.getValue() <= -59.9 ? -100.0f : (float) volumeSlider.getValue());
    };
    addAndMakeVisible (volumeSlider);

    updateFromModel();
    startTimerHz (8);
}

TrackHeader::~TrackHeader()
{
    nameLabel.removeMouseListener (this);
}

void TrackHeader::updateFromModel()
{
    if (te::findAudioTrackForID (track.edit, track.itemID) == nullptr)
        return;

    if (! nameLabel.isBeingEdited() && nameLabel.getText() != track.getName())
        nameLabel.setText (track.getName(), juce::dontSendNotification);

    muteButton.setToggleState (track.isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (track.isSolo (false), juce::dontSendNotification);
    armButton.setToggleState (EditHelpers::isArmed (track), juce::dontSendNotification);
    monitorButton.setToggleState (EditHelpers::isMonitoring (track), juce::dontSendNotification);

    auto inputName = EditHelpers::getInputName (EditHelpers::getTrackInput (track));

    if (inputButton.getButtonText() != inputName)
        inputButton.setButtonText (inputName);

    if (auto vol = track.getVolumePlugin())
        if (! volumeSlider.isMouseButtonDown())
            volumeSlider.setValue (juce::jmax (-60.0, (double) vol->getVolumeDb()), juce::dontSendNotification);
}

void TrackHeader::timerCallback()
{
    updateFromModel();
    repaint();
}

void TrackHeader::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    const bool selected = viewState.selectedTrackID == track.itemID;

    g.setColour (selected ? Theme::surface3 : Theme::surface2);
    g.fillRect (r);

    auto colour = EditHelpers::getTrackColour (track);
    g.setColour (colour);
    g.fillRect (r.removeFromLeft (5));

    const int index = EditHelpers::getTracks (track.edit).indexOf (&track);
    g.setColour (selected ? Theme::goldBright : Theme::textFaint);
    g.setFont (Theme::font (11.0f, true));
    g.drawText (juce::String (index + 1), r.removeFromLeft (22).withTrimmedTop (4).withHeight (22),
                juce::Justification::centred, false);

    if (selected)
    {
        g.setColour (Theme::gold);
        g.fillRect (getWidth() - 2, 0, 2, getHeight());
    }

    g.setColour (Theme::bg);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);
}

void TrackHeader::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (5 + 22).withTrimmedRight (8).withTrimmedBottom (1);
    r.removeFromTop (5);

    auto row1 = r.removeFromTop (22);
    const int bw = 22, gap = 3;

    for (auto* b : { &monitorButton, &armButton, &soloButton, &muteButton })
    {
        b->setBounds (row1.removeFromRight (bw).withSizeKeepingCentre (bw, 20));
        row1.removeFromRight (gap);
    }

    nameLabel.setBounds (row1.withTrimmedLeft (-4));

    const bool showRow2 = getHeight() >= 60;
    inputButton.setVisible (showRow2);
    volumeSlider.setVisible (showRow2);

    if (showRow2)
    {
        r.removeFromTop (6);
        auto row2 = r.removeFromTop (20);
        inputButton.setBounds (row2.removeFromLeft (juce::jmin (100, row2.getWidth() / 2)));
        row2.removeFromLeft (8);
        volumeSlider.setBounds (row2);
    }
}

void TrackHeader::mouseDown (const juce::MouseEvent& e)
{
    viewState.setSelectedTrack (&track);
    viewState.selectionManager.selectOnly (&track);

    if (e.mods.isPopupMenu())
        showContextMenu();
}

void TrackHeader::showInputMenu()
{
    juce::PopupMenu m;
    auto current = EditHelpers::getTrackInput (track);
    const auto currentName = current != nullptr ? EditHelpers::getInputName (current) : juce::String();

    m.addSectionHeader ("Entrée de la piste"_fr);
    m.addItem ("Aucune entrée"_fr, true, current == nullptr, [sp = juce::Component::SafePointer<TrackHeader> (this)]
    {
        if (sp != nullptr)
        {
            EditHelpers::setTrackInput (sp->track, nullptr);
            sp->updateFromModel();
        }
    });

    auto inputs = EditHelpers::getWaveInputs (track.edit);

    if (inputs.isEmpty())
        m.addItem ("Aucune entrée audio active (Studio > Configuration du studio)"_fr, false, false, [] {});

    for (auto in : inputs)
    {
        const auto name = EditHelpers::getInputName (in);

        m.addItem (name, true, name == currentName, [sp = juce::Component::SafePointer<TrackHeader> (this), name]
        {
            if (sp == nullptr)
                return;

            for (auto i : EditHelpers::getWaveInputs (sp->track.edit))
                if (EditHelpers::getInputName (i) == name)
                    EditHelpers::setTrackInput (sp->track, i);

            sp->updateFromModel();
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inputButton));
}

void TrackHeader::showContextMenu()
{
    juce::PopupMenu m;
    auto sp = juce::Component::SafePointer<TrackHeader> (this);

    m.addItem ("Renommer", [sp] { if (sp != nullptr) sp->nameLabel.showEditor(); });

    juce::PopupMenu colours;
    auto names = Theme::trackColourNames();

    for (int i = 0; i < names.size(); ++i)
    {
        auto c = Theme::trackColour (i);
        colours.addItem (juce::PopupMenu::Item (names[i]).setColour (c).setAction ([sp, c]
        {
            if (sp != nullptr)
            {
                sp->track.edit.getUndoManager().beginNewTransaction ("Couleur");
                sp->track.setColour (c);
                sp->repaint();
            }
        }));
    }

    m.addSubMenu ("Couleur", colours);
    m.addSeparator();
    m.addItem ("Supprimer la piste", [sp]
    {
        if (sp != nullptr && sp->onDeleteRequested)
            sp->onDeleteRequested (sp->track);
    });

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// TrackHeadersPanel
//==============================================================================
TrackHeadersPanel::TrackHeadersPanel (EditViewState& vs)  : viewState (vs)
{
    viewState.addListener (this);
}

TrackHeadersPanel::~TrackHeadersPanel()
{
    viewState.removeListener (this);
}

void TrackHeadersPanel::rebuild()
{
    headers.clear();

    for (auto t : EditHelpers::getTracks (viewState.edit))
    {
        auto* h = headers.add (new TrackHeader (viewState, *t));
        h->onDeleteRequested = [this] (te::AudioTrack& tr) { if (onDeleteTrack) onDeleteTrack (tr); };
        addAndMakeVisible (h);
    }

    resized();
    repaint();
}

void TrackHeadersPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);

    const int contentBottom = headers.size() * viewState.trackHeight - viewState.scrollY;

    if (contentBottom < getHeight() - 30)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (12.5f));
        g.drawFittedText ("Double-clic ici pour ajouter une piste",
                          getLocalBounds().withTop (juce::jmax (0, contentBottom) + 10).withHeight (40).reduced (12, 0),
                          juce::Justification::centredTop, 2);
    }
}

void TrackHeadersPanel::resized()
{
    int y = -viewState.scrollY;

    for (auto* h : headers)
    {
        h->setBounds (0, y, getWidth(), viewState.trackHeight);
        y += viewState.trackHeight;
    }
}

void TrackHeadersPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int maxY = juce::jmax (0, headers.size() * viewState.trackHeight + 120 - getHeight());
    viewState.setScrollY (juce::jlimit (0, maxY, viewState.scrollY - juce::roundToInt (w.deltaY * 400.0f)));
}

void TrackHeadersPanel::mouseDown (const juce::MouseEvent& e)
{
    if (e.getNumberOfClicks() >= 2 && onAddTrack)
        onAddTrack();
}

//==============================================================================
// ArrangeCanvas
//==============================================================================
ArrangeCanvas::ArrangeCanvas (EditViewState& vs)
    : viewState (vs), edit (vs.edit)
{
    viewState.addListener (this);
    viewState.selectionManager.addChangeListener (this);
    edit.getTransport().addChangeListener (this);
    setOpaque (true);
    startTimerHz (60);
}

ArrangeCanvas::~ArrangeCanvas()
{
    edit.getTransport().removeChangeListener (this);
    viewState.selectionManager.removeChangeListener (this);
    viewState.removeListener (this);
}

void ArrangeCanvas::editContentChanged()
{
    // On oublie les miniatures des clips qui n'existent plus
    for (auto it = thumbnails.begin(); it != thumbnails.end();)
    {
        if (te::findClipForID (edit, it->first) == nullptr)
            it = thumbnails.erase (it);
        else
            ++it;
    }

    if (hoveredClip != nullptr && ! te::containsClip (edit, hoveredClip))
        hoveredClip = nullptr;

    repaint();
}

int ArrangeCanvas::getContentHeight() const
{
    return getTracks().size() * viewState.trackHeight;
}

int ArrangeCanvas::trackIndexAt (float y) const
{
    return (int) std::floor ((y + (float) viewState.scrollY) / (float) viewState.trackHeight);
}

juce::Rectangle<float> ArrangeCanvas::getLaneBounds (int trackIndex) const
{
    return { 0.0f, (float) (trackIndex * viewState.trackHeight - viewState.scrollY),
             (float) getWidth(), (float) viewState.trackHeight };
}

juce::Rectangle<float> ArrangeCanvas::getClipBounds (te::Clip& c, int trackIndex) const
{
    auto lane = getLaneBounds (trackIndex);
    const auto pos = c.getPosition();
    const float x1 = viewState.timeToX (pos.getStart());
    const float x2 = viewState.timeToX (pos.getEnd());
    return { x1, lane.getY() + 2.0f, juce::jmax (3.0f, x2 - x1), lane.getHeight() - 4.0f };
}

ArrangeCanvas::ClipHit ArrangeCanvas::hitTestClip (juce::Point<float> p) const
{
    ClipHit hit;
    auto tracks = getTracks();
    const int ti = trackIndexAt (p.y);

    if (! juce::isPositiveAndBelow (ti, tracks.size()))
        return hit;

    auto* track = tracks[ti];
    auto& clips = track->getClips();

    for (int i = clips.size(); --i >= 0;)
    {
        auto* c = clips.getUnchecked (i);
        auto b = getClipBounds (*c, ti);

        if (! b.contains (p))
            continue;

        hit.clip = c;
        hit.track = track;
        hit.trackIndex = ti;
        hit.bounds = b;
        hit.zone = DragMode::move;

        if (auto* ac = dynamic_cast<te::AudioClipBase*> (c))
        {
            if (p.y < b.getY() + 14.0f && b.getWidth() > 24.0f)
            {
                const float fiX = b.getX() + (float) (ac->getFadeIn().inSeconds() * viewState.pixelsPerSecond);
                const float foX = b.getRight() - (float) (ac->getFadeOut().inSeconds() * viewState.pixelsPerSecond);

                if (std::abs (p.x - fiX) < 7.0f)  { hit.zone = DragMode::fadeIn;  return hit; }
                if (std::abs (p.x - foX) < 7.0f)  { hit.zone = DragMode::fadeOut; return hit; }
            }
        }

        const float edgeW = juce::jlimit (3.0f, 8.0f, b.getWidth() / 4.0f);

        if (p.x < b.getX() + edgeW)
            hit.zone = DragMode::trimStart;
        else if (p.x > b.getRight() - edgeW)
            hit.zone = DragMode::trimEnd;

        return hit;
    }

    return hit;
}

//==============================================================================
void ArrangeCanvas::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);

    auto tracks = getTracks();
    const auto clipArea = g.getClipBounds().toFloat();

    // Pistes
    for (int i = 0; i < tracks.size(); ++i)
    {
        auto lane = getLaneBounds (i);

        if (! lane.intersects (clipArea))
            continue;

        const bool selected = tracks[i]->itemID == viewState.selectedTrackID;
        g.setColour (selected ? Theme::laneSelected : Theme::lane);
        g.fillRect (lane);
        g.setColour (Theme::bg);
        g.fillRect (lane.getX(), lane.getBottom() - 1.0f, lane.getWidth(), 1.0f);
    }

    paintGrid (g);

    // Zone de boucle
    auto& transport = edit.getTransport();
    const auto loop = transport.getLoopRange();

    if (transport.looping.get() && loop.getLength() > 0_td)
    {
        const float x1 = viewState.timeToX (loop.getStart());
        const float x2 = viewState.timeToX (loop.getEnd());
        g.setColour (Theme::gold.withAlpha (0.05f));
        g.fillRect (x1, 0.0f, x2 - x1, (float) getHeight());
        g.setColour (Theme::gold.withAlpha (0.35f));
        g.fillRect (x1, 0.0f, 1.0f, (float) getHeight());
        g.fillRect (x2 - 1.0f, 0.0f, 1.0f, (float) getHeight());
    }

    // Clips
    for (int i = 0; i < tracks.size(); ++i)
    {
        auto lane = getLaneBounds (i);

        if (! lane.intersects (clipArea))
            continue;

        const auto colour = EditHelpers::getTrackColour (*tracks[i]);

        for (auto* c : tracks[i]->getClips())
        {
            auto b = getClipBounds (*c, i);

            if (b.intersects (clipArea))
                paintClip (g, *c, b, colour, viewState.selectionManager.isSelected (c), c == hoveredClip);
        }
    }

    paintRecording (g);

    // Aucune piste : message d'accueil
    if (tracks.isEmpty())
    {
        auto r = getLocalBounds().reduced (40).toFloat();
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (18.0f, true));
        g.drawFittedText ("Glisse tes fichiers audio ici", r.toNearestInt().withTrimmedBottom (30), juce::Justification::centred, 1);
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (14.0f));
        g.drawFittedText ("WAV, MP3, AIFF, M4A, FLAC...  ou clique sur  +  pour créer une piste"_fr,
                          r.toNearestInt().withTrimmedTop (40), juce::Justification::centred, 2);
    }

    // Indication pendant un glisser-déposer de fichiers
    if (dropTrackIndex >= 0)
    {
        auto lane = getLaneBounds (dropTrackIndex);
        g.setColour (Theme::gold.withAlpha (0.10f));
        g.fillRect (lane);
        g.setColour (Theme::goldBright);
        g.fillRect (dropX - 1.0f, lane.getY(), 2.0f, lane.getHeight());

        if (dropTrackIndex >= tracks.size())
        {
            g.setFont (Theme::font (13.0f, true));
            g.drawText ("Nouvelle piste", lane.reduced (10.0f, 0.0f).withX (dropX + 8.0f), juce::Justification::centredLeft, false);
        }
    }

    // Sélection au lasso
    if (! lassoRect.isEmpty())
    {
        g.setColour (Theme::gold.withAlpha (0.08f));
        g.fillRect (lassoRect);
        g.setColour (Theme::gold.withAlpha (0.6f));
        g.drawRect (lassoRect, 1.0f);
    }

    // Tête de lecture
    const float px = viewState.timeToX (transport.getPosition());
    g.setColour (Theme::goldBright);
    g.fillRect (px - 0.5f, 0.0f, 1.5f, (float) getHeight());
}

void ArrangeCanvas::paintGrid (juce::Graphics& g)
{
    auto& ts = edit.tempoSequence;
    const double grid = viewState.getGridBeats();
    const int numerator = EditHelpers::getTimeSigNumerator (edit);
    const double endTime = viewState.xToTime ((float) getWidth());
    const double startBeats = ts.toBeats (te::TimePosition::fromSeconds (viewState.viewStart)).inBeats();
    const float height = (float) juce::jmin (getHeight(), getContentHeight() - viewState.scrollY);

    if (height <= 0.0f)
        return;

    double beat = juce::jmax (0.0, std::floor (startBeats / grid) * grid);

    for (int guard = 0; guard < 4000; ++guard, beat += grid)
    {
        const auto t = ts.toTime (te::BeatPosition::fromBeats (beat));

        if (t.inSeconds() > endTime)
            break;

        const float x = viewState.timeToX (t);
        const double barPos = beat / numerator;
        const bool isBar = std::abs (barPos - std::round (barPos)) < 1.0e-6;

        g.setColour (isBar ? juce::Colour (0xff26282d) : juce::Colour (0xff1a1b1f));
        g.fillRect (x, 0.0f, 1.0f, height);
    }
}

void ArrangeCanvas::paintClip (juce::Graphics& g, te::Clip& clip, juce::Rectangle<float> b,
                               juce::Colour colour, bool selected, bool hovered)
{
    juce::Graphics::ScopedSaveState sss (g);
    g.reduceClipRegion (b.toNearestInt().expanded (1));

    const float headerH = juce::jlimit (10.0f, 16.0f, b.getHeight() * 0.25f);

    g.setColour (colour.withAlpha (selected ? 0.30f : 0.20f));
    g.fillRoundedRectangle (b, 3.0f);

    auto header = b.withHeight (headerH);
    g.setColour (colour.withAlpha (selected ? 0.95f : 0.72f));
    g.fillRoundedRectangle (header, 3.0f);
    g.fillRect (header.withTrimmedTop (3.0f));

    // Nom du clip (reste visible même si le début du clip est hors de l'écran)
    auto textArea = header.reduced (5.0f, 0.0f);

    if (textArea.getX() < 4.0f)
        textArea.setLeft (juce::jmin (4.0f, textArea.getRight() - 20.0f));

    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.setFont (Theme::font (juce::jmin (12.0f, headerH - 2.0f), true));
    g.drawText (clip.getName(), textArea, juce::Justification::centredLeft, true);

    // Forme d'onde
    auto waveArea = b.withTrimmedTop (headerH).reduced (0.0f, 2.0f);

    if (auto* wc = dynamic_cast<te::WaveAudioClip*> (&clip))
        paintWaveform (g, *wc, waveArea, colour.brighter (0.45f));

    // Fondus
    if (auto* ac = dynamic_cast<te::AudioClipBase*> (&clip))
    {
        const float fi = (float) (ac->getFadeIn().inSeconds() * viewState.pixelsPerSecond);
        const float fo = (float) (ac->getFadeOut().inSeconds() * viewState.pixelsPerSecond);

        if (fi > 1.0f)
        {
            juce::Path p;
            p.startNewSubPath (b.getX(), b.getY());
            p.lineTo (b.getX() + fi, b.getY());
            p.quadraticTo (b.getX() + fi * 0.35f, b.getY() + b.getHeight() * 0.35f, b.getX(), b.getBottom());
            p.closeSubPath();
            g.setColour (juce::Colours::black.withAlpha (0.38f));
            g.fillPath (p);

            juce::Path line;
            line.startNewSubPath (b.getX(), b.getBottom());
            line.quadraticTo (b.getX() + fi * 0.35f, b.getY() + b.getHeight() * 0.35f, b.getX() + fi, b.getY());
            g.setColour (Theme::text.withAlpha (0.55f));
            g.strokePath (line, juce::PathStrokeType (1.2f));
        }

        if (fo > 1.0f)
        {
            juce::Path p;
            p.startNewSubPath (b.getRight(), b.getY());
            p.lineTo (b.getRight() - fo, b.getY());
            p.quadraticTo (b.getRight() - fo * 0.35f, b.getY() + b.getHeight() * 0.35f, b.getRight(), b.getBottom());
            p.closeSubPath();
            g.setColour (juce::Colours::black.withAlpha (0.38f));
            g.fillPath (p);

            juce::Path line;
            line.startNewSubPath (b.getRight(), b.getBottom());
            line.quadraticTo (b.getRight() - fo * 0.35f, b.getY() + b.getHeight() * 0.35f, b.getRight() - fo, b.getY());
            g.setColour (Theme::text.withAlpha (0.55f));
            g.strokePath (line, juce::PathStrokeType (1.2f));
        }

        if ((selected || hovered) && b.getWidth() > 24.0f)
        {
            g.setColour (Theme::text);
            g.fillRect (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ b.getX() + fi, b.getY() + 6.0f }));
            g.fillRect (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ b.getRight() - fo, b.getY() + 6.0f }));
        }
    }

    g.setColour (selected ? Theme::goldBright : colour.darker (0.5f));
    g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, selected ? 1.6f : 1.0f);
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

void ArrangeCanvas::paintRecording (juce::Graphics& g)
{
    auto& transport = edit.getTransport();

    if (! transport.isRecording())
        return;

    auto epc = transport.getCurrentPlaybackContext();

    if (epc == nullptr)
        return;

    auto tracks = getTracks();

    for (int i = 0; i < tracks.size(); ++i)
    {
        auto* t = tracks[i];

        for (auto in : edit.getAllInputDevices())
        {
            if (! in->isRecordingActive (t->itemID))
                continue;

            auto start = in->getPunchInTime (t->itemID);

            if (start < 0_tp)
                start = transport.getTimeWhenStarted();

            auto end = epc->getUnloopedPosition();

            if (epc->isLooping() && end > epc->getLoopTimes().getEnd())
                end = epc->getLoopTimes().getEnd();

            if (end <= start)
                continue;

            auto lane = getLaneBounds (i);
            const float x1 = viewState.timeToX (start);
            const float x2 = viewState.timeToX (end);
            auto r = juce::Rectangle<float> (x1, lane.getY() + 2.0f, juce::jmax (2.0f, x2 - x1), lane.getHeight() - 4.0f);

            g.setColour (Theme::record.withAlpha (0.25f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (Theme::record);
            g.drawRoundedRectangle (r, 3.0f, 1.3f);

            auto file = in->getRecordingFile (t->itemID);

            if (file.exists())
            {
                if (auto th = edit.engine.getRecordingThumbnailManager().getThumbnailFor (file))
                {
                    g.setColour (Theme::record.brighter (0.6f));
                    th->thumb->drawChannels (g, r.reduced (0.0f, 4.0f).toNearestInt(), 0.0, (end - start).inSeconds(), 1.0f);
                }
            }
        }
    }
}

//==============================================================================
void ArrangeCanvas::mouseMove (const juce::MouseEvent& e)
{
    auto hit = hitTestClip (e.position);

    switch (hit.zone)
    {
        case DragMode::move:        setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
        case DragMode::trimStart:
        case DragMode::trimEnd:     setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); break;
        case DragMode::fadeIn:
        case DragMode::fadeOut:     setMouseCursor (juce::MouseCursor::CrosshairCursor); break;
        case DragMode::none:
        case DragMode::lasso:
        case DragMode::playhead:
        default:                    setMouseCursor (juce::MouseCursor::NormalCursor); break;
    }

    if (hit.clip != hoveredClip)
    {
        hoveredClip = hit.clip;
        repaint();
    }
}

void ArrangeCanvas::mouseExit (const juce::MouseEvent&)
{
    if (hoveredClip != nullptr)
    {
        hoveredClip = nullptr;
        repaint();
    }
}

void ArrangeCanvas::mouseDown (const juce::MouseEvent& e)
{
    mouseDownPos = e.position;
    mouseMovedSinceDown = false;
    hasDuplicatedForDrag = false;
    draggedClips.clear();
    dragMode = DragMode::none;
    lassoRect = {};

    auto& sm = viewState.selectionManager;
    auto tracks = getTracks();
    const int ti = trackIndexAt (e.position.y);

    if (juce::isPositiveAndBelow (ti, tracks.size()))
        viewState.setSelectedTrack (tracks[ti]);

    auto hit = hitTestClip (e.position);

    if (hit.clip != nullptr)
    {
        if (e.mods.isShiftDown() || (e.mods.isCommandDown() && ! e.mods.isPopupMenu()))
        {
            if (sm.isSelected (hit.clip))
            {
                sm.deselect (hit.clip);
                return;
            }

            sm.addToSelection (hit.clip);
        }
        else if (! sm.isSelected (hit.clip))
        {
            sm.selectOnly (hit.clip);
        }

        if (e.mods.isPopupMenu())
        {
            showClipMenu (*hit.clip);
            return;
        }

        startClipDrag (hit, e);
        return;
    }

    if (e.mods.isPopupMenu())
    {
        showLaneMenu (ti, viewState.snapTime (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (e.position.x)))));
        return;
    }

    if (! (e.mods.isShiftDown() || e.mods.isCommandDown()))
        sm.deselectAll();

    dragMode = DragMode::lasso;
}

void ArrangeCanvas::startClipDrag (const ClipHit& hit, const juce::MouseEvent&)
{
    dragHit = hit;
    dragMode = hit.zone;
    edit.getUndoManager().beginNewTransaction ("Modifier les clips");

    auto tracks = getTracks();

    auto addDragged = [&] (te::Clip* c)
    {
        DraggedClip dc;
        dc.clip = c;
        dc.originalPosition = c->getPosition();
        dc.originalTrackIndex = tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));
        draggedClips.add (dc);
    };

    // Le clip cliqué en premier : c'est lui qui se cale sur la grille
    addDragged (hit.clip);

    if (dragMode == DragMode::move)
        for (auto c : EditHelpers::getSelectedClips (viewState.selectionManager))
            if (c != hit.clip && tracks.contains (dynamic_cast<te::AudioTrack*> (c->getTrack())))
                addDragged (c);
}

void ArrangeCanvas::mouseDrag (const juce::MouseEvent& e)
{
    if (! mouseMovedSinceDown && e.getDistanceFromDragStart() < 3)
        return;

    mouseMovedSinceDown = true;

    const double timeAtDown = viewState.xToTime (mouseDownPos.x);
    const double timeNow = viewState.xToTime (e.position.x);
    const auto delta = te::TimeDuration::fromSeconds (timeNow - timeAtDown);
    auto tracks = getTracks();
    const auto minLength = te::TimeDuration::fromSeconds (0.01);

    switch (dragMode)
    {
        case DragMode::move:
        {
            if (draggedClips.isEmpty())
                break;

            // Option (Alt) + glisser = copier les clips
            if (e.mods.isAltDown() && ! hasDuplicatedForDrag)
            {
                hasDuplicatedForDrag = true;
                juce::Array<DraggedClip> copies;

                for (auto& dc : draggedClips)
                {
                    dc.clip->setPosition (dc.originalPosition);

                    if (dc.originalTrackIndex >= 0 && dc.clip->getTrack() != tracks[dc.originalTrackIndex])
                        dc.clip->moveTo (*tracks[dc.originalTrackIndex]);

                    if (auto copy = te::duplicateClip (*dc.clip))
                    {
                        auto c2 = dc;
                        c2.clip = copy;
                        copies.add (c2);
                    }
                }

                if (! copies.isEmpty())
                {
                    draggedClips = copies;
                    viewState.selectionManager.deselectAll();

                    for (auto& dc : draggedClips)
                        viewState.selectionManager.addToSelection (dc.clip.get());
                }
            }

            auto& primary = draggedClips.getReference (0);
            auto snappedDelta = viewState.snapDelta (primary.originalPosition.getStart(), delta);

            for (auto& dc : draggedClips)
                snappedDelta = juce::jmax (snappedDelta, te::TimeDuration() - te::toDuration (dc.originalPosition.getStart()));

            int trackDelta = trackIndexAt (e.position.y) - trackIndexAt (mouseDownPos.y);
            int minIdx = std::numeric_limits<int>::max(), maxIdx = std::numeric_limits<int>::min();

            for (auto& dc : draggedClips)
            {
                minIdx = juce::jmin (minIdx, dc.originalTrackIndex);
                maxIdx = juce::jmax (maxIdx, dc.originalTrackIndex);
            }

            if (minIdx < 0)
                trackDelta = 0;
            else
                trackDelta = juce::jlimit (-minIdx, tracks.size() - 1 - maxIdx, trackDelta);

            for (auto& dc : draggedClips)
            {
                dc.clip->setStart (dc.originalPosition.getStart() + snappedDelta, false, true);

                const int newIndex = dc.originalTrackIndex + trackDelta;

                if (dc.originalTrackIndex >= 0 && juce::isPositiveAndBelow (newIndex, tracks.size())
                     && dc.clip->getTrack() != tracks[newIndex])
                    dc.clip->moveTo (*tracks[newIndex]);
            }

            break;
        }

        case DragMode::trimStart:
        {
            auto& dc = draggedClips.getReference (0);
            const auto orig = dc.originalPosition;
            auto newStart = viewState.snapTime (orig.getStart() + delta);
            const auto earliest = juce::jmax (0_tp, orig.getStart() - orig.getOffset());
            newStart = juce::jlimit (earliest, orig.getEnd() - minLength, newStart);
            dc.clip->setStart (newStart, true, false);
            break;
        }

        case DragMode::trimEnd:
        {
            auto& dc = draggedClips.getReference (0);
            const auto orig = dc.originalPosition;
            auto newEnd = viewState.snapTime (orig.getEnd() + delta);
            const auto latest = orig.getStart() - orig.getOffset() + dc.clip->getMaximumLength();
            newEnd = juce::jlimit (orig.getStart() + minLength, juce::jmax (orig.getStart() + minLength, latest), newEnd);
            dc.clip->setEnd (newEnd, true);
            break;
        }

        case DragMode::fadeIn:
        case DragMode::fadeOut:
        {
            auto& dc = draggedClips.getReference (0);

            if (auto* ac = dynamic_cast<te::AudioClipBase*> (dc.clip.get()))
            {
                const auto pos = ac->getPosition();
                const double len = pos.getLength().inSeconds();

                if (dragMode == DragMode::fadeIn)
                {
                    const double maxFade = juce::jmax (0.0, len - ac->getFadeOut().inSeconds());
                    ac->setFadeIn (te::TimeDuration::fromSeconds (juce::jlimit (0.0, maxFade, timeNow - pos.getStart().inSeconds())));
                }
                else
                {
                    const double maxFade = juce::jmax (0.0, len - ac->getFadeIn().inSeconds());
                    ac->setFadeOut (te::TimeDuration::fromSeconds (juce::jlimit (0.0, maxFade, pos.getEnd().inSeconds() - timeNow)));
                }
            }

            break;
        }

        case DragMode::lasso:
        {
            lassoRect = juce::Rectangle<float> (mouseDownPos, e.position);
            updateLassoSelection();
            break;
        }

        case DragMode::none:
        case DragMode::playhead:
        default:
            break;
    }

    repaint();
}

void ArrangeCanvas::updateLassoSelection()
{
    auto& sm = viewState.selectionManager;
    auto tracks = getTracks();
    juce::Array<te::Clip*> inside;

    for (int i = 0; i < tracks.size(); ++i)
        for (auto* c : tracks[i]->getClips())
            if (getClipBounds (*c, i).intersects (lassoRect))
                inside.add (c);

    sm.deselectAll();

    for (auto* c : inside)
        sm.addToSelection (c);
}

void ArrangeCanvas::mouseUp (const juce::MouseEvent& e)
{
    if (dragMode == DragMode::lasso && ! mouseMovedSinceDown && ! e.mods.isPopupMenu())
    {
        // Simple clic dans le vide : on place la tête de lecture
        const auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime (e.position.x)));
        edit.getTransport().setPosition (viewState.snapTime (t));
    }

    dragMode = DragMode::none;
    draggedClips.clear();
    lassoRect = {};
    repaint();
}

void ArrangeCanvas::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto hit = hitTestClip (e.position);

    if (hit.clip != nullptr)
    {
        if (onRenameClip)
            onRenameClip (*hit.clip);

        return;
    }

    if (trackIndexAt (e.position.y) >= getTracks().size() && onAddTrack)
        onAddTrack();
}

void ArrangeCanvas::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;
        viewState.zoom (juce::jlimit (0.5, 2.0, 1.0 + (double) d * 1.5), e.position.x);
        return;
    }

    if (e.mods.isAltDown())
    {
        viewState.setTrackHeight (viewState.trackHeight + juce::roundToInt (w.deltaY * 150.0f));
        return;
    }

    float dx = w.deltaX, dy = w.deltaY;

    if (e.mods.isShiftDown() && dx == 0.0f)
        std::swap (dx, dy);

    if (dx != 0.0f)
        viewState.setViewStart (viewState.viewStart - (double) dx * 500.0 / viewState.pixelsPerSecond);

    if (dy != 0.0f)
    {
        const int maxY = juce::jmax (0, getContentHeight() + 120 - getHeight());
        viewState.setScrollY (juce::jlimit (0, maxY, viewState.scrollY - juce::roundToInt (dy * 400.0f)));
    }
}

void ArrangeCanvas::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    viewState.zoom (scaleFactor, e.position.x);
}

//==============================================================================
void ArrangeCanvas::showClipMenu (te::Clip& clip)
{
    juce::PopupMenu m;
    te::Clip::Ptr cp (&clip);
    auto sp = juce::Component::SafePointer<ArrangeCanvas> (this);

    m.addItem ("Couper à la tête de lecture        X"_fr, [sp]
    {
        if (sp != nullptr)
            EditHelpers::splitAtPlayhead (sp->edit, sp->viewState.selectionManager, nullptr);
    });

    m.addItem ("Dupliquer        Cmd+D", [sp]
    {
        if (sp != nullptr)
            EditHelpers::duplicateSelectedClips (sp->edit, sp->viewState.selectionManager);
    });

    m.addItem ("Renommer...", [sp, cp]
    {
        if (sp != nullptr && sp->onRenameClip)
            sp->onRenameClip (*cp);
    });

    if (auto* ac = dynamic_cast<te::AudioClipBase*> (&clip))
    {
        juce::ignoreUnused (ac);

        m.addItem ("Retirer les fondus", [cp]
        {
            if (auto* a = dynamic_cast<te::AudioClipBase*> (cp.get()))
            {
                a->edit.getUndoManager().beginNewTransaction ("Fondus");
                a->setFadeIn ({});
                a->setFadeOut ({});
            }
        });

        juce::PopupMenu gain;

        for (int db : { 6, 3, 0, -3, -6, -12 })
        {
            gain.addItem ((db > 0 ? "+" : "") + juce::String (db) + " dB", [cp, db]
            {
                if (auto* a = dynamic_cast<te::AudioClipBase*> (cp.get()))
                {
                    a->edit.getUndoManager().beginNewTransaction ("Gain du clip");
                    a->setGainDB ((float) db);
                }
            });
        }

        m.addSubMenu ("Gain du clip", gain);
    }

    m.addSeparator();
    m.addItem ("Supprimer        Suppr", [sp]
    {
        if (sp != nullptr)
            EditHelpers::deleteSelectedClips (sp->edit, sp->viewState.selectionManager);
    });

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void ArrangeCanvas::showLaneMenu (int trackIndex, te::TimePosition t)
{
    juce::PopupMenu m;
    auto sp = juce::Component::SafePointer<ArrangeCanvas> (this);

    m.addItem ("Placer la tête de lecture ici"_fr, [sp, t] { if (sp != nullptr) sp->edit.getTransport().setPosition (t); });
    m.addItem ("Ajouter une piste audio", [sp] { if (sp != nullptr && sp->onAddTrack) sp->onAddTrack(); });

    m.addItem ("Importer un fichier audio ici...", [sp, trackIndex, t]
    {
        if (sp == nullptr)
            return;

        auto chooser = std::make_shared<juce::FileChooser> ("Choisis un fichier audio",
                                                            juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                            EditHelpers::getImportWildcard());

        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::canSelectMultipleItems,
                              [sp, chooser, trackIndex, t] (const juce::FileChooser& fc)
                              {
                                  juce::StringArray files;

                                  for (auto& f : fc.getResults())
                                      files.add (f.getFullPathName());

                                  if (sp != nullptr && ! files.isEmpty() && sp->onFilesDropped)
                                      sp->onFilesDropped (files, juce::jmax (0, trackIndex), t);
                              });
    });

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
bool ArrangeCanvas::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (EditHelpers::isAudioFile (juce::File (f)))
            return true;

    return false;
}

void ArrangeCanvas::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    fileDragMove (files, x, y);
}

void ArrangeCanvas::fileDragMove (const juce::StringArray&, int x, int y)
{
    dropTrackIndex = juce::jmax (0, trackIndexAt ((float) y));
    dropTrackIndex = juce::jmin (dropTrackIndex, getTracks().size());
    const auto t = viewState.snapTime (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) x))));
    dropX = viewState.timeToX (t);
    repaint();
}

void ArrangeCanvas::fileDragExit (const juce::StringArray&)
{
    dropTrackIndex = -1;
    repaint();
}

void ArrangeCanvas::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto t = viewState.snapTime (te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) x))));
    const int ti = juce::jmin (juce::jmax (0, trackIndexAt ((float) y)), getTracks().size());
    dropTrackIndex = -1;
    repaint();

    juce::StringArray audioFiles;

    for (auto& f : files)
        if (EditHelpers::isAudioFile (juce::File (f)))
            audioFiles.add (f);

    if (! audioFiles.isEmpty() && onFilesDropped)
        onFilesDropped (audioFiles, ti, t);
}

//==============================================================================
void ArrangeCanvas::timerCallback()
{
    auto& transport = edit.getTransport();
    const float x = viewState.timeToX (transport.getPosition());

    // Défilement automatique pendant la lecture
    if (transport.isPlaying() && dragMode == DragMode::none && getWidth() > 50)
    {
        if (x > (float) getWidth() * 0.94f || x < 0.0f)
        {
            viewState.setViewStart (transport.getPosition().inSeconds() - (getWidth() * 0.04) / viewState.pixelsPerSecond);
            return;
        }
    }

    if (std::abs (x - lastPlayheadX) >= 0.5f)
    {
        repaint (juce::Rectangle<int> ((int) lastPlayheadX - 3, 0, 7, getHeight()));
        repaint (juce::Rectangle<int> ((int) x - 3, 0, 7, getHeight()));
        lastPlayheadX = x;
    }

    const bool recording = transport.isRecording();

    if ((recording && (++timerTicks % 4) == 0) || (wasRecording && ! recording))
        repaint();

    wasRecording = recording;
}

void ArrangeCanvas::changeListenerCallback (juce::ChangeBroadcaster*)
{
    repaint();
}

//==============================================================================
// ArrangeView
//==============================================================================
ArrangeView::ArrangeView (te::Edit& e, te::SelectionManager& sm)
    : edit (e), viewState (e, sm)
{
    for (auto* c : std::initializer_list<juce::Component*> { &ruler, &headers, &canvas, &hScroll, &vScroll,
                                                            &addTrackButton, &zoomInButton, &zoomOutButton, &tracksLabel })
        addAndMakeVisible (c);

    hScroll.addListener (this);
    vScroll.addListener (this);
    hScroll.setAutoHide (false);
    vScroll.setAutoHide (false);

    tracksLabel.setText ("PISTES", juce::dontSendNotification);
    tracksLabel.setFont (Theme::captionFont());
    tracksLabel.setColour (juce::Label::textColourId, Theme::textDim);

    addTrackButton.setTooltip ("Ajouter une piste audio (Cmd+T)");
    addTrackButton.setFlat (true);
    addTrackButton.onClick = [this] { if (onAddTrack) onAddTrack(); };

    zoomInButton.setTooltip ("Zoom avant (H)");
    zoomInButton.setFlat (true);
    zoomInButton.onClick = [this] { viewState.zoom (1.5, (float) canvas.getWidth() * 0.5f); };

    zoomOutButton.setTooltip ("Zoom arrière (G)"_fr);
    zoomOutButton.setFlat (true);
    zoomOutButton.onClick = [this] { viewState.zoom (1.0 / 1.5, (float) canvas.getWidth() * 0.5f); };

    headers.onDeleteTrack = [this] (te::AudioTrack& t) { if (onDeleteTrack) onDeleteTrack (t); };
    headers.onAddTrack = [this] { if (onAddTrack) onAddTrack(); };
    canvas.onAddTrack = [this] { if (onAddTrack) onAddTrack(); };

    auto tracks = EditHelpers::getTracks (edit);

    if (! tracks.isEmpty())
        viewState.selectedTrackID = tracks.getFirst()->itemID;

    headers.rebuild();
    viewState.addListener (this);
    edit.state.addListener (this);
}

ArrangeView::~ArrangeView()
{
    cancelPendingUpdate();
    edit.state.removeListener (this);
    viewState.removeListener (this);
    hScroll.removeListener (this);
    vScroll.removeListener (this);
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);

    auto r = getLocalBounds();
    g.setColour (Theme::surface2);
    g.fillRect (r.removeFromTop (30).removeFromLeft (248));
    g.setColour (Theme::border);
    g.fillRect (247, 0, 1, getHeight());
}

void ArrangeView::resized()
{
    auto r = getLocalBounds();
    const int headerW = 248, rulerH = 30, sb = 12;

    auto top = r.removeFromTop (rulerH);
    auto corner = top.removeFromLeft (headerW);
    addTrackButton.setBounds (corner.removeFromRight (36).reduced (5, 3));
    tracksLabel.setBounds (corner.withTrimmedLeft (10));
    ruler.setBounds (top.withTrimmedRight (sb).withTrimmedLeft (1));

    auto bottom = r.removeFromBottom (24);
    auto zoomArea = bottom.removeFromLeft (headerW);
    zoomInButton.setBounds (zoomArea.removeFromRight (30).reduced (3));
    zoomOutButton.setBounds (zoomArea.removeFromRight (30).reduced (3));
    hScroll.setBounds (bottom.withTrimmedRight (sb).withSizeKeepingCentre (bottom.getWidth() - sb, sb));

    headers.setBounds (r.removeFromLeft (headerW - 1));
    r.removeFromLeft (1);
    vScroll.setBounds (r.removeFromRight (sb));
    canvas.setBounds (r);

    updateScrollBars();
}

void ArrangeView::updateScrollBars()
{
    if (canvas.getWidth() <= 0)
        return;

    const juce::ScopedValueSetter<bool> svs (updatingScrollBars, true);

    const double visibleSecs = canvas.getWidth() / viewState.pixelsPerSecond;
    const double end = juce::jmax (EditHelpers::getProjectEnd (edit).inSeconds() + 30.0,
                                   viewState.viewStart + visibleSecs, 120.0);
    hScroll.setRangeLimits (0.0, end, juce::dontSendNotification);
    hScroll.setCurrentRange (viewState.viewStart, visibleSecs, juce::dontSendNotification);

    const int contentH = canvas.getContentHeight() + 120;
    vScroll.setRangeLimits (0.0, (double) juce::jmax (contentH, canvas.getHeight()), juce::dontSendNotification);
    vScroll.setCurrentRange ((double) viewState.scrollY, (double) canvas.getHeight(), juce::dontSendNotification);
}

void ArrangeView::scrollBarMoved (juce::ScrollBar* sb, double newRangeStart)
{
    if (updatingScrollBars)
        return;

    if (sb == &hScroll)
        viewState.setViewStart (newRangeStart);
    else
        viewState.setScrollY (juce::roundToInt (newRangeStart));
}

void ArrangeView::viewStateChanged()
{
    updateScrollBars();
}

void ArrangeView::zoomToFitProject()
{
    double end = EditHelpers::getProjectEnd (edit).inSeconds();

    if (end <= 0.0)
        end = 60.0;

    viewState.viewStart = 0.0;
    viewState.setPixelsPerSecond (juce::jmax (1.0, (canvas.getWidth() - 40) / (end * 1.03)), 0.0f);
}

void ArrangeView::scrollToPlayhead()
{
    const double t = edit.getTransport().getPosition().inSeconds();
    const double visible = canvas.getWidth() / viewState.pixelsPerSecond;

    if (t < viewState.viewStart || t > viewState.viewStart + visible)
        viewState.setViewStart (juce::jmax (0.0, t - visible * 0.1));
}

//==============================================================================
void ArrangeView::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&)
{
    if (te::Clip::isClipState (v) || te::TrackList::isTrack (v)
         || v.hasType (te::IDs::TEMPO) || v.hasType (te::IDs::TIMESIG))
    {
        contentChanged = true;
        triggerAsyncUpdate();
    }
}

void ArrangeView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (te::TrackList::isTrack (child))
    {
        tracksChanged = true;
        triggerAsyncUpdate();
    }
    else if (te::Clip::isClipState (child))
    {
        contentChanged = true;
        triggerAsyncUpdate();
    }
}

void ArrangeView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int)
{
    valueTreeChildAdded (child, child);
}

void ArrangeView::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int)
{
    if (parent.hasType (te::IDs::EDIT))
    {
        tracksChanged = true;
        triggerAsyncUpdate();
    }
}

void ArrangeView::handleAsyncUpdate()
{
    if (tracksChanged)
    {
        tracksChanged = false;
        headers.rebuild();
        contentChanged = true;
    }

    if (contentChanged)
    {
        contentChanged = false;
        canvas.editContentChanged();
        ruler.repaint();
        updateScrollBars();
    }
}
