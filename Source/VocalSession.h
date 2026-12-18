#pragma once

#include "EditHelpers.h"

//==============================================================================
/** La session voix : les pistes toutes prêtes (Beat, Lead, Double, Backs, Chœurs, Ad-libs),
    les retours d'effets (Reverb, Delay) et le Bus Voix, déjà branchés entre eux.

    Le rôle de chaque piste est rangé dans le projet ("docartRole"),
    la tonalité aussi ("docartKeyRoot" / "docartKeyMinor"). */
namespace VocalSession
{
    /** Texte de l'étape en cours (écran d'accueil, « À propos »). */
    juce::String getStageText();
    juce::String getStageCaption();     // la même chose en majuscules

    enum class Role
    {
        beat,          // l'instru
        lead,          // la voix principale
        doubleVoice,   // la doublure du lead
        backs,         // voix de fond
        choirs,        // chœurs
        adlibs,        // ad-libs, cris, gimmicks
        voice,         // autre piste voix ajoutée
        reverb,        // retour d'effet Reverb
        delay,         // retour d'effet Delay
        bus,           // Bus Voix (toutes les voix passent par lui)
        other,         // piste audio ajoutée à la main
        group,         // piste groupe ajoutée (les pistes envoyées ici sont mixées ensemble)
        fx             // piste d'effet ajoutée (reçoit les envois des pistes)
    };

    Role getRole (const te::Track&);
    void setRole (te::Track&, Role);

    juce::String getRoleLabel (Role);       // "LEAD", "BACKS"...
    juce::String getRoleHint (Role);        // phrase d'aide affichée en info-bulle
    juce::Colour getRoleColour (Role);

    bool isVocal (Role);                    // une piste où l'on enregistre une voix
    bool isReturnOrBus (Role);              // retour d'effet, Bus Voix ou groupe (pas de clips)
    bool isGroupRole (Role);                // Bus Voix ou groupe : d'autres pistes peuvent y envoyer leur son
    bool isFxRole (Role);                   // Reverb, Delay ou piste d'effet ajoutée

    //==============================================================================
    /** Ce qu'on choisit en créant une session. */
    struct Settings
    {
        juce::String name;
        double bpm = 98.0;
        int keyRoot = 9;        // 0 = Do, 1 = Do#... 9 = La
        bool minor = true;

        /** Faux (par défaut) : le projet est créé totalement vide, sans aucune piste, groupe, retour d'effet ni envoi.
            Vrai : seulement si on le demande, le modèle « Production vocale » (Beat, Lead, Double, Backs, Chœurs,
            Ad-libs, Reverb, Delay, Bus Voix, déjà branchés). */
        bool vocalTemplate = false;
    };

    /** Remplace les pistes du projet par la session voix complète (modèle « Production vocale », sur demande). */
    void createTemplate (te::Edit&, const Settings&);

    /** Toutes les pistes du projet, dans l'ordre. */
    juce::Array<te::AudioTrack*> getAllTracks (te::Edit&);

    te::AudioTrack* findTrack (te::Edit&, Role);
    juce::Array<te::AudioTrack*> getVocalTracks (te::Edit&);

    /** Où va le son de la piste : "Bus Voix", "Sortie" (le master)... */
    juce::String getOutputName (te::AudioTrack&);

    /** Les envois de la piste vers les retours (0 = Reverb, 1 = Delay). */
    te::AuxSendPlugin* getSend (te::AudioTrack&, int bus);

    /** Ajoute une piste juste sous `reference`, branchée comme elle : même couleur, même sortie (Bus Voix...),
        mêmes envois vers la Reverb et le Delay, même volume et même panoramique. */
    te::AudioTrack* addTrackBelow (te::AudioTrack& reference, const juce::String& name, Role role);

    //==============================================================================
    // Tonalité
    juce::StringArray getNoteNames();       // Do, Do#, Ré, Mib...
    int getKeyRoot (const te::Edit&);
    bool isMinor (const te::Edit&);
    void setKey (te::Edit&, int root, bool minor);
    juce::String getKeyName (int root, bool minor);   // "La mineur"
    juce::String getKeyName (const te::Edit&);

    //==============================================================================
    /** Cherche un tempo dans le nom d'un fichier : "beat afro 98 bpm.wav" -> 98. Renvoie 0 sinon. */
    double findBpmInFileName (const juce::String& fileName);

    /** Délai « croche pointée » du retour Delay, recalé sur le tempo. */
    void updateDelayTime (te::Edit&);
}
