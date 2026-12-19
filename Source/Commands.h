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

        // Éditer (étape 5)
        splitAtPlayhead,
        duplicateClips,
        copyClips,
        cutClips,
        pasteClips,
        selectAllClips,
        toggleSnap,
        normaliseClips,
        addSection,

        // La console (étape 6)
        toggleMixer,
        showPluginScanner,

        // Exporter (étape 7)
        exportAudio,

        // Accorder (V3)
        tuneClip,

        // Aligner et nettoyer (V4)
        alignClips,
        reduceBreaths,

        // Outils intelligents (V5)
        analyseBeat,
        proposeMix,
        prepareMaster,

        // Automation (V6)
        showAutomation,
        toggleAutomationRead,

        // Prises et édition (V6, étape 5)
        addMarker,
        nextMarker,
        previousMarker,
        nudgeLeft,
        nudgeRight,
        nudgeLeftGrid,
        nudgeRightGrid,
        editShortcuts,

        // Bibliothèque : presets, collections, chaînes vocales (cahier des charges V6)
        showPresetLibrary,

        // Projet (V6, étape 7)
        saveNewVersion,
        showHistory,
        findMissingFiles,
        gatherAudioFiles,

        // Hauteur des pistes au clavier (correction après le test Mac de la phase 2A) : toujours à la fin, les numéros des autres ne bougent pas
        trackHeightUp,
        trackHeightDown,
        allTracksHeightUp,
        allTracksHeightDown,

        // Phase 2B : la coupe automatique des silences
        cutSilences,

        // Correction B : le zoom vertical des formes d'onde
        waveZoomIn,
        waveZoomOut,
        waveZoomReset,

        // L'inspecteur de piste (Alt+I)
        toggleInspector,

        // Les réglages de la voie dans la console (E)
        toggleChannelRack,

        // Routage et groupes
        groupSelectedTracks,
        deleteUnusedTracks,
        toggleTrackAutomation,

        // Phase 5 : Browser et Média (touche F)
        showMediaBrowser
    };
}
