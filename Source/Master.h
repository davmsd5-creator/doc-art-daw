#pragma once

#include "DocArtCommon.h"
#include "Theme.h"
#include "Loudness.h"

//==============================================================================
/** Le traitement de « DOC ART Master » (V5, étape 3), sans le moteur audio : utilisé par l'effet pendant
    la lecture, et tel quel par « Préparer le master pour le streaming » pour essayer des réglages hors ligne.

    Dans l'ordre :
      1. Gain : le volume qui entre (c'est lui qui fait monter le morceau vers -14 LUFS) ;
      2. Ton : coupe-bas (les infra-basses qu'on n'entend pas mais qui mangent la place), grave (plateau
         à 100 Hz) et air (plateau à 10 kHz), en douceur (±4 dB) ;
      3. Colle : un compresseur lent (attaque 30 ms, relâchement 250 ms) qui soude la voix et le beat ;
      4. Limiteur à crête réelle : il regarde 2 ms en avance, 4 fois plus finement que les échantillons,
         et baisse le son juste ce qu'il faut pour que rien ne dépasse le plafond (-1 dBTP par défaut).
    Retard : environ 2 ms (compensé par le studio). */
class MasterDsp
{
public:
    struct Settings
    {
        float gainDb = 0.0f, lowCutHz = 25.0f, bassDb = 0.0f, airDb = 0.0f, glue = 0.25f, ceilingDb = -1.0f;

        bool operator== (const Settings& o) const
        {
            return gainDb == o.gainDb && lowCutHz == o.lowCutHz && bassDb == o.bassDb && airDb == o.airDb
                && glue == o.glue && ceilingDb == o.ceilingDb;
        }
    };

    void prepare (double sampleRate);
    void reset();
    void setSettings (const Settings&);
    const Settings& getSettings() const     { return settings; }

    /** Traite 1 ou 2 canaux, sur place. */
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    int getLatencySamples() const noexcept  { return latency; }
    static int latencyFor (double sampleRate);

    float getCompressionDb() const noexcept { return compressionDb.load(); }    // baisse de la colle en ce moment (dB)
    float getLimitingDb() const noexcept    { return limitingDb.load(); }       // baisse du limiteur en ce moment (dB)
    float getMaxLimitingDb() const noexcept { return maxLimitingDb.load(); }    // la plus forte baisse depuis le début

    /** Tout un son d'un coup, retard retiré (le résultat est calé sur l'entrée). */
    static juce::AudioBuffer<float> renderOffline (const juce::AudioBuffer<float>&, double sampleRate, const Settings&,
                                                   float* maxLimitingDb = nullptr);

private:
    struct Biquad
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1[2] {}, z2[2] {};

        inline float process (float x, int ch) noexcept
        {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return (float) y;
        }

        void reset()    { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
    };

    void updateFilters();

    double sampleRate = 44100.0;
    Settings settings;
    Biquad lowCut, bass, air;
    float gainLin = 1.0f, targetGainLin = 1.0f, gainSmoothing = 0.999f;

    // La colle
    float compGrDb = 0.0f, compAttack = 0.0f, compRelease = 0.0f, compThreshold = -9.0f, compRatio = 1.5f;

    // Le limiteur
    int lookahead = 88, latency = 95;
    float ceilingLin = 0.89f, internalCeiling = 0.88f, releaseStep = 0.0f, releasedGain = 1.0f;
    Loudness::TruePeakDetector detectors[2];
    float lastInterval[2] {};
    std::vector<float> minValues;
    std::vector<juce::int64> minIndexes;
    int minHead = 0, minSize = 0;
    juce::int64 sampleIndex = 0;
    std::vector<float> averageRing;
    double averageSum = 0.0;
    int averagePos = 0;
    std::vector<float> delayLines[2];
    int delayPos = 0;

    std::atomic<float> compressionDb { 0.0f }, limitingDb { 0.0f }, maxLimitingDb { 0.0f };
};

//==============================================================================
/** « DOC ART Master » : l'effet du Master (console, case d'effet du Master > Effets intégrés). */
class MasterPlugin  : public te::Plugin
{
public:
    MasterPlugin (te::PluginCreationInfo);
    ~MasterPlugin() override;

    static const char* getPluginName()                      { return "DOC ART Master"; }
    static const char* xmlTypeName;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getShortName (int) override                { return "Master"; }
    juce::String getSelectableDescription() override        { return getPluginName(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override;
    void reset() override;
    int getNumOutputChannelsGivenInputs (int numInputChannels) override     { return juce::jmin (juce::jmax (1, numInputChannels), 2); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    double getLatencySeconds() override                     { return MasterDsp::latencyFor (sampleRate) / juce::jmax (1.0, sampleRate); }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;
    std::unique_ptr<EditorComponent> createEditor() override;

    //==============================================================================
    struct Preset
    {
        juce::String name;
        float lowCutHz, bassDb, airDb, gluePercent, ceilingDb;      // le gain n'est pas touché
    };

    static std::vector<Preset> getPresets();
    void applyPreset (const Preset&);

    /** Les réglages actuels, pour le traitement hors ligne. */
    MasterDsp::Settings getSettings() const;

    // Les vumètres (lus par la fenêtre)
    float getMomentaryLufs() const          { return meter.getMomentary(); }
    float getShortTermLufs() const          { return meter.getShortTerm(); }
    float getIntegratedLufs() const         { return meter.getIntegrated(); }
    float getTruePeakDb() const             { return truePeakDb.load(); }
    float getCompressionDb() const          { return dsp.getCompressionDb(); }
    float getLimitingDb() const             { return dsp.getLimitingDb(); }
    void requestMeterReset()                { meterResetRequested = true; }

    //==============================================================================
    juce::CachedValue<float> gainValue, lowCutValue, bassValue, airValue, glueValue, ceilingValue;
    te::AutomatableParameter::Ptr gain, lowCutFreq, bass, air, glue, ceiling;

    juce::Array<te::AutomatableParameter*> getAllParams() const;

private:
    double sampleRate = 44100.0;
    MasterDsp dsp;
    Loudness::Meter meter;
    Loudness::TruePeakDetector outputPeak[2];
    std::atomic<float> truePeakDb { -100.0f };
    std::atomic<bool> meterResetRequested { false };
    float peakHold = 0.0f;
    int peakHoldSamples = 0;
    bool wasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterPlugin)
};

//==============================================================================
/** « DOC ART Master » sur le Master de la session (le premier trouvé), ou nullptr. */
inline MasterPlugin* findMasterPlugin (te::Edit& edit)
{
    for (auto p : edit.getMasterPluginList())
        if (auto m = dynamic_cast<MasterPlugin*> (p))
            return m;

    return nullptr;
}

/** Vrai si « DOC ART Master » est sur le Master et allumé : c'est lui qui règle le volume final. */
inline bool hasActiveMasterPlugin (te::Edit& edit)
{
    auto m = findMasterPlugin (edit);
    return m != nullptr && m->isEnabled();
}
