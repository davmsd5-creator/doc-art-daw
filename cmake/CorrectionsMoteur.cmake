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
#
#  4) Les sorties des pistes (envoyer une piste vers un groupe) suivent la bonne
#     piste même quand on ajoute, déplace, range dans un dossier ou supprime des
#     pistes : le moteur retrouvait la piste de destination par son NUMÉRO, qui
#     change à chaque fois. On garde aussi son identifiant, et c'est lui qui compte.
#     Sauvegarder ne crée plus d'étapes dans « Annuler ».
#
#  5) Couper un groupe (M) marche comme dans Cubase :
#     - seul le groupe se tait : les pistes qui vont dedans continuent de jouer,
#       donc leurs envois vers les pistes d'effet (réverbe, écho...) s'entendent
#       toujours (le moteur coupait aussi ces pistes et leurs envois) ;
#     - un groupe coupé reste coupé même si on met en solo (S) une piste qui va
#       dedans (le moteur le rallumait).
#
#  6) Annuler / Rétablir un réglage (volume, panoramique, envoi, réglage d'un
#     effet) change vraiment le son : le moteur remettait bien l'ancienne valeur
#     dans la session, mais l'effet gardait la nouvelle (on voyait le fader
#     revenir sans rien entendre de différent).
#
#  7) Enregistrer en boucle en partant avant la boucle (élan) :
#     - boucle allumée et curseur placé avant elle : la tête part du curseur,
#       on entend l'avance, puis elle entre dans la boucle et l'enregistrement
#       commence au début de la boucle (le moteur sautait directement dedans).
#     - la prise commence bien au début de la boucle (pas au curseur), pour que
#       chaque passage soit découpé au bon endroit.
#
#  8) Une entrée audio qui change pendant la lecture ne fait plus planter :
#     - sur une machine sans entrée (ou quand la carte son change d'entrées), le
#       moteur pouvait copier le son vers une voie qui n'existait plus
#       (Windows : arrêt brutal, code -1073741819). Une voie absente est
#       maintenant laissée muette.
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

# -----------------------------------------------------------------------------
#  4) Les sorties des pistes suivent la bonne piste (TrackOutput)
# -----------------------------------------------------------------------------
set(TO_CHERCHER_AVANT [==[
    if (outputDevice.get().startsWith ("track "))
    {
        auto trackNum = outputDevice.get().upToFirstOccurrenceOf ("(", false, false).trim().getTrailingIntValue();

        for (auto at : getAudioTracks (owner.edit))
        {
            if (at->getAudioTrackNumber() == trackNum)
            {
                if (! at->getOutput().feedsInto (&owner))  // check for recursion
                    destTrackID = at->itemID;

                break;
            }
        }

        if (oldTrackID == destTrackID)
            return;
    }
]==])

set(TO_CHERCHER_APRES [==[
    if (outputDevice.get().startsWith ("track "))
    {
        // DOCART-SORTIES: the destination is found by its ID first (track numbers change when tracks are added,
        // moved, put in folders or deleted), then by its number (files saved without the ID)
        const auto savedID = EditItemID::fromVar (state.getChildWithName (IDs::DEVICE).getProperty ("docartDestID"));
        AudioTrack* found = savedID.isValid() ? findAudioTrackForID (owner.edit, savedID) : nullptr;

        if (found == nullptr)
        {
            auto trackNum = outputDevice.get().upToFirstOccurrenceOf ("(", false, false).trim().getTrailingIntValue();

            for (auto at : getAudioTracks (owner.edit))
            {
                if (at->getAudioTrackNumber() == trackNum)
                {
                    found = at;
                    break;
                }
            }
        }

        if (found != nullptr && found != &owner && ! found->getOutput().feedsInto (&owner))  // check for recursion
            destTrackID = found->itemID;

        if (oldTrackID == destTrackID)
            return;
    }
]==])

set(TO_ENREGISTRER_AVANT [==[
    if (auto at = findAudioTrackForID (owner.edit, destTrackID))
        setOutputToTrack (at);
}
]==])

set(TO_ENREGISTRER_APRES [==[
    // DOCART-SORTIES: written without the undo manager (saving must never add steps to Undo)
    if (auto at = findAudioTrackForID (owner.edit, destTrackID))
    {
        state.getChildWithName (IDs::DEVICE).setProperty ("docartDestID", at->itemID.toString(), nullptr);
        outputDevice.setValue (juce::String ("track") + " " + juce::String (at->getAudioTrackNumber()), nullptr);
    }
}
]==])

set(TO_PISTE_AVANT [==[
void TrackOutput::setOutputToTrack (AudioTrack* track)
{
    outputDevice = track != nullptr ? juce::String ("track") + " " + juce::String (track->getAudioTrackNumber())
                                    : juce::String();
}

void TrackOutput::setOutputToDefaultDevice (bool isMidi)
{
    outputDevice = isMidi ? DeviceManager::getDefaultMidiOutDeviceName (false)
                          : DeviceManager::getDefaultAudioOutDeviceName (false);
}

void TrackOutput::setOutputToNone()
{
    outputDevice = "(none)";
}
]==])

set(TO_PISTE_APRES [==[
void TrackOutput::setOutputToTrack (AudioTrack* track)
{
    // DOCART-SORTIES: the destination's ID is kept beside its number
    state.getChildWithName (IDs::DEVICE).setProperty ("docartDestID", track != nullptr ? track->itemID.toString() : juce::String(),
                                                      &owner.edit.getUndoManager());
    outputDevice = track != nullptr ? juce::String ("track") + " " + juce::String (track->getAudioTrackNumber())
                                    : juce::String();
}

void TrackOutput::setOutputToDefaultDevice (bool isMidi)
{
    state.getChildWithName (IDs::DEVICE).removeProperty ("docartDestID", &owner.edit.getUndoManager());
    outputDevice = isMidi ? DeviceManager::getDefaultMidiOutDeviceName (false)
                          : DeviceManager::getDefaultAudioOutDeviceName (false);
}

void TrackOutput::setOutputToNone()
{
    state.getChildWithName (IDs::DEVICE).removeProperty ("docartDestID", &owner.edit.getUndoManager());
    outputDevice = "(none)";
}
]==])

set(TO_APPAREIL_AVANT [==[
void TrackOutput::setOutputToDeviceID (const juce::String& deviceID)
{
    outputDevice = deviceID;
}
]==])

set(TO_APPAREIL_APRES [==[
void TrackOutput::setOutputToDeviceID (const juce::String& deviceID)
{
    if (! deviceID.startsWith ("track "))
        state.getChildWithName (IDs::DEVICE).removeProperty ("docartDestID", &owner.edit.getUndoManager());

    outputDevice = deviceID;
}
]==])

set(TO_ECOUTE_AVANT [==[
    if (v.hasType (IDs::DEVICE) && ident == IDs::name)
]==])

set(TO_ECOUTE_APRES [==[
    if (v.hasType (IDs::DEVICE) && (ident == IDs::name || ident == juce::Identifier ("docartDestID")))
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/model/tracks/tracktion_TrackOutput.cpp"
                "DOCART-SORTIES"
                TO_CHERCHER TO_ENREGISTRER TO_PISTE TO_APPAREIL TO_ECOUTE)

# -----------------------------------------------------------------------------
#  5) Couper un groupe comme dans Cubase (tracktion_AudioTrack.cpp)
# -----------------------------------------------------------------------------
set(MG_MUET_AVANT [==[
    if (includeMutingByDestination)
    {
        if (auto p = getParentFolderTrack())
            return p->isMuted (true);

        if (auto dest = output->getDestinationTrack())
            return dest->isMuted (true);
    }

    return false;
}
]==])

set(MG_MUET_APRES [==[
    if (includeMutingByDestination)
    {
        // DOCART-MUET-GROUPE: like Cubase, muting a group (the track this one outputs to) only
        // silences the group itself. This track keeps playing into it, so its sends to effect
        // tracks are still heard. Muting a folder still mutes every track inside it.
        if (auto p = getParentFolderTrack())
            return p->isMuted (true);
    }

    return false;
}
]==])

set(MG_SOLO_AVANT [==[
bool AudioTrack::isTrackAudible (bool areAnyTracksSolo) const
{
    if (areAnyTracksSolo && isInputTrackSolo (*this))
        return true;
]==])

set(MG_SOLO_APRES [==[
bool AudioTrack::isTrackAudible (bool areAnyTracksSolo) const
{
    // DOCART-MUET-GROUPE: a muted group stays muted when a track going into it is soloed
    if (areAnyTracksSolo && isInputTrackSolo (*this))
        return ! isMuted (true);
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/model/tracks/tracktion_AudioTrack.cpp"
                "DOCART-MUET-GROUPE"
                MG_MUET MG_SOLO)

# -----------------------------------------------------------------------------
#  6) Annuler / Rétablir un réglage (tracktion_engine)
# -----------------------------------------------------------------------------
set(AP_ANNULER_AVANT [==[
    else if (attachedValue != nullptr && attachedValue->updateIfMatches (v, i))
    {
]==])

set(AP_ANNULER_APRES [==[
    else if (attachedValue != nullptr && attachedValue->updateIfMatches (v, i))
    {
        // DOCART-ANNULER-REGLAGE: undo / redo of a setting (volume, pan, send, effect parameter):
        // the parameter takes the restored value, otherwise the sound keeps the undone value.
        if (getEdit().getUndoManager().isPerformingUndoRedo())
            attachedValue->updateParameterFromValue();

]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/model/automation/tracktion_AutomatableParameter.cpp"
                "DOCART-ANNULER-REGLAGE"
                AP_ANNULER)

# -----------------------------------------------------------------------------
#  7) Enregistrer en boucle en partant avant la boucle (TransportControl)
# -----------------------------------------------------------------------------
set(TC_ELAN_AVANT [==[
                    // If this changes, that will also need to change.
                }
]==])

set(TC_ELAN_APRES [==[
                    // If this changes, that will also need to change.
                }

                // DOCART-ENREG-AVANCE: in loop mode, a cursor placed before the loop gives a run-up:
                // the play head starts at the cursor and rolls into the loop, where recording starts
                if (looping && position.get() < prerollStart)
                    prerollStart = position.get();
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/playback/tracktion_TransportControl.cpp"
                "DOCART-ENREG-AVANCE"
                TC_ELAN)

# La prise commence toujours au début de la boucle, même quand la tête part avant (élan) :
# sinon le moteur faisait commencer le fichier au curseur, et les passages étaient découpés au mauvais endroit
set(EU_ELAN_AVANT [==[
    else if (context.isLooping())
    {
        params.punchRange = params.punchRange.withStart (context.getLoopTimes().getStart());
    }
]==])

set(EU_ELAN_APRES [==[
    else if (context.isLooping())
    {
        // DOCART-ENREG-AVANCE-BOUCLE: with a run-up before the loop, recording still starts at the loop start
        params.punchRange = params.punchRange.withStart (std::max (context.getLoopTimes().getStart(), punchIn));
    }
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/model/edit/tracktion_EditUtilities.cpp"
                "DOCART-ENREG-AVANCE-BOUCLE"
                EU_ELAN)

# -----------------------------------------------------------------------------
#  8) Entrée audio absente ou changée pendant la lecture (WaveInputDevice)
# -----------------------------------------------------------------------------
set(WI_ENTREE_AVANT [==[
        for (const auto& ci : wi.getChannels())
        {
            if (juce::isPositiveAndBelow (ci.indexInDevice, numChannels))
            {
                auto inputIndex = channelSet.getChannelIndexForType (ci.channel);
                juce::FloatVectorOperations::copy (inputBuffer.getWritePointer (inputIndex),
                                                   allChannels[ci.indexInDevice], numSamples);
            }
]==])

set(WI_ENTREE_APRES [==[
        // DOCART-ENTREE-ABSENTE: a channel that is not (or no longer) in the buffer, or a missing
        // device channel, is left silent instead of being written out of bounds
        inputBuffer.clear();

        for (const auto& ci : wi.getChannels())
        {
            if (juce::isPositiveAndBelow (ci.indexInDevice, numChannels))
            {
                auto inputIndex = channelSet.getChannelIndexForType (ci.channel);

                if (juce::isPositiveAndBelow (inputIndex, inputBuffer.getNumChannels())
                     && allChannels != nullptr && allChannels[ci.indexInDevice] != nullptr)
                    juce::FloatVectorOperations::copy (inputBuffer.getWritePointer (inputIndex),
                                                       allChannels[ci.indexInDevice], numSamples);
            }
]==])

docart_corriger("${TRACKTION_DIR}/modules/tracktion_engine/playback/devices/tracktion_WaveInputDevice.cpp"
                "DOCART-ENTREE-ABSENTE"
                WI_ENTREE)
