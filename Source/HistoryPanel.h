#pragma once

#include "DocArtCommon.h"
#include "Theme.h"

//==============================================================================
/** L'historique des modifications (V6, étape 7), comme celui de Cubase :
    toutes les actions de la session, de la plus ancienne à la plus récente, celles qu'on peut refaire en gris.
    Un clic sur une ligne ramène la session à cet instant (tout ce qui suit s'annule, et se refait aussi). */
class HistoryPanel  : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::ChangeListener
{
public:
    explicit HistoryPanel (te::Edit&);
    ~HistoryPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Les lignes : « Début de la session », puis chaque action (les plus anciennes d'abord). */
    juce::StringArray getEntries() const;

    /** La ligne de l'état actuel (0 = début de la session). */
    int getCurrentIndex() const;

    /** Ramène la session à la ligne choisie (annule ou refait ce qu'il faut). */
    void goTo (int index);

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refresh();

    te::Edit& edit;
    juce::Label intro;
    juce::ListBox list { "Historique", this };
    juce::StringArray undoNames, redoNames;   // anciennes d'abord ; prochaines d'abord
};

/** Ouvre la fenêtre de l'historique. */
void showHistoryWindow (te::Edit&, juce::Component* parent);
