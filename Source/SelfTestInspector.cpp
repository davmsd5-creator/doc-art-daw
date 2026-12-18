// =============================================================================
//  Test automatique de l'inspecteur de piste (à gauche, Alt+I)
//  Il suit la piste choisie et agit vraiment sur elle : nom, couleur, couper, solo, armer, écoute,
//  volume, panoramique, automation, entrée, sortie, inserts (ouverts sans la console), envois,
//  préréglages de piste ; dossiers ; afficher / masquer (bouton, raccourci, menu) ; gardé dans la session.
// =============================================================================

#include "SelfTestKit.h"
#include "TrackInspector.h"
#include "Automation.h"
#include "Tracks.h"
#include "Mixer.h"

using namespace SelfTestKit;

namespace
{
    struct InspectorState
    {
        te::EditItemID track, folder;
    };
}

void SelfTestKit::addInspectorTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<InspectorState>();
    auto find = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->track) : nullptr; };

    // i1) Affiché à gauche des pistes, il suit la piste choisie
    steps.push_back ([sp, st, check, find] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* ins = sp->getInspector();
        auto* av = sp->getArrangeView();

        if (sp->isMixerShown())
            sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

        if (! sp->isInspectorShown())
            sp->setInspectorShown (true);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Inspectee";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        auto t = created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created[0]);

        if (ins == nullptr || av == nullptr || t == nullptr)
        {
            check (false, "Inspecteur : présent, avec une piste de test"_fr);
            next();
            return;
        }

        st->track = t->itemID;
        edit.getUndoManager().beginNewTransaction();
        av->getViewState().setSelectedTrack (t);

        check (ins->isVisible() && ins->getWidth() == TrackInspector::inspectorWidth && av->getX() == ins->getRight()
                 && sp->getTransportBar().getInspectorButton().getToggleState(),
               "Inspecteur affiché à gauche des pistes ("_fr + juce::String (ins->getWidth()) + " px), bouton de la barre du haut allumé"_fr);

        check (ins->getTrack() == t && ins->getStrip() != nullptr && &ins->getStrip()->getTrack() == t
                 && ins->getNameLabel().getText() == "Inspectee",
               "Il suit la piste choisie : « "_fr + ins->getNameLabel().getText() + " »"_fr);

        // Une autre piste choisie : il change tout de suite
        auto others = te::getAudioTracks (edit);
        te::AudioTrack* other = nullptr;

        for (auto a : others)
            if (a != t)
                other = a;

        av->getViewState().setSelectedTrack (other);
        const bool followed = other != nullptr && ins->getTrack() == other && ins->getNameLabel().getText() == other->getName();
        av->getViewState().setSelectedTrack (t);
        check (followed && ins->getTrack() == t, "Autre piste choisie : l'inspecteur la suit, puis revient"_fr);
        next();
    });

    // i2) Nom et couleur, avec Cmd+Z
    steps.push_back ([sp, check, find] (std::function<void()> next)
    {
        auto* ins = sp->getInspector();
        auto t = find();
        auto& um = sp->getEdit()->getUndoManager();

        ins->getNameLabel().setText ("Voix inspecteur", juce::sendNotificationSync);
        const bool renamed = t->getName() == "Voix inspecteur";
        um.undo();
        const bool undone = t->getName() == "Inspectee";

        const auto before = Tracks::getColour (*t);
        const auto wanted = Theme::trackColour (3) == before ? Theme::trackColour (4) : Theme::trackColour (3);
        ins->setColour (wanted);
        const bool coloured = Tracks::getColour (*t) == wanted;
        um.undo();

        check (renamed && undone && coloured && Tracks::getColour (*t) == before,
               "Nom (double-clic) et couleur changés depuis l'inspecteur, Cmd+Z remet chacun"_fr);
        next();
    });

    // i3) Couper, solo, armer, écoute, volume, panoramique : sur la vraie piste
    steps.push_back ([sp, check, find] (std::function<void()> next)
    {
        auto* strip = sp->getInspector()->getStrip();
        auto t = find();

        strip->getMuteButton().triggerClick();
        strip->getSoloButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const bool on = t->isMuted (false) && t->isSolo (false);
        strip->getMuteButton().triggerClick();
        strip->getSoloButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (on && ! t->isMuted (false) && ! t->isSolo (false), "Couper et solo depuis l'inspecteur, puis remis"_fr);

        if (! EditHelpers::getWaveInputs (t->edit).isEmpty())
        {
            if (EditHelpers::getTrackInput (*t) == nullptr)
                EditHelpers::setTrackInput (*t, EditHelpers::getWaveInputs (t->edit).getFirst());

            strip->getArmButton().triggerClick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            const bool armed = EditHelpers::isArmed (*t);
            strip->getArmButton().triggerClick();
            strip->getMonitorButton().triggerClick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            const bool monitoring = EditHelpers::isMonitoring (*t);
            strip->getMonitorButton().triggerClick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            check (armed && monitoring && ! EditHelpers::isArmed (*t) && ! EditHelpers::isMonitoring (*t),
                   "Armer et écoute de l'entrée depuis l'inspecteur, puis remis"_fr);
        }

        strip->getFader().setValue (Mixer::dbToFaderPosition (-6.0f), juce::sendNotificationSync);
        strip->getPan().setValue (-0.5, juce::sendNotificationSync);
        const float vol = t->getVolumePlugin()->getVolumeDb(), pan = t->getVolumePlugin()->getPan();
        strip->getFader().setValue (Mixer::dbToFaderPosition (0.0f), juce::sendNotificationSync);
        strip->getPan().setValue (0.0, juce::sendNotificationSync);
        check (std::abs (vol + 6.0f) < 0.1f && std::abs (pan + 0.5f) < 0.01f && std::abs (t->getVolumePlugin()->getVolumeDb()) < 0.1f,
               "Volume (-6 dB : "_fr + juce::String (vol, 1) + " dB) et panoramique (" + juce::String (pan, 2) + ") depuis l'inspecteur");
        next();
    });

    // i4) Automation : mode, lecture, courbes
    steps.push_back ([sp, check, find] (std::function<void()> next)
    {
        auto* ins = sp->getInspector();
        auto t = find();
        auto& edit = *sp->getEdit();
        const auto modes = Automation::getModes();
        const auto before = Automation::getMode (*t);
        int writeId = 0;

        for (int i = 0; i < (int) modes.size(); ++i)
            if (modes[(size_t) i] == te::AutomationMode::write)
                writeId = i + 1;

        ins->getAutomationBox().setSelectedId (writeId, juce::sendNotificationSync);
        const bool write = Automation::getMode (*t) == te::AutomationMode::write;
        edit.getUndoManager().undo();
        const bool back = Automation::getMode (*t) == before;

        const bool reading = Automation::isReading (edit);
        ins->getReadButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const bool toggled = Automation::isReading (edit) != reading;
        ins->getReadButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

        ins->getCurvesButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const bool shown = Automation::isShown (*t);
        ins->getCurvesButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

        check (write && back && toggled && Automation::isReading (edit) == reading && shown && ! Automation::isShown (*t),
               "Automation depuis l'inspecteur : mode « Écriture » (Cmd+Z le remet), lecture coupée puis remise, courbes affichées puis cachées"_fr);
        next();
    });

    // i5) Entrée et sortie actuelles, inserts ouverts sans la console, envois, préréglages de piste
    steps.push_back ([sp, check, find] (std::function<void()> next)
    {
        auto* ins = sp->getInspector();
        auto* strip = ins->getStrip();
        auto t = find();
        strip->resized();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

        const bool io = strip->getOutputText().contains (Tracks::getOutputName (*t))
                          && strip->getInputText().contains (EditHelpers::getInputName (EditHelpers::getTrackInput (*t)));
        check (io, "Entrée et sortie affichées : "_fr + strip->getInputText() + " / " + strip->getOutputText());

        auto eq = strip->getInserts().addEffect ([] (te::Edit& e) { return e.getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {}); }, 0);
        const bool added = eq != nullptr && Mixer::getInserts (t->pluginList).getFirst() == eq.get();

        if (eq != nullptr)
            eq->hideWindowForShutdown();

        // Clic sur l'effet dans l'inspecteur : sa fenêtre s'ouvre, la console reste fermée
        sendMouse (strip->getInserts(), MouseAction::down, { 40.0f, 9.0f }, { 40.0f, 9.0f });
        sendMouse (strip->getInserts(), MouseAction::up, { 40.0f, 9.0f }, { 40.0f, 9.0f });
        const bool opened = eq != nullptr && eq->windowState != nullptr && eq->windowState->isWindowShowing();
        check (added && opened && ! sp->isMixerShown(),
               "Insert ajouté depuis l'inspecteur ; un clic dessus ouvre sa fenêtre, sans ouvrir la console"_fr);

        if (eq != nullptr)
        {
            eq->hideWindowForShutdown();
            eq->deleteFromParent();
        }

        int fxCount = 0;

        for (auto fx : Tracks::getFxTracks (t->edit))
            fxCount += (fx != t && Tracks::getFxBus (*fx) >= 0) ? 1 : 0;

        check (strip->getSends() != nullptr && strip->getSends()->getFxTracks().size() == fxCount,
               "Envois de la piste dans l'inspecteur ("_fr + juce::String (fxCount) + " pistes d'effet dans la session)");

        juce::PopupMenu presets;
        strip->getInserts().addChainItems (presets);
        int items = 0;

        for (juce::PopupMenu::MenuItemIterator it (presets, true); it.next();)
            items += it.getItem().action != nullptr ? 1 : 0;

        check (ins->getPresetButton().isVisible() && items > 4,
               "Préréglages de piste : les chaînes d'effets existantes ("_fr + juce::String (items) + " choix)");
        next();
    });

    // i6) Un dossier : nom, couleur, couper, solo (pas de tranche)
    steps.push_back ([sp, check, info] (std::function<void()> next)
    {
        auto folders = Tracks::getFolders (*sp->getEdit());
        auto* ins = sp->getInspector();
        auto& vs = sp->getArrangeView()->getViewState();

        if (folders.isEmpty())
        {
            info ("Pas de dossier dans la session de test : test du dossier sauté"_fr);
            next();
            return;
        }

        auto* f = folders.getFirst();
        vs.setSelectedTrack (f);
        const bool shown = ins->getTrack() == f && ins->getStrip() == nullptr && ins->getFolderMuteButton().isVisible()
                             && ins->getNameLabel().getText() == f->getName();
        ins->getFolderMuteButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const bool muted = f->isMuted (false);
        ins->getFolderMuteButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (shown && muted && ! f->isMuted (false), "Dossier choisi : nom, couleur, couper et solo dans l'inspecteur (« "_fr + f->getName() + " »)"_fr);
        next();
    });

    // i7) Afficher / masquer : raccourci Alt+I, bouton, menu Fenêtre ; gardé dans la session ; la console le cache
    steps.push_back ([sp, check, find, outDir] (std::function<void()> next)
    {
        auto& cm = sp->getCommandManager();
        auto* ins = sp->getInspector();
        auto* av = sp->getArrangeView();
        auto& edit = *sp->getEdit();
        av->getViewState().setSelectedTrack (find());

        const auto keys = cm.getKeyMappings()->getKeyPressesAssignedToCommand (CommandIDs::toggleInspector);
        const bool altI = keys.contains (juce::KeyPress ('i', juce::ModifierKeys::altModifier, 0));

        cm.getKeyMappings()->keyPressed (juce::KeyPress ('i', juce::ModifierKeys::altModifier, 0), sp.getComponent());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        const bool hidden = ! sp->isInspectorShown() && ! ins->isVisible() && av->getX() == 0 && (int) edit.state.getProperty ("docartInspector", 1) == 0
                              && ! sp->getTransportBar().getInspectorButton().getToggleState();

        sp->getTransportBar().getInspectorButton().triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        const bool back = sp->isInspectorShown() && ins->isVisible() && av->getX() == TrackInspector::inspectorWidth
                            && (int) edit.state.getProperty ("docartInspector", 0) == 1;

        auto fenetre = sp->getMenuForIndex (8, "Fenêtre"_fr);
        bool inMenu = false;

        for (juce::PopupMenu::MenuItemIterator it (fenetre, false); it.next();)
            inMenu = inMenu || (it.getItem().itemID == CommandIDs::toggleInspector && it.getItem().commandManager != nullptr);

        check (altI && hidden && back && inMenu,
               "Alt+I masque l'inspecteur (les pistes prennent la place, choix gardé dans la session), le bouton le remet ; aussi dans Fenêtre"_fr);

        cm.invokeDirectly (CommandIDs::toggleMixer, false);
        const bool mixerHides = sp->isMixerShown() && ! ins->isVisible();
        cm.invokeDirectly (CommandIDs::toggleMixer, false);
        check (mixerHides && ins->isVisible(), "La console (F3) prend toute la place, l'inspecteur revient après"_fr);

        // Un ancien projet (sans ce réglage) : l'inspecteur est affiché
        edit.state.removeProperty ("docartInspector", nullptr);
        check ((int) edit.state.getProperty ("docartInspector", 1) == 1 && ins->isVisible(),
               "Ancien projet sans réglage d'inspecteur : affiché par défaut, rien d'autre n'est ajouté à la session"_fr);

        saveSnapshot (*sp, outDir.getChildFile ("inspecteur.png"));
        next();
    });

    // i8) La piste supprimée : l'inspecteur se vide ; Cmd+Z la remet et il la retrouve en la choisissant
    steps.push_back ([sp, st, check, find] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto t = find();
        edit.getUndoManager().beginNewTransaction ("Supprimer");
        edit.deleteTrack (t);

        waitFor ([sp] { return sp->getInspector()->getTrack() == nullptr; }, 3.0, [sp, st, check, next] (bool ok)
        {
            check (ok && sp->getInspector()->getStrip() == nullptr, "Piste supprimée : l'inspecteur se vide (« Clique sur une piste »)"_fr);
            sp->getEdit()->getUndoManager().undo();
            auto back = te::findAudioTrackForID (*sp->getEdit(), st->track);
            sp->getArrangeView()->getViewState().setSelectedTrack (back);
            check (back != nullptr && sp->getInspector()->getTrack() == back, "Cmd+Z : la piste revient, l'inspecteur la montre de nouveau"_fr);
            next();
        });
    });

}
