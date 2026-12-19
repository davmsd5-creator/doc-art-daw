#pragma once

#include "PresetLibrary.h"

//==============================================================================
/** Browser et Média (phase 5) : tout ce qu'on peut mettre dans un projet, au même endroit.
    Audio, beats, plugins, presets, chaînes, références, projets récents. Préécoute réelle des sons
    (une petite session de lecture à part, jouée par la carte son, sans toucher au projet).
    Rien n'est ajouté tout seul : chaque ajout est une action de l'utilisateur (double-clic ou bouton). */
namespace MediaBrowser
{
    enum class Kind { audio = 0, beats, plugins, presets, chains, references, recent };

    juce::StringArray getKindNames();

    struct Entry
    {
        Kind kind = Kind::audio;
        juce::String name, detail, key;     // key : type d'effet, clé du preset...
        juce::File file;
        bool factory = false;
    };

    /** Les éléments d'une catégorie, filtrés par la recherche (nom, détail). `projectFolder` : le dossier du projet ouvert. */
    juce::Array<Entry> list (te::Engine&, Kind, const juce::String& search, const juce::File& projectFolder);

    bool isAudioFile (const juce::File&);
    /** Un beat : un fichier audio dont le nom donne un tempo (« 98 bpm ») ou parle de beat / instru / riddim. */
    bool looksLikeBeat (const juce::File&);

    /** Le dossier de sons choisi par l'utilisateur (par défaut : Musique). */
    juce::File getAudioFolder();
    void setAudioFolder (const juce::File&);

    /** Les morceaux de référence (pour comparer son mix) : une liste personnelle, gardée entre les sessions. */
    juce::StringArray getReferences();
    bool addReference (const juce::File&);
    bool removeReference (const juce::File&);

    /** Pour le test automatique : réglages à part, sans toucher aux vrais. */
    void setSettingsFileForTests (const juce::File&);

    //==============================================================================
    /** La préécoute : joue un fichier audio par la carte son, dans une session à part. */
    class Preview
    {
    public:
        explicit Preview (te::Engine& e) : engine (e) {}
        ~Preview()                                      { stop(); }

        bool play (const juce::File&);
        void stop();
        bool isPlaying() const;
        juce::File getFile() const                      { return file; }

    private:
        te::Engine& engine;
        std::unique_ptr<te::Edit> edit;
        juce::File file;
    };
}

//==============================================================================
/** Fenêtre « Browser et Média » (touche F). */
class MediaBrowserPanel  : public juce::Component,
                           private juce::ListBoxModel,
                           private juce::Timer
{
public:
    struct Actions
    {
        std::function<juce::File()> projectFolder;
        std::function<juce::String (const juce::File&, bool beat, bool reference)> addAudio;
        std::function<juce::String (const MediaBrowser::Entry&)> addPlugin;
        std::function<juce::String (const juce::String& pluginKey, const juce::String& name, bool factory)> loadPreset;
        std::function<juce::String (const juce::String& name, bool factory)> loadChain;
        std::function<void (const juce::File&)> openProject;
        std::function<void (const juce::String&)> showMessage;
    };

    MediaBrowserPanel (te::Engine&, Actions);
    ~MediaBrowserPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Aussi utilisés par le test automatique
    void setKind (MediaBrowser::Kind);
    void setSearch (const juce::String&);
    int getNumItems() const                                 { return items.size(); }
    const MediaBrowser::Entry* getItem (int i) const        { return juce::isPositiveAndBelow (i, items.size()) ? &items.getReference (i) : nullptr; }
    void selectRow (int);
    /** Préécouter / arrêter l'élément choisi (son seulement). */
    void togglePreview();
    /** L'action principale de l'élément choisi : ajouter au projet, charger, ouvrir. */
    void useSelected();
    MediaBrowser::Preview& getPreview()                     { return preview; }
    juce::String getLastMessage() const                     { return lastMessage; }

private:
    int getNumRows() override                               { return items.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override                 { updateButtons(); }
    void timerCallback() override                           { updateButtons(); list.repaint(); }
    void refresh();
    void updateButtons();
    void message (const juce::String&);
    const MediaBrowser::Entry* selected() const;

    te::Engine& engine;
    Actions actions;
    MediaBrowser::Preview preview;
    juce::ComboBox kindBox;
    juce::TextEditor search;
    juce::ListBox list;
    juce::TextButton previewButton, useButton, folderButton, removeButton;
    juce::Label detail;
    juce::Array<MediaBrowser::Entry> items;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastMessage;
};
