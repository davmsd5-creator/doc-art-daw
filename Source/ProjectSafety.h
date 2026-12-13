#pragma once

#include "EditHelpers.h"

//==============================================================================
/** La sécurité des projets (V6, étape 7).

    - Sauvegarde automatique : toutes les 2 minutes, si la session a changé, une copie dans
      « <dossier de la session>/Sauvegardes automatiques » (les 10 dernières). Le fichier de la session,
      lui, ne change que quand on enregistre.
    - Récupération après incident : un témoin « session ouverte » est posé tant qu'une session est ouverte.
      S'il est encore là au démarrage, le studio s'est arrêté sans fermer la session : on propose la dernière
      sauvegarde automatique (si elle est plus récente que la session enregistrée).
    - Fichiers audio manquants : repérés à l'ouverture ; « Rechercher les fichiers manquants » les retrouve
      dans un dossier (par leur nom) et les remet dans la session.
    - Rassembler les fichiers : les sons pris ailleurs sur l'ordinateur sont copiés dans le dossier Audio
      de la session (pour la copier ou l'envoyer sans rien perdre). */
namespace ProjectSafety
{
    //==============================================================================
    // Sauvegardes automatiques
    static constexpr int autosaveMinutes = 2;
    static constexpr int maxAutosaves = 10;

    juce::File getAutosaveFolder (const juce::File& projectFile);

    /** Les sauvegardes automatiques de la session, la plus récente d'abord. */
    juce::Array<juce::File> getAutosaves (const juce::File& projectFile);

    /** Écrit une sauvegarde automatique (sans toucher au fichier de la session). Renvoie le fichier écrit,
        ou rien si la session n'a pas changé depuis la dernière. */
    juce::File writeAutosave (te::Edit&, const juce::File& projectFile);

    /** La sauvegarde automatique plus récente que la session enregistrée (ou rien). */
    juce::File findNewerAutosave (const juce::File& projectFile);

    /** « Ne pas enregistrer » : les sauvegardes automatiques plus récentes que la session ne seront pas proposées. */
    void discardNewerAutosaves (const juce::File& projectFile);

    /** Ouvre une sauvegarde automatique comme la session elle-même (les sons sont cherchés à côté de la session). */
    std::unique_ptr<te::Edit> loadAutosave (te::Engine&, const juce::File& autosave, const juce::File& projectFile);

    /** « 21:34 » ou « 12/12 21:34 ». */
    juce::String describeTime (const juce::File&);

    //==============================================================================
    // Le témoin « session ouverte »
    void markOpen (const juce::File& projectFile);
    void markClosed();

    /** La session restée ouverte quand le studio s'est arrêté (ou rien). */
    juce::File getUnclosedProject();

    /** Pour le test automatique : un dossier à part pour le témoin. */
    void setMarkerFolderForTests (const juce::File&);

    //==============================================================================
    // Les fichiers audio de la session
    struct MissingFile
    {
        juce::File file;
        juce::StringArray clips;    // les clips (et prises supprimées) qui l'utilisent
    };

    juce::Array<MissingFile> findMissingFiles (te::Edit&);
    juce::String describeMissingFiles (const juce::Array<MissingFile>&);

    /** Cherche les fichiers manquants dans ce dossier (et ses sous-dossiers, par leur nom), les copie dans
        le dossier Audio de la session et y raccroche les clips. Renvoie le nombre de fichiers retrouvés. */
    int relinkMissingFiles (te::Edit&, const juce::File& searchFolder, const juce::File& projectFolder);

    /** Les sons utilisés par la session mais rangés ailleurs sur l'ordinateur. */
    juce::Array<juce::File> findExternalFiles (te::Edit&, const juce::File& projectFolder);

    /** Copie ces sons dans le dossier Audio de la session et y raccroche les clips. Renvoie le nombre copiés. */
    int gatherFiles (te::Edit&, const juce::File& projectFolder);
}
