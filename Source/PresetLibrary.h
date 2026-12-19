#pragma once

#include "Presets.h"
#include "EffectChains.h"

//==============================================================================
/** Bibliothèque centrale (cahier des charges V6, §15, §21, §24) :
    moteur central de presets, collections personnelles et gestionnaire de chaînes vocales.

    - Un preset individuel = les réglages réels d'un seul effet (fichier XML existant de « Mes réglages »,
      enrichi de métadonnées : catégorie par rôle vocal, favori, version, dates). Les anciens fichiers
      sans métadonnées restent lisibles tels quels (migration douce, rien n'est réécrit sans action).
    - Une collection = une liste personnelle de presets (avec leurs données à l'export), globale ou par projet.
    - Une chaîne = plusieurs effets dans l'ordre avec leurs états (voir EffectChains).
    Les trois ne se confondent pas. Aucune application automatique : charger reste une action de l'utilisateur. */
namespace PresetLibrary
{
    /** Catégories par rôle vocal (§15, §21, §24). */
    juce::StringArray getCategories();

    /** Un preset ou une chaîne personnelle ne s'écrase jamais sans confirmation : si `exists`, demande
        « Remplacer » / « Annuler » (l'ancienne version reste dans Versions), sinon appelle `then` tout de suite. */
    void confirmReplace (bool exists, const juce::String& what, std::function<void()> then);
    bool presetExists (te::Plugin&, const juce::String& name);

    struct PresetInfo
    {
        juce::String name, pluginKey, category;
        bool favourite = false;
        bool factory = false;
        int version = 1;
        juce::File file;
    };

    /** Tous les presets utilisateur, filtrés par recherche (nom, effet, catégorie), catégorie et favoris. */
    juce::Array<PresetInfo> listPresets (const juce::String& search = {}, const juce::String& category = {},
                                         bool favouritesOnly = false, const juce::String& pluginKey = {});

    /** Enregistre les réglages réels de l'effet avec catégorie ; réenregistrer archive l'ancienne version. */
    bool savePreset (te::Plugin&, const juce::String& name, const juce::String& category);
    bool renamePreset (const juce::String& pluginKey, const juce::String& oldName, const juce::String& newName);
    bool duplicatePreset (const juce::String& pluginKey, const juce::String& name, const juce::String& newName);
    bool setPresetFavourite (const juce::String& pluginKey, const juce::String& name, bool favourite);
    bool setPresetCategory (const juce::String& pluginKey, const juce::String& name, const juce::String& category);
    bool removePreset (const juce::String& pluginKey, const juce::String& name);

    /** Versions archivées d'un preset (numéros croissants) et retour à une version. */
    juce::Array<int> listPresetVersions (const juce::String& pluginKey, const juce::String& name);
    bool restorePresetVersion (const juce::String& pluginKey, const juce::String& name, int version);

    /** Export / import d'un fichier de preset (.xml, paramètres réels inclus). L'import renvoie le nom importé. */
    bool exportPreset (const juce::String& pluginKey, const juce::String& name, const juce::File& destination);
    juce::String importPreset (const juce::File& source);

    //==============================================================================
    // Presets d'usine par rôle vocal (éditables : les charger puis « Enregistrer mes réglages »)
    struct FactoryPreset
    {
        juce::String name, pluginKey, category;
        std::vector<std::pair<juce::String, float>> values;
    };

    const std::vector<FactoryPreset>& getFactoryPresets();
    juce::Array<PresetInfo> listFactoryPresets (const juce::String& search = {}, const juce::String& category = {},
                                                const juce::String& pluginKey = {});
    /** Applique un preset d'usine à l'effet (un pas d'Annuler). Faux si l'effet ne correspond pas. */
    bool applyFactoryPreset (te::Plugin&, const juce::String& name);

    //==============================================================================
    // Collections personnelles (§24)
    struct CollectionItem
    {
        juce::String pluginKey, presetName;
        bool factory = false;
    };

    struct CollectionInfo
    {
        juce::String name, category, project;
        bool favourite = false;
        int version = 1;
        juce::Array<CollectionItem> items;
        juce::File file;
    };

    juce::File getCollectionsFolder();
    /** Collections globales + celles du projet donné, filtrées par recherche, catégorie et favoris. */
    juce::Array<CollectionInfo> listCollections (const juce::String& search = {}, const juce::String& category = {},
                                                 bool favouritesOnly = false, const juce::String& project = {});
    bool createCollection (const juce::String& name, const juce::String& category, const juce::String& project = {});
    bool renameCollection (const juce::String& oldName, const juce::String& newName);
    bool duplicateCollection (const juce::String& name, const juce::String& newName);
    bool removeCollection (const juce::String& name);
    bool setCollectionFavourite (const juce::String& name, bool favourite);
    bool setCollectionCategory (const juce::String& name, const juce::String& category);
    bool addToCollection (const juce::String& collection, const CollectionItem&);
    bool removeFromCollection (const juce::String& collection, const CollectionItem&);
    juce::Array<int> listCollectionVersions (const juce::String& name);
    bool restoreCollectionVersion (const juce::String& name, int version);
    /** L'export embarque les données réelles des presets ; l'import les restaure avec la collection. */
    bool exportCollection (const juce::String& name, const juce::File& destination);
    juce::String importCollection (const juce::File& source);
}

//==============================================================================
/** Fenêtre « Bibliothèque » : presets, collections et chaînes, recherche, catégories, favoris.
    Les chargements passent par les rappels fournis par la fenêtre principale (piste sélectionnée),
    jamais d'application automatique. */
class PresetLibraryPanel  : public juce::Component,
                            private juce::ListBoxModel
{
public:
    struct Actions
    {
        std::function<juce::String (const juce::String& pluginKey, const juce::String& name, bool factory)> loadPreset;
        std::function<juce::String (const juce::String& name, bool factory)> loadChain;
        std::function<juce::String()> currentProject;
        std::function<void (const juce::String&)> showMessage;
    };

    explicit PresetLibraryPanel (Actions);
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    struct Item
    {
        enum Kind { preset, collection, chain } kind;
        juce::String name, pluginKey, category, detail;
        bool favourite = false, factory = false;
    };

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void refresh();
    Item* selected();
    void act (const juce::String& action);
    void askNameThen (const juce::String& title, const juce::String& initial,
                      std::function<void (juce::String)> then);
    void confirmThen (const juce::String& message, std::function<void()> then);
    void message (const juce::String&);

    Actions actions;
    juce::TextEditor search;
    juce::ComboBox categoryBox, kindBox;
    juce::ToggleButton favouritesOnly { "Favoris seulement" };
    juce::ListBox list;
    juce::Label detail;
    juce::OwnedArray<juce::TextButton> buttons;
    juce::Array<Item> items;
    std::unique_ptr<juce::FileChooser> chooser;
};
