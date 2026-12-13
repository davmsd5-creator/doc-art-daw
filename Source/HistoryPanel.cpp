#include "HistoryPanel.h"
#include "Dialogs.h"

HistoryPanel::HistoryPanel (te::Edit& e) : edit (e)
{
    intro.setText ("Toutes les modifications de la session, de la plus ancienne à la plus récente. Clique sur une ligne "
                   "pour revenir à ce moment-là : ce qui suit est annulé (en gris), et peut être refait d'un clic."_fr,
                   juce::dontSendNotification);
    intro.setFont (Theme::font (13.0f));
    intro.setColour (juce::Label::textColourId, Theme::textDim);
    intro.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (intro);

    list.setRowHeight (24);
    list.setColour (juce::ListBox::backgroundColourId, Theme::surface1);
    list.setColour (juce::ListBox::outlineColourId, Theme::border);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    edit.getUndoManager().addChangeListener (this);
    refresh();
    setSize (520, 560);
}

HistoryPanel::~HistoryPanel()
{
    edit.getUndoManager().removeChangeListener (this);
}

void HistoryPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
}

void HistoryPanel::resized()
{
    auto r = getLocalBounds().reduced (14);
    intro.setBounds (r.removeFromTop (44));
    r.removeFromTop (6);
    list.setBounds (r);
}

void HistoryPanel::refresh()
{
    auto& um = edit.getUndoManager();
    undoNames = um.getUndoDescriptions();   // la plus récente d'abord
    std::reverse (undoNames.begin(), undoNames.end());
    redoNames = um.getRedoDescriptions();   // la prochaine d'abord
    list.updateContent();
    list.repaint();

    // L'état actuel se voit
    list.scrollToEnsureRowIsOnscreen (getCurrentIndex());
}

void HistoryPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

juce::StringArray HistoryPanel::getEntries() const
{
    juce::StringArray entries;
    entries.add ("Début de la session (à l'ouverture)"_fr);

    for (auto& n : undoNames)
        entries.add (n.trim().isNotEmpty() ? n.trim() : juce::String ("Modification"));

    for (auto& n : redoNames)
        entries.add (n.trim().isNotEmpty() ? n.trim() : juce::String ("Modification"));

    return entries;
}

int HistoryPanel::getCurrentIndex() const
{
    return undoNames.size();
}

void HistoryPanel::goTo (int index)
{
    auto& um = edit.getUndoManager();
    index = juce::jlimit (0, undoNames.size() + redoNames.size(), index);

    // Une action en cours se termine d'abord (sinon elle se mêlerait à l'annulation)
    um.beginNewTransaction();

    while (getCurrentIndex() > index && um.canUndo())
    {
        edit.undo();
        refresh();
    }

    while (getCurrentIndex() < index && um.canRedo())
    {
        edit.redo();
        refresh();
    }

    refresh();
}

int HistoryPanel::getNumRows()
{
    return 1 + undoNames.size() + redoNames.size();
}

void HistoryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool)
{
    const auto entries = getEntries();

    if (! juce::isPositiveAndBelow (row, entries.size()))
        return;

    const int current = getCurrentIndex();
    const bool isCurrent = row == current;
    const bool undone = row > current;

    if (isCurrent)
    {
        g.setColour (Theme::gold.withAlpha (0.22f));
        g.fillRect (0, 0, width, height);
        g.setColour (Theme::gold);
        g.fillRect (0, 0, 3, height);
    }

    g.setColour (undone ? Theme::textFaint : Theme::text);
    g.setFont (Theme::font (13.0f, isCurrent));
    g.drawText ((row == 0 ? juce::String() : juce::String (row) + ".  ") + entries[row], 12, 0, width - 24, height,
                juce::Justification::centredLeft, true);

    if (isCurrent)
    {
        g.setColour (Theme::gold);
        g.setFont (Theme::font (11.5f, true));
        g.drawText ("maintenant", 0, 0, width - 10, height, juce::Justification::centredRight, false);
    }
    else if (undone)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (11.5f));
        g.drawText ("annulé"_fr, 0, 0, width - 10, height, juce::Justification::centredRight, false);
    }
}

void HistoryPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    goTo (row);
}

void showHistoryWindow (te::Edit& edit, juce::Component* parent)
{
    showPanelWindow ("Historique des modifications", new HistoryPanel (edit), parent);
}
