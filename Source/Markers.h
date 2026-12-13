#pragma once

#include "EditHelpers.h"

//==============================================================================
/** Les repères (V6, étape 5) : des points nommés sur la timeline, comme les marqueurs de Cubase.
    À la différence des sections (Couplet, Refrain : des zones), un repère est un instant précis :
    « respiration à couper », « reprendre ici », « bon passage »...

    - M (ou Inser) pose un repère à la tête de lecture ; Maj+N / Maj+B vont au suivant / au précédent.
    - Dans la règle : clic sur un repère = y aller, glisser = le déplacer, double-clic = le renommer,
      clic droit = renommer, supprimer, ou poser un repère à cet endroit.
    Ils sont rangés dans le projet (piste des marqueurs du moteur) et tout passe par « Annuler ». */
namespace Markers
{
    /** Les repères, dans l'ordre du temps. */
    juce::Array<te::MarkerClip*> getAll (te::Edit&);

    /** Pose un repère (nom proposé : « Repère 3 »). */
    te::MarkerClip* add (te::Edit&, te::TimePosition, const juce::String& name = {});

    void rename (te::MarkerClip&, const juce::String&);
    void move (te::MarkerClip&, te::TimePosition);
    void remove (te::MarkerClip&);

    te::TimePosition getTime (const te::MarkerClip&);
    juce::String getName (const te::MarkerClip&);
    int getNumber (const te::MarkerClip&);

    /** Le repère suivant (ou précédent) par rapport à cet instant, ou nullptr. */
    te::MarkerClip* next (te::Edit&, te::TimePosition);
    te::MarkerClip* previous (te::Edit&, te::TimePosition);

    /** Le repère le plus proche d'un instant, à moins de `maxSeconds` près. */
    te::MarkerClip* findNear (te::Edit&, te::TimePosition, double maxSeconds);

    /** « 1 Couplet (3.1.1), 2 Respiration (9.2.1) » : pour le test automatique et les messages. */
    juce::String describe (te::Edit&);

    juce::Colour getColour();
}
