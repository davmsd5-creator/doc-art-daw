#pragma once

#include "EditHelpers.h"

//==============================================================================
/** L'état de l'affichage de la fenêtre projet : zoom, défilement, grille magnétique. */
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
        pps = juce::jlimit (0.5, 3000.0, pps);
        const double anchorTime = xToTime (anchorX);
        pixelsPerSecond = pps;
        viewStart = juce::jmax (0.0, anchorTime - anchorX / pixelsPerSecond);
        notify();
    }

    void zoom (double factor, float anchorX)    { setPixelsPerSecond (pixelsPerSecond * factor, anchorX); }

    void setScrollY (int newY)
    {
        newY = juce::jmax (0, newY);

        if (newY != scrollY)
        {
            scrollY = newY;
            notify();
        }
    }

    void setTrackHeight (int h)
    {
        h = juce::jlimit (44, 260, h);

        if (h != trackHeight)
        {
            trackHeight = h;
            notify();
        }
    }

    void setSnapEnabled (bool shouldSnap)
    {
        snapEnabled = shouldSnap;
        notify();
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

    te::TimePosition snapTime (te::TimePosition t, bool force = false) const
    {
        if (! (snapEnabled || force))
            return t;

        auto& ts = edit.tempoSequence;
        const double grid = getGridBeats();
        const double beats = ts.toBeats (t).inBeats();
        const double snapped = std::round (beats / grid) * grid;
        return juce::jmax (0_tp, ts.toTime (te::BeatPosition::fromBeats (snapped)));
    }

    /** Aimante un déplacement : la position de départ du clip se cale sur la grille. */
    te::TimeDuration snapDelta (te::TimePosition originalStart, te::TimeDuration delta) const
    {
        if (! snapEnabled)
            return delta;

        auto target = snapTime (originalStart + delta);
        return target - originalStart;
    }

    void notify()
    {
        listeners.call ([] (Listener& l) { l.viewStateChanged(); });
    }

    //==============================================================================
    te::Edit& edit;
    te::SelectionManager& selectionManager;

    double viewStart = 0.0;          // secondes au bord gauche
    double pixelsPerSecond = 32.0;   // zoom horizontal
    int trackHeight = 78;            // hauteur des pistes (zoom vertical)
    int scrollY = 0;                 // défilement vertical en pixels
    bool snapEnabled = true;         // grille magnétique

    /** La piste sélectionnée (celle qui reçoit les imports, les coupes...). */
    te::AudioTrack* getSelectedTrack() const
    {
        if (auto t = te::findAudioTrackForID (edit, selectedTrackID))
            return t;

        return nullptr;
    }

    void setSelectedTrack (te::AudioTrack* t)
    {
        selectedTrackID = t != nullptr ? t->itemID : te::EditItemID();
        notify();
    }

    te::EditItemID selectedTrackID;
    std::function<void (const juce::String&)> showMessage;

private:
    juce::ListenerList<Listener> listeners;
};
