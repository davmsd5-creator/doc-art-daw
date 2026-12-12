#pragma once

#include "DocArtCommon.h"

//==============================================================================
/** Le changement de hauteur et de durée « période par période » (méthode PSOLA), partagé par Accorder (V3)
    et Aligner (V4) : on pose des repères sur chaque période de la voix, puis on recolle des grains de deux
    périodes (fenêtre de Hann) à de nouvelles places. Plus serrés : plus aigu ; choisis plus loin ou plus tôt
    dans la prise : la voix avance ou recule, sans changer de hauteur. Le timbre de la voix est gardé. */
namespace Psola
{
    struct Mark
    {
        int pos;
        bool voiced;
    };

    struct Grain
    {
        double at;          // où le grain est posé dans la sortie
        int mark;           // le centre du grain dans l'entrée
        int halfLength;
    };

    /** Lissage sans retard et de longueur finie : deux moyennes glissantes centrées de ±halfWidth.
        Au-delà de ±2 halfWidth d'un changement, la valeur reste exactement la même. */
    inline void boxSmooth (std::vector<float>& v, int halfWidth)
    {
        if (halfWidth < 1 || v.size() < 2)
            return;

        const int n = (int) v.size();
        std::vector<double> sums ((size_t) n + 1, 0.0);

        for (int pass = 0; pass < 2; ++pass)
        {
            for (int i = 0; i < n; ++i)
                sums[(size_t) i + 1] = sums[(size_t) i] + (double) v[(size_t) i];

            for (int i = 0; i < n; ++i)
            {
                const int lo = juce::jmax (0, i - halfWidth), hi = juce::jmin (n - 1, i + halfWidth);
                const double s = sums[(size_t) hi + 1] - sums[(size_t) lo];
                v[(size_t) i] = s == 0.0 ? 0.0f : (float) (s / (double) (hi - lo + 1));
            }
        }
    }

    /** La fondamentale (toutes les voies mélangées, filtre aller-retour à 1200 Hz) : les repères se posent sur ses pics. */
    inline std::vector<float> lowpassForMarks (const juce::AudioBuffer<float>& in, double sr)
    {
        const int n = in.getNumSamples();
        std::vector<float> lowpassed ((size_t) n, 0.0f);

        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            for (int i = 0; i < n; ++i)
                lowpassed[(size_t) i] += in.getSample (ch, i);

        juce::IIRFilter f1, f2;
        const auto c = juce::IIRCoefficients::makeLowPass (sr, 1200.0, 0.707);
        f1.setCoefficients (c);
        f2.setCoefficients (c);

        for (auto& v : lowpassed)
            v = f1.processSingleSampleRaw (v);

        for (size_t i = lowpassed.size(); i-- > 0;)
            lowpassed[i] = f2.processSingleSampleRaw (lowpassed[i]);

        return lowpassed;
    }

    /** Les repères de la voix (un par période, sur le pic de la fondamentale) ; toutes les 10 ms hors de la voix.
        `period` : la période en échantillons à chaque échantillon (0 = pas de voix). */
    inline std::vector<Mark> findMarks (const std::vector<float>& lowpassed, const std::vector<float>& period, int a0, int a1, int unvoicedStep)
    {
        std::vector<Mark> marks;

        auto argmax = [&lowpassed] (int lo, int hi)
        {
            int best = lo;

            for (int k = lo + 1; k < hi; ++k)
                if (lowpassed[(size_t) k] > lowpassed[(size_t) best])
                    best = k;

            return best;
        };

        int i = a0;

        while (i < a1)
        {
            if (period[(size_t) i] <= 0.0f)
            {
                marks.push_back ({ i, false });
                int next = juce::jmin (a1, i + unvoicedStep);

                for (int k = i + 1; k < next; ++k)
                {
                    if (period[(size_t) k] > 0.0f)
                    {
                        next = k;
                        break;
                    }
                }

                i = next;
                continue;
            }

            float lastPeriod = juce::jmax (16.0f, period[(size_t) i]);
            int m = argmax (i, juce::jmin (a1, i + (int) lastPeriod));
            marks.push_back ({ m, true });
            int resume = a1;

            for (;;)
            {
                const float p = period[(size_t) m];

                if (p <= 0.0f)
                {
                    resume = m + juce::roundToInt (lastPeriod);
                    break;
                }

                lastPeriod = p;
                const int predicted = m + juce::roundToInt (p);

                if (predicted >= a1)
                {
                    resume = a1;
                    break;
                }

                if (period[(size_t) predicted] <= 0.0f)
                {
                    resume = predicted;
                    break;
                }

                const int quarter = juce::jmax (1, juce::roundToInt (0.25f * p));
                const int next = argmax (juce::jmax (m + quarter, predicted - quarter), juce::jmin (a1, predicted + quarter + 1));
                marks.push_back ({ next, true });
                m = next;
            }

            i = juce::jmax (resume, m + 1);
        }

        return marks;
    }

    /** Pose les grains entre r0 et r1 (poids normalisés), puis fond avec l'original sur `crossfade` échantillons
        à chaque bout. Le reste de `out` n'est pas touché. */
    inline void overlapAdd (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, const std::vector<Grain>& plan,
                            int r0, int r1, int crossfade)
    {
        const int numSamples = in.getNumSamples();
        const int len = r1 - r0;

        if (len <= 0)
            return;

        std::vector<float> acc ((size_t) len), weight ((size_t) len);

        for (int ch = 0; ch < in.getNumChannels(); ++ch)
        {
            const float* x = in.getReadPointer (ch);
            std::fill (acc.begin(), acc.end(), 0.0f);
            std::fill (weight.begin(), weight.end(), 0.0f);

            for (auto& g : plan)
            {
                const int nLo = juce::jmax (r0, (int) std::ceil (g.at - g.halfLength));
                const int nHi = juce::jmin (r1 - 1, (int) std::floor (g.at + g.halfLength));
                const double scale = juce::MathConstants<double>::pi / (double) g.halfLength;

                for (int n = nLo; n <= nHi; ++n)
                {
                    const double d = (double) n - g.at;
                    const float w = 0.5f * (1.0f + (float) std::cos (d * scale));
                    const double src = (double) g.mark + d;
                    const int s0 = (int) std::floor (src);
                    const float fr = (float) (src - (double) s0);
                    const float v0 = (s0 >= 0 && s0 < numSamples) ? x[s0] : 0.0f;
                    const float v1 = (fr > 0.0f && s0 + 1 >= 0 && s0 + 1 < numSamples) ? x[s0 + 1] : 0.0f;
                    acc[(size_t) (n - r0)] += w * (v0 + (v1 - v0) * fr);
                    weight[(size_t) (n - r0)] += w;
                }
            }

            float* y = out.getWritePointer (ch);

            for (int n = r0; n < r1; ++n)
            {
                const auto k = (size_t) (n - r0);
                const float wet = weight[k] > 0.0f ? acc[k] / juce::jmax (0.5f, weight[k]) : x[n];
                const float fade = crossfade > 0 ? juce::jlimit (0.0f, 1.0f, (float) juce::jmin (n - r0, r1 - 1 - n) / (float) crossfade) : 1.0f;
                y[n] = x[n] + (wet - x[n]) * fade;
            }
        }
    }

    /** La période de la voix (en échantillons) à chaque échantillon d'un passage, à partir des hauteurs mesurées
        toutes les `frameSeconds` (midi < 0 = pas de voix) ; le passage commence `startSeconds` après le début des mesures. */
    inline std::vector<float> periodTrack (const std::vector<float>& midiPerFrame, double frameSeconds, double startSeconds,
                                           int numSamples, double sr)
    {
        std::vector<float> period ((size_t) numSamples, 0.0f);
        const int numFrames = (int) midiPerFrame.size();

        for (int i = 0; i < numSamples; ++i)
        {
            const int k = (int) std::floor ((startSeconds + (double) i / sr) / frameSeconds + 0.5);

            if (k >= 0 && k < numFrames && midiPerFrame[(size_t) k] >= 0.0f)
                period[(size_t) i] = (float) (sr / (440.0 * std::pow (2.0, (midiPerFrame[(size_t) k] - 69.0) / 12.0)));
        }

        return period;
    }
}
