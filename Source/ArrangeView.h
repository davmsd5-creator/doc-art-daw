#pragma once

#include "EditViewState.h"

//==============================================================================
/** La règle du temps (mesures) en haut de la fenêtre projet : clic = déplacer la tête de lecture,
    glisser dans la moitié haute = choisir la zone de boucle. */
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
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void viewStateChanged() override     { repaint(); }

    EditViewState& viewState;
    bool draggingLoop = false;
    te::TimePosition loopAnchor;
    float lastPlayheadX = -100.0f;
};

//==============================================================================
/** L'en-tête d'une piste : nom, couleur, Mute, Solo, enregistrement, écoute, entrée, volume. */
class TrackHeader  : public juce::Component,
                     private juce::Timer
{
public:
    TrackHeader (EditViewState&, te::AudioTrack&);
    ~TrackHeader() override;

    te::AudioTrack& getTrack()      { return track; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    std::function<void (te::AudioTrack&)> onDeleteRequested;

private:
    void timerCallback() override;
    void updateFromModel();
    void showInputMenu();
    void showContextMenu();

    EditViewState& viewState;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> trackPtr;   // garde la piste en vie tant que l'en-tête existe
    te::AudioTrack& track;

    juce::Label nameLabel;
    LetterButton muteButton { "M", Theme::mute }, soloButton { "S", Theme::solo },
                 armButton { "R", Theme::record, juce::Colours::white }, monitorButton { "E", Theme::monitor, juce::Colours::white };
    juce::TextButton inputButton;
    juce::Slider volumeSlider;
};

//==============================================================================
/** La colonne des en-têtes de pistes (défile avec la fenêtre projet). */
class TrackHeadersPanel  : public juce::Component,
                           private EditViewState::Listener
{
public:
    explicit TrackHeadersPanel (EditViewState&);
    ~TrackHeadersPanel() override;

    void rebuild();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;

    std::function<void (te::AudioTrack&)> onDeleteTrack;
    std::function<void()> onAddTrack;

private:
    void viewStateChanged() override     { resized(); repaint(); }

    EditViewState& viewState;
    juce::OwnedArray<TrackHeader> headers;
};

//==============================================================================
/** La zone des pistes : clips avec leur forme d'onde, grille, boucle, tête de lecture.
    On peut y glisser des fichiers audio depuis le Finder / l'Explorateur. */
class ArrangeCanvas  : public juce::Component,
                       public juce::FileDragAndDropTarget,
                       private juce::Timer,
                       private juce::ChangeListener,
                       private EditViewState::Listener
{
public:
    explicit ArrangeCanvas (EditViewState&);
    ~ArrangeCanvas() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    /** Appelé quand des fichiers sont lâchés : (fichiers, index de piste, position). */
    std::function<void (const juce::StringArray&, int, te::TimePosition)> onFilesDropped;
    std::function<void (te::Clip&)> onRenameClip;
    std::function<void()> onAddTrack;

    void editContentChanged();

    int getContentHeight() const;

private:
    enum class DragMode { none, move, trimStart, trimEnd, fadeIn, fadeOut, lasso, playhead };

    struct ClipHit
    {
        te::Clip* clip = nullptr;
        te::AudioTrack* track = nullptr;
        int trackIndex = -1;
        juce::Rectangle<float> bounds;
        DragMode zone = DragMode::none;
    };

    struct DraggedClip
    {
        te::Clip::Ptr clip;
        te::ClipPosition originalPosition;
        int originalTrackIndex = 0;
    };

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void viewStateChanged() override        { repaint(); }

    juce::Array<te::AudioTrack*> getTracks() const      { return EditHelpers::getTracks (viewState.edit); }
    int trackIndexAt (float y) const;
    juce::Rectangle<float> getLaneBounds (int trackIndex) const;
    juce::Rectangle<float> getClipBounds (te::Clip&, int trackIndex) const;
    ClipHit hitTestClip (juce::Point<float>) const;

    void paintGrid (juce::Graphics&);
    void paintClip (juce::Graphics&, te::Clip&, juce::Rectangle<float>, juce::Colour, bool selected, bool hovered);
    void paintWaveform (juce::Graphics&, te::WaveAudioClip&, juce::Rectangle<float>, juce::Colour);
    void paintRecording (juce::Graphics&);
    te::SmartThumbnail* getThumbnail (te::WaveAudioClip&);

    void startClipDrag (const ClipHit&, const juce::MouseEvent&);
    void showClipMenu (te::Clip&);
    void showLaneMenu (int trackIndex, te::TimePosition);
    void updateLassoSelection();

    EditViewState& viewState;
    te::Edit& edit;

    struct ThumbEntry
    {
        juce::File file;
        std::unique_ptr<te::SmartThumbnail> thumb;
    };

    std::map<te::EditItemID, ThumbEntry> thumbnails;
    int timerTicks = 0;

    DragMode dragMode = DragMode::none;
    juce::Array<DraggedClip> draggedClips;
    ClipHit dragHit;
    bool hasDuplicatedForDrag = false, mouseMovedSinceDown = false;
    juce::Point<float> mouseDownPos;
    juce::Rectangle<float> lassoRect;

    te::Clip* hoveredClip = nullptr;
    int dropTrackIndex = -1;
    float dropX = -1.0f;
    float lastPlayheadX = -100.0f;
    bool wasRecording = false;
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

    std::function<void (te::AudioTrack&)> onDeleteTrack;
    std::function<void()> onAddTrack;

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
    IconButton addTrackButton { "addTrack", Icons::plus() };
    IconButton zoomInButton { "zoomIn", Icons::zoomIn() }, zoomOutButton { "zoomOut", Icons::zoomOut() };
    juce::Label tracksLabel;

    bool tracksChanged = false, contentChanged = false, updatingScrollBars = false;
};
