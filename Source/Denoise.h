#pragma once

#include "DocArtCommon.h"
#include "Theme.h"

//==============================================================================
/** « DOC ART Nettoyage » (V4, étape 3) : enlever le bruit de fond d'une voix, en direct.

    - Réduction de bruit : le son est découpé en 1025 bandes de fréquences (toutes les 12 ms) ; le bruit de
      fond est appris tout seul, en continu (le plus bas niveau de chaque bande sur la dernière seconde et
      demie : souffle, ventilateur, ronflement) ; chaque bande qui ne dépasse pas ce bruit d'assez (« seuil »)
      est baissée, jusqu'à « réduction » dB. Rien à régler pour apprendre le bruit.
    - Porte : entre les phrases, quand la voix passe sous le seuil de la porte, le son est baissé de
      « profondeur » dB (0 = porte éteinte).
    Retard : environ 46 ms, compensé par le studio à la lecture. */
class DenoisePlugin  : public te::Plugin
{
public:
    DenoisePlugin (te::PluginCreationInfo);
    ~DenoisePlugin() override;

    static const char* getPluginName()                      { return "DOC ART Nettoyage"; }
    static const char* xmlTypeName;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getShortName (int) override                { return "Nettoie"; }
    juce::String getSelectableDescription() override        { return getPluginName(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    int getNumOutputChannelsGivenInputs (int numInputChannels) override     { return juce::jmin (juce::jmax (1, numInputChannels), 2); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    double getLatencySeconds() override                     { return (double) fftSize / juce::jmax (1.0, sampleRate); }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    //==============================================================================
    struct Preset
    {
        juce::String name;
        float reduction, sensitivity, gateRange, gateThreshold, gateRelease;
    };

    static std::vector<Preset> getPresets();
    void applyPreset (const Preset&);

    /** Pour la fenêtre : le bruit de fond appris (dB), la réduction en ce moment (dB), la porte ouverte ou non. */
    float getNoiseFloorDb() const           { return noiseFloorDb.load(); }
    float getCurrentReductionDb() const     { return currentReductionDb.load(); }
    bool isGateOpen() const                 { return gateOpen.load(); }

    //==============================================================================
    juce::CachedValue<float> reductionValue, sensitivityValue, gateRangeValue, gateThresholdValue, gateReleaseValue;
    te::AutomatableParameter::Ptr reduction, sensitivity, gateRange, gateThreshold, gateRelease;

    juce::Array<te::AutomatableParameter*> getAllParams() const;

    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, hopSize = fftSize / 4, numBins = fftSize / 2 + 1;

private:
    struct Channel
    {
        std::vector<float> inRing, outRing;
        int pos = 0, hopCount = 0;
    };

    void processFrame (int channel);
    void updateNoiseEstimate();

    double sampleRate = 44100.0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, frame;
    float scale = 1.0f;
    Channel channels[2];
    int numActiveChannels = 0, framesSinceStart = 0, framesAfterReset = 0;

    // Le bruit appris (le plus bas niveau de chaque bande sur ~1,5 s, en 8 morceaux de 16 trames)
    static constexpr int subWindows = 8, subLength = 16;
    std::vector<float> smoothedPower, subMin, noise, gains, framePower, decision, wanted, spectra[2];
    std::vector<std::vector<float>> pastMins;
    int subCount = 0, pastIndex = 0, pastFilled = 0, channelsThisHop = 0;

    // La porte
    float gateEnv = 0.0f, gateGain = 1.0f;
    int gateHold = 0;

    std::atomic<float> noiseFloorDb { -120.0f }, currentReductionDb { 0.0f };
    std::atomic<bool> gateOpen { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DenoisePlugin)
};
