#pragma once

#include "Lanes.h"
#include "ClipEdit.h"

//==============================================================================
/** La coupe automatique des silences (phase 2B, cahier des charges §11.3).

    Après un enregistrement (ou sur les clips choisis, touche Alt+S) :
      1. on mesure le niveau de la voix toutes les 10 ms ;
      2. tout ce qui dépasse le seuil est de la voix, gardée avec une marge avant et une marge après :
         on ne coupe JAMAIS dans la voix ;
      3. seuls les vides plus longs que le « silence minimum » sont proposés à la coupe, en aperçu :
         rien ne change tant qu'on n'a pas validé ;
      4. en validant, chaque vide est enlevé, chaque morceau gardé reçoit de petits fondus anti-clic,
         en une seule action à annuler (Cmd+Z).
    Les fichiers enregistrés ne sont jamais modifiés : seuls les clips sont coupés. */
namespace SilenceCut
{
    struct Settings
    {
        float thresholdDb = -45.0f;     // au-dessus : c'est de la voix
        double marginBefore = 0.10;     // secondes gardées avant chaque phrase
        double marginAfter = 0.20;      // secondes gardées après chaque phrase
        double minSilence = 0.30;       // un vide plus court reste (on ne hache pas la voix)
        double fadeSeconds = 0.010;     // fondus anti-clic aux coupes

        static constexpr double hop = 0.005;            // une mesure toutes les 5 ms
        static constexpr float followDb = 10.0f;        // une phrase est suivie tant qu'elle reste à moins de 10 dB sous le seuil
                                                        // (attaques et fins de phrase douces : jamais coupées)
    };

    /** Les réglages gardés d'une fois sur l'autre (et ceux par défaut s'il n'y en a pas). */
    Settings loadSettings();
    void saveSettings (const Settings&);

    /** Proposer la coupe des silences tout de suite après chaque enregistrement (non par défaut : c'est l'utilisateur qui choisit). */
    bool isProposedAfterRecording();
    void setProposedAfterRecording (bool);

    //==============================================================================
    /** Le niveau d'une partie d'un fichier, toutes les 10 ms (dB, le canal le plus fort). */
    struct Envelope
    {
        double start = 0.0;             // secondes dans le fichier
        std::vector<float> db;
    };

    Envelope measure (const juce::File&, double startSeconds, double lengthSeconds);

    /** Les zones de voix (marges comprises, vides trop courts recollés), en secondes depuis le début de l'enveloppe.
        Vide si rien ne dépasse le seuil. */
    std::vector<juce::Range<double>> findVoice (const Envelope&, const Settings&, double lengthSeconds);

    //==============================================================================
    /** Ce qui serait coupé dans un clip (dans le temps du morceau). */
    struct ClipPlan
    {
        te::EditItemID clip, track;
        std::vector<te::TimeRange> keep, cut;
        bool noVoice = false;           // rien au-dessus du seuil : le clip n'est pas touché
    };

    struct Plan
    {
        std::vector<ClipPlan> clips;
        int numCuts = 0;
        double cutSeconds = 0.0;
        int clipsWithoutVoice = 0;

        juce::String describe() const;   // « 6 silences à couper (4,2 s) dans 1 clip »
    };

    /** Mesure les clips une fois (le seuil et les marges peuvent ensuite changer sans tout relire). */
    class Analyser
    {
    public:
        Analyser (te::Edit&, const juce::Array<te::Clip*>&);

        Plan makePlan (const Settings&) const;
        int getNumClips() const     { return (int) items.size(); }

    private:
        struct Item
        {
            te::EditItemID clip, track;
            double clipStart = 0.0, fileOffset = 0.0, length = 0.0, speed = 1.0;
            Envelope envelope;
        };

        std::vector<Item> items;
    };

    /** Les clips qu'on peut couper : clips audio d'enregistrement ou importés (pas les petits fondus enchaînés des prises). */
    juce::Array<te::Clip*> eligibleClips (const juce::Array<te::Clip*>&);

    /** Coupe les silences du plan (une seule action à annuler). Renvoie le message pour l'utilisateur. */
    juce::String apply (te::Edit&, const Plan&, const Settings&);
}
