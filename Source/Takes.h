#pragma once

#include "EditHelpers.h"

//==============================================================================
/** Les prises d'un clip voix, comme les couloirs (lanes) de Cubase.

    Chaque clip garde la liste de ses prises (des fichiers WAV de la session) dans "DOCART_TAKES".
    Le son joué est celui de la prise active. Pour garder les meilleurs morceaux, on coupe le clip :
    chaque morceau garde la liste complète et choisit sa propre prise. */
namespace Takes
{
    /** Nombre de prises du clip (0 si le clip n'a qu'un seul son). */
    int getNumTakes (const te::Clip&);

    /** Le fichier de la prise numéro `index` (0 = la première). */
    juce::File getTakeFile (te::Clip&, int index);

    /** La prise jouée en ce moment (-1 si inconnue). */
    int getActiveTake (te::Clip&);

    /** Joue la prise `index` sur tout le clip. */
    bool setActiveTake (te::Clip&, int index);

    /** Le plus grand nombre de prises parmi les clips de la piste (pour le nombre de couloirs). */
    int getMaxTakesOnTrack (te::AudioTrack&);

    /** Garde seulement la prise active (oublie la liste ; les fichiers restent dans le dossier Audio). */
    void forgetOtherTakes (te::Clip&);

    //==============================================================================
    /** Ce qu'il y avait sur les pistes armées juste avant d'enregistrer. */
    struct Snapshot
    {
        struct ClipInfo
        {
            te::EditItemID trackID, clipID;
            double start = 0.0;
            juce::Array<juce::File> takeFiles;
            juce::Array<double> takeAnchors;   // où commence chaque fichier dans le morceau (secondes)
        };

        std::vector<ClipInfo> clips;
        juce::Array<te::EditItemID> clipIDsBefore;
    };

    Snapshot takeSnapshot (te::Edit&);

    /** Après un enregistrement :
        - les passages d'une boucle deviennent des prises ;
        - si on a rechanté au même endroit, les anciennes prises restent dans la liste (pas effacées).
        Renvoie le nombre de clips qui ont maintenant plusieurs prises. */
    int adoptRecordedTakes (te::Edit&, const Snapshot&);

    /** Transforme les prises au format du moteur audio (anciennes sessions) en nos prises. */
    void adoptEngineTakes (te::Edit&);

    //==============================================================================
    /** Prendre la prise `take` entre deux instants (coupe le clip en morceaux si besoin). */
    void useTakeForRange (te::AudioTrack&, int take, te::TimeRange);

    /** Prendre la prise `take` pour le morceau de clip qui passe à cet instant. */
    void useTakeAt (te::AudioTrack&, int take, te::TimePosition);

    /** Prendre la prise `take` partout sur la piste. */
    void useTakeEverywhere (te::AudioTrack&, int take);
}
