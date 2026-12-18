#pragma once

#include "MixerView.h"

//==============================================================================
/** L'inspecteur de piste (à gauche, esprit Cubase) : il suit la piste sélectionnée et ne montre que du réel.

    En haut : le nom (double-clic pour le changer) et la couleur (clic) de la piste, le mode d'automation,
    la lecture de l'automation, les courbes et les préréglages de piste (les chaînes d'effets).
    En dessous : la même tranche que dans la console (couper, solo, armer, écoute, volume, panoramique,
    entrée, sortie, inserts, envois), sans ouvrir la console. Pour un dossier : nom, couleur, couper, solo.

    Afficher / masquer : Alt+I, le bouton de la barre du haut ou Fenêtre > Inspecteur.
    Ce choix est gardé dans la session. */
class TrackInspector  : public juce::Component,
                        private EditViewState::Listener,
                        private juce::Timer
{
public:
    explicit TrackInspector (EditViewState&);
    ~TrackInspector() override;

    static constexpr int inspectorWidth = 232;

    void paint (juce::Graphics&) override;
    void resized() override;

    te::Track* getTrack() const                     { return track.get(); }
    ChannelStrip* getStrip() const                  { return strip.get(); }

    // Les actions (clics, et le test automatique)
    void rename (const juce::String& newName);
    void showColourMenu();
    void setColour (juce::Colour);
    void showPresetMenu();
    void setAutomationMode (te::AutomationMode);
    void setCurvesShown (bool);

    // Accès pour le test automatique
    juce::Label& getNameLabel()                     { return nameLabel; }
    juce::TextButton& getColourButton()             { return colourButton; }
    juce::ComboBox& getAutomationBox()              { return automationBox; }
    juce::TextButton& getReadButton()               { return readButton; }
    juce::TextButton& getCurvesButton()             { return curvesButton; }
    juce::TextButton& getPresetButton()             { return presetButton; }
    juce::Button& getFolderMuteButton()             { return folderMute; }
    juce::Button& getFolderSoloButton()             { return folderSolo; }

private:
    void viewStateChanged() override;
    void timerCallback() override;
    void rebuild();
    void refresh();

    EditViewState& viewState;
    te::Track::Ptr track;
    std::unique_ptr<ChannelStrip> strip;
    juce::Viewport stripViewport;

    juce::Label nameLabel;
    juce::TextButton colourButton, readButton, curvesButton, presetButton;
    juce::ComboBox automationBox;
    LetterButton folderMute { "M", Theme::mute }, folderSolo { "S", Theme::solo };
    juce::Rectangle<int> headerArea;
};
