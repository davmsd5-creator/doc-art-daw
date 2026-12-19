#pragma once

#include "EditViewState.h"
#include "ClipEdit.h"
#include "Waveform.h"
#include "Sections.h"

//==============================================================================
/** La règle du temps (mesures) : cliquer ou glisser déplace la tête de lecture. */
class TimeRuler  : public juce::Component,
                   public juce::SettableTooltipClient,
                   private juce::Timer,
                   private juce::ChangeListener,
                   private EditViewState::Listener
{
public:
    explicit TimeRuler (EditViewState&);
    ~TimeRuler() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    /** Le repère sous ce point de la règle (son étiquette ou son trait), ou nullptr. */
    te::MarkerClip* markerAt (juce::Point<float>) const;

    /** Le menu d'un repère (ou de la règle si `marker` est nullptr). */
    void showMarkerMenu (te::MarkerClip* marker, te::TimePosition at);

    /** Ce qu'on attrape sur la zone de boucle de la règle : son bord gauche, son bord droit ou toute la zone (le centre). */
    enum class LoopGrab { none, start, end, whole };
    LoopGrab loopGrabAt (juce::Point<float>) const;

    /** Ce que la règle affiche (choix enregistré dans le projet ; anciens projets : mesures et temps). */
    enum class Format { bars = 0, seconds, samples, timecode };
    static Format getFormat (const te::Edit&);
    static void setFormat (te::Edit&, Format);
    static juce::String getFormatName (Format);
    /** Le temps écrit comme la règle l'affiche : « 5 », « 1:02,5 », « 2 734 000 », « 00:01:02:12 ». */
    static juce::String formatTime (te::Edit&, te::TimePosition, Format);
    /** Le sous-menu « Règle : afficher en ». */
    static juce::PopupMenu createFormatMenu (te::Edit&, std::function<void()> changed);

private:
    void timerCallback() override;
    void viewStateChanged() override     { repaint(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void movePlayhead (float x);
    juce::Rectangle<float> getMarkerLabelBounds (te::MarkerClip&, juce::Graphics* g = nullptr) const;

    EditViewState& viewState;
    float lastPlayheadX = -100.0f;
    bool draggingLoop = false;
    LoopGrab loopGrab = LoopGrab::none;     // déplacer ou redimensionner la boucle existante
    bool loopMoved = false;
    te::TimeRange loopAtGrab;               // la boucle quand on l'a prise
    te::TimePosition positionBeforeLoopClick;   // la tête de lecture avant un clic sur la boucle (double-clic : on la remet)
    te::TimeRange lastLoopRange;
    bool lastLooping = false;

    // Repères (V6, étape 5)
    te::EditItemID draggedMarker;
    bool markerMoved = false;
    float markerGrabOffset = 0.0f;   // où on a pris le repère (pour qu'il ne saute pas sous la souris)
};

//==============================================================================
/** Ce qu'ont en commun les en-têtes de pistes et de dossiers : on peut les glisser pour réorganiser. */
class HeaderBase  : public juce::Component
{
public:
    virtual te::Track& getItem() = 0;

    /** Rafraîchit le vumètre d'entrée (appelé par la colonne des en-têtes). */
    virtual void updateMeter() {}

protected:
    /** Glisser l'en-tête vers le haut ou le bas : déplace la piste (dans un dossier, ou hors d'un dossier). */
    void dragHeader (const juce::MouseEvent&);
    bool finishDrag (const juce::MouseEvent&);     // true si c'était un glisser (pas un clic)
    bool dragging = false;
};

//==============================================================================
/** L'en-tête d'une piste : couleur, nom, rôle (LEAD, BACKS...), où va le son, Mute et Solo. */
class TrackHeader  : public HeaderBase,
                     public juce::SettableTooltipClient,
                     private juce::Timer
{
public:
    TrackHeader (EditViewState&, te::AudioTrack&);
    ~TrackHeader() override;

    te::AudioTrack& getTrack()      { return track; }
    te::Track& getItem() override   { return track; }

    /** Rafraîchit le vumètre d'entrée (appelé par la colonne des en-têtes). */
    void updateMeter() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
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

    // Hauteur de la piste (cahier des charges §7.6) : glisser le bord bas de l'en-tête, ou menu Petite / Moyenne / Grande
    bool isOnHeightEdge (juce::Point<int>) const;
    void addHeightMenu (juce::PopupMenu&);
    int getRow1Y() const;               // la ligne du nom et des boutons (centrée quand la piste est basse)
    bool showsSecondRow() const;        // rôle, sortie, bouton des prises
    bool showsInputRow() const;         // entrée de la carte son et vumètre
    struct HeightDrag { bool active = false; int startHeight = 0; };
    HeightDrag heightDrag;

    // Couloirs de prises : une ligne par couloir affiché, avec « S » (écouter seule) et l'œil (masquer)
    int getLaneRowAt (int y) const;
    juce::Rectangle<int> getLaneRowBounds (int row) const;
    juce::Rectangle<int> getLaneSoloBounds (int row) const;
    juce::Rectangle<int> getLaneHideBounds (int row) const;
    juce::String getLaneStateText();

    LetterButton armButton { "R", Theme::record, juce::Colours::white },
                 muteButton { "M", Theme::mute }, soloButton { "S", Theme::solo },
                 autoButton { "A", Theme::automation };

    // Couloirs d'automation : le paramètre (menu), le mode de la piste, la valeur, + et ×
    int getAutoLaneAt (int y) const;
    juce::Rectangle<int> getAutoLaneBounds (int lane) const;
    juce::Rectangle<int> getAutoNameBounds (int lane) const;
    juce::Rectangle<int> getAutoCloseBounds (int lane) const;
    juce::Rectangle<int> getAutoModeBounds (int lane) const;
    juce::Rectangle<int> getAutoAddBounds (int lane) const;
    void paintAutomationLanes (juce::Graphics&);
    void showAutomationParamMenu (int lane, bool addNew);
    void showAutomationModeMenu();
    juce::String getAutoStateText();
    juce::String lastAutoState;
    bool lastHasAutomation = false;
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
/** L'en-tête d'un dossier : flèche pour l'ouvrir ou le fermer, nom, nombre de pistes dedans, Mute et Solo. */
class FolderHeader  : public HeaderBase,
                      public juce::SettableTooltipClient,
                      private juce::Timer
{
public:
    FolderHeader (EditViewState&, te::FolderTrack&);
    ~FolderHeader() override;

    te::Track& getItem() override   { return folder; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void updateFromModel();
    juce::Rectangle<int> getArrowBounds() const     { return { 9, 0, 20, getHeight() }; }

    EditViewState& viewState;
    juce::ReferenceCountedObjectPtr<te::FolderTrack> folderPtr;
    te::FolderTrack& folder;
    LetterButton muteButton { "M", Theme::mute }, soloButton { "S", Theme::solo };
    juce::String lastState;
};

//==============================================================================
/** La colonne des en-têtes de pistes (défile avec la fenêtre projet).
    On y glisse les en-têtes pour réorganiser les pistes et les ranger dans les dossiers. */
class TrackHeadersPanel  : public juce::Component,
                           private juce::Timer,
                           private EditViewState::Listener
{
public:
    explicit TrackHeadersPanel (EditViewState&);
    ~TrackHeadersPanel() override;

    void rebuild();
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;     // clic droit sous les en-têtes : créer des pistes

    /** Glisser-déposer d'un en-tête (position dans cette colonne). */
    void headerDragged (te::Track&, juce::Point<int>);
    void headerDropped (te::Track&, juce::Point<int>);

    /** Où irait une piste lâchée à cette hauteur (pour le glisser-déposer et le test automatique). */
    struct DropTarget
    {
        bool valid = false;
        te::FolderTrack* parent = nullptr;  // le dossier où elle va (nullptr = hors dossier)
        te::Track* before = nullptr;        // juste avant cette piste (nullptr = à la fin)
        te::FolderTrack* into = nullptr;    // lâchée sur un dossier : dedans, à la fin
        int lineY = -1, lineX = 0;          // le trait qui montre où elle va
    };

    DropTarget findDropTarget (te::Track& dragged, int y) const;

private:
    void viewStateChanged() override     { resized(); repaint(); }
    void timerCallback() override;

    EditViewState& viewState;
    juce::OwnedArray<HeaderBase> headers;

    te::EditItemID draggedID;
    DropTarget currentDrop;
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
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scaleFactor) override;

    //==============================================================================
    // Édition des clips (étape 5)
    /** Les zones d'un clip sous la souris, comme dans Cubase : poignées de fondu en haut aux coins,
        poignée de volume en haut au milieu, bords pour rallonger ou raccourcir, le reste pour déplacer. */
    enum class ClipZone { none, body, trimStart, trimEnd, fadeIn, fadeOut, gain };

    /** Le clip joué sous ce point (et son rectangle), ou nullptr. */
    te::Clip* clipAt (juce::Point<float>, juce::Rectangle<float>* bounds = nullptr) const;
    ClipZone getClipZone (te::Clip&, juce::Rectangle<float> bounds, juce::Point<float>) const;

    /** Le menu d'un clip (clic droit) : aussi utilisé par le test automatique (`show` faux : le menu est seulement préparé). */
    juce::PopupMenu showClipMenu (te::Clip&, double timeAtMouse, bool show = true);

    //==============================================================================
    // Les prises, directement sur la piste (sans ouvrir les couloirs)
    struct TakeAt
    {
        int lane = -1, take = 0;
        te::Clip* clip = nullptr;
    };

    /** Les prises qui passent sous ce clip joué (une par prise, dans l'ordre des couloirs). */
    static juce::Array<TakeAt> getTakesUnder (te::AudioTrack&, te::Clip&);

    /** La petite étiquette « ▾ 3 prises » d'un clip joué, quand il y a plusieurs prises à cet endroit (vide sinon). */
    juce::Rectangle<float> getTakeBadgeBounds (te::Clip&, juce::Rectangle<float> clipBounds) const;

    /** Le menu de l'étiquette des prises : choisir la prise jouée à cet endroit, ou envoyer une prise vers une nouvelle piste. */
    void showTakeMenu (te::Clip&);
    juce::PopupMenu getTakeMenu (te::Clip&);

    /** Copie la prise de ce clip sur une nouvelle piste indépendante, juste sous la sienne (décalée de `delta` secondes).
        La prise d'origine reste sur la piste. Une seule étape d'annulation. Renvoie la nouvelle piste. */
    te::AudioTrack* sendTakeToNewTrack (te::Clip&, double delta = 0.0);

    // Fondus et volume des clips (clic droit et menu Audio) ; current : le clip dont on coche la valeur actuelle
    static juce::PopupMenu makeFadeMenu (std::function<juce::Array<te::Clip*>()> selected, te::Clip* current, bool in);
    static juce::PopupMenu makeGainMenu (std::function<juce::Array<te::Clip*>()> selected, te::Clip* current);

    // Ce qu'on dessine pendant l'enregistrement : en boucle, le passage en cours ET celui qui vient de finir.
    // from/to : où sur la ligne du temps ; source : où dans le fichier enregistré ; pass : 1, 2, 3... (0 hors boucle)
    struct RecordingBand { double from, to, source; int pass; bool live; };
    static std::vector<RecordingBand> getRecordingBands (double punchIn, double now, bool looping, double loopStart, double loopEnd);

    /** Le menu du clic droit dans la zone vide des pistes (sous la dernière piste) : créer des pistes. */
    void showEmptyAreaMenu();
    juce::PopupMenu getEmptyAreaMenu();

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

    struct WaveListener  : public juce::ChangeListener
    {
        std::function<void()> onChange;
        void changeListenerCallback (juce::ChangeBroadcaster*) override  { if (onChange) onChange(); }
    };

    WaveListener waveListener;
    bool thumbnailsNeedCheck = false;

    /** Formes d'onde des prises en cours d'enregistrement (une par piste). */
    std::map<te::EditItemID, te::RecordingThumbnailManager::Thumbnail::Ptr> recordingThumbs;
    void paintRecordings (juce::Graphics&, const std::vector<EditViewState::Row>&);
    int recordingRepaintCounter = 0;

    // Couloirs de prises
    void paintLanes (juce::Graphics&, const EditViewState::Row&);
    void paintLoop (juce::Graphics&);

    // Dossiers, groupes et pistes d'effet
    void paintFolderRow (juce::Graphics&, const EditViewState::Row&);
    juce::String getRoutingText (te::AudioTrack&) const;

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

    // Édition des clips à la souris (étape 5)
    struct ClipDrag
    {
        ClipZone zone = ClipZone::none;
        bool lasso = false, copy = false, altClick = false, moved = false;
        te::Clip::Ptr clip;                         // le clip cliqué
        juce::ReferenceCountedArray<te::Clip> clips;  // les clips sélectionnés qui bougent avec lui
        juce::Point<float> start, current;
        double clickTime = 0.0, origStart = 0.0, origEnd = 0.0;
        float origGain = 0.0f;
        double delta = 0.0;         // aperçu du déplacement (secondes)
        int trackDelta = 0;         // aperçu du déplacement (pistes)
        double trimTime = 0.0;      // aperçu du nouveau bord
        bool toNewTrack = false;    // lâché dans la zone vide sous les pistes : la prise part sur une nouvelle piste
        bool deselectOnClick = false;   // Maj/Cmd + clic sur un clip déjà choisi : il est retiré du choix (s'il n'a pas bougé)
    };

    ClipDrag clipDrag;
    te::EditItemID hoverClipID;
    void paintFades (juce::Graphics&, te::Clip&, juce::Rectangle<float> body, bool showHandles);
    void paintEditPreview (juce::Graphics&, const std::vector<EditViewState::Row>&);
    void paintSilencePreview (juce::Graphics&, const std::vector<EditViewState::Row>&);
    void finishClipDrag (const juce::MouseEvent&);
    const EditViewState::Row* rowForTrack (const std::vector<EditViewState::Row>&, const te::Track*) const;

    //==============================================================================
    // Couloirs d'automation (V6, étape 4) : la courbe sous la piste, ses points
    struct AutoHit
    {
        te::AudioTrack* track = nullptr;
        te::AutomatableParameter* param = nullptr;
        int lane = -1;
        juce::Rectangle<float> area;    // le couloir entier
    };

    bool autoHitTest (const std::vector<EditViewState::Row>&, juce::Point<float>, AutoHit&) const;
    static juce::Rectangle<float> getAutoCurveArea (juce::Rectangle<float> lane)    { return lane.reduced (0.0f, 7.0f).withTrimmedBottom (1.0f); }
    float autoValueToY (te::AutomatableParameter&, float value, juce::Rectangle<float> area) const;
    float autoYToValue (te::AutomatableParameter&, float y, juce::Rectangle<float> area) const;
    int findAutoPoint (const AutoHit&, juce::Point<float>) const;
    void paintAutomationBackground (juce::Graphics&, const EditViewState::Row&);
    void paintAutomation (juce::Graphics&, const EditViewState::Row&);
    bool automationMouseDown (const juce::MouseEvent&);
    void showAutomationMenu (const AutoHit&, int point, juce::Point<float>);

    struct AutoDrag
    {
        te::EditItemID trackID;
        juce::String key;
        int point = -1;
        bool active = false, moved = false, created = false;
        double minTime = 0.0, maxTime = 1.0e9;

        // Alt+glisser : dessin à main levée (comme le crayon de Logic)
        bool draw = false;
        double lastDrawTime = 0.0;
        float lastDrawX = 0.0f;
        int drawnPoints = 0;

        // Maj+glisser : réglage fin de la valeur (dix fois plus précis, le temps ne bouge pas, comme Cubase)
        double startTime = 0.0;
        float startNorm = 0.0f, startY = 0.0f;
        std::unique_ptr<te::Edit::UndoTransactionInhibitor> inhibitor;
    };

    AutoDrag autoDrag;
    te::EditItemID autoHoverTrack;
    juce::String autoHoverKey;
    int autoHoverPoint = -1;
    bool wasRecordingAutomation = false;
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
    TimeRuler& getRuler()             { return ruler; }
    SectionsLane& getSectionsLane()   { return sections; }

    /** Calage sur la grille (touche J) : allumé ou éteint. */
    void setSnapEnabled (bool);
    TrackHeadersPanel& getHeaders()   { return headers; }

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
    SectionsLane sections { viewState };
    TrackHeadersPanel headers { viewState };
    ArrangeCanvas canvas { viewState };
    IconButton snapButton { "grille", Icons::magnet() };
    juce::ScrollBar hScroll { false }, vScroll { true };
    IconButton zoomInButton { "zoomIn", Icons::zoomIn() }, zoomOutButton { "zoomOut", Icons::zoomOut() };
    IconButton addTrackButton { "ajouterPiste", Icons::plus() };

    bool tracksChanged = false, contentChanged = false, updatingScrollBars = false;
    static constexpr int sectionsHeight = 24;
};
