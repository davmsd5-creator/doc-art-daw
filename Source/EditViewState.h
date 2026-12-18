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

    /** Zoom vertical des formes d'onde (correction B) : indépendant du zoom horizontal, 1 = amplitude réelle. */
    void setWaveZoom (float z)
    {
        z = juce::jlimit (1.0f, maxWaveZoom, z);

        if (std::abs (z - waveZoom) > 1.0e-4f)
        {
            waveZoom = z;
            notify();
        }
    }

    void waveZoomStep (int steps)               { setWaveZoom (waveZoom * std::pow (std::sqrt (2.0f), (float) steps)); }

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

    //==============================================================================
    // Hauteur de chaque piste (cahier des charges §7.6)
    /** Les tailles toutes prêtes du menu « Hauteur de la piste ». */
    enum class HeightPreset { small, medium, large };

    static constexpr int minTrackHeight = 28, maxTrackHeight = 320;

    /** La hauteur choisie pour la piste, gardée dans la session (propriété `docartHeight` de la piste) ; 0 = taille par défaut. */
    static int getStoredHeight (const te::Track& t)
    {
        return (int) t.state.getProperty (heightID, 0);
    }

    /** Les retours d'effets et le Bus Voix n'ont pas de clips : par défaut, ils prennent moins de place. */
    int getDefaultHeightFor (te::AudioTrack& t) const
    {
        return VocalSession::isReturnOrBus (VocalSession::getRole (t)) ? compactHeight : trackHeight;
    }

    int getMainHeightFor (te::AudioTrack& t) const
    {
        const int stored = getStoredHeight (t);
        return stored > 0 ? juce::jlimit (minTrackHeight, maxTrackHeight, stored) : getDefaultHeightFor (t);
    }

    /** La hauteur d'une taille toute prête : petite, moyenne (la taille par défaut), grande. */
    int getPresetHeight (te::AudioTrack& t, HeightPreset preset) const
    {
        const bool compactTrack = VocalSession::isReturnOrBus (VocalSession::getRole (t));

        switch (preset)
        {
            case HeightPreset::small:   return compactTrack ? 28 : 44;
            case HeightPreset::large:   return compactTrack ? 64 : 140;
            case HeightPreset::medium:
            default:                    return getDefaultHeightFor (t);
        }
    }

    /** Change la hauteur de la piste (glisser le bord bas de l'en-tête, ou menu). Gardée dans la session,
        sans passer par l'historique d'annulation (comme dans Cubase, la hauteur n'est pas une modification du morceau). */
    void setTrackHeight (te::AudioTrack& t, int height)
    {
        height = juce::jlimit (minTrackHeight, maxTrackHeight, height);

        if (getStoredHeight (t) == height)
            return;

        t.state.setProperty (heightID, height, nullptr);
        t.edit.markAsChanged();     // la session est à enregistrer (sauvegarde automatique comprise)
        notify();
    }

    void setTrackHeight (te::AudioTrack& t, HeightPreset preset)     { setTrackHeight (t, getPresetHeight (t, preset)); }

    /** Les crans du clavier (Alt + flèche haut / bas) : ils passent par les tailles toutes prêtes. */
    static int nextHeightStep (int current, int direction)
    {
        static constexpr int steps[] = { 28, 34, 44, 64, 76, 110, 140, 200, 260, 320 };

        if (direction > 0)
        {
            for (int h : steps)
                if (h > current)
                    return h;

            return maxTrackHeight;
        }

        for (int i = (int) std::size (steps); --i >= 0;)
            if (steps[i] < current)
                return steps[i];

        return minTrackHeight;
    }

    /** L'aperçu de la coupe des silences (phase 2B) : les zones qui seraient enlevées, dessinées sur les clips.
        Rien n'est coupé tant qu'on n'a pas validé. */
    struct SilencePreviewZone
    {
        te::EditItemID clip;
        te::TimeRange range;
    };

    std::vector<SilencePreviewZone> silencePreview;

    void setSilencePreview (std::vector<SilencePreviewZone> zones)
    {
        silencePreview = std::move (zones);
        notify();
    }

    /** Agrandir (+1) ou réduire (-1) la piste d'un cran. */
    void stepTrackHeight (te::AudioTrack& t, int direction)     { setTrackHeight (t, nextHeightStep (getMainHeightFor (t), direction)); }

    /** La taille toute prête qui correspond à la hauteur actuelle de la piste (pour cocher le menu), s'il y en a une. */
    std::optional<HeightPreset> getCurrentPreset (te::AudioTrack& t) const
    {
        const int h = getMainHeightFor (t);

        for (auto p : { HeightPreset::small, HeightPreset::medium, HeightPreset::large })
            if (getPresetHeight (t, p) == h)
                return p;

        return {};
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
                r.compact = VocalSession::isReturnOrBus (VocalSession::getRole (*t));   // pas de clips (quelle que soit sa hauteur)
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
        otherSelectedTracks.clear();
        notify();
    }

    //==============================================================================
    // Plusieurs pistes sélectionnées (Cmd+clic : ajouter ou retirer ; Maj+clic : de la piste choisie jusqu'à celle-ci)
    bool isTrackSelected (const te::Track& t) const
    {
        return t.itemID == selectedTrackID || otherSelectedTracks.count (t.itemID) > 0;
    }

    /** Les pistes et dossiers sélectionnés, dans l'ordre d'affichage (la piste choisie en dernier comprise). */
    juce::Array<te::Track*> getSelectedTracks() const
    {
        juce::Array<te::Track*> list;

        for (auto& item : Tracks::getTracksInOrder (edit, false))
            if (isTrackSelected (*item.track))
                list.add (item.track);

        return list;
    }

    /** Les pistes audio sélectionnées (pistes, groupes, effets), sans les dossiers. */
    juce::Array<te::AudioTrack*> getSelectedAudioTracks() const
    {
        juce::Array<te::AudioTrack*> list;

        for (auto t : getSelectedTracks())
            if (auto at = dynamic_cast<te::AudioTrack*> (t))
                list.add (at);

        return list;
    }

    void toggleTrackSelection (te::Track& t)
    {
        if (isTrackSelected (t))
        {
            if (t.itemID == selectedTrackID)
            {
                // La piste choisie quitte la sélection : une autre sélectionnée devient la piste choisie
                selectedTrackID = otherSelectedTracks.empty() ? te::EditItemID() : *otherSelectedTracks.begin();
                otherSelectedTracks.erase (selectedTrackID);
            }
            else
            {
                otherSelectedTracks.erase (t.itemID);
            }
        }
        else
        {
            if (selectedTrackID.isValid())
                otherSelectedTracks.insert (selectedTrackID);

            selectedTrackID = t.itemID;     // l'inspecteur suit la dernière piste cliquée
        }

        notify();
    }

    /** La piste devient la piste choisie, sans rien retirer de la sélection (clic droit sur une piste sélectionnée). */
    void makePrimaryInSelection (te::Track& t)
    {
        if (t.itemID == selectedTrackID)
            return;

        if (selectedTrackID.isValid())
            otherSelectedTracks.insert (selectedTrackID);

        otherSelectedTracks.erase (t.itemID);
        selectedTrackID = t.itemID;
        notify();
    }

    void selectTrackRange (te::Track& t)
    {
        auto* anchor = getSelectedItem();

        if (anchor == nullptr)
        {
            setSelectedTrack (&t);
            return;
        }

        const auto order = Tracks::getTracksInOrder (edit, false);
        int a = -1, b = -1;

        for (int i = 0; i < (int) order.size(); ++i)
        {
            if (order[(size_t) i].track == anchor)  a = i;
            if (order[(size_t) i].track == &t)      b = i;
        }

        if (a < 0 || b < 0)
            return;

        otherSelectedTracks.clear();

        for (int i = juce::jmin (a, b); i <= juce::jmax (a, b); ++i)
            otherSelectedTracks.insert (order[(size_t) i].track->itemID);

        otherSelectedTracks.erase (t.itemID);
        selectedTrackID = t.itemID;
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
    float waveZoom = 1.0f;           // zoom vertical des formes d'onde (1 à 32)
    static constexpr float maxWaveZoom = 32.0f;
    int trackHeight = 76;            // hauteur des pistes avec clips
    int compactHeight = 34;          // hauteur des retours d'effets, du bus et des groupes
    int folderHeight = 36;           // hauteur d'un dossier
    static constexpr int indentWidth = 14;   // décalage des pistes rangées dans un dossier
    int laneHeight = 42;             // hauteur d'un couloir de prise
    int autoLaneHeight = 58;         // hauteur d'un couloir d'automation
    int scrollY = 0;                 // défilement vertical en pixels

    te::EditItemID selectedTrackID;
    std::set<te::EditItemID> otherSelectedTracks;     // les autres pistes sélectionnées (Cmd+clic, Maj+clic)
    std::set<te::EditItemID> openLanes;
    std::function<void (const juce::String&)> showMessage;

    /** Les niveaux des entrées de la carte son (vumètres des pistes armées). */
    InputLevelMonitor* inputMonitor = nullptr;

    /** Largeur de la colonne des en-têtes de pistes. */
    static constexpr int headerWidth = 276;

private:
    static inline const juce::Identifier heightID { "docartHeight" };
    juce::ListenerList<Listener> listeners;
};
