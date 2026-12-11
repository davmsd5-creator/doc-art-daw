// =============================================================================
//  Test automatique de la V2, étape 1 : la chaîne voix « DOC ART Voix »
//  Réglage neutre (le son passe tel quel), coupe-bas, compresseur, de-esser,
//  réglages tout prêts (et Annuler), fenêtre de l'effet, sauvegarde et
//  réouverture de la session. On écoute chaque rendu.
// =============================================================================

#include "SelfTestKit.h"

using namespace SelfTestKit;

namespace
{
    struct VoiceTestState
    {
        te::EditItemID trackID;
        te::Plugin::Ptr plugin;
        juce::File tone440, tone60, sibilant;
        int renders = 0;
    };

    VoiceChainPlugin* voiceOf (const te::Plugin::Ptr& p)     { return dynamic_cast<VoiceChainPlugin*> (p.get()); }

    void setNeutral (VoiceChainPlugin& v)
    {
        for (auto& pr : VoiceChainPlugin::getPresets())
            if (pr.name.startsWith ("Neutre"))
                v.applyPreset (pr);
    }
}

void SelfTestKit::addVoiceChainTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<VoiceTestState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };

    /** Met ce son sur la piste de test (à la place du précédent), puis rend 0 à 3 s. */
    auto renderWith = [sp, st, track, outDir] (const juce::File& source, std::function<void (juce::File)> then)
    {
        auto t = track();

        for (auto c : t->getClips())
            c->removeFromParent();

        if (auto c = EditHelpers::insertAudioFile (*t, source, 0_tp))
            Lanes::placeNewClip (*t, *c);

        auto f = outDir.getChildFile ("rendu-voix-" + juce::String (++st->renders) + ".wav");
        renderTracks (*sp->getEdit(), { t }, 3.0, f, [sp, f, then] (bool) { if (sp != nullptr) then (f); });
    };

    auto amp = [sp] (const juce::File& f, double hz) { return (float) toneAmplitude (sp->getEngine(), f, hz, 1.0, 2.5); };
    auto txt = [] (float v) { return juce::String (v, 3); };

    //==============================================================================
    // v1) L'effet existe, il se met dans une case de la piste, réglage neutre : le son passe tel quel
    steps.push_back ([sp, st, check, track, renderWith, amp, txt] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        st->tone440 = folder.getChildFile ("Voix 440.wav");
        st->tone60 = folder.getChildFile ("Voix 60.wav");
        st->sibilant = folder.getChildFile ("Voix sifflante.wav");
        writeTone (st->tone440, 440.0, 3.0, 0.5f);
        writeTone (st->tone60, 60.0, 3.0, 0.5f);
        writeTwoTones (st->sibilant, 440.0, 0.3f, 8000.0, 0.3f, 3.0);

        bool listed = false;

        for (auto& fx : EditHelpers::getBuiltInEffects())
            listed = listed || fx.xmlType == VoiceChainPlugin::xmlTypeName;

        check (listed, "V2 : « DOC ART Voix » est dans les effets intégrés de la console"_fr);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Voix test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st->trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        auto t = track();
        edit.getUndoManager().beginNewTransaction ("Ajouter un effet");
        st->plugin = edit.getPluginCache().createNewPlugin (VoiceChainPlugin::xmlTypeName, {});
        Mixer::insertAt (t->pluginList, st->plugin, 0);
        check (voiceOf (st->plugin) != nullptr && Mixer::getInserts (t->pluginList).contains (st->plugin.get()),
               "« DOC ART Voix » ajouté dans la case 1 de la piste"_fr);

        setNeutral (*voiceOf (st->plugin));

        renderWith (st->tone440, [check, amp, txt, next] (juce::File f)
        {
            check (std::abs (amp (f, 440.0) - 0.5f) < 0.02f, "Réglage « Neutre » : le son passe tel quel (440 Hz à "_fr + txt (amp (f, 440.0)) + ")");
            next();
        });
    });

    // v2) Coupe-bas à 400 Hz : un son grave (60 Hz) disparaît, puis le compresseur
    steps.push_back ([sp, st, check, renderWith, amp, txt] (std::function<void()> next)
    {
        auto v = voiceOf (st->plugin);
        v->lowCut->setParameter (400.0f, juce::sendNotificationSync);

        renderWith (st->tone60, [sp, st, check, renderWith, amp, txt, next] (juce::File f)
        {
            check (amp (f, 60.0) < 0.03f, "Coupe-bas à 400 Hz : le grave de 60 Hz disparaît ("_fr + txt (amp (f, 60.0)) + ")");

            auto v2 = voiceOf (st->plugin);
            v2->lowCut->setParameter (20.0f, juce::sendNotificationSync);
            v2->threshold->setParameter (-20.0f, juce::sendNotificationSync);
            v2->ratio->setParameter (4.0f, juce::sendNotificationSync);

            renderWith (st->tone440, [st, check, amp, txt, next] (juce::File f2)
            {
                // -6 dBFS, seuil -20 dB, ratio 4 : 10,5 dB de compression, 7,5 dB de gain automatique : -3 dB
                check (std::abs (amp (f2, 440.0) - 0.354f) < 0.04f,
                       "Compresseur (seuil -20 dB, ratio 4, gain automatique) : le son baisse de 3 dB ("_fr + txt (amp (f2, 440.0)) + ", 0,354 attendu)");
                auto v3 = voiceOf (st->plugin);
                v3->threshold->setParameter (0.0f, juce::sendNotificationSync);
                v3->ratio->setParameter (1.0f, juce::sendNotificationSync);
                next();
            });
        });
    });

    // v3) De-esser : un « s » fort (8 kHz) est baissé, la voix (440 Hz) ne bouge pas ; sans « s », rien ne change
    steps.push_back ([sp, st, check, renderWith, amp, txt] (std::function<void()> next)
    {
        auto v = voiceOf (st->plugin);
        v->deEssFreq->setParameter (6500.0f, juce::sendNotificationSync);
        v->deEssAmount->setParameter (10.0f, juce::sendNotificationSync);

        renderWith (st->sibilant, [sp, st, check, renderWith, amp, txt, next] (juce::File f)
        {
            const float s = amp (f, 8000.0), voice = amp (f, 440.0);
            check (s < 0.3f * 0.6f && std::abs (voice - 0.3f) < 0.03f,
                   "De-esser : le « s » à 8 kHz baisse ("_fr + txt (s) + " au lieu de 0,300), la voix reste ("_fr + txt (voice) + ")");

            renderWith (st->tone440, [check, amp, txt, next] (juce::File f2)
            {
                check (std::abs (amp (f2, 440.0) - 0.5f) < 0.02f, "De-esser sans « s » : la voix ne change pas ("_fr + txt (amp (f2, 440.0)) + ")");
                next();
            });
        });
    });

    // v4) Réglages tout prêts, Annuler ; la fenêtre de l'effet ; sauvegarde et réouverture
    steps.push_back ([sp, st, check, track, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto v = voiceOf (st->plugin);
        const float before = v->threshold->getCurrentValue();

        auto presets = VoiceChainPlugin::getPresets();
        edit.getUndoManager().beginNewTransaction ("Réglage tout prêt");
        v->applyPreset (presets[0]);
        check (std::abs (v->threshold->getCurrentValue() - presets[0].threshold) < 0.01f && std::abs (v->lowCut->getCurrentValue() - presets[0].lowCut) < 0.5f,
               "Réglage tout prêt « "_fr + presets[0].name + " » appliqué");

        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        check (std::abs (v->threshold->getCurrentValue() - before) < 0.01f, "Annuler : les réglages d'avant reviennent (seuil "_fr
                 + juce::String (v->threshold->getCurrentValue(), 1) + " dB)");
        sp->getCommandManager().invokeDirectly (CommandIDs::redo, false);

        v->showWindowExplicitly();
        juce::Component* window = nullptr;

        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                if (w->getName() == v->getName() && w->isShowing())
                    window = w;

        check (v->windowState != nullptr && v->windowState->isWindowShowing() && window != nullptr, "La fenêtre de « DOC ART Voix » s'ouvre"_fr);

        juce::Timer::callAfterDelay (500, [sp, st, check, track, outDir, window, next]
        {
            if (sp == nullptr)
                return;

            if (window != nullptr)
                check (saveSnapshot (*window, outDir.getChildFile ("capture-voix.png")), "Capture de la fenêtre de l'effet (capture-voix.png)"_fr);

            auto v2 = voiceOf (st->plugin);
            v2->hideWindowForShutdown();
            v2->threshold->setParameter (-23.5f, juce::sendNotificationSync);

            sp->getCommandManager().invokeDirectly (CommandIDs::saveSession, false);
            const auto text = sp->getSessionFile().loadFileAsString();
            check (text.contains (VoiceChainPlugin::xmlTypeName) && text.contains ("vxThreshold=\"-23.5"),
                   "Sauvegarde : l'effet et ses réglages sont dans la session"_fr);

            // Réouverture dans un autre projet du moteur : l'effet revient avec ses réglages
            auto reopened = EditHelpers::createEditForFile (sp->getEngine(), sp->getSessionFile(), true);
            float restored = 0.0f;

            if (reopened != nullptr)
                if (auto t2 = te::findAudioTrackForID (*reopened, st->trackID))
                    for (auto p : t2->pluginList)
                        if (auto rv = dynamic_cast<VoiceChainPlugin*> (p))
                            restored = rv->threshold->getCurrentValue();

            check (std::abs (restored + 23.5f) < 0.01f, "Session rouverte : « DOC ART Voix » revient avec ses réglages (seuil "_fr
                     + juce::String (restored, 1) + " dB)");
            reopened.reset();

            // La piste de test ne sert plus : on la retire (le reste du test continue avec la session)
            sp->getEdit()->getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (*sp->getEdit(), { track() });
            next();
        });
    });
}
