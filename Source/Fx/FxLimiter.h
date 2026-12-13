#pragma once

#include "Fx/FxCore.h"
#include "Loudness.h"

namespace Fx::Dsp
{
    //==============================================================================
    /** Le limiteur à crête réelle (V5 « DOC ART Master », partagé avec « DOC ART Limiteur ») :
        il regarde `lookahead` en avance, 4 fois plus finement que les échantillons (crête réelle), et baisse
        le son juste ce qu'il faut : le plus petit gain demandé sur la fenêtre (file monotone), une remontée
        douce, puis une moyenne glissante sur la fenêtre : le gain est déjà bas quand la crête arrive.
        Rien ne dépasse le plafond (marge interne de 0,1 dB, puis un écrêtage de sécurité qui ne sert jamais). */
    class TruePeakLimiter
    {
    public:
        static int lookaheadFor (double sampleRate, double seconds = 0.002)
        {
            return juce::jmax (8, juce::roundToInt (seconds * sampleRate));
        }

        static int latencyFor (double sampleRate, double seconds = 0.002)
        {
            return Loudness::TruePeakDetector::halfTaps + lookaheadFor (sampleRate, seconds) - 1;
        }

        void prepare (double sr, double lookaheadSeconds = 0.002)
        {
            sampleRate = sr;
            lookahead = lookaheadFor (sr, lookaheadSeconds);
            latency = latencyFor (sr, lookaheadSeconds);
            minValues.assign ((size_t) lookahead + 1, 1.0f);
            minIndexes.assign ((size_t) lookahead + 1, 0);
            averageRing.assign ((size_t) lookahead, 1.0f);

            for (auto& d : delayLines)
                d.assign ((size_t) latency, 0.0f);

            setReleaseSeconds (releaseSeconds);
            reset();
        }

        void reset()
        {
            for (auto& d : detectors)
                d.reset();

            lastInterval[0] = lastInterval[1] = 0.0f;
            minHead = minSize = 0;
            sampleIndex = 0;
            std::fill (averageRing.begin(), averageRing.end(), 1.0f);
            averageSum = (double) lookahead;
            averagePos = 0;
            releasedGain = 1.0f;

            for (auto& d : delayLines)
                std::fill (d.begin(), d.end(), 0.0f);

            delayPos = 0;
            minGainSinceRead = 1.0f;
        }

        void setCeilingDb (float db)
        {
            ceiling = juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 0.0f, db));
            internalCeiling = ceiling * juce::Decibels::decibelsToGain (-0.1f);
        }

        void setReleaseSeconds (double seconds)
        {
            releaseSeconds = juce::jmax (0.001, seconds);
            releaseStep = (float) (1.0 - std::exp (-1.0 / (releaseSeconds * sampleRate)));
        }

        int getLatencySamples() const noexcept      { return latency; }

        /** Un échantillon de chaque canal (1 ou 2) : remplacé par l'échantillon limité d'il y a `latency`. */
        inline void processFrame (float* s, int nc) noexcept
        {
            float peak = 0.0f;

            for (int c = 0; c < nc; ++c)
            {
                const float interval = detectors[c].push (s[c]);
                peak = juce::jmax (peak, interval, lastInterval[c]);
                lastInterval[c] = interval;
            }

            const float required = peak > internalCeiling ? internalCeiling / peak : 1.0f;
            const int capacity = (int) minValues.size();

            while (minSize > 0 && minValues[(size_t) ((minHead + minSize - 1) % capacity)] >= required)
                --minSize;

            const int tail = (minHead + minSize) % capacity;
            minValues[(size_t) tail] = required;
            minIndexes[(size_t) tail] = sampleIndex;
            ++minSize;

            while (minIndexes[(size_t) minHead] <= sampleIndex - lookahead)
            {
                minHead = (minHead + 1) % capacity;
                --minSize;
            }

            ++sampleIndex;
            releasedGain = juce::jmin (minValues[(size_t) minHead], releasedGain + (1.0f - releasedGain) * releaseStep);
            averageSum += (double) releasedGain - (double) averageRing[(size_t) averagePos];
            averageRing[(size_t) averagePos] = releasedGain;
            averagePos = (averagePos + 1) % lookahead;
            const float g = (float) (averageSum / (double) lookahead);
            minGainSinceRead = juce::jmin (minGainSinceRead, g);

            for (int c = 0; c < nc; ++c)
            {
                auto& line = delayLines[c];
                const float delayed = line[(size_t) delayPos];
                line[(size_t) delayPos] = s[c];
                s[c] = juce::jlimit (-ceiling, ceiling, delayed * g);
            }

            delayPos = (delayPos + 1) % latency;
        }

        /** Le plus petit gain appliqué depuis la dernière lecture (1 = rien). */
        float takeMinGain() noexcept
        {
            const float g = minGainSinceRead;
            minGainSinceRead = 1.0f;
            return g;
        }

    private:
        double sampleRate = 44100.0, releaseSeconds = 0.120;
        int lookahead = 88, latency = 95;
        float ceiling = 0.89f, internalCeiling = 0.88f, releaseStep = 0.0f, releasedGain = 1.0f, minGainSinceRead = 1.0f;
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
    };
}
