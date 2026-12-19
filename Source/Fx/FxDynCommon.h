#pragma once

#include "Fx/FxCore.h"
#include "Fx/FxDsp.h"
#include "Fx/FxRack.h"

//==============================================================================
/** Ce que partagent les moteurs de la famille Dynamique (phase 6, suite) : le cœur de compresseur à
    caractère (détecteur, courbe, attaque / relâchement, cellule optique, relâchement double), les
    saturations, et le paramètre « theme ». */
namespace Fx::Dyn
{
    /** Les indices des paramètres, trouvés une fois pour toutes. */
    struct Idx
    {
        const Descriptor& d;
        int operator() (const char* id) const   { const int i = d.indexOf (id); jassert (i >= 0); return i; }
    };

    /** La couleur de la fenêtre (touches 1 à 9 et 0), changée aussi par les réglages d'usine. */
    inline ParamSpec themeParam (int def)
    {
        auto p = choice ("theme", "Couleur", "COULEUR", { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" }, def);
        p.instant = true;
        return p;
    }

    //==============================================================================
    /** Lampe : harmoniques paires et impaires (pente 1 au repos : rien ne change à bas niveau). */
    inline float satTube (float x, float k) noexcept
    {
        if (k < 1.0e-4f)
            return x;

        constexpr float bias = 0.25f;
        const float t0 = std::tanh (k * bias);
        return (std::tanh (k * (x + bias)) - t0) / (k * (1.0f - t0 * t0));
    }

    /** Transistor / FET : harmoniques impaires. */
    inline float satOdd (float x, float k) noexcept
    {
        return k < 1.0e-4f ? x : std::tanh (k * x) / k;
    }

    /** Écrêtage doux : intact sous `knee` x plafond, puis arrondi vers le plafond (jamais au-dessus). */
    inline float softClip (float x, float ceiling, float knee) noexcept
    {
        const float a = std::abs (x), k = knee * ceiling;

        if (knee >= 0.999f || a <= k)
            return x;

        const float y = k + (ceiling - k) * std::tanh ((a - k) / (ceiling - k));
        return x < 0.0f ? -y : y;
    }

    //==============================================================================
    /** La courbe d'un compresseur à contre-réaction (il écoute sa sortie) qui donne le ratio voulu en régime établi. */
    inline float feedbackGainDb (float outDb, float threshold, float ratio, float knee) noexcept
    {
        const float over = outDb - threshold, slope = 1.0f - juce::jmax (1.0f, ratio);

        if (knee > 0.0f && 2.0f * std::abs (over) <= knee)
        {
            const float t = over + knee * 0.5f;
            return slope * t * t / (2.0f * knee);
        }

        return over > 0.0f ? slope * over : 0.0f;
    }

    /** La courbe « Vari-Mu » : le ratio grandit avec le niveau (de 1:1 au seuil à `maxRatio` après `width` dB). */
    inline float variMuGainDb (float levelDb, float threshold, float maxRatio, float width) noexcept
    {
        const float over = levelDb - threshold, s = 1.0f - 1.0f / juce::jmax (1.0f, maxRatio);

        if (over <= 0.0f)
            return 0.0f;

        if (over < width)
            return -s * over * over / (2.0f * width);

        return -s * width * 0.5f - s * (over - width);
    }

    //==============================================================================
    /** Le cœur d'un compresseur à caractère. Le gain est calculé en dB, une valeur par échantillon. */
    struct CompCore
    {
        enum class Curve { standard, feedback, variMu };
        enum class Release { log, opto, dual };

        // Réglages (changés par bloc)
        float threshold = -20.0f, ratio = 4.0f, knee = 6.0f, range = 60.0f, variMuWidth = 18.0f;
        double attackSeconds = 0.01, releaseSeconds = 0.1, slowReleaseSeconds = 1.5;
        bool rms = false;
        Curve curve = Curve::standard;
        Release shape = Release::log;
        float programRelease = 0.0f;   // > 0 : relâche plus lentement quand il baisse beaucoup (opto) ; < 0 : plus vite (électro)

        void prepare (double sampleRate)
        {
            sr = sampleRate;
            rmsCoef = Dsp::timeCoef (sr, 0.005);
            reset();
        }

        void reset()
        {
            gr = grFast = grSlow = 0.0f;
            ms = 0.0f;
            memory = 0.0f;
        }

        /** À appeler une fois par bloc, après avoir changé les réglages. */
        void update()
        {
            aCoef = Dsp::timeCoef (sr, attackSeconds);

            // Contre-réaction : une attaque trop rapide ferait osciller la boucle (le gain réagit à lui-même)
            if (curve == Curve::feedback && ratio > 2.0f)
                aCoef = juce::jmax (aCoef, (ratio - 2.0f) / ratio + 0.02f);

            rCoef = Dsp::timeCoef (sr, releaseSeconds);
            slowAttack = Dsp::timeCoef (sr, 0.25);
            slowRel = Dsp::timeCoef (sr, slowReleaseSeconds);
            optoFast = Dsp::timeCoef (sr, 0.06);
            memoryCoef = Dsp::timeCoef (sr, 4.0);
        }

        inline float target (float levelDb) const noexcept
        {
            float g = 0.0f;

            switch (curve)
            {
                case Curve::standard:   g = Dsp::compressorGainDb (levelDb, threshold, ratio, knee); break;
                case Curve::feedback:   g = feedbackGainDb (levelDb, threshold, ratio, knee); break;
                case Curve::variMu:     g = variMuGainDb (levelDb, threshold, ratio, variMuWidth); break;
            }

            return juce::jmax (-range, g);
        }

        /** `detector` : la valeur absolue du signal écouté (entrée filtrée, ou sortie précédente en contre-réaction). */
        inline float process (float detector) noexcept
        {
            float level = detector;

            if (rms)
            {
                ms = detector * detector + (ms - detector * detector) * rmsCoef;
                level = std::sqrt (ms) * 1.41421356f;     // un sinus a le même niveau en crête et en RMS
            }

            const float t = target (gainToDb (level));

            switch (shape)
            {
                case Release::log:
                {
                    float rc = rCoef;

                    if (programRelease != 0.0f)
                    {
                        const double scale = juce::jlimit (0.2, 5.0, 1.0 + (double) programRelease * (double) (-gr) / 10.0);
                        rc = Dsp::timeCoef (sr, releaseSeconds * scale);
                    }

                    gr = t + (gr - t) * (t < gr ? aCoef : rc);
                    break;
                }

                case Release::dual:
                {
                    // Relâchement automatique : un suiveur rapide et un lent ; la baisse la plus forte gagne
                    grFast = t + (grFast - t) * (t < grFast ? aCoef : rCoef);
                    grSlow = t + (grSlow - t) * (t < grSlow ? slowAttack : slowRel);
                    gr = juce::jmin (grFast, grSlow);
                    break;
                }

                case Release::opto:
                {
                    // Cellule optique : moitié du retour en ~60 ms, l'autre moitié lente, plus lente encore si elle a
                    // longtemps travaillé (sa « mémoire »)
                    memory = (gr < -3.0f ? 1.0f : 0.0f) + (memory - (gr < -3.0f ? 1.0f : 0.0f)) * memoryCoef;
                    const float slow = (float) std::exp (-1.0 / (sr * slowReleaseSeconds * (0.35 + 0.65 * memory)));
                    grFast = t + (grFast - t) * (t < grFast ? aCoef : optoFast);
                    grSlow = t + (grSlow - t) * (t < grSlow ? aCoef : slow);
                    gr = 0.5f * (grFast + grSlow);
                    break;
                }
            }

            return gr;
        }

        float gr = 0.0f;

    private:
        double sr = 44100.0;
        float aCoef = 0.0f, rCoef = 0.0f, rmsCoef = 0.0f, slowAttack = 0.0f, slowRel = 0.0f, optoFast = 0.0f, memoryCoef = 0.0f;
        float grFast = 0.0f, grSlow = 0.0f, ms = 0.0f, memory = 0.0f;
    };
}
