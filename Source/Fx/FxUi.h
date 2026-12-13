#pragma once

#include "Fx/FxCore.h"
#include "Theme.h"

//==============================================================================
/** La fenêtre commune des effets DOC ART, et ses éléments (boutons, choix, vumètres). */
namespace Fx
{
    /** Un élément que la fenêtre rafraîchit 30 fois par seconde. */
    class Refreshable
    {
    public:
        virtual ~Refreshable() = default;
        virtual void refresh() = 0;
    };

    //==============================================================================
    /** Un bouton rotatif relié à un paramètre : glisser (Maj : précis), molette, double-clic = valeur par défaut. */
    class Knob  : public juce::Component,
                  public juce::SettableTooltipClient,
                  public Refreshable
    {
    public:
        explicit Knob (ParamHandle&, juce::Colour accent = Theme::gold);

        void refresh() override;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        ParamHandle& getParam()     { return param; }

    private:
        ParamHandle& param;
        juce::Colour accent;
        float shown = 0.0f, dragStart = 0.0f;
        juce::Point<float> dragOrigin;
    };

    /** Un choix (liste ou Oui / Non) relié à un paramètre : clic = menu. */
    class ChoiceBox  : public juce::Component,
                       public Refreshable
    {
    public:
        explicit ChoiceBox (ParamHandle&, bool showLabel = true);

        void refresh() override;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;

    private:
        ParamHandle& param;
        bool showLabel;
        int shown = -1;
    };

    /** Vumètre stéréo vertical (crête avec maintien), de -60 à +6 dB. */
    class LevelMeter  : public juce::Component
    {
    public:
        void push (float peakL, float peakR);
        void paint (juce::Graphics&) override;

    private:
        float level[2] { -100.0f, -100.0f }, hold[2] { -100.0f, -100.0f };
        int holdTicks[2] {};
    };

    /** Réduction de gain (barre qui descend), de 0 à `range` dB. */
    class ReductionMeter  : public juce::Component
    {
    public:
        explicit ReductionMeter (float rangeDb = 24.0f) : range (rangeDb) {}
        void push (float reductionDb);
        void paint (juce::Graphics&) override;
        float getShown() const      { return shown; }

    private:
        float range, shown = 0.0f;
    };

    /** Dessins communs. */
    void drawPanel (juce::Graphics&, juce::Rectangle<int>, const juce::String& title = {});
    float meterY (float db, juce::Rectangle<float> area, float minDb = -60.0f, float maxDb = 6.0f);

    //==============================================================================
    /** La fenêtre d'un effet : en-tête (nom, réglages, contournement), Entrée et Sortie avec vumètres,
        l'affichage de l'effet et ses sections de boutons. */
    class Editor  : public juce::Component,
                    private juce::Timer
    {
    public:
        explicit Editor (EditorHost&);
        ~Editor() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        EditorHost& getHost()                       { return host; }
        juce::Component* getDisplay() const         { return display.get(); }
        Knob* findKnob (const juce::String& id) const;

    private:
        void timerCallback() override;
        void updateBypassButton();

        EditorHost& host;
        std::unique_ptr<juce::Component> presets, display;
        juce::TextButton bypassButton;
        std::unique_ptr<Knob> inputKnob, outputKnob;
        LevelMeter inputMeter, outputMeter;
        juce::OwnedArray<juce::Component> controls;
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> sectionAreas;
        std::vector<Refreshable*> refreshables;
    };

    std::unique_ptr<juce::Component> createEditor (EditorHost&);
}
