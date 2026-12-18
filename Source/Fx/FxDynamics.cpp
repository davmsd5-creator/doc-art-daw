// =============================================================================
//  Les effets de dynamique DOC ART (V6, étape 2)
//  Compresseur, Gate / Expander, De-Esser, Transient Shaper, Limiteur / Maximiseur.
//  Tous liés en stéréo (les deux canaux baissent ensemble : l'image ne bouge pas).
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDsp.h"
#include "Fx/FxDisplays.h"
#include "Fx/FxLimiter.h"

namespace Fx
{

namespace
{
    /** Les indices des paramètres, trouvés une fois pour toutes. */
    struct Index
    {
        explicit Index (const Descriptor& d) : desc (d) {}
        int operator() (const char* id) const   { const int i = desc.indexOf (id); jassert (i >= 0); return i; }
        const Descriptor& desc;
    };

    float param (EditorHost& h, const char* id)
    {
        auto* p = h.getParam (id);
        return p != nullptr ? p->get() : 0.0f;
    }

    //==============================================================================
    // Compresseur
    //==============================================================================
    class CompProcessor  : public Processor
    {
    public:
        explicit CompProcessor (const Descriptor& d)
        {
            Index i (d);
            thr = i ("threshold"); rat = i ("ratio"); att = i ("attack"); rel = i ("release"); autoRel = i ("autoRelease");
            kn = i ("knee"); det = i ("detection"); hpf = i ("sidechainHpf"); mk = i ("makeup"); autoMk = i ("autoMakeup"); mx = i ("mix");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            rmsCoef = Dsp::timeCoef (sr, 0.010);
            sustainCoef = Dsp::timeCoef (sr, 0.4);
            reset();
        }

        void reset() override
        {
            filter.reset();
            ms = 0.0f;
            grDb = 0.0f;
            sustained = 0.0f;
            designedHpf = -1.0f;
        }

        static float autoMakeupDb (float threshold, float ratio, float knee)
        {
            return -0.5f * Dsp::compressorGainDb (-10.0f, threshold, ratio, knee);
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const float threshold = p[thr], ratio = p[rat], knee = p[kn], mix = p[mx] / 100.0f;
            const bool rms = p[det] > 0.5f, autoRelease = p[autoRel] > 0.5f;
            const float aCoef = Dsp::timeCoef (sr, p[att] / 1000.0);
            const float rFixed = Dsp::timeCoef (sr, p[rel] / 1000.0);
            const float makeup = p[mk] + (p[autoMk] > 0.5f ? autoMakeupDb (threshold, ratio, knee) : 0.0f);

            if (p[hpf] != designedHpf)
            {
                filter.c = Dsp::highPass (sr, p[hpf], 0.7071);
                designedHpf = p[hpf];
            }

            const bool filtering = p[hpf] > 21.0f;
            float maxReduction = 0.0f, level = -120.0f;

            for (int i = 0; i < n; ++i)
            {
                float d = 0.0f;

                for (int c = 0; c < nc; ++c)
                {
                    const float x = ch[c][i];
                    d = juce::jmax (d, std::abs (filtering ? filter.process (x, c) : x));
                }

                if (rms)
                {
                    ms = d * d + (ms - d * d) * rmsCoef;
                    level = ms > 1.0e-12f ? 10.0f * std::log10 (ms) : -120.0f;
                }
                else
                {
                    level = gainToDb (d);
                }

                const float target = Dsp::compressorGainDb (level, threshold, ratio, knee);
                float rCoef = rFixed;

                if (autoRelease)
                {
                    // Relâchement selon la musique : court après un coup isolé, long quand ça compresse sans arrêt
                    sustained = -grDb + (sustained + grDb) * sustainCoef;
                    const float hold = juce::jlimit (0.0f, 1.0f, sustained / juce::jmax (0.5f, -grDb + 0.5f));
                    rCoef = Dsp::timeCoef (sr, (0.4 + 2.6 * hold) * p[rel] / 1000.0);
                }

                grDb = target + (grDb - target) * (target < grDb ? aCoef : rCoef);
                const float g = dbToGain (grDb + makeup);
                const float k = 1.0f + mix * (g - 1.0f);

                for (int c = 0; c < nc; ++c)
                    ch[c][i] *= k;

                maxReduction = juce::jmax (maxReduction, -grDb);
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[0] = level;
            }
        }

    private:
        int thr, rat, att, rel, autoRel, kn, det, hpf, mk, autoMk, mx;
        double sr = 44100.0;
        Dsp::Biquad filter;
        float ms = 0.0f, grDb = 0.0f, sustained = 0.0f, rmsCoef = 0.0f, sustainCoef = 0.0f, designedHpf = -1.0f;
    };

    //==============================================================================
    // Gate / Expander
    //==============================================================================
    class GateProcessor  : public Processor
    {
    public:
        explicit GateProcessor (const Descriptor& d)
        {
            Index i (d);
            mode = i ("mode"); thr = i ("threshold"); rat = i ("ratio"); rng = i ("range"); hys = i ("hysteresis");
            att = i ("attack"); hld = i ("hold"); rel = i ("release"); khp = i ("keyHpf"); klp = i ("keyLpf");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            detectorRelease = Dsp::timeCoef (sr, 0.008);
            reset();
        }

        void reset() override
        {
            hp.reset();
            lp.reset();
            env = 0.0f;
            gainDb = 0.0f;
            open = false;
            holdCount = 0;
            designedHp = designedLp = -1.0f;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const bool gate = p[mode] < 0.5f;
            const float threshold = p[thr], range = p[rng], hysteresis = p[hys];
            const float aCoef = Dsp::timeCoef (sr, p[att] / 1000.0), rCoef = Dsp::timeCoef (sr, p[rel] / 1000.0);
            const int holdSamples = (int) (p[hld] / 1000.0 * sr);

            if (p[khp] != designedHp)
            {
                hp.c = Dsp::highPass (sr, p[khp], 0.7071);
                designedHp = p[khp];
            }

            if (p[klp] != designedLp)
            {
                lp.c = Dsp::lowPass (sr, juce::jmin ((double) p[klp], 0.45 * sr), 0.7071);
                designedLp = p[klp];
            }

            const bool useHp = p[khp] > 21.0f, useLp = p[klp] < 19900.0f;
            float maxReduction = 0.0f, level = -120.0f;

            for (int i = 0; i < n; ++i)
            {
                float d = 0.0f;

                for (int c = 0; c < nc; ++c)
                {
                    float k = ch[c][i];

                    if (useHp)  k = hp.process (k, c);
                    if (useLp)  k = lp.process (k, c);

                    d = juce::jmax (d, std::abs (k));
                }

                env = d > env ? d : d + (env - d) * detectorRelease;
                level = gainToDb (env);
                float target;

                if (gate)
                {
                    if (level > threshold)
                    {
                        open = true;
                        holdCount = holdSamples;
                    }
                    else if (level < threshold - hysteresis)
                    {
                        if (holdCount > 0)
                            --holdCount;
                        else
                            open = false;
                    }

                    target = open ? 0.0f : -range;
                }
                else
                {
                    if (level > threshold)
                        holdCount = holdSamples;

                    target = holdCount > 0 ? 0.0f : Dsp::expanderGainDb (level, threshold, p[rat], 6.0f, range);

                    if (holdCount > 0)
                        --holdCount;

                    open = target > -0.5f;
                }

                gainDb = target + (gainDb - target) * (target > gainDb ? aCoef : rCoef);
                const float g = dbToGain (gainDb);

                for (int c = 0; c < nc; ++c)
                    ch[c][i] *= g;

                maxReduction = juce::jmax (maxReduction, -gainDb);
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[0] = level;
                meters->values[1] = open ? 1.0f : 0.0f;
            }
        }

    private:
        int mode, thr, rat, rng, hys, att, hld, rel, khp, klp;
        double sr = 44100.0;
        Dsp::Biquad hp, lp;
        float env = 0.0f, gainDb = 0.0f, detectorRelease = 0.0f, designedHp = -1.0f, designedLp = -1.0f;
        bool open = false;
        int holdCount = 0;
    };

    //==============================================================================
    // De-Esser
    //==============================================================================
    class DeEsserProcessor  : public Processor
    {
    public:
        explicit DeEsserProcessor (const Descriptor& d)
        {
            Index i (d);
            frq = i ("frequency"); thr = i ("threshold"); rng = i ("range"); mode = i ("mode"); det = i ("detection");
            rel = i ("release"); lst = i ("listen");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            attackCoef = Dsp::timeCoef (sr, 0.0005);
            fullEnv.setTimes (sr, 0.005, 0.080);
            reset();
        }

        void reset() override
        {
            split.reset();
            sibEnv.value = fullEnv.value = 0.0f;
            grDb = 0.0f;
            designed = -1.0f;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            if (p[frq] != designed)
            {
                split.c = Dsp::lowPass (sr, p[frq], 0.7071);
                designed = p[frq];
            }

            sibEnv.setTimes (sr, 0.0003, p[rel] / 1000.0);
            const float threshold = p[thr], range = p[rng], rCoef = Dsp::timeCoef (sr, p[rel] / 1000.0);
            const bool splitBand = p[mode] < 0.5f, relative = p[det] < 0.5f, listen = p[lst] > 0.5f;
            float maxReduction = 0.0f, level = -120.0f;

            for (int i = 0; i < n; ++i)
            {
                float low[2] = { 0.0f, 0.0f }, high[2] = { 0.0f, 0.0f }, sib = 0.0f, full = 0.0f;

                for (int c = 0; c < nc; ++c)
                {
                    const float x = ch[c][i];
                    low[c] = split.process (x, c);
                    high[c] = x - low[c];       // le haut, exactement le complément (rien ne change si on ne baisse pas)
                    sib = juce::jmax (sib, std::abs (high[c]));
                    full = juce::jmax (full, std::abs (x));
                }

                const float sibDb = gainToDb (sibEnv.process (sib)), fullDb = gainToDb (fullEnv.process (full));

                // Relatif : le niveau des « s » ramené à une voix à -20 dB (le seuil ne dépend plus du volume)
                level = relative ? (fullDb > -70.0f ? sibDb - fullDb - 20.0f : -120.0f) : sibDb;
                const float over = level - threshold;
                float target = 0.0f;

                if (over > -1.5f)
                    target = -juce::jmin (range, over > 1.5f ? 0.75f * over : 0.75f * (over + 1.5f) * (over + 1.5f) / 6.0f);

                grDb = target + (grDb - target) * (target < grDb ? attackCoef : rCoef);
                const float g = dbToGain (grDb);

                for (int c = 0; c < nc; ++c)
                {
                    if (listen)
                        ch[c][i] = high[c];
                    else if (splitBand)
                        ch[c][i] = low[c] + g * high[c];
                    else
                        ch[c][i] *= g;
                }

                maxReduction = juce::jmax (maxReduction, -grDb);
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[0] = level;
            }
        }

    private:
        int frq, thr, rng, mode, det, rel, lst;
        double sr = 44100.0;
        Dsp::Biquad split;
        Dsp::Envelope sibEnv, fullEnv;
        float grDb = 0.0f, attackCoef = 0.0f, designed = -1.0f;
    };

    //==============================================================================
    // Transient Shaper
    //==============================================================================
    class TransientProcessor  : public Processor
    {
    public:
        explicit TransientProcessor (const Descriptor& d)
        {
            Index i (d);
            att = i ("attack"); sus = i ("sustain"); spd = i ("speed"); clp = i ("clip"); mx = i ("mix");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            smooth = Dsp::timeCoef (sr, 0.0007);
            speed = -1;
            reset();
        }

        void reset() override
        {
            for (auto* e : { &fast, &slow, &susFast, &susSlow })
                e->value = 0.0f;

            gainDb = 0.0f;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const int s = juce::jlimit (0, 2, juce::roundToInt (p[spd]));

            if (s != speed)
            {
                // Rapide (batterie), Moyen, Doux (voix) : attaque courte, attaque lente, relâchement court, long
                const double t1[] = { 0.0003, 0.001, 0.003 }, t2[] = { 0.008, 0.020, 0.040 };
                const double r1[] = { 0.030, 0.050, 0.080 }, r2[] = { 0.300, 0.500, 0.800 };
                fast.setTimes (sr, t1[s], r1[s]);
                slow.setTimes (sr, t2[s], r1[s]);
                susFast.setTimes (sr, t1[s], r1[s]);
                susSlow.setTimes (sr, t1[s], r2[s]);
                speed = s;
            }

            const float attackAmount = p[att] / 100.0f, sustainAmount = p[sus] / 100.0f, mix = p[mx] / 100.0f;
            const bool clip = p[clp] > 0.5f;
            float maxUp = 0.0f, maxDown = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                float d = 0.0f;

                for (int c = 0; c < nc; ++c)
                    d = juce::jmax (d, std::abs (ch[c][i]));

                const float transient = gainToDb (fast.process (d) + 1.0e-6f) - gainToDb (slow.process (d) + 1.0e-6f);
                const float tail = gainToDb (susSlow.process (d) + 1.0e-6f) - gainToDb (susFast.process (d) + 1.0e-6f);
                const float target = juce::jlimit (-24.0f, 18.0f, attackAmount * juce::jmax (0.0f, transient)
                                                                   + sustainAmount * juce::jmax (0.0f, tail));
                gainDb = target + (gainDb - target) * smooth;
                const float k = 1.0f + mix * (dbToGain (gainDb) - 1.0f);

                for (int c = 0; c < nc; ++c)
                {
                    float y = ch[c][i] * k;

                    if (clip)
                        y = std::tanh (y);

                    ch[c][i] = y;
                }

                maxUp = juce::jmax (maxUp, gainDb);
                maxDown = juce::jmax (maxDown, -gainDb);
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->values[2], maxUp);
                Meters::raise (meters->values[3], maxDown);
            }
        }

    private:
        int att, sus, spd, clp, mx;
        double sr = 44100.0;
        int speed = -1;
        Dsp::Envelope fast, slow, susFast, susSlow;
        float gainDb = 0.0f, smooth = 0.0f;
    };

    //==============================================================================
    // Limiteur / Maximiseur
    //==============================================================================
    class LimiterProcessor  : public Processor
    {
    public:
        explicit LimiterProcessor (const Descriptor& d)
        {
            Index i (d);
            gn = i ("gain"); ceil = i ("ceiling"); rel = i ("release");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            limiter.prepare (sr);
            loudness.prepare (sr);
            gainSmoothing = Dsp::timeCoef (sr, 0.010);
            reset();
        }

        void reset() override
        {
            limiter.reset();
            loudness.reset();
            first = true;
        }

        int getLatencySamples() const override      { return Dsp::TruePeakLimiter::latencyFor (sr); }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            limiter.setCeilingDb (p[ceil]);
            limiter.setReleaseSeconds (p[rel] / 1000.0);
            const float target = dbToGain (p[gn]);

            if (first)
            {
                gain = target;
                first = false;
            }

            for (int i = 0; i < n; ++i)
            {
                gain = target + (gain - target) * gainSmoothing;
                float s[2] = { ch[0][i] * gain, nc > 1 ? ch[1][i] * gain : 0.0f };
                limiter.processFrame (s, nc);

                for (int c = 0; c < nc; ++c)
                    ch[c][i] = s[c];
            }

            loudness.process (ch, nc, n);

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, -gainToDb (limiter.takeMinGain()));
                meters->values[4] = loudness.getShortTerm();
                meters->values[5] = loudness.getIntegrated();
            }
        }

    private:
        int gn, ceil, rel;
        double sr = 44100.0;
        Dsp::TruePeakLimiter limiter;
        Loudness::Meter loudness;
        float gain = 1.0f, gainSmoothing = 0.0f;
        bool first = true;
    };

    //==============================================================================
    std::unique_ptr<juce::Component> dynamicsDisplay (EditorHost& h, DynamicsDisplay::Config c)
    {
        return std::make_unique<DynamicsDisplay> (h, std::move (c));
    }
}

//==============================================================================
const Descriptor& compDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartComp";
        d.name = "DOC ART Compresseur";
        d.shortName = "Comp";
        d.menuHint = "compresseur, parallèle possible"_fr;
        d.category = "Dynamique";
        d.tagline = "Égalise le volume : ce qui dépasse le seuil est baissé selon le ratio. Mélange = compression parallèle."_fr;
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -60.0f, 0.0f, -18.0f),
            ratio ("ratio", "Ratio", "RATIO", 1.0f, 20.0f, 4.0f, 4.0f),
            db ("knee", "Genou", "GENOU", 0.0f, 24.0f, 6.0f),
            ms ("attack", "Attaque", "ATTAQUE", 0.1f, 200.0f, 10.0f, 10.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 10.0f, 2000.0f, 120.0f, 150.0f),
            toggle ("autoRelease", "Relâchement automatique"_fr, "AUTO", false),
            choice ("detection", "Détection"_fr, "DÉTECTION"_fr, { "Crête"_fr, "RMS" }, 1),
            hz ("sidechainHpf", "Coupe-bas du détecteur"_fr, "COUPE-BAS DÉT."_fr, 20.0f, 500.0f, 20.0f, 80.0f),
            db ("makeup", "Gain de compensation", "COMPENSATION", -12.0f, 24.0f, 0.0f),
            toggle ("autoMakeup", "Compensation automatique", "AUTO", true),
            percent ("mix", "Mélange (parallèle)"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f),
        };
        d.sections = {
            { "COMPRESSION", { "threshold", "ratio", "knee" } },
            { "TEMPS", { "attack", "release", "autoRelease" } },
            { "DÉTECTEUR"_fr, { "detection", "sidechainHpf" } },
            { "SORTIE", { "makeup", "autoMakeup", "mix" } },
        };
        d.presets = {
            { "Voix : naturelle", { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 150 }, { "knee", 6 } } },
            { "Voix : devant (rap, afro)", { { "threshold", -24 }, { "ratio", 4 }, { "attack", 5 }, { "release", 80 }, { "knee", 3 } } },
            { "Voix : douce (kizomba, zouk)", { { "threshold", -18 }, { "ratio", 2 }, { "attack", 25 }, { "release", 250 }, { "knee", 9 } } },
            { "Bus voix : colle", { { "threshold", -16 }, { "ratio", 1.8f }, { "attack", 30 }, { "release", 300 }, { "autoRelease", 1 },
                                    { "knee", 6 } } },
            { "Parallèle (New York)"_fr, { { "threshold", -35 }, { "ratio", 8 }, { "attack", 2 }, { "release", 100 }, { "mix", 40 } } },
            { "Beat : punch", { { "threshold", -14 }, { "ratio", 3 }, { "attack", 30 }, { "release", 120 }, { "sidechainHpf", 80 },
                                { "detection", 0 } } },
            // Rôles vocaux (cahier des charges V6, §9.3) : mêmes réglages que la bibliothèque centrale
            { "Modern Lead", { { "threshold", -20 }, { "ratio", 3 }, { "attack", 12 }, { "release", 140 }, { "knee", 6 } } },
            { "Afrobeat Lead", { { "threshold", -24 }, { "ratio", 4 }, { "attack", 5 }, { "release", 80 }, { "knee", 3 }, { "sidechainHpf", 90 } } },
            { "Smooth Lead", { { "threshold", -18 }, { "ratio", 2 }, { "attack", 25 }, { "release", 250 }, { "knee", 9 } } },
            { "Choir Compression", { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 30 }, { "release", 300 }, { "knee", 9 } } },
            { "Harmony Control", { { "threshold", -22 }, { "ratio", 3.5f }, { "attack", 15 }, { "release", 180 }, { "knee", 6 } } },
            { "Soft Backings", { { "threshold", -18 }, { "ratio", 2 }, { "attack", 30 }, { "release", 280 }, { "knee", 9 } } },
            { "Present Backings", { { "threshold", -23 }, { "ratio", 3.5f }, { "attack", 10 }, { "release", 120 }, { "knee", 4 } } },
            { "Aggressive Ad-libs", { { "threshold", -26 }, { "ratio", 6 }, { "attack", 3 }, { "release", 70 }, { "knee", 2 } } },
            { "Smooth Ad-libs", { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 18 }, { "release", 200 }, { "knee", 8 } } },
            { "Vocal Glue", { { "threshold", -16 }, { "ratio", 1.8f }, { "attack", 30 }, { "release", 300 }, { "autoRelease", 1 }, { "knee", 6 } } },
            { "Vocal Density", { { "threshold", -28 }, { "ratio", 5 }, { "attack", 8 }, { "release", 110 }, { "mix", 55 }, { "knee", 4 } } },
            { "Clean Speech", { { "threshold", -19 }, { "ratio", 2.5f }, { "attack", 8 }, { "release", 160 }, { "knee", 8 }, { "sidechainHpf", 100 } } },
            { "Podcast Voice", { { "threshold", -21 }, { "ratio", 3 }, { "attack", 6 }, { "release", 130 }, { "knee", 6 }, { "sidechainHpf", 80 } } },
            { "Parallel Vocal Punch", { { "threshold", -35 }, { "ratio", 8 }, { "attack", 2 }, { "release", 100 }, { "mix", 40 } } },
            { "Afrobeat Vocal Density", { { "threshold", -32 }, { "ratio", 6 }, { "attack", 4 }, { "release", 90 }, { "mix", 45 }, { "sidechainHpf", 90 } } },
        };
        d.createProcessor = [] { return std::make_unique<CompProcessor> (compDescriptor()); };
        d.createDisplay = [] (EditorHost& h)
        {
            DynamicsDisplay::Config c;
            c.transfer = [&h] (float in)
            {
                const float t = param (h, "threshold"), r = param (h, "ratio"), k = param (h, "knee");
                const float makeup = param (h, "makeup") + (param (h, "autoMakeup") > 0.5f ? CompProcessor::autoMakeupDb (t, r, k) : 0.0f);
                return in + Dsp::compressorGainDb (in, t, r, k) + makeup;
            };
            return dynamicsDisplay (h, c);
        };
        d.displayHeight = 170;
        d.width = 980;
        d.height = 420;
        return d;
    }();

    return d;
}

const Descriptor& gateDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartGate";
        d.name = "DOC ART Gate";
        d.shortName = "Gate";
        d.menuHint = "gate / expander"_fr;
        d.category = "Dynamique";
        d.tagline = "Baisse ce qui passe sous le seuil : le bruit entre les phrases, la repisse. Gate = coupe franche, expander = en douceur."_fr;
        d.params = {
            choice ("mode", "Mode", "MODE", { "Gate", "Expander" }, 0),
            db ("threshold", "Seuil", "SEUIL", -80.0f, 0.0f, -45.0f),
            ratio ("ratio", "Ratio (expander)", "RATIO", 1.0f, 10.0f, 2.0f, 3.0f),
            db ("range", "Profondeur", "PROFONDEUR", 0.0f, 80.0f, 40.0f),
            db ("hysteresis", "Hystérésis"_fr, "HYSTÉRÉSIS"_fr, 0.0f, 12.0f, 3.0f),
            ms ("attack", "Attaque", "ATTAQUE", 0.05f, 50.0f, 1.0f, 2.0f, 2),
            ms ("hold", "Maintien", "MAINTIEN", 0.0f, 500.0f, 50.0f, 80.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 2000.0f, 150.0f, 150.0f),
            hz ("keyHpf", "Détecteur : coupe-bas"_fr, "COUPE-BAS DÉT."_fr, 20.0f, 2000.0f, 20.0f, 150.0f),
            hz ("keyLpf", "Détecteur : coupe-haut"_fr, "COUPE-HAUT DÉT."_fr, 1000.0f, 20000.0f, 20000.0f, 6000.0f),
        };
        d.sections = {
            { "MODE", { "mode" } },
            { "SEUIL", { "threshold", "ratio", "range", "hysteresis" } },
            { "TEMPS", { "attack", "hold", "release" } },
            { "DÉTECTEUR"_fr, { "keyHpf", "keyLpf" } },
        };
        d.presets = {
            { "Voix : couper le bruit entre les phrases", { { "threshold", -50 }, { "range", 18 }, { "attack", 1 }, { "hold", 80 },
                                                           { "release", 250 }, { "hysteresis", 4 } } },
            { "Voix : expander doux", { { "mode", 1 }, { "threshold", -45 }, { "ratio", 2 }, { "range", 12 }, { "release", 200 } } },
            { "Batterie : gate serré"_fr, { { "threshold", -30 }, { "range", 60 }, { "attack", 0.1f }, { "hold", 20 }, { "release", 60 },
                                            { "keyHpf", 80 } } },
        };
        d.createProcessor = [] { return std::make_unique<GateProcessor> (gateDescriptor()); };
        d.createDisplay = [] (EditorHost& h)
        {
            DynamicsDisplay::Config c;
            c.transfer = [&h] (float in)
            {
                const float t = param (h, "threshold"), range = param (h, "range");

                if (param (h, "mode") < 0.5f)
                    return in > t ? in : in - range;

                return in + Dsp::expanderGainDb (in, t, param (h, "ratio"), 6.0f, range);
            };
            c.range = 48.0f;
            c.status = [&h]
            {
                return h.getMeters().values[1].load() > 0.5f ? juce::String ("Ouvert : le son passe") : juce::String ("Fermé : le son est baissé"_fr);
            };
            return dynamicsDisplay (h, c);
        };
        d.displayHeight = 170;
        d.width = 1000;
        d.height = 420;
        return d;
    }();

    return d;
}

const Descriptor& deEsserDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartDeEsser";
        d.name = "DOC ART De-Esser";
        d.shortName = "De-Esser";
        d.menuHint = "baisse les « s » trop forts"_fr;
        d.category = "Dynamique";
        d.tagline = "Baisse les « s », « ch » et « t » seulement quand ils dépassent. Relatif : le seuil suit le volume de la voix."_fr;
        d.params = {
            hz ("frequency", "Fréquence"_fr, "FRÉQUENCE"_fr, 2000.0f, 12000.0f, 6500.0f, 5500.0f),
            db ("threshold", "Seuil", "SEUIL", -60.0f, 0.0f, -30.0f),
            choice ("detection", "Détection"_fr, "DÉTECTION"_fr, { "Relative (suit la voix)", "Absolue" }, 0),
            db ("range", "Réduction maximale"_fr, "RÉDUCTION MAX"_fr, 0.0f, 24.0f, 8.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 10.0f, 200.0f, 60.0f, 50.0f),
            choice ("mode", "Ce qui est baissé"_fr, "BAISSER"_fr, { "Les aigus seulement", "Tout le signal" }, 0),
            toggle ("listen", "Écouter les « s »"_fr, "ÉCOUTER LES S"_fr, false),
        };
        d.sections = {
            { "DÉTECTION"_fr, { "frequency", "threshold", "detection" } },
            { "RÉDUCTION"_fr, { "range", "release", "mode" } },
            { "RÉGLER À L'OREILLE"_fr, { "listen" } },
        };
        d.presets = {
            { "Voix d'homme", { { "frequency", 5500 }, { "threshold", -28 }, { "range", 8 } } },
            { "Voix de femme", { { "frequency", 7500 }, { "threshold", -28 }, { "range", 8 } } },
            { "Doux", { { "threshold", -24 }, { "range", 5 } } },
            { "Fort (beaucoup de « s »)"_fr, { { "threshold", -34 }, { "range", 12 } } },
            { "Bus ou mix (tout le signal)", { { "mode", 1 }, { "range", 4 }, { "threshold", -26 } } },
        };
        d.createProcessor = [] { return std::make_unique<DeEsserProcessor> (deEsserDescriptor()); };
        d.createDisplay = [] (EditorHost& h)
        {
            DynamicsDisplay::Config c;
            c.range = 18.0f;
            c.historyTitle = "« S » BAISSÉS (dB)"_fr;
            c.status = [&h]
            {
                return param (h, "listen") > 0.5f ? juce::String ("Écoute des « s » : seulement la bande détectée (remets ÉCOUTER sur Non ensuite)"_fr)
                                                   : juce::String ("Astuce : ÉCOUTER LES S, puis cherche la FRÉQUENCE où les « s » sifflent le plus"_fr);
            };
            return dynamicsDisplay (h, c);
        };
        d.displayHeight = 160;
        d.width = 900;
        d.height = 410;
        return d;
    }();

    return d;
}

const Descriptor& transientDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartTransient";
        d.name = "DOC ART Transient";
        d.shortName = "Transient";
        d.menuHint = "attaque et maintien";
        d.category = "Dynamique";
        d.tagline = "Plus ou moins d'attaque (le claquant du début) et de maintien (la queue du son), sans seuil à régler."_fr;
        d.params = {
            percent ("attack", "Attaque", "ATTAQUE", -100.0f, 100.0f, 0.0f),
            percent ("sustain", "Maintien", "MAINTIEN", -100.0f, 100.0f, 0.0f),
            choice ("speed", "Rapidité"_fr, "RAPIDITÉ"_fr, { "Rapide (batterie)", "Moyenne", "Douce (voix)" }, 1),
            toggle ("clip", "Écrêtage doux"_fr, "ÉCRÊTAGE DOUX"_fr, false),
            percent ("mix", "Mélange"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f),
        };
        d.sections = {
            { "TRANSITOIRES", { "attack", "sustain" } },
            { "RÉGLAGE"_fr, { "speed", "clip", "mix" } },
        };
        d.presets = {
            { "Batterie : plus d'attaque", { { "attack", 60 }, { "speed", 0 } } },
            { "Batterie : moins de résonance"_fr, { { "sustain", -60 }, { "speed", 0 } } },
            { "Percussions : plus claquantes", { { "attack", 80 }, { "speed", 0 }, { "clip", 1 } } },
            { "Voix : plus présente"_fr, { { "attack", 25 }, { "speed", 2 } } },
            { "Adoucir les attaques", { { "attack", -50 } } },
        };
        d.createProcessor = [] { return std::make_unique<TransientProcessor> (transientDescriptor()); };
        d.createDisplay = [] (EditorHost& h)
        {
            DynamicsDisplay::Config c;
            c.bipolar = true;
            c.range = 18.0f;
            c.historyTitle = "GAIN AJOUTÉ (OR) ET ENLEVÉ (BLEU)"_fr;
            return dynamicsDisplay (h, c);
        };
        d.displayHeight = 170;
        d.width = 800;
        d.height = 420;
        return d;
    }();

    return d;
}

const Descriptor& limiterDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartLimiter";
        d.name = "DOC ART Limiteur";
        d.shortName = "Limiteur";
        d.menuHint = "limiteur / maximiseur à crête réelle"_fr;
        d.category = "Dynamique";
        d.tagline = "Rien ne dépasse le plafond (crête réelle, 2 ms d'avance). Le Gain pousse le son vers le plafond : plus fort, plus serré."_fr;
        d.params = {
            db ("gain", "Gain", "GAIN", 0.0f, 24.0f, 0.0f),
            db ("ceiling", "Plafond (crête réelle)"_fr, "PLAFOND"_fr, -12.0f, 0.0f, -1.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 1.0f, 1000.0f, 120.0f, 100.0f),
        };
        d.sections = { { "LIMITEUR", { "gain", "ceiling", "release" } } };
        d.presets = {
            { "Streaming (-1 dBTP)", { { "ceiling", -1 }, { "release", 120 } } },
            { "Transparent", { { "release", 250 } } },
            { "Fort (maximiseur)", { { "gain", 6 }, { "release", 60 } } },
            { "Sécurité (bus)"_fr, { { "ceiling", -0.3f }, { "release", 50 } } },
        };
        d.createProcessor = [] { return std::make_unique<LimiterProcessor> (limiterDescriptor()); };
        d.createDisplay = [] (EditorHost& h)
        {
            DynamicsDisplay::Config c;
            c.range = 12.0f;
            c.historyTitle = "LE LIMITEUR BAISSE (dB)";
            c.status = [&h]
            {
                auto& m = h.getMeters();
                return "Sortie : court terme "_fr + commaNumber (m.values[4].load(), 1) + " LUFS, depuis le début de la lecture "_fr
                         + commaNumber (m.values[5].load(), 1) + " LUFS";
            };
            return dynamicsDisplay (h, c);
        };
        d.displayHeight = 160;
        d.width = 720;
        d.height = 410;
        return d;
    }();

    return d;
}

} // namespace Fx
