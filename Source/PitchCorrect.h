#pragma once

#include "DocArtCommon.h"
#include "Theme.h"

//==============================================================================
/** « DOC ART Justesse » (V2, étape 2) : la correction de justesse en direct, façon Auto-Tune.

    La hauteur de la voix est mesurée en continu (méthode YIN), puis ramenée vers la note la plus proche
    de la gamme : celle de la session (tonalité choisie en haut de l'écran) ou une gamme choisie à la main.
      - Vitesse : 0 ms = effet robot (la note saute d'un coup), 20 à 50 ms = naturel, 200 ms = très doux.
      - Intensité : 100 % = juste sur la note, 50 % = à mi-chemin.
    Le changement de hauteur se fait en recollant le son au rythme de la voix (une période à la fois),
    ce qui garde le timbre et évite les échos. Retard : environ 20 ms. */
class PitchCorrectPlugin  : public te::Plugin,
                            private juce::Timer
{
public:
    PitchCorrectPlugin (te::PluginCreationInfo);
    ~PitchCorrectPlugin() override;

    static const char* getPluginName()                      { return "DOC ART Justesse"; }
    static const char* xmlTypeName;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getShortName (int) override                { return "Justesse"; }
    juce::String getSelectableDescription() override        { return getPluginName(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    int getNumOutputChannelsGivenInputs (int numInputChannels) override     { return juce::jmin (juce::jmax (1, numInputChannels), 2); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    double getLatencySeconds() override                     { return nominalDelaySeconds; }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    //==============================================================================
    enum Scale { major = 0, minor = 1, chromatic = 2 };

    /** La gamme utilisée en ce moment (celle de la session si « suivre la session »). */
    int getCurrentRoot() const;
    int getCurrentScale() const;
    static juce::String getScaleName (int scale);

    /** La note la plus proche dans la gamme (en demi-tons MIDI, 69 = La 440 Hz). */
    static int nearestNoteInScale (float midi, int root, int scale);

    /** Ce que mesure l'effet en ce moment (pour la fenêtre) : note chantée (MIDI, -1 = pas de note) et correction (demi-tons). */
    float getDetectedMidi() const           { return detectedMidi.load(); }
    float getCorrection() const             { return currentShift.load(); }

    static constexpr double nominalDelaySeconds = 0.020;

    juce::CachedValue<float> speedValue, amountValue, followValue, keyValue, scaleValue;
    te::AutomatableParameter::Ptr speed, amount, follow, key, scale;

    juce::Array<te::AutomatableParameter*> getAllParams() const;

private:
    void timerCallback() override;
    void analyse();
    float readAt (double position) const;

    double sampleRate = 44100.0;

    // Mesure de la hauteur (sur le son ramené à la moitié de la fréquence d'échantillonnage)
    static constexpr int decimatedWindow = 1024, integration = 512, hop = 256;
    std::vector<float> decimated;               // anneau du son pour la mesure
    int decimatedWrite = 0, samplesSinceAnalysis = 0;
    bool decimatePhase = false;
    juce::IIRFilter antiAlias;
    std::vector<float> yinWork, yinDiff;
    float lastPeriods[3] = { 0.0f, 0.0f, 0.0f };
    float periodSamples = 0.0f;                 // période de la voix (à la vraie fréquence), 0 = pas de note
    float targetShift = 0.0f, smoothShift = 0.0f;

    // Changement de hauteur par recollage au rythme de la voix
    static constexpr int bufferSize = 1 << 15;
    std::vector<float> ring;
    juce::int64 writeIndex = 0;
    double readA = 0.0, readB = 0.0;
    bool crossfading = false;
    float fade = 0.0f, fadeStep = 0.0f, ratio = 1.0f;

    std::atomic<int> sessionRoot { 9 }, sessionScale { minor };
    std::atomic<float> detectedMidi { -1.0f }, currentShift { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PitchCorrectPlugin)
};
