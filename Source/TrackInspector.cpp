#include "TrackInspector.h"
#include "Automation.h"
#include "Commands.h"
#include "Tracks.h"

namespace
{
    constexpr int stripMinHeight = 600;

    /** La piste ou le dossier sélectionné, s'il est dans la liste des pistes (pas les pistes cachées du moteur). */
    te::Track* shownSelection (EditViewState& vs)
    {
        auto* t = vs.getSelectedItem();
        return t != nullptr && (dynamic_cast<te::AudioTrack*> (t) != nullptr || Tracks::isFolder (*t)) ? t : nullptr;
    }

    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, Theme::surface3);
        b.setColour (juce::TextButton::buttonOnColourId, Theme::goldDim);
        b.setColour (juce::TextButton::textColourOffId, Theme::text);
        b.setColour (juce::TextButton::textColourOnId, Theme::text);
        b.setWantsKeyboardFocus (false);
        b.setMouseClickGrabsKeyboardFocus (false);
    }
}

TrackInspector::TrackInspector (EditViewState& vs) : viewState (vs)
{
    nameLabel.setFont (Theme::font (15.0f, true));
    nameLabel.setColour (juce::Label::textColourId, Theme::text);
    nameLabel.setColour (juce::TextEditor::backgroundColourId, Theme::surface2);
    nameLabel.setEditable (false, true, false);
    nameLabel.setTooltip ("Double-clic pour renommer la piste");
    nameLabel.onTextChange = [this] { rename (nameLabel.getText()); };
    addAndMakeVisible (nameLabel);

    colourButton.setTooltip ("La couleur de la piste");
    colourButton.onClick = [this] { showColourMenu(); };

    readButton.setButtonText ("Lire");
    readButton.setTooltip ("Lire l'automation de toutes les pistes (éteint : les courbes sont ignorées)"_fr);
    readButton.onClick = [this]
    {
        if (track != nullptr)
        {
            Automation::setReading (track->edit, ! Automation::isReading (track->edit));
            refresh();
        }
    };

    curvesButton.setButtonText ("Courbes");
    curvesButton.setTooltip ("Afficher les courbes d'automation de la piste sous ses clips"_fr);
    curvesButton.onClick = [this]
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            setCurvesShown (! Automation::isShown (*at));
    };

    presetButton.setButtonText ("Préréglages de piste..."_fr);
    presetButton.setTooltip ("Charger ou enregistrer une chaîne d'effets pour cette piste (chaînes d'usine et les tiennes)"_fr);
    presetButton.onClick = [this] { showPresetMenu(); };

    for (auto* b : { &colourButton, &readButton, &curvesButton, &presetButton })
    {
        styleButton (*b);
        addAndMakeVisible (*b);
    }

    automationBox.setTooltip ("Mode d'automation de la piste : Lecture, Touch, Latch ou Écriture"_fr);
    automationBox.setColour (juce::ComboBox::backgroundColourId, Theme::surface3);
    automationBox.setColour (juce::ComboBox::textColourId, Theme::text);
    automationBox.setColour (juce::ComboBox::outlineColourId, Theme::border);
    automationBox.setWantsKeyboardFocus (false);

    for (int i = 0; i < (int) Automation::getModes().size(); ++i)
        automationBox.addItem (Automation::getModeName (Automation::getModes()[(size_t) i]), i + 1);

    automationBox.onChange = [this]
    {
        const int i = automationBox.getSelectedId() - 1;

        if (juce::isPositiveAndBelow (i, (int) Automation::getModes().size()))
            setAutomationMode (Automation::getModes()[(size_t) i]);
    };
    addAndMakeVisible (automationBox);

    folderMute.setTooltip ("Couper le dossier (M)");
    folderSolo.setTooltip ("Écouter le dossier seul (S)"_fr);
    folderMute.onClick = [this] { if (track != nullptr) track->setMute (! track->isMuted (false)); refresh(); };
    folderSolo.onClick = [this] { if (track != nullptr) track->setSolo (! track->isSolo (false)); refresh(); };
    addChildComponent (folderMute);
    addChildComponent (folderSolo);

    stripViewport.setScrollBarsShown (true, false);
    stripViewport.setScrollBarThickness (8);
    addAndMakeVisible (stripViewport);

    viewState.addListener (this);
    rebuild();
    startTimerHz (5);
}

TrackInspector::~TrackInspector()
{
    stopTimer();
    viewState.removeListener (this);
    stripViewport.setViewedComponent (nullptr, false);
    strip.reset();
}

void TrackInspector::viewStateChanged()
{
    if (shownSelection (viewState) != track.get())
        rebuild();
}

void TrackInspector::timerCallback()
{
    // La piste supprimée (ou annulée) : l'inspecteur se vide ; sinon ses réglages sont remis à jour
    if (shownSelection (viewState) != track.get())
        rebuild();
    else
        refresh();
}

void TrackInspector::rebuild()
{
    track = shownSelection (viewState);
    stripViewport.setViewedComponent (nullptr, false);
    strip.reset();

    if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
    {
        strip = std::make_unique<ChannelStrip> (viewState, *at);
        strip->setShowsName (false);
        strip->onScanRequested = [] { if (AppCommands::manager != nullptr) AppCommands::manager->invokeDirectly (CommandIDs::showPluginScanner, true); };
        stripViewport.setViewedComponent (strip.get(), false);
    }

    const bool has = track != nullptr;
    const bool folder = has && strip == nullptr;

    for (juce::Component* c : { (juce::Component*) &nameLabel, (juce::Component*) &colourButton, (juce::Component*) &automationBox,
                                (juce::Component*) &readButton })
        c->setVisible (has);

    curvesButton.setVisible (has && ! folder);
    presetButton.setVisible (has && ! folder);
    folderMute.setVisible (folder);
    folderSolo.setVisible (folder);

    refresh();
    resized();
    repaint();
}

void TrackInspector::refresh()
{
    if (track == nullptr)
        return;

    if (! nameLabel.isBeingEdited() && nameLabel.getText() != track->getName())
        nameLabel.setText (track->getName(), juce::dontSendNotification);

    const auto colour = EditHelpers::getTrackColour (*track);
    colourButton.setColour (juce::TextButton::buttonColourId, colour);
    colourButton.setColour (juce::TextButton::textColourOffId, colour.contrasting (0.8f));

    const auto names = Theme::trackColourNames();
    juce::String colourName = "Couleur";

    for (int i = 0; i < names.size(); ++i)
        if (Theme::trackColour (i) == Tracks::getColour (*track))
            colourName = names[i];

    if (colourButton.getButtonText() != colourName)
        colourButton.setButtonText (colourName);

    const auto modes = Automation::getModes();
    const auto mode = Automation::getMode (*track);

    for (int i = 0; i < (int) modes.size(); ++i)
        if (modes[(size_t) i] == mode && automationBox.getSelectedId() != i + 1)
            automationBox.setSelectedId (i + 1, juce::dontSendNotification);

    readButton.setToggleState (Automation::isReading (track->edit), juce::dontSendNotification);

    if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
        curvesButton.setToggleState (Automation::isShown (*at), juce::dontSendNotification);

    folderMute.setToggleState (track->isMuted (false), juce::dontSendNotification);
    folderSolo.setToggleState (track->isSolo (false), juce::dontSendNotification);
    repaint (headerArea);
}

//==============================================================================
void TrackInspector::rename (const juce::String& newName)
{
    if (track == nullptr || newName.trim().isEmpty() || newName.trim() == track->getName())
    {
        refresh();
        return;
    }

    track->edit.getUndoManager().beginNewTransaction ("Renommer la piste");
    Tracks::rename (*track, newName.trim());
    refresh();
}

void TrackInspector::showColourMenu()
{
    if (track == nullptr)
        return;

    juce::PopupMenu m;
    const auto names = Theme::trackColourNames();
    const auto current = Tracks::getColour (*track);

    for (int i = 0; i < names.size(); ++i)
    {
        const auto c = Theme::trackColour (i);
        m.addItem (juce::PopupMenu::Item (names[i]).setColour (c).setTicked (current == c)
                     .setAction ([sp = juce::Component::SafePointer<TrackInspector> (this), c] { if (sp != nullptr) sp->setColour (c); }));
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&colourButton));
}

void TrackInspector::setColour (juce::Colour c)
{
    if (track == nullptr)
        return;

    track->edit.getUndoManager().beginNewTransaction ("Couleur de la piste");
    Tracks::setColour (*track, c);
    refresh();
}

void TrackInspector::showPresetMenu()
{
    if (strip == nullptr)
        return;

    juce::PopupMenu m;
    strip->getInserts().addChainItems (m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetButton));
}

void TrackInspector::setAutomationMode (te::AutomationMode mode)
{
    if (track == nullptr || Automation::getMode (*track) == mode)
        return;

    Automation::setMode (*track, mode);
    refresh();
}

void TrackInspector::setCurvesShown (bool shown)
{
    if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
    {
        Automation::setShown (*at, shown);
        viewState.notify();
        refresh();
    }
}

//==============================================================================
void TrackInspector::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);
    g.setColour (Theme::border);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());

    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText ("INSPECTEUR  (Alt+I)", 12, 6, getWidth() - 24, 14, juce::Justification::centredLeft, false);

    if (track == nullptr)
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.5f));
        g.drawFittedText ("Clique sur une piste : ses réglages s'affichent ici."_fr, getLocalBounds().reduced (16).withTrimmedTop (30).removeFromTop (60),
                          juce::Justification::topLeft, 3);
        return;
    }

    // La bande de couleur et le rôle de la piste
    g.setColour (EditHelpers::getTrackColour (*track));
    g.fillRoundedRectangle (headerArea.removeFromLeft (4).toFloat(), 2.0f);

    if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::captionFont());
        g.drawText (VocalSession::getRoleLabel (VocalSession::getRole (*at)), nameLabel.getBounds().translated (0, 22).withHeight (14),
                    juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::captionFont());
        g.drawText ("DOSSIER", nameLabel.getBounds().translated (0, 22).withHeight (14), juce::Justification::centredLeft, true);
    }

    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText ("AUTOMATION", automationBox.getBounds().translated (0, -15).withHeight (13), juce::Justification::centredLeft, false);
}

void TrackInspector::resized()
{
    auto r = getLocalBounds().reduced (10, 0).withTrimmedRight (1);
    r.removeFromTop (24);

    auto header = r.removeFromTop (44);
    headerArea = header.withWidth (4).translated (-6, 0);
    nameLabel.setBounds (header.removeFromTop (24).withTrimmedRight (0).translated (-4, 0));
    header.removeFromTop (2);
    colourButton.setBounds (header.removeFromRight (82).withHeight (18));

    r.removeFromTop (20);
    auto row = r.removeFromTop (24);
    readButton.setBounds (row.removeFromRight (48));
    row.removeFromRight (4);
    automationBox.setBounds (row);
    r.removeFromTop (6);

    row = r.removeFromTop (24);

    if (strip != nullptr)
    {
        curvesButton.setBounds (row.removeFromLeft (row.getWidth() / 2 - 2));
        row.removeFromLeft (4);
        r.removeFromTop (6);
        presetButton.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);
    }
    else
    {
        folderMute.setBounds (row.removeFromLeft (40));
        row.removeFromLeft (4);
        folderSolo.setBounds (row.removeFromLeft (40));
    }

    stripViewport.setBounds (getLocalBounds().withTop (r.getY()).reduced (4, 0).withTrimmedBottom (4).withTrimmedRight (1));

    if (strip != nullptr)
    {
        const int w = stripViewport.getWidth() - (stripViewport.getHeight() < stripMinHeight ? stripViewport.getScrollBarThickness() : 0);
        strip->setSize (w, juce::jmax (stripViewport.getHeight(), stripMinHeight));
    }
}
