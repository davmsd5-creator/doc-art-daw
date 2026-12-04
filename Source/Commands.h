#pragma once

#include "DocArtCommon.h"

/** Toutes les commandes du DAW (menus, raccourcis clavier, boutons). */
namespace CommandIDs
{
    enum
    {
        newProject = 0x2001,
        openProject,
        saveProject,
        saveProjectAs,
        showProjectFolder,
        importAudio,
        exportMix,

        undo,
        redo,
        deleteSelection,
        splitAtPlayhead,
        duplicate,
        selectAllClips,

        addAudioTrack,
        deleteSelectedTrack,

        playStop,
        stop,
        record,
        goToStart,
        toggleLoop,
        toggleMetronome,
        toggleSnap,
        loopSelection,

        toggleMixer,
        zoomIn,
        zoomOut,
        zoomToFit,

        studioSetup,
        pluginManager,
        about
    };
}
