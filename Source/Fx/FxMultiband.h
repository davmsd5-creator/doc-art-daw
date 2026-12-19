#pragma once

#include "Fx/FxDsp.h"
#include <complex>

//==============================================================================
/** Ce que partagent les effets de la famille Multibande (phase 7) : le partage du son en bandes
    (Linkwitz-Riley 4e ordre + passe-tout de compensation : la somme des bandes ne change pas le niveau,
    à aucune fréquence), et le calcul de la courbe affichée, faite avec les mêmes filtres que le son. */
namespace Fx::Mb
{
    constexpr int maxBands = 6;
    constexpr double displaySampleRate = 48000.0;

    /** Range les fréquences de séparation (croissantes, au moins 1/3 d'octave d'écart, entre 20 Hz et 18 kHz). */
    inline void sanitize (const float* in, int numCrossovers, float* out)
    {
        constexpr float minRatio = 1.26f;

        for (int k = 0; k < numCrossovers; ++k)
            out[k] = juce::jlimit (25.0f, 18000.0f, in[k]);

        for (int k = 1; k < numCrossovers; ++k)
            out[k] = juce::jmax (out[k], out[k - 1] * minRatio);

        for (int k = numCrossovers - 1; --k >= 0;)
            out[k] = juce::jmin (out[k], out[k + 1] / minRatio);
    }

    //==============================================================================
    /** Le partage en bandes, jusqu'à 6, stéréo. */
    class Crossover
    {
    public:
        void prepare (double sampleRate)
        {
            sr = sampleRate;
            std::fill (std::begin (designed), std::end (designed), -1.0f);
            designedBands = -1;
            reset();
        }

        void reset() noexcept
        {
            for (int k = 0; k < maxBands - 1; ++k)
            {
                lp[k][0].reset(); lp[k][1].reset();
                hp[k][0].reset(); hp[k][1].reset();

                for (auto& a : ap[k])
                    a.reset();
            }
        }

        /** `xs` : les numBands - 1 fréquences de séparation (rangées ici). */
        void set (const float* xs, int bands)
        {
            bands = juce::jlimit (1, maxBands, bands);
            float f[maxBands] {};
            sanitize (xs, bands - 1, f);
            bool changed = bands != designedBands;

            for (int k = 0; k < bands - 1; ++k)
                changed = changed || std::abs (f[k] - designed[k]) > 0.01f;

            if (! changed)
                return;

            if (bands != designedBands)
                reset();

            numBands = designedBands = bands;

            for (int k = 0; k < bands - 1; ++k)
            {
                designed[k] = f[k];
                lp[k][0].c = lp[k][1].c = Dsp::lowPass (sr, f[k], butterQ);
                hp[k][0].c = hp[k][1].c = Dsp::highPass (sr, f[k], butterQ);

                for (int j = 0; j < maxBands - 1; ++j)
                    ap[k][j].c = Dsp::allPass (sr, j < bands - 1 ? f[j] : 1000.0f, butterQ);
            }
        }

        int getNumBands() const noexcept    { return numBands; }

        /** Un échantillon d'un canal : `out` reçoit les numBands bandes (leur somme = le son, phase tournée). */
        inline void process (float x, int ch, float* out) noexcept
        {
            float rest = x;

            for (int k = 0; k < numBands - 1; ++k)
            {
                float low = lp[k][1].process (lp[k][0].process (rest, ch), ch);
                rest = hp[k][1].process (hp[k][0].process (rest, ch), ch);

                // Les passe-tout des séparations plus hautes : la bande garde la même phase que les autres
                for (int j = k + 1; j < numBands - 1; ++j)
                    low = ap[k][j].process (low, ch);

                out[k] = low;
            }

            out[numBands - 1] = rest;
        }

    private:
        static constexpr double butterQ = 0.7071067811865476;
        double sr = 44100.0;
        int numBands = 1, designedBands = -1;
        float designed[maxBands] {};
        Dsp::Biquad lp[maxBands - 1][2], hp[maxBands - 1][2];
        Dsp::Biquad ap[maxBands - 1][maxBands - 1];
    };

    //==============================================================================
    /** La réponse complexe d'un filtre du 2e ordre. */
    inline std::complex<double> response (const Dsp::Coeffs& c, double f, double sr)
    {
        const double w = 2.0 * Dsp::pi * f / sr;
        const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
        return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
    }

    /** Le niveau (dB) de la somme des bandes, chacune multipliée par son gain (linéaire), à la fréquence f :
        exactement ce que fait Crossover + les gains de bande. */
    inline float sumResponseDb (const float* xs, int bands, const float* gainsLin, double f, double sr = displaySampleRate)
    {
        bands = juce::jlimit (1, maxBands, bands);
        float x[maxBands] {};
        sanitize (xs, bands - 1, x);
        constexpr double q = 0.7071067811865476;
        std::complex<double> sum = 0.0, path = 1.0;

        for (int k = 0; k < bands - 1; ++k)
        {
            const auto l = response (Dsp::lowPass (sr, x[k], q), f, sr), h = response (Dsp::highPass (sr, x[k], q), f, sr);
            std::complex<double> band = path * l * l;

            for (int j = k + 1; j < bands - 1; ++j)
                band *= response (Dsp::allPass (sr, x[j], q), f, sr);

            sum += band * (double) gainsLin[k];
            path *= h * h;
        }

        sum += path * (double) gainsLin[bands - 1];
        return (float) (20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (sum))));
    }

    //==============================================================================
    /** Le gain d'une bande qui suit le son : détecteur crête (stéréo lié), puis gain lissé (attaque / relâchement). */
    struct BandFollower
    {
        float env = 0.0f, gainDb = 0.0f;

        void reset() noexcept       { env = 0.0f; gainDb = 0.0f; }

        inline float detect (float absValue, float detectorRelease) noexcept
        {
            env = absValue > env ? absValue : absValue + (env - absValue) * detectorRelease;
            return gainToDb (env + 1.0e-12f);
        }

        /** `followsRise` : le gain bouge avec l'attaque quand le son monte (compresseur : il baisse ; expanseur : il remonte). */
        inline float smooth (float target, float attackCoef, float releaseCoef, bool compressor) noexcept
        {
            const bool attackPhase = compressor ? target < gainDb : target > gainDb;
            gainDb = target + (gainDb - target) * (attackPhase ? attackCoef : releaseCoef);
            return gainDb;
        }
    };

    /** Le dépassement du seuil avec un genou doux (dB). */
    inline float overKnee (float overDb, float knee) noexcept
    {
        if (knee <= 0.01f)
            return juce::jmax (0.0f, overDb);

        if (overDb <= -knee * 0.5f)    return 0.0f;
        if (overDb >= knee * 0.5f)     return overDb;

        const float t = overDb + knee * 0.5f;
        return t * t / (2.0f * knee);
    }

    /** Les identifiants des réglages de bande : « b1thr », « b2gain »... */
    inline juce::String bandId (int band, const juce::String& suffix)     { return "b" + juce::String (band + 1) + suffix; }
}
