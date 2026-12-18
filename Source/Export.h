#pragma once

#include "Sections.h"
#include "Loudness.h"

//==============================================================================
/** Exporter (V1, étape 7 ; V6, étape 8) : le mix et les pistes séparées.

    Le mix est rendu comme on l'entend (toutes les pistes, effets, groupes, Master), ou sans les effets du Master
    (pour un ingénieur de mastering). Séparément : les pistes, les groupes (les pistes qui y sortent, passées par
    leurs effets) et les retours d'effet (le son de la réverbe ou du delay seul), « avec effets » ou « secs ».
    Les fichiers séparés partent au choix du début du morceau (tous alignés : on les recale dans n'importe quel
    logiciel), du début de chaque piste, ou de la sélection de temps (la zone de boucle).
    Formats : WAV, MP3 (LAME, 128 à 320 kbps), AIFF, FLAC ; 16 bits (avec dither), 24 bits, 32 bits flottant (WAV) ; 44,1 à 96 kHz.
    Zones : tout le morceau, la boucle, une section, d'un repère au suivant.
    Après l'export, les fichiers sont mesurés (LUFS, True Peak) et un rapport est écrit à côté.

    Tout est rendu dans une copie de la session : la session ouverte n'est jamais modifiée. */
namespace Export
{
    enum class Range { wholeSong, loop, section, markers };
    enum class StemMode { withEffects, dry };
    enum class FileType { wav, aiff, flac, mp3 };

    /** Où commencent les fichiers séparés : au début du morceau (tous alignés), au début de chaque piste
        (son premier clip), ou sur la sélection de temps (la zone de boucle sur la règle).
        sameAsMix : la même zone que le mix (les anciens réglages). */
    enum class StemStart { sameAsMix, songStart, trackStart, selection };

    /** Ce qu'on exporte seul : une piste (ses clips), un groupe (les pistes qui y sortent, passées par ses effets)
        ou un retour d'effet (seulement le son de l'effet : réverbe, delay... sans le son direct des pistes). */
    enum class StemKind { track, group, fxReturn };

    struct Options
    {
        bool mix = true;
        bool mixMasterEffects = true;       // faux : le mix sans les effets du Master (DOC ART Master, limiteur...), pour un mastering
        bool stems = false;
        juce::Array<te::EditItemID> stemTracks;     // pistes, groupes et retours d'effet
        StemMode stemMode = StemMode::withEffects;
        StemStart stemStart = StemStart::sameAsMix;

        Range range = Range::wholeSong;
        te::EditItemID section;             // si range == section
        te::EditItemID markerFrom, markerTo;  // si range == markers (markerTo invalide : jusqu'à la fin du morceau)

        FileType fileType = FileType::wav;
        int bitDepth = 24;                  // 16, 24 ou 32 (flottant, en WAV seulement)
        int mp3Bitrate = 320;               // MP3 : 320, 256, 192 ou 128 kbps
        double sampleRate = 48000.0;        // 44100, 48000, 88200 ou 96000
        bool normaliseMix = false;          // crête du mix à -1 dB

        juce::File folder;                  // vide : dossier « Exports » de la session
        bool ownFolder = false;             // vrai : un dossier à part pour cet export (« Session - 2026-12-13 22h40 »)
        juce::String baseName;              // vide : le nom de la session
        juce::String mixName = "Mix";       // le fichier du mix : « <baseName> - <mixName>.wav »
        double tailSeconds = 2.0;           // « tout le morceau » : la queue des réverbes après le dernier clip
        bool writeReport = true;            // « Rapport d'export.txt » : les réglages, les fichiers et leurs niveaux mesurés

        /** Facultatif : appelé sur la copie de la session avant le rendu (par exemple pour éteindre un effet). */
        std::function<void (te::Edit&)> prepareCopy;
    };

    //==============================================================================
    // Les formats
    juce::String getFileTypeName (FileType);            // « WAV », « AIFF », « FLAC », « MP3 »
    juce::String getExtension (FileType);               // « .wav »...
    juce::Array<int> getBitDepths (FileType);           // WAV : 16, 24, 32 flottant ; AIFF et FLAC : 16, 24 ; MP3 : aucun
    juce::Array<int> getMp3Bitrates();                  // 320, 256, 192, 128 kbps
    juce::Array<int> getSampleRates (FileType = FileType::wav);    // 44100 à 96000 ; MP3 : 44100 et 48000

    /** Encode un WAV en MP3 (LAME, débit constant, en-tête de durée exacte). Renvoie un message d'erreur, vide si tout va bien. */
    juce::String encodeMp3 (const juce::File& wav, const juce::File& mp3, int kbps);
    juce::String describeFormat (const Options&);       // « WAV 24 bits, 48 kHz »

    /** La zone exportée. Vide s'il n'y a rien à exporter (pas de clip, boucle ou section absente). */
    te::TimeRange getRange (te::Edit&, const Options&);
    juce::String describeRange (te::Edit&, const Options&);     // « mesures 1 à 12 (0:24) »

    /** Ce qu'on peut exporter seul : les pistes qui ont des clips, les groupes qui reçoivent du son
        et les retours d'effet qui reçoivent des envois, dans l'ordre des pistes. */
    juce::Array<te::AudioTrack*> getStemCandidates (te::Edit&);

    /** Celles cochées au départ : les voix qui ont des clips. */
    juce::Array<te::AudioTrack*> getDefaultStemTracks (te::Edit&);

    StemKind getStemKind (const te::AudioTrack&);
    juce::String getStemLabel (const te::AudioTrack&);  // « Lead », « Bus Voix (groupe) », « Réverbe (retour d'effet) »

    /** Pour rendre `stem` seule : les pistes à rendre (elle d'abord ; celles qui sortent dedans viennent avec elle)
        et, pour un retour d'effet, les pistes qui lui envoient du son, dont le son direct est coupé (`silenced`). */
    struct StemPlan
    {
        juce::Array<te::Track*> tracksToDo;
        juce::Array<te::AudioTrack*> silenced;
    };

    StemPlan planStem (te::AudioTrack& stem);

    /** La zone rendue pour une piste séparée, selon options.stemStart (vide : rien à rendre pour elle). */
    te::TimeRange getStemRange (te::Edit&, te::AudioTrack& stem, const Options&);

    juce::File getDefaultFolder (const juce::File& sessionFile);

    /** Un nom de fichier libre dans le dossier (« Session - Lead.wav », sinon « Session - Lead 2.wav »...). */
    juce::File getUniqueFile (const juce::File& folder, const juce::String& name, const juce::String& extension = ".wav");

    struct Result
    {
        bool ok = false;
        juce::Array<juce::File> files;
        juce::String error;
        juce::File folder;                  // où sont les fichiers
        juce::File report;                  // le rapport d'export (s'il a été écrit)
        Loudness::Analysis mixLevel;        // le mix mesuré après l'export (LUFS intégré, True Peak...) ; ok faux sans mix
        juce::String summary;               // « Mix : -14,0 LUFS, crête vraie -1,0 dBTP »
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
            StemKind kind = StemKind::track;
            te::TimeRange range;                        // la zone rendue pour ce fichier
        };

        /** Ce qu'une piste séparée a changé dans la copie (sorties, coupures), remis comme avant après son rendu. */
        struct SavedState
        {
            te::EditItemID track, dest;
            juce::String device;
            bool muted = false;
        };

        void runNext();
        StemPlan prepareStem (te::AudioTrack&);
        void restoreStem();
        void measureAndReport();
        void finish (bool ok, const juce::String& error);

        te::Edit& edit;
        juce::File sessionFile;
        Options options;
        te::TimeRange range;
        juce::File folder;

        std::unique_ptr<te::Edit> copy;
        std::vector<Task> tasks;
        std::vector<SavedState> savedStates;
        std::vector<te::Plugin::Ptr> silencers;        // volumes à -100 dB ajoutés pour un retour d'effet seul
        juce::StringArray fileLabels;                   // pour le rapport : « le mix, avec les effets du Master »...
        size_t taskIndex = 0;
        std::shared_ptr<te::EditRenderer::Handle> handle;
        std::function<void (const Result&)> callback;
        Result result;
        juce::String currentTask;
        bool running = false, stemsPrepared = false, measuring = false, encoding = false;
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
    juce::ComboBox& getTypeBox()                { return typeBox; }
    juce::ComboBox& getMixMasterBox()           { return mixMasterBox; }
    juce::ComboBox& getStemStartBox()           { return stemStartBox; }
    juce::ToggleButton& getNormaliseToggle()    { return normaliseToggle; }
    juce::ToggleButton& getOwnFolderToggle()    { return ownFolderToggle; }
    juce::ToggleButton& getReportToggle()       { return reportToggle; }
    juce::TextButton& getAllStemsButton()       { return allStemsButton; }
    juce::TextButton& getNoStemsButton()        { return noStemsButton; }
    int getNumStemChoices() const               { return stemToggles.size(); }
    void setFolder (const juce::File& f);
    void setBaseName (const juce::String& n)    { nameEditor.setText (n, juce::dontSendNotification); }
    void setStemChecked (te::AudioTrack&, bool);

private:
    void timerCallback() override;
    void updateEnablement();
    void updateBitDepths();
    void showDone (const Export::Result&);

    te::Edit& edit;
    juce::File sessionFile, folder;

    juce::ToggleButton mixToggle, stemsToggle, normaliseToggle, ownFolderToggle, reportToggle;
    juce::ComboBox stemModeBox, stemStartBox, rangeBox, formatBox, rateBox, typeBox, mixMasterBox;
    juce::TextButton allStemsButton, noStemsButton;
    juce::Viewport stemsViewport;
    juce::Component stemsHolder;
    juce::OwnedArray<juce::ToggleButton> stemToggles;
    juce::Array<te::EditItemID> stemIDs;
    juce::Array<te::EditItemID> sectionIDs;
    juce::Array<std::pair<te::EditItemID, te::EditItemID>> markerRanges;    // zone « du repère 1 au repère 2 »
    juce::TextEditor nameEditor;
    juce::TextButton folderButton, exportButton, closeButton, revealButton;
    juce::Label folderLabel, statusLabel;
    double progress = 0.0;
    juce::ProgressBar progressBar { progress };

    int captionY[4] = { 16, 300, 360, 450 };

    std::unique_ptr<Export::Job> job;
    Export::Result lastResult;
    std::unique_ptr<juce::FileChooser> chooser;
};
