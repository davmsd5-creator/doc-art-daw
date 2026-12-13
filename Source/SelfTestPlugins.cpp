// =============================================================================
//  Tests automatiques de la V6, étape 6 (plugins externes et chaînes d'effets) :
//  pl1) les catégories des plugins VST3 / AU, et le menu des effets rangé par catégorie et par marque ;
//  pl2) les chaînes d'effets : enregistrer, recharger (remplacer, à la suite), réglages identiques au son près,
//       sans l'automation, 8 cases au plus, Annuler ;
//  pl3) un plugin introuvable : repéré, le son passe, ses réglages restent dans le projet.
// =============================================================================

#include "SelfTestKit.h"
#include "EffectChains.h"
#include "Presets.h"
#include "Mixer.h"
#include "Automation.h"
#include "Lanes.h"
#include "Tracks.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace PluginsTest
{
    juce::PluginDescription describe (const juce::String& name, const juce::String& maker, const juce::String& category, const juce::String& format = "VST3")
    {
        juce::PluginDescription d;
        d.name = name;
        d.descriptiveName = name;
        d.manufacturerName = maker;
        d.category = category;
        d.pluginFormatName = format;
        d.fileOrIdentifier = "/Library/Audio/Plug-Ins/" + format + "/" + name + (format == "VST3" ? ".vst3" : ".component");
        d.uniqueId = name.hashCode();
        d.deprecatedUid = name.hashCode();
        d.isInstrument = false;
        d.numInputChannels = 2;
        d.numOutputChannels = 2;
        return d;
    }

    te::AudioTrack* toneTrack (te::Edit& edit, const juce::File& folder, const juce::String& name)
    {
        auto f = folder.getChildFile ("Test chaine.wav");

        if (! f.existsAsFile())
            writeTone (f, 330.0, 3.0, 0.3f, 1);

        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        auto t = te::getAudioTracks (edit).getLast();
        t->setName (name);

        if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
            Lanes::placeNewClip (*t, *c);

        return t;
    }

    NativePlugin* native (te::Plugin* p)    { return dynamic_cast<NativePlugin*> (p); }

    te::Plugin::Ptr add (te::AudioTrack& t, const juce::String& type)
    {
        auto p = t.edit.getPluginCache().createNewPlugin (type, {});

        if (p != nullptr)
            Mixer::insertAt (t.pluginList, p, Mixer::getInserts (t.pluginList).size());

        return p;
    }

    /** Les noms des entrées d'un menu (et de ses sous-menus, sur un niveau). */
    juce::StringArray menuNames (const juce::PopupMenu& m)
    {
        juce::StringArray names;

        for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
            names.add (it.getItem().text);

        return names;
    }

    const juce::PopupMenu* findSubMenu (const juce::PopupMenu& m, const juce::String& startsWith)
    {
        for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
            if (it.getItem().subMenu != nullptr && it.getItem().text.startsWith (startsWith))
                return it.getItem().subMenu.get();

        return nullptr;
    }

    /** Le plus grand écart entre deux fichiers rendus (en dB sous le son). */
    double differenceDb (te::Engine& engine, const juce::File& a, const juce::File& b)
    {
        auto& fm = engine.getAudioFileFormatManager().readFormatManager;
        std::unique_ptr<juce::AudioFormatReader> ra (fm.createReaderFor (a)), rb (fm.createReaderFor (b));

        if (ra == nullptr || rb == nullptr)
            return 0.0;

        const int n = (int) juce::jmin (ra->lengthInSamples, rb->lengthInSamples);
        juce::AudioBuffer<float> ba (2, n), bb (2, n);
        ra->read (&ba, 0, n, 0, true, true);
        rb->read (&bb, 0, n, 0, true, true);
        float peak = 0.0f, diff = 0.0f;

        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
            {
                peak = juce::jmax (peak, std::abs (ba.getSample (ch, i)));
                diff = juce::jmax (diff, std::abs (ba.getSample (ch, i) - bb.getSample (ch, i)));
            }

        return 20.0 * std::log10 (juce::jmax (1.0e-9f, diff) / juce::jmax (1.0e-9f, peak));
    }

    juce::String txt (double v, int decimals = 1)    { return juce::String (v, decimals).replaceCharacter ('.', ','); }
}

using namespace PluginsTest;

void SelfTestKit::addPluginTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        te::AudioTrack::Ptr a, b, c, d;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // pl0) La barre de menus ne retient pas les pistes : sur Mac, elle garde ses menus entre deux ouvertures ;
    //      une piste retenue survivrait à sa session et ferait planter le studio à la réouverture (V6, étape 4)
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& vs = sp->getArrangeView()->getViewState();
        auto tracks = te::getAudioTracks (edit);
        int held = 0;

        for (auto* t : tracks)
        {
            vs.setSelectedTrack (t);
            const int before = t->getReferenceCount();
            std::vector<juce::PopupMenu> menus;
            const auto names = sp->getMenuBarNames();

            for (int i = 0; i < names.size(); ++i)
                menus.push_back (sp->getMenuForIndex (i, names[i]));

            held += t->getReferenceCount() - before;
        }

        check (held == 0, "La barre de menus ne retient aucune piste (sur Mac elle garde ses menus : une piste retenue ferait planter la réouverture)"_fr);
        next();
    });

    //==============================================================================
    // pl1) Les catégories et le menu des effets
    steps.push_back ([sp, check, info] (std::function<void()> next)
    {
        struct Case { juce::PluginDescription d; juce::String expected; };
        const std::vector<Case> cases =
        {
            { describe ("Pro-Q 3", "FabFilter", "Fx|EQ"), "EQ" },
            { describe ("Pro-C 2", "FabFilter", "Fx|Dynamics"), "Dynamique" },
            { describe ("ValhallaRoom", "Valhalla DSP", "Fx|Reverb"), "Espace" },
            { describe ("Decapitator", "Soundtoys", "Fx|Distortion"), "Couleur" },
            { describe ("AUDelay", "Apple", "Effect", "AudioUnit"), "Espace" },
            { describe ("Ozone Maximizer", "iZotope", ""), "Dynamique" },
            { describe ("Waves Tune Real-Time", "Waves", "Effect", "AudioUnit"), "Voix" },
            { describe ("MicroShift", "Soundtoys", "Fx|Spatial"), "Stéréo"_fr },
            { describe ("RX Voice Denoiser", "iZotope", "Fx|Restoration"), "Restauration" },
            { describe ("SPAN", "Voxengo", "Fx|Analyzer"), "Outils" },
            { describe ("Inconnu", "Quelqu'un", "Fx"), "Autres" }
        };

        juce::StringArray wrong;

        for (auto& c : cases)
            if (EffectChains::getCategory (c.d) != c.expected)
                wrong.add (c.d.name + " -> " + EffectChains::getCategory (c.d));

        check (wrong.isEmpty(), "Les plugins VST3 / AU sont rangés par catégorie (EQ, Dynamique, Espace, Couleur, Stéréo, Voix, Restauration, Outils...) : "_fr
                                  + juce::String ((int) cases.size() - wrong.size()) + "/" + juce::String ((int) cases.size())
                                  + (wrong.isEmpty() ? juce::String() : " ; à revoir : "_fr + wrong.joinIntoString (", ")));

        // Le menu des effets, avec trois plugins de test dans la liste des plugins connus
        auto& known = sp->getEdit()->engine.getPluginManager().knownPluginList;
        const auto added = juce::Array<juce::PluginDescription> { cases[0].d, cases[1].d, cases[2].d };

        for (auto& d : added)
            known.addType (d);

        juce::PopupMenu menu;
        EditHelpers::addPluginItemsToMenu (menu, sp->getEdit()->engine, [] (std::function<te::Plugin::Ptr (te::Edit&)>) {}, [] {});
        const auto top = menuNames (menu);
        auto* eq = findSubMenu (menu, "EQ");
        auto* byMaker = findSubMenu (menu, "Par marque");
        const auto eqItems = eq != nullptr ? menuNames (*eq) : juce::StringArray();
        const auto makers = byMaker != nullptr ? menuNames (*byMaker) : juce::StringArray();

        for (auto& d : added)
            known.removeType (d);

        check (eq != nullptr && eqItems.size() == 1 && eqItems[0].contains ("Pro-Q 3") && findSubMenu (menu, "Dynamique") != nullptr
                 && findSubMenu (menu, "Espace") != nullptr && makers.contains ("FabFilter") && makers.contains ("Valhalla DSP"),
               "Le menu des effets range tes plugins par catégorie (« "_fr + top.joinIntoString (" | ").replace ("\n", " ")
                 + " ») et par marque (" + makers.joinIntoString (", ") + ")");
        next();
    });

    //==============================================================================
    // pl2) Les chaînes d'effets
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        EffectChains::setRootFolderForTests (outDir.getChildFile ("Chaines"));
        outDir.getChildFile ("Chaines").deleteRecursively();

        st->a = toneTrack (edit, folder, "Chaîne A"_fr);
        st->b = toneTrack (edit, folder, "Chaîne B"_fr);
        st->c = toneTrack (edit, folder, "Chaîne C"_fr);
        edit.getUndoManager().beginNewTransaction ("Test");

        auto eq = add (*st->a, FxEqPlugin::xmlTypeName);
        auto comp = add (*st->a, FxCompPlugin::xmlTypeName);
        auto reverb = add (*st->a, FxReverbPlugin::xmlTypeName);
        native (eq.get())->setValue ("mGain", 4.5f);
        native (comp.get())->setValue ("threshold", -24.0f);
        native (reverb.get())->setValue ("mix", 22.0f);

        // Une courbe d'automation sur l'EQ : elle ne fait pas partie de la chaîne
        auto* mGain = native (eq.get())->getParameterById ("mGain");
        Automation::addPoint (*mGain, 0.0, 4.5f);
        Automation::addPoint (*mGain, 2.0, -3.0f);

        const bool saved = EffectChains::save (st->a->pluginList, "Voix test");
        const auto names = EffectChains::getNames();

        check (saved && names.contains ("Voix test") && EffectChains::getFolder().getChildFile ("Voix test.xml").existsAsFile(),
               "Enregistrer la chaîne d'effets de la piste : « Voix test » ("_fr + EffectChains::describe (st->a->pluginList) + ")");

        // B avait une saturation : on la remplace par la chaîne
        edit.getUndoManager().beginNewTransaction ("Saturation");
        add (*st->b, FxSaturationPlugin::xmlTypeName);
        edit.getUndoManager().beginNewTransaction ("Charger la chaîne");
        const int replaced = EffectChains::load (st->b->pluginList, "Voix test", true);
        const auto bChain = EffectChains::describe (st->b->pluginList);
        const auto bInserts = Mixer::getInserts (st->b->pluginList);
        bool sameValues = bInserts.size() == 3;
        bool noAutomation = true, newIds = true;

        if (sameValues)
        {
            sameValues = std::abs (native (bInserts[0])->getValue ("mGain") - 4.5f) < 1.0e-4f
                          && std::abs (native (bInserts[1])->getValue ("threshold") + 24.0f) < 1.0e-4f
                          && std::abs (native (bInserts[2])->getValue ("mix") - 22.0f) < 1.0e-4f;
            noAutomation = ! native (bInserts[0])->getParameterById ("mGain")->hasAutomationPoints();
            newIds = bInserts[0]->itemID != eq->itemID && bInserts[1]->itemID != comp->itemID;
        }

        check (replaced == 3 && bChain == EffectChains::describe (st->a->pluginList) && sameValues && noAutomation && newIds,
               "Recharger la chaîne sur une autre piste (en remplaçant sa saturation) : "_fr + bChain
                 + ", mêmes réglages, sans la courbe d'automation, effets neufs");

        // C a déjà un gate : la chaîne s'ajoute à la suite
        edit.getUndoManager().beginNewTransaction ("Gate");
        add (*st->c, FxGatePlugin::xmlTypeName);
        edit.getUndoManager().beginNewTransaction ("Ajouter la chaîne");
        const int appended = EffectChains::load (st->c->pluginList, "Voix test", false);
        const auto cChain = EffectChains::describe (st->c->pluginList);
        check (appended == 3 && Mixer::getInserts (st->c->pluginList).size() == 4 && cChain.startsWith ("DOC ART Gate"),
               "« Ajouter à la suite » garde les effets en place : "_fr + cChain);

        // 8 cases au plus
        edit.getUndoManager().beginNewTransaction ("Ajouter la chaîne");
        EffectChains::load (st->c->pluginList, "Voix test", false);
        const int last = EffectChains::load (st->c->pluginList, "Voix test", false);
        check (Mixer::getInserts (st->c->pluginList).size() == Mixer::numInsertSlots && last == 1,
               "Une chaîne trop longue s'arrête à la 8e case ("_fr + juce::String (Mixer::getInserts (st->c->pluginList).size()) + " effets)");

        // Annuler (les ajouts sur C, puis le chargement sur B) : B retrouve sa saturation
        edit.undo();
        edit.undo();
        edit.undo();
        edit.undo();
        const auto bBack = EffectChains::describe (st->b->pluginList);
        check (bBack.startsWith ("DOC ART Saturation") && Mixer::getInserts (st->b->pluginList).size() == 1,
               "Annuler le chargement rend les effets d'avant ("_fr + bBack + ")");

        // Recharger pour le test du son (B et A identiques)
        edit.getUndoManager().beginNewTransaction ("Charger la chaîne");
        EffectChains::load (st->b->pluginList, "Voix test", true);
        Automation::clear (*mGain);
        mGain->setParameter (4.5f, juce::sendNotificationSync);

        auto fa = outDir.getChildFile ("chaine-a.wav"), fb = outDir.getChildFile ("chaine-b.wav");

        renderTracks (edit, { st->a.get() }, 3.0, fa, [sp, st, check, fa, fb, next] (bool okA)
        {
            renderTracks (*sp->getEdit(), { st->b.get() }, 3.0, fb, [sp, st, check, fa, fb, okA, next] (bool okB)
            {
                const double diff = differenceDb (sp->getEdit()->engine, fa, fb);
                check (okA && okB && diff < -80.0,
                       "La chaîne rechargée sonne exactement pareil que l'originale (écart "_fr + txt (diff) + " dB sous le son)");
                next();
            });
        });
    });

    //==============================================================================
    // pl3) Un plugin introuvable sur cet ordinateur
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        st->d = toneTrack (edit, folder, "Plugin manquant");
        auto ghost = describe ("Plugin Fantôme"_fr, "Studio Imaginaire", "Fx|EQ");
        ghost.fileOrIdentifier = folder.getChildFile ("introuvable").getChildFile ("Plugin Fantome.vst3").getFullPathName();

        edit.getUndoManager().beginNewTransaction ("Test");
        auto p = edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, ghost);

        if (p == nullptr)
        {
            check (false, "Un plugin introuvable se crée quand même dans le projet (comme à l'ouverture)"_fr);
            next();
            return;
        }

        Mixer::insertAt (st->d->pluginList, p, 0);
        p->state.setProperty ("docartTestState", "réglages du plugin"_fr, nullptr);

        juce::Timer::callAfterDelay (300, [sp, st, check, info, outDir, p, next]
        {
            auto& e = *sp->getEdit();
            const auto missing = EffectChains::findMissing (e);
            const auto text = EffectChains::describeMissing (missing);
            const int back = EffectChains::reloadMissing (e);

            check (missing.size() == 1 && text.contains ("Plugin Fantôme"_fr) && text.contains ("Plugin manquant") && back == 0,
                   "Un plugin VST3 / AU introuvable est repéré : "_fr + text + " (montré en rouge dans la console)");

            check (Presets::getKey (*p) == "Studio Imaginaire - Plugin Fantôme"_fr && ! Presets::save (*p, "Rien"),
                   "Ses réglages ont leur dossier à son nom (« "_fr + Presets::getKey (*p) + " ») ; on ne peut pas enregistrer ceux d'un plugin absent");

            // Le son passe quand même
            auto file = outDir.getChildFile ("plugin-manquant.wav");

            renderTracks (e, { st->d.get() }, 2.0, file, [sp, st, check, file, p, next] (bool ok)
            {
                auto& e2 = *sp->getEdit();
                const double a = toneAmplitude (e2.engine, file, 330.0, 0.5, 1.5);
                check (ok && a > 0.1, "Le son de la piste passe quand même (amplitude "_fr + juce::String (a, 3) + ")");

                // Ses réglages restent dans le projet : rouvert, il est toujours là, avec eux
                e2.flushState();
                te::Edit::Options eo { e2.engine, e2.state.createCopy(), te::ProjectItemID::createNewID (te::ProjectID {}) };
                eo.role = te::Edit::forRendering;
                eo.numUndoLevelsToStore = 0;
                auto copy = te::Edit::createEdit (std::move (eo));
                juce::String kept;
                int missingInCopy = -1;

                if (copy != nullptr)
                {
                    missingInCopy = EffectChains::findMissing (*copy).size();

                    for (auto t : te::getAudioTracks (*copy))
                        for (auto plugin : t->pluginList)
                            if (plugin->itemID == p->itemID)
                                kept = plugin->state.getProperty ("docartTestState").toString();
                }

                copy.reset();
                check (missingInCopy == 1 && kept == "réglages du plugin"_fr,
                       "Ses réglages restent dans le projet : rouvert, il est toujours là, réglages compris"_fr);

                // Ménage
                for (auto t : { st->a, st->b, st->c, st->d })
                    if (t != nullptr)
                        Tracks::deleteTracks (e2, { t.get() });

                st->a = st->b = st->c = st->d = nullptr;
                EffectChains::setRootFolderForTests ({});
                next();
            });
        });
    });
}
