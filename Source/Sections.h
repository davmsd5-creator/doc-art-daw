#pragma once

#include "EditViewState.h"

//==============================================================================
/** Les sections du morceau (V1, étape 5) : Intro, Couplet, Refrain, Pont, Outro...
    Comme la piste d'arrangement de Cubase : une bande sous la règle, des sections qu'on crée en glissant,
    qu'on déplace, qu'on rallonge et qu'on renomme. Elles servent de repères (aller au refrain, boucler le couplet).

    Elles sont rangées dans le projet (piste d'arrangement du moteur) et tout passe par « Annuler ». */
namespace Sections
{
    /** Les noms proposés : Intro, Couplet, Pré-refrain, Refrain, Pont, Break, Outro. */
    juce::StringArray getPresetNames();

    /** La couleur d'une section selon son nom (Refrain doré, Couplet vert...). */
    juce::Colour getColourFor (const juce::String& name);

    /** Les sections du morceau, dans l'ordre. */
    juce::Array<te::Clip*> getAll (te::Edit&);

    /** La section à cet instant (ou nullptr). */
    te::Clip* getAt (te::Edit&, te::TimePosition);

    /** Le nom proposé pour une nouvelle section à cet endroit (Intro, Couplet 1, Refrain, Couplet 2...). */
    juce::String suggestName (te::Edit&, te::TimePosition);

    /** Ajoute une section sur cette zone (raccourcie pour ne pas chevaucher les autres). nullptr si pas de place. */
    te::Clip* add (te::Edit&, te::TimeRange, const juce::String& name = {});

    /** Ajoute une section à partir de la mesure de cet instant : 8 mesures, ou jusqu'à la section suivante. */
    te::Clip* addAtBar (te::Edit&, te::TimePosition);

    void rename (te::Clip&, const juce::String&);   // la couleur suit le nom (sauf couleur choisie à la main)
    void setColour (te::Clip&, juce::Colour);

    /** Déplace la section (même longueur), sans chevaucher ses voisines. */
    bool move (te::Clip&, te::TimePosition newStart);

    /** Change le début et la fin, sans chevaucher les voisines. */
    bool resize (te::Clip&, te::TimePosition newStart, te::TimePosition newEnd);

    void remove (te::Clip&);

    /** La place libre autour d'un instant (entre la section d'avant et celle d'après). */
    te::TimeRange getFreeRange (te::Edit&, const te::Clip* ignore, te::TimePosition around);

    /** « Intro 1-8, Couplet 1 9-24 » (mesures) : pour le test automatique et les messages. */
    juce::String describe (te::Edit&);

    /** Numéro de mesure (1 = la première) d'un instant. */
    int barOf (te::Edit&, te::TimePosition);
    te::TimePosition timeOfBar (te::Edit&, double bar);   // bar 0 = début du morceau
}

//==============================================================================
/** La bande des sections, sous la règle. */
class SectionsLane  : public juce::Component,
                      public juce::SettableTooltipClient,
                      private EditViewState::Listener,
                      private juce::ChangeListener
{
public:
    explicit SectionsLane (EditViewState&);
    ~SectionsLane() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    /** Le menu d'une section (aussi utilisé par le test automatique). */
    void showSectionMenu (te::Clip&);

private:
    void viewStateChanged() override    { repaint(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override    { repaint(); }

    enum class Mode { none, create, move, resizeStart, resizeEnd };
    Mode hitTest (te::Clip*, float x) const;
    te::Clip* sectionAtX (float x) const;
    te::TimePosition snap (double seconds) const;
    void askRename (te::Clip&);

    EditViewState& viewState;
    te::Edit& edit;

    Mode mode = Mode::none;
    te::Clip::Ptr dragged;
    float downX = 0.0f;
    double origStart = 0.0, origEnd = 0.0, downTime = 0.0;
    double previewStart = 0.0, previewEnd = 0.0;
    bool movedEnough = false;
};
