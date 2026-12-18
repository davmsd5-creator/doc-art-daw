// =============================================================================
//  Test automatique de la console (F3) : tranches, clic droit, réglages de la voie (E) avec inserts à gauche,
//  EQ au centre et envois à droite, inserts glissés pour changer l'ordre, Master, gardé dans la session,
//  et un projet vide reste vide.
// =============================================================================

#include "SelfTestKit.h"
#include "Tracks.h"
#include "Mixer.h"
#include "VocalSession.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace
{
    struct ConsoleState
    {
        te::EditItemID track, addedFx;
    };

    /** Lance l'action d'un élément de menu par son texte (comme si on le choisissait). */
    bool runMenuItem (const juce::PopupMenu& m, const juce::String& startsWith)
    {
        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
        {
            auto& item = it.getItem();

            if (item.text.startsWith (startsWith) && item.action != nullptr && item.isEnabled)
            {
                item.action();
                return true;
            }
        }

        return false;
    }

    /** Un clic sur un bouton (JUCE le traite juste après : on le laisse passer). */
    void press (juce::Button& b)
    {
        b.triggerClick();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
    }

    juce::StringArray menuTexts (const juce::PopupMenu& m)
    {
        juce::StringArray texts;

        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.isNotEmpty() && ! it.getItem().isSectionHeader)
                texts.add (it.getItem().text);

        return texts;
    }
}

void SelfTestKit::addConsoleTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<ConsoleState>();
    auto find = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->track) : nullptr; };
    auto strip = [sp, find] () -> ChannelStrip* { auto t = find(); return t != nullptr ? sp->getMixerView()->findStrip (*t) : nullptr; };

    // c1) La console s'ouvre (F3) avec les réglages de la voie en haut ; une tranche par piste, et le Master
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        info ("--- Console ---");
        auto& edit = *sp->getEdit();
        auto& cm = sp->getCommandManager();

        if (! sp->isMixerShown())
            cm.invokeDirectly (CommandIDs::toggleMixer, false);

        auto* mv = sp->getMixerView();
        auto lead = VocalSession::findTrack (edit, VocalSession::Role::lead);

        if (lead == nullptr && ! te::getAudioTracks (edit).isEmpty())
            lead = te::getAudioTracks (edit).getFirst();

        st->track = lead != nullptr ? lead->itemID : te::EditItemID();
        const bool rackDefault = ! edit.state.hasProperty ("docartMixerRack") || (int) edit.state.getProperty ("docartMixerRack") != 0;

        check (sp->isMixerShown() && mv != nullptr && mv->getNumChannelStrips() == Mixer::getStripTracks (edit).size()
                 && mv->getMasterStrip() != nullptr && mv->getMasterStrip()->isVisible(),
               "Console (F3) : une tranche par piste ("_fr + juce::String (mv != nullptr ? mv->getNumChannelStrips() : 0) + ") et la tranche Master");

        auto* leadStrip = mv->findStrip (*lead);
        const bool roomy = mv->getRack().isVisible();
        check (rackDefault && mv->isRackShown() && mv->getRackButton().getToggleState()
                 && (! roomy || mv->getRack().getBottom() <= leadStrip->getScreenY() - mv->getScreenY()),
               roomy ? "Réglages de la voie affichés en haut de la console, au-dessus des tranches (bouton allumé)"_fr
                     : "Réglages de la voie demandés (bouton allumé), masqués seuls : l'écran est trop petit"_fr);

        // Petit écran : les réglages de la voie rétrécissent ou se masquent, le fader et le vumètre gardent leur place
        const auto bounds = mv->getBounds();
        bool faderKept = true;

        for (int height : { 900, 760, 640, 560 })
        {
            mv->setSize (bounds.getWidth(), height);
            faderKept = faderKept && leadStrip->getMeter().getHeight() >= StripBase::faderMinHeight - 20
                          && leadStrip->getHeight() >= leadStrip->getMinimumHeight()
                          && (! mv->getRack().isVisible() || mv->getRack().getBottom() < mv->getHeight() - leadStrip->getMinimumHeight())
                          && mv->isRackShown();
        }

        mv->setSize (bounds.getWidth(), 560);
        const bool hiddenWhenSmall = ! mv->getRack().isVisible();
        mv->setBounds (bounds);
        check (faderKept && hiddenWhenSmall && mv->isRackShown() == mv->getRackButton().getToggleState(),
               "Petit écran (900 à 560 px) : la zone du haut rétrécit puis se masque seule, fader et vumètre toujours visibles"_fr);
        next();
    });

    // c2) Une tranche : nom, couleur, couper, solo, armer, écoute, volume, panoramique, vumètre ; clic droit en français
    steps.push_back ([sp, check, find, strip] (std::function<void()> next)
    {
        auto t = find();
        auto* s = strip();

        if (t == nullptr || s == nullptr)
        {
            check (false, "Console : la tranche de la piste de test existe"_fr);
            next();
            return;
        }

        auto& um = t->edit.getUndoManager();
        clickMouse (*s, { 50.0f, 12.0f });
        const bool selected = sp->getArrangeView()->getViewState().selectedTrackID == t->itemID;

        const auto texts = menuTexts (s->createStripMenu());
        const bool french = texts.contains ("Renommer...") && texts.contains ("Couleur") && texts.contains ("Couper (M)")
                              && texts.contains ("Solo (S)") && texts.contains ("Panoramique au centre"_fr)
                              && texts.contains ("Réglages de la voie : inserts, EQ, envois (E)"_fr);
        check (selected && french, "Clic sur une tranche : piste choisie ; clic droit en français ("_fr + texts.joinIntoString (", ") + ")");

        runMenuItem (s->createStripMenu(), "Couper");
        const bool muted = t->isMuted (false);
        runMenuItem (s->createStripMenu(), "Couper");
        runMenuItem (s->createStripMenu(), "Solo");
        const bool solo = t->isSolo (false);
        runMenuItem (s->createStripMenu(), "Solo");
        check (muted && solo && ! t->isMuted (false) && ! t->isSolo (false), "Clic droit sur la tranche : couper et solo, puis remis"_fr);

        // Couleur (sous-menu), avec Cmd+Z
        const auto before = Tracks::getColour (*t);
        const auto names = Theme::trackColourNames();
        const auto wanted = Theme::trackColour (5) == before ? Theme::trackColour (6) : Theme::trackColour (5);
        runMenuItem (s->createStripMenu(), names[Theme::trackColour (5) == before ? 6 : 5]);
        const bool coloured = Tracks::getColour (*t) == wanted;
        um.undo();
        check (coloured && Tracks::getColour (*t) == before, "Clic droit > Couleur : la tranche change de couleur, Cmd+Z la remet"_fr);

        // Volume et panoramique : le vrai fader, puis « Volume à 0 dB » et « Panoramique au centre »
        s->getFader().setValue (Mixer::dbToFaderPosition (-9.0f), juce::sendNotificationSync);
        s->getPan().setValue (0.4, juce::sendNotificationSync);
        const float vol = t->getVolumePlugin()->getVolumeDb();
        runMenuItem (s->createStripMenu(), "Volume");
        runMenuItem (s->createStripMenu(), "Panoramique");
        check (std::abs (vol + 9.0f) < 0.1f && std::abs (t->getVolumePlugin()->getVolumeDb()) < 0.05f && std::abs (t->getVolumePlugin()->getPan()) < 0.01f,
               "Fader (-9 dB : "_fr + juce::String (vol, 1) + " dB) et panoramique, puis clic droit : volume à 0 dB et panoramique au centre"_fr);

        // Armer et écoute (si la carte son a des entrées)
        if (! EditHelpers::getWaveInputs (t->edit).isEmpty() && s->getArmButton().isVisible())
        {
            const bool armed0 = EditHelpers::isArmed (*t), mon0 = EditHelpers::isMonitoring (*t);
            runMenuItem (s->createStripMenu(), "Armer");
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            const bool armed = EditHelpers::isArmed (*t) != armed0;
            runMenuItem (s->createStripMenu(), "Armer");
            juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
            press (s->getMonitorButton());
            const bool monitoring = EditHelpers::isMonitoring (*t) != mon0;
            press (s->getMonitorButton());
            check (armed && monitoring && EditHelpers::isArmed (*t) == armed0 && EditHelpers::isMonitoring (*t) == mon0,
                   "Armer (clic droit) et écoute de l'entrée (bouton), puis remis"_fr);
        }

        check (s->getMeter().isVisible() && s->getMeter().getHeight() > 60, "Vumètre de la tranche : présent ("_fr + juce::String (s->getMeter().getHeight()) + " px de haut)");
        next();
    });

    // c3) Réglages de la voie : la piste choisie ; EQ au centre (le vrai, dans les inserts)
    steps.push_back ([sp, check, find] (std::function<void()> next)
    {
        auto t = find();
        auto& rack = sp->getMixerView()->getRack();
        auto& um = t->edit.getUndoManager();

        if (! rack.isVisible())     // écran de test trop petit : on agrandit la console le temps du test
            sp->getMixerView()->setSize (sp->getMixerView()->getWidth(), 1100);

        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

        // Repartir d'une piste sans effet (on enlève ses inserts, Cmd+Z les remettra)
        const int insertsBefore = Mixer::getInserts (t->pluginList).size();
        const auto firstBefore = insertsBefore > 0 ? Mixer::getInserts (t->pluginList).getFirst()->itemID : te::EditItemID();
        auto restored = [t, insertsBefore, firstBefore]
        {
            const auto now = Mixer::getInserts (t->pluginList);
            return now.size() == insertsBefore && (insertsBefore == 0 || now.getFirst()->itemID == firstBefore);
        };
        um.beginNewTransaction ("Test console");

        for (auto* p : Mixer::getInserts (t->pluginList))
            Mixer::removeInsert (*p);

        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

        check (rack.getTrack() == t && rack.getInserts() != nullptr && rack.findEq() == nullptr && rack.getEqAddButton().isVisible()
                 && ! rack.getEqOpenButton().isVisible(),
               "Réglages de la voie : la piste choisie (« "_fr + t->getName() + " »), pas d'EQ dans ses inserts, bouton « Ajouter l'EQ »"_fr);

        press (rack.getEqAddButton());
        auto* eq = rack.findEq();
        const bool added = eq != nullptr && Mixer::getInserts (t->pluginList).getFirst() == eq;

        if (eq != nullptr)
            eq->hideWindowForShutdown();

        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        check (added && rack.getEqPowerButton().isVisible() && rack.getEqOpenButton().isVisible() && ! rack.getEqAddButton().isVisible(),
               "« Ajouter l'EQ » : l'EQ DOC ART va dans l'insert 1, le centre le montre (allumé, ouvrir)"_fr);

        press (rack.getEqPowerButton());
        const bool bypassed = eq != nullptr && ! eq->isEnabled();
        press (rack.getEqPowerButton());
        press (rack.getEqOpenButton());
        const bool opened = eq != nullptr && eq->windowState != nullptr && eq->windowState->isWindowShowing();

        if (eq != nullptr)
            eq->hideWindowForShutdown();

        check (bypassed && eq->isEnabled() && opened, "EQ au centre : contourné puis rallumé, sa fenêtre s'ouvre"_fr);

        // Inserts à gauche : un 2e effet, glissé en premier, Cmd+Z ; clic = fenêtre ; petit rond = bypass
        auto& list = *rack.getInserts();
        auto comp = list.addEffect ([] (te::Edit& e) { return e.getPluginCache().createNewPlugin (FxCompPlugin::xmlTypeName, {}); }, 1);

        if (comp != nullptr)
            comp->hideWindowForShutdown();

        dragMouse (list, { 60.0f, 27.0f }, { 60.0f, 6.0f });
        const auto afterDrag = Mixer::getInserts (t->pluginList);
        const bool moved = afterDrag.size() == 2 && afterDrag[0] == comp.get() && afterDrag[1] == eq;
        const bool noWindow = comp != nullptr && (comp->windowState == nullptr || ! comp->windowState->isWindowShowing());
        um.undo();
        const auto afterUndo = Mixer::getInserts (t->pluginList);
        check (moved && noWindow && afterUndo.size() == 2 && afterUndo[0] == eq,
               "Inserts : l'effet glissé de la case 2 à la case 1 change d'ordre (sans ouvrir sa fenêtre), Cmd+Z remet l'ordre"_fr);

        clickMouse (list, { 60.0f, 27.0f });
        const bool compOpened = comp != nullptr && comp->windowState != nullptr && comp->windowState->isWindowShowing();

        if (comp != nullptr)
            comp->hideWindowForShutdown();

        clickMouse (list, { 8.0f, 27.0f });
        const bool compBypassed = comp != nullptr && ! comp->isEnabled();
        clickMouse (list, { 8.0f, 27.0f });

        auto* s = sp->getMixerView()->findStrip (*t);
        check (compOpened && compBypassed && comp->isEnabled() && s != nullptr && &s->getTrack() == t,
               "Inserts : clic = sa fenêtre, petit rond = contourné puis rallumé ; les mêmes effets que dans la tranche"_fr);

        // Supprimer (clic droit > Supprimer l'effet fait ceci), puis tout remettre comme avant
        um.beginNewTransaction ("Supprimer l'effet");
        comp->hideWindowForShutdown();
        Mixer::removeInsert (*comp);
        const bool removed = Mixer::getInserts (t->pluginList).size() == 1;

        for (int i = 0; i < 12 && ! restored(); ++i)
            um.undo();

        check (removed && restored(),
               "Supprimer l'effet, puis Cmd+Z : les inserts de la piste reviennent comme avant ("_fr + juce::String (insertsBefore) + ")");
        next();
    });

    // c4) Envois à droite : nommés, niveau glissé, coupé / rallumé, pré-fader
    steps.push_back ([sp, st, check, info, find] (std::function<void()> next)
    {
        auto t = find();
        auto& edit = t->edit;
        auto& um = edit.getUndoManager();
        auto& rack = sp->getMixerView()->getRack();

        if (Tracks::getFxTracks (edit).isEmpty())
        {
            Tracks::NewTracks o;
            o.type = Tracks::NewType::fx;
            o.name = "Reverb test";
            auto made = Tracks::addTracks (edit, o, nullptr);
            st->addedFx = made.isEmpty() ? te::EditItemID() : made[0]->itemID;
            info ("Pas de piste d'effet dans la session : « Reverb test » ajoutée pour tester les envois"_fr);
        }

        sp->getArrangeView()->getViewState().setSelectedTrack (t);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
        auto* sends = rack.getSends();

        if (sends == nullptr || sends->getFxTracks().isEmpty())
        {
            check (false, "Envois : la liste des pistes d'effet dans les réglages de la voie"_fr);
            next();
            return;
        }

        const auto fx = sends->getFxTracks();
        const int bus = Tracks::getFxBus (*fx[0]);
        const float before = Tracks::getSendDb (*t, bus);
        auto bar = sends->getBarArea (0);
        dragMouse (*sends, { (float) bar.getX() + 4.0f, 9.0f }, { (float) bar.getRight() - 2.0f, 9.0f });
        const float dragged = Tracks::getSendDb (*t, bus);

        clickMouse (*sends, { 10.0f, 9.0f });
        const bool off = Tracks::getSendDb (*t, bus) < -99.0f;
        clickMouse (*sends, { 10.0f, 9.0f });
        const bool on = Tracks::getSendDb (*t, bus) > -99.0f;

        bool preOk = false;

        if (auto send = VocalSession::getSend (*t, bus))
        {
            um.beginNewTransaction ("Envoi pré-fader"_fr);
            Mixer::setSendPreFader (*t, *send, true);
            preOk = Mixer::isSendPreFader (*t, *send);
            Mixer::setSendPreFader (*t, *send, false);
        }

        check (sends->getWidth() > 200 && dragged > 3.0f && off && on && preOk,
               "Envois à droite : « "_fr + fx[0]->getName() + " », niveau glissé ("_fr + Mixer::formatDb (dragged) + " dB), coupé puis rallumé, pré-fader puis post-fader"_fr);

        Tracks::setSendDb (*t, bus, before);
        next();
    });

    // c5) Master : vraie tranche, clic droit
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        auto* master = sp->getMixerView()->getMasterStrip();
        auto vol = sp->getEdit()->getMasterVolumePlugin();
        const float before = vol->getVolumeDb();
        master->getFader().setValue (Mixer::dbToFaderPosition (-4.0f), juce::sendNotificationSync);
        const float moved = vol->getVolumeDb();
        const auto texts = menuTexts (master->createMasterMenu());
        runMenuItem (master->createMasterMenu(), "Volume");
        check (std::abs (moved + 4.0f) < 0.1f && std::abs (vol->getVolumeDb()) < 0.05f && texts.size() == 2 && master->getMeter().isVisible(),
               "Master : fader (-4 dB), clic droit « Volume à 0 dB », vumètre ; menu : "_fr + texts.joinIntoString (", "));
        vol->setVolumeDb (before);
        next();
    });

    // c6) Afficher / masquer : touche E, bouton, menu Fenêtre ; gardé dans la session
    steps.push_back ([sp, check, find, strip, outDir] (std::function<void()> next)
    {
        auto& cm = sp->getCommandManager();
        auto* mv = sp->getMixerView();
        auto& edit = *sp->getEdit();
        sp->resized();     // la vraie taille de la fenêtre
        sp->getArrangeView()->getViewState().setSelectedTrack (find());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        saveSnapshot (*sp, outDir.getChildFile ("console.png"));

        const auto keys = cm.getKeyMappings()->getKeyPressesAssignedToCommand (CommandIDs::toggleChannelRack);
        const int heightWith = strip() != nullptr ? strip()->getHeight() : 0;

        cm.getKeyMappings()->keyPressed (juce::KeyPress ('e', 0, 0), sp.getComponent());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        const int heightWithout = strip() != nullptr ? strip()->getHeight() : 0;
        const bool hidden = ! mv->isRackShown() && (int) edit.state.getProperty ("docartMixerRack", 1) == 0 && ! mv->getRackButton().getToggleState()
                              && heightWithout >= heightWith;

        press (mv->getRackButton());
        const bool back = mv->isRackShown() && (int) edit.state.getProperty ("docartMixerRack", 0) == 1;

        // Console fermée : E l'ouvre avec les réglages de la voie
        cm.invokeDirectly (CommandIDs::toggleMixer, false);
        cm.invokeDirectly (CommandIDs::toggleChannelRack, false);
        const bool opens = sp->isMixerShown() && mv->isRackShown();

        auto fenetre = sp->getMenuForIndex (8, "Fenêtre"_fr);
        bool inMenu = false;

        for (juce::PopupMenu::MenuItemIterator it (fenetre, false); it.next();)
            inMenu = inMenu || it.getItem().itemID == CommandIDs::toggleChannelRack;

        check (keys.contains (juce::KeyPress ('e', 0, 0)) && hidden && back && opens && inMenu,
               "Touche E : réglages de la voie masqués (les tranches s'agrandissent, choix gardé dans la session), bouton : remis ; "
               "console fermée, E l'ouvre avec eux ; aussi dans Fenêtre"_fr);

        // Fermer la console : l'inspecteur revient
        cm.invokeDirectly (CommandIDs::toggleMixer, false);
        check (! sp->isMixerShown() && sp->getArrangeView()->isVisible(), "F3 : la console se ferme, la fenêtre projet revient"_fr);
        next();
    });

    // c7) La piste d'effet ajoutée pour le test : enlevée (Cmd+Z)
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        if (st->addedFx.isValid())
        {
            auto& edit = *sp->getEdit();

            for (int i = 0; i < 8 && te::findAudioTrackForID (edit, st->addedFx) != nullptr; ++i)
                edit.getUndoManager().undo();

            check (te::findAudioTrackForID (edit, st->addedFx) == nullptr, "Piste d'effet du test enlevée par Cmd+Z"_fr);
        }

        next();
    });

    // c8) Un projet vide : la console ne crée ni piste ni bus
    steps.push_back ([sp, check, outDir] (std::function<void()> next)
    {
        VocalSession::Settings s;
        s.name = "Console vide";
        auto folder = outDir.getChildFile ("console-vide");
        folder.createDirectory();
        const bool created = sp->createSessionForTest (s, folder);
        auto& cm = sp->getCommandManager();
        auto& edit = *sp->getEdit();
        const int pluginsBefore = te::getAllPlugins (edit, false).size();

        cm.invokeDirectly (CommandIDs::toggleMixer, false);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto* mv = sp->getMixerView();
        const bool empty = mv != nullptr && mv->getNumChannelStrips() == 0 && mv->getMasterStrip() != nullptr && mv->getRack().getTrack() == nullptr;
        cm.invokeDirectly (CommandIDs::toggleChannelRack, false);
        cm.invokeDirectly (CommandIDs::toggleChannelRack, false);
        cm.invokeDirectly (CommandIDs::toggleMixer, false);

        const bool noTracks = te::getAudioTracks (edit).isEmpty() && Tracks::getFolders (edit).isEmpty();
        const bool noBus = edit.getAuxBusName (0).isEmpty() && edit.getAuxBusName (1).isEmpty();
        check (created && empty && noTracks && noBus && te::getAllPlugins (edit, false).size() == pluginsBefore,
               "Projet vide : la console s'ouvre avec le seul Master, aucune piste, aucun bus, aucun effet créé"_fr);
        next();
    });
}
