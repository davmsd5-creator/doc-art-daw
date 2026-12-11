// =============================================================================
//  Test automatique de la V2, étape 2 : la justesse en direct « DOC ART Justesse »
//  Une note un peu fausse est ramenée sur la bonne note de la gamme (celle de la
//  session ou une gamme choisie), à 100 % ou à 50 % ; sans correction le son ne
//  change pas ; le silence reste silencieux. On mesure la hauteur du rendu.
// =============================================================================

#include "SelfTestKit.h"

using namespace SelfTestKit;

namespace
{
    struct PitchTestState
    {
        te::EditItemID trackID;
        te::Plugin::Ptr plugin;
        int renders = 0;
    };

    PitchCorrectPlugin* pitchOf (const te::Plugin::Ptr& p)     { return dynamic_cast<PitchCorrectPlugin*> (p.get()); }
}

void SelfTestKit::addPitchCorrectTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<PitchTestState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };
    auto hzText = [] (double v) { return juce::String (v, 1) + " Hz"; };

    /** Chante (son pur) à `frequency` sur la piste de test, puis rend 0 à 3 s et mesure la hauteur entre 1 et 2,5 s. */
    auto sing = [sp, st, track, outDir] (double frequency, float amplitude, std::function<void (double measuredHz, float level, juce::File)> then)
    {
        auto tone = sp->getSessionFile().getParentDirectory().getChildFile ("Justesse " + juce::String (frequency, 1) + ".wav");
        writeTone (tone, frequency, 3.0, amplitude);

        auto t = track();

        for (auto c : t->getClips())
            c->removeFromParent();

        if (auto c = EditHelpers::insertAudioFile (*t, tone, 0_tp))
            Lanes::placeNewClip (*t, *c);

        auto f = outDir.getChildFile ("rendu-justesse-" + juce::String (++st->renders) + ".wav");

        renderTracks (*sp->getEdit(), { t }, 3.0, f, [sp, f, then] (bool)
        {
            if (sp != nullptr)
                then (frequencyBetween (sp->getEngine(), f, 1.0, 2.5), peakBetween (sp->getEngine(), f, 1.0, 2.5), f);
        });
    };

    //==============================================================================
    // p1) L'effet existe et se met dans une case ; sans correction (intensité 0 %), le son ne change pas
    steps.push_back ([sp, st, check, track, sing, hzText] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        bool listed = false;

        for (auto& fx : EditHelpers::getBuiltInEffects())
            listed = listed || fx.xmlType == PitchCorrectPlugin::xmlTypeName;

        check (listed, "V2 : « DOC ART Justesse » est dans les effets intégrés de la console"_fr);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Justesse test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st->trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        edit.getUndoManager().beginNewTransaction ("Ajouter un effet");
        st->plugin = edit.getPluginCache().createNewPlugin (PitchCorrectPlugin::xmlTypeName, {});
        Mixer::insertAt (track()->pluginList, st->plugin, 0);
        auto p = pitchOf (st->plugin);
        check (p != nullptr && p->getCurrentRoot() == VocalSession::getKeyRoot (edit),
               "« DOC ART Justesse » ajouté ; il suit la tonalité de la session ("_fr + VocalSession::getKeyName (edit) + ")");

        p->amount->setParameter (0.0f, juce::sendNotificationSync);
        p->speed->setParameter (0.0f, juce::sendNotificationSync);

        sing (452.0, 0.5f, [check, hzText, next] (double hz, float level, juce::File)
        {
            check (std::abs (hz - 452.0) < 1.5 && std::abs (level - 0.5f) < 0.03f,
                   "Intensité 0 % : la note reste telle quelle ("_fr + hzText (hz) + ", niveau " + juce::String (level, 3) + ")");
            next();
        });
    });

    // p2) La mineur, intensité 100 %, vitesse 0 : 452 Hz (La un peu haut) devient 440 Hz ; 430 Hz aussi
    steps.push_back ([sp, st, check, sing, hzText] (std::function<void()> next)
    {
        auto p = pitchOf (st->plugin);
        p->amount->setParameter (100.0f, juce::sendNotificationSync);

        sing (452.0, 0.5f, [st, check, sing, hzText, next] (double hz, float level, juce::File)
        {
            check (std::abs (hz - 440.0) < 2.0 && level > 0.4f, "La un peu haut (452 Hz) : ramené sur La 440 Hz ("_fr + hzText (hz) + ")");

            sing (430.0, 0.5f, [st, check, sing, hzText, next] (double hz2, float, juce::File)
            {
                check (std::abs (hz2 - 440.0) < 2.0, "430 Hz (entre Sol# et La) en La mineur : ramené sur La, Sol# n'est pas dans la gamme ("_fr + hzText (hz2) + ")");

                // Gamme chromatique choisie à la main : 425 Hz va sur Sol# (415,3 Hz)
                auto p2 = pitchOf (st->plugin);
                p2->follow->setParameter (0.0f, juce::sendNotificationSync);
                p2->scale->setParameter ((float) PitchCorrectPlugin::chromatic, juce::sendNotificationSync);

                sing (425.0, 0.5f, [st, check, sing, hzText, next] (double hz3, float, juce::File)
                {
                    check (std::abs (hz3 - 415.3) < 2.0, "Gamme chromatique : 425 Hz va sur Sol# 415,3 Hz ("_fr + hzText (hz3) + ")");

                    // Intensité 50 % : à mi-chemin (en hauteur) entre 452 Hz et 440 Hz
                    auto p3 = pitchOf (st->plugin);
                    p3->follow->setParameter (1.0f, juce::sendNotificationSync);
                    p3->amount->setParameter (50.0f, juce::sendNotificationSync);

                    sing (452.0, 0.5f, [st, check, hzText, next] (double hz4, float, juce::File)
                    {
                        const double expected = std::sqrt (452.0 * 440.0);
                        check (std::abs (hz4 - expected) < 2.0, "Intensité 50 % : à mi-chemin ("_fr + hzText (hz4) + ", " + hzText (expected) + " attendu)");
                        pitchOf (st->plugin)->amount->setParameter (100.0f, juce::sendNotificationSync);
                        next();
                    });
                });
            });
        });
    });

    // p3) La session passe en Do majeur : l'effet suit (270 Hz va sur Do 261,6 Hz), puis le silence reste silencieux
    steps.push_back ([sp, st, check, sing, hzText] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        const int oldRoot = VocalSession::getKeyRoot (edit);
        const bool oldMinor = VocalSession::isMinor (edit);
        VocalSession::setKey (edit, 0, false);

        juce::Timer::callAfterDelay (600, [sp, st, check, sing, hzText, oldRoot, oldMinor, next]
        {
            if (sp == nullptr)
                return;

            auto p = pitchOf (st->plugin);
            check (p->getCurrentRoot() == 0 && p->getCurrentScale() == PitchCorrectPlugin::major,
                   "Tonalité de la session changée en Do majeur : l'effet la suit"_fr);

            sing (270.0, 0.5f, [sp, st, check, sing, hzText, oldRoot, oldMinor, next] (double hz, float, juce::File)
            {
                check (std::abs (hz - 261.6) < 2.0, "Do majeur : 270 Hz va sur Do 261,6 Hz ("_fr + hzText (hz) + ")");
                VocalSession::setKey (*sp->getEdit(), oldRoot, oldMinor);

                sing (440.0, 0.0f, [check, next] (double, float level, juce::File)
                {
                    check (level < 1.0e-4f, "Silence en entrée : silence en sortie"_fr);
                    next();
                });
            });
        });
    });

    // p4) La fenêtre de l'effet, puis on retire la piste de test
    steps.push_back ([sp, st, check, track, outDir] (std::function<void()> next)
    {
        auto p = pitchOf (st->plugin);
        p->showWindowExplicitly();

        juce::Timer::callAfterDelay (500, [sp, st, check, track, outDir, next]
        {
            if (sp == nullptr)
                return;

            auto p2 = pitchOf (st->plugin);
            juce::Component* window = nullptr;

            for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
                if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                    if (w->getName() == p2->getName() && w->isShowing())
                        window = w;

            check (window != nullptr, "La fenêtre de « DOC ART Justesse » s'ouvre"_fr);

            if (window != nullptr)
                check (saveSnapshot (*window, outDir.getChildFile ("capture-justesse.png")), "Capture de la fenêtre de la justesse (capture-justesse.png)"_fr);

            p2->hideWindowForShutdown();
            sp->getEdit()->getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (*sp->getEdit(), { track() });
            next();
        });
    });
}
