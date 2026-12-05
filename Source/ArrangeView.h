#pragma once

#include "EditViewState.h"

//==============================================================================
/** La règle du temps (mesures) : cliquer ou glisser déplace la tête de lecture. */
class TimeRuler  : public juce::Component,
                   private juce::Timer,
                   private EditViewState::Listener
{
public:
    explicit TimeRuler (EditViewState&);
    ~TimeRuler() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void viewStateChanged() override     { repaint(); }
    void movePlayhead (float x);

    EditViewState& viewState;
    float lastPlayheadX = -100.0f;
    bool draggingLoop = false;
    te::TimeRange lastLoopRange;
    bool lastLooping = false;
};

//==============================================================================
/** L'en-tête d'une piste : couleur, nom, rôle (LEAD, BACKS...), où va le son, Mute et Solo. */
class TrackHeader  : public juce::Component,
                     public juce::SettableTooltipClient,
                     private juce::Timer
{
public:
    TrackHeader (EditViewState&, te::AudioTrack&);
    ~TrackHeader() override;

    te::AudioTrack& getTrack()      { return track; }

    /** Rafraîchit le vumètre d'entrée (appelé par la colonne des en-têtes). */
    void updateMeter();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void updateFromModel();
    void rename();
    void showInputMenu();
    bool canRecord() const;

    EditViewState& viewState;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> trackPtr;   // garde la piste en vie tant que l'en-tête existe
    te::AudioTrack& track;

    /** Le bouton « ▸ 3 prises » qui ouvre les couloirs de prises sous la piste. */
    juce::TextButton lanesButton;
    int lastNumLanes = 0, lastShownLanes = 0;
    juce::String lastLaneState;
    int getMainHeight() const;
    void mouseUp (const juce::MouseEvent&) override;

    // Couloirs de prises : une ligne par couloir affiché, avec « S » (écouter seule) et l'œil (masquer)
    int getLaneRowAt (int y) const;
    juce::Rectangle<int> getLaneRowBounds (int row) const;
    juce::Rectangle<int> getLaneSoloBounds (int row) const;
    juce::Rectangle<int> getLaneHideBounds (int row) const;
    juce::String getLaneStateText();

    LetterButton armButton { "R", Theme::record, juce::Colours::white },
                 muteButton { "M", Theme::mute }, soloButton { "S", Theme::solo };
    IconButton monitorButton { "ecoute", Icons::headphones(), Theme::monitor };

    /** Le bouton qui montre l'entrée de la carte son (« Entrée 1 ») et ouvre la liste. */
    struct InputButton  : public juce::Button
    {
        InputButton() : juce::Button ("entree")    { setWantsKeyboardFocus (false); }
        void paintButton (juce::Graphics&, bool over, bool down) override;
        juce::String text;
    };

    InputButton inputButton;
    juce::String lastName, lastOutput, lastInput;
    juce::Rectangle<int> meterArea;
    float meterLevel = 0.0f;           // niveau affiché (0..1), avec retombée douce
    juce::uint32 clipTime = 0;         // dernier dépassement (saturation)
};

//==============================================================================
/** La colonne des en-têtes de pistes (défile avec la fenêtre projet). */
class TrackHeadersPanel  : public juce::Component,
                           private juce::Timer,
                           private EditViewState::Listener
{
public:
    explicit TrackHeadersPanel (EditViewState&);
    ~TrackHeadersPanel() override;

    void rebuild();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void viewStateChanged() override     { resized(); repaint(); }
    void timerCallback() override;

    EditViewState& viewState;
    juce::OwnedArray<TrackHeader> headers;
};

//==============================================================================
/** La zone des pistes : clips avec leur forme d'onde, grille, tête de lecture.
    On y glisse son beat (ou d'autres sons) depuis le Finder / l'Explorateur. */
class ArrangeCanvas  : public juce::Component,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer,
                       private EditViewState::Listener
{
public:
    explicit ArrangeCanvas (EditViewState&);
    ~ArrangeCanvas() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    /** Appelé quand des fichiers sont lâchés : (fichiers, piste visée ou nullptr, position). */
    std::function<void (const juce::StringArray&, te::AudioTrack*, te::TimePosition)> onFilesDropped;

    /** Appelé quand on clique sur la zone vide du beat (ouvre le choix du fichier). */
    std::function<void()> onImportBeatClicked;

    void editContentChanged()       { thumbnailsNeedCheck = true; repaint(); }

private:
    void timerCallback() override;
    void viewStateChanged() override        { repaint(); }

    const EditViewState::Row* rowAt (const std::vector<EditViewState::Row>&, float y) const;
    juce::Rectangle<float> getClipBounds (te::Clip&, const EditViewState::Row&) const;
    juce::Rectangle<float> getEmptyBeatZone (const EditViewState::Row&) const;

    void paintGrid (juce::Graphics&);
    void paintClip (juce::Graphics&, te::Clip&, juce::Rectangle<float>, juce::Colour, bool selected);
    void paintWaveform (juce::Graphics&, te::WaveAudioClip&, juce::Rectangle<float>, juce::Colour);
    te::SmartThumbnail* getThumbnail (te::WaveAudioClip&);
    void updateDropTarget (int x, int y);

    EditViewState& viewState;
    te::Edit& edit;

    struct ThumbEntry
    {
        juce::File file;
        std::unique_ptr<te::SmartThumbnail> thumb;
    };

    std::map<te::EditItemID, ThumbEntry> thumbnails;
    bool thumbnailsNeedCheck = false;

    /** Formes d'onde des prises en cours d'enregistrement (une par piste). */
    std::map<te::EditItemID, te::RecordingThumbnailManager::Thumbnail::Ptr> recordingThumbs;
    void paintRecordings (juce::Graphics&, const std::vector<EditViewState::Row>&);
    int recordingRepaintCounter = 0;

    // Couloirs de prises
    void paintLanes (juce::Graphics&, const EditViewState::Row&);
    void paintLoop (juce::Graphics&);

    struct LaneDrag
    {
        te::EditItemID trackID;
        int lane = -1;
        float startX = 0.0f, endX = 0.0f;
        bool active = false;
    };

    LaneDrag laneDrag;

    /** Le dernier passage choisi en glissant dans un couloir (pour le clic droit : le copier vers une nouvelle piste...). */
    struct LaneSelection
    {
        te::EditItemID trackID;
        int lane = -1;
        te::TimeRange range;
    };

    LaneSelection laneSelection;

    /** Le couloir (vrai numéro) sous la souris, s'il y en a un. */
    bool laneHitTest (const std::vector<EditViewState::Row>&, juce::Point<float>, te::AudioTrack*& track, int& lane) const;

    te::AudioTrack* dropTrack = nullptr;
    bool dragActive = false;
    float dropX = -1.0f, lastPlayheadX = -100.0f;
};

//==============================================================================
/** La fenêtre projet complète : règle + en-têtes + pistes + barres de défilement. */
class ArrangeView  : public juce::Component,
                     private juce::ScrollBar::Listener,
                     private EditViewState::Listener,
                     private te::ValueTreeAllEventListener,
                     private juce::AsyncUpdater
{
public:
    ArrangeView (te::Edit&, te::SelectionManager&);
    ~ArrangeView() override;

    EditViewState& getViewState()     { return viewState; }
    ArrangeCanvas& getCanvas()        { return canvas; }

    void paint (juce::Graphics&) override;
    void resized() override;

    void zoomToFitProject();
    void scrollToPlayhead();

private:
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void viewStateChanged() override;
    void updateScrollBars();

    void valueTreeChanged() override {}
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override;
    void handleAsyncUpdate() override;

    te::Edit& edit;
    EditViewState viewState;

    TimeRuler ruler { viewState };
    TrackHeadersPanel headers { viewState };
    ArrangeCanvas canvas { viewState };
    juce::ScrollBar hScroll { false }, vScroll { true };
    IconButton zoomInButton { "zoomIn", Icons::zoomIn() }, zoomOutButton { "zoomOut", Icons::zoomOut() };

    bool tracksChanged = false, contentChanged = false, updatingScrollBars = false;
};
