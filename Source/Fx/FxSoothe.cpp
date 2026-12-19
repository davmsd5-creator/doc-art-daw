// =============================================================================
//  Soothe1 (phase 6, suite) : le calmeur de résonances dynamique.
//  Le son est découpé en fenêtres de 1024 échantillons (une toutes les 256), passé en fréquences (FFT) ;
//  pour chaque fréquence, on compare son niveau à la « forme moyenne » du spectre autour d'elle (lissée sur
//  une largeur qui suit l'octave). Ce qui dépasse (une résonance, un sifflement, une note qui sonne trop)
//  est baissé d'autant, en douceur (attaque / relâchement), seulement là où ça dépasse et seulement le temps
//  où ça dépasse. Puis retour au son (FFT inverse, fenêtres recousues sans trace).
//  Retard fixe : 1024 échantillons (compensé par le studio). DELTA fait écouter ce qui est enlevé.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"
#include <juce_dsp/juce_dsp.h>

namespace Fx
{

namespace
{
    int I (const Descriptor& d, const char* id)     { const int i = d.indexOf (id); jassert (i >= 0); return i; }

    Preset preset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }

    constexpr int fftOrder = 10;
    constexpr int fftSize = 1 << fftOrder;      // 1024
    constexpr int hopSize = fftSize / 4;        // 256 (recouvrement 75 %)
    constexpr int numBins = fftSize / 2 + 1;

    class SootheProcessor  : public Processor
    {
    public:
        explicit SootheProcessor (const Descriptor& d)
            : depth (I (d, "depth")), sharp (I (d, "sharpness")), sel (I (d, "selectivity")),
              lo (I (d, "lowFreq")), hi (I (d, "highFreq")), att (I (d, "attack")), rel (I (d, "release")),
              mixId (I (d, "mix")), delta (I (d, "delta"))
        {
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;

            // Fenêtres : racine de Hann (périodique) à l'analyse et à la synthèse ; leur produit (Hann) à 75 %
            // de recouvrement fait 2 : d'où 0,5.
            for (int i = 0; i < fftSize; ++i)
                window[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize));

            // L'échelle de la FFT inverse, mesurée une fois (elle dépend du moteur FFT de la plateforme).
            std::fill (work.begin(), work.end(), 0.0f);
            work[3] = 1.0f;
            fft.performRealOnlyForwardTransform (work.data());
            fft.performRealOnlyInverseTransform (work.data());
            inverseScale = std::abs (work[3]) > 1.0e-9f ? 0.5f / work[3] : 0.5f;

            // Les bandes de l'écran (32, de 20 Hz à 20 kHz, en octaves) et la largeur de lissage de chaque fréquence
            for (int k = 0; k < numBins; ++k)
            {
                const float hz = (float) k * (float) sr / (float) fftSize;
                binHz[(size_t) k] = hz;
                const float pos = hz <= 20.0f ? 0.0f : std::log (hz / 20.0f) / std::log (1000.0f);
                bandOf[(size_t) k] = juce::jlimit (0, Rack::sootheBands - 1, (int) (pos * (float) Rack::sootheBands));
            }

            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            for (auto& c : channels)
            {
                std::fill (c.input.begin(), c.input.end(), 0.0f);
                std::fill (c.output.begin(), c.output.end(), 0.0f);
            }

            std::fill (gainDb.begin(), gainDb.end(), 0.0f);
            std::fill (bandReduction.begin(), bandReduction.end(), 0.0f);
            hopCount = 0;
            outPos = 0;
        }

        int getLatencySamples() const override      { return fftSize; }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            params = p;
            nc = juce::jmin (nc, 2);
            numChannels = nc;
            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < nc; ++c)
                {
                    auto& st = channels[(size_t) c];
                    const float x = ch[c][i];
                    frames.addInput (std::abs (x));
                    st.input[(size_t) (fftSize - hopSize + hopCount)] = x;
                    const float y = st.output[(size_t) hopCount];
                    ch[c][i] = y;
                    frames.addOutput (std::abs (y));
                }

                if (++hopCount == hopSize)
                {
                    hopCount = 0;
                    processFrame();
                    maxReduction = juce::jmax (maxReduction, frameMax);
                }

                if (frames.count == frames.period - 1)
                {
                    frames.addReduction (lastMax);
                    lastMax = 0.0f;
                }

                frames.tick (analyzer, bandShown.data(), Rack::sootheBands);

                if (frames.count == 0)
                    std::fill (bandShown.begin(), bandShown.end(), 0.0f);
            }

            if (meters != nullptr)
                Meters::raise (meters->reduction, maxReduction);
        }

        /** Pour le test : la baisse (dB, positive) appliquée en ce moment à la fréquence donnée. */
        float reductionAt (float hz) const
        {
            const int k = juce::jlimit (0, numBins - 1, juce::roundToInt (hz * (float) fftSize / (float) sr));
            return -gainDb[(size_t) k];
        }

    private:
        void processFrame() noexcept
        {
            const float* p = params;
            const float depthAmount = p[depth] / 100.0f;
            const float sharpness = p[sharp] / 100.0f;
            const float selectivity = p[sel] / 100.0f;
            const float loHz = p[lo], hiHz = juce::jmax (p[lo], p[hi]);
            const float mix = p[mixId] / 100.0f;
            const bool listenDelta = p[delta] > 0.5f;
            const double frameSeconds = (double) hopSize / sr;
            const float attackCoef = (float) std::exp (-frameSeconds / juce::jmax (0.001, (double) p[att] / 1000.0));
            const float releaseCoef = (float) std::exp (-frameSeconds / juce::jmax (0.001, (double) p[rel] / 1000.0));

            // Seuil de dépassement : sélectivité haute = seulement les pics nets (8 dB), basse = dès 2 dB.
            const float thresholdDb = 2.0f + 6.0f * selectivity;
            // Largeur de la forme moyenne : netteté haute = lissage étroit (on vise des pics fins).
            const float widthFraction = 0.35f - 0.27f * sharpness;     // part de la fréquence (de ~1/3 à ~1/12 d'octave)
            const float maxCutDb = 3.0f + 21.0f * depthAmount;

            // 1) Le spectre de chaque canal, et le niveau commun (le plus fort des deux, pour garder l'image stéréo)
            std::fill (levelDb.begin(), levelDb.end(), -200.0f);

            for (int c = 0; c < numChannels; ++c)
            {
                auto& st = channels[(size_t) c];
                auto& spec = spectra[(size_t) c];

                for (int i = 0; i < fftSize; ++i)
                    spec[(size_t) i] = st.input[(size_t) i] * window[(size_t) i];

                std::fill (spec.begin() + fftSize, spec.end(), 0.0f);
                fft.performRealOnlyForwardTransform (spec.data(), true);

                for (int k = 0; k < numBins; ++k)
                {
                    const float re = spec[(size_t) (2 * k)], im = spec[(size_t) (2 * k + 1)];
                    levelDb[(size_t) k] = juce::jmax (levelDb[(size_t) k], 10.0f * std::log10 (re * re + im * im + 1.0e-20f));
                }

                // L'entrée glisse d'un pas pour la prochaine fenêtre
                std::copy (st.input.begin() + hopSize, st.input.end(), st.input.begin());
            }

            // 2) La forme moyenne (somme cumulée : lissage de largeur variable en un seul passage)
            cumulative[0] = 0.0;

            for (int k = 0; k < numBins; ++k)
                cumulative[(size_t) k + 1] = cumulative[(size_t) k] + (double) levelDb[(size_t) k];

            frameMax = 0.0f;

            for (int k = 0; k < numBins; ++k)
            {
                const int half = juce::jmax (2, (int) ((float) k * widthFraction));
                const int a = juce::jmax (0, k - half), b = juce::jmin (numBins - 1, k + half);
                // Moyenne autour, sans la fréquence elle-même (un pic ne se cache pas dans sa propre moyenne)
                const double sum = cumulative[(size_t) b + 1] - cumulative[(size_t) a] - (double) levelDb[(size_t) k];
                const float smooth = (float) (sum / (double) juce::jmax (1, b - a));
                const float excess = levelDb[(size_t) k] - smooth - thresholdDb;

                // Zone travaillée, avec des bords doux (un tiers d'octave)
                const float hz = binHz[(size_t) k];
                float zone = 0.0f;

                if (hz > 0.0f)
                {
                    const float below = std::log2 (hz / juce::jmax (1.0f, loHz)) * 3.0f;
                    const float above = std::log2 (hiHz / hz) * 3.0f;
                    zone = juce::jlimit (0.0f, 1.0f, juce::jmin (below + 1.0f, above + 1.0f));
                }

                // Pas de travail dans le silence (sous -90 dB pleine échelle)
                if (levelDb[(size_t) k] < 20.0f * std::log10 ((float) fftSize * 0.25f) - 90.0f)
                    zone = 0.0f;

                const float targetCut = excess > 0.0f ? -juce::jmin (maxCutDb, excess * (0.4f + 0.6f * depthAmount)) * zone : 0.0f;
                auto& gk = gainDb[(size_t) k];
                gk = targetCut + (gk - targetCut) * (targetCut < gk ? attackCoef : releaseCoef);

                const float cut = -gk;
                frameMax = juce::jmax (frameMax, cut);
                bandShown[(size_t) bandOf[(size_t) k]] = juce::jmax (bandShown[(size_t) bandOf[(size_t) k]], cut);

                const float g = dbToGain (gk);
                const float wetGain = 1.0f - mix * (1.0f - g);
                applied[(size_t) k] = (listenDelta ? 1.0f - wetGain : wetGain) * inverseScale;
            }

            lastMax = juce::jmax (lastMax, frameMax);

            // 3) Retour au son, fenêtres recousues
            for (int c = 0; c < numChannels; ++c)
            {
                auto& st = channels[(size_t) c];
                auto& spec = spectra[(size_t) c];

                for (int k = 0; k < numBins; ++k)
                {
                    spec[(size_t) (2 * k)] *= applied[(size_t) k];
                    spec[(size_t) (2 * k + 1)] *= applied[(size_t) k];
                }

                fft.performRealOnlyInverseTransform (spec.data());

                std::copy (st.output.begin() + hopSize, st.output.end(), st.output.begin());
                std::fill (st.output.end() - hopSize, st.output.end(), 0.0f);

                for (int i = 0; i < fftSize; ++i)
                    st.output[(size_t) i] += spec[(size_t) i] * window[(size_t) i];
            }
        }

        struct Channel
        {
            std::array<float, fftSize> input {};    // les 1024 derniers échantillons (les 256 derniers se remplissent)
            std::array<float, fftSize> output {};   // la somme des fenêtres recousues ; les 256 premiers sortent
        };

        int depth, sharp, sel, lo, hi, att, rel, mixId, delta;
        double sr = 44100.0;
        juce::dsp::FFT fft { fftOrder };
        std::array<float, fftSize> window {};
        std::array<float, fftSize * 2> work {};
        std::array<std::array<float, fftSize * 2>, 2> spectra {};
        std::array<Channel, 2> channels {};
        std::array<float, numBins> levelDb {}, gainDb {}, applied {}, binHz {};
        std::array<double, numBins + 1> cumulative {};
        std::array<int, numBins> bandOf {};
        std::array<float, Rack::sootheBands> bandReduction {}, bandShown {};
        Rack::FrameWriter frames;
        const float* params = nullptr;
        float inverseScale = 0.5f, frameMax = 0.0f, lastMax = 0.0f;
        int hopCount = 0, outPos = 0, numChannels = 2;
    };
}

//==============================================================================
const Descriptor& sootheDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartSoothe";
        d.name = d.shortName = "Soothe1";
        d.menuHint = "calmeur de résonances dynamique"_fr;
        d.category = "Dynamique";
        d.tagline = "Calme les résonances qui piquent (voix dure, sifflements, guitare nasillarde), seulement quand elles sonnent."_fr;
        d.params = {
            percent ("depth", "Profondeur", "PROFONDEUR", 0.0f, 100.0f, 50.0f),
            percent ("sharpness", "Netteté (pics fins)"_fr, "NETTETÉ"_fr, 0.0f, 100.0f, 50.0f),
            percent ("selectivity", "Sélectivité"_fr, "SÉLECTIVITÉ"_fr, 0.0f, 100.0f, 50.0f),
            hz ("lowFreq", "Fréquence basse"_fr, "DE", 20.0f, 20000.0f, 1000.0f, 1000.0f),
            hz ("highFreq", "Fréquence haute"_fr, "À"_fr, 20.0f, 20000.0f, 12000.0f, 1000.0f),
            ms ("attack", "Attaque", "ATTAQUE", 1.0f, 200.0f, 10.0f, 20.0f, 0),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 10.0f, 1000.0f, 100.0f, 100.0f, 0),
            percent ("mix", "Mélange"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f),
            toggle ("delta", "Delta (écouter ce qui est enlevé)"_fr, "DELTA", false),
            Dyn::themeParam (9),
        };
        d.sections = {
            { "CALME", { "depth", "sharpness", "selectivity" } },
            { "ZONE", { "lowFreq", "highFreq" } },
            { "TEMPS", { "attack", "release" } },
            { "SORTIE", { "mix", "delta" } },
        };
        d.presets = {
            preset ("Vocals", "Harsh Vocal Tamer", { { "depth", 55 }, { "lowFreq", 2000 }, { "highFreq", 9000 }, { "theme", 9 } }),
            preset ("Vocals", "Vocal Smooth Air", { { "depth", 35 }, { "sharpness", 70 }, { "lowFreq", 4000 }, { "highFreq", 16000 } }),
            preset ("Vocals", "Nasal Vocal Fix", { { "depth", 50 }, { "lowFreq", 700 }, { "highFreq", 2500 }, { "sharpness", 70 } }),
            preset ("Vocals", "Boxy Room Remover", { { "depth", 45 }, { "lowFreq", 200 }, { "highFreq", 800 }, { "release", 200 } }),
            preset ("Vocals", "Sibilance Soft", { { "depth", 60 }, { "lowFreq", 5000 }, { "highFreq", 11000 }, { "attack", 2 }, { "release", 60 } }),
            preset ("Guitars", "Acoustic Guitar Smooth", { { "depth", 40 }, { "lowFreq", 1500 }, { "highFreq", 8000 } }),
            preset ("Guitars", "Electric Fizz Control", { { "depth", 55 }, { "lowFreq", 3000 }, { "highFreq", 10000 }, { "sharpness", 65 } }),
            preset ("Drums", "Cymbal Calm", { { "depth", 50 }, { "lowFreq", 5000 }, { "highFreq", 16000 }, { "attack", 2 } }),
            preset ("Drums", "Snare Ring Tamer", { { "depth", 55 }, { "lowFreq", 200 }, { "highFreq", 1200 }, { "sharpness", 85 }, { "selectivity", 70 } }),
            preset ("Keys", "Piano Resonance Smooth", { { "depth", 35 }, { "lowFreq", 300 }, { "highFreq", 5000 }, { "release", 250 } }),
            preset ("Mix Bus", "Mix Bus Gentle", { { "depth", 25 }, { "lowFreq", 1500 }, { "highFreq", 12000 }, { "mix", 70 } }),
            preset ("Mastering", "Master Harshness", { { "depth", 20 }, { "selectivity", 70 }, { "lowFreq", 2000 }, { "highFreq", 10000 }, { "mix", 60 } }),
            preset ("Creative", "Hear the Delta", { { "depth", 60 }, { "delta", 1 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<SootheProcessor> (sootheDescriptor()); };

        Rack::Info info;
        info.kind = Rack::Kind::soothe;
        info.lineId = {};
        info.help = "Soothe1 : choisis la ZONE (DE et À) où le son pique, puis monte la PROFONDEUR. L'écran montre en rouge les "
                    "fréquences calmées en ce moment. NETTETÉ : vise des pics plus fins. SÉLECTIVITÉ : ne touche que les pics "
                    "qui dépassent nettement. DELTA fait écouter ce qui est enlevé (on doit entendre seulement le dur). Retard "
                    "de 1024 échantillons, compensé par le studio."_fr;
        Rack::attach (d, std::move (info));
        return d;
    }();

    return d;
}

namespace Dyn
{
    float sootheReductionAt (Processor& p, float hz)
    {
        if (auto* s = dynamic_cast<SootheProcessor*> (&p))
            return s->reductionAt (hz);

        return 0.0f;
    }
}

} // namespace Fx
