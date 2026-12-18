#pragma once

#include "DocArtCommon.h"
#include "Theme.h"

//==============================================================================
/** Mes réglages (V2, étape 3) : les réglages d'un effet enregistrés sous un nom, et retrouvés dans toutes les sessions.

    Un fichier par réglage, dans le dossier de l'application (DOC ART STUDIO/Réglages/<effet>/<nom>.xml).
    Marche pour tous les effets qui ont des réglages (DOC ART Voix, DOC ART Justesse, effets intégrés). */
namespace Presets
{
    juce::File getFolder (const juce::String& pluginType);
    juce::StringArray getNames (const juce::String& pluginType);

    /** Le nom du dossier des réglages d'un effet : son type pour les effets DOC ART et du moteur,
        « fabricant - nom » pour un plugin VST3 / AU (V6, étape 6). */
    juce::String getKey (te::Plugin&);

    //==============================================================================
    // Plugins VST3 / AU (V6, étape 6) : leurs réglages complets (tout l'état du plugin), leurs réglages d'usine
    /** Les réglages d'usine du plugin (ses « programmes »), s'il en a plusieurs. */
    juce::StringArray getProgramNames (te::Plugin&);
    int getCurrentProgram (te::Plugin&);
    bool setProgram (te::Plugin&, int index);

    /** Charge un fichier de réglage VST3 (.vstpreset), comme ceux fournis par les fabricants. */
    bool loadVstPresetFile (te::Plugin&, const juce::File&);

    /** Enregistre les réglages de l'effet sous ce nom (remplace un réglage du même nom). */
    bool save (te::Plugin&, const juce::String& name);

    /** Remet les réglages enregistrés (un seul pas d'Annuler). */
    bool load (te::Plugin&, const juce::String& name);

    bool remove (const juce::String& pluginType, const juce::String& name);

    /** Pour le test automatique : un dossier à part (sans toucher aux vrais réglages). */
    void setRootFolderForTests (const juce::File&);
}

//==============================================================================
/** Le menu « Mes réglages » des fenêtres des effets DOC ART : les réglages tout prêts (s'il y en a),
    les miens, enregistrer, supprimer. */
class PresetBar  : public juce::Component
{
public:
    /** `factoryNames` / `applyFactory` : les réglages tout prêts de l'effet (facultatifs). */
    PresetBar (te::Plugin&, juce::StringArray factoryNames = {}, std::function<void (int)> applyFactory = {});

    void resized() override;

    /** Les actions du menu (aussi utilisées par le test automatique). */
    void saveAs (const juce::String& name);
    void loadMine (const juce::String& name);

private:
    void rebuildMenu();
    void choose (int id);
    void askName();
    void askManage();
    void askDelete();

    te::Plugin& plugin;
    juce::StringArray factory;
    std::function<void (int)> applyFactory;
    juce::ComboBox box;
    juce::StringArray mine;
};
