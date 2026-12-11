#pragma once

#include "DocArtCommon.h"
#include "Theme.h"

//==============================================================================
/** « DOC ART Voix » (V2, étape 1) : la chaîne voix en un seul effet.

    Dans l'ordre : coupe-bas, égaliseur (boue, présence, air), de-esser (réduit les « s » trop forts
    seulement quand ils dépassent, quel que soit le volume de la voix), compresseur (seuil, ratio,
    attaque, relâchement, gain automatique), saturation (chaleur) et volume de sortie.
    Des réglages tout prêts : Lead afro, Lead douce, Rap, Chœurs, Ad-libs, Neutre. */
class VoiceChainPlugin  : public te::Plugin
{
public:
    VoiceChainPlugin (te::PluginCreationInfo);
    ~VoiceChainPlugin() override;

    static const char* getPluginName()                      { return "DOC ART Voix"; }
    static const char* xmlTypeName;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getShortName (int) override                { return "Voix"; }
    juce::String getSelectableDescription() override        { return getPluginName(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    int getNumOutputChannelsGivenInputs (int numInputChannels) override     { return juce::jmin (juce::jmax (1, numInputChannels), 2); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    //==============================================================================
    /** Un réglage tout prêt. */
    struct Preset
    {
        juce::String name;
        float lowCut, mud, presence, air, deEssFreq, deEssAmount, threshold, ratio, attack, release, saturation, output;
    };

    static std::vector<Preset> getPresets();
    void applyPreset (const Preset&);

    /** Réduction de gain en ce moment (dB, positive), pour les vumètres de la fenêtre. */
    float getDeEssReduction() const         { return deEssReduction.load(); }
    float getCompReduction() const          { return compReduction.load(); }

    //==============================================================================
    juce::CachedValue<float> lowCutValue, mudValue, presenceValue, airValue, deEssFreqValue, deEssAmountValue,
                             thresholdValue, ratioValue, attackValue, releaseValue, saturationValue, outputValue;

    te::AutomatableParameter::Ptr lowCut, mud, presence, air, deEssFreq, deEssAmount,
                                  threshold, ratio, attack, release, saturation, output;

    juce::Array<te::AutomatableParameter*> getAllParams() const;

private:
    void updateCoefficients (bool force);

    double sampleRate = 44100.0;
    float lastLowCut = -1.0f, lastMud = -100.0f, lastPresence = -100.0f, lastAir = -100.0f, lastDeEssFreq = -1.0f;

    juce::IIRFilter hpf[2], mudEq[2], presenceEq[2], airEq[2];
    juce::dsp::LinkwitzRileyFilter<float> sibilantSplit;    // sépare la voix et les aigus (« s ») sans déphasage entre les deux
    float envHigh = 0.0f, envLow = 0.0f, deEssGain = 1.0f, compGr = 0.0f, compDetector = 0.0f;
    std::atomic<float> deEssReduction { 0.0f }, compReduction { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceChainPlugin)
};
