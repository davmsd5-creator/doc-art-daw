#pragma once

#include "VocalSession.h"

//==============================================================================
/** Les pistes du studio (V1, étape 4), comme dans Cubase :
      - « Ajouter une piste » sans limite : audio mono ou stéréo, groupe, effet, dossier,
        avec nom, couleur, nombre, entrée et sortie ;
      - supprimer, dupliquer, renommer, colorer, réorganiser, ranger dans des dossiers ;
      - envoyer une piste vers un groupe (sa sortie) et vers les pistes d'effet (ses envois).

    Tout passe par « Annuler / Rétablir ». Les pistes du moteur restent des AudioTrack
    (groupes et effets compris) ; les dossiers sont des FolderTrack. */
namespace Tracks
{
    //==============================================================================
    // Les sortes de pistes qu'on peut ajouter
    enum class NewType { audioMono, audioStereo, group, fx, folder };

    juce::String getTypeName (NewType);         // "Audio mono", "Groupe"...
    juce::String getTypeHelp (NewType);         // une phrase d'explication
    juce::String getDefaultName (NewType);      // "Voix", "Audio", "Groupe", "Effet", "Dossier"

    bool isFolder (const te::Track&);
    bool isGroupTrack (const te::Track&);       // Bus Voix ou groupe : d'autres pistes y envoient leur son
    bool isFxTrack (const te::Track&);          // Reverb, Delay ou piste d'effet (reçoit des envois)
    bool canHoldClips (const te::Track&);       // beat, voix, audio (pas les groupes, effets, dossiers)

    /** Le numéro du bus d'effet que reçoit une piste d'effet (-1 sinon). */
    int getFxBus (const te::AudioTrack&);

    //==============================================================================
    // Ajouter des pistes
    struct NewTracks
    {
        NewType type = NewType::audioMono;
        juce::String name;                      // vide : nom par défaut ("Voix"...)
        int count = 1;                          // plusieurs pistes : "Voix 1", "Voix 2"...
        juce::Colour colour;                    // transparente : couleur automatique
        juce::String inputName;                 // vide : entrée automatique ; "-" : aucune entrée
        bool outputToMaster = false;            // sortie vers le Master
        te::EditItemID outputTrack;             // sinon : la piste groupe choisie (ou la sortie conseillée)
        juce::String effectType;                // piste d'effet : effet intégré à mettre dedans ("" = aucun)
    };

    /** Où vont les nouvelles pistes : sous la piste sélectionnée, dans le dossier sélectionné, ou à la fin. */
    struct InsertPlace
    {
        te::FolderTrack* parent = nullptr;
        te::Track* after = nullptr;
    };

    InsertPlace getInsertPlace (te::Edit&, te::Track* selected);
    juce::String describeInsertPlace (te::Edit&, te::Track* selected);

    /** Sortie conseillée pour une nouvelle piste (nullptr = Master) : le Bus Voix pour une voix ou un effet. */
    te::AudioTrack* getDefaultOutput (te::Edit&, NewType);

    /** Ajoute les pistes, en une seule action à annuler. Renvoie les nouvelles pistes, dans l'ordre. */
    juce::Array<te::Track*> addTracks (te::Edit&, const NewTracks&, te::Track* selected);

    //==============================================================================
    // Sorties : envoyer une piste vers un groupe
    juce::Array<te::AudioTrack*> getGroupTracks (te::Edit&);

    //==============================================================================
    // Pas de retour de son : aucune boucle possible dans le routage
    /** Le son de `from` arrive-t-il dans `to` (par sa sortie, ou par un envoi vers une piste d'effet, de proche en proche) ? */
    bool reaches (te::AudioTrack& from, te::AudioTrack& to);

    /** Brancher la sortie de `track` vers `destination` ferait-il une boucle ? */
    bool wouldLoopOutput (te::AudioTrack& track, te::AudioTrack& destination);

    /** Un envoi de `track` vers ce bus d'effet ferait-il une boucle ? */
    bool wouldLoopSend (te::AudioTrack& track, int bus);

    /** Le message en français qui explique pourquoi ce branchement est refusé. */
    juce::String describeLoop (te::AudioTrack& track, te::AudioTrack& destination);

    /** Les groupes vers lesquels la piste peut envoyer son son (sans faire de boucle). */
    juce::Array<te::AudioTrack*> getPossibleOutputs (te::AudioTrack&);

    /** nullptr = Master. Renvoie false si c'est impossible (boucle : rien n'est changé). */
    bool setOutput (te::AudioTrack&, te::AudioTrack* destination);
    juce::String getOutputName (te::AudioTrack&);

    /** Les pistes qui envoient leur son dans ce groupe. */
    juce::Array<te::AudioTrack*> getSources (te::AudioTrack& group);

    //==============================================================================
    // Envois vers les pistes d'effet
    juce::Array<te::AudioTrack*> getFxTracks (te::Edit&);
    int getFreeFxBus (te::Edit&);               // -1 s'il n'y a plus de bus libre (32 au total)
    bool canSend (te::AudioTrack&);             // une piste d'effet n'envoie pas vers les effets
    float getSendDb (te::AudioTrack&, int bus); // -100 : coupé (ou pas d'envoi)

    /** Règle le niveau (et rallume l'envoi). Renvoie false si l'envoi ferait une boucle (rien n'est changé). */
    bool setSendDb (te::AudioTrack&, int bus, float db);

    /** Éteindre / rallumer un envoi en gardant son niveau (rallumé, il revient au niveau d'avant). */
    bool isSendOn (te::AudioTrack&, int bus);
    float getSendLevelDb (te::AudioTrack&, int bus);   // le niveau réglé, même éteint (-100 : pas d'envoi)
    bool setSendOn (te::AudioTrack&, int bus, bool on);

    /** Copie les envois de `from` (niveau, allumé ou non, pré/post-fader) vers `to`. Renvoie le nombre d'envois copiés. */
    int copySends (te::AudioTrack& from, te::AudioTrack& to);
    juce::Array<te::AudioTrack*> getSendingTracks (te::Edit&, int bus);   // pistes avec un envoi ouvert vers ce bus

    //==============================================================================
    // Groupes et groupes d'effets créés à partir des pistes sélectionnées
    struct GroupResult
    {
        te::AudioTrack* track = nullptr;    // le groupe (ou groupe d'effets) créé
        int routed = 0;                     // pistes envoyées dedans (sortie ou envoi)
        juce::StringArray refused;          // pistes refusées (elles feraient une boucle)
        juce::String outputName;            // où sort le groupe : « Master » ou un groupe
    };

    /** Crée un groupe et y envoie la sortie de chaque piste (en une seule action à annuler).
        Le groupe sort là où sortaient toutes les pistes si c'était le même endroit, sinon vers le Master. */
    GroupResult createGroup (te::Edit&, const juce::String& name, juce::Colour, const juce::Array<te::AudioTrack*>& sources, te::Track* after);

    /** Crée un groupe d'effets (une piste d'effet, avec son effet) et un envoi depuis chaque piste, à `sendDb`.
        Son retour va là où sortaient toutes les pistes si c'était le même endroit, sinon vers le Master. */
    GroupResult createFxGroup (te::Edit&, const juce::String& name, juce::Colour, const juce::String& effectType,
                               const juce::Array<te::AudioTrack*>& senders, float sendDb, te::Track* after);

    /** Les pistes inutilisées : audio sans aucun clip ni prise (et pas armée), groupe où rien n'arrive,
        piste d'effet sans aucun envoi, dossier vide. */
    juce::Array<te::Track*> getUnusedTracks (te::Edit&);

    //==============================================================================
    // Modifier
    void rename (te::Track&, const juce::String&);
    void setColour (te::Track&, juce::Colour);
    juce::Colour getColour (te::Track&);

    /** Duplique la piste juste en dessous (un dossier avec tout son contenu). */
    te::Track* duplicate (te::Track&);

    /** Ce qu'on perd en supprimant (pour la question de confirmation) : vide s'il n'y a rien. */
    juce::String describeContent (te::Track&);

    /** Supprime les pistes (un dossier avec son contenu). Les pistes qui envoyaient leur son dans un groupe
        supprimé vont là où allait le groupe ; les envois vers une piste d'effet supprimée sont retirés. */
    int deleteTracks (te::Edit&, const juce::Array<te::Track*>&);

    /** Range la piste dans `newParent` (nullptr = pas de dossier), juste avant `before` (nullptr = à la fin). */
    bool moveTrack (te::Track&, te::FolderTrack* newParent, te::Track* before);
    bool canMoveUp (te::Track&);
    bool canMoveDown (te::Track&);
    bool moveUp (te::Track&);
    bool moveDown (te::Track&);

    //==============================================================================
    // Dossiers
    juce::Array<te::FolderTrack*> getFolders (te::Edit&);
    juce::Array<te::Track*> getChildren (te::Edit&, te::FolderTrack* parent);   // pistes directement dedans (nullptr = hors dossier)
    juce::Array<te::Track*> getTopLevelTracks (te::Edit&);
    bool isCollapsed (const te::Track&);
    void setCollapsed (te::Track&, bool);
    int getDepth (const te::Track&);

    /** Peut-on ranger `t` dans `folder` (pas dans lui-même ni dans un de ses sous-dossiers) ? */
    bool canGoInto (te::Track& t, te::FolderTrack& folder);

    //==============================================================================
    // Ordre d'affichage : pistes audio et dossiers, avec leur niveau dans les dossiers
    struct Item
    {
        te::Track* track = nullptr;
        int depth = 0;
    };

    std::vector<Item> getTracksInOrder (te::Edit&, bool skipInsideCollapsedFolders);
}
