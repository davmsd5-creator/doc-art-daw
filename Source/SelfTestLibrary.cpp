// =============================================================================
//  Tests automatiques de la bibliothèque (cahier des charges V6, §15, §21, §24) :
//  moteur central de presets, collections personnelles, gestionnaire de chaînes vocales.
// =============================================================================

#include "SelfTestKit.h"
#include "PresetLibrary.h"
#include "Mixer.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace LibraryTest
{
    te::Plugin::Ptr add (te::AudioTrack& t, const juce::String& type)
    {
        auto p = t.edit.getPluginCache().createNewPlugin (type, {});

        if (p != nullptr)
            Mixer::insertAt (t.pluginList, p, Mixer::getInserts (t.pluginList).size());

        return p;
    }

    NativePlugin* native (te::Plugin* p)    { return dynamic_cast<NativePlugin*> (p); }

    te::AudioTrack* newTrack (te::Edit& edit, const juce::String& name)
    {
        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        auto t = te::getAudioTracks (edit).getLast();
        t->setName (name);
        return t;
    }

    bool hasPreset (const juce::Array<PresetLibrary::PresetInfo>& list, const juce::String& name)
    {
        for (auto& p : list)
            if (p.name == name)
                return true;

        return false;
    }
}

using namespace LibraryTest;

void SelfTestKit::addLibraryTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        te::AudioTrack::Ptr a, b;
        te::Plugin::Ptr comp, voix;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // Moteur central de presets : sauvegarde, catégories, favoris, recherche, versions, import/export, ancien format
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        Presets::setRootFolderForTests (outDir.getChildFile ("Bibliotheque"));
        EffectChains::setRootFolderForTests (outDir.getChildFile ("BibliothequeChaines"));
        outDir.getChildFile ("Bibliotheque").deleteRecursively();
        outDir.getChildFile ("BibliothequeChaines").deleteRecursively();

        st->a = newTrack (edit, "Bibliothèque A"_fr);
        st->b = newTrack (edit, "Bibliothèque B"_fr);
        edit.getUndoManager().beginNewTransaction ("Test bibliothèque"_fr);
        st->comp = add (*st->a, FxCompPlugin::xmlTypeName);
        st->voix = add (*st->a, "docartVoix");
        native (st->comp.get())->setValue ("threshold", -27.0f);
        native (st->comp.get())->setValue ("ratio", 5.0f);

        const bool saved = PresetLibrary::savePreset (*st->comp, "Mon lead afro", "Lead");
        auto list = PresetLibrary::listPresets ("afro", "Lead");
        check (saved && list.size() == 1 && list[0].version == 1 && list[0].pluginKey == "docartComp",
               "Bibliothèque : preset enregistré avec catégorie Lead et retrouvé par recherche (« afro »)"_fr);

        // Réenregistrer archive l'ancienne version
        native (st->comp.get())->setValue ("threshold", -20.0f);
        PresetLibrary::savePreset (*st->comp, "Mon lead afro", "Lead");
        auto versions = PresetLibrary::listPresetVersions ("docartComp", "Mon lead afro");
        check (versions.size() == 1 && versions[0] == 1
                 && PresetLibrary::listPresets ("Mon lead afro")[0].version == 2,
               "Bibliothèque : réenregistrer un preset archive la version 1, la courante passe en version 2"_fr);

        // Retour à la version 1 : les paramètres réels reviennent
        const bool restored = PresetLibrary::restorePresetVersion ("docartComp", "Mon lead afro", 1);
        native (st->comp.get())->setValue ("threshold", -5.0f);
        const bool loaded = Presets::load (*st->comp, "Mon lead afro");
        check (restored && loaded && std::abs (native (st->comp.get())->getValue ("threshold") + 27.0f) < 0.01f,
               "Bibliothèque : retour à la version 1, le seuil réel (-27 dB) est restauré et rechargé"_fr);

        // Favoris, renommage, duplication, catégorie
        PresetLibrary::setPresetFavourite ("docartComp", "Mon lead afro", true);
        check (PresetLibrary::listPresets ({}, {}, true).size() == 1,
               "Bibliothèque : favori marqué et filtre « favoris seulement »"_fr);
        const bool renamed = PresetLibrary::renamePreset ("docartComp", "Mon lead afro", "Lead renommé"_fr);
        const bool duplicated = PresetLibrary::duplicatePreset ("docartComp", "Lead renommé"_fr, "Lead copie");
        PresetLibrary::setPresetCategory ("docartComp", "Lead copie", "Bus vocal");
        check (renamed && duplicated
                 && hasPreset (PresetLibrary::listPresets ({}, "Bus vocal"), "Lead copie")
                 && hasPreset (PresetLibrary::listPresets ({}, "Lead"), "Lead renommé"_fr),
               "Bibliothèque : renommage, duplication et changement de catégorie"_fr);

        // Export puis import (après suppression, l'import restaure les paramètres réels)
        auto exported = outDir.getChildFile ("export-preset.xml");
        const bool exp = PresetLibrary::exportPreset ("docartComp", "Lead renommé"_fr, exported);
        PresetLibrary::removePreset ("docartComp", "Lead renommé"_fr);
        const auto imported = PresetLibrary::importPreset (exported);
        native (st->comp.get())->setValue ("threshold", -3.0f);
        Presets::load (*st->comp, "Lead renommé"_fr);
        check (exp && imported == "Lead renommé"_fr
                 && std::abs (native (st->comp.get())->getValue ("threshold") + 27.0f) < 0.01f,
               "Bibliothèque : export/import d'un preset, paramètres réels restaurés après suppression"_fr);

        // Ancien format « Mes réglages » (sans catégorie, favori ni version) : toujours lisible
        auto oldFile = Presets::getFolder ("docartComp").getChildFile ("Ancien réglage.xml"_fr);
        oldFile.getParentDirectory().createDirectory();
        oldFile.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DOCART_REGLAGE name=\"Ancien réglage\" type=\"docartComp\">"_fr
                                 + "<PARAM id=\"threshold\" value=\"-31\"/></DOCART_REGLAGE>");
        native (st->comp.get())->setValue ("threshold", -2.0f);
        const bool oldListed = hasPreset (PresetLibrary::listPresets ("Ancien"), "Ancien réglage"_fr);
        const bool oldLoaded = Presets::load (*st->comp, "Ancien réglage"_fr);
        check (oldListed && oldLoaded && std::abs (native (st->comp.get())->getValue ("threshold") + 31.0f) < 0.01f,
               "Bibliothèque : un ancien réglage (avant métadonnées) reste listé et chargeable"_fr);

        // Presets d'usine par rôle vocal
        auto factory = PresetLibrary::listFactoryPresets ("Afrobeat");
        const bool applied = PresetLibrary::applyFactoryPreset (*st->comp, "Afrobeat Lead");
        check (factory.size() >= 2 && applied
                 && std::abs (native (st->comp.get())->getValue ("threshold") + 24.0f) < 0.01f
                 && std::abs (native (st->comp.get())->getValue ("ratio") - 4.0f) < 0.01f,
               "Bibliothèque : presets d'usine par rôle (Afrobeat Lead…) cherchables et appliqués au compresseur"_fr);

        const bool wrongEffect = ! PresetLibrary::applyFactoryPreset (*st->voix, "Vocal Glue");
        const bool voixApplied = PresetLibrary::applyFactoryPreset (*st->voix, "Afrobeat Lead");
        check (wrongEffect && voixApplied,
               "Bibliothèque : un preset d'usine ne s'applique qu'à son effet (Voix ≠ Compresseur)"_fr);
        next();
    });

    //==============================================================================
    // Collections personnelles : création, ajout/retrait, projet, export/import avec données
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        using namespace PresetLibrary;
        const bool created = createCollection ("Mes leads", "Lead");
        const bool createdProject = createCollection ("Session du jour", "Créatif"_fr, "Projet test");
        addToCollection ("Mes leads", { "docartComp", "Lead renommé"_fr, false });
        addToCollection ("Mes leads", { "docartComp", "Afrobeat Lead", true });
        addToCollection ("Mes leads", { "docartComp", "Lead renommé"_fr, false });   // doublon refusé en silence
        auto cols = listCollections ("leads", "Lead");
        check (created && createdProject && cols.size() == 1 && cols[0].items.size() == 2,
               "Collections : création par catégorie, ajout de presets (utilisateur + usine), doublon ignoré"_fr);

        check (listCollections ({}, {}, false, "Projet test").size() == 2
                 && listCollections ({}, {}, false, "Autre projet").size() == 1,
               "Collections : la collection par projet n'apparaît que dans son projet, la globale partout"_fr);

        removeFromCollection ("Mes leads", { "docartComp", "Afrobeat Lead", true });
        setCollectionFavourite ("Mes leads", true);
        const bool renamed = renameCollection ("Mes leads", "Leads favoris");
        const bool duplicated = duplicateCollection ("Leads favoris", "Leads copie");
        check (renamed && duplicated && listCollections ({}, {}, true).size() == 1
                 && listCollections ("favoris")[0].items.size() == 1,
               "Collections : retrait d'un preset, favori, renommage, duplication"_fr);

        // Export avec données réelles, suppression du preset, import qui restaure tout
        auto exported = outDir.getChildFile ("export-collection.xml");
        const bool exp = exportCollection ("Leads favoris", exported);
        removePreset ("docartComp", "Lead renommé"_fr);
        removeCollection ("Leads favoris");
        const auto imported = importCollection (exported);
        check (exp && imported == "Leads favoris"
                 && hasPreset (listPresets ("Lead renommé"_fr), "Lead renommé"_fr)
                 && listCollections ("favoris").size() == 1,
               "Collections : l'export embarque les presets, l'import restaure collection et données"_fr);
        next();
    });

    //==============================================================================
    // Chaînes vocales : catégories, favoris, duplication, réorganisation, comparaison, versions, usine
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        edit.getUndoManager().beginNewTransaction ("Test chaînes"_fr);
        add (*st->a, FxDeEsserPlugin::xmlTypeName);

        const bool saved = EffectChains::save (st->a->pluginList, "Ma chaîne lead"_fr, "Lead");
        auto chains = EffectChains::listChains ("lead", "Lead");
        check (saved && chains.size() == 1 && chains[0].pluginNames.size() == 3,
               "Chaînes : enregistrée avec catégorie Lead, retrouvée par recherche, effets listés dans l'ordre"_fr);

        EffectChains::setChainFavourite ("Ma chaîne lead"_fr, true);
        const bool duplicated = EffectChains::duplicateChain ("Ma chaîne lead"_fr, "Chaîne copie"_fr);
        const bool renamed = EffectChains::renameChain ("Chaîne copie"_fr, "Chaîne renommée"_fr);
        check (duplicated && renamed && EffectChains::listChains ({}, {}, true).size() == 1,
               "Chaînes : favori, duplication et renommage"_fr);

        // Réorganisation + activation dans la chaîne enregistrée
        const auto before = EffectChains::chainPluginNames ("Ma chaîne lead"_fr);
        const bool moved = EffectChains::movePluginInChain ("Ma chaîne lead"_fr, 2, 0);
        const auto after = EffectChains::chainPluginNames ("Ma chaîne lead"_fr);
        const bool toggled = EffectChains::setPluginEnabledInChain ("Ma chaîne lead"_fr, 0, false);
        check (moved && toggled && before.size() == 3 && after[0] == before[2] && after[2] == before[1],
               "Chaînes : réorganisation des effets et contournement d'un effet dans la chaîne"_fr);

        // Versions : la réorganisation a archivé, on peut revenir
        auto versions = EffectChains::listChainVersions ("Ma chaîne lead"_fr);
        const bool restored = ! versions.isEmpty()
                                && EffectChains::restoreChainVersion ("Ma chaîne lead"_fr, versions.getFirst());
        check (! versions.isEmpty() && restored,
               "Chaînes : versions archivées à chaque modification, retour possible"_fr);

        // Comparaison
        const auto comparison = EffectChains::compareChains ("Ma chaîne lead"_fr, "Chaîne renommée"_fr);
        check (comparison.contains ("Ma chaîne lead"_fr) && comparison.contains ("réglage"_fr),
               "Chaînes : comparaison lisible de deux chaînes (effets, ordre, réglages différents)"_fr);

        // Export / import
        auto exported = outDir.getChildFile ("export-chaine.xml");
        const bool exp = EffectChains::exportChain ("Chaîne renommée"_fr, exported);
        EffectChains::remove ("Chaîne renommée"_fr);
        const auto imported = EffectChains::importChain (exported);
        check (exp && imported == "Chaîne renommée"_fr
                 && EffectChains::listChains ("renommée"_fr).size() == 1,
               "Chaînes : export/import d'une chaîne complète"_fr);

        // Chaînes d'usine par rôle : chargement réel sur une piste
        auto factory = EffectChains::listFactoryChains();
        edit.getUndoManager().beginNewTransaction ("Chaîne d'usine"_fr);
        const int added = EffectChains::loadFactoryChain (st->b->pluginList, "Afrobeat Lead Chain", true);
        const auto loaded = EffectChains::describe (st->b->pluginList);
        check (factory.size() == 9 && added == 6 && loaded.contains ("Voix") && loaded.contains ("Reverb"),
               "Chaînes d'usine : 9 chaînes par rôle, Afrobeat Lead Chain chargée (6 effets réels : "_fr + loaded + ")");

        // Par style et par rôle : les chaînes Afrobeat couvrent Lead, Backs et Ad-libs, chargées pour de vrai
        const auto afro = EffectChains::listFactoryChains ("Afrobeat");
        juce::StringArray roles;
        for (auto& c : afro) roles.add (c.category + " (" + c.style + ")");
        edit.getUndoManager().beginNewTransaction ("Chaîne d'usine"_fr);
        const int backs = EffectChains::loadFactoryChain (st->b->pluginList, "Afrobeat Backs", true);
        const auto backsText = EffectChains::describe (st->b->pluginList);
        check (afro.size() == 3 && roles.joinIntoString (", ") == "Lead (Afrobeat), Backs (Afrobeat), Ad-libs (Afrobeat)"
                 && EffectChains::getFactoryStyles().size() >= 5 && backs == 4 && backsText.contains ("Reverb"),
               "Chaînes d'usine par style et rôle : "_fr + roles.joinIntoString (", ") + " ; styles : "
                 + EffectChains::getFactoryStyles().joinIntoString (", ") + " ; Afrobeat Backs chargée : "_fr + backsText);
        next();
    });

    //==============================================================================
    // La fenêtre Bibliothèque se dessine (capture vérifiée à l'œil)
    steps.push_back ([check, outDir] (std::function<void()> next)
    {
        PresetLibraryPanel panel ({});
        panel.setSize (760, 560);
        check (saveSnapshot (panel, outDir.getChildFile ("capture-bibliotheque.png")),
               "Bibliothèque : fenêtre presets / collections / chaînes dessinée (capture-bibliotheque.png)"_fr);
        next();
    });

    //==============================================================================
    // Persistance dans le projet : la chaîne chargée survit à l'enregistrement et à la réouverture
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        sp->getCommandManager().invokeDirectly (CommandIDs::saveSession, false);
        st->comp = nullptr;
        st->voix = nullptr;
        st->a = nullptr;
        st->b = nullptr;
        const bool reopened = sp->reopenSessionForTest();
        int withChain = 0;

        if (reopened && sp->getEdit() != nullptr)
            for (auto* t : te::getAudioTracks (*sp->getEdit()))
                if (EffectChains::describe (t->pluginList).contains ("Voix")
                    && EffectChains::describe (t->pluginList).contains ("Reverb"))
                    ++withChain;

        check (reopened && withChain >= 1,
               "Bibliothèque : la chaîne chargée est dans le projet, retrouvée après enregistrement et réouverture"_fr);

        Presets::setRootFolderForTests ({});
        EffectChains::setRootFolderForTests ({});
        next();
    });
}
