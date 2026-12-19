#pragma once

#include "Lanes.h"
#include "Tracks.h"

//==============================================================================
/** Outils intelligents (V5, étape 2) : « Proposer un mix des voix ».

    Chaque piste de voix (lead, doublure, backs, chœurs, ad-libs) est écoutée : son niveau quand elle
    chante, et son bruit de fond dans les silences. Le beat sert de référence. Puis, d'un coup (une seule
    action à annuler) :
      - les volumes : le lead juste sous le beat (2 dB), la doublure 6 dB sous le lead, les backs 8 dB,
        les chœurs 9 dB, les ad-libs 4 dB ;
      - le panoramique : doublures, backs, chœurs et ad-libs écartés à gauche et à droite (un sur deux) ;
      - l'effet « DOC ART Voix » avec le réglage qui va avec le rôle (Lead afro, ou Lead douce si le beat
        est lent ; Chœurs ; Ad-libs) ; le bruit de fond est mesuré et affiché (la réduction de bruit
        DOC ART viendra plus tard : l'ancien Nettoyage est retiré en phase 6) ;
      - la Reverb et le Delay : plus de reverb sur les chœurs, plus de delay sur les ad-libs.
    Chaque choix est expliqué. */
namespace AutoMix
{
    struct TrackPlan
    {
        te::AudioTrack* track = nullptr;
        VocalSession::Role role = VocalSession::Role::voice;
        float measuredDb = -100.0f, targetDb = -100.0f, faderDb = 0.0f, pan = 0.0f, reverbDb = -100.0f, delayDb = -100.0f;
        float noiseFloorDb = -120.0f;
        juce::String voicePreset;
        juce::String why;                   // pourquoi ce volume et ce panoramique
        juce::String voiceWhy;              // pourquoi cet effet (vide si rien à dire)
        juce::String explanation;           // tout, en une phrase
    };

    struct Plan
    {
        bool ok = false;
        juce::String error;
        float beatDb = -100.0f;
        double bpm = 0.0;
        std::vector<TrackPlan> tracks;

        juce::String describe() const;      // le texte expliqué, en français
    };

    /** Écoute les pistes et prépare le mix, sans rien changer. */
    Plan makePlan (te::Edit&);

    /** Applique le plan, en une seule action à annuler. */
    void apply (te::Edit&, const Plan&);

    /** Le niveau d'une piste quand elle joue (moyenne des passages forts, en dB), et son bruit de fond. */
    float measureTrackLevel (te::AudioTrack&, float* noiseFloorDb = nullptr);

    /** Textes pour la fenêtre : "+3,0 dB", "à gauche (45 %)". */
    juce::String dbText (float db);
    juce::String panText (float pan);

    //==============================================================================
    /** La fenêtre « Proposer un mix des voix » : une ligne par voix (volume, panoramique, effets, envois)
        avec l'explication, puis « Appliquer ce mix » ou « Annuler ». */
    class ProposalPanel  : public juce::Component
    {
    public:
        ProposalPanel (const Plan&, std::function<void()> onApply, std::function<void()> onCancel);

        void paint (juce::Graphics&) override;
        void resized() override;

        juce::TextButton& getApplyButton()      { return applyButton; }
        void setCancelAction (std::function<void()> f)  { onCancel = std::move (f); }
        int getNumRows() const                  { return (int) plan.tracks.size(); }

    private:
        struct Rows  : public juce::Component
        {
            explicit Rows (const Plan& p) : plan (p) {}
            void paint (juce::Graphics&) override;
            static constexpr int rowHeight = 104;
            const Plan& plan;
        };

        Plan plan;
        Rows rows { plan };
        juce::Viewport viewport;
        juce::TextButton applyButton, cancelButton;
        std::function<void()> onApply, onCancel;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProposalPanel)
    };
}
