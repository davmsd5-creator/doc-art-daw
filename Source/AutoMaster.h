#pragma once

#include "Export.h"
#include "Master.h"

//==============================================================================
/** « Préparer le master pour le streaming » (V5, étape 3).

    Rien ne change dans la session pendant le calcul :
    1. Le morceau est rendu tel quel, sans « DOC ART Master » (dans une copie de la session) ;
    2. sa loudness et sa crête réelle sont mesurées, puis le traitement de DOC ART Master est essayé hors
       ligne, avec plusieurs Gains, jusqu'à tomber sur -14 LUFS intégré (le limiteur garde la crête réelle
       sous le plafond, -1 dBTP) ;
    3. le Gain trouvé est mis dans DOC ART Master (ajouté à la fin des effets du Master s'il n'y était pas),
       et le fader du Master, qui agit après lui, est remis à 0 dB : en une seule action à annuler ;
    4. le morceau est rendu à nouveau, avec DOC ART Master, et mesuré : les chiffres montrés sont ceux
       du vrai résultat.
    La fenêtre explique chaque chiffre, puis « Exporter le master » le rend en WAV 24 bits, 44,1 kHz. */
namespace AutoMaster
{
    constexpr float targetLufs = -14.0f;
    constexpr double renderSampleRate = 44100.0;

    struct Result
    {
        bool ok = false;
        bool reached = false;               // -14 LUFS à 0,5 LU près
        bool added = false;                 // DOC ART Master a été ajouté sur le Master
        bool masterFaderReset = false;      // le fader du Master (qui agit après) a été remis à 0 dB
        float masterFaderWasDb = 0.0f;
        juce::String error;
        Loudness::Analysis before, after;   // le mix tel quel, puis le master
        float gainDb = 0.0f, previousGainDb = 0.0f, maxLimitingDb = 0.0f;
        MasterDsp::Settings settings;
        int tries = 0;
    };

    /** Ajoute « DOC ART Master » à la fin des effets du Master (nullptr si les 8 cases sont prises). */
    MasterPlugin* addMasterPlugin (te::Edit&);

    //==============================================================================
    class Job
    {
    public:
        Job (te::Edit&, const juce::File& sessionFile);
        ~Job();

        /** Lance le calcul ; `onDone` est appelé sur le fil principal à la fin. */
        void start (std::function<void (const Result&)> onDone);
        bool isRunning() const              { return running; }
        float getProgress() const;
        juce::String getStatus() const;

        struct Shared;

    private:
        struct SearchOutcome;

        void renderPremaster();
        void searchFrom (const juce::File&);
        void searchDone (const SearchOutcome&);
        void verify();
        Export::Options renderOptions (const juce::String& name) const;
        void finish();

        te::Edit& edit;
        juce::File sessionFile, tempFolder;
        te::EditItemID masterID;
        Result result;
        std::unique_ptr<Export::Job> render;
        std::shared_ptr<Shared> shared;
        std::function<void (const Result&)> callback;
        int stage = 0;
        bool running = false;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    };

    /** L'explication de la fenêtre : une petite formation sur la loudness, la crête réelle et le master. */
    juce::String explain (const Result&);

    //==============================================================================
    /** La fenêtre « Le master pour le streaming ». */
    class Panel  : public juce::Component,
                   private juce::Timer
    {
    public:
        Panel (te::Edit&, const juce::File& sessionFile);
        ~Panel() override;

        void start();
        bool isDone() const                             { return done; }
        const Result& getResult() const                 { return result; }

        /** Exporte le master (WAV 24 bits, 44,1 kHz) dans ce dossier ; `onDone` reçoit le fichier (vide : échec). */
        void exportMaster (const juce::File& folder, std::function<void (const juce::File&)> onDone = {});
        bool isExporting() const                        { return exportJob != nullptr; }
        const juce::File& getExportedFile() const       { return exportedFile; }
        const Loudness::Analysis& getExportedAnalysis() const  { return exportedAnalysis; }

        std::function<void()> onClose;              // fermer la fenêtre
        std::function<void()> onOpenMaster;         // fermer la fenêtre, puis ouvrir DOC ART Master

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void timerCallback() override;
        void showResult();

        te::Edit& edit;
        juce::File sessionFile;
        std::unique_ptr<Job> job;
        Result result;
        bool done = false;
        double progress = 0.0;
        juce::ProgressBar progressBar { progress };
        juce::TextEditor lesson;
        juce::TextButton exportButton, openButton, revealButton, closeButton;
        std::unique_ptr<Export::Job> exportJob;
        juce::File exportedFile;
        Loudness::Analysis exportedAnalysis;
        juce::String exportStatus;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Panel)
    };
}
