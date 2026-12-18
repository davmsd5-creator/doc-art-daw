#pragma once

#include "Lanes.h"
#include "Tracks.h"

//==============================================================================
/** Accorder (V3) : l'éditeur de notes, façon VariAudio de Cubase.

    Une prise est analysée (sa hauteur toutes les 10 ms), découpée en notes, puis on corrige :
    chaque note peut monter ou descendre (au demi-ton, ou au cent avec Alt), être calée sur la gamme,
    son vibrato peut être lissé, son volume changé ; on peut couper une note, en recoller deux,
    déplacer son début et sa fin, et choisir des transitions plus ou moins douces entre les notes.

    « Appliquer » fabrique une version accordée du fichier de la prise (le fichier d'origine n'est jamais
    touché) et le clip la joue ; les corrections sont gardées dans le clip : on peut rouvrir l'éditeur et
    les changer, revenir à la prise d'origine, ou annuler (Cmd+Z).

    Le rendu change la hauteur période par période (méthode PSOLA) : le timbre de la voix est gardé,
    même quand une note est déplacée de plusieurs demi-tons. Toutes les heures sont en secondes dans
    le fichier d'origine. */
namespace Tuning
{
    constexpr double frameSeconds = 0.010;
    constexpr float defaultGlideMs = 20.0f, minGlideMs = 5.0f, maxGlideMs = 200.0f;
    constexpr double minNoteSeconds = 0.03;

    struct Frame
    {
        double time = 0.0;          // secondes dans le fichier
        float midi = -1.0f;         // hauteur (69 = La 440 Hz), -1 = pas de note
    };

    struct Note
    {
        double start = 0.0, end = 0.0;  // secondes dans le fichier
        float detected = 0.0f;          // hauteur chantée (médiane)
        float target = 0.0f;            // hauteur voulue
        float straighten = 0.0f;        // 0 = vibrato intact, 1 = note toute droite
        float gainDb = 0.0f;            // volume de la note

        bool isPitchCorrected() const   { return std::abs (target - detected) > 0.005f || straighten > 0.001f; }
        bool isCorrected() const        { return isPitchCorrected() || std::abs (gainDb) > 0.01f; }
    };

    struct Analysis
    {
        juce::File source;
        double sampleRate = 44100.0, offset = 0.0, length = 0.0;    // la partie analysée du fichier
        std::vector<Frame> frames;
        std::vector<Note> notes;
        bool ok = false;
    };

    /** La partie du fichier jouée par le clip (le fichier d'origine si le clip est déjà accordé). */
    struct Region
    {
        juce::File file;
        double offset = 0.0, length = 0.0;
    };

    /** Vide si le clip peut être accordé, sinon la raison (clip en boucle, inversé...). */
    juce::String canTune (te::Clip&);
    Region getRegion (te::WaveAudioClip&);

    /** Analyse une partie d'un fichier (peut tourner dans un autre fil : `shouldStop` l'interrompt). */
    Analysis analyseFile (const juce::File&, double offsetSeconds, double lengthSeconds,
                          const std::atomic<bool>* shouldStop = nullptr, std::atomic<float>* progress = nullptr);

    /** Analyse la partie jouée par le clip et reprend les corrections déjà faites. */
    Analysis analyse (te::WaveAudioClip&);

    /** Découpe les hauteurs en notes. */
    std::vector<Note> segment (const std::vector<Frame>&);

    /** La hauteur chantée (médiane) entre deux instants ; -1 s'il n'y a pas de note. */
    float detectedBetween (const Analysis&, double start, double end);

    /** Cale les notes sur la gamme (à `amount` près : 1 = juste sur la note). */
    void quantise (std::vector<Note>&, int root, bool minor, bool chromatic, float amount);
    float quantisedTarget (float detected, int root, bool minor, float amount);

    /** Hauteur voulue pour une hauteur chantée à l'intérieur de la note. */
    float correctedMidi (const Note&, float detectedMidi);

    // Retoucher les notes (V3, étape 2). Les notes restent triées et ne se chevauchent jamais.
    /** Coupe la note en deux à `time` ; chaque moitié garde la correction de la note. */
    bool splitNote (const Analysis&, std::vector<Note>&, int index, double time);
    /** Recolle les notes choisies qui se suivent ; renvoie l'index de la première note recollée (-1 : rien). */
    int glueNotes (const Analysis&, std::vector<Note>&, const juce::Array<int>& indices);
    /** Déplace le début et la fin d'une note (sans chevaucher ses voisines) ; la hauteur voulue ne change pas. */
    bool setNoteBounds (const Analysis&, std::vector<Note>&, int index, double start, double end);

    juce::String noteName (float midi);      // « La 4 »

    // Les corrections gardées dans le clip
    juce::String notesToString (const std::vector<Note>&);
    std::vector<Note> notesFromString (const juce::String&);
    std::vector<Note> getSavedNotes (const te::Clip&);
    float getSavedGlide (const te::Clip&);
    /** Les corrections gardées dans la partie analysée, plus les notes trouvées là où il n'y en a pas. */
    std::vector<Note> mergeWithSaved (const std::vector<Note>& found, const std::vector<Note>& saved, double offset, double length);

    /** Fabrique le fichier accordé : tout le fichier d'origine, avec les notes corrigées. */
    bool render (const Analysis&, const std::vector<Note>&, const juce::File& dest, float glideMs = defaultGlideMs);

    /** Rend seulement un passage, sans rien écrire (pour entendre une note avant d'appliquer) :
        `out` reçoit le son corrigé de [from, to] (secondes dans le fichier d'origine). */
    bool renderPassage (const Analysis&, const std::vector<Note>&, double from, double to, float glideMs,
                        juce::AudioBuffer<float>& out, double& sampleRate);

    /** Le même passage, tel qu'il a été chanté (pour comparer à l'origine). */
    bool readPassage (const Analysis&, double from, double to, juce::AudioBuffer<float>& out, double& sampleRate);

    /** L'écoute des notes dans « Accorder » : un petit lecteur branché sur la carte son, à côté du transport.
        Il joue un passage (une fois, ou en boucle pendant qu'on glisse une note) ; un nouveau passage peut prendre
        la place du précédent sans repartir du début (la note qu'on monte ou descend s'entend changer en direct). */
    class Audition  : private juce::AudioIODeviceCallback
    {
    public:
        explicit Audition (juce::AudioDeviceManager&);
        ~Audition() override;

        void play (juce::AudioBuffer<float>, double sampleRate, bool loop, bool keepPosition, float gain = 1.0f);
        void stop();
        bool isPlaying() const;
        int getNumPlays() const                                         { return plays; }
        std::shared_ptr<const juce::AudioBuffer<float>> getCurrent() const;

    private:
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                               const juce::AudioIODeviceCallbackContext&) override;
        void audioDeviceAboutToStart (juce::AudioIODevice*) override;
        void audioDeviceStopped() override {}

        juce::AudioDeviceManager& deviceManager;
        mutable juce::SpinLock lock;
        std::shared_ptr<const juce::AudioBuffer<float>> current;
        double sourceRate = 48000.0, deviceRate = 48000.0, position = 0.0;
        bool loop = false, playing = false;
        std::atomic<int> plays { 0 };
    };

    /** Rend la version accordée et la fait jouer par le clip (sans aucune correction : la prise d'origine). */
    bool applyToClip (te::WaveAudioClip&, const Analysis&, const std::vector<Note>&, float glideMs = defaultGlideMs);

    bool isTuned (const te::Clip&);
    juce::File getOriginalFile (te::Clip&);
    bool revertToOriginal (te::WaveAudioClip&);

    /** Une heure du fichier d'origine dans le temps du morceau, pour ce clip. */
    double fileTimeToEditTime (const te::Clip&, double fileTime);

    // Harmonies et MIDI (V3, étape 3)
    enum class Interval { thirdAbove, thirdBelow, fifthAbove, fifthBelow, octaveAbove, octaveBelow };
    juce::String getIntervalName (Interval);        // « tierce au-dessus »
    int getIntervalDegrees (Interval);              // +2, -2, +4, -4, +7, -7 degrés de la gamme

    /** La note de la gamme `degrees` degrés plus haut (ou plus bas) ; la note doit être dans la gamme. */
    int moveInScale (int midiNote, int root, bool minor, int degrees);

    /** Les notes de l'harmonie : chaque note va à l'intervalle voulu dans la gamme (en gardant sa justesse). */
    std::vector<Note> makeHarmony (const std::vector<Note>&, int root, bool minor, Interval);

    /** Fabrique la voix d'harmonie (depuis la prise d'origine) et la pose sur une nouvelle piste sous celle du
        clip, à -4 dB et vers la même sortie, en une seule action à annuler. Le clip de l'harmonie se retouche
        dans « Accorder » comme les autres. Renvoie la nouvelle piste (nullptr et `error` sinon). */
    te::AudioTrack* createHarmonyTrack (te::WaveAudioClip&, const Analysis&, const std::vector<Note>&, float glideMs,
                                        Interval, juce::String& error);

    /** Les notes en fichier MIDI (au tempo de la session, à leur place dans le morceau). */
    bool exportMidi (te::Clip&, const std::vector<Note>&, const juce::File&);
    juce::File getDefaultMidiFile (te::Clip&);
}

//==============================================================================
/** La fenêtre « Accorder » : les notes de la prise sur une grille de piano. */
class NoteEditor  : public juce::Component,
                    private juce::Timer,
                    private juce::ScrollBar::Listener
{
public:
    explicit NoteEditor (te::WaveAudioClip&);
    ~NoteEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    bool keyPressed (const juce::KeyPress&) override;
    void modifierKeysChanged (const juce::ModifierKeys&) override;

    bool isReady() const                            { return ready; }
    te::Clip* getClip() const                       { return clip.get(); }
    std::vector<Tuning::Note>& getNotes()           { return notes; }
    const Tuning::Analysis& getAnalysis() const     { return analysis; }
    bool hasUnappliedChanges() const                { return changed; }
    float getGlideMs() const                        { return glideMs; }

    /** Les corrections pas encore appliquées le sont quand on ferme la fenêtre (pas quand on ferme la session). */
    void setApplyOnClose (bool shouldApply)         { applyOnClose = shouldApply; }

    // Les actions (boutons, clavier, et le test automatique)
    juce::Rectangle<float> getNoteBounds (int index) const;
    float timeToX (double fileTime) const;
    void selectNote (int index, bool addToSelection = false);
    void selectAll();
    void clearSelection();
    const juce::Array<int>& getSelection() const    { return selection; }
    void quantiseSelection();
    void straightenSelection (float amount01);
    void setSelectionGain (float db);
    void setGlide (float ms);
    void transposeSelection (float semitones, bool toWholeSemitone);
    void resetSelection();
    bool splitAt (int index, double fileTime);
    void splitSelection();
    bool glueSelection();
    bool apply();
    bool revert();
    void listen();

    // L'écoute sans appliquer (le petit lecteur à côté du transport)
    /** Joue les notes choisies (ou `indices`) telles qu'elles sont réglées, ou d'origine si on compare (N). */
    bool auditionNotes (const juce::Array<int>& indices, bool loop = false);
    void stopAudition();
    /** Comparer à l'origine (O) : l'écoute joue la prise telle qu'elle a été chantée, sans changer de place. */
    void setCompareOriginal (bool);
    bool isComparingOriginal() const                { return compareOriginal; }
    void setLiveAudition (bool shouldHear)          { liveAudition = shouldHear; updateButtons(); }
    bool isLiveAudition() const                     { return liveAudition; }
    Tuning::Audition* getAudition() const           { return audition.get(); }
    int getAuditionRequests() const                 { return auditionRequests; }

    // Le transport, sans quitter la fenêtre
    void togglePlay();
    void goToStart();
    void setLoopOnSelection (bool);
    te::AudioTrack* createHarmony (Tuning::Interval);
    bool exportMidiTo (const juce::File&);

    juce::TextButton& getPlayButton()               { return playButton; }
    juce::TextButton& getLoopButton()               { return loopButton; }
    juce::TextButton& getCompareButton()            { return compareButton; }
    juce::TextButton& getNoteListenButton()         { return noteListenButton; }
    juce::Slider& getAmountSlider()                 { return amountSlider; }
    juce::Slider& getStraightenSlider()             { return straightenSlider; }
    juce::Slider& getGainSlider()                   { return gainSlider; }
    juce::Slider& getGlideSlider()                  { return glideSlider; }

    std::function<void (const juce::String&)> onMessage;

private:
    enum class DragMode { none, pitch, start, end };
    enum class Zone { none, body, start, end };

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void analysisFinished();
    void setView (double start, double length);
    void markChanged();
    void updateButtons();
    void updateSlidersFromSelection();
    void message (const juce::String&);
    Zone zoneAt (juce::Point<float>, int& noteIndex) const;
    void updateCursor (juce::Point<float>, juce::ModifierKeys);

    juce::Rectangle<int> getNotesArea() const;
    juce::Rectangle<int> getRulerArea() const;
    float midiToY (float midi) const;
    float yToMidi (float y) const;
    double xToTime (float x) const;
    double fileTimeToEditTime (double fileTime) const;
    double editTimeToFileTime (double editTime) const;
    int noteAt (juce::Point<float>) const;
    juce::Array<int> getTargets() const;        // la sélection, sinon toutes les notes
    void requestAudition (double from, double to, bool loop, bool keepPosition);
    std::pair<double, double> getPassage (const juce::Array<int>& indices) const;

    te::Clip::Ptr clip;
    Tuning::Region region;
    Tuning::Analysis analysis;
    std::vector<Tuning::Note> notes;
    float glideMs = Tuning::defaultGlideMs;

    std::thread worker;
    std::atomic<bool> stopWorker { false }, workerDone { false };
    std::atomic<float> progress { 0.0f };
    Tuning::Analysis pending;

    bool ready = false, changed = false, applyOnClose = true;
    double viewStart = 0.0, viewLength = 1.0;
    float lowMidi = 48.0f, highMidi = 72.0f;
    juce::Array<int> selection;
    std::vector<float> dragStartTargets;
    float dragStartY = 0.0f;
    double dragStartTime = 0.0;
    DragMode dragMode = DragMode::none;
    int dragNote = -1;
    bool dragging = false;
    float lastPlayheadX = -1.0f;

    juce::TextButton quantiseButton, resetButton, splitButton, glueButton, harmonyButton, midiButton,
                     revertButton, listenButton, applyButton,
                     startButton, playButton, loopButton, noteListenButton, compareButton, liveButton;
    juce::Label timeLabel;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Slider amountSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight },
                 straightenSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight },
                 gainSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight },
                 glideSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label amountLabel, straightenLabel, gainLabel, glideLabel, statusLabel;
    juce::ScrollBar scrollBar { false };

    // L'écoute : le lecteur, puis le fil qui rend les passages (arrêté en premier à la fermeture)
    std::unique_ptr<Tuning::Audition> audition;
    juce::ThreadPool auditionPool { 1 };
    std::atomic<int> auditionGeneration { 0 };
    int auditionRequests = 0;
    bool compareOriginal = false, liveAudition = true, dragAuditioning = false;
    float lastAuditionTarget = 0.0f;
    double lastFrom = 0.0, lastTo = 0.0;
    bool lastLoop = false;
};
