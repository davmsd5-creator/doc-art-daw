#pragma once

#include "Fx/FxRack.h"
#include "Fx/FxEqCommon.h"

//==============================================================================
/** Les écrans de la famille Égaliseurs (phase 8), posés dans la fenêtre commune :
      - CurveScreen : la courbe (calculée avec les mêmes filtres que le son), les poignées des bandes à glisser,
        et, si l'effet le veut, l'analyseur de spectre avant / après avec les fréquences repérées ;
      - GraphicScreen : les 31 curseurs de l'EQ 31 bandes, avec la vraie courbe par-dessus. */
namespace Fx::Eq
{
    /** Une poignée sur l'écran. */
    struct Node
    {
        juce::String label;                     // court : « 1 », « GRAVES »...
        juce::String freqId, gainId, qId, onId; // gainId vide : la poignée suit la courbe et ne règle que la fréquence
        std::vector<float> freqChoices;         // la fréquence est un choix : la fréquence de chaque choix
        int band = -1;                          // la page de réglages qu'elle ouvre (-1 : aucune)
        bool gainOnCurve = false;               // la poignée est posée sur la courbe ; glisser haut / bas règle gainId
        bool invertGain = false;                // glisser vers le haut baisse le réglage (une poignée qui creuse)
        juce::Colour colour { 0xffd4af37 };
    };

    struct ScreenSpec
    {
        std::vector<Node> nodes;
        float rangeDb = 18.0f;                  // l'échelle de la courbe : ± rangeDb
        std::function<float (const float* params, const float* live, double f)> response;
        std::function<bool (const float* params)> moves;   // vrai : une courbe « en ce moment » en plus de la courbe au repos
        bool spectrum = false;                  // l'analyseur : la file reçoit des paires (avant, après)
        juce::String analyzerId;                // 0 arrêt, 1 après, 2 avant, 3 avant et après
        juce::String hint;                      // la phrase d'aide en bas de l'écran
    };

    //==============================================================================
    class CurveScreen  : public Rack::Screen
    {
    public:
        CurveScreen (EditorHost&, ScreenSpec);
        ~CurveScreen() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void tick() override;
        bool action (const juce::String&) override;
        juce::String state (const juce::String&) override;

        /** La courbe (dB) : au repos (réglages seuls) ou en ce moment (avec ce que l'effet envoie : bandes dynamiques...). */
        float responseAt (double f, bool now) const;

        /** Les fréquences repérées en ce moment (analyseur). */
        const std::vector<Peak>& getPeaks() const noexcept      { return peaks; }

    protected:
        // Pour l'EQ Pro D 4
        virtual void paintOverlay (juce::Graphics&) {}
        virtual bool overlayMouseDown (const juce::MouseEvent&)     { return false; }
        virtual void addNodeMenuItems (int /*node*/, juce::PopupMenu&) {}
        virtual void doubleClickEmpty (double /*freq*/, float /*db*/) {}
        virtual void resonanceClicked (const Peak&) {}
        virtual void receivedBefore (const float* /*mono*/, int /*n*/) {}

        float value (const juce::String& id) const;
        void setParam (const juce::String& id, float v);
        void gather (std::vector<float>&) const;
        int analyzerMode() const;

        double freqAt (float x) const;
        float xFor (double f) const;
        float yFor (float db) const;
        float dbAt (float y) const;
        double nodeFreq (int k) const;
        juce::Point<float> nodePos (int k) const;
        /** Les étiquettes des poignées, placées sans se chevaucher (au-dessus, sinon dessous, sinon à côté). */
        std::vector<juce::Rectangle<float>> labelRects() const;
        bool nodeOn (int k) const;
        int nodeAt (juce::Point<float>) const;
        const CompPro::ThemeColours& colours() const;

        EditorHost& host;
        ScreenSpec spec;
        juce::Rectangle<float> plot;
        std::array<float, 8> live {};
        std::vector<Peak> peaks;
        std::vector<std::pair<juce::Rectangle<float>, Peak>> peakMarks;
        int dragging = -1, hover = -1;
        float dragGainStart = 0.0f, dragFreqStart = 0.0f;
        juce::Point<float> dragOrigin;

    private:
        void pullAnalyzer();
        void paintGrid (juce::Graphics&);
        void paintSpectrum (juce::Graphics&);
        void paintCurves (juce::Graphics&);
        void paintNodes (juce::Graphics&);
        void paintPeaks (juce::Graphics&);
        void showNodeMenu (int k);

        static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
        juce::dsp::FFT fft { fftOrder };
        std::vector<float> preRing, postRing, work, window;
        std::vector<float> preShown, postShown;     // dB par raie, retombée lente
        std::vector<double> gridPower;              // puissance moyenne lente (repérage)
        int ringPos = 0, sinceFft = 0, peakTicks = 0;
        bool haveSpectrum = false;
    };

    //==============================================================================
    /** L'EQ 31 bandes : un curseur par bande (glisser = régler, glisser en travers = dessiner la courbe,
        double-clic = 0 dB, molette = ± 0,5 dB, Maj = fin, clic droit = menu). */
    class GraphicScreen  : public Rack::Screen
    {
    public:
        GraphicScreen (EditorHost&, juce::StringArray gainIds, std::vector<float> freqs, juce::String rangeId,
                       std::function<float (const float* params, double f)> response);

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        bool action (const juce::String&) override;
        juce::String state (const juce::String&) override;

    private:
        float value (const juce::String& id) const;
        int columnAt (float x) const;
        float gainForY (float y) const;
        float yForGain (float db) const;
        float maxGain() const;
        void setGain (int k, float db, bool gestureEnd);
        void resetAll (bool invert);

        EditorHost& host;
        juce::StringArray ids;
        std::vector<float> freqs;
        juce::String rangeId;
        std::function<float (const float*, double)> response;
        juce::Rectangle<float> area, labels;
        std::vector<int> touched;
        int lastColumn = -1, hover = -1, fineColumn = -1;
        float fineStart = 0.0f;
        bool painting = false;
    };
}
