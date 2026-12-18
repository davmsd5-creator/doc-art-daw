#pragma once

#include "SilenceCut.h"
#include "EditViewState.h"

//==============================================================================
/** La fenêtre « Couper les silences » (phase 2B).

    Elle s'ouvre toute seule après un enregistrement (si l'option est cochée), ou avec Alt+S sur les clips choisis.
    Chaque réglage montre tout de suite, sur les pistes, ce qui serait coupé (zones hachurées) : rien ne change
    tant qu'on n'a pas cliqué sur « Appliquer » (ou Entrée). « Annuler » (ou Échap) ferme sans rien toucher. */
class SilencePanel  : public juce::Component
{
public:
    SilencePanel (te::Edit& e, EditViewState& vs, const juce::Array<te::Clip*>& clips, bool afterRecording,
                  std::function<void (const juce::String&)> showMessageFn)
        : edit (e), viewState (vs), analyser (e, clips), showMessage (std::move (showMessageFn))
    {
        settings = SilenceCut::loadSettings();

        title.setText (afterRecording ? "Nouvelle prise : couper les silences entre les phrases ?"_fr
                                      : "Couper les silences entre les phrases"_fr, juce::dontSendNotification);
        title.setFont (Theme::font (15.0f, true));
        addAndMakeVisible (title);

        help.setText ("Les zones hachurées sur les pistes seront enlevées. La voix n'est jamais coupée : "
                      "une marge est gardée avant et après chaque phrase, avec des fondus anti-clic. "
                      "Rien ne change tant que tu n'as pas cliqué sur Appliquer."_fr, juce::dontSendNotification);
        help.setFont (Theme::font (12.0f));
        help.setColour (juce::Label::textColourId, Theme::textDim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        setupSlider (threshold, thresholdLabel, "Seuil (au-dessus : c'est de la voix)", -80.0, -15.0, 1.0, " dB", settings.thresholdDb);
        setupSlider (before, beforeLabel, "Marge avant chaque phrase", 0.0, 500.0, 5.0, " ms", settings.marginBefore * 1000.0);
        setupSlider (after, afterLabel, "Marge après chaque phrase"_fr, 0.0, 1000.0, 5.0, " ms", settings.marginAfter * 1000.0);
        setupSlider (minimum, minimumLabel, "Silence minimum à couper"_fr, 100.0, 3000.0, 10.0, " ms", settings.minSilence * 1000.0);
        setupSlider (fade, fadeLabel, "Fondus anti-clic", 0.0, 50.0, 1.0, " ms", settings.fadeSeconds * 1000.0);

        summary.setFont (Theme::font (13.0f, true));
        summary.setColour (juce::Label::textColourId, Theme::gold);
        addAndMakeVisible (summary);

        propose.setButtonText ("Me le proposer après chaque enregistrement"_fr);
        propose.setToggleState (SilenceCut::isProposedAfterRecording(), juce::dontSendNotification);
        propose.onClick = [this] { SilenceCut::setProposedAfterRecording (propose.getToggleState()); };
        addAndMakeVisible (propose);

        applyButton.setButtonText ("Appliquer (Entrée)"_fr);
        applyButton.addShortcut (juce::KeyPress (juce::KeyPress::returnKey));
        applyButton.onClick = [this] { applyCuts(); };
        addAndMakeVisible (applyButton);

        cancelButton.setButtonText ("Annuler (Échap)"_fr);
        cancelButton.onClick = [this] { cancel(); };
        addAndMakeVisible (cancelButton);

        update();
        setSize (520, 430);
    }

    ~SilencePanel() override
    {
        // Fermée sans appliquer (Annuler, Échap, la croix) : l'aperçu disparaît, rien n'a changé
        viewState.setSilencePreview ({});

        if (! applied && ! quiet && showMessage)
            showMessage ("Coupe des silences annulée : rien n'a changé."_fr);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (18, 14);
        title.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        help.setBounds (r.removeFromTop (50));
        r.removeFromTop (6);

        for (auto p : { std::make_pair (&thresholdLabel, &threshold), std::make_pair (&beforeLabel, &before),
                         std::make_pair (&afterLabel, &after), std::make_pair (&minimumLabel, &minimum),
                         std::make_pair (&fadeLabel, &fade) })
        {
            auto row = r.removeFromTop (34);
            p.first->setBounds (row.removeFromLeft (220));
            p.second->setBounds (row);
            r.removeFromTop (4);
        }

        r.removeFromTop (4);
        summary.setBounds (r.removeFromTop (40));
        propose.setBounds (r.removeFromTop (26));
        r.removeFromTop (8);
        auto buttons = r.removeFromTop (32);
        applyButton.setBounds (buttons.removeFromRight (170));
        buttons.removeFromRight (10);
        cancelButton.setBounds (buttons.removeFromRight (150));
    }

    //==============================================================================
    // Aussi utilisé par le test automatique
    const SilenceCut::Settings& getSettings() const     { return settings; }
    const SilenceCut::Plan& getPlan() const             { return plan; }
    juce::Slider& getThresholdSlider()                  { return threshold; }
    juce::Slider& getMarginBeforeSlider()               { return before; }
    juce::Slider& getMarginAfterSlider()                { return after; }
    juce::Slider& getMinimumSlider()                    { return minimum; }
    juce::Slider& getFadeSlider()                       { return fade; }
    juce::TextButton& getApplyButton()                  { return applyButton; }
    juce::TextButton& getCancelButton()                 { return cancelButton; }
    juce::String getSummaryText() const                 { return summary.getText(); }

    void applyCuts()
    {
        const auto message = SilenceCut::apply (edit, plan, settings);
        SilenceCut::saveSettings (settings);
        applied = true;
        viewState.setSilencePreview ({});

        if (showMessage)
            showMessage (plan.numCuts > 0 ? message + "Cmd+Z pour annuler." : message);

        close();
    }

    void cancel()
    {
        close();
    }

    /** Le projet se ferme : la fenêtre part sans message. */
    void dismissQuietly()   { quiet = true; }

private:
    void setupSlider (juce::Slider& s, juce::Label& label, const juce::String& text, double min, double max, double step,
                      const juce::String& suffix, double value)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (Theme::font (12.5f));
        addAndMakeVisible (label);

        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 74, 22);
        s.setRange (min, max, step);
        s.setTextValueSuffix (suffix);
        s.setValue (value, juce::dontSendNotification);
        s.onValueChange = [this] { update(); };
        addAndMakeVisible (s);
    }

    /** Les réglages ont changé : nouveau plan, nouvel aperçu sur les pistes. */
    void update()
    {
        settings.thresholdDb  = (float) threshold.getValue();
        settings.marginBefore = before.getValue() * 0.001;
        settings.marginAfter  = after.getValue() * 0.001;
        settings.minSilence   = minimum.getValue() * 0.001;
        settings.fadeSeconds  = fade.getValue() * 0.001;

        plan = analyser.makePlan (settings);
        std::vector<EditViewState::SilencePreviewZone> zones;

        for (auto& cp : plan.clips)
            for (auto& c : cp.cut)
                zones.push_back ({ cp.clip, c });

        viewState.setSilencePreview (std::move (zones));
        summary.setText (plan.describe(), juce::dontSendNotification);
        applyButton.setEnabled (plan.numCuts > 0);
    }

    void close()
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            juce::MessageManager::callAsync ([w = juce::Component::SafePointer<juce::DialogWindow> (dw)] { delete w.getComponent(); });
    }

    te::Edit& edit;
    EditViewState& viewState;
    SilenceCut::Analyser analyser;
    std::function<void (const juce::String&)> showMessage;
    SilenceCut::Settings settings;
    SilenceCut::Plan plan;
    bool applied = false, quiet = false;

    juce::Label title, help, summary;
    juce::Label thresholdLabel, beforeLabel, afterLabel, minimumLabel, fadeLabel;
    juce::Slider threshold, before, after, minimum, fade;
    juce::ToggleButton propose;
    juce::TextButton applyButton, cancelButton;
};
