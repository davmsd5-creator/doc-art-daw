#pragma once

#include "DocArtCommon.h"

/** Toutes les commandes du studio (menus, raccourcis clavier, boutons). */
namespace CommandIDs
{
    enum
    {
        newSession = 0x3001,
        openSession,
        saveSession,
        saveSessionAs,
        showSessionFolder,
        goHome,
        importBeat,

        undo,
        redo,
        deleteSelection,

        playStop,
        stop,
        goToStart,
        record,
        toggleMetronome,
        countInMenu,
        toggleLoop,
        loopSelection,

        setTempo,
        setKey,

        zoomIn,
        zoomOut,
        zoomToFit,

        studioSetup,
        restartAudio,
        about,
        deviceTest,

        addTrack,
        duplicateTrack,
        deleteTrack,
        renameTrack,
        moveTrackUp,
        moveTrackDown,

        splitAtPlayhead,
        duplicateSelected,
        nudgeSelectedLeft,
        nudgeSelectedRight,
        fadeInSelected,
        fadeOutSelected,
        clipGainSelected,
        sectionMarker
    };
}
