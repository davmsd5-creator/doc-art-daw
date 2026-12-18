// =============================================================================
//  Les réglages de la voie, en haut de la console (touche E) : inserts à gauche, EQ au centre, envois à droite.
//  Tout est réel : ce sont les inserts et les envois de la piste sélectionnée (les mêmes que dans sa tranche).
//  Au centre : l'EQ placé dans les inserts de la piste. Il n'y a pas d'EQ intégré à chaque tranche :
//  sans EQ dans ses inserts, le bouton « Ajouter l'EQ » le place dans la première case libre.
// =============================================================================

#include "MixerView.h"
#include "Commands.h"
#include "Fx/FxEffects.h"

namespace
{
    void styleRackButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, Theme::surface3);
        b.setColour (juce::TextButton::buttonOnColourId, Theme::goldDim);
        b.setColour (juce::TextButton::textColourOffId, Theme::text);
        b.setColour (juce::TextButton::textColourOnId, Theme::text);
        b.setWantsKeyboardFocus (false);
        b.setMouseClickGrabsKeyboardFocus (false);
    }

    /** La piste sélectionnée, si elle a une tranche dans la console. */
    te::AudioTrack* selectedStripTrack (EditViewState& vs)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (vs.getSelectedItem());
        return at != nullptr && Mixer::getStripTracks (vs.edit).contains (at) ? at : nullptr;
    }

    bool isEq (te::Plugin& p)
    {
        return p.getPluginType() == FxEqPlugin::xmlTypeName || p.getPluginType() == te::EqualiserPlugin::xmlTypeName;
    }
}

ConsoleRack::ConsoleRack (EditViewState& vs) : viewState (vs)
{
    for (auto* b : { &eqPower, &eqOpen, &eqAdd })
    {
        styleRackButton (*b);
        addChildComponent (*b);
    }

    eqPower.setTooltip ("Allumer ou contourner (bypass) l'EQ de la piste"_fr);
    eqPower.onClick = [this]
    {
        if (auto* eq = findEq())
        {
            eq->edit.getUndoManager().beginNewTransaction ("Contourner l'effet");
            eq->setEnabled (! eq->isEnabled());
            refresh();
        }
    };

    eqOpen.setButtonText ("Ouvrir l'EQ");
    eqOpen.setTooltip ("Ouvrir la fenêtre de l'EQ (bandes, courbe, analyseur)"_fr);
    eqOpen.onClick = [this] { if (auto* eq = findEq()) eq->showWindowExplicitly(); };

    eqAdd.setButtonText ("Ajouter l'EQ");
    eqAdd.setTooltip ("Placer l'EQ DOC ART dans la première case libre des inserts de la piste (Cmd+Z pour annuler)"_fr);
    eqAdd.onClick = [this]
    {
        if (track == nullptr || inserts == nullptr)
            return;

        const int free = Mixer::getInserts (track->pluginList).size();

        if (free >= Mixer::numInsertSlots)
        {
            if (viewState.showMessage)
                viewState.showMessage ("Les 8 cases d'inserts sont pleines : enlève un effet d'abord."_fr);
            return;
        }

        inserts->addEffect ([] (te::Edit& e) { return e.getPluginCache().createNewPlugin (FxEqPlugin::xmlTypeName, {}); }, free);
        refresh();
    };

    viewState.addListener (this);
    rebuild();
    startTimerHz (5);
}

ConsoleRack::~ConsoleRack()
{
    stopTimer();
    viewState.removeListener (this);
}

void ConsoleRack::viewStateChanged()
{
    if (selectedStripTrack (viewState) != track.get())
        rebuild();
}

void ConsoleRack::timerCallback()
{
    if (! isShowing())
        return;

    if (selectedStripTrack (viewState) != track.get())
        rebuild();
    else
        refresh();
}

te::Plugin* ConsoleRack::findEq() const
{
    if (track == nullptr)
        return nullptr;

    for (auto* p : Mixer::getInserts (track->pluginList))
        if (isEq (*p))
            return p;

    return nullptr;
}

void ConsoleRack::rebuild()
{
    track = selectedStripTrack (viewState);
    inserts.reset();
    sends.reset();

    if (track != nullptr)
    {
        juce::ReferenceCountedObjectPtr<te::AudioTrack> t (track);
        inserts = std::make_unique<InsertList> (track->edit, [t] { return &t->pluginList; }, viewState.showMessage);
        inserts->onScanRequested = [] { if (AppCommands::manager != nullptr) AppCommands::manager->invokeDirectly (CommandIDs::showPluginScanner, true); };
        addAndMakeVisible (*inserts);

        if (Tracks::canSend (*track))
        {
            sends = std::make_unique<SendList> (*track, viewState.showMessage);
            addAndMakeVisible (*sends);
        }
    }

    refresh();
    resized();
}

void ConsoleRack::refresh()
{
    // Pendant la lecture, une courbe d'envoi bouge la barre toute seule
    if (sends != nullptr && viewState.edit.getTransport().isPlaying())
        sends->repaint();

    auto* eq = findEq();
    eqPower.setVisible (eq != nullptr);
    eqOpen.setVisible (eq != nullptr);
    eqAdd.setVisible (track != nullptr && eq == nullptr);

    if (eq != nullptr)
    {
        eqPower.setButtonText (eq->isEnabled() ? "Allumé"_fr : "Contourné"_fr);
        eqPower.setToggleState (eq->isEnabled(), juce::dontSendNotification);
    }

    if (inserts != nullptr)
        inserts->repaint();

    if (sends != nullptr)
    {
        if (sends->getHeight() != juce::jmax (1, sends->getNumRows()) * SendList::rowHeight)
            resized();     // une piste d'effet ajoutée ou supprimée

        sends->repaint();
    }

    repaint();
}

void ConsoleRack::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Theme::surface1);
    g.fillRoundedRectangle (r.toFloat(), 6.0f);
    g.setColour (Theme::border);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);

    auto title = r.removeFromTop (26).reduced (12, 0);

    if (track == nullptr)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (12.5f));
        g.drawText ("RÉGLAGES DE LA VOIE  —  clique sur une tranche : ses inserts, son EQ et ses envois s'affichent ici."_fr,
                    title, juce::Justification::centredLeft, true);
        return;
    }

    const auto colour = EditHelpers::getTrackColour (*track);
    g.setColour (colour);
    g.fillRoundedRectangle (title.removeFromLeft (4).reduced (0, 6).toFloat(), 2.0f);
    title.removeFromLeft (8);
    g.setColour (Theme::text);
    g.setFont (Theme::font (13.5f, true));
    g.drawText (track->getName(), title.removeFromLeft (240), juce::Justification::centredLeft, true);
    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText ("RÉGLAGES DE LA VOIE (E)"_fr, title, juce::Justification::centredRight, false);

    g.setFont (Theme::captionFont());
    g.drawText ("INSERTS  (glisser = ordre)", insertArea.withHeight (14).translated (0, -15), juce::Justification::centredLeft, false);
    g.drawText ("EQ", eqArea.withHeight (14).translated (0, -15), juce::Justification::centredLeft, false);
    g.drawText ("ENVOIS", sendArea.withHeight (14).translated (0, -15), juce::Justification::centredLeft, false);

    // Séparations des trois colonnes
    g.setColour (Theme::border);
    g.fillRect (eqArea.getX() - 10, eqArea.getY() - 14, 1, eqArea.getHeight() + 14);
    g.fillRect (sendArea.getX() - 10, sendArea.getY() - 14, 1, sendArea.getHeight() + 14);

    // L'EQ : le vrai, dans les inserts de la piste
    auto e = eqArea;
    e.removeFromBottom (30);

    if (auto* eq = findEq())
    {
        const int slot = Mixer::getInserts (track->pluginList).indexOf (eq);
        g.setColour (eq->isEnabled() ? Theme::text : Theme::textFaint);
        g.setFont (Theme::font (14.0f, true));
        g.drawText (EditHelpers::getPluginDisplayName (*eq), e.removeFromTop (24), juce::Justification::centredLeft, true);
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (11.5f));
        g.drawFittedText ("Dans l'insert " + juce::String (slot + 1) + (eq->isEnabled() ? " : il agit sur le son."_fr
                                                                                       : " : contourné, le son passe sans lui."_fr),
                          e.removeFromTop (34), juce::Justification::topLeft, 2);
    }
    else
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (11.5f));
        g.drawFittedText ("Pas d'EQ sur cette piste. L'EQ se place dans un insert : « Ajouter l'EQ » le met dans la première case libre."_fr,
                          e.removeFromTop (60), juce::Justification::topLeft, 3);
    }

    if (sends == nullptr)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (11.5f));
        g.drawFittedText ("Cette piste n'a pas d'envois (une piste d'effet ne s'envoie pas à elle-même)."_fr, sendArea.withHeight (40),
                          juce::Justification::topLeft, 2);
    }
}

void ConsoleRack::resized()
{
    auto r = getLocalBounds().reduced (12, 0);
    r.removeFromTop (26 + 16);
    r.removeFromBottom (10);

    const int w = r.getWidth();
    insertArea = r.removeFromLeft (juce::jmax (180, w * 32 / 100));
    r.removeFromLeft (20);
    sendArea = r.removeFromRight (juce::jmax (220, w * 38 / 100));
    r.removeFromRight (20);
    eqArea = r;

    if (inserts != nullptr)
        inserts->setBounds (insertArea.withHeight (juce::jmin (insertArea.getHeight(), Mixer::numInsertSlots * 18)));

    if (sends != nullptr)
        sends->setBounds (sendArea.withHeight (juce::jmax (1, sends->getNumRows()) * SendList::rowHeight));

    auto buttons = eqArea.withTrimmedTop (eqArea.getHeight() - 26);
    eqAdd.setBounds (buttons.withWidth (juce::jmin (160, buttons.getWidth())));
    eqPower.setBounds (buttons.removeFromLeft (juce::jmin (100, buttons.getWidth() / 2)).reduced (0, 0));
    buttons.removeFromLeft (6);
    eqOpen.setBounds (buttons.withWidth (juce::jmin (120, buttons.getWidth())));
}
