#pragma once

#include "Tracks.h"

//==============================================================================
/** Le choix de la couleur des nouvelles pistes : « Auto » ou une des couleurs du studio. */
class TrackColourChoice  : public juce::Component,
                           public juce::SettableTooltipClient
{
public:
    TrackColourChoice()
    {
        setTooltip ("Couleur des nouvelles pistes (Auto : une couleur différente pour chacune)"_fr);
    }

    juce::Colour getSelectedColour() const     { return selected; }

    void setSelectedColour (juce::Colour c)
    {
        selected = c;
        repaint();
    }

    std::function<void()> onChange;

    void paint (juce::Graphics& g) override
    {
        // « Auto »
        auto autoArea = getSwatch (0);
        const bool autoOn = selected.getAlpha() == 0;
        g.setColour (autoOn ? Theme::surface4 : Theme::surface3);
        g.fillRoundedRectangle (autoArea, autoArea.getHeight() * 0.5f);
        g.setColour (autoOn ? Theme::gold : Theme::border);
        g.drawRoundedRectangle (autoArea.reduced (0.5f), autoArea.getHeight() * 0.5f, autoOn ? 1.6f : 1.0f);
        g.setColour (autoOn ? Theme::text : Theme::textDim);
        g.setFont (Theme::font (12.0f, autoOn));
        g.drawText ("Auto", autoArea.toNearestInt(), juce::Justification::centred, false);

        for (int i = 0; i < numColours; ++i)
        {
            auto r = getSwatch (i + 1);
            const auto c = Theme::trackColour (i);
            g.setColour (c);
            g.fillEllipse (r.reduced (3.0f));

            if (selected.getAlpha() != 0 && selected == c)
            {
                g.setColour (Theme::text);
                g.drawEllipse (r.reduced (0.8f), 1.8f);
            }
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        for (int i = 0; i <= numColours; ++i)
        {
            if (getSwatch (i).contains (e.position))
            {
                selected = i == 0 ? juce::Colour() : Theme::trackColour (i - 1);
                repaint();

                if (onChange)
                    onChange();

                return;
            }
        }
    }

private:
    static constexpr int numColours = 8;

    juce::Rectangle<float> getSwatch (int index) const
    {
        const float h = (float) juce::jmin (24, getHeight());
        const float y = ((float) getHeight() - h) * 0.5f;

        if (index == 0)
            return { 0.0f, y, 52.0f, h };

        return { 60.0f + (float) (index - 1) * (h + 6.0f), y, h, h };
    }

    juce::Colour selected;
};

//==============================================================================
/** « Ajouter une piste », comme dans Cubase : le type (audio mono ou stéréo, groupe, effet, dossier),
    le nom, le nombre de pistes, la couleur, l'entrée, la sortie et l'effet d'une piste d'effet. */
class AddTrackDialog  : public juce::Component
{
public:
    AddTrackDialog (te::Edit& e, te::Track* selectedTrack, std::function<void (juce::Array<te::Track*>)> whenAdded)
        : edit (e), selected (selectedTrack), onAdded (std::move (whenAdded))
    {
        title.setText ("Ajouter des pistes", juce::dontSendNotification);
        title.setFont (Theme::font (18.0f, true));
        addAndMakeVisible (title);

        place.setText ("Elles iront "_fr + Tracks::describeInsertPlace (edit, selected.get()) + ".", juce::dontSendNotification);
        place.setFont (Theme::font (12.5f));
        place.setColour (juce::Label::textColourId, Theme::textDim);
        addAndMakeVisible (place);

        const Tracks::NewType types[] = { Tracks::NewType::audioMono, Tracks::NewType::audioStereo, Tracks::NewType::group,
                                          Tracks::NewType::fx, Tracks::NewType::folder };

        for (auto t : types)
        {
            auto* b = typeButtons.add (new juce::TextButton (Tracks::getTypeName (t)));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (4401);
            b->setColour (juce::TextButton::buttonOnColourId, Theme::goldDim);
            b->onClick = [this, t] { if (typeButtons[(int) t]->getToggleState()) setType (t); };
            addAndMakeVisible (b);
        }

        help.setFont (Theme::font (13.0f));
        help.setColour (juce::Label::textColourId, Theme::textDim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        for (auto* l : { &nameLabel, &countLabel, &colourLabel, &inputLabel, &outputLabel, &effectLabel })
        {
            l->setFont (Theme::font (13.0f, true));
            l->setColour (juce::Label::textColourId, Theme::text);
            addAndMakeVisible (l);
        }

        nameLabel.setText ("Nom", juce::dontSendNotification);
        countLabel.setText ("Nombre", juce::dontSendNotification);
        colourLabel.setText ("Couleur", juce::dontSendNotification);
        inputLabel.setText ("Entrée"_fr, juce::dontSendNotification);
        outputLabel.setText ("Sortie", juce::dontSendNotification);
        effectLabel.setText ("Effet", juce::dontSendNotification);

        nameEditor.setFont (Theme::font (14.0f));
        nameEditor.setSelectAllWhenFocused (true);
        nameEditor.onTextChange = [this] { nameEdited = true; updateSummary(); };
        nameEditor.onReturnKey = [this] { add(); };
        addAndMakeVisible (nameEditor);

        countSlider.setSliderStyle (juce::Slider::IncDecButtons);
        countSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 26);
        countSlider.setRange (1.0, 1000.0, 1.0);
        countSlider.setValue (1.0, juce::dontSendNotification);
        countSlider.onValueChange = [this] { updateSummary(); };
        addAndMakeVisible (countSlider);

        countHint.setFont (Theme::font (12.0f));
        countHint.setColour (juce::Label::textColourId, Theme::textFaint);
        addAndMakeVisible (countHint);

        addAndMakeVisible (colourChoice);
        addAndMakeVisible (inputBox);
        addAndMakeVisible (outputBox);
        addAndMakeVisible (effectBox);

        // Les effets intégrés, ou rien (on choisira plus tard)
        effects = EditHelpers::getBuiltInEffects();
        effectBox.addItem ("Aucun effet pour l'instant"_fr, 1);

        for (int i = 0; i < (int) effects.size(); ++i)
            effectBox.addItem (effects[(size_t) i].displayName, i + 2);

        for (int i = 0; i < (int) effects.size(); ++i)
            if (effects[(size_t) i].xmlType == te::ReverbPlugin::xmlTypeName)
                effectBox.setSelectedId (i + 2, juce::dontSendNotification);

        addButton.setButtonText ("Ajouter");
        addButton.setColour (juce::TextButton::buttonColourId, Theme::goldDim);
        addButton.onClick = [this] { add(); };
        addAndMakeVisible (addButton);

        cancelButton.setButtonText ("Annuler");
        cancelButton.onClick = [this] { close(); };
        addAndMakeVisible (cancelButton);

        typeButtons[0]->setToggleState (true, juce::dontSendNotification);
        setType (Tracks::NewType::audioMono);
        setSize (620, 520);
    }

    void visibilityChanged() override
    {
        if (isShowing())
            nameEditor.grabKeyboardFocus();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);
        title.setBounds (r.removeFromTop (28));
        place.setBounds (r.removeFromTop (22));
        r.removeFromTop (10);

        auto typeRow = r.removeFromTop (34);
        const int w = typeRow.getWidth() / typeButtons.size();

        for (auto* b : typeButtons)
            b->setBounds (typeRow.removeFromLeft (w).reduced (2, 0));

        r.removeFromTop (8);
        help.setBounds (r.removeFromTop (40));
        r.removeFromTop (6);

        auto buttons = r.removeFromBottom (34);
        addButton.setBounds (buttons.removeFromRight (130));
        buttons.removeFromRight (10);
        cancelButton.setBounds (buttons.removeFromRight (110));
        r.removeFromBottom (10);

        auto row = [&r] (juce::Label& label, juce::Component& control, int height = 30)
        {
            if (! control.isVisible())
                return;

            auto line = r.removeFromTop (height);
            label.setBounds (line.removeFromLeft (100));
            control.setBounds (line);
            r.removeFromTop (10);
        };

        row (nameLabel, nameEditor);

        {
            auto line = r.removeFromTop (30);
            countLabel.setBounds (line.removeFromLeft (100));
            countSlider.setBounds (line.removeFromLeft (130));
            line.removeFromLeft (12);
            countHint.setBounds (line);
            r.removeFromTop (10);
        }

        row (colourLabel, colourChoice);
        row (inputLabel, inputBox);
        row (outputLabel, outputBox);
        row (effectLabel, effectBox);
    }

    /** Pour le test automatique : choisir comme si on cliquait. */
    void chooseType (Tracks::NewType t)
    {
        typeButtons[(int) t]->setToggleState (true, juce::dontSendNotification);
        setType (t);
    }

    juce::TextEditor nameEditor;
    juce::Slider countSlider;
    TrackColourChoice colourChoice;
    juce::ComboBox inputBox, outputBox, effectBox;

    /** Ajoute les pistes (bouton « Ajouter » ou Entrée). */
    void add()
    {
        Tracks::NewTracks o;
        o.type = type;
        o.name = nameEditor.getText().trim();
        o.count = juce::jlimit (1, 1000, (int) countSlider.getValue());
        o.colour = colourChoice.getSelectedColour();

        if (type == Tracks::NewType::audioMono || type == Tracks::NewType::audioStereo)
        {
            const int id = inputBox.getSelectedId();
            o.inputName = id >= 2 && id - 2 < inputNames.size() ? inputNames[id - 2] : juce::String ("-");
        }

        if (type != Tracks::NewType::folder)
        {
            const int id = outputBox.getSelectedId();

            if (id <= 1 || id - 2 >= outputIDs.size())
                o.outputToMaster = true;
            else
                o.outputTrack = outputIDs[id - 2];
        }

        if (type == Tracks::NewType::fx)
        {
            const int id = effectBox.getSelectedId();
            o.effectType = id >= 2 && id - 2 < (int) effects.size() ? effects[(size_t) (id - 2)].xmlType : juce::String();
        }

        auto created = Tracks::addTracks (edit, o, selected.get());
        auto callback = onAdded;
        close();

        if (callback)
            callback (created);
    }

private:
    void setType (Tracks::NewType t)
    {
        type = t;
        help.setText (Tracks::getTypeHelp (t), juce::dontSendNotification);

        if (! nameEdited || nameEditor.getText().trim().isEmpty())
        {
            nameEditor.setText (Tracks::getDefaultName (t), false);
            nameEdited = false;
        }

        const bool audio = t == Tracks::NewType::audioMono || t == Tracks::NewType::audioStereo;
        inputLabel.setVisible (audio);
        inputBox.setVisible (audio);
        outputLabel.setVisible (t != Tracks::NewType::folder);
        outputBox.setVisible (t != Tracks::NewType::folder);
        effectLabel.setVisible (t == Tracks::NewType::fx);
        effectBox.setVisible (t == Tracks::NewType::fx);

        // Entrées : mono pour une piste mono, paires stéréo pour une piste stéréo
        inputBox.clear (juce::dontSendNotification);
        inputNames.clear();

        if (audio)
        {
            for (auto in : EditHelpers::getWaveInputsFor (edit, t == Tracks::NewType::audioStereo))
            {
                inputNames.add (EditHelpers::getInputName (in));
                inputBox.addItem (inputNames[inputNames.size() - 1], inputNames.size() + 1);
            }

            inputBox.addItem ("Aucune entrée"_fr, 1);
            inputBox.setSelectedId (inputNames.isEmpty() ? 1 : 2, juce::dontSendNotification);
        }

        // Sorties : le Master ou un groupe (le Bus Voix pour une voix ou un effet)
        outputBox.clear (juce::dontSendNotification);
        outputIDs.clear();
        outputBox.addItem ("Master", 1);
        auto preferred = Tracks::getDefaultOutput (edit, t);
        int preferredId = 1;

        for (auto g : Tracks::getGroupTracks (edit))
        {
            outputIDs.add (g->itemID);
            const int id = outputIDs.size() + 1;
            outputBox.addItem (g->getName(), id);

            if (g == preferred)
                preferredId = id;
        }

        outputBox.setSelectedId (preferredId, juce::dontSendNotification);
        updateSummary();
        resized();
        repaint();
    }

    void updateSummary()
    {
        const int n = juce::jlimit (1, 1000, (int) countSlider.getValue());
        const auto base = nameEditor.getText().trim().isNotEmpty() ? nameEditor.getText().trim() : Tracks::getDefaultName (type);
        countHint.setText (n > 1 ? juce::String (n) + " pistes : « "_fr + base + " 1 », « "_fr + base + " 2 »..."_fr
                                 : juce::String ("Une piste : « "_fr + base + " »"_fr),
                           juce::dontSendNotification);
    }

    void close()
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0);
    }

    te::Edit& edit;
    te::Track::Ptr selected;
    std::function<void (juce::Array<te::Track*>)> onAdded;

    Tracks::NewType type = Tracks::NewType::audioMono;
    bool nameEdited = false;

    juce::Label title, place, help, nameLabel, countLabel, countHint, colourLabel, inputLabel, outputLabel, effectLabel;
    juce::OwnedArray<juce::TextButton> typeButtons;
    juce::TextButton addButton, cancelButton;

    juce::StringArray inputNames;
    juce::Array<te::EditItemID> outputIDs;
    std::vector<EditHelpers::BuiltInEffect> effects;
};
