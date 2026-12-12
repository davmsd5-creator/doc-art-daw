#pragma once

#include "Sections.h"

//==============================================================================
/** Exporter (V1, étape 7) : le mix et les pistes séparées en WAV.

    Le mix est rendu comme on l'entend (toutes les pistes, effets, groupes, Master).
    Les pistes séparées sont rendues une par une, chacune comme si elle sortait directement :
    « avec effets » (ses inserts, son volume et son panoramique) ou « sèches » (le son des clips seul).
    Les pistes séparées partent toutes du même instant : on les recale dans n'importe quel logiciel.

    Tout est rendu dans une copie de la session : la session ouverte n'est jamais modifiée. */
namespace Export
{
    enum class Range { wholeSong, loop, section };
    enum class StemMode { withEffects, dry };

    struct Options
    {
        bool mix = true;
        bool stems = false;
        juce::Array<te::EditItemID> stemTracks;
        StemMode stemMode = StemMode::withEffects;

        Range range = Range::wholeSong;
        te::EditItemID section;             // si range == section

        int bitDepth = 24;                  // 16, 24 ou 32 (flottant)
        double sampleRate = 48000.0;        // 44100 ou 48000
        bool normaliseMix = false;          // crête du mix à -1 dB

        juce::File folder;                  // vide : dossier « Exports » de la session
        juce::String baseName;              // vide : le nom de la session
        juce::String mixName = "Mix";       // le fichier du mix : « <baseName> - <mixName>.wav »
        double tailSeconds = 2.0;           // « tout le morceau » : la queue des réverbes après le dernier clip

        /** Facultatif : appelé sur la copie de la session avant le rendu (par exemple pour éteindre un effet). */
        std::function<void (te::Edit&)> prepareCopy;
    };

    /** La zone exportée. Vide s'il n'y a rien à exporter (pas de clip, boucle ou section absente). */
    te::TimeRange getRange (te::Edit&, const Options&);
    juce::String describeRange (te::Edit&, const Options&);     // « mesures 1 à 12 (0:24) »

    /** Les pistes proposées pour l'export séparé : celles qui ont des clips. */
    juce::Array<te::AudioTrack*> getStemCandidates (te::Edit&);

    /** Celles cochées au départ : les voix qui ont des clips. */
    juce::Array<te::AudioTrack*> getDefaultStemTracks (te::Edit&);

    juce::File getDefaultFolder (const juce::File& sessionFile);

    /** Un nom de fichier libre dans le dossier (« Session - Lead.wav », sinon « Session - Lead 2.wav »...). */
    juce::File getUniqueFile (const juce::File& folder, const juce::String& name);

    struct Result
    {
        bool ok = false;
        juce::Array<juce::File> files;
        juce::String error;
    };

    /** Un export en cours (les fichiers sont rendus l'un après l'autre, en arrière-plan). */
    class Job
    {
    public:
        Job (te::Edit&, const juce::File& sessionFile, Options);
        ~Job();

        /** Lance l'export. `onDone` est appelé sur le fil principal à la fin. */
        void start (std::function<void (const Result&)> onDone);
        void cancel();

        float getProgress() const;                      // 0 à 1, pour tout l'export
        juce::String getCurrentTask() const     { return currentTask; }
        bool isRunning() const                  { return running; }

    private:
        struct Task
        {
            juce::String name;                          // « Mix », « Lead »...
            te::EditItemID track;                       // piste séparée (invalide : le mix)
        };

        void runNext();
        void finish (bool ok, const juce::String& error);

        te::Edit& edit;
        juce::File sessionFile;
        Options options;
        te::TimeRange range;
        juce::File folder;

        std::unique_ptr<te::Edit> copy;
        std::vector<Task> tasks;
        size_t taskIndex = 0;
        std::shared_ptr<te::EditRenderer::Handle> handle;
        std::function<void (const Result&)> callback;
        Result result;
        juce::String currentTask;
        bool running = false, stemsPrepared = false;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    };
}

//==============================================================================
/** La fenêtre « Exporter » : quoi, quelle zone, quel format, où. */
class ExportPanel  : public juce::Component,
                     private juce::Timer
{
public:
    ExportPanel (te::Edit&, const juce::File& sessionFile);
    ~ExportPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Les choix affichés dans la fenêtre. */
    Export::Options getOptions() const;

    /** Lance l'export avec les choix affichés (bouton « Exporter »). */
    void startExport();

    bool isExporting() const    { return job != nullptr && job->isRunning(); }
    const Export::Result& getLastResult() const     { return lastResult; }

    /** Appelé quand l'export est fini (pour le test automatique). */
    std::function<void (const Export::Result&)> onFinished;
    std::function<void()> onCloseRequested;

    // Accès pour le test automatique
    juce::ToggleButton& getMixToggle()          { return mixToggle; }
    juce::ToggleButton& getStemsToggle()        { return stemsToggle; }
    juce::ComboBox& getRangeBox()               { return rangeBox; }
    juce::ComboBox& getFormatBox()              { return formatBox; }
    juce::ComboBox& getRateBox()                { return rateBox; }
    juce::ComboBox& getStemModeBox()            { return stemModeBox; }
    juce::ToggleButton& getNormaliseToggle()    { return normaliseToggle; }
    void setFolder (const juce::File& f);
    void setBaseName (const juce::String& n)    { nameEditor.setText (n, juce::dontSendNotification); }
    void setStemChecked (te::AudioTrack&, bool);

private:
    void timerCallback() override;
    void updateEnablement();
    void showDone (const Export::Result&);

    te::Edit& edit;
    juce::File sessionFile, folder;

    juce::ToggleButton mixToggle, stemsToggle, normaliseToggle;
    juce::ComboBox stemModeBox, rangeBox, formatBox, rateBox;
    juce::Viewport stemsViewport;
    juce::Component stemsHolder;
    juce::OwnedArray<juce::ToggleButton> stemToggles;
    juce::Array<te::EditItemID> stemIDs;
    juce::Array<te::EditItemID> sectionIDs;
    juce::TextEditor nameEditor;
    juce::TextButton folderButton, exportButton, closeButton, revealButton;
    juce::Label folderLabel, statusLabel;
    double progress = 0.0;
    juce::ProgressBar progressBar { progress };

    std::unique_ptr<Export::Job> job;
    Export::Result lastResult;
    std::unique_ptr<juce::FileChooser> chooser;
};
