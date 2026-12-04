#include "MixerView.h"

static constexpr int stripWidth = 94;

//==============================================================================
// LevelMeter
//==============================================================================
LevelMeter::LevelMeter()
{
    startTimerHz (30);
    setTooltip ("Vumètre (clic : remettre à zéro l'indicateur de saturation)"_fr);
}

LevelMeter::~LevelMeter()
{
    detach();
}

void LevelMeter::attachTo (te::LevelMeasurer* m)
{
    detach();

    if (m != nullptr)
    {
        measurer = m;
        m->addClient (client);
    }
}

void LevelMeter::detach()
{
    if (auto m = measurer.get())
        m->removeClient (client);

    measurer = nullptr;
}

void LevelMeter::timerCallback()
{
    if (measurerProvider)
    {
        auto current = measurerProvider();

        if (current != measurer.get())
            attachTo (current);
    }

    const bool hasSource = measurer.get() != nullptr;
    const int numUsed = hasSource ? client.getNumChannelsUsed() : 0;
    bool changed = false;

    for (int ch = 0; ch < 2; ++ch)
    {
        float db = -100.0f;

        if (hasSource && numUsed > 0)
            db = client.getAndClearAudioLevel (numUsed == 1 ? 0 : ch).dB;

        // Descente progressive du vumètre
        const float fallen = levels[ch] - 1.4f;
        const float newLevel = juce::jmax (db, fallen, -100.0f);

        if (std::abs (newLevel - levels[ch]) > 0.05f)
        {
            levels[ch] = newLevel;
            changed = true;
        }

        if (db >= peaks[ch])
        {
            peaks[ch] = db;
            peakHold[ch] = 45;
            changed = true;
        }
        else if (--peakHold[ch] <= 0 && peaks[ch] > -100.0f)
        {
            peaks[ch] = juce::jmax (-100.0f, peaks[ch] - 1.0f);
            changed = true;
        }

        if (db > 0.0f && ! clipped)
        {
            clipped = true;
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto clipArea = r.removeFromTop (5.0f);

    g.setColour (clipped ? Theme::meterRed : Theme::surface3);
    g.fillRoundedRectangle (clipArea.reduced (0.5f, 0.0f), 1.5f);
    r.removeFromTop (2.0f);

    const float gap = 2.0f;
    const float barW = (r.getWidth() - gap) / 2.0f;

    for (int ch = 0; ch < 2; ++ch)
    {
        auto bar = juce::Rectangle<float> (r.getX() + (float) ch * (barW + gap), r.getY(), barW, r.getHeight());
        g.setColour (Theme::bg);
        g.fillRoundedRectangle (bar, 1.5f);

        const float pos = dbToPos (levels[ch]);

        if (pos > 0.0f)
        {
            auto filled = bar.withTop (bar.getBottom() - bar.getHeight() * pos);
            juce::ColourGradient grad (Theme::meterRed, bar.getX(), bar.getY(),
                                       Theme::meterGreen, bar.getX(), bar.getBottom(), false);
            grad.addColour (1.0 - dbToPos (0.0f), Theme::meterRed);
            grad.addColour (1.0 - dbToPos (-6.0f), Theme::meterYellow);
            grad.addColour (1.0 - dbToPos (-18.0f), Theme::meterGreen);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (filled, 1.5f);
        }

        if (peaks[ch] > -60.0f)
        {
            const float py = bar.getBottom() - bar.getHeight() * dbToPos (peaks[ch]);
            g.setColour (peaks[ch] > 0.0f ? Theme::meterRed : Theme::text.withAlpha (0.8f));
            g.fillRect (bar.getX(), py, bar.getWidth(), 1.5f);
        }
    }

    // repère 0 dB
    const float zeroY = r.getBottom() - r.getHeight() * dbToPos (0.0f);
    g.setColour (Theme::textDim.withAlpha (0.5f));
    g.fillRect (r.getX(), zeroY, r.getWidth(), 1.0f);
}

void LevelMeter::mouseDown (const juce::MouseEvent&)
{
    clipped = false;
    peaks[0] = peaks[1] = -100.0f;
    repaint();
}

//==============================================================================
// PluginSlot
//==============================================================================
PluginSlot::PluginSlot (te::Plugin* p, int slotIndex)
    : plugin (p), index (slotIndex)
{
    setTooltip (plugin != nullptr ? "Clic : ouvrir " + EditHelpers::getPluginDisplayName (*plugin) + "   -   clic droit : options"
                                  : "Ajouter un effet (insert)");
}

void PluginSlot::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f, 1.0f);
    const bool over = isMouseOver();

    if (plugin != nullptr)
    {
        const bool enabled = plugin->isEnabled();
        g.setColour (enabled ? (over ? Theme::surface4 : Theme::surface3) : Theme::surface2);
        g.fillRoundedRectangle (r, 3.0f);

        g.setColour (enabled ? Theme::gold : Theme::textFaint);
        g.fillRoundedRectangle (r.withWidth (3.0f), 1.5f);

        g.setColour (enabled ? Theme::text : Theme::textFaint);
        g.setFont (Theme::font (11.5f, enabled));
        g.drawText (EditHelpers::getPluginDisplayName (*plugin), r.withTrimmedLeft (7.0f).withTrimmedRight (3.0f),
                    juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (over ? Theme::surface3 : Theme::surface1);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        g.setColour (over ? Theme::gold : Theme::textFaint);
        g.setFont (Theme::font (12.0f, true));
        g.drawText ("+", r, juce::Justification::centred, false);
    }
}

void PluginSlot::mouseDown (const juce::MouseEvent& e)
{
    if (plugin == nullptr)
    {
        if (onAddRequested)
            onAddRequested (index);

        return;
    }

    if (e.mods.isPopupMenu())
    {
        if (onMenuRequested)
            onMenuRequested (*plugin);

        return;
    }

    plugin->showWindowExplicitly();
}

//==============================================================================
// ChannelStrip
//==============================================================================
ChannelStrip::ChannelStrip (EditViewState& vs, te::AudioTrack& t)
    : viewState (vs), edit (t.edit), track (&t), isMaster (false)
{
    volumePlugin = t.getVolumePlugin();
    meterPlugin = t.getLevelMeterPlugin();
    initialise();

    if (auto* lm = dynamic_cast<te::LevelMeterPlugin*> (meterPlugin.get()))
        meter.attachTo (&lm->measurer);
}

ChannelStrip::ChannelStrip (EditViewState& vs, te::Edit& e)
    : viewState (vs), edit (e), isMaster (true)
{
    volumePlugin = edit.getMasterVolumePlugin();
    initialise();

    meter.measurerProvider = [&ed = edit]() -> te::LevelMeasurer*
    {
        if (auto epc = ed.getCurrentPlaybackContext())
            return &epc->masterLevels;

        return nullptr;
    };
}

ChannelStrip::~ChannelStrip()
{
    meter.detach();
}

void ChannelStrip::initialise()
{
    fader.setSliderStyle (juce::Slider::LinearVertical);
    fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    fader.setRange (-60.0, 6.0, 0.1);
    fader.setSkewFactorFromMidPoint (-12.0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.setWantsKeyboardFocus (false);
    fader.setTooltip ("Volume (double-clic : 0 dB)");
    fader.onDragStart = [this] { edit.getUndoManager().beginNewTransaction ("Volume"); };
    fader.onValueChange = [this]
    {
        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (volumePlugin.get()))
            vp->setVolumeDb (fader.getValue() <= -59.9 ? -100.0f : (float) fader.getValue());

        updateFromModel();
    };
    addAndMakeVisible (fader);

    panKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    panKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    panKnob.setRange (-1.0, 1.0, 0.01);
    panKnob.setDoubleClickReturnValue (true, 0.0);
    panKnob.setWantsKeyboardFocus (false);
    panKnob.setTooltip ("Panoramique gauche / droite (double-clic : centre)");
    panKnob.onDragStart = [this] { edit.getUndoManager().beginNewTransaction ("Panoramique"); };
    panKnob.onValueChange = [this]
    {
        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (volumePlugin.get()))
            vp->setPan ((float) panKnob.getValue());

        updateFromModel();
    };
    addAndMakeVisible (panKnob);

    for (auto* l : { &dbLabel, &panLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setFont (Theme::font (11.5f, true));
        l->setColour (juce::Label::textColourId, Theme::textDim);
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (l);
    }

    addAndMakeVisible (meter);

    if (! isMaster)
    {
        muteButton.setTooltip ("Muet");
        muteButton.onClick = [this]
        {
            edit.getUndoManager().beginNewTransaction ("Muet");
            track->setMute (! track->isMuted (false));
            updateFromModel();
        };

        soloButton.setTooltip ("Solo");
        soloButton.onClick = [this]
        {
            edit.getUndoManager().beginNewTransaction ("Solo");
            track->setSolo (! track->isSolo (false));
            updateFromModel();
        };

        armButton.setIcon (Icons::record());
        armButton.setTooltip ("Armer pour l'enregistrement");
        armButton.onClick = [this]
        {
            EditHelpers::setArmed (*track, ! EditHelpers::isArmed (*track));
            updateFromModel();
        };

        addAndMakeVisible (muteButton);
        addAndMakeVisible (soloButton);
        addAndMakeVisible (armButton);
    }

    overflowButton.setWantsKeyboardFocus (false);
    overflowButton.setMouseClickGrabsKeyboardFocus (false);
    overflowButton.setColour (juce::TextButton::buttonColourId, Theme::surface3);
    overflowButton.setColour (juce::TextButton::textColourOffId, Theme::gold);
    overflowButton.setTooltip ("Voir tous les effets de cette tranche");
    overflowButton.onClick = [this] { showAllInsertsMenu(); };
    addChildComponent (overflowButton);

    rebuildSlots();
    updateFromModel();
    startTimerHz (10);
}

te::PluginList* ChannelStrip::getPluginList() const
{
    if (isMaster)
        return &edit.getMasterPluginList();

    return track != nullptr ? &track->pluginList : nullptr;
}

void ChannelStrip::rebuildSlots()
{
    slots.clear();
    lastInserts.clear();
    lastEnabled.clear();

    auto* list = getPluginList();

    if (list == nullptr)
        return;

    auto inserts = EditHelpers::getInsertPlugins (*list);
    lastInserts = inserts;

    for (auto p : inserts)
        lastEnabled.add (p->isEnabled());

    const int maxSlots = isMaster ? 4 : 8;
    const int numSlots = juce::jmin (maxSlots, inserts.size() + 1);

    for (int i = 0; i < numSlots; ++i)
    {
        auto* slot = slots.add (new PluginSlot (i < inserts.size() ? inserts[i] : nullptr, i));
        slot->onAddRequested = [this] (int index) { showAddPluginMenu (index); };
        slot->onMenuRequested = [this] (te::Plugin& p) { showPluginMenu (p); };
        addAndMakeVisible (slot);
    }

    resized();
}

void ChannelStrip::updateFromModel()
{
    if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (volumePlugin.get()))
    {
        const double db = juce::jmax (-60.0, (double) vp->getVolumeDb());

        if (! fader.isMouseButtonDown())
            fader.setValue (db, juce::dontSendNotification);

        if (! panKnob.isMouseButtonDown())
            panKnob.setValue (vp->getPan(), juce::dontSendNotification);

        dbLabel.setText (db <= -59.9 ? juce::String ("-inf") : juce::String (db, 1), juce::dontSendNotification);

        const float pan = vp->getPan();
        const int panPct = juce::roundToInt (std::abs (pan) * 100.0f);
        panLabel.setText (panPct == 0 ? juce::String ("C") : (pan < 0 ? "G" : "D") + juce::String (panPct),
                          juce::dontSendNotification);
    }

    if (! isMaster && track != nullptr)
    {
        muteButton.setToggleState (track->isMuted (false), juce::dontSendNotification);
        soloButton.setToggleState (track->isSolo (false), juce::dontSendNotification);
        armButton.setToggleState (EditHelpers::isArmed (*track), juce::dontSendNotification);
    }
}

void ChannelStrip::timerCallback()
{
    if (! isMaster && te::findAudioTrackForID (edit, track->itemID) == nullptr)
        return;

    updateFromModel();

    if (auto* list = getPluginList())
    {
        auto inserts = EditHelpers::getInsertPlugins (*list);
        juce::Array<bool> enabled;

        for (auto p : inserts)
            enabled.add (p->isEnabled());

        if (inserts != lastInserts)
            rebuildSlots();
        else if (enabled != lastEnabled)
        {
            lastEnabled = enabled;

            for (auto* s : slots)
                s->repaint();
        }
    }

    repaint (getLocalBounds().removeFromBottom (26));
}

void ChannelStrip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    const bool selected = ! isMaster && track != nullptr && viewState.selectedTrackID == track->itemID;

    g.setColour (isMaster ? Theme::surface2 : (selected ? Theme::surface3 : Theme::surface2));
    g.fillRect (r.reduced (1, 0));

    // Nom en bas, sur la couleur de la piste
    auto nameArea = r.removeFromBottom (26).reduced (3, 3);
    const auto colour = isMaster ? Theme::gold : EditHelpers::getTrackColour (*track);
    g.setColour (colour.withAlpha (selected || isMaster ? 0.95f : 0.7f));
    g.fillRoundedRectangle (nameArea.toFloat(), 3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.88f));
    g.setFont (Theme::font (12.0f, true));
    g.drawFittedText (isMaster ? juce::String ("MASTER") : track->getName(), nameArea.reduced (4, 0),
                      juce::Justification::centred, 1, 0.7f);

    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText ("INSERTS", getLocalBounds().removeFromTop (18).reduced (6, 0), juce::Justification::centredLeft, false);

    g.setColour (Theme::bg);
    g.fillRect (getWidth() - 1, 0, 1, getHeight());
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().reduced (6, 0);
    r.removeFromTop (18);

    // Les emplacements d'effets prennent la place qu'il faut, le fader garde au moins 110 pixels
    const int slotH = 20;
    const int fixedBelow = 40 + 6 + 26 + (isMaster ? 0 : 26) + 18 + 4 + 110;
    const int maxVisible = juce::jmax (1, (r.getHeight() - fixedBelow) / slotH);
    const bool overflow = slots.size() > maxVisible;
    const int numVisible = overflow ? maxVisible - 1 : slots.size();
    auto slotArea = r.removeFromTop (slotH * juce::jmax (1, maxVisible > slots.size() ? slots.size() : maxVisible));

    for (int i = 0; i < slots.size(); ++i)
    {
        slots[i]->setVisible (i < numVisible);

        if (i < numVisible)
            slots[i]->setBounds (slotArea.removeFromTop (slotH));
    }

    // Trop d'effets pour la hauteur : un bouton donne accès à tous
    overflowButton.setVisible (overflow);

    if (overflow)
    {
        overflowButton.setButtonText ("Tous les effets (" + juce::String (lastInserts.size()) + ")");
        overflowButton.setBounds (slotArea.removeFromTop (slotH).reduced (0, 1));
    }

    r.removeFromTop (6);
    auto panArea = r.removeFromTop (40);
    panKnob.setBounds (panArea.removeFromLeft (40));
    panLabel.setBounds (panArea);

    r.removeFromBottom (26);   // nom

    if (! isMaster)
    {
        auto buttons = r.removeFromBottom (26).reduced (0, 3);
        const int bw = (buttons.getWidth() - 6) / 3;
        muteButton.setBounds (buttons.removeFromLeft (bw));
        buttons.removeFromLeft (3);
        soloButton.setBounds (buttons.removeFromLeft (bw));
        buttons.removeFromLeft (3);
        armButton.setBounds (buttons);
    }

    dbLabel.setBounds (r.removeFromBottom (18));
    r.removeFromBottom (4);

    auto faderArea = r;
    meter.setBounds (faderArea.removeFromRight (16).withTrimmedBottom (4));
    faderArea.removeFromRight (6);
    fader.setBounds (faderArea);
}

void ChannelStrip::mouseDown (const juce::MouseEvent&)
{
    if (! isMaster && track != nullptr)
    {
        viewState.setSelectedTrack (track.get());
        viewState.selectionManager.selectOnly (track.get());
        repaint();
    }
}

void ChannelStrip::showAddPluginMenu (int slotIndex)
{
    juce::PopupMenu m;
    auto sp = juce::Component::SafePointer<ChannelStrip> (this);

    EditHelpers::addPluginItemsToMenu (m, edit.engine,
        [sp, slotIndex] (std::function<te::Plugin::Ptr (te::Edit&)> create)
        {
            if (sp == nullptr)
                return;

            auto* list = sp->getPluginList();

            if (list == nullptr)
                return;

            sp->edit.getUndoManager().beginNewTransaction ("Ajouter un effet");

            if (auto plugin = create (sp->edit))
            {
                EditHelpers::insertPlugin (*list, plugin, slotIndex);
                plugin->showWindowExplicitly();
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Plugin",
                                                        "Ce plugin n'a pas pu être chargé."_fr);
            }

            sp->rebuildSlots();
        },
        [sp] { if (sp != nullptr && sp->onShowPluginManager) sp->onShowPluginManager(); });

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void ChannelStrip::showAllInsertsMenu()
{
    juce::PopupMenu m;
    auto sp = juce::Component::SafePointer<ChannelStrip> (this);

    if (auto* list = getPluginList())
    {
        auto inserts = EditHelpers::getInsertPlugins (*list);

        for (int i = 0; i < inserts.size(); ++i)
        {
            te::Plugin::Ptr plugin (inserts[i]);
            juce::PopupMenu sub;
            sub.addItem ("Ouvrir la fenêtre"_fr, [plugin] { plugin->showWindowExplicitly(); });
            sub.addItem (plugin->isEnabled() ? "Désactiver (bypass)"_fr : juce::String ("Activer"), [plugin]
            {
                plugin->edit.getUndoManager().beginNewTransaction ("Bypass");
                plugin->setEnabled (! plugin->isEnabled());
            });
            sub.addItem ("Supprimer l'effet", [plugin, sp]
            {
                plugin->edit.getUndoManager().beginNewTransaction ("Supprimer l'effet");

                if (plugin->windowState != nullptr)
                    plugin->windowState->closeWindowExplicitly();

                plugin->deleteFromParent();

                if (sp != nullptr)
                    sp->rebuildSlots();
            });

            m.addSubMenu (juce::String (i + 1) + ". " + EditHelpers::getPluginDisplayName (*plugin)
                            + (plugin->isEnabled() ? juce::String() : juce::String (" (bypass)")), sub);
        }

        m.addSeparator();
        m.addItem ("Ajouter un effet...", [sp, n = inserts.size()] { if (sp != nullptr) sp->showAddPluginMenu (n); });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&overflowButton));
}

void ChannelStrip::showPluginMenu (te::Plugin& p)
{
    juce::PopupMenu m;
    te::Plugin::Ptr plugin (&p);
    auto sp = juce::Component::SafePointer<ChannelStrip> (this);

    m.addItem ("Ouvrir la fenêtre"_fr, [plugin] { plugin->showWindowExplicitly(); });
    m.addItem (plugin->isEnabled() ? "Désactiver (bypass)"_fr : "Activer", [plugin, sp]
    {
        plugin->edit.getUndoManager().beginNewTransaction ("Bypass");
        plugin->setEnabled (! plugin->isEnabled());

        if (sp != nullptr)
            sp->repaint();
    });

    m.addSeparator();
    m.addItem ("Supprimer l'effet", [plugin, sp]
    {
        plugin->edit.getUndoManager().beginNewTransaction ("Supprimer l'effet");

        if (plugin->windowState != nullptr)
            plugin->windowState->closeWindowExplicitly();

        plugin->deleteFromParent();

        if (sp != nullptr)
            sp->rebuildSlots();
    });

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

//==============================================================================
// MixerView
//==============================================================================
MixerView::MixerView (te::Edit& e, EditViewState& vs)
    : edit (e), viewState (vs)
{
    viewport.setViewedComponent (&stripsHolder, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);

    titleLabel.setText ("CONSOLE DE MIXAGE", juce::dontSendNotification);
    titleLabel.setFont (Theme::captionFont());
    titleLabel.setColour (juce::Label::textColourId, Theme::textDim);
    addAndMakeVisible (titleLabel);

    masterStrip = std::make_unique<ChannelStrip> (viewState, edit);
    masterStrip->onShowPluginManager = [this] { if (onShowPluginManager) onShowPluginManager(); };
    addAndMakeVisible (*masterStrip);

    rebuild();
    edit.state.addListener (this);
}

MixerView::~MixerView()
{
    cancelPendingUpdate();
    edit.state.removeListener (this);
}

void MixerView::rebuild()
{
    strips.clear();

    for (auto t : EditHelpers::getTracks (edit))
    {
        auto* s = strips.add (new ChannelStrip (viewState, *t));
        s->onShowPluginManager = [this] { if (onShowPluginManager) onShowPluginManager(); };
        stripsHolder.addAndMakeVisible (s);
    }

    resized();
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);
    g.setColour (Theme::border);
    g.fillRect (0, 0, getWidth(), 1);

    if (strips.isEmpty())
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (14.0f));
        g.drawText ("Aucune piste pour l'instant", viewport.getBounds(), juce::Justification::centred, false);
    }
}

void MixerView::resized()
{
    auto r = getLocalBounds().withTrimmedTop (1);
    titleLabel.setBounds (r.removeFromTop (20).withTrimmedLeft (10));

    masterStrip->setBounds (r.removeFromRight (stripWidth + 10).withTrimmedLeft (10));
    viewport.setBounds (r);

    const int h = juce::jmax (100, r.getHeight() - viewport.getScrollBarThickness());
    stripsHolder.setSize (juce::jmax (r.getWidth(), strips.size() * stripWidth), h);

    int x = 0;

    for (auto* s : strips)
    {
        s->setBounds (x, 0, stripWidth, h);
        x += stripWidth;
    }
}

void MixerView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (te::TrackList::isTrack (child))
        triggerAsyncUpdate();
}

void MixerView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int)
{
    if (te::TrackList::isTrack (child))
        triggerAsyncUpdate();
}

void MixerView::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int)
{
    if (parent.hasType (te::IDs::EDIT))
        triggerAsyncUpdate();
}
