// =============================================================================
//  Test automatique du routage et des groupes : plusieurs pistes sélectionnées (Cmd+clic, Maj+clic),
//  clic droit « Créer un groupe... », groupe réel (sortie des pistes, couleur, console), groupes d'effets
//  (Reverb, Delay, compression parallèle) avec envois, aucune boucle de son possible, envois éteints puis
//  rallumés au même niveau, copie des envois, pistes inutilisées supprimées (Cmd+Z), gardé dans la session,
//  et un projet vide reste vide.
// =============================================================================

#include "SelfTestKit.h"
#include "Tracks.h"
#include "Mixer.h"
#include "Routing.h"
#include "VocalSession.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace
{
    struct RoutingState
    {
        juce::File folder;
        juce::Array<te::EditItemID> voices;     // Voix 1 à 4
        te::EditItemID group, groupB, reverb;
        int reverbBus = -1;
    };

    juce::StringArray menuTexts (const juce::PopupMenu& m)
    {
        juce::StringArray texts;

        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.isNotEmpty() && ! it.getItem().isSectionHeader)
                texts.add (it.getItem().text);

        return texts;
    }

    bool menuItemEnabled (const juce::PopupMenu& m, const juce::String& startsWith)
    {
        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.startsWith (startsWith))
                return it.getItem().isEnabled;

        return false;
    }

    TrackHeader* findHeader (MainComponent& mc, te::Track& t)
    {
        if (auto av = mc.getArrangeView())
            for (auto c : av->getHeaders().getChildren())
                if (auto h = dynamic_cast<TrackHeader*> (c))
                    if (&h->getTrack() == &t)
                        return h;

        return nullptr;
    }

    bool hasPluginType (te::AudioTrack& t, const juce::String& type)
    {
        for (auto p : t.pluginList.getPlugins())
            if (p->getPluginType() == type)
                return true;

        return false;
    }

    bool near (float a, float b)  { return std::abs (a - b) < 0.05f; }

    void pump (int ms)  { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
}

void SelfTestKit::addRoutingTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<RoutingState>();
    auto vsOf = [sp] () -> EditViewState& { return sp->getArrangeView()->getViewState(); };
    auto track = [sp] (te::EditItemID id) { return sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), id) : nullptr; };
    auto voice = [st, track] (int i) { return i < st->voices.size() ? track (st->voices[i]) : nullptr; };

    // Ce qu'il faut pour la suite (sinon le test est sauté avec un échec, sans faire planter le studio)
    auto ready = [sp, st, track, voice, check] (int level, const juce::String& step)
    {
        bool ok = sp != nullptr && sp->getEdit() != nullptr && sp->getArrangeView() != nullptr;

        for (int i = 0; i < 4; ++i)
            ok = ok && voice (i) != nullptr;

        ok = ok && (level < 2 || track (st->group) != nullptr);
        ok = ok && (level < 3 || (track (st->reverb) != nullptr && st->reverbBus >= 0));
        ok = ok && (level < 4 || track (st->groupB) != nullptr);

        if (! ok)
            check (false, "Routage, "_fr + step + " : sauté, une piste ou un groupe de l'étape d'avant manque"_fr);

        return ok;
    };

    // r1) Un projet vide : aucun groupe ni bus ; puis 4 pistes (3 avec un clip, une vide)
    steps.push_back ([sp, st, check, info, vsOf, outDir] (std::function<void()> next)
    {
        info ("--- Routage et groupes ---");
        VocalSession::Settings s;
        s.name = "Routage";
        st->folder = outDir.getChildFile ("routage");
        st->folder.deleteRecursively();
        st->folder.createDirectory();
        const bool created = sp->createSessionForTest (s, st->folder);
        auto& edit = *sp->getEdit();
        pump (200);

        juce::PopupMenu m;
        RoutingActions::addMenuItems (m, vsOf(), false);
        const bool empty = te::getAudioTracks (edit).isEmpty() && edit.getAuxBusName (0).isEmpty() && Tracks::getGroupTracks (edit).isEmpty()
                             && Tracks::getUnusedTracks (edit).isEmpty();
        check (created && empty && ! menuItemEnabled (m, "Supprimer les pistes inutilis"_fr),
               "Projet vide : aucun groupe, aucun bus ; « Supprimer les pistes inutilisées (0) » grisé"_fr);

        auto tone = st->folder.getChildFile ("Routage 440.wav");
        writeTone (tone, 440.0, 2.0, 0.3f);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Voix";
        o.count = 4;
        o.inputName = "-";
        o.outputToMaster = true;
        auto made = Tracks::addTracks (edit, o, nullptr);
        st->voices.clear();

        for (int i = 0; i < made.size(); ++i)
        {
            st->voices.add (made[i]->itemID);

            if (i < 3)
                if (auto at = dynamic_cast<te::AudioTrack*> (made[i]))
                    if (auto wc = EditHelpers::insertAudioFile (*at, tone, 0_tp))
                        Lanes::placeNewClip (*at, *wc);
        }

        check (made.size() == 4 && Tracks::getGroupTracks (edit).isEmpty(),
               "4 pistes ajoutées (Voix 1 à 3 avec un clip, Voix 4 vide), aucun groupe créé tout seul"_fr);
        pump (300);
        next();
    });

    // r2) Sélectionner plusieurs pistes à la souris : Cmd+clic, Maj+clic ; le clic droit garde la sélection
    steps.push_back ([sp, st, check, info, vsOf, voice] (std::function<void()> next)
    {
        auto& vs = vsOf();
        auto* h1 = voice (0) != nullptr ? findHeader (*sp, *voice (0)) : nullptr;
        auto* h2 = voice (1) != nullptr ? findHeader (*sp, *voice (1)) : nullptr;
        auto* h3 = voice (2) != nullptr ? findHeader (*sp, *voice (2)) : nullptr;

        if (h1 == nullptr || h2 == nullptr || h3 == nullptr)
        {
            check (false, "Routage : les en-têtes des pistes Voix 1 à 3 existent"_fr);
            next();
            return;
        }

        const juce::Point<float> at { (float) h1->getWidth() - 6.0f, 6.0f };
        clickMouse (*h1, at);
        const bool one = vs.getSelectedTracks().size() == 1;

        clickMouse (*h3, at, juce::ModifierKeys::commandModifier);
        const bool cmd = vs.getSelectedTracks().size() == 2 && vs.isTrackSelected (*voice (0)) && vs.isTrackSelected (*voice (2))
                           && ! vs.isTrackSelected (*voice (1)) && vs.selectedTrackID == voice (2)->itemID;

        clickMouse (*h1, at);
        clickMouse (*h3, at, juce::ModifierKeys::shiftModifier);
        const bool shift = vs.getSelectedTracks().size() == 3 && vs.isTrackSelected (*voice (1));

        clickMouse (*h2, at, juce::ModifierKeys::commandModifier);
        const bool removed = vs.getSelectedTracks().size() == 2 && ! vs.isTrackSelected (*voice (1));
        clickMouse (*h2, at, juce::ModifierKeys::commandModifier);

        // Clic droit sur une piste déjà sélectionnée : les 3 restent sélectionnées
        sendMouse (*h1, MouseAction::down, at, at, {}, true);
        pump (100);
        juce::PopupMenu::dismissAllActiveMenus();
        pump (100);
        const bool rightKeeps = vs.getSelectedTracks().size() == 3 && vs.selectedTrackID == voice (0)->itemID;

        if (! (one && cmd && shift && removed && rightKeeps))
            info ("Détail : "_fr + juce::String ((int) one) + juce::String ((int) cmd) + juce::String ((int) shift) + juce::String ((int) removed)
                    + juce::String ((int) rightKeeps));

        check (one && cmd && shift && removed && rightKeeps,
               "Plusieurs pistes : Cmd+clic ajoute ou retire une piste, Maj+clic sélectionne jusqu'à elle, le clic droit garde la sélection"_fr);

        juce::PopupMenu m;
        RoutingActions::addMenuItems (m, vs, true);
        const auto texts = menuTexts (m);
        const bool french = texts.contains ("Créer un groupe pour les 3 pistes sélectionnées..."_fr)
                              && texts.contains ("Créer un groupe (vide)..."_fr)
                              && texts.contains ("Créer un groupe d'effets (envoi depuis 3 pistes)"_fr)
                              && texts.contains ("Reverb...") && texts.contains ("Delay...") && texts.contains ("Compression parallèle..."_fr)
                              && texts.contains ("Copier les envois de « Voix 1 » vers les 2 autres pistes"_fr)
                              && texts.contains ("Supprimer les pistes inutilisées (1)..."_fr);
        check (french, "Clic droit sur les pistes sélectionnées, en français : "_fr + texts.joinIntoString (" | "));
        next();
    });

    // r3) Créer un groupe pour les pistes sélectionnées : nom et couleur choisis, routage automatique, une seule action
    steps.push_back ([sp, st, check, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (1, "r3"))
        {
            next();
            return;
        }

        auto& vs = vsOf();
        auto& edit = vs.edit;
        auto& um = edit.getUndoManager();
        um.beginNewTransaction();
        const auto colour = juce::Colour (0xffd04040);
        const auto text = RoutingActions::createGroupNow (vs, "Chœurs"_fr, colour, true);
        auto* g = vs.getSelectedTrack();
        st->group = g != nullptr ? g->itemID : te::EditItemID();

        bool routed = g != nullptr && Tracks::isGroupTrack (*g);

        for (int i = 0; i < 3; ++i)
            routed = routed && voice (i) != nullptr && voice (i)->getOutput().getDestinationTrack() == g;

        routed = routed && voice (3)->getOutput().getDestinationTrack() == nullptr;
        check (routed && g->getName() == "Chœurs"_fr && g->getColour() == colour && Tracks::getOutputName (*g) == "Master"
                 && Tracks::getSources (*g).size() == 3 && text.contains ("3 pistes y envoient"),
               "Groupe « Chœurs » (rouge) créé : Voix 1 à 3 y sortent toutes seules, le groupe sort vers le Master. Message : "_fr + text);

        // Une seule action à annuler, puis refaire
        um.undo();
        const bool undone = track (st->group) == nullptr && voice (0)->getOutput().getDestinationTrack() == nullptr
                              && voice (2)->getOutput().getDestinationTrack() == nullptr;
        um.redo();
        g = track (st->group);
        const bool redone = g != nullptr && voice (1)->getOutput().getDestinationTrack() == g;
        check (undone && redone, "Cmd+Z annule d'un coup le groupe et les sorties des 3 pistes ; Rétablir les remet"_fr);
        next();
    });

    // r4) Le groupe est une vraie tranche : couper, solo, volume, panoramique, vumètre, inserts, envois ; sortie affichée
    steps.push_back ([sp, st, check, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (2, "r4"))
        {
            next();
            return;
        }

        auto* g = track (st->group);
        auto& cm = sp->getCommandManager();

        if (g == nullptr)
        {
            check (false, "Routage : le groupe « Chœurs » existe"_fr);
            next();
            return;
        }

        if (! sp->isMixerShown())
            cm.invokeDirectly (CommandIDs::toggleMixer, false);

        pump (300);
        auto* mv = sp->getMixerView();
        auto* gs = mv->findStrip (*g);
        auto* vstrip = mv->findStrip (*voice (0));

        if (gs == nullptr || vstrip == nullptr)
        {
            check (false, "Console : les tranches du groupe et de Voix 1 existent"_fr);
            next();
            return;
        }

        const bool display = vstrip->getOutputText().contains ("Chœurs"_fr) && gs->getOutputText().contains ("Master")
                               && gs->getMeter().isVisible() && gs->getMeter().getHeight() > 20;

        g->setMute (true);
        const bool mutedOnly = g->isMuted (false) && ! voice (0)->isMuted (true);
        g->setMute (false);
        g->setSolo (true);
        const bool soloFollows = voice (0)->isSolo (true) && ! voice (3)->isSolo (true);
        g->setSolo (false);

        gs->getFader().setValue (Mixer::dbToFaderPosition (-5.0f), juce::sendNotificationSync);
        auto vol = g->getVolumePlugin();
        const bool fader = vol != nullptr && std::abs (vol->getVolumeDb() + 5.0f) < 0.2f;
        gs->getPan().setValue (-0.5, juce::sendNotificationSync);
        const bool panned = vol != nullptr && std::abs (vol->getPan() + 0.5f) < 0.05f;

        // Un insert dans le groupe, comme une piste
        const int pluginsBefore = g->pluginList.size();
        g->pluginList.insertPlugin (g->edit.getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {}), 0, nullptr);
        const bool insert = g->pluginList.size() == pluginsBefore + 1 && gs->getInserts().isVisible() && gs->getSends() != nullptr;

        check (display && mutedOnly && soloFollows && fader && panned && insert,
               "Groupe dans la console : sortie affichée (Voix 1 vers « Chœurs », groupe vers Master), couper ne coupe que le groupe, "
               "solo du groupe fait entendre ses pistes, volume -5 dB, panoramique, insert et envois comme une piste"_fr);

        // Le vumètre du groupe bouge vraiment quand on lit le son des pistes.
        // D'abord, laisser le moteur reconstruire le son avec la Reverb ajoutée (sinon la carte son
        // simulée du test peut faire passer le son dans l'effet avant qu'il soit prêt).
        juce::Timer::callAfterDelay (400, [sp, st, check, next, track]
        {
            if (sp == nullptr)
                return;

            auto* g = track (st->group);

            if (g == nullptr)
            {
                check (false, "Routage : le groupe « Chœurs » existe encore avant la lecture"_fr);
                next();
                return;
            }

            auto& transport = g->edit.getTransport();
            transport.ensureContextAllocated (true);
            transport.looping = false;
            transport.setPosition (te::TimePosition::fromSeconds (0.5));
            transport.play (false);
            pumpAudio (sp->getEngine(), 0.4);

        juce::Timer::callAfterDelay (120, [sp, st, check, next, track]
        {
            if (sp == nullptr)
                return;

            pumpAudio (sp->getEngine(), 0.2);

            juce::Timer::callAfterDelay (120, [sp, st, check, next, track]
            {
                if (sp == nullptr)
                    return;

                auto* g = track (st->group);
                auto* gs = g != nullptr ? sp->getMixerView()->findStrip (*g) : nullptr;
                const float db = gs != nullptr ? gs->getMeter().getLeftDb() : -100.0f;
                sp->getEdit()->getTransport().stop (false, false);
                check (db > -40.0f, "Vumètre réel du groupe pendant la lecture ("_fr + juce::String (db, 1) + " dB)");
                next();
            });
        });
        });
    });

    // r5) Aucune boucle de son : refusée, avec un message clair
    steps.push_back ([sp, st, check, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (2, "r5"))
        {
            next();
            return;
        }

        auto& vs = vsOf();
        auto* g = track (st->group);
        vs.edit.getUndoManager().beginNewTransaction();
        vs.setSelectedTrack (g);
        RoutingActions::createGroupNow (vs, "Bus final", {}, false);
        auto* b = vs.getSelectedTrack();
        st->groupB = b != nullptr ? b->itemID : te::EditItemID();

        const bool chained = b != nullptr && Tracks::setOutput (*g, b) && g->getOutput().getDestinationTrack() == b;
        const bool refused = b != nullptr && ! Tracks::setOutput (*b, g) && b->getOutput().getDestinationTrack() == nullptr
                               && ! Tracks::getPossibleOutputs (*b).contains (g) && ! Tracks::setOutput (*g, g)
                               && ! Tracks::setOutput (*b, voice (0)) ;
        const auto message = b != nullptr ? Tracks::describeLoop (*b, *g) : juce::String();
        check (chained && refused && message.contains ("boucle") && message.contains ("rien n'a été changé"_fr),
               "Pas de retour de son : « Chœurs » → « Bus final » accepté, « Bus final » → « Chœurs » refusé. Message : "_fr + message);
        next();
    });

    // r6) Groupe d'effets : Reverb pour Voix 1 et 2, envois à -12 dB, retour affiché et changeable
    steps.push_back ([sp, st, check, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (2, "r6"))
        {
            next();
            return;
        }

        auto& vs = vsOf();
        auto& um = vs.edit.getUndoManager();
        um.beginNewTransaction();
        vs.setSelectedTrack (voice (0));
        vs.toggleTrackSelection (*voice (1));
        const auto kinds = RoutingActions::getFxKinds();
        const auto text = RoutingActions::createFxGroupNow (vs, kinds[0], "Reverb voix", juce::Colours::blue, true);
        auto* fx = vs.getSelectedTrack();
        st->reverb = fx != nullptr ? fx->itemID : te::EditItemID();
        st->reverbBus = fx != nullptr ? Tracks::getFxBus (*fx) : -1;
        const int bus = st->reverbBus;

        const bool made = fx != nullptr && Tracks::isFxTrack (*fx) && bus >= 0 && hasPluginType (*fx, te::ReverbPlugin::xmlTypeName)
                            && near (Tracks::getSendDb (*voice (0), bus), RoutingActions::defaultSendDb)
                            && near (Tracks::getSendDb (*voice (1), bus), RoutingActions::defaultSendDb)
                            && Tracks::getSendDb (*voice (2), bus) < -99.0f;
        const bool returnShown = fx != nullptr && Tracks::getOutputName (*fx) == "Chœurs"_fr && text.contains ("son retour va vers « Chœurs »"_fr);
        const bool changed = fx != nullptr && Tracks::setOutput (*fx, nullptr) && Tracks::getOutputName (*fx) == "Master";

        check (made && returnShown && changed,
               "Groupe d'effets « Reverb voix » : la Reverb y entre, Voix 1 et 2 y envoient à -12 dB, retour vers « Chœurs » "
               "(là où sortent les pistes), changé vers le Master. Message : "_fr + text);

        // Le retour va dans « Chœurs », et « Chœurs » ne peut plus envoyer vers cette Reverb (boucle)
        bool loopSend = false;

        if (fx != nullptr)
        {
            Tracks::setOutput (*fx, track (st->group));
            auto* g = track (st->group);
            loopSend = Tracks::wouldLoopSend (*g, bus) && ! Tracks::setSendDb (*g, bus, -10.0f) && Tracks::getSendDb (*g, bus) < -99.0f
                         && Tracks::getSendLevelDb (*g, bus) < -99.0f
                         && ! Tracks::wouldLoopSend (*voice (3), bus);
            Tracks::setOutput (*fx, nullptr);
        }

        check (loopSend, "Pas de retour de son : la Reverb revient dans « Chœurs », donc « Chœurs » ne peut pas y envoyer (refusé, rien créé)"_fr);

        // Delay et compression parallèle : chacun avec son vrai effet
        um.beginNewTransaction();
        vs.setSelectedTrack (voice (2));
        RoutingActions::createFxGroupNow (vs, kinds[1], "Delay test", {}, true);
        auto* delay = vs.getSelectedTrack();
        um.beginNewTransaction();
        vs.setSelectedTrack (voice (2));
        RoutingActions::createFxGroupNow (vs, kinds[2], "Comp parallèle"_fr, {}, true);
        auto* comp = vs.getSelectedTrack();
        const bool kindsOk = delay != nullptr && comp != nullptr && delay != comp
                               && hasPluginType (*delay, te::DelayPlugin::xmlTypeName) && hasPluginType (*comp, FxCompPlugin::xmlTypeName)
                               && near (Tracks::getSendDb (*voice (2), Tracks::getFxBus (*delay)), RoutingActions::defaultSendDb)
                               && near (Tracks::getSendDb (*voice (2), Tracks::getFxBus (*comp)), RoutingActions::defaultSendDb);
        um.undo();
        um.undo();
        const bool gone = te::getAudioTracks (vs.edit).size() == 7 && Tracks::getFxTracks (vs.edit).size() == 1;
        check (kindsOk && gone, "Groupes d'effets Delay et compression parallèle : leur effet y entre, Voix 3 y envoie ; Cmd+Z les enlève"_fr);
        next();
    });

    // r7) Envois : éteint puis rallumé au même niveau (aussi au clic dans la console), pré/post-fader, copie d'envoi
    steps.push_back ([sp, st, check, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (3, "r7"))
        {
            next();
            return;
        }

        auto& vs = vsOf();
        auto& um = vs.edit.getUndoManager();
        const int bus = st->reverbBus;
        auto* v1 = voice (0);
        um.beginNewTransaction();
        Tracks::setSendDb (*v1, bus, -9.0f);
        Tracks::setSendOn (*v1, bus, false);
        const bool off = ! Tracks::isSendOn (*v1, bus) && Tracks::getSendDb (*v1, bus) < -99.0f && near (Tracks::getSendLevelDb (*v1, bus), -9.0f);
        Tracks::setSendOn (*v1, bus, true);
        const bool on = Tracks::isSendOn (*v1, bus) && near (Tracks::getSendDb (*v1, bus), -9.0f);

        // Dans la console : clic sur le nom de l'envoi (réglages de la voie de Voix 1)
        vs.setSelectedTrack (v1);
        pump (300);
        bool clicked = false;

        if (auto* sends = sp->getMixerView()->getRack().getSends())
        {
            const int row = sends->getFxTracks().indexOf (track (st->reverb));

            if (row >= 0)
            {
                const auto y = (float) sends->getBarArea (row).getCentreY();
                clickMouse (*sends, { 8.0f, y });
                const bool clickOff = ! Tracks::isSendOn (*v1, bus) && near (Tracks::getSendLevelDb (*v1, bus), -9.0f);
                clickMouse (*sends, { 8.0f, y });
                clicked = clickOff && Tracks::isSendOn (*v1, bus) && near (Tracks::getSendDb (*v1, bus), -9.0f);
            }
        }

        check (off && on && clicked, "Envoi éteint puis rallumé : il revient à -9 dB (aussi au clic sur son nom dans la console)"_fr);

        // Pré-fader, puis copie des envois de Voix 1 vers Voix 3 et Voix 4 (sélectionnées)
        bool pre = false;

        if (auto send = VocalSession::getSend (*v1, bus))
        {
            Mixer::setSendPreFader (*v1, *send, true);
            pre = Mixer::isSendPreFader (*v1, *send);
        }

        vs.setSelectedTrack (voice (2));
        vs.toggleTrackSelection (*voice (3));
        vs.toggleTrackSelection (*v1);
        juce::PopupMenu m;
        RoutingActions::addMenuItems (m, vs, true);
        const bool inMenu = menuTexts (m).contains ("Copier les envois de « Voix 1 » vers les 2 autres pistes"_fr);
        RoutingActions::copySendsToSelection (vs);

        bool copied = true;

        for (int i : { 2, 3 })
        {
            auto send = VocalSession::getSend (*voice (i), bus);
            copied = copied && send != nullptr && near (Tracks::getSendDb (*voice (i), bus), -9.0f) && Mixer::isSendPreFader (*voice (i), *send);
        }

        um.undo();
        const bool undone = Tracks::getSendDb (*voice (2), bus) < -99.0f && Tracks::getSendDb (*voice (3), bus) < -99.0f
                              && near (Tracks::getSendDb (*v1, bus), -9.0f);
        check (pre && inMenu && copied && undone,
               "Envoi pré-fader ; « Copier les envois de Voix 1 » vers Voix 3 et Voix 4 (niveau et pré-fader gardés) ; Cmd+Z annule la copie"_fr);
        next();
    });

    // r8) Supprimer les pistes inutilisées : compte exact, confirmation, Cmd+Z
    steps.push_back ([sp, st, check, info, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (3, "r8"))
        {
            next();
            return;
        }

        auto& vs = vsOf();
        auto& um = vs.edit.getUndoManager();
        um.beginNewTransaction();
        vs.setSelectedTrack (nullptr);
        RoutingActions::createGroupNow (vs, "Groupe inutile", {}, false);
        um.beginNewTransaction();
        RoutingActions::createFxGroupNow (vs, RoutingActions::getFxKinds()[1], "Delay inutile", {}, false);

        const auto unused = Tracks::getUnusedTracks (vs.edit);
        juce::StringArray names;

        for (auto t : unused)
            names.add (t->getName());

        names.sort (true);
        const bool exact = names.joinIntoString (",") == "Delay inutile,Groupe inutile,Voix 4";

        juce::PopupMenu m;
        RoutingActions::addMenuItems (m, vs, false);
        const bool inMenu = menuTexts (m).contains ("Supprimer les pistes inutilisées (3)..."_fr);
        check (exact && inMenu, "Pistes inutilisées : exactement 3 ("_fr + names.joinIntoString (", ")
                                  + ") ; « Bus final », « Chœurs », « Reverb voix » et Voix 1 à 3 sont utilisés"_fr);

        // La confirmation : Annuler ne supprime rien
        const int before = te::getAudioTracks (vs.edit).size();
        RoutingActions::askDeleteUnused (vs);
        pump (200);
        juce::AlertWindow* box = nullptr;

        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto aw = dynamic_cast<juce::AlertWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)))
                box = aw;

        const bool asked = box != nullptr && box->getName() == "Supprimer les pistes inutilisées"_fr
                             && box->getButton ("Supprimer 3 pistes") != nullptr && box->getButton ("Annuler") != nullptr;

        if (box != nullptr)
            box->exitModalState (0);

        pump (200);
        const bool kept = te::getAudioTracks (vs.edit).size() == before;
        check (asked && kept, "Confirmation avant de supprimer (boutons « Supprimer 3 pistes » / « Annuler ») ; Annuler ne supprime rien"_fr);

        um.beginNewTransaction();
        const auto text = RoutingActions::deleteUnusedNow (vs);
        const bool deleted = te::getAudioTracks (vs.edit).size() == before - 3 && voice (3) == nullptr && voice (0) != nullptr
                               && track (st->group) != nullptr && track (st->reverb) != nullptr && Tracks::getUnusedTracks (vs.edit).isEmpty();
        um.undo();
        const bool back = te::getAudioTracks (vs.edit).size() == before && voice (3) != nullptr && Tracks::getUnusedTracks (vs.edit).size() == 3;
        check (deleted && back, "Supprimées : "_fr + text + " ; Cmd+Z les remet toutes les 3"_fr);

        // On les enlève pour la suite (Voix 4 reste)
        um.undo();
        um.undo();
        info ("Pistes après le test : "_fr + juce::String (te::getAudioTracks (vs.edit).size()));
        next();
    });

    // r9) Cmd+G et le menu Projet ; gardé dans la session (enregistrer, rouvrir)
    steps.push_back ([sp, st, check, vsOf, voice, track, ready] (std::function<void()> next)
    {
        if (! ready (4, "r9"))
        {
            next();
            return;
        }

        auto& cm = sp->getCommandManager();
        const auto keys = cm.getKeyMappings()->getKeyPressesAssignedToCommand (CommandIDs::groupSelectedTracks);
        auto projet = sp->getMenuForIndex (2, "Projet");
        bool group = false, unused = false;

        for (juce::PopupMenu::MenuItemIterator it (projet, true); it.next();)
        {
            group = group || it.getItem().itemID == CommandIDs::groupSelectedTracks;
            unused = unused || it.getItem().itemID == CommandIDs::deleteUnusedTracks;
        }

        check (keys.contains (juce::KeyPress ('g', juce::ModifierKeys::commandModifier, 0)) && group && unused,
               "Cmd+G : créer un groupe pour les pistes sélectionnées ; aussi dans le menu Projet, avec « Supprimer les pistes inutilisées »"_fr);

        // Enregistrer, rouvrir : sorties, groupes, couleur, envoi éteint (son niveau gardé), pré-fader
        auto* v2 = voice (1);
        Tracks::setSendOn (*v2, st->reverbBus, false);
        te::EditFileOperations (*sp->getEdit()).save (false, true, false);
        const bool reopened = sp->reopenSessionForTest();
        pump (300);
        auto* g = track (st->group);
        auto* b = track (st->groupB);
        auto* fx = track (st->reverb);
        const int bus = st->reverbBus;
        bool kept = reopened && g != nullptr && b != nullptr && fx != nullptr && voice (0) != nullptr && voice (1) != nullptr;

        if (kept)
        {
            auto send = VocalSession::getSend (*voice (0), bus);
            kept = voice (0)->getOutput().getDestinationTrack() == g && g->getOutput().getDestinationTrack() == b
                     && g->getColour() == juce::Colour (0xffd04040) && Tracks::getFxBus (*fx) == bus
                     && hasPluginType (*fx, te::ReverbPlugin::xmlTypeName)
                     && near (Tracks::getSendDb (*voice (0), bus), -9.0f) && send != nullptr && Mixer::isSendPreFader (*voice (0), *send)
                     && ! Tracks::isSendOn (*voice (1), bus) && near (Tracks::getSendLevelDb (*voice (1), bus), RoutingActions::defaultSendDb);
            Tracks::setSendOn (*voice (1), bus, true);
            kept = kept && near (Tracks::getSendDb (*voice (1), bus), RoutingActions::defaultSendDb);
        }

        check (kept, "Enregistré puis rouvert : sorties vers « Chœurs » puis « Bus final », couleur, Reverb, envois (pré-fader, "
                     "éteint avec son niveau gardé, rallumé à -12 dB)"_fr);

        if (sp->isMixerShown())
            cm.invokeDirectly (CommandIDs::toggleMixer, false);

        next();
    });
}
