#pragma once

#include "Fx/FxDsp.h"
#include "Fx/FxMultiband.h"
#include <juce_dsp/juce_dsp.h>

//==============================================================================
/** Ce que partagent les effets de la famille Égaliseurs (phase 8) : quelques filtres en plus, la réponse en dB
    d'un filtre (la courbe de l'écran est calculée avec les mêmes filtres que le son), le spectre moyen (analyseur,
    Match), le repérage des fréquences dominantes et le suivi de la hauteur de la voix. */
namespace Fx::Eq
{
    constexpr double displaySampleRate = 48000.0;

    /** Encoche : coupe une fréquence très étroite (gain nul au centre). */
    inline Dsp::Coeffs notch (double sr, double f, double q)
    {
        const double w = 2.0 * Dsp::pi * Dsp::clampFreq (f, sr) / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * juce::jmax (0.05, q)), a0 = 1.0 + alpha;
        return { 1.0 / a0, -2.0 * c / a0, 1.0 / a0, -2.0 * c / a0, (1.0 - alpha) / a0 };
    }

    /** Inclinaison : -gain/2 tout en bas, +gain/2 tout en haut, pivot à la fréquence. */
    inline Dsp::Coeffs tilt (double sr, double f, double gainDb)
    {
        auto c = Dsp::shelf (sr, f, 0.5, gainDb, true);
        const double k = std::pow (10.0, -gainDb / 40.0);
        c.b0 *= k;
        c.b1 *= k;
        c.b2 *= k;
        return c;
    }

    inline float dbOf (std::complex<double> h)      { return (float) (20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (h)))); }
    inline float dbAt (const Dsp::Coeffs& c, double f, double sr = displaySampleRate)    { return dbOf (Mb::response (c, f, sr)); }

    //==============================================================================
    /** La grille de fréquences des analyses : 20 Hz à 20 kHz, 1/24 d'octave. */
    constexpr int gridSize = 240;
    inline double gridFreq (int i)      { return 20.0 * std::pow (2.0, (i + 0.5) / 24.0); }

    /** Le spectre moyen d'un son (puissance moyenne, fenêtres de Hann de 4096 points qui se chevauchent de moitié). */
    class SpectrumAverage
    {
    public:
        static constexpr int order = 12, size = 1 << order;

        SpectrumAverage() : fft (order), window ((size_t) size), power ((size_t) size / 2 + 1, 0.0), pending ((size_t) size, 0.0f),
                            work ((size_t) size * 2, 0.0f)
        {
            for (int i = 0; i < size; ++i)
                window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (size - 1));
        }

        void reset()
        {
            std::fill (power.begin(), power.end(), 0.0);
            filled = 0;
            frames = 0;
        }

        /** Ajoute des échantillons (mono). */
        void add (const float* x, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                pending[(size_t) filled++] = x[i];

                if (filled == size)
                {
                    analyse();
                    std::copy (pending.begin() + size / 2, pending.end(), pending.begin());
                    filled = size / 2;
                }
            }
        }

        int getNumFrames() const noexcept           { return frames; }
        double getSeconds (double sr) const noexcept { return frames * (size / 2) / juce::jmax (1.0, sr); }

        /** La puissance (dB) sur la grille : dans chaque 1/24 d'octave, la plus forte des raies, chacune avec ses deux
            voisines (le lobe d'un sinus dans la fenêtre de Hann) et divisée par 1,5 (sa largeur) : un sinus se lit à
            son vrai niveau, où qu'il tombe entre deux raies. Le niveau d'un bruit est relevé d'autant partout. */
        std::vector<float> gridDb (double sr) const
        {
            std::vector<float> out ((size_t) gridSize, -140.0f);

            if (frames == 0)
                return out;

            const double binHz = sr / size;
            auto lobe = [this] (int b) { return (power[(size_t) b - 1] + power[(size_t) b] + power[(size_t) b + 1]) / 1.5; };

            for (int g = 0; g < gridSize; ++g)
            {
                const double f = gridFreq (g), lo = f * std::pow (2.0, -1.0 / 48.0), hi = f * std::pow (2.0, 1.0 / 48.0);
                const int b0 = (int) std::ceil (lo / binHz), b1 = (int) std::floor (hi / binHz);
                double best = -1.0;

                for (int b = juce::jmax (1, b0); b <= b1 && b < size / 2; ++b)
                    best = juce::jmax (best, lobe (b));

                if (best < 0.0)
                    best = lobe (juce::jlimit (1, size / 2 - 1, (int) std::round (f / binHz)));

                out[(size_t) g] = (float) (10.0 * std::log10 (best / frames + 1.0e-14));
            }

            return out;
        }

    private:
        void analyse()
        {
            std::fill (work.begin(), work.end(), 0.0f);

            for (int i = 0; i < size; ++i)
                work[(size_t) i] = pending[(size_t) i] * window[(size_t) i];

            fft.performFrequencyOnlyForwardTransform (work.data(), true);

            for (int b = 0; b <= size / 2; ++b)
            {
                const double m = work[(size_t) b] * (2.0 / (size * 0.5));     // amplitude d'un sinus (fenêtre de Hann)
                power[(size_t) b] += m * m;
            }

            ++frames;
        }

        juce::dsp::FFT fft;
        std::vector<float> window;
        std::vector<double> power;
        std::vector<float> pending, work;
        int filled = 0, frames = 0;
    };

    /** Lisse un spectre de la grille sur `octaves` (moyenne glissante en dB). */
    inline std::vector<float> smoothGrid (const std::vector<float>& in, double octaves)
    {
        const int half = juce::jmax (0, (int) std::round (octaves * 24.0 * 0.5));
        std::vector<float> out (in.size());

        for (int i = 0; i < (int) in.size(); ++i)
        {
            double sum = 0.0;
            int count = 0;

            for (int k = juce::jmax (0, i - half); k <= juce::jmin ((int) in.size() - 1, i + half); ++k, ++count)
                sum += in[(size_t) k];

            out[(size_t) i] = (float) (sum / juce::jmax (1, count));
        }

        return out;
    }

    //==============================================================================
    /** Les fréquences repérées sur un spectre de la grille : les dominantes (les plus fortes) et celles qui
        ressortent trop (au moins `margin` dB au-dessus de leur voisinage d'une octave). */
    struct Peak
    {
        float freq = 0.0f, db = -140.0f, excess = 0.0f;
        bool resonance = false;
    };

    inline std::vector<Peak> findPeaks (const std::vector<float>& grid, int maxDominant = 3, float margin = 6.0f)
    {
        std::vector<Peak> all;
        const int n = (int) grid.size();
        const float top = *std::max_element (grid.begin(), grid.end());

        for (int i = 2; i < n - 2; ++i)
        {
            const float v = grid[(size_t) i];

            if (v < top - 45.0f || v < -100.0f || v < grid[(size_t) i - 1] || v < grid[(size_t) i + 1] || v <= grid[(size_t) i - 2] || v <= grid[(size_t) i + 2])
                continue;

            // Le voisinage : ±1 octave, sans le pic lui-même (±1/6 d'octave)
            double sum = 0.0;
            int count = 0;

            for (int k = juce::jmax (0, i - 24); k <= juce::jmin (n - 1, i + 24); ++k)
                if (std::abs (k - i) > 4)
                {
                    sum += grid[(size_t) k];
                    ++count;
                }

            Peak p;
            p.freq = (float) gridFreq (i);
            p.db = v;
            p.excess = v - (float) (sum / juce::jmax (1, count));
            p.resonance = p.excess >= margin;
            all.push_back (p);
        }

        std::sort (all.begin(), all.end(), [] (const Peak& a, const Peak& b) { return a.db > b.db; });
        std::vector<Peak> out;

        for (auto& p : all)
            if ((int) out.size() < maxDominant || p.resonance)
                if (out.size() < 8)
                    out.push_back (p);

        return out;
    }

    //==============================================================================
    /** Le suivi de la hauteur de la voix (méthode YIN, sur le son ramené vers 11 kHz) : la note chantée en Hz,
        ou 0 quand il n'y a pas de note nette (souffle, consonne, silence). Sans allocation pendant le son. */
    class PitchTracker
    {
    public:
        void prepare (double sampleRate)
        {
            sr = sampleRate;
            decim = juce::jmax (1, (int) std::round (sr / 11025.0));
            dsr = sr / decim;
            lp1.c = lp2.c = Dsp::lowPass (sr, 1100.0, 0.7071067811865476);
            tauMin = juce::jmax (2, (int) std::floor (dsr / 1000.0));
            tauMax = (int) std::ceil (dsr / 60.0);
            ring.assign ((size_t) ringSize, 0.0f);
            linear.assign ((size_t) analysisSize, 0.0f);
            diff.assign ((size_t) tauMax + 2, 0.0f);
            reset();
        }

        void reset() noexcept
        {
            lp1.reset();
            lp2.reset();
            std::fill (ring.begin(), ring.end(), 0.0f);
            pos = phase = sinceRun = 0;
            f0 = 0.0f;
        }

        inline void push (float x) noexcept
        {
            const float y = lp2.process (lp1.process (x, 0), 0);

            if (++phase < decim)
                return;

            phase = 0;
            ring[(size_t) pos] = y;
            pos = (pos + 1) & (ringSize - 1);

            if (++sinceRun >= hop)
            {
                sinceRun = 0;
                analyse();
            }
        }

        float getFrequency() const noexcept     { return f0; }

    private:
        void analyse() noexcept
        {
            double energy = 0.0;

            for (int i = 0; i < analysisSize; ++i)
            {
                const float v = ring[(size_t) ((pos - analysisSize + i) & (ringSize - 1))];
                linear[(size_t) i] = v;
                energy += (double) v * v;
            }

            if (energy / analysisSize < 1.0e-7)     // sous -70 dBFS : pas de note
            {
                f0 = 0.0f;
                return;
            }

            const int w = analysisSize - tauMax - 1;
            double running = 0.0;
            diff[0] = 1.0f;

            for (int tau = 1; tau <= tauMax; ++tau)
            {
                double d = 0.0;

                for (int j = 0; j < w; ++j)
                {
                    const double e = (double) linear[(size_t) j] - linear[(size_t) (j + tau)];
                    d += e * e;
                }

                running += d;
                diff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
            }

            int best = -1;

            for (int tau = tauMin; tau < tauMax; ++tau)
                if (diff[(size_t) tau] < 0.15f)
                {
                    while (tau + 1 < tauMax && diff[(size_t) tau + 1] < diff[(size_t) tau])
                        ++tau;

                    best = tau;
                    break;
                }

            if (best < 0)
            {
                f0 = 0.0f;
                return;
            }

            // Interpolation parabolique autour du minimum
            const double a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
            const double denom = a - 2.0 * b + c;
            const double shift = std::abs (denom) > 1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denom) : 0.0;
            f0 = (float) (dsr / (best + shift));
        }

        static constexpr int ringSize = 2048, analysisSize = 1024, hop = 256;
        double sr = 44100.0, dsr = 11025.0;
        int decim = 4, tauMin = 11, tauMax = 184, pos = 0, phase = 0, sinceRun = 0;
        Dsp::Biquad lp1, lp2;
        std::vector<float> ring, linear, diff;
        float f0 = 0.0f;
    };

    /** Le nom d'une note (« La 3 ») pour une fréquence. */
    inline juce::String noteName (float hz)
    {
        if (hz <= 0.0f)
            return {};

        static const char* names[] = { "Do", "Do#", "Ré", "Ré#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
        const int midi = (int) std::round (69.0 + 12.0 * std::log2 (hz / 440.0));
        return juce::String::fromUTF8 (names[((midi % 12) + 12) % 12]) + " " + juce::String (midi / 12 - 1);
    }

    //==============================================================================
    /** Résout le petit système linéaire A x = b (élimination de Gauss, pivot partiel). Renvoie faux s'il est singulier. */
    inline bool solve (std::vector<std::vector<double>> a, std::vector<double> b, std::vector<double>& x)
    {
        const int n = (int) b.size();

        for (int col = 0; col < n; ++col)
        {
            int piv = col;

            for (int r = col + 1; r < n; ++r)
                if (std::abs (a[(size_t) r][(size_t) col]) > std::abs (a[(size_t) piv][(size_t) col]))
                    piv = r;

            if (std::abs (a[(size_t) piv][(size_t) col]) < 1.0e-12)
                return false;

            std::swap (a[(size_t) col], a[(size_t) piv]);
            std::swap (b[(size_t) col], b[(size_t) piv]);

            for (int r = col + 1; r < n; ++r)
            {
                const double k = a[(size_t) r][(size_t) col] / a[(size_t) col][(size_t) col];

                for (int c = col; c < n; ++c)
                    a[(size_t) r][(size_t) c] -= k * a[(size_t) col][(size_t) c];

                b[(size_t) r] -= k * b[(size_t) col];
            }
        }

        x.assign ((size_t) n, 0.0);

        for (int r = n - 1; r >= 0; --r)
        {
            double s = b[(size_t) r];

            for (int c = r + 1; c < n; ++c)
                s -= a[(size_t) r][(size_t) c] * x[(size_t) c];

            x[(size_t) r] = s / a[(size_t) r][(size_t) r];
        }

        return true;
    }

    //==============================================================================
    /** Match (EQ Pro D 4) : la courbe proposée pour rapprocher le spectre de la piste de celui de la référence
        (deux spectres de la grille, en dB). Renvoie les réglages de l'EQ Pro D 4 à appliquer (vide : rien à proposer). */
    std::vector<std::pair<juce::String, float>> proposeMatch (const std::vector<float>& currentGridDb, const std::vector<float>& referenceGridDb);
}
