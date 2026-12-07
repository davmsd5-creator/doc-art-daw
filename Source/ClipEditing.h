#pragma once

#include "EditHelpers.h"

//==============================================================================
/** Opérations d'édition non destructives sur les clips.

    Cette couche regroupe les gestes élémentaires de l'étape 5 afin que les
    raccourcis clavier, les menus contextuels et les futurs contrôles puissent
    utiliser exactement les mêmes règles et transactions Undo.
*/
namespace ClipEditing
{
    /** Coupe les clips sélectionnés à la tête de lecture. Renvoie le nombre de clips coupés. */
    inline int splitSelectedAtPlayhead (te::Edit& edit, te::SelectionManager& selection)
    {
        auto clips = EditHelpers::getSelectedClips (selection);

        if (clips.isEmpty())
            return 0;

        const auto position = edit.getTransport().getPosition();
        edit.getUndoManager().beginNewTransaction ("Couper au curseur");
        int splitCount = 0;

        for (auto* clip : clips)
        {
            if (clip == nullptr)
                continue;

            const auto range = clip->getPosition();

            if (position <= range.getStart() || position >= range.getEnd())
                continue;

            if (auto* track = clip->getClipTrack())
                if (track->splitClip (*clip, position) != nullptr)
                    ++splitCount;
        }

        return splitCount;
    }

    /** Déplace les clips sélectionnés d'une durée, sans changer leur longueur. */
    inline int moveSelectedBy (te::Edit& edit, te::SelectionManager& selection, te::TimeDuration delta)
    {
        auto clips = EditHelpers::getSelectedClips (selection);

        if (clips.isEmpty() || std::abs (delta.inSeconds()) < 0.000001)
            return 0;

        edit.getUndoManager().beginNewTransaction ("Déplacer les clips");
        int moved = 0;

        for (auto* clip : clips)
        {
            if (clip == nullptr)
                continue;

            auto start = clip->getPosition().getStart() + delta;

            if (start < 0_tp)
                start = 0_tp;

            clip->setStart (start, false, true);
            ++moved;
        }

        return moved;
    }

    /** Duplique les clips sélectionnés juste après les originaux. */
    inline int duplicateSelected (te::Edit& edit, te::SelectionManager& selection)
    {
        const auto count = EditHelpers::getSelectedClips (selection).size();

        if (count == 0)
            return 0;

        EditHelpers::duplicateSelectedClips (edit, selection);
        return count;
    }

    /** Règle le gain d'un clip en dB, limité à une plage raisonnable pour éviter les valeurs aberrantes. */
    inline void setGainDb (te::Clip& clip, float gainDb)
    {
        clip.edit.getUndoManager().beginNewTransaction ("Volume du clip");
        clip.setGainDB (juce::jlimit (-60.0f, 12.0f, gainDb));
    }

    /** Règle le fondu d'entrée ou de sortie, en secondes. Le fondu ne dépasse jamais la moitié du clip. */
    inline void setFade (te::Clip& clip, double seconds, bool fadeIn)
    {
        const double maxFade = juce::jmax (0.0, clip.getPosition().getLength().inSeconds() * 0.5);
        const double duration = juce::jlimit (0.0, maxFade, seconds);
        const auto fade = te::TimeDuration::fromSeconds (duration);
        clip.edit.getUndoManager().beginNewTransaction (fadeIn ? "Fondu d'entrée" : "Fondu de sortie");

        if (fadeIn)
            clip.setFadeIn (fade);
        else
            clip.setFadeOut (fade);
    }

    /** Applique un fondu d'entrée à tous les clips sélectionnés. */
    inline int fadeSelected (te::Edit& edit, te::SelectionManager& selection, double seconds, bool fadeIn)
    {
        auto clips = EditHelpers::getSelectedClips (selection);

        if (clips.isEmpty())
            return 0;

        edit.getUndoManager().beginNewTransaction (fadeIn ? "Fondu d'entrée" : "Fondu de sortie");
        for (auto* clip : clips)
        {
            if (clip == nullptr)
                continue;

            const double maxFade = juce::jmax (0.0, clip->getPosition().getLength().inSeconds() * 0.5);
            const auto fade = te::TimeDuration::fromSeconds (juce::jlimit (0.0, maxFade, seconds));

            if (fadeIn)
                clip->setFadeIn (fade);
            else
                clip->setFadeOut (fade);
        }

        return clips.size();
    }
}
