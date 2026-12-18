// =============================================================================
//  Automation complète : couper / rallumer, effacer (confirmation), copier vers une autre piste.
//  Le cœur est dans Automation (les courbes du moteur) ; ici, les menus et les messages en français.
// =============================================================================

#include "AutomationActions.h"
#include "Automation.h"
#include "Tracks.h"

namespace AutomationActions
{
namespace
{
    juce::String undoText()
    {
       #if JUCE_MAC
        return "Cmd+Z";
       #else
        return "Ctrl+Z";
       #endif
    }

    void tell (EditViewState& vs, const juce::String& text)
    {
        if (vs.showMessage && text.isNotEmpty())
            vs.showMessage (text);
    }

    juce::String count (int n, const juce::String& singular, const juce::String& plural)
    {
        return juce::String (n) + " " + (n > 1 ? plural : singular);
    }

    /** Demande avant d'effacer : « Effacer » = 1, « Annuler » = 0. */
    void confirm (const juce::String& title, const juce::String& message, const juce::String& okText, std::function<void()> onOk)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                        .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                        .withTitle (title)
                                        .withMessage (message)
                                        .withButton (okText, 1)
                                        .withButton ("Annuler", 0),
                                      [onOk] (int result)
        {
            if (result == 1 && onOk)
                onOk();
        });
    }
}

juce::String describe (te::AudioTrack& t)
{
    return count (Automation::getAutomated (t).size(), "courbe", "courbes") + ", " + count (Automation::countPoints (t), "point", "points");
}

//==============================================================================
juce::String clearCurveNow (te::AudioTrack& t, const juce::String& key)
{
    auto* p = Automation::findByKey (t, key);

    if (p == nullptr || ! p->hasAutomationPoints())
        return {};

    const int n = p->getCurve().getNumPoints();
    t.edit.getUndoManager().beginNewTransaction ("Effacer la courbe : "_fr + Automation::getDisplayName (*p));
    Automation::clear (*p);
    return "Courbe « "_fr + Automation::getDisplayName (*p) + " » effacée ("_fr + count (n, "point", "points") + "). "
             + undoText() + " pour la remettre.";
}

juce::String clearTrackNow (te::AudioTrack& t)
{
    const int curves = Automation::getAutomated (t).size();

    if (curves == 0)
        return "Aucune automation sur « "_fr + t.getName() + " »."_fr;

    t.edit.getUndoManager().beginNewTransaction ("Effacer l'automation de la piste"_fr);
    const int points = Automation::clearTrack (t);
    return "Automation de « "_fr + t.getName() + " » effacée : "_fr + count (curves, "courbe", "courbes") + ", "
             + count (points, "point", "points") + ". " + undoText() + " pour la remettre.";
}

juce::String copyNow (te::AudioTrack& from, te::AudioTrack& to)
{
    from.edit.getUndoManager().beginNewTransaction ("Copier l'automation"_fr);
    const auto r = Automation::copyTrack (from, to);

    juce::String text = "Automation de « "_fr + from.getName() + " » copiée vers « "_fr + to.getName() + " » : "_fr
                          + count (r.curves, "courbe", "courbes") + ", " + count (r.points, "point", "points") + ".";

    if (! r.missing.isEmpty())
        text << " Pas copié (ce réglage n'existe pas sur « "_fr << to.getName() << " ») : "_fr << r.missing.joinIntoString (", ") << ".";

    return text + " " + undoText() + " pour annuler.";
}

//==============================================================================
void toggleCurve (EditViewState& vs, te::AudioTrack& t, const juce::String& key)
{
    auto* p = Automation::findByKey (t, key);

    if (p == nullptr)
        return;

    const bool on = ! Automation::isCurveOn (*p);
    t.edit.getUndoManager().beginNewTransaction (on ? "Rallumer la courbe" : "Couper la courbe");
    Automation::setCurveOn (*p, on);
    tell (vs, "Courbe « "_fr + Automation::getDisplayName (*p) + (on ? " » rallumée : elle pilote de nouveau le réglage."_fr
                                                                     : " » coupée : le réglage reste fixe, les points sont gardés."_fr));
}

void toggleTrack (EditViewState& vs, te::AudioTrack& t)
{
    const bool on = ! Automation::isTrackOn (t);
    t.edit.getUndoManager().beginNewTransaction (on ? "Rallumer l'automation de la piste" : "Couper l'automation de la piste");
    Automation::setTrackOn (t, on);
    tell (vs, "Automation de « "_fr + t.getName() + (on ? " » rallumée ("_fr : " » coupée, les courbes sont gardées ("_fr)
                + describe (t) + "). " + undoText() + " pour annuler.");
}

void askClearCurve (EditViewState& vs, te::AudioTrack& t, const juce::String& key)
{
    auto* p = Automation::findByKey (t, key);

    if (p == nullptr || ! p->hasAutomationPoints())
        return;

    auto* pvs = &vs;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> track (&t);
    const int n = p->getCurve().getNumPoints();
    confirm ("Effacer la courbe"_fr,
             "Effacer la courbe « "_fr + Automation::getDisplayName (*p) + " » de « "_fr + t.getName() + " » ("_fr
               + count (n, "point", "points") + ") ?\n\n" + undoText() + " pour la remettre.",
             "Effacer " + count (n, "point", "points"),
             [pvs, track, key] { tell (*pvs, clearCurveNow (*track, key)); });
}

void askClearTrack (EditViewState& vs, te::AudioTrack& t)
{
    const int curves = Automation::getAutomated (t).size();

    if (curves == 0)
    {
        tell (vs, "Aucune automation sur « "_fr + t.getName() + " »."_fr);
        return;
    }

    auto* pvs = &vs;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> track (&t);
    juce::StringArray names;

    for (auto* p : Automation::getAutomated (t))
        names.add (Automation::getDisplayName (*p) + " (" + juce::String (p->getCurve().getNumPoints()) + ")");

    confirm ("Effacer l'automation de la piste"_fr,
             "Effacer toute l'automation de « "_fr + t.getName() + " » : "_fr + describe (t) + ".\n\n" + names.joinIntoString ("\n")
               + "\n\n" + undoText() + " pour la remettre.",
             "Effacer " + count (curves, "courbe", "courbes"),
             [pvs, track] { tell (*pvs, clearTrackNow (*track)); });
}

//==============================================================================
juce::PopupMenu createTrackMenu (EditViewState& vs, te::AudioTrack& t)
{
    auto* pvs = &vs;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> track (&t);
    const bool has = ! Automation::getAutomated (t).isEmpty();
    const bool on = Automation::isTrackOn (t);

    juce::PopupMenu m;
    m.addItem (juce::PopupMenu::Item (on ? "Couper l'automation de la piste (les courbes restent)"_fr
                                         : "Rallumer l'automation de la piste"_fr)
                 .setEnabled (has || ! on).setAction ([pvs, track] { toggleTrack (*pvs, *track); }));

    m.addItem (juce::PopupMenu::Item ("Effacer toute l'automation de la piste ("_fr + describe (t) + ")...")
                 .setEnabled (has).setAction ([pvs, track] { askClearTrack (*pvs, *track); }));

    // Copier vers une autre piste
    juce::PopupMenu copy;

    for (auto other : te::getAudioTracks (t.edit))
        if (other != &t && ! Tracks::isFolder (*other))
            copy.addItem (other->getName(), [pvs, track, to = juce::ReferenceCountedObjectPtr<te::AudioTrack> (other)]
            {
                tell (*pvs, copyNow (*track, *to));
            });

    m.addSubMenu ("Copier l'automation vers", copy, has && copy.getNumItems() > 0);
    return m;
}
}
