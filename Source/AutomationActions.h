#pragma once

#include "EditViewState.h"

//==============================================================================
/** Automation complète : les actions des menus (clic droit sur la piste, sur un couloir, sur la courbe).
    Couper / rallumer une courbe ou toute l'automation d'une piste (les courbes restent),
    effacer une courbe ou toute l'automation d'une piste (compte exact, confirmation, Cmd+Z),
    copier l'automation vers une autre piste. Chaque action est une seule action à annuler. */
namespace AutomationActions
{
    /** Le sous-menu « Automation de la piste » : couper / rallumer, effacer tout, copier vers. */
    juce::PopupMenu createTrackMenu (EditViewState&, te::AudioTrack&);

    // Les actions (avec message, et confirmation pour effacer)
    void toggleCurve (EditViewState&, te::AudioTrack&, const juce::String& paramKey);
    void toggleTrack (EditViewState&, te::AudioTrack&);
    void askClearCurve (EditViewState&, te::AudioTrack&, const juce::String& paramKey);
    void askClearTrack (EditViewState&, te::AudioTrack&);

    // Le cœur, sans fenêtre (aussi pour le test automatique) : renvoie le message affiché
    juce::String clearCurveNow (te::AudioTrack&, const juce::String& paramKey);
    juce::String clearTrackNow (te::AudioTrack&);
    juce::String copyNow (te::AudioTrack& from, te::AudioTrack& to);

    /** « 1 courbe, 12 points » */
    juce::String describe (te::AudioTrack&);
}
