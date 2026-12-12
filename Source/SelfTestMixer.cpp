// =============================================================================
//  Test automatique de l'étape 6 : la console
//  Console (F3), faders, panoramique, Mute, effets en insert (ajouter, contourner,
//  ordre, supprimer), effets du Master, envois (niveau, pré / post-fader),
//  sorties, vumètres, plugin AU d'Apple sur Mac. On écoute les rendus.
// =============================================================================

#include "SelfTestKit.h"

using namespace SelfTestKit;

namespace
{
    struct MixerTestState
    {
        te::EditItemID trackID;
        int renderCount = 0;
    };
}

void SelfTestKit::addMixerTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<MixerTestState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };
    auto command = [sp] (int id) { sp->getCommandManager().invokeDirectly (id, false); };
    auto strip = [sp, track] () -> ChannelStrip* { auto t = track(); return t != nullptr && sp->getMixerView() != nullptr ? sp->getMixerView()->findStrip (*t) : nullptr; };

    /** Rendu de la piste de test (avec les effets du Master), puis vérifications. */
    auto render = [sp, st, outDir, track] (std::function<void (juce::File)> then)
    {
        auto f = outDir.getChildFile ("rendu-console-" + juce::String (++st->renderCount) + ".wav");
        juce::Array<te::Track*> tracks;

        if (auto t = track())
            tracks.add (t);

        renderTracks (*sp->getEdit(), tracks, 4.0, f, [sp, f, then] (bool) { if (sp != nullptr) then (f); });
    };

    auto peak = [sp] (const juce::File& f) { return peakBetween (sp->getEngine(), f, 1.0, 3.0); };
    auto chan = [sp] (const juce::File& f, int ch) { return channelPeakBetween (sp->getEngine(), f, ch, 1.0, 3.0); };
    auto level = [] (float v) { return juce::String (v, 3); };

    auto builtIn = [] (const char* type)
    {
        juce::String t (type);
        return [t] (te::Edit& e) -> te::Plugin::Ptr { return e.getPluginCache().createNewPlugin (t, {}); };
    };

    //==============================================================================
    // m1) Une piste de test, puis la console (F3)
    steps.push_back ([sp, st, check, command] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto tone = sp->getSessionFile().getParentDirectory().getChildFile ("Console 440.wav");
        writeTone (tone, 440.0, 4.0, 0.5f);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Console";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);

        if (! created.isEmpty())
        {
            st->trackID = created[0]->itemID;

            if (auto t = dynamic_cast<te::AudioTrack*> (created[0]))
                if (auto c = EditHelpers::insertAudioFile (*t, tone, 0_tp))
                    Lanes::placeNewClip (*t, *c);
        }

        command (CommandIDs::toggleMixer);
        check (sp->isMixerShown() && sp->getMixerView()->isVisible() && ! sp->getArrangeView()->isVisible(),
               "Étape 6 : touche F3, la console remplace la fenêtre projet"_fr);

        juce::Timer::callAfterDelay (400, next);
    });

    steps.push_back ([sp, check, track, strip, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* mixer = sp->getMixerView();
        check (mixer->getNumChannelStrips() == Mixer::getStripTracks (edit).size() && strip() != nullptr,
               "Une tranche par piste, groupe et piste d'effet ("_fr + juce::String (mixer->getNumChannelStrips()) + " tranches)");
        check (mixer->getNumInputStrips() == EditHelpers::getWaveInputsFor (edit, false).size(),
               "Une tranche par entrée de la carte son ("_fr + juce::String (mixer->getNumInputStrips()) + ")");
        check (mixer->getMasterStrip() != nullptr, "La tranche du Master est là"_fr);

        juce::Timer::callAfterDelay (500, [sp, check, outDir, next]
        {
            if (sp == nullptr)
                return;

            check (saveSnapshot (*sp, outDir.getChildFile ("capture-console.png")), "Capture de la console (capture-console.png)");
            next();
        });
    });

    // m2) Le fader : -6 dB, le son est moitié moins fort ; Annuler / Rétablir
    steps.push_back ([sp, check, track, strip, command, render, peak, level] (std::function<void()> next)
    {
        auto s = strip();
        auto t = track();

        if (s == nullptr || t == nullptr)
        {
            check (false, "Tranche de la piste de test introuvable");
            next();
            return;
        }

        render ([sp, check, track, strip, command, render, peak, level, next] (juce::File before)
        {
            auto s2 = strip();
            auto t2 = track();
            check (std::abs (peak (before) - 0.5f) < 0.02f, "Rendu au départ : crête "_fr + level (peak (before)));

            if (s2->getFader().onDragStart)
                s2->getFader().onDragStart();

            s2->getFader().setValue (Mixer::dbToFaderPosition (-6.0f), juce::sendNotificationSync);
            check (std::abs (t2->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.15f,
                   "Fader à -6 dB : volume de la piste "_fr + Mixer::formatDb (t2->getVolumePlugin()->getVolumeDb()) + " dB");

            auto& um = sp->getEdit()->getUndoManager();
            const auto undoName = um.getUndoDescription();
            command (CommandIDs::undo);
            const float undone = t2->getVolumePlugin()->getVolumeDb();
            const bool couldRedo = um.canRedo();
            const auto redoName = um.getRedoDescription();
            command (CommandIDs::redo);
            check (std::abs (undone) < 0.15f && std::abs (t2->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.15f,
                   "Annuler puis Rétablir le fader (après Annuler : "_fr + Mixer::formatDb (undone) + " dB, après Rétablir : "_fr
                     + Mixer::formatDb (t2->getVolumePlugin()->getVolumeDb()) + " dB ; annuler « " + undoName + " », rétablir « "_fr
                     + redoName + " » " + (couldRedo ? "possible" : "impossible") + ")");

            render ([check, peak, level, next] (juce::File after)
            {
                check (std::abs (peak (after) - 0.25f) < 0.02f, "Rendu avec le fader à -6 dB : crête "_fr + level (peak (after)));
                next();
            });
        });
    });

    // m3) Le panoramique tout à gauche, puis Mute
    steps.push_back ([sp, check, track, strip, render, chan, peak, level] (std::function<void()> next)
    {
        strip()->getPan().setValue (-1.0, juce::sendNotificationSync);
        check (track()->getVolumePlugin()->getPan() < -0.99f, "Panoramique tout à gauche"_fr);

        render ([sp, check, track, strip, render, chan, peak, level, next] (juce::File f)
        {
            check (chan (f, 0) > 0.1f && chan (f, 1) < 0.01f,
                   "Rendu : le son est à gauche ("_fr + level (chan (f, 0)) + "), rien à droite (" + level (chan (f, 1)) + ")");
            strip()->getPan().setValue (0.0, juce::sendNotificationSync);

            strip()->getMuteButton().onClick();
            check (track()->isMuted (false), "Bouton M de la tranche : piste coupée"_fr);

            render ([check, track, strip, peak, level, next] (juce::File f2)
            {
                check (peak (f2) < 0.001f, "Rendu : piste coupée, silence ("_fr + level (peak (f2)) + ")");
                strip()->getMuteButton().onClick();
                check (! track()->isMuted (false), "Bouton M encore : la piste revient"_fr);
                next();
            });
        });
    });

    // m4) Effet en insert : filtre passe-bas à 100 Hz, le son de 440 Hz s'éteint ; contourner ; ordre ; supprimer
    steps.push_back ([sp, check, track, strip, render, peak, level, builtIn] (std::function<void()> next)
    {
        auto& inserts = strip()->getInserts();
        auto lp = inserts.addEffect (builtIn (te::LowPassPlugin::xmlTypeName), 0);

        if (auto l = dynamic_cast<te::LowPassPlugin*> (lp.get()))
        {
            l->mode = "lowpass";
            l->frequency->setParameter (100.0f, juce::sendNotificationSync);
        }

        check (lp != nullptr && Mixer::getInserts (track()->pluginList).getFirst() == lp.get()
                 && track()->pluginList.indexOf (lp.get()) < track()->pluginList.indexOf (track()->getVolumePlugin()),
               "Effet ajouté dans la case 1, avant le volume de la piste (insert pré-fader)"_fr);
        check (lp != nullptr && lp->windowState != nullptr && lp->windowState->isWindowShowing(), "La fenêtre de l'effet s'ouvre"_fr);

        if (lp != nullptr)
            lp->hideWindowForShutdown();

        render ([sp, check, track, strip, render, peak, level, builtIn, next] (juce::File f)
        {
            check (peak (f) < 0.08f, "Rendu avec le passe-bas à 100 Hz : le 440 Hz est très atténué ("_fr + level (peak (f)) + ")");

            // Clic sur le petit rond de la case : contourner (bypass)
            auto& inserts = strip()->getInserts();
            sendMouse (inserts, MouseAction::down, { 8.0f, 9.0f }, { 8.0f, 9.0f });
            auto lp2 = Mixer::getInserts (track()->pluginList).getFirst();
            check (lp2 != nullptr && ! lp2->isEnabled(), "Clic sur le rond de la case : effet contourné (bypass)"_fr);

            render ([sp, check, track, strip, peak, level, builtIn, next] (juce::File f2)
            {
                check (std::abs (peak (f2) - 0.25f) < 0.02f, "Rendu avec l'effet contourné : le son revient ("_fr + level (peak (f2)) + ")");

                auto& ins = strip()->getInserts();
                auto first = Mixer::getInserts (track()->pluginList).getFirst();
                first->setEnabled (true);

                auto comp = ins.addEffect (builtIn (te::CompressorPlugin::xmlTypeName), 1);

                if (comp != nullptr)
                    comp->hideWindowForShutdown();

                auto names = [track]
                {
                    juce::StringArray n;
                    for (auto p : Mixer::getInserts (track()->pluginList))
                        n.add (p->getPluginType());
                    return n.joinIntoString (",");
                };

                const auto before = names();
                sp->getEdit()->getUndoManager().beginNewTransaction ("Monter l'effet");
                Mixer::moveInsert (*comp, -1);
                const auto after = names();
                check (before == "lowpass,compressor" && after == "compressor,lowpass",
                       "Deux effets, puis « Monter » : le compresseur passe avant le filtre ("_fr + after + ")");

                sp->getEdit()->getUndoManager().beginNewTransaction ("Supprimer l'effet");
                Mixer::removeInsert (*Mixer::getInserts (track()->pluginList)[1]);
                check (names() == "compressor", "Supprimer le filtre : il reste le compresseur"_fr);
                sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
                check (names() == "compressor,lowpass", "Annuler : le filtre revient"_fr);
                sp->getEdit()->getUndoManager().beginNewTransaction ("Supprimer l'effet");
                Mixer::removeInsert (*Mixer::getInserts (track()->pluginList)[1]);
                next();
            });
        });
    });

    // m5) Pistes d'effet, envois, sorties
    steps.push_back ([sp, check, track, strip, builtIn] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto reverb = VocalSession::findTrack (edit, VocalSession::Role::reverb);

        if (auto rs = reverb != nullptr ? sp->getMixerView()->findStrip (*reverb) : nullptr)
        {
            auto eq = rs->getInserts().addEffect (builtIn (te::EqualiserPlugin::xmlTypeName), 5);

            if (eq != nullptr)
                eq->hideWindowForShutdown();

            int returnIndex = -1;

            for (int i = 0; i < reverb->pluginList.size(); ++i)
                if (dynamic_cast<te::AuxReturnPlugin*> (reverb->pluginList[i]) != nullptr)
                    returnIndex = i;

            const int eqIndex = reverb->pluginList.indexOf (eq.get());
            check (eq != nullptr && returnIndex >= 0 && eqIndex > returnIndex && eqIndex < reverb->pluginList.indexOf (reverb->getVolumePlugin()),
                   "Piste d'effet : un effet ajouté va après le retour d'effet et avant le volume (il traite bien le son reçu)"_fr);

            edit.getUndoManager().beginNewTransaction ("Supprimer l'effet");
            Mixer::removeInsert (*eq);
        }
        else
        {
            check (false, "Tranche de la Reverb introuvable"_fr);
        }

        // Envoi : glisser sur la barre de la première piste d'effet
        auto s = strip();
        auto sends = s->getSends();

        if (sends != nullptr && sends->getNumRows() > 0)
        {
            auto fx = sends->getFxTracks()[0];
            const int bus = Tracks::getFxBus (*fx);
            auto bar = sends->getBarArea (0);
            const float x = (float) bar.getX() + (float) bar.getWidth() * Mixer::dbToFaderPosition (-6.0f);
            sendMouse (*sends, MouseAction::down, { x, (float) bar.getCentreY() }, { x, (float) bar.getCentreY() });
            sendMouse (*sends, MouseAction::up, { x, (float) bar.getCentreY() }, { x, (float) bar.getCentreY() });

            const float db = Tracks::getSendDb (*track(), bus);
            check (std::abs (db + 6.0f) < 0.6f, "Envoi vers « "_fr + fx->getName() + " » réglé à la souris : " + Mixer::formatDb (db) + " dB");

            auto send = VocalSession::getSend (*track(), bus);
            check (send != nullptr && ! Mixer::isSendPreFader (*track(), *send), "L'envoi est post-fader au départ (après le volume)"_fr);

            edit.getUndoManager().beginNewTransaction ("Envoi pré-fader"_fr);
            Mixer::setSendPreFader (*track(), *send, true);
            check (Mixer::isSendPreFader (*track(), *send), "Envoi passé en pré-fader (avant le volume)"_fr);
            Mixer::setSendPreFader (*track(), *send, false);
            check (! Mixer::isSendPreFader (*track(), *send), "Envoi repassé en post-fader"_fr);

            // Clic sur le nom : couper l'envoi
            sendMouse (*sends, MouseAction::down, { 10.0f, 9.0f }, { 10.0f, 9.0f });
            check (Tracks::getSendDb (*track(), bus) < -99.0f, "Clic sur le nom de l'envoi : envoi coupé"_fr);
        }
        else
        {
            check (false, "Pas d'envoi sur la tranche de test"_fr);
        }

        // Sortie vers le Bus Voix
        auto bus = VocalSession::findTrack (edit, VocalSession::Role::bus);
        edit.getUndoManager().beginNewTransaction ("Sortie");
        Tracks::setOutput (*track(), bus);

        // La console peut se reconstruire juste après : on attend que la tranche affiche la nouvelle sortie
        waitFor ([sp, strip] { return sp != nullptr && strip() != nullptr && strip()->getOutputText().contains ("Bus Voix"); }, 3.0,
                 [sp, check, track, strip, next] (bool)
        {
            if (sp == nullptr)
                return;

            check (track()->getOutput().getDestinationTrack() != nullptr && strip() != nullptr && strip()->getOutputText().contains ("Bus Voix"),
                   "Sortie vers le Bus Voix : la tranche l'affiche (« "_fr + (strip() != nullptr ? strip()->getOutputText() : juce::String()) + " »)");
            Tracks::setOutput (*track(), nullptr);
            next();
        });
    });

    // m6) Le Master : fader à -6 dB (le son baisse encore de moitié), puis un effet sur le Master
    steps.push_back ([sp, check, render, peak, level, builtIn] (std::function<void()> next)
    {
        auto* master = sp->getMixerView()->getMasterStrip();
        master->getFader().setValue (Mixer::dbToFaderPosition (-6.0f), juce::sendNotificationSync);
        check (std::abs (sp->getEdit()->getMasterVolumePlugin()->getVolumeDb() + 6.0f) < 0.15f, "Fader du Master à -6 dB"_fr);

        render ([sp, check, render, peak, level, builtIn, next] (juce::File f)
        {
            check (std::abs (peak (f) - 0.125f) < 0.015f, "Rendu : piste à -6 dB puis Master à -6 dB, crête "_fr + level (peak (f)) + " (0,125 attendu)");
            auto* m = sp->getMixerView()->getMasterStrip();
            m->getFader().setValue (Mixer::dbToFaderPosition (0.0f), juce::sendNotificationSync);

            auto lp = m->getInserts().addEffect (builtIn (te::LowPassPlugin::xmlTypeName), 0);

            if (auto l = dynamic_cast<te::LowPassPlugin*> (lp.get()))
            {
                l->mode = "lowpass";
                l->frequency->setParameter (100.0f, juce::sendNotificationSync);
                l->hideWindowForShutdown();
            }

            check (Mixer::getInserts (sp->getEdit()->getMasterPluginList()).size() == 1, "Effet ajouté sur le Master"_fr);

            render ([sp, check, peak, level, next] (juce::File f2)
            {
                check (peak (f2) < 0.05f, "Rendu : le filtre du Master s'entend sur tout le mix ("_fr + level (peak (f2)) + ")");

                for (auto p : Mixer::getInserts (sp->getEdit()->getMasterPluginList()))
                    Mixer::removeInsert (*p);

                next();
            });
        });
    });

    // m7) Les vumètres bougent pendant la lecture (piste et Master)
    steps.push_back ([sp, check, strip] (std::function<void()> next)
    {
        auto& transport = sp->getEdit()->getTransport();
        transport.looping = false;
        transport.setPosition (te::TimePosition::fromSeconds (1.0));
        transport.play (false);
        pumpAudio (sp->getEngine(), 0.4);

        juce::Timer::callAfterDelay (120, [sp, check, strip, next]
        {
            if (sp == nullptr)
                return;

            pumpAudio (sp->getEngine(), 0.2);

            juce::Timer::callAfterDelay (120, [sp, check, strip, next]
            {
                if (sp == nullptr)
                    return;

                const float trackDb = strip()->getMeter().getLeftDb();
                const float masterDb = sp->getMixerView()->getMasterStrip()->getMeter().getLeftDb();
                sp->getEdit()->getTransport().stop (false, false);
                check (trackDb > -30.0f && masterDb > -30.0f,
                       "Pendant la lecture, les vumètres bougent (piste "_fr + juce::String (trackDb, 1) + " dB, Master "
                         + juce::String (masterDb, 1) + " dB)");
                next();
            });
        });
    });

    // m8) Un plugin d'un autre fabricant (Audio Unit d'Apple « AUHipass », sur Mac)
    steps.push_back ([sp, check, info, strip, render, peak, level] (std::function<void()> next)
    {
       #if JUCE_MAC
        auto& pm = sp->getEngine().getPluginManager();
        juce::AudioPluginFormat* auFormat = nullptr;

        for (auto* f : pm.pluginFormatManager.getFormats())
            if (f->getName().containsIgnoreCase ("AudioUnit"))
                auFormat = f;

        juce::OwnedArray<juce::PluginDescription> found;

        if (auFormat != nullptr)
            pm.knownPluginList.scanAndAddFile ("AudioUnit:Effects/aufx,hpas,appl", false, found, *auFormat);

        check (! found.isEmpty(), "Recherche des plugins : l'Audio Unit d'Apple « AUHipass » est trouvé"_fr);

        if (found.isEmpty())
        {
            next();
            return;
        }

        // Sans ouvrir sa fenêtre (la machine de test de GitHub n'a pas d'écran pour les interfaces d'Apple)
        auto desc = *found[0];
        sp->getEdit()->getUndoManager().beginNewTransaction ("Ajouter un effet");
        auto p = sp->getEdit()->getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc);
        Mixer::insertAt (strip()->getTrack().pluginList, p, 0);
        auto ext = dynamic_cast<te::ExternalPlugin*> (p.get());
        check (ext != nullptr && ext->getAudioPluginInstance() != nullptr && Mixer::getInserts (strip()->getTrack().pluginList).getFirst() == p.get(),
               "Le plugin AU est chargé dans la case 1"_fr);

        render ([sp, check, strip, peak, level, next] (juce::File f)
        {
            check (peak (f) < 0.1f, "Rendu avec AUHipass (passe-haut) : le 440 Hz est atténué ("_fr + level (peak (f)) + ")");

            for (auto x : Mixer::getInserts (strip()->getTrack().pluginList))
                if (dynamic_cast<te::ExternalPlugin*> (x) != nullptr)
                    Mixer::removeInsert (*x);

            next();
        });
       #else
        juce::ignoreUnused (sp, check, strip, render, peak, level);
        info ("Plugin d'un autre fabricant : testé sur Mac (Audio Unit d'Apple)"_fr);
        next();
       #endif
    });

    // m9) Sauvegarde, puis retour à la fenêtre projet
    steps.push_back ([sp, check, command] (std::function<void()> next)
    {
        command (CommandIDs::saveSession);
        const auto text = sp->getSessionFile().loadFileAsString();
        check (text.contains ("compressor"), "Sauvegarde : les effets de la console sont dans le fichier de la session"_fr);

        command (CommandIDs::toggleMixer);
        check (! sp->isMixerShown() && sp->getArrangeView()->isVisible(), "F3 encore : retour à la fenêtre projet"_fr);
        next();
    });
}
