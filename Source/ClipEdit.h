#pragma once

#include "Lanes.h"
#include "Tracks.h"

//==============================================================================
/** Éditer les clips (V1, étape 5), comme dans Cubase :
      - scinder (au curseur, ou Alt+clic), déplacer et copier (aussi vers une autre piste), dupliquer,
        copier / couper / coller ;
      - rallonger ou raccourcir un clip par ses bords ;
      - fondus d'entrée et de sortie (durée et forme) ;
      - volume du clip, normaliser.

    Tout passe par « Annuler / Rétablir » et respecte les couloirs de prises (étape 3) : rien n'est effacé
    des fichiers, et là où un clip arrive, c'est lui qu'on entend. */
namespace ClipEdit
{
    //==============================================================================
    /** Un clip audio sur une piste qui reçoit des clips (beat, voix, audio). */
    bool isEditable (const te::Clip&);

    /** La piste audio du clip (nullptr si ce n'est pas une piste audio). */
    te::AudioTrack* getTrack (const te::Clip&);

    /** Les clips audio sélectionnés (sans les sections). */
    juce::Array<te::Clip*> getSelected (te::SelectionManager&);

    /** Tous les clips joués (ceux qu'on voit sur les pistes), pour « Tout sélectionner ». */
    juce::Array<te::Clip*> getAllPlayedClips (te::Edit&);

    //==============================================================================
    // Scinder
    /** Scinde ces clips à cet instant (seulement ceux qui passent par là). Renvoie les morceaux de droite. */
    juce::Array<te::Clip*> split (const juce::Array<te::Clip*>&, te::TimePosition);

    /** Scinder au curseur : les clips sélectionnés, sinon les clips joués de la piste sélectionnée,
        sinon ceux de toutes les pistes. Renvoie les morceaux de droite. */
    juce::Array<te::Clip*> splitAtPlayhead (te::Edit&, te::SelectionManager&, te::AudioTrack* selectedTrack);

    //==============================================================================
    // Déplacer, copier
    /** Les pistes qui reçoivent des clips, dans l'ordre affiché (sans celles des dossiers fermés). */
    juce::Array<te::AudioTrack*> getClipTracksInOrder (te::Edit&);

    /** Combien de pistes plus bas (négatif : plus haut) se trouve `to` par rapport à `from`. */
    int trackDeltaBetween (te::Edit&, te::AudioTrack* from, te::AudioTrack* to);

    /** Déplace (ou copie) les clips de `delta` dans le temps et de `trackDelta` pistes.
        Aucun clip ne part avant le début ni hors des pistes. Renvoie les clips à leur nouvelle place. */
    juce::Array<te::Clip*> move (te::Edit&, const juce::Array<te::Clip*>&, te::TimeDuration delta, int trackDelta, bool copy);

    /** Duplique les clips juste après eux-mêmes. */
    juce::Array<te::Clip*> duplicate (te::Edit&, const juce::Array<te::Clip*>&);

    //==============================================================================
    // Presse-papiers (dans la même session)
    void copyToClipboard (const juce::Array<te::Clip*>&);
    bool canPaste (te::Edit&);

    /** Colle à cet instant, en commençant par cette piste. Renvoie les nouveaux clips. */
    juce::Array<te::Clip*> paste (te::Edit&, te::AudioTrack& firstTrack, te::TimePosition);

    //==============================================================================
    // Rallonger, raccourcir
    /** Jusqu'où les bords du clip peuvent aller (le son du fichier, sans chevaucher son couloir). */
    te::TimeRange getTrimLimits (te::Clip&);

    /** Déplace le début (ou la fin) du clip. Rallonger fait revenir le son du fichier ; si la prise continue
        dans son couloir, c'est elle qui est jouée plus loin. Raccourcir là où une autre prise prend le relais
        lui laisse la place. */
    bool trimStart (te::Clip&, te::TimePosition newStart);
    bool trimEnd (te::Clip&, te::TimePosition newEnd);

    //==============================================================================
    // Fondus
    double getFadeIn (te::Clip&);
    double getFadeOut (te::Clip&);
    void setFadeIn (te::Clip&, double seconds);
    void setFadeOut (te::Clip&, double seconds);

    te::AudioFadeCurve::Type getFadeInShape (te::Clip&);
    te::AudioFadeCurve::Type getFadeOutShape (te::Clip&);
    void setFadeInShape (te::Clip&, te::AudioFadeCurve::Type);
    void setFadeOutShape (te::Clip&, te::AudioFadeCurve::Type);
    juce::String getShapeName (te::AudioFadeCurve::Type);

    /** Gain de la courbe de fondu à une position (0 à 1) : ce qu'on dessine sur le clip. */
    float getFadeGain (te::AudioFadeCurve::Type, float alpha);

    //==============================================================================
    // Volume du clip
    inline constexpr float minGainDb = -60.0f, maxGainDb = 24.0f;

    float getGainDb (te::Clip&);
    void setGainDb (te::Clip&, float db);
    juce::String formatGain (float db);     // "+3.0 dB", "-6.5 dB", "0 dB"

    /** Crête du son du clip (0 à 1), sans compter le volume du clip. */
    float measurePeak (te::Clip&);

    /** Règle le volume du clip pour que sa crête arrive à `targetDb`. Renvoie false s'il n'y a pas de son. */
    bool normalise (te::Clip&, float targetDb = -1.0f);
}
