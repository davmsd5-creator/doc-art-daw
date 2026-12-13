#pragma once

#include <set>

#include "Tracks.h"
#include "InputMeter.h"
#include "Lanes.h"
#include "Automation.h"

//==============================================================================
/** L'état de l'affichage de la fenêtre projet : zoom, défilement, hauteur des pistes, piste sélectionnée. */
class EditViewState
{
public:
    EditViewState (te::Edit& e, te::SelectionManager& sm)
        : edit (e), selectionManager (sm)
    {
    }

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void viewStateChanged() = 0;
    };

    void addListener (Listener* l)       { listeners.add (l); }
    void removeListener (Listener* l)    { listeners.remove (l); }

    //==============================================================================
    float timeToX (double seconds) const     { return (float) ((seconds - viewStart) * pixelsPerSecond); }
    double xToTime (float x) const           { return viewStart + (double) x / pixelsPerSecond; }
    float timeToX (te::TimePosition t) const { return timeToX (t.inSeconds()); }

    void setViewStart (double newStart)
    {
        newStart = juce::jmax (0.0, newStart);

        if (newStart != viewStart)
        {
            viewStart = newStart;
            notify();
        }
    }

    void setPixelsPerSecond (double pps, float anchorX = 0.0f)
    {
        pps = juce::jlimit (1.0, 3000.0, pps);
        const double anchorTime = xToTime (anchorX);
        pixelsPerSecond = pps;
        viewStart = juce::jmax (0.0, anchorTime - anchorX / pixelsPerSecond);
        notify();
    }

    void zoom (double factor, float anchorX)    { setPixelsPerSecond (pixelsPerSecond * factor, anchorX); }

    void setScrollY (int newY)
    {
        newY = juce::jlimit (0, juce::jmax (0, getContentHeight() - 60), newY);

        if (newY != scrollY)
        {
            scrollY = newY;
            notify();
        }
    }

    //==============================================================================
    /** Une ligne de la fenêtre projet : la piste, sa position verticale (sans défilement) et sa hauteur.
        Sous une piste voix, on peut ouvrir les couloirs de prises (un couloir par prise).
        Un dossier a sa ligne à lui ; les pistes rangées dedans sont décalées vers la droite. */
    struct Row
    {
        te::AudioTrack* track = nullptr;    // la piste audio (nullptr pour un dossier)
        te::FolderTrack* folder = nullptr;  // le dossier (nullptr pour une piste audio)
        te::Track* item = nullptr;          // l'un ou l'autre
        int depth = 0;                      // dans combien de dossiers elle est rangée
        int y = 0, height = 0;
        bool compact = false;
        int mainHeight = 0;     // la piste elle-même
        int numLanes = 0;       // couloirs de prises affichés dessous
        int autoTop = 0;        // où commencent les couloirs d'automation (depuis le haut de la ligne)
        int numAutoLanes = 0;   // couloirs d'automation affichés dessous (volume, panoramique, effets...)
    };

    /** Les retours d'effets et le Bus Voix n'ont pas de clips : ils prennent moins de place. */
    int getMainHeightFor (te::AudioTrack& t) const
    {
        return VocalSession::isReturnOrBus (VocalSession::getRole (t)) ? compactHeight : trackHeight;
    }

    /** Nombre de couloirs de prises affichés sous la piste (les couloirs masqués ne sont pas comptés). */
    int getNumLanesShown (te::AudioTrack& t) const
    {
        if (! isLanesOpen (t) || ! Lanes::hasLanes (t))
            return 0;

        return Lanes::getShownLanes (t).size();
    }

    /** Couloirs d'automation affichés sous la piste (après les couloirs de prises). */
    int getNumAutoLanesShown (te::AudioTrack& t) const
    {
        if (! Automation::isShown (t))
            return 0;

        return Automation::getLanes (t).size();
    }

    /** Où commencent les couloirs d'automation, depuis le haut de la ligne de la piste. */
    int getAutoTopFor (te::AudioTrack& t) const
    {
        const int lanes = getNumLanesShown (t);
        return getMainHeightFor (t) + (lanes > 0 ? lanes * laneHeight + 4 : 0);
    }

    int getHeightFor (te::AudioTrack& t) const
    {
        return getAutoTopFor (t) + getNumAutoLanesShown (t) * autoLaneHeight;
    }

    std::vector<Row> getRows() const
    {
        std::vector<Row> rows;
        int y = 0;

        for (auto& item : Tracks::getTracksInOrder (edit, true))
        {
            Row r;
            r.item = item.track;
            r.depth = item.depth;
            r.y = y;

            if (auto folder = dynamic_cast<te::FolderTrack*> (item.track))
            {
                r.folder = folder;
                r.mainHeight = r.height = folderHeight;
                r.compact = true;
            }
            else if (auto t = dynamic_cast<te::AudioTrack*> (item.track))
            {
                r.track = t;
                r.mainHeight = getMainHeightFor (*t);
                r.numLanes = getNumLanesShown (*t);
                r.autoTop = getAutoTopFor (*t);
                r.numAutoLanes = getNumAutoLanesShown (*t);
                r.height = r.autoTop + r.numAutoLanes * autoLaneHeight;
                r.compact = r.mainHeight == compactHeight;
            }
            else
            {
                continue;
            }

            rows.push_back (r);
            y += r.height;
        }

        return rows;
    }

    //==============================================================================
    /** Couloirs de prises ouverts ou fermés sous une piste. */
    bool isLanesOpen (te::AudioTrack& t) const      { return openLanes.count (t.itemID) > 0; }

    /** Couloirs d'automation affichés ou cachés sous une piste (enregistré dans le projet).
        Les afficher sur une piste qui n'en a pas encore ouvre celui du volume. */
    bool isAutomationOpen (te::AudioTrack& t) const    { return getNumAutoLanesShown (t) > 0; }

    void setAutomationOpen (te::AudioTrack& t, bool shouldBeOpen)
    {
        if (shouldBeOpen && Automation::getLanes (t).isEmpty())
            if (auto* v = Automation::getVolume (t))
                Automation::addLane (t, *v);

        Automation::setShown (t, shouldBeOpen);
        notify();
    }

    void setLanesOpen (te::AudioTrack& t, bool shouldBeOpen)
    {
        if (shouldBeOpen)
            openLanes.insert (t.itemID);
        else
            openLanes.erase (t.itemID);

        notify();
    }

    int getContentHeight() const
    {
        int h = 0;

        for (auto& r : getRows())
            h += r.height;

        return h;
    }

    //==============================================================================
    double getSecondsPerBeat() const
    {
        return 60.0 / juce::jmax (1.0, EditHelpers::getBpm (edit));
    }

    /** Pas de la grille (en temps) selon le zoom : double-croche, croche, temps, mesure... */
    double getGridBeats() const
    {
        const double pxPerBeat = pixelsPerSecond * getSecondsPerBeat();
        const double numerator = (double) EditHelpers::getTimeSigNumerator (edit);
        const double candidates[] = { 0.25, 0.5, 1.0, numerator, numerator * 2.0, numerator * 4.0,
                                      numerator * 8.0, numerator * 16.0, numerator * 32.0 };

        for (auto c : candidates)
            if (pxPerBeat * c >= 16.0)
                return c;

        return numerator * 64.0;
    }

    /** Arrondit au début de mesure le plus proche (pour poser un beat bien calé). */
    te::TimePosition snapToBar (te::TimePosition t) const
    {
        auto& ts = edit.tempoSequence;
        const double barBeats = (double) EditHelpers::getTimeSigNumerator (edit);
        const double beats = ts.toBeats (t).inBeats();
        const double snapped = std::round (beats / barBeats) * barBeats;
        return juce::jmax (0_tp, ts.toTime (te::BeatPosition::fromBeats (snapped)));
    }

    /** Calage sur la grille (touche J, bouton aimant) : quand il est éteint, on place les clips au millimètre. */
    bool snapEnabled = true;

    /** Cale un instant sur la grille si le calage est allumé. */
    te::TimePosition snap (te::TimePosition t) const     { return snapEnabled ? snapToGrid (t) : juce::jmax (0_tp, t); }

    /** Arrondit à la ligne de grille la plus proche (temps, croche... selon le zoom). */
    te::TimePosition snapToGrid (te::TimePosition t) const
    {
        auto& ts = edit.tempoSequence;
        const double grid = getGridBeats();
        const double beats = ts.toBeats (t).inBeats();
        return juce::jmax (0_tp, ts.toTime (te::BeatPosition::fromBeats (std::round (beats / grid) * grid)));
    }

    void notify()
    {
        listeners.call ([] (Listener& l) { l.viewStateChanged(); });
    }

    //==============================================================================
    /** La piste audio sélectionnée (nullptr si c'est un dossier ou rien). */
    te::AudioTrack* getSelectedTrack() const
    {
        return te::findAudioTrackForID (edit, selectedTrackID);
    }

    /** La piste ou le dossier sélectionné. */
    te::Track* getSelectedItem() const
    {
        return te::findTrackForID (edit, selectedTrackID);
    }

    void setSelectedTrack (te::Track* t)
    {
        selectedTrackID = t != nullptr ? t->itemID : te::EditItemID();
        notify();
    }

    /** Fait défiler pour que la ligne de cette piste se voie. */
    void scrollToShow (te::Track& t, int visibleHeight)
    {
        for (auto& r : getRows())
        {
            if (r.item == &t)
            {
                if (r.y < scrollY)
                    setScrollY (r.y);
                else if (r.y + r.mainHeight > scrollY + visibleHeight)
                    setScrollY (r.y + r.mainHeight - visibleHeight + 10);

                return;
            }
        }
    }

    //==============================================================================
    te::Edit& edit;
    te::SelectionManager& selectionManager;

    double viewStart = 0.0;          // secondes au bord gauche
    double pixelsPerSecond = 24.0;   // zoom horizontal
    int trackHeight = 76;            // hauteur des pistes avec clips
    int compactHeight = 34;          // hauteur des retours d'effets, du bus et des groupes
    int folderHeight = 36;           // hauteur d'un dossier
    static constexpr int indentWidth = 14;   // décalage des pistes rangées dans un dossier
    int laneHeight = 42;             // hauteur d'un couloir de prise
    int autoLaneHeight = 58;         // hauteur d'un couloir d'automation
    int scrollY = 0;                 // défilement vertical en pixels

    te::EditItemID selectedTrackID;
    std::set<te::EditItemID> openLanes;
    std::function<void (const juce::String&)> showMessage;

    /** Les niveaux des entrées de la carte son (vumètres des pistes armées). */
    InputLevelMonitor* inputMonitor = nullptr;

    /** Largeur de la colonne des en-têtes de pistes. */
    static constexpr int headerWidth = 276;

private:
    juce::ListenerList<Listener> listeners;
};
