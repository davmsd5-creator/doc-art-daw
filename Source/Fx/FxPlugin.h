#pragma once

#include "DocArtCommon.h"
#include "Fx/FxCore.h"

//==============================================================================
/** Un effet DOC ART dans le studio : chaque paramètre du descripteur devient un paramètre automatisable
    du moteur (enregistré dans le projet), plus un gain d'Entrée et de Sortie avec vumètres. Le
    contournement est celui de la console (l'effet éteint), les réglages ceux de « Mes réglages ». */
class NativePlugin  : public te::Plugin,
                      public Fx::EditorHost,
                      private juce::Timer
{
public:
    NativePlugin (te::PluginCreationInfo, const Fx::Descriptor&);
    ~NativePlugin() override;

    juce::String getName() const override                   { return descriptor.name; }
    juce::String getPluginType() override                   { return descriptor.xmlType; }
    juce::String getShortName (int) override                { return descriptor.shortName; }
    juce::String getSelectableDescription() override        { return descriptor.name; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    int getNumOutputChannelsGivenInputs (int numInputChannels) override     { return juce::jmin (juce::jmax (1, numInputChannels), 2); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override;
    double getLatencySeconds() override;
    double getTailLength() const override;
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    // Fx::EditorHost
    const Fx::Descriptor& getDescriptor() const override    { return descriptor; }
    Fx::ParamHandle* getParam (const juce::String& id) override;
    Fx::Meters& getMeters() override                        { return meters; }
    Fx::SampleFifo* getAnalyzer() override                  { return analyzer.get(); }
    bool isBypassed() const override;
    void setBypassed (bool) override;
    std::unique_ptr<juce::Component> createPresetBar() override;
    double getSampleRate() const override                   { return sampleRate; }
    double getBpm() const override                          { return bpm.load(); }

    /** Les réglages d'usine (dans l'ordre du descripteur). */
    void applyFactoryPreset (int index);

    te::AutomatableParameter* getParameterById (const juce::String& id) const;

    /** Le nom sous lequel un paramètre est enregistré dans le projet (« fx_<id> »). */
    static juce::Identifier propertyFor (const Fx::ParamSpec&);
    static bool isLegacyProperty (const juce::String& id);
    float getValue (const juce::String& id) const;
    void setValue (const juce::String& id, float value);

    /** Le sidechain externe (effets qui l'acceptent) : les pistes possibles, celle choisie (vide : interne). */
    juce::StringArray getSidechainChoices();
    juce::String getSidechainTrackName();
    void setSidechainTrack (const juce::String& choice);   // un nom de getSidechainChoices(), ou vide : interne
    bool isSidechainConnected() const                       { return sidechainLive.load(); }

    /** Des réglages de la fenêtre, gardés dans le projet sans passer par Annuler (A/B, épingle...). */
    juce::var getWindowProperty (const juce::String& key) const;
    void setWindowProperty (const juce::String& key, const juce::var&);

    /** La valeur de tous les paramètres (sans Entrée / Sortie), et leur remise (un seul pas d'Annuler). */
    juce::String captureState() const;
    void restoreState (const juce::String&, const juce::String& undoName);

private:
    struct Handle;

    void timerCallback() override;

    const Fx::Descriptor& descriptor;
    std::vector<const Fx::ParamSpec*> specs;                        // ceux du descripteur, puis Entrée et Sortie
    std::vector<std::unique_ptr<juce::CachedValue<float>>> values;
    std::vector<te::AutomatableParameter::Ptr> params;
    std::vector<std::unique_ptr<Handle>> handles;
    std::vector<float> current;
    std::vector<Fx::ParamSmoother> smoothers;   // un par paramètre : les réglages glissent sans clic (étape 9)

    std::unique_ptr<Fx::Processor> processor;
    std::unique_ptr<Fx::SampleFifo> analyzer;
    Fx::Meters meters;
    double sampleRate = 44100.0;
    float inGain = 1.0f, outGain = 1.0f;
    std::atomic<double> bpm { 120.0 };
    std::atomic<bool> sidechainLive { false };
    int reportedLatency = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NativePlugin)
};

//==============================================================================
/** Déclare le type d'un effet DOC ART pour le moteur (xmlTypeName + constructeur). */
#define DOCART_NATIVE_PLUGIN(ClassName, descriptorFunction)                                     \
    class ClassName  : public NativePlugin                                                      \
    {                                                                                           \
    public:                                                                                     \
        static const char* xmlTypeName;                                                         \
        explicit ClassName (te::PluginCreationInfo info) : NativePlugin (info, descriptorFunction()) {}   \
    };

namespace Fx
{
    /** Les effets DOC ART de la V6 : pour les enregistrer dans le moteur et les ranger dans les menus. */
    struct NativeEffect
    {
        juce::String xmlType, displayName, category;
    };

    std::vector<NativeEffect> getNativeEffects();
    void registerNativePlugins (te::Engine&);
    const Descriptor* findDescriptor (const juce::String& xmlType);
}
