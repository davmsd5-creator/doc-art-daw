#pragma once

#include "EditHelpers.h"

//==============================================================================
/** Les chaînes d'effets et les plugins externes (V6, étape 6).

    - Une chaîne d'effets = les effets en insert d'une piste (dans l'ordre, avec leurs réglages, effets DOC ART,
      du moteur, VST3 ou AU), enregistrée sous un nom et rechargée sur n'importe quelle piste de n'importe quel projet
      (en remplaçant les effets en place, ou à la suite). L'automation n'en fait pas partie.
    - Les plugins introuvables à l'ouverture d'un projet (fait sur un autre ordinateur, plugin désinstallé) :
      on les liste, on les montre en rouge dans la console, leurs réglages restent dans le projet ;
      dès qu'une recherche les retrouve, ils se rechargent avec leurs réglages.
    - Les catégories des plugins externes (EQ, Dynamique, Espace...), pour les menus. */
namespace EffectChains
{
    juce::File getFolder();
    juce::StringArray getNames();

    /** Enregistre les effets en insert de la liste sous ce nom (remplace une chaîne du même nom). */
    bool save (te::PluginList&, const juce::String& name);

    /** Recharge une chaîne : `replace` enlève d'abord les effets en place. Renvoie le nombre d'effets ajoutés. */
    int load (te::PluginList&, const juce::String& name, bool replace);

    bool remove (const juce::String& name);

    /** « DOC ART EQ > DOC ART Compresseur > ... » : les effets en insert, dans l'ordre. */
    juce::String describe (te::PluginList&);

    /** Pour le test automatique : un dossier à part (sans toucher aux vraies chaînes). */
    void setRootFolderForTests (const juce::File&);

    //==============================================================================
    // Gestionnaire de chaînes vocales (cahier des charges V6, §21)
    struct ChainInfo
    {
        juce::String name, category, describe;
        juce::String style;     // chaînes d'usine : Afrobeat, Pop / urbain, R&B / soul...
        bool favourite = false;
        bool factory = false;
        int version = 1;
        juce::StringArray pluginNames;
    };

    /** Chaînes utilisateur filtrées (recherche, catégorie par rôle vocal, favoris). Anciens fichiers lus tels quels. */
    juce::Array<ChainInfo> listChains (const juce::String& search = {}, const juce::String& category = {},
                                       bool favouritesOnly = false);
    bool save (te::PluginList&, const juce::String& name, const juce::String& category);
    bool renameChain (const juce::String& oldName, const juce::String& newName);
    bool duplicateChain (const juce::String& name, const juce::String& newName);
    bool setChainFavourite (const juce::String& name, bool favourite);
    bool setChainCategory (const juce::String& name, const juce::String& category);
    bool exportChain (const juce::String& name, const juce::File& destination);
    juce::String importChain (const juce::File& source);
    juce::Array<int> listChainVersions (const juce::String& name);
    bool restoreChainVersion (const juce::String& name, int version);
    /** Noms des effets d'une chaîne enregistrée, dans l'ordre. */
    juce::StringArray chainPluginNames (const juce::String& name);
    /** Réorganise les effets d'une chaîne enregistrée (nouvelle version archivée). */
    bool movePluginInChain (const juce::String& name, int from, int to);
    /** Active / contourne un effet dans une chaîne enregistrée. */
    bool setPluginEnabledInChain (const juce::String& name, int index, bool enabled);
    /** Comparaison lisible de deux chaînes : effets, ordre, activations, réglages différents. */
    juce::String compareChains (const juce::String& a, const juce::String& b);

    /** Chaînes d'usine par rôle vocal, construites avec les effets natifs et leurs réglages réels. */
    juce::Array<ChainInfo> listFactoryChains (const juce::String& search = {}, const juce::String& category = {});
    /** Les styles des chaînes d'usine (Afrobeat, Pop / urbain...). */
    juce::StringArray getFactoryStyles();
    int loadFactoryChain (te::PluginList&, const juce::String& name, bool replace);

    //==============================================================================
    struct Missing
    {
        juce::String track, plugin, vendor, format;
    };

    /** Les plugins externes du projet qui ne se sont pas chargés sur cet ordinateur. */
    juce::Array<Missing> findMissing (te::Edit&);

    /** « Pro-Q 3 (FabFilter) sur Lead, ... » */
    juce::String describeMissing (const juce::Array<Missing>&);

    /** Après une recherche de plugins : recharge ceux qui manquaient. Renvoie combien sont revenus. */
    int reloadMissing (te::Edit&);

    //==============================================================================
    /** La catégorie d'un plugin externe : EQ, Dynamique, Espace, Couleur, Stéréo, Voix, Restauration,
        Master, Modulation, Outils ou Autres (d'après sa catégorie VST3, sinon son nom). */
    juce::String getCategory (const juce::PluginDescription&);
    juce::StringArray getCategoryOrder();
}
