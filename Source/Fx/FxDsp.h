#pragma once

#include "Fx/FxCore.h"
#include <complex>

//==============================================================================
/** Les briques de traitement partagées par les effets DOC ART (filtres, enveloppes, lignes de retard). */
namespace Fx::Dsp
{
    constexpr double pi = juce::MathConstants<double>::pi;

    //==============================================================================
    /** Coefficients d'un filtre du 2e ordre (a0 = 1). */
    struct Coeffs
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

        /** Gain (linéaire) à cette fréquence. */
        double magnitude (double freq, double sampleRate) const noexcept
        {
            const double w = 2.0 * pi * freq / sampleRate;
            const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
            return std::abs ((b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2));
        }

        bool isIdentity() const noexcept
        {
            return b0 == 1.0 && b1 == 0.0 && b2 == 0.0 && a1 == 0.0 && a2 == 0.0;
        }
    };

    inline double clampFreq (double f, double sr)    { return juce::jlimit (5.0, 0.49 * sr, f); }

    /** Les recettes classiques (Robert Bristow-Johnson), fréquence pré-déformée par la transformée bilinéaire. */
    inline Coeffs peak (double sr, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * pi * clampFreq (f, sr) / sr;
        const double alpha = std::sin (w) / (2.0 * juce::jmax (0.05, q)), c = std::cos (w);
        const double a0 = 1.0 + alpha / A;
        return { (1.0 + alpha * A) / a0, -2.0 * c / a0, (1.0 - alpha * A) / a0, -2.0 * c / a0, (1.0 - alpha / A) / a0 };
    }

    inline Coeffs shelf (double sr, double f, double q, double gainDb, bool high)
    {
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * pi * clampFreq (f, sr) / sr;
        const double c = std::cos (w), alpha = std::sin (w) / (2.0 * juce::jmax (0.05, q)), k = 2.0 * std::sqrt (A) * alpha;
        double B0, B1, B2, A0, A1, A2;

        if (high)
        {
            B0 = A * ((A + 1.0) + (A - 1.0) * c + k);
            B1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * c);
            B2 = A * ((A + 1.0) + (A - 1.0) * c - k);
            A0 = (A + 1.0) - (A - 1.0) * c + k;
            A1 = 2.0 * ((A - 1.0) - (A + 1.0) * c);
            A2 = (A + 1.0) - (A - 1.0) * c - k;
        }
        else
        {
            B0 = A * ((A + 1.0) - (A - 1.0) * c + k);
            B1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * c);
            B2 = A * ((A + 1.0) - (A - 1.0) * c - k);
            A0 = (A + 1.0) + (A - 1.0) * c + k;
            A1 = -2.0 * ((A - 1.0) + (A + 1.0) * c);
            A2 = (A + 1.0) + (A - 1.0) * c - k;
        }

        return { B0 / A0, B1 / A0, B2 / A0, A1 / A0, A2 / A0 };
    }

    inline Coeffs highPass (double sr, double f, double q)
    {
        const double w = 2.0 * pi * clampFreq (f, sr) / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { (1.0 + c) * 0.5 / a0, -(1.0 + c) / a0, (1.0 + c) * 0.5 / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
    }

    inline Coeffs lowPass (double sr, double f, double q)
    {
        const double w = 2.0 * pi * clampFreq (f, sr) / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { (1.0 - c) * 0.5 / a0, (1.0 - c) / a0, (1.0 - c) * 0.5 / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
    }

    inline Coeffs bandPass (double sr, double f, double q)      // gain 1 (0 dB) au centre
    {
        const double w = 2.0 * pi * clampFreq (f, sr) / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { alpha / a0, 0.0, -alpha / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
    }

    /** Passe-tout du 2e ordre (la phase tourne, le niveau ne change pas). */
    inline Coeffs allPass (double sr, double f, double q)
    {
        const double w = 2.0 * pi * clampFreq (f, sr) / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        return { (1.0 - alpha) / a0, -2.0 * c / a0, (1.0 + alpha) / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
    }


    /** Filtres du 1er ordre (6 dB par octave). */
    inline Coeffs highPass1 (double sr, double f)
    {
        const double k = std::tan (pi * clampFreq (f, sr) / sr), a0 = k + 1.0;
        return { 1.0 / a0, -1.0 / a0, 0.0, (k - 1.0) / a0, 0.0 };
    }

    inline Coeffs lowPass1 (double sr, double f)
    {
        const double k = std::tan (pi * clampFreq (f, sr) / sr), a0 = k + 1.0;
        return { k / a0, k / a0, 0.0, (k - 1.0) / a0, 0.0 };
    }

    /** Les Q des sections d'un Butterworth d'ordre `order` (et vrai s'il faut une section du 1er ordre en plus). */
    inline std::vector<double> butterworthQs (int order, bool& needsFirstOrder)
    {
        std::vector<double> qs;
        needsFirstOrder = (order % 2) == 1;

        for (int k = 1; k <= order / 2; ++k)
            qs.push_back (1.0 / (2.0 * std::cos ((2.0 * k - 1.0) * pi / (2.0 * order))));

        return qs;
    }

    //==============================================================================
    /** Un filtre du 2e ordre, forme transposée II, en double précision, jusqu'à 2 canaux. */
    struct Biquad
    {
        Coeffs c;
        double s1[2] {}, s2[2] {};

        void reset() noexcept               { s1[0] = s1[1] = s2[0] = s2[1] = 0.0; }

        inline float process (float x, int ch) noexcept
        {
            const double in = x, y = c.b0 * in + s1[ch];
            s1[ch] = c.b1 * in - c.a1 * y + s2[ch];
            s2[ch] = c.b2 * in - c.a2 * y;
            return (float) y;
        }
    };

    /** Un filtre de Linkwitz-Riley 4e ordre (deux Butterworth du 2e ordre) : bas + haut = passe-tout. */
    struct LinkwitzRiley
    {
        Biquad a, b;

        void set (double sr, double f, bool high)
        {
            a.c = b.c = high ? highPass (sr, f, 0.7071067811865476) : lowPass (sr, f, 0.7071067811865476);
        }

        void reset() noexcept                           { a.reset(); b.reset(); }
        inline float process (float x, int ch) noexcept { return b.process (a.process (x, ch), ch); }
    };

    //==============================================================================
    /** Lissage d'une valeur (une constante de temps). */
    struct Smoother
    {
        float current = 0.0f, coef = 0.0f;

        void prepare (double sampleRate, double seconds)    { coef = (float) std::exp (-1.0 / juce::jmax (1.0, seconds * sampleRate)); }
        void snap (float v) noexcept                        { current = v; }
        inline float next (float target) noexcept           { return current = target + (current - target) * coef; }

        /** Avance de n échantillons d'un coup. */
        inline float advance (float target, int n) noexcept
        {
            current = target + (current - target) * std::pow (coef, (float) n);
            return current;
        }
    };

    /** Coefficient d'un lissage exponentiel pour une durée donnée. */
    inline float timeCoef (double sampleRate, double seconds)
    {
        return seconds <= 0.0 ? 0.0f : (float) std::exp (-1.0 / (seconds * sampleRate));
    }


    //==============================================================================
    /** La courbe d'un compresseur (genou doux) : la baisse de gain en dB (négative ou nulle). */
    inline float compressorGainDb (float levelDb, float threshold, float ratio, float knee) noexcept
    {
        const float over = levelDb - threshold, slope = 1.0f / juce::jmax (1.0f, ratio) - 1.0f;

        if (knee > 0.0f && 2.0f * std::abs (over) <= knee)
        {
            const float t = over + knee * 0.5f;
            return slope * t * t / (2.0f * knee);
        }

        return over > 0.0f ? slope * over : 0.0f;
    }

    /** La courbe d'un expandeur vers le bas (gate quand le ratio est grand) : baisse en dB, limitée à `range`. */
    inline float expanderGainDb (float levelDb, float threshold, float ratio, float knee, float range) noexcept
    {
        const float under = threshold - levelDb;
        float g = 0.0f;

        if (knee > 0.0f && 2.0f * std::abs (under) <= knee)
        {
            const float t = under + knee * 0.5f;
            g = -(juce::jmax (1.0f, ratio) - 1.0f) * t * t / (2.0f * knee);
        }
        else if (under > 0.0f)
        {
            g = -(juce::jmax (1.0f, ratio) - 1.0f) * under;
        }

        return juce::jmax (-range, g);
    }

    /** Suiveur d'enveloppe : attaque et relâchement séparés (sur une valeur positive : crête ou carré). */
    struct Envelope
    {
        float value = 0.0f, attack = 0.0f, release = 0.0f;

        void setTimes (double sampleRate, double attackSeconds, double releaseSeconds)
        {
            attack = timeCoef (sampleRate, attackSeconds);
            release = timeCoef (sampleRate, releaseSeconds);
        }

        inline float process (float x) noexcept
        {
            value = x + (value - x) * (x > value ? attack : release);
            return value;
        }
    };

    //==============================================================================
    /** Une ligne de retard fractionnaire (interpolation cubique), longueur fixée dans prepare(). */
    class DelayLine
    {
    public:
        void prepare (int maxDelaySamples)
        {
            size = juce::nextPowerOfTwo (maxDelaySamples + 4);
            mask = size - 1;
            data.assign ((size_t) size, 0.0f);
            pos = 0;
        }

        void reset() noexcept                   { std::fill (data.begin(), data.end(), 0.0f); pos = 0; }
        inline void push (float x) noexcept     { data[(size_t) pos] = x; pos = (pos + 1) & mask; }

        /** L'échantillon d'il y a `delay` échantillons (at (1) est le dernier poussé ; delay >= 2 pour l'interpolation). */
        inline float read (float delay) const noexcept
        {
            const float d = juce::jlimit (2.0f, (float) (size - 3), delay);
            const int i = (int) d;
            const float f = d - (float) i;
            const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * f + c2) * f + c1) * f + y1;
        }

        inline float at (int delay) const noexcept          { return data[(size_t) ((pos - delay) & mask)]; }

    private:
        std::vector<float> data;
        int size = 0, mask = 0, pos = 0;
    };
}
