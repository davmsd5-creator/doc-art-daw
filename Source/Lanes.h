#pragma once

#include "EditHelpers.h"

//==============================================================================
/** Les prises en couloirs, comme les « Take Lanes » de Cubase.

    Chaque prise est un vrai clip posé sur la piste, dans son couloir. Les prises d'un même passage
    se superposent dans le temps, chacune dans son couloir, empilées sous la piste.
    Seuls les morceaux « gardés » sont joués : les autres sont rendus muets par le moteur audio,
    mais rien n'est jamais effacé (les fichiers originaux restent intacts).

    Choisir ses passages (le « comping ») = couper les clips aux bons endroits et garder les bons morceaux.
    C'est toujours l'utilisateur qui choisit : après un enregistrement, la nouvelle prise est jouée
    (comme dans Cubase), puis on garde ce qu'on veut, quand on veut, et on peut revenir en arrière.

    Ce qui est rangé dans le projet (.docart) :
      - sur chaque clip : docartLane (couloir), docartTake (numéro de prise), docartActive (morceau gardé),
        docartHidden (couloir masqué) ;
      - sur la piste : docartNextTake (numéro de la prochaine prise). */
namespace Lanes
{
    //==============================================================================
    int getLane (const te::Clip&);                  // 0 = le premier couloir
    int getTakeNumber (const te::Clip&);            // 1, 2, 3... (0 = pas une prise enregistrée)
    int peekNextTakeNumber (const te::AudioTrack&); // le numéro que portera la prochaine prise de la piste (sans rien changer)
    bool isActive (const te::Clip&);                // morceau gardé dans le montage

    /** Nombre de couloirs de la piste (0 si elle est vide). */
    int getNumLanes (te::AudioTrack&);

    /** Vrai si la piste a au moins 2 couloirs (plusieurs prises). */
    bool hasLanes (te::AudioTrack&);

    juce::Array<te::Clip*> getClipsOnLane (te::AudioTrack&, int lane);

    /** « Prise 3 », « Prises 2, 5 »... */
    juce::String getLaneName (te::AudioTrack&, int lane);

    /** Le clip du couloir qui passe à cet instant (ou nullptr). */
    te::Clip* getClipAt (te::AudioTrack&, int lane, te::TimePosition);

    /** Vrai si un morceau de ce couloir est gardé dans le montage. */
    bool isLaneUsed (te::AudioTrack&, int lane);

    bool isLaneHidden (te::AudioTrack&, int lane);
    juce::Array<int> getShownLanes (te::AudioTrack&);
    int getNumHiddenLanes (te::AudioTrack&);

    //==============================================================================
    // Choisir ses passages
    /** Garde le couloir `lane` entre deux instants (là où il a du son). Les autres couloirs se taisent à ces endroits.
        Renvoie false si le couloir n'a pas de son à cet endroit. */
    bool activateRange (te::AudioTrack&, int lane, te::TimeRange);

    /** Garde le morceau du couloir qui passe à cet instant. */
    bool activateSegmentAt (te::AudioTrack&, int lane, te::TimePosition);

    /** Garde tout le couloir (toutes ses prises). */
    void activateWholeLane (te::AudioTrack&, int lane);

    /** Garde toute une prise (un couloir peut contenir plusieurs prises à des endroits différents). */
    void activateWholeTake (te::AudioTrack&, int lane, int take);

    /** Les numéros des prises d'un couloir (0 = un son qui n'est pas une prise). */
    juce::Array<int> getTakesOnLane (te::AudioTrack&, int lane);

    //==============================================================================
    // Écouter une prise seule (sans toucher au montage)
    int getSoloLane (const te::AudioTrack&);        // -1 : on écoute le montage
    void setSoloLane (te::AudioTrack&, int lane);

    //==============================================================================
    // Gérer les prises
    void setLaneHidden (te::AudioTrack&, int lane, bool hidden);
    void showAllLanes (te::AudioTrack&);

    /** Supprime tout le couloir. Là où il était joué, la prise la plus récente qui reste prend le relais. */
    void deleteLane (te::AudioTrack&, int lane);

    /** Supprime une prise du couloir (les autres prises du couloir restent). Même relais que ci-dessus. */
    void deleteTake (te::AudioTrack&, int lane, int take);

    /** Monte (-1) ou descend (+1) un couloir. */
    bool moveLane (te::AudioTrack&, int lane, int delta);

    /** Supprime les morceaux de prises qui ne sont pas gardés. Renvoie le nombre de morceaux supprimés. */
    int deleteUnusedTakes (te::AudioTrack&);

    /** Supprime des clips (touche Suppr) et range les couloirs. */
    void deleteClips (te::Edit&, const juce::Array<te::Clip*>&);

    //==============================================================================
    /** Copie (ou déplace) une prise entière, ou seulement un passage, vers une nouvelle piste juste en dessous.
        `take` : une seule prise du couloir (-1 : tout le couloir). Seulement quand l'utilisateur le demande.
        Renvoie la nouvelle piste. */
    te::AudioTrack* sendToNewTrack (te::AudioTrack&, int lane, std::optional<te::TimeRange> passage, bool move, int take = -1);

    /** Un son importé sur une piste : il va dans le premier couloir libre et il est joué à cet endroit. */
    void placeNewClip (te::AudioTrack&, te::Clip&);

    //==============================================================================
    // Édition des clips (étape 5)
    /** Le début de ce clip est une coupe faite à la main (ciseaux, Alt+X) : les deux morceaux ne se recollent plus tout seuls. */
    void markUserCut (te::Clip&);
    bool startsAtUserCut (const te::Clip&);

    /** Après avoir déplacé, collé ou dupliqué un clip : il va dans un couloir libre à sa nouvelle place
        et c'est lui qu'on entend là (rien n'est effacé, les autres prises restent dans leurs couloirs). */
    void claimPlace (te::AudioTrack&, te::Clip&);

    /** La prise du couloir `lane` est jouée sur cette zone, là où elle a du son (comme un clic dans les couloirs). */
    void playLaneOn (te::AudioTrack&, int lane, te::TimeRange);

    /** Le morceau joué d'un autre couloir qui commence (ou finit) pile à cet instant, s'il y en a un. */
    te::Clip* findActiveNeighbour (te::AudioTrack&, const te::Clip& exclude, te::TimePosition, bool startingThere);

    /** Le morceau qui continue ce clip dans son couloir (même prise, son continu), s'il y en a un. */
    te::Clip* findContinuation (te::AudioTrack&, const te::Clip&, bool after);

    /** Range la piste (recolle les morceaux, fondus enchaînés aux raccords, couloirs) et met le moteur à jour. */
    void tidyTrack (te::AudioTrack&);

    //==============================================================================
    // Les fondus enchaînés aux raccords (V6, étape 5)
    /** À chaque raccord entre deux passages de prises différentes, le passage d'avant continue un instant
        en baissant pendant que le suivant monte (courbes à puissance constante : pas de creux, pas de clic).
        Ce petit bout qui continue est un clip ajouté par le studio (pas une prise) : on ne le voit pas,
        on ne le sélectionne pas, il est refait à chaque changement du montage. */
    bool isCrossfadeClip (const te::Clip&);

    /** Durée du fondu enchaîné de la piste (10 ms par défaut ; 0 = petits fondus sans chevauchement). */
    double getCompFadeSeconds (te::AudioTrack&);
    void setCompFadeSeconds (te::AudioTrack&, double seconds);
    juce::Array<double> getCompFadeChoices();

    //==============================================================================
    // Les prises supprimées (V6, étape 5) : gardées dans le projet pour pouvoir les récupérer
    struct DeletedTake
    {
        int index = 0;              // place dans la corbeille de la piste
        int take = 0;               // numéro de la prise (0 = un son importé)
        juce::String name;          // « Prise 3 »
        te::TimeRange range;        // où elle était
        juce::String when;          // quand elle a été supprimée
    };

    juce::Array<DeletedTake> getDeletedTakes (te::AudioTrack&);

    /** Remet une prise supprimée dans un couloir libre (elle n'est pas jouée : on la choisit ensuite). */
    bool restoreDeletedTake (te::AudioTrack&, int index);

    //==============================================================================
    // Enregistrement
    struct Snapshot
    {
        bool valid = false;
        juce::Array<te::EditItemID> clipIDsBefore;
    };

    /** À appeler juste avant d'enregistrer. */
    Snapshot takeSnapshot (te::Edit&);

    /** Après un enregistrement : chaque nouvelle prise (et chaque passage d'une boucle) va dans son couloir,
        la plus récente est jouée. Renvoie le nombre de pistes qui ont plusieurs couloirs. */
    int adoptRecording (te::Edit&, const Snapshot&);

    //==============================================================================
    /** À l'ouverture d'une session : convertit les prises des versions précédentes, puis met le moteur à jour. */
    void prepareEdit (te::Edit&);

    /** Range tout de suite les clips de la piste dans l'ordre, dans l'action en cours (sinon le moteur le fait plus tard,
        et sur un Mac ce rangement peut devenir une étape d'annulation invisible). */
    void sortClipsNow (te::Track&);

    /** Rend muets, dans le moteur audio, les morceaux qui ne sont pas joués. */
    void syncEngine (te::AudioTrack&);
    void syncEngine (te::Edit&);
}
