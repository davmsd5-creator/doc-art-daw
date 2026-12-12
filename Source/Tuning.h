#pragma once

#include "Lanes.h"
#include "Tracks.h"

//==============================================================================
/** Accorder (V3) : l'éditeur de notes, façon VariAudio de Cubase.

    Une prise est analysée (sa hauteur toutes les 10 ms), découpée en notes, puis on corrige :
    chaque note peut monter ou descendre (au demi-ton, ou au cent avec Alt), être calée sur la gamme,
    et son vibrato peut être lissé. « Appliquer » fabrique une version accordée du fichier de la prise
    (le fichier d'origine n'est jamais touché) et le clip la joue ; les corrections sont gardées dans
    le clip : on peut rouvrir l'éditeur et les changer, revenir à la prise d'origine, ou annuler (Cmd+Z).

    Toutes les heures sont en secondes dans le fichier d'origine. */
namespace Tuning
{
    constexpr double frameSeconds = 0.010;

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

        bool isCorrected() const    { return std::abs (target - detected) > 0.005f || straighten > 0.001f; }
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

    /** Cale les notes sur la gamme (à `amount` près : 1 = juste sur la note). */
    void quantise (std::vector<Note>&, int root, bool minor, bool chromatic, float amount);
    float quantisedTarget (float detected, int root, bool minor, float amount);

    /** Hauteur voulue pour une hauteur chantée à l'intérieur de la note. */
    float correctedMidi (const Note&, float detectedMidi);

    juce::String noteName (float midi);      // « La 4 »

    // Les corrections gardées dans le clip
    juce::String notesToString (const std::vector<Note>&);
    std::vector<Note> notesFromString (const juce::String&);
    std::vector<Note> getSavedNotes (const te::Clip&);
    /** Les corrections gardées dans la partie analysée, plus les notes trouvées là où il n'y en a pas. */
    std::vector<Note> mergeWithSaved (const std::vector<Note>& found, const std::vector<Note>& saved, double offset, double length);

    /** Fabrique le fichier accordé : tout le fichier d'origine, avec les notes corrigées. */
    bool render (const Analysis&, const std::vector<Note>&, const juce::File& dest);

    /** Rend la version accordée et la fait jouer par le clip (sans aucune correction : la prise d'origine). */
    bool applyToClip (te::WaveAudioClip&, const Analysis&, const std::vector<Note>&);

    bool isTuned (const te::Clip&);
    juce::File getOriginalFile (te::Clip&);
    bool revertToOriginal (te::WaveAudioClip&);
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
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isReady() const                            { return ready; }
    te::Clip* getClip() const                       { return clip.get(); }
    std::vector<Tuning::Note>& getNotes()           { return notes; }
    const Tuning::Analysis& getAnalysis() const     { return analysis; }
    bool hasUnappliedChanges() const                { return changed; }

    /** Les corrections pas encore appliquées le sont quand on ferme la fenêtre (pas quand on ferme la session). */
    void setApplyOnClose (bool shouldApply)         { applyOnClose = shouldApply; }

    // Les actions (boutons, clavier, et le test automatique)
    juce::Rectangle<float> getNoteBounds (int index) const;
    void selectNote (int index, bool addToSelection = false);
    void selectAll();
    void clearSelection();
    const juce::Array<int>& getSelection() const    { return selection; }
    void quantiseSelection();
    void straightenSelection (float amount01);
    void transposeSelection (float semitones, bool toWholeSemitone);
    void resetSelection();
    bool apply();
    bool revert();
    void listen();

    juce::Slider& getAmountSlider()                 { return amountSlider; }
    juce::Slider& getStraightenSlider()             { return straightenSlider; }

    std::function<void (const juce::String&)> onMessage;

private:
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void analysisFinished();
    void setView (double start, double length);
    void markChanged();
    void updateButtons();
    void message (const juce::String&);

    juce::Rectangle<int> getNotesArea() const;
    juce::Rectangle<int> getRulerArea() const;
    float midiToY (float midi) const;
    float yToMidi (float y) const;
    float timeToX (double fileTime) const;
    double xToTime (float x) const;
    double fileTimeToEditTime (double fileTime) const;
    double editTimeToFileTime (double editTime) const;
    int noteAt (juce::Point<float>) const;
    juce::Array<int> getTargets() const;        // la sélection, sinon toutes les notes

    te::Clip::Ptr clip;
    Tuning::Region region;
    Tuning::Analysis analysis;
    std::vector<Tuning::Note> notes;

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
    bool dragging = false;
    float lastPlayheadX = -1.0f;

    juce::TextButton quantiseButton, resetButton, revertButton, listenButton, applyButton;
    juce::Slider amountSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight },
                 straightenSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label amountLabel, straightenLabel, statusLabel;
    juce::ScrollBar scrollBar { false };
};
