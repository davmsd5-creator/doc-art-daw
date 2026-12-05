# =============================================================================
#  Corrections du moteur audio (Tracktion Engine), appliquées à la source.
#
#  Ces corrections modifient le code du moteur lui-même au moment de la
#  configuration (pas l'affichage). Elles sont marquées « DOCART » dans le code
#  du moteur. Si le moteur change un jour et qu'une correction ne s'applique
#  plus, la fabrication s'arrête avec un message clair au lieu de produire
#  un programme qui se comporterait mal.
#
#  1) Boucle façon Cubase :
#     - allumer, éteindre ou déplacer la boucle ne déplace jamais la tête de
#       lecture ;
#     - avant la zone, la lecture avance normalement puis entre dans la boucle ;
#     - après la zone, la lecture continue sans boucler ;
#     - lancer la lecture ou cliquer dans la règle pendant la lecture garde la
#       position choisie, même hors de la boucle.
#
#  2) La lecture ne s'arrête jamais toute seule :
#     - quand le moteur reconstruit ses appareils pendant la lecture (une carte
#       son, un appareil MIDI ou un casque apparaît, la carte son redémarre...),
#       la lecture continue au même endroit au lieu de s'arrêter en silence.
#
#  3) Un clic dans la règle n'est jamais perdu :
#     - tant que le moteur n'a pas encore pris la nouvelle position, l'affichage
#       ne la remplace plus par l'ancienne (sinon Lecture repartait de l'ancienne).
# =============================================================================

# docart_corriger(<fichier> <marqueur> <correction> [<correction> ...])
# Chaque <correction> est un nom N pour lequel N_AVANT et N_APRES contiennent
# le texte exact à remplacer et le nouveau texte.
function(docart_corriger fichier marqueur)
    if (NOT EXISTS "${fichier}")
        message(FATAL_ERROR "Correction du moteur impossible : fichier introuvable ${fichier}")
    endif()

    file(READ "${fichier}" contenu)
    # Windows peut extraire le moteur avec des fins de ligne CRLF
    string(REPLACE "\r\n" "\n" contenu "${contenu}")

    string(FIND "${contenu}" "${marqueur}" dejaFait)
    if (NOT dejaFait EQUAL -1)
        return()
    endif()

    foreach(nom IN LISTS ARGN)
        set(avant "${${nom}_AVANT}")
        set(apres "${${nom}_APRES}")
        string(FIND "${contenu}" "${avant}" trouve)
        if (trouve EQUAL -1)
            message(FATAL_ERROR "Correction du moteur « ${nom} » impossible dans ${fichier} : "
                                "le code du moteur a changé. La correction doit être mise à jour.")
        endif()
        string(REPLACE "${avant}" "${apres}" contenu "${contenu}")
    endforeach()

    file(WRITE "${fichier}" "${contenu}")
    message(STATUS "Moteur audio : correction ${marqueur} appliquée à ${fichier}")
endfunction()

# -----------------------------------------------------------------------------
#  1) Boucle façon Cubase - la tête de lecture (tracktion_graph)
# -----------------------------------------------------------------------------
set(PH_POSITION_AVANT [==[
inline void PlayHead::overridePosition (int64_t newPosition)
{
    if (looping && rollInToLoop)
        newPosition = std::min (newPosition, timelinePlayRange.load().getEnd());
    else if (looping)
        newPosition = timelinePlayRange.load().clipValue (newPosition);

    SyncPositions newSyncPositions;
    newSyncPositions.referenceSyncPosition = referenceSampleRange.load().getStart();
    newSyncPositions.playoutSyncPosition = newPosition;
    setSyncPositions (newSyncPositions);
}
]==])

set(PH_POSITION_APRES [==[
inline void PlayHead::overridePosition (int64_t newPosition)
{
    // DOCART-BOUCLE-CUBASE: a position is never forced into the loop range.
    // Outside the loop the play head runs linearly ("roll in") and only starts
    // looping once it reaches the loop. After the loop end it simply plays on.
    SyncPositions newSyncPositions;
    newSyncPositions.referenceSyncPosition = referenceSampleRange.load().getStart();
    newSyncPositions.playoutSyncPosition = newPosition;

    if (looping)
    {
        const auto loopRange = timelinePlayRange.load();

        if (newPosition >= loopRange.getStart() && newPosition < loopRange.getEnd())
        {
            setSyncPositions (newSyncPositions);
            rollInToLoop = false;
        }
        else
        {
            rollInToLoop = true;
            setSyncPositions (newSyncPositions);
        }

        return;
    }

    setSyncPositions (newSyncPositions);
}
]==])

set(PH_BOUCLE_AVANT [==[
    if (looping != shouldLoop || (loop && loopRange != getLoopRange()))
    {
        auto lastPos = getPosition();

        // The flag and range are read separately on the audio thread so order the stores
        // to keep a reader from seeing looping enabled along with a range that's empty
        if (shouldLoop)
        {
            timelinePlayRange.store (loopRange);
            looping = true;
        }
        else
        {
            looping = false;
            timelinePlayRange.store (loopRange);
        }

        if (updatePosition)
            setPosition (lastPos);
    }
]==])

set(PH_BOUCLE_APRES [==[
    if (looping != shouldLoop || (loop && loopRange != getLoopRange()))
    {
        // DOCART-BOUCLE-CUBASE: switching the loop on or off, or changing its range,
        // never moves the play head. If it is currently wrapping, the timeline is
        // re-anchored at the current position first (seamless). Then it either keeps
        // playing linearly (before or after the loop) or loops if it is inside.
        (void) updatePosition;

        if (looping && ! rollInToLoop && ! userDragging)
        {
            SyncPositions anchored;
            anchored.referenceSyncPosition = referenceSampleRange.load().getStart();
            anchored.playoutSyncPosition = referenceSamplePositionToTimelinePosition (anchored.referenceSyncPosition);
            setSyncPositions (anchored);
        }

        const auto currentPos = getPosition();
        const bool inside = shouldLoop && currentPos >= loopRange.getStart() && currentPos < loopRange.getEnd();

        // The flag and range are read separately on the audio thread so order the stores
        // to keep a reader from seeing looping enabled along with a range that's empty
        if (shouldLoop)
        {
            if (! inside)
                rollInToLoop = true;

            timelinePlayRange.store (loopRange);

            if (inside)
                rollInToLoop = false;

            looping = true;
        }
        else
        {
            looping = false;
            timelinePlayRange.store (loopRange);
        }
    }
]==])

set(PH_BLOC_AVANT [==[
    referenceSampleRange.store (sampleRange);

    if (rollInToLoop && getPosition() >= timelinePlayRange.load().getStart())
        rollInToLoop = false;
]==])

set(PH_BLOC_APRES [==[
    referenceSampleRange.store (sampleRange);

    // DOCART-BOUCLE-CUBASE: the loop only takes over once the play head is inside it
    if (rollInToLoop && looping)
    {
        const auto loopRange = timelinePlayRange.load();
        const auto pos = getPosition();

        if (pos >= loopRange.getStart() && pos < loopRange.getEnd())
            rollInToLoop = false;
    }
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_graph/tracktion_graph/tracktion_PlayHead.h"
                "DOCART-BOUCLE-CUBASE"
                PH_POSITION PH_BOUCLE PH_BLOC)

# -----------------------------------------------------------------------------
#  1) Boucle façon Cubase - le transport (tracktion_engine)
# -----------------------------------------------------------------------------
set(TC_LECTURE_AVANT [==[
        if (looping)
        {
            const auto cursorPos = position.get();
            const auto loopRange = getLoopRange();

            if (cursorPos < loopRange.getStart()
                || cursorPos > loopRange.getEnd() - 0.1s)
            {
                position = loopRange.getStart();
            }

            transportState->startTime = loopRange.getStart();
]==])

set(TC_LECTURE_APRES [==[
        if (looping)
        {
            // DOCART-BOUCLE-CUBASE: playback starts where the cursor is, even outside the loop
            const auto loopRange = getLoopRange();

            transportState->startTime = loopRange.getStart();
]==])

set(TC_DEPART_AVANT [==[
        if (playbackContext)
        {
            playHeadWrapper->play ({ transportState->startTime, transportState->endTime }, looping);
]==])

set(TC_DEPART_APRES [==[
        if (playbackContext)
        {
            if (looping)
            {
                // DOCART-BOUCLE-CUBASE: start linearly from the cursor, then switch the loop on
                // without moving the play head
                playHeadWrapper->play ({ position.get(), Edit::getMaximumEditEnd() }, false);
                playHeadWrapper->setLoopTimes (true, { transportState->startTime.get(), transportState->endTime.get() });
            }
            else
            {
                playHeadWrapper->play ({ transportState->startTime, transportState->endTime }, looping);
            }
]==])

set(TC_CURSEUR_AVANT [==[
    if (isPlaying() && looping)
    {
        auto range = getLoopRange();
        newPos = juce::jlimit (range.getStart(), range.getEnd(), newPos);
    }
    else
    {
        const auto minStartTime = edit.tempoSequence.toTime (-BeatPosition::fromBeats (edit.getNumCountInBeats())) - 0.5s;
        newPos = juce::jlimit (minStartTime, Edit::getMaximumEditEnd(), newPos);
    }
]==])

set(TC_CURSEUR_APRES [==[
    // DOCART-BOUCLE-CUBASE: moving the cursor while looping never forces it into the loop
    {
        const auto minStartTime = edit.tempoSequence.toTime (-BeatPosition::fromBeats (edit.getNumCountInBeats())) - 0.5s;
        newPos = juce::jlimit (minStartTime, Edit::getMaximumEditEnd(), newPos);
    }
]==])

set(TC_RAPIDE_AVANT [==[
        loopUpdateCounter = 10;
]==])

set(TC_RAPIDE_APRES [==[
        // DOCART-BOUCLE-CUBASE: apply loop on/off and loop range changes at once (each tick)
        loopUpdateCounter = 1;
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/playback/tracktion_TransportControl.cpp"
                "DOCART-BOUCLE-CUBASE"
                TC_LECTURE TC_DEPART TC_CURSEUR TC_RAPIDE)

# -----------------------------------------------------------------------------
#  2) La lecture ne s'arrête jamais toute seule (TransportControl)
# -----------------------------------------------------------------------------
set(TC_REPRISE_AVANT [==[
        if (isPlaying())
            stop (false, false);
    }
    else if (! isPlaying())
]==])

set(TC_REPRISE_APRES [==[
        // DOCART-REPRISE: the engine stopped the play head by itself because it rebuilt its devices
        // (a MIDI or audio device appeared, the sound card restarted...). Nobody asked to stop, so
        // playback goes on from where it was instead of stopping silently.
        if (isPlaying())
            playHeadWrapper->play();
    }
    else if (! isPlaying())
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/playback/tracktion_TransportControl.cpp"
                "DOCART-REPRISE"
                TC_REPRISE)

# -----------------------------------------------------------------------------
#  3) Un clic dans la règle n'est jamais perdu (TransportControl)
# -----------------------------------------------------------------------------
set(TC_CURSEUR_SUR_AVANT [==[
    // Update the transport state from the playhead if we have one
    if (isPlayContextActive()
         && (! transportState->userDragging)
]==])

set(TC_CURSEUR_SUR_APRES [==[
    // Update the transport state from the playhead if we have one
    // DOCART-CURSEUR-SUR: not while a cursor move is still waiting for the audio thread (the play
    // head still shows the old place: copying it would lose the move and Play would start there)
    if (isPlayContextActive()
         && ! playbackContext->getPendingPositionChange().has_value()
         && (! transportState->userDragging)
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/playback/tracktion_TransportControl.cpp"
                "DOCART-CURSEUR-SUR"
                TC_CURSEUR_SUR)
