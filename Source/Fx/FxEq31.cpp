// =============================================================================
//  EQ 31 bandes (phase 8) : l'égaliseur graphique, un curseur par tiers d'octave (20 Hz à 20 kHz, fréquences
//  normalisées ISO). En plus de l'EQ Pro D 4, pas à sa place. COURBE : Q constant (chaque curseur garde sa
//  largeur) ou Q proportionnel (plus large aux petits réglages, comme beaucoup d'égaliseurs graphiques de scène).
//  PLAGE : ± 12 ou ± 6 dB pour toute la course des curseurs (plus fin).
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"
#include "Fx/FxEqScreen.h"

namespace Fx
{

namespace
{
    constexpr int numSliders = 31;

    const float isoFreqs[numSliders] = { 20, 25, 31.5f, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800,
                                         1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 };

    juce::String gid (int k)    { return "g" + juce::String (k + 1).paddedLeft ('0', 2); }

    juce::String freqName (float f)
    {
        return f < 1000.0f ? commaNumber (f, f < 100.0f && f != std::round (f) ? 1 : 0) + " Hz"
                           : commaNumber (f / 1000.0f, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (",") + " kHz";
    }

    /** La largeur d'un curseur : un tiers d'octave (Q 4,32), ou proportionnelle au réglage. */
    double qFor (int mode, float gainDb)
    {
        return mode == 0 ? 4.32 : 0.9 + 3.4 * juce::jmin (1.0, std::abs ((double) gainDb) / 12.0);
    }

    struct Idx31
    {
        int gains[numSliders] {};
        int qMode = -1, range = -1;

        Idx31() = default;
        explicit Idx31 (const Descriptor& d)
        {
            for (int k = 0; k < numSliders; ++k)
                gains[k] = d.indexOf (gid (k));

            qMode = d.indexOf ("qMode");
            range = d.indexOf ("range");
        }

        float scale (const float* p) const      { return range >= 0 && juce::roundToInt (p[range]) == 0 ? 0.5f : 1.0f; }
        int mode (const float* p) const         { return qMode >= 0 ? juce::roundToInt (p[qMode]) : 0; }

        float response (const float* p, double f, double sr = Eq::displaySampleRate) const
        {
            double db = 0.0;
            const float s = scale (p);

            for (int k = 0; k < numSliders; ++k)
            {
                const float g = p[gains[k]] * s;

                if (std::abs (g) > 0.005f)
                    db += Eq::dbAt (Dsp::peak (sr, isoFreqs[k], qFor (mode (p), g), g), f, sr);
            }

            return (float) db;
        }
    };

    class Eq31Processor  : public Processor
    {
    public:
        explicit Eq31Processor (const Idx31& i) : idx (i) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;

            for (auto& b : bands)
                b.gain.prepare (sr, 0.02);

            reset();
        }

        void reset() override
        {
            for (auto& b : bands)
            {
                b.filter.reset();
                b.active = false;
                b.designed = -1000.0f;
            }

            snap = true;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const float s = idx.scale (p);
            const int mode = idx.mode (p);
            nc = juce::jmin (nc, 2);

            for (int pos = 0; pos < n; pos += 32)
            {
                const int len = juce::jmin (32, n - pos);

                for (int k = 0; k < numSliders; ++k)
                {
                    auto& b = bands[(size_t) k];
                    const float target = p[idx.gains[k]] * s;

                    if (snap)   b.gain.snap (target);
                    else        b.gain.advance (target, len);

                    const float g = b.gain.current;

                    if (std::abs (g) < 0.005f && std::abs (target) < 0.005f)
                    {
                        b.active = false;
                        continue;
                    }

                    if (! b.active)
                    {
                        b.filter.reset();
                        b.active = true;
                        b.designed = -1000.0f;
                    }

                    if (std::abs (g - b.designed) > 1.0e-4f || mode != b.mode)
                    {
                        b.filter.c = Dsp::peak (sr, isoFreqs[k], qFor (mode, g), g);
                        b.designed = g;
                        b.mode = mode;
                    }

                    for (int c = 0; c < nc; ++c)
                    {
                        float* d = ch[c] + pos;

                        for (int i = 0; i < len; ++i)
                            d[i] = b.filter.process (d[i], c);
                    }
                }

                snap = false;
            }
        }

    private:
        struct Band
        {
            Dsp::Biquad filter;
            Dsp::Smoother gain;
            float designed = -1000.0f;
            int mode = -1;
            bool active = false;
        };

        const Idx31 idx;
        std::array<Band, numSliders> bands;
        double sr = 44100.0;
        bool snap = true;
    };

    /** Un réglage d'usine : quelques points (fréquence, dB), les curseurs entre eux suivent en douceur. */
    Preset curve (const char* category, const char* name, std::vector<std::pair<float, float>> points, std::vector<std::pair<juce::String, float>> extra = {})
    {
        std::vector<std::pair<juce::String, float>> values;

        for (int k = 0; k < numSliders; ++k)
        {
            const double lf = std::log2 (isoFreqs[k]);
            double v = 0.0;

            if (! points.empty())
            {
                if (lf <= std::log2 (points.front().first))         v = points.front().second;
                else if (lf >= std::log2 (points.back().first))     v = points.back().second;
                else
                    for (size_t j = 0; j + 1 < points.size(); ++j)
                    {
                        const double a = std::log2 (points[j].first), b = std::log2 (points[j + 1].first);

                        if (lf >= a && lf <= b)
                            v = points[j].second + (points[j + 1].second - points[j].second) * (lf - a) / (b - a);
                    }
            }

            values.push_back ({ gid (k), (float) std::round (v * 2.0) / 2.0f });
        }

        values.insert (values.end(), extra.begin(), extra.end());
        return { name, std::move (values), category };
    }
}

//==============================================================================
const Descriptor& eq31Descriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartEq31";
        d.name = d.shortName = "EQ 31 bandes";
        d.menuHint = "égaliseur graphique, un curseur par tiers d'octave"_fr;
        d.category = "EQ";
        d.tagline = "Un curseur par tiers d'octave : glisse-le, ou glisse en travers pour dessiner la courbe. Double-clic = 0 dB."_fr;

        for (int k = 0; k < numSliders; ++k)
            d.params.push_back (db (gid (k), freqName (isoFreqs[k]), freqName (isoFreqs[k]), -12.0f, 12.0f, 0.0f));

        d.params.push_back (choice ("qMode", "Largeur des curseurs", "COURBE", { "Q constant", "Q proportionnel" }, 0));
        d.params.push_back (choice ("range", "Plage des curseurs", "PLAGE", { "± 6 dB"_fr, "± 12 dB"_fr }, 1));
        d.params.push_back (Dyn::themeParam (5));

        d.sections = { { "COURBE", { "qMode" } }, { "PLAGE", { "range" } } };

        d.presets = {
            curve ("Vocals", "Vocal Clarity", { { 80, -2 }, { 160, 0 }, { 315, -2.5f }, { 630, 0 }, { 3150, 2.5f }, { 6300, 1 }, { 12500, 2.5f } }),
            curve ("Vocals", "Vocal Warmth", { { 63, 0 }, { 200, 2 }, { 500, 0 }, { 3150, -1.5f }, { 8000, 0 } }),
            curve ("Vocals", "Vocal De-Mud", { { 125, 0 }, { 250, -3 }, { 400, -3 }, { 800, 0 } }),
            curve ("Drums", "Drum Room Scoop", { { 50, 2 }, { 100, 1 }, { 400, -3 }, { 1000, -1 }, { 5000, 2 }, { 10000, 2 } }),
            curve ("Bass", "Bass Definition", { { 31.5f, -3 }, { 63, 2 }, { 125, 0 }, { 250, -2 }, { 800, 2 }, { 2000, 1 }, { 5000, 0 } }),
            curve ("Guitars", "Guitar Bite", { { 100, -3 }, { 200, 0 }, { 2000, 2 }, { 3150, 3 }, { 6300, 0 } }),
            curve ("Keys", "Keys Sparkle", { { 250, -1 }, { 1000, 0 }, { 8000, 2 }, { 12500, 3 } }),
            curve ("Mix Bus", "Mix Bus Smile", { { 40, 2 }, { 100, 1 }, { 1000, -1 }, { 8000, 1 }, { 16000, 2 } }),
            curve ("Mastering", "Master Loudness Contour", { { 31.5f, 1.5f }, { 80, 1 }, { 250, 0 }, { 2500, -0.5f }, { 10000, 0.5f }, { 16000, 1 } },
                   { { "range", 0 }, { "theme", 3 } }),
            curve ("Creative", "Telephone Band", { { 250, -12 }, { 500, -6 }, { 1000, 4 }, { 2000, 4 }, { 3150, -6 }, { 5000, -12 } }, { { "theme", 8 } }),
            curve ("Creative", "Old Radio", { { 200, -10 }, { 400, -2 }, { 1250, 3 }, { 2500, 1 }, { 4000, -8 }, { 8000, -12 } },
                   { { "qMode", 1 }, { "theme", 8 } }),
        };

        const Idx31 idx (d);
        d.createProcessor = [idx] { return std::make_unique<Eq31Processor> (idx); };

        Rack::Info info;
        info.kind = Rack::Kind::equalizer;
        info.width = 1000;
        info.height = 600;
        info.help = "EQ 31 bandes : un curseur par tiers d'octave, de 20 Hz à 20 kHz.\n\n"
                    "Écran : clic ou glisser sur un curseur = son niveau ; glisser en travers = dessiner la courbe d'un geste ; "
                    "Maj = réglage fin ; double-clic = 0 dB ; molette = ± 0,5 dB ; clic droit = tout à plat ou inverser.\n"
                    "La ligne : la vraie courbe (les bandes voisines se mélangent un peu, comme sur un égaliseur graphique).\n"
                    "COURBE : Q constant ou proportionnel (plus large aux petits réglages). PLAGE : ± 12 ou ± 6 dB pour toute la course."_fr;

        juce::StringArray ids;
        std::vector<float> freqs;

        for (int k = 0; k < numSliders; ++k)
        {
            ids.add (gid (k));
            freqs.push_back (isoFreqs[k]);
        }

        info.screen = [idx, ids, freqs] (EditorHost& h) -> std::unique_ptr<Rack::Screen>
        {
            return std::make_unique<Eq::GraphicScreen> (h, ids, freqs, "range", [idx] (const float* p, double f) { return idx.response (p, f); });
        };

        Rack::attach (d, info);
        return d;
    }();

    return d;
}

} // namespace Fx
