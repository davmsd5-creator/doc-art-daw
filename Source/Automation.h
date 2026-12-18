#pragma once

#include "DocArtCommon.h"

//==============================================================================
/** L'automatisation (V6, étape 4) : des courbes sur la timeline pour le volume, le panoramique et
    n'importe quel paramètre d'effet (effets DOC ART, effets du moteur, VST3, AU).

    - Les couloirs d'automation affichés sous une piste sont enregistrés dans la piste (le projet).
    - Chaque piste a son mode (celui du moteur) :
        Lecture : la courbe est jouée, rien n'est écrit ;
        Touch : on écrit tant qu'on tient le bouton, puis la courbe d'avant reprend ;
        Latch : on écrit dès qu'on touche, jusqu'à l'arrêt de la lecture ;
        Écriture : on écrit dès le début de la lecture, jusqu'à ce qu'on lâche.
    - « Lire l'automation » (menu Projet) coupe ou remet toutes les courbes d'un coup.
    Tout changement de courbe est une action à annuler (Cmd+Z). */
namespace Automation
{
    /** Couloirs d'automation affichés sous la piste ou cachés (la courbe est jouée dans les deux cas). */
    bool isShown (te::AudioTrack&);
    void setShown (te::AudioTrack&, bool);

    /** Une courbe sur cette piste (volume, panoramique ou effet) a des points. */
    bool hasAnyAutomation (te::AudioTrack&);

    /** La valeur en clair : « -6,0 dB », « G 30 », « 1,25 kHz »... */
    juce::String formatValue (te::AutomatableParameter&, float value);

    /** Les couloirs affichés sous une piste (dans l'ordre), avec leur paramètre. */
    juce::Array<te::AutomatableParameter*> getLanes (te::AudioTrack&);
    void addLane (te::AudioTrack&, te::AutomatableParameter&);
    void removeLane (te::AudioTrack&, int laneIndex);
    void replaceLane (te::AudioTrack&, int laneIndex, te::AutomatableParameter&);

    juce::String keyFor (te::AutomatableParameter&);
    te::AutomatableParameter* findByKey (te::AudioTrack&, const juce::String& key);

    te::AutomatableParameter* getVolume (te::AudioTrack&);
    te::AutomatableParameter* getPan (te::AudioTrack&);

    /** « Volume », « Panoramique », « DOC ART EQ : Médium : gain »... */
    juce::String getDisplayName (te::AutomatableParameter&);

    /** Tous les paramètres qu'on peut automatiser sur la piste : (rubrique, paramètre). */
    std::vector<std::pair<juce::String, te::AutomatableParameter*>> getCandidates (te::AudioTrack&);

    //==============================================================================
    // Les points (toujours avec annulation)
    int addPoint (te::AutomatableParameter&, double seconds, float value);
    int movePoint (te::AutomatableParameter&, int index, double seconds, float value);
    void removePoint (te::AutomatableParameter&, int index);
    void clear (te::AutomatableParameter&);
    float getValueAt (te::AutomatableParameter&, double seconds);

    /** Le point le plus proche de (temps, valeur 0..1) à moins de `maxSeconds` et `maxNormDelta` près, ou -1. */
    int findPoint (te::AutomatableParameter&, double seconds, float normalised, double maxSeconds, float maxNormDelta);

    //==============================================================================
    // Les modes
    te::AutomationMode getMode (te::Track&);
    void setMode (te::Track&, te::AutomationMode);
    juce::String getModeName (te::AutomationMode);
    std::array<te::AutomationMode, 4> getModes();

    bool isReading (te::Edit&);
    void setReading (te::Edit&, bool);

    /** À l'ouverture d'une session : l'écriture est permise (chaque piste choisit par son mode). */
    void prepareEdit (te::Edit&);

    //==============================================================================
    // Automation complète : envois, coupure par courbe / par piste, effacer, copier, dessiner

    /** Le niveau d'un envoi (vers une piste d'effet). */
    bool isSendLevel (te::AutomatableParameter&);

    /** Volume ou envoi : la valeur est une position de fader, montrée en dB. */
    bool isFaderLevel (te::AutomatableParameter&);

    /** Une courbe coupée ne pilote plus son réglage, mais ses points restent (une action à annuler). */
    bool isCurveOn (te::AutomatableParameter&);
    void setCurveOn (te::AutomatableParameter&, bool);

    /** L'automation de toute la piste allumée ou coupée, sans perdre les courbes ni le choix fait pour chacune.
        Une action à annuler (le choix est gardé dans la session). */
    bool isTrackOn (te::AudioTrack&);
    void setTrackOn (te::AudioTrack&, bool);

    /** Les réglages de la piste qui ont une courbe (avec des points). */
    juce::Array<te::AutomatableParameter*> getAutomated (te::AudioTrack&);
    int countPoints (te::AudioTrack&);

    /** Efface toutes les courbes de la piste ; renvoie le nombre de points effacés (dans la transaction en cours). */
    int clearTrack (te::AudioTrack&);

    /** Le même réglage sur une autre piste : volume, panoramique, envoi vers le même bus,
        réglage du même effet (même type, dans le même ordre). nullptr s'il n'existe pas. */
    te::AutomatableParameter* findMatching (te::AudioTrack& destination, te::AutomatableParameter&);

    struct CopyResult
    {
        int curves = 0, points = 0;
        juce::StringArray missing;      // réglages qui n'existent pas sur la piste d'arrivée
    };

    /** Copie les courbes de `from` vers `to` (elles remplacent celles de `to` pour ces réglages). */
    CopyResult copyTrack (te::AudioTrack& from, te::AudioTrack& to);

    /** Dessin à main levée : les points entre `fromSeconds` et `toSeconds` sont remplacés par un point au bout. */
    int drawTo (te::AutomatableParameter&, double fromSeconds, double toSeconds, float value);

    //==============================================================================
    /** Le retour à la courbe d'avant, comme dans les studios pro.
        Le moteur écrit l'automation (Touch, Latch, Écriture) mais, quand on lâche le réglage (ou à l'arrêt en Latch),
        il garde la dernière valeur jusqu'au point suivant. Ici, on remet la courbe telle qu'elle était juste après
        le passage écrit (en 50 ms, sans clic) : en Touch, lâcher le fader fait revenir le volume d'avant. */
    class Writer  : private juce::ChangeListener,
                    private juce::Timer
    {
    public:
        explicit Writer (te::Edit&);
        ~Writer() override;

        static constexpr double returnSeconds = 0.05;

        /** Vérifie tout de suite les écritures qui viennent de finir (le test automatique s'en sert). */
        void checkNow();

    private:
        struct Watched
        {
            te::AutomatableParameter::Ptr param;
            std::vector<te::AutomationCurve::AutomationPoint> before;   // la courbe au début de la lecture
            float baseValue = 0.0f;                                     // la valeur du réglage s'il n'y avait pas de courbe
            bool wasRecording = false;
        };

        te::Edit& edit;
        std::vector<Watched> watched;
        bool playing = false;
        int ticksAfterStop = 0;

        // Un passage écrit = une seule action à annuler
        std::unique_ptr<te::Edit::UndoTransactionInhibitor> inhibitor;

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void takeSnapshot();
        void returnToCurveBefore (Watched&);
    };
}
