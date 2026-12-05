#pragma once

#include "DocArtCommon.h"

//==============================================================================
/** Mesure le niveau de chaque entrée de la carte son (pour les vumètres d'entrée des pistes armées).

    Elle écoute directement la carte son, à côté du moteur audio : elle ne touche jamais au son,
    elle lit seulement le niveau de chaque entrée. */
class InputLevelMonitor  : public juce::AudioIODeviceCallback
{
public:
    explicit InputLevelMonitor (juce::AudioDeviceManager& dm) : deviceManager (dm)
    {
        deviceManager.addAudioCallback (this);
    }

    ~InputLevelMonitor() override
    {
        deviceManager.removeAudioCallback (this);
    }

    /** Niveau crête (0..1) de l'entrée numéro `deviceChannel` de la carte son depuis le dernier appel. */
    float getAndResetPeak (int deviceChannel)
    {
        if (! juce::isPositiveAndBelow (deviceChannel, maxChannels))
            return 0.0f;

        return peaks[(size_t) deviceChannel].exchange (0.0f);
    }

    /** À appeler une seule fois par rafraîchissement de l'écran : relève toutes les entrées d'un coup,
        pour que plusieurs pistes branchées sur la même entrée voient le même niveau. */
    void poll()
    {
        for (int i = 0; i < maxChannels; ++i)
            lastPeaks[(size_t) i] = getAndResetPeak (i);
    }

    /** Le niveau relevé au dernier poll(). */
    float getLastPeak (int deviceChannel) const
    {
        return juce::isPositiveAndBelow (deviceChannel, maxChannels) ? lastPeaks[(size_t) deviceChannel] : 0.0f;
    }

    //==============================================================================
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override
    {
        activeInputs = device != nullptr ? device->getActiveInputChannels() : juce::BigInteger();
    }

    void audioDeviceStopped() override
    {
        activeInputs = {};
    }

    /** Combien de fois la carte son nous a appelés : si ce nombre n'avance plus, la carte son ne tourne pas. */
    juce::uint64 getNumCallbacks() const noexcept    { return numCallbacks.load (std::memory_order_relaxed); }

    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                           float* const* outputs, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        numCallbacks.fetch_add (1, std::memory_order_relaxed);

        // On ne joue rien : sortie à zéro (le moteur audio s'occupe du son)
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputs[ch], numSamples);

        // La n-ième entrée reçue correspond à la n-ième entrée active de la carte son
        int index = 0;

        for (int deviceChannel = 0; deviceChannel < maxChannels && index < numInputs; ++deviceChannel)
        {
            if (! activeInputs[deviceChannel])
                continue;

            if (auto* data = inputs[index++])
            {
                auto range = juce::FloatVectorOperations::findMinAndMax (data, numSamples);
                const float peak = juce::jmax (std::abs (range.getStart()), std::abs (range.getEnd()));
                auto& p = peaks[(size_t) deviceChannel];
                float previous = p.load();

                while (peak > previous && ! p.compare_exchange_weak (previous, peak)) {}
            }
        }
    }

private:
    static constexpr int maxChannels = 64;

    juce::AudioDeviceManager& deviceManager;
    juce::BigInteger activeInputs;
    std::atomic<juce::uint64> numCallbacks { 0 };
    std::array<std::atomic<float>, maxChannels> peaks {};
    std::array<float, maxChannels> lastPeaks {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InputLevelMonitor)
};
