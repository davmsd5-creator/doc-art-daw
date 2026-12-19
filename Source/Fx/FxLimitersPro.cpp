// =============================================================================
//  Les limiteurs de la famille Dynamique (phase 6, suite) : L-Pro, Limit 2, Maxim, SoftLimit.
//  Tous finissent par le limiteur à crête réelle de DOC ART (rien ne dépasse le plafond, crête réelle
//  mesurée 4 fois plus finement que les échantillons). Ce qui change : l'avance (lookahead), le relâchement
//  (fixe, ou qui suit la musique), l'écrêtage doux avant, l'accent sur les transitoires, le genou doux.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"
#include "Fx/FxLimiter.h"
#include "Fx/FxMultiband.h"

namespace Fx
{

namespace
{
    int I (const Descriptor& d, const char* id)     { const int i = d.indexOf (id); jassert (i >= 0); return i; }

    Preset preset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }

    /** Relâchement qui suit la musique : une baisse tenue relâche plus lentement (pas de pompage), un pic isolé vite. */
    struct AdaptiveRelease
    {
        void prepare (double sr)                    { coef = Dsp::timeCoef (sr, 0.3); slowGr = 0.0f; }
        void reset()                                { slowGr = 0.0f; }
        inline void push (float grDb) noexcept      { slowGr = grDb + (slowGr - grDb) * coef; }
        double seconds (double base, float amount) const    { return base * (1.0 + (double) amount * (double) slowGr / 3.0); }

        float coef = 0.0f, slowGr = 0.0f;
    };

    //==============================================================================
    /** La base commune : gain d'entrée, préparation (écrêtage, transitoires...), limiteur, trames de l'écran. */
    class LimiterBase  : public Processor
    {
    public:
        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;

            for (size_t i = 0; i < limiters.size(); ++i)
                limiters[i].prepare (sr, lookaheads[i]);

            adaptive.prepare (sr);
            frames.prepare (sr);
            gainSmoothing = Dsp::timeCoef (sr, 0.010);
            prepareExtra();
            reset();
        }

        void reset() override
        {
            for (auto& l : limiters)
                l.reset();

            adaptive.reset();
            first = true;
            current = -1;
            resetExtra();
        }

        int getLatencySamples() const override                  { return limiters.empty() ? 0 : limiters[0].getLatencySamples(); }
        int getLatencyFor (const float* p) const override       { return limiters[(size_t) chooseLimiter (p)].getLatencySamples(); }

    protected:
        /** Ce que chaque limiteur décide pour ce bloc. */
        struct Block
        {
            float gainDb = 0.0f, ceilingDb = -1.0f, clipKnee = 1.0f;
            double releaseSeconds = 0.1;
            float adaptiveAmount = 0.0f;
            int limiter = 0;
        };

        virtual Block configure (const float* p) noexcept = 0;
        virtual int chooseLimiter (const float* p) const = 0;
        virtual void prepareExtra() {}
        virtual void resetExtra() {}
        virtual void shape (float* /*s*/, int /*nc*/) noexcept {}    // avant le limiteur (transitoires, genou doux...)

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const auto b = configure (p);
            auto& lim = limiters[(size_t) juce::jlimit (0, (int) limiters.size() - 1, b.limiter)];

            if (b.limiter != current)
            {
                lim.reset();
                current = b.limiter;
            }

            lim.setCeilingDb (b.ceilingDb);
            lim.setReleaseSeconds (juce::jlimit (0.0005, 3.0, adaptive.seconds (b.releaseSeconds, b.adaptiveAmount)));
            const float target = dbToGain (b.gainDb), ceiling = dbToGain (b.ceilingDb);

            if (first)
            {
                gain = target;
                first = false;
            }

            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                gain = target + (gain - target) * gainSmoothing;
                float s[2] = { ch[0][i] * gain, nc > 1 ? ch[1][i] * gain : 0.0f };

                for (int c = 0; c < nc; ++c)
                    frames.addInput (std::abs (ch[c][i]));

                shape (s, nc);

                if (b.clipKnee < 0.999f)
                    for (int c = 0; c < nc; ++c)
                        s[c] = Dyn::softClip (s[c], ceiling, b.clipKnee);

                lim.processFrame (s, nc);

                for (int c = 0; c < nc; ++c)
                {
                    ch[c][i] = s[c];
                    frames.addOutput (std::abs (s[c]));
                }

                if (frames.count == frames.period - 1)
                {
                    const float red = -gainToDb (lim.takeMinGain());
                    adaptive.push (red);
                    frames.addReduction (red);
                    maxReduction = juce::jmax (maxReduction, red);
                }

                frames.tick (analyzer);
            }

            if (meters != nullptr)
                Meters::raise (meters->reduction, maxReduction);
        }

        double sr = 44100.0;
        std::vector<Dsp::TruePeakLimiter> limiters;
        std::vector<double> lookaheads;
        AdaptiveRelease adaptive;
        Rack::FrameWriter frames;
        float gain = 1.0f, gainSmoothing = 0.0f;
        bool first = true;
        int current = -1;
    };

    //==============================================================================
    // L-Pro : le limiteur moderne de mastering, 7 styles, avance 1 / 2 / 5 ms
    //==============================================================================
    struct LProStyle { float releaseMul, clipKnee, adaptive, marginDb; };

    const LProStyle& lproStyle (int i)
    {
        static const LProStyle styles[] = {
            { 1.6f, 1.00f, 0.6f, 0.0f },    // Transparent
            { 0.8f, 0.85f, 0.2f, 0.0f },    // Punchy : un peu d'écrêtage doux, les attaques passent
            { 0.6f, 1.00f, 1.0f, 0.0f },    // Dynamic : relâchement qui suit le plus la musique
            { 0.4f, 0.60f, 0.3f, 0.0f },    // Aggressive : écrêtage doux franc, relâchement court
            { 1.0f, 0.92f, 0.5f, 0.0f },    // Allround
            { 2.0f, 1.00f, 0.3f, 0.3f },    // Safe : 0,3 dB de marge en plus, relâchement long
            { 0.9f, 0.80f, 0.8f, 0.0f },    // Modern
        };

        return styles[juce::jlimit (0, 6, i)];
    }

    class LProProcessor  : public LimiterBase
    {
    public:
        explicit LProProcessor (const Descriptor& d)
            : gn (I (d, "gain")), ceil (I (d, "ceiling")), sty (I (d, "style")), look (I (d, "lookahead")), rel (I (d, "release"))
        {
            lookaheads = { 0.001, 0.002, 0.005 };
            limiters.resize (lookaheads.size());
        }

        int chooseLimiter (const float* p) const override   { return juce::jlimit (0, 2, juce::roundToInt (p[look])); }

        Block configure (const float* p) noexcept override
        {
            const auto& s = lproStyle (juce::roundToInt (p[sty]));
            Block b;
            b.gainDb = p[gn];
            b.ceilingDb = p[ceil] - s.marginDb;
            b.clipKnee = s.clipKnee;
            b.releaseSeconds = p[rel] / 1000.0 * s.releaseMul;
            b.adaptiveAmount = s.adaptive;
            b.limiter = chooseLimiter (p);
            return b;
        }

    private:
        int gn, ceil, sty, look, rel;
    };

    //==============================================================================
    // Limit 2 : simple et efficace, seuil (le gain monte d'autant), plafond, relâchement, ARC automatique
    //==============================================================================
    class Limit2Processor  : public LimiterBase
    {
    public:
        explicit Limit2Processor (const Descriptor& d)
            : thr (I (d, "threshold")), ceil (I (d, "ceiling")), rel (I (d, "release")), arc (I (d, "autoRelease"))
        {
            lookaheads = { 0.0015 };
            limiters.resize (1);
        }

        int chooseLimiter (const float*) const override     { return 0; }

        Block configure (const float* p) noexcept override
        {
            Block b;
            b.gainDb = -p[thr];
            b.ceilingDb = p[ceil];
            const bool automatic = p[arc] > 0.5f;
            b.releaseSeconds = automatic ? juce::jmax ((double) p[rel] / 1000.0, 0.030) : p[rel] / 1000.0;
            b.adaptiveAmount = automatic ? 1.0f : 0.0f;
            return b;
        }

    private:
        int thr, ceil, rel, arc;
    };

    //==============================================================================
    // Maxim : le maximiseur à modes, caractère (vitesse), accent sur les transitoires
    //==============================================================================
    struct MaximMode { int limiter; float clipKnee, adaptive; };

    const MaximMode& maximMode (int i)
    {
        static const MaximMode modes[] = {
            { 0, 1.00f, 0.8f },     // Clean : 5 ms d'avance, aucun écrêtage
            { 1, 0.90f, 0.6f },     // Balanced
            { 2, 0.65f, 0.4f },     // Loud : écrêtage doux avant le limiteur
            { 3, 0.85f, 0.2f },     // Fast : 1 ms d'avance
        };

        return modes[juce::jlimit (0, 3, i)];
    }

    class MaximProcessor  : public LimiterBase
    {
    public:
        explicit MaximProcessor (const Descriptor& d)
            : gn (I (d, "gain")), ceil (I (d, "ceiling")), md (I (d, "mode")), chr (I (d, "character")), tr (I (d, "transients")),
              bnd (I (d, "bands")), mx { I (d, "mx1"), I (d, "mx2"), I (d, "mx3") }
        {
            lookaheads = { 0.005, 0.003, 0.002, 0.001 };
            limiters.resize (lookaheads.size());
        }

        int chooseLimiter (const float* p) const override   { return maximMode (juce::roundToInt (p[md])).limiter; }

        Block configure (const float* p) noexcept override
        {
            const auto& m = maximMode (juce::roundToInt (p[md]));
            transientAmount = p[tr] / 100.0f;
            Block b;
            b.gainDb = p[gn];
            b.ceilingDb = p[ceil];
            b.clipKnee = m.clipKnee;
            b.releaseSeconds = 0.010 * std::pow (50.0, (double) p[chr] / 100.0);
            b.adaptiveAmount = m.adaptive;
            b.limiter = m.limiter;

            // Mode multibande (phase 7) : chaque bande a son compresseur avant le limiteur ; « Large » = comme avant
            numBands = juce::jlimit (1, 4, juce::roundToInt (p[bnd]) + 1);

            if (numBands > 1)
            {
                const float xs[] = { p[mx[0]], p[mx[1]], p[mx[2]] };
                float sorted[3] {};
                cross.set (xs, numBands);
                Mb::sanitize (xs, numBands - 1, sorted);
                bandThreshold = b.ceilingDb - 3.0f;
                bandRelease = Dsp::timeCoef (sr, juce::jmax (0.03, b.releaseSeconds * 2.0));

                for (int k = 0; k < numBands; ++k)
                    bandDetector[k] = Dsp::timeCoef (sr, juce::jlimit (0.002, 0.05, 1.5 / (double) (k == 0 ? 30.0f : sorted[k - 1])));
            }

            return b;
        }

        void prepareExtra() override
        {
            cross.prepare (sr);
            bandAttack = Dsp::timeCoef (sr, 0.002);
            fastA = Dsp::timeCoef (sr, 0.0005);
            fastR = Dsp::timeCoef (sr, 0.020);
            slowA = Dsp::timeCoef (sr, 0.030);
            slowR = Dsp::timeCoef (sr, 0.030);
        }

        void resetExtra() override
        {
            fast = slow = 0.0f;
            cross.reset();

            for (auto& f : followers)
                f.reset();
        }

        /** Les transitoires : le corps du son (ce qui tient) est baissé jusqu'à 6 dB, les attaques (le son monte
            plus vite que sa moyenne) passent entières. Après le limiteur, les attaques ressortent du reste. */
        void shape (float* s, int nc) noexcept override
        {
            shapeTransients (s, nc);

            if (numBands > 1)
                shapeBands (s, nc);
        }

        /** Les bandes : le grave qui pousse ne fait plus baisser les aigus (moins de pompage), chaque zone est tenue à part. */
        void shapeBands (float* s, int nc) noexcept
        {
            float bl[Mb::maxBands], br[Mb::maxBands];
            cross.process (s[0], 0, bl);

            if (nc > 1)     cross.process (s[1], 1, br);
            else            std::copy (bl, bl + numBands, br);

            float l = 0.0f, r = 0.0f;

            for (int b = 0; b < numBands; ++b)
            {
                auto& fol = followers[(size_t) b];
                const float level = fol.detect (juce::jmax (std::abs (bl[b]), std::abs (br[b])), bandDetector[b]);
                const float g = dbToGain (fol.smooth (Dsp::compressorGainDb (level, bandThreshold, 4.0f, 6.0f), bandAttack, bandRelease, true));
                l += bl[b] * g;
                r += br[b] * g;
            }

            s[0] = l;

            if (nc > 1)
                s[1] = r;
        }

        void shapeTransients (float* s, int nc) noexcept
        {
            if (transientAmount <= 0.0f)
                return;

            const float x = nc > 1 ? juce::jmax (std::abs (s[0]), std::abs (s[1])) : std::abs (s[0]);
            fast = x + (fast - x) * (x > fast ? fastA : fastR);
            slow = x + (slow - x) * (x > slow ? slowA : slowR);
            const float diff = juce::jlimit (0.0f, 6.0f, gainToDb (fast + 1.0e-9f) - gainToDb (slow + 1.0e-9f));
            const float g = dbToGain (-(6.0f - diff) * transientAmount);

            for (int c = 0; c < nc; ++c)
                s[c] *= g;
        }

    private:
        int gn, ceil, md, chr, tr, bnd, mx[3];
        float transientAmount = 0.0f, fast = 0.0f, slow = 0.0f, fastA = 0.0f, fastR = 0.0f, slowA = 0.0f, slowR = 0.0f;
        int numBands = 1;
        Mb::Crossover cross;
        std::array<Mb::BandFollower, 4> followers;
        float bandDetector[4] {}, bandThreshold = -4.0f, bandAttack = 0.0f, bandRelease = 0.0f;
    };

    //==============================================================================
    // SoftLimit : genou doux réglable avant le limiteur, timbre clair ou chaud
    //==============================================================================
    class SoftLimitProcessor  : public LimiterBase
    {
    public:
        explicit SoftLimitProcessor (const Descriptor& d)
            : gn (I (d, "gain")), ceil (I (d, "ceiling")), soft (I (d, "softness")), rel (I (d, "release")), sty (I (d, "style"))
        {
            lookaheads = { 0.002 };
            limiters.resize (1);
        }

        int chooseLimiter (const float*) const override     { return 0; }

        Block configure (const float* p) noexcept override
        {
            knee = 0.5f + p[soft] * 0.08f;
            ceilingDb = p[ceil];
            warm = p[sty] > 0.5f;
            env.setTimes (sr, 0.001, p[rel] / 1000.0);
            Block b;
            b.gainDb = p[gn];
            b.ceilingDb = p[ceil];
            b.releaseSeconds = p[rel] / 1000.0;
            b.adaptiveAmount = 0.4f;
            return b;
        }

        void resetExtra() override      { env.value = 0.0f; }

        void shape (float* s, int nc) noexcept override
        {
            const float x = nc > 1 ? juce::jmax (std::abs (s[0]), std::abs (s[1])) : std::abs (s[0]);
            const float g = dbToGain (Dsp::compressorGainDb (gainToDb (env.process (x)), ceilingDb - knee * 0.5f, 50.0f, knee));

            for (int c = 0; c < nc; ++c)
            {
                s[c] *= g;

                if (warm)
                    s[c] = Dyn::satTube (s[c], 0.6f);
            }
        }

    private:
        int gn, ceil, soft, rel, sty;
        Dsp::Envelope env;
        float knee = 4.0f, ceilingDb = -0.3f;
        bool warm = false;
    };

    //==============================================================================
    Rack::Info limiterInfo (juce::String help)
    {
        Rack::Info info;
        info.kind = Rack::Kind::limiter;
        info.lineId = "ceiling";
        info.help = std::move (help);
        return info;
    }
}

//==============================================================================
const Descriptor& lproDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartLPro";
        d.name = d.shortName = "L-Pro";
        d.menuHint = "limiteur de mastering moderne, 7 styles, crête réelle"_fr;
        d.category = "Dynamique";
        d.tagline = "Rien ne dépasse le PLAFOND (crête réelle). GAIN pousse le son ; le STYLE choisit comment."_fr;
        d.params = {
            db ("gain", "Gain", "GAIN", 0.0f, 30.0f, 0.0f),
            db ("ceiling", "Plafond (crête réelle)"_fr, "PLAFOND", -12.0f, 0.0f, -1.0f),
            choice ("style", "Style", "STYLE", { "Transparent", "Punchy", "Dynamic", "Aggressive", "Allround", "Safe", "Modern" }, 0),
            choice ("lookahead", "Avance (lookahead)", "AVANCE", { "1 ms", "2 ms", "5 ms" }, 1),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 1.0f, 1000.0f, 100.0f, 100.0f, 0),
            Dyn::themeParam (3),
        };
        d.params[3].instant = true;
        d.sections = {
            { "NIVEAU", { "gain", "ceiling", "release" } },
            { "STYLE", { "style" } },
            { "AVANCE", { "lookahead" } },
        };
        d.presets = {
            preset ("Mastering", "Streaming -1 dBTP", { { "gain", 4 }, { "ceiling", -1 }, { "style", 0 }, { "theme", 3 } }),
            preset ("Mastering", "Loud Modern Master", { { "gain", 9 }, { "ceiling", -1 }, { "style", 6 }, { "release", 60 }, { "theme", 1 } }),
            preset ("Mastering", "Afrobeat Master", { { "gain", 7 }, { "ceiling", -1 }, { "style", 1 }, { "release", 80 }, { "theme", 2 } }),
            preset ("Mastering", "Dynamic Master", { { "gain", 5 }, { "ceiling", -1 }, { "style", 2 }, { "release", 150 } }),
            preset ("Mastering", "Safe Broadcast", { { "gain", 3 }, { "ceiling", -2 }, { "style", 5 }, { "release", 200 } }),
            preset ("Mix Bus", "Mix Bus Safety", { { "gain", 0 }, { "ceiling", -0.5f }, { "style", 4 }, { "release", 100 } }),
            preset ("Vocals", "Vocal Peak Catcher", { { "gain", 3 }, { "ceiling", -3 }, { "style", 0 }, { "release", 50 } }),
            preset ("Drums", "Drum Bus Loud", { { "gain", 6 }, { "ceiling", -1 }, { "style", 3 }, { "release", 30 }, { "lookahead", 0 } }),
            preset ("Bass", "Bass Peak Control", { { "gain", 4 }, { "ceiling", -2 }, { "style", 4 }, { "release", 120 } }),
            preset ("Creative", "Brickwall Smash", { { "gain", 18 }, { "ceiling", -1 }, { "style", 3 }, { "release", 20 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<LProProcessor> (lproDescriptor()); };
        d.latencyCanChange = true;
        Rack::attach (d, limiterInfo (
            "L-Pro : règle d'abord le PLAFOND (-1 dB pour le streaming), puis monte le GAIN en écoutant. L'écran montre les crêtes "
            "baissées en rouge. Styles : Transparent (le plus propre), Punchy et Aggressive (plus fort), Dynamic (garde la vie), "
            "Safe (marge en plus). AVANCE : 5 ms = plus doux, 1 ms = plus rapide."_fr));
        return d;
    }();

    return d;
}

const Descriptor& limit2Descriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartLimit2";
        d.name = d.shortName = "Limit 2";
        d.menuHint = "limiteur classique, simple et efficace";
        d.category = "Dynamique";
        d.tagline = "Baisse le SEUIL : le son monte d'autant, sans jamais passer le PLAFOND."_fr;
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -30.0f, 0.0f, 0.0f),
            db ("ceiling", "Plafond (crête réelle)"_fr, "PLAFOND", -12.0f, 0.0f, -0.3f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 0.1f, 1000.0f, 10.0f, 50.0f),
            toggle ("autoRelease", "Relâchement automatique"_fr, "AUTO", true),
            Dyn::themeParam (1),
        };
        d.sections = { { "LIMITEUR", { "threshold", "ceiling", "release", "autoRelease" } } };
        d.presets = {
            preset ("Mastering", "Master Loudness", { { "threshold", -6 }, { "ceiling", -1 }, { "theme", 1 } }),
            preset ("Mastering", "Master Gentle", { { "threshold", -3 }, { "ceiling", -1 } }),
            preset ("Mastering", "Club Loud", { { "threshold", -9 }, { "ceiling", -0.3f }, { "theme", 8 } }),
            preset ("Mix Bus", "Mix Bus Peak Guard", { { "threshold", -1 }, { "ceiling", -0.5f } }),
            preset ("Vocals", "Vocal Limiter", { { "threshold", -4 }, { "ceiling", -3 }, { "release", 20 } }),
            preset ("Drums", "Drum Peak Shave", { { "threshold", -5 }, { "ceiling", -1 }, { "release", 5 }, { "autoRelease", 0 } }),
            preset ("Bass", "Bass Limiter", { { "threshold", -4 }, { "ceiling", -2 }, { "release", 60 } }),
            preset ("Keys", "Keys Peak Guard", { { "threshold", -2 }, { "ceiling", -1 } }),
            preset ("Creative", "Squash Everything", { { "threshold", -18 }, { "ceiling", -1 }, { "release", 1 }, { "autoRelease", 0 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<Limit2Processor> (limit2Descriptor()); };
        Rack::attach (d, limiterInfo (
            "Limit 2 : baisse le SEUIL, le son monte d'autant et le PLAFOND n'est jamais dépassé. AUTO : le relâchement suit la "
            "musique (conseillé). Sans AUTO, un relâchement court est plus fort mais peut déformer les graves."_fr));
        return d;
    }();

    return d;
}

const Descriptor& maximDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartMaxim";
        d.name = d.shortName = "Maxim";
        d.menuHint = "maximiseur à modes intelligents"_fr;
        d.category = "Dynamique";
        d.tagline = "Monte le volume au maximum : MODE choisit le compromis, CARACTÈRE la vitesse, TRANSITOIRES garde le punch."_fr;
        d.params = {
            db ("gain", "Gain", "GAIN", 0.0f, 24.0f, 0.0f),
            db ("ceiling", "Plafond (crête réelle)"_fr, "PLAFOND", -12.0f, 0.0f, -1.0f),
            choice ("mode", "Mode", "MODE", { "Clean", "Balanced", "Loud", "Fast" }, 1),
            percent ("character", "Caractère (rapide à lent)"_fr, "CARACTÈRE"_fr, 0.0f, 100.0f, 50.0f),
            percent ("transients", "Transitoires (punch gardé)"_fr, "TRANSITOIRES", 0.0f, 100.0f, 0.0f),
            Dyn::themeParam (2),
            // Phase 7 : le mode multibande (ajouté à la fin : les anciens projets s'ouvrent en « Large », comme avant)
            choice ("bands", "Bandes (Large = une seule)", "BANDES", { "Large", "2", "3", "4" }, 0),
            hz ("mx1", "Séparation 1"_fr, "SÉP. 1"_fr, 40.0f, 16000.0f, 150.0f, 1000.0f),
            hz ("mx2", "Séparation 2"_fr, "SÉP. 2"_fr, 40.0f, 16000.0f, 1500.0f, 1000.0f),
            hz ("mx3", "Séparation 3"_fr, "SÉP. 3"_fr, 40.0f, 16000.0f, 6000.0f, 1000.0f),
        };
        d.params[2].instant = true;
        d.sections = {
            { "NIVEAU", { "gain", "ceiling" } },
            { "MODE", { "mode" } },
            { "CARACTÈRE"_fr, { "character", "transients" } },
            { "MULTIBANDE", { "bands", "mx1", "mx2", "mx3" } },
        };
        d.presets = {
            preset ("Mastering", "Streaming Balanced", { { "gain", 5 }, { "ceiling", -1 }, { "mode", 1 }, { "theme", 2 } }),
            preset ("Mastering", "Clean and Open", { { "gain", 4 }, { "ceiling", -1 }, { "mode", 0 }, { "character", 70 } }),
            preset ("Mastering", "Loud Pop", { { "gain", 9 }, { "ceiling", -1 }, { "mode", 2 }, { "character", 40 }, { "transients", 30 }, { "theme", 1 } }),
            preset ("Mastering", "Afrobeat Punch", { { "gain", 7 }, { "ceiling", -1 }, { "mode", 1 }, { "character", 35 }, { "transients", 50 } }),
            preset ("Mastering", "Hip-Hop Heavy", { { "gain", 10 }, { "ceiling", -1 }, { "mode", 2 }, { "character", 25 }, { "transients", 40 }, { "theme", 8 } }),
            preset ("Mix Bus", "Mix Preview Loud", { { "gain", 6 }, { "ceiling", -1 }, { "mode", 3 } }),
            preset ("Drums", "Drum Bus Maximize", { { "gain", 6 }, { "ceiling", -1 }, { "mode", 3 }, { "transients", 60 } }),
            preset ("Vocals", "Vocal Stem Loud", { { "gain", 4 }, { "ceiling", -2 }, { "mode", 0 }, { "character", 60 } }),
            preset ("Creative", "Maximum Pressure", { { "gain", 18 }, { "ceiling", -1 }, { "mode", 2 }, { "character", 10 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<MaximProcessor> (maximDescriptor()); };
        d.latencyCanChange = true;
        auto info = limiterInfo (
            "Maxim : monte le GAIN jusqu'au volume voulu. Clean = le plus propre, Balanced = le choix de tous les jours, "
            "Loud = le plus fort, Fast = moins de retard. CARACTÈRE : à gauche plus rapide (plus fort), à droite plus lent "
            "(plus doux). TRANSITOIRES garde le claquant de la batterie. BANDES : Large = un seul limiteur ; 2 à 4 = chaque "
            "zone (graves, médiums, aigus) est tenue à part avant le limiteur, les graves ne font plus pomper les aigus. "
            "SÉP. = où les bandes se séparent."_fr);
        info.bands.count = 4;
        info.bands.handles = { "mx1", "mx2", "mx3" };
        const int bandsIndex = d.indexOf ("bands");
        info.bands.active = [bandsIndex] (const float* p) { return juce::roundToInt (p[bandsIndex]) + 1; };
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

const Descriptor& softLimitDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartSoftLimit";
        d.name = d.shortName = "SoftLimit";
        d.menuHint = "limiteur haut de gamme à genou doux"_fr;
        d.category = "Dynamique";
        d.tagline = "Genou doux : le son est arrondi avant le plafond, très naturel. Clair ou Chaud."_fr;
        d.params = {
            db ("gain", "Gain", "GAIN", 0.0f, 24.0f, 0.0f),
            db ("ceiling", "Plafond (crête réelle)"_fr, "PLAFOND", -12.0f, 0.0f, -0.3f),
            percent ("softness", "Douceur (genou)", "DOUCEUR", 0.0f, 100.0f, 50.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 1000.0f, 150.0f, 150.0f, 0),
            choice ("style", "Timbre", "TIMBRE", { "Clair", "Chaud" }, 0),
            Dyn::themeParam (4),
        };
        d.sections = {
            { "NIVEAU", { "gain", "ceiling" } },
            { "DOUCEUR"_fr, { "softness", "release", "style" } },
        };
        d.presets = {
            preset ("Mastering", "Hi-Fi Master", { { "gain", 4 }, { "ceiling", -1 }, { "softness", 60 }, { "theme", 4 } }),
            preset ("Mastering", "Warm Master", { { "gain", 5 }, { "ceiling", -1 }, { "softness", 70 }, { "style", 1 } }),
            preset ("Mastering", "Acoustic Master", { { "gain", 3 }, { "ceiling", -1 }, { "softness", 80 }, { "release", 300 } }),
            preset ("Mix Bus", "Mix Soft Ceiling", { { "gain", 2 }, { "ceiling", -0.5f }, { "softness", 50 } }),
            preset ("Vocals", "Vocal Soft Limit", { { "gain", 3 }, { "ceiling", -3 }, { "softness", 70 }, { "release", 80 } }),
            preset ("Bass", "Bass Round Limit", { { "gain", 3 }, { "ceiling", -2 }, { "softness", 60 }, { "style", 1 } }),
            preset ("Keys", "Piano Peak Soft", { { "gain", 2 }, { "ceiling", -1 }, { "softness", 90 }, { "release", 250 } }),
            preset ("Creative", "Warm Pressure", { { "gain", 12 }, { "ceiling", -1 }, { "softness", 100 }, { "style", 1 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<SoftLimitProcessor> (softLimitDescriptor()); };
        Rack::attach (d, limiterInfo (
            "SoftLimit : le son est arrondi en douceur avant le PLAFOND (DOUCEUR = largeur de l'arrondi), puis un limiteur à crête "
            "réelle garantit que rien ne dépasse. Chaud ajoute une légère couleur de lampe."_fr));
        return d;
    }();

    return d;
}

} // namespace Fx
