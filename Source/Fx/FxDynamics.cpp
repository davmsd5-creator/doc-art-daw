// =============================================================================
//  Les effets de dynamique DOC ART (V6, étape 2) ; le compresseur est Comp Pro (FxCompPro.cpp)
//  Gate / Expander, De-Esser, Transient Shaper, Limiteur / Maximiseur.
//  Tous liés en stéréo (les deux canaux baissent ensemble : l'image ne bouge pas).
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDsp.h"
#include "Fx/FxDisplays.h"
#include "Fx/FxLimiter.h"
#include "Fx/FxDynCommon.h"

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
            autoThr = i ("autoThreshold");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            detectorRelease = Dsp::timeCoef (sr, 0.008);
            floorFall = Dsp::timeCoef (sr, 0.050);
            floorRise = (float) (2.0 / sr);         // le bruit de fond remonte de 2 dB par seconde au plus
            frames.prepare (sr);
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
            noiseFloor = -60.0f;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const bool gate = p[mode] < 0.5f, automatic = p[autoThr] > 0.5f;
            const float range = p[rng], hysteresis = p[hys];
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

                // Seuil automatique : il suit le bruit de fond (le plus bas récent) et se place 6 dB au-dessus ;
                // il ne descend jamais sous le SEUIL réglé.
                if (level < noiseFloor)
                    noiseFloor = level + (noiseFloor - level) * floorFall;
                else
                    noiseFloor = juce::jmin (level, noiseFloor + floorRise);

                const float threshold = automatic ? juce::jmax (p[thr], noiseFloor + 6.0f) : p[thr];
                usedThreshold = threshold;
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
                {
                    frames.addInput (std::abs (ch[c][i]));
                    ch[c][i] *= g;
                    frames.addOutput (std::abs (ch[c][i]));
                }

                frames.addReduction (-gainDb);
                frames.tick (analyzer);
                maxReduction = juce::jmax (maxReduction, -gainDb);
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[0] = level;
                meters->values[1] = open ? 1.0f : 0.0f;
                meters->values[2] = usedThreshold;
            }
        }

    private:
        int mode, thr, rat, rng, hys, att, hld, rel, khp, klp, autoThr;
        Rack::FrameWriter frames;
        float noiseFloor = -60.0f, floorFall = 0.0f, floorRise = 0.0f, usedThreshold = -45.0f;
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
            rel = i ("release"); lst = i ("listen"); prc = i ("precision");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            attackCoef = Dsp::timeCoef (sr, 0.0005);
            fullEnv.setTimes (sr, 0.005, 0.080);
            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            split.reset();
            band.reset();
            sibEnv.value = fullEnv.value = 0.0f;
            grDb = 0.0f;
            designed = -1.0f;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            if (p[frq] != designed)
            {
                split.c = Dsp::lowPass (sr, p[frq], 0.7071);
                band.c = Dsp::bandPass (sr, p[frq], 2.0);
                designed = p[frq];
            }

            sibEnv.setTimes (sr, 0.0003, p[rel] / 1000.0);
            const float threshold = p[thr], range = p[rng], rCoef = Dsp::timeCoef (sr, p[rel] / 1000.0);
            const bool splitBand = p[mode] < 0.5f, relative = p[det] < 0.5f, listen = p[lst] > 0.5f, precise = p[prc] > 0.5f;
            float maxReduction = 0.0f, level = -120.0f;

            for (int i = 0; i < n; ++i)
            {
                float low[2] = { 0.0f, 0.0f }, high[2] = { 0.0f, 0.0f }, sib = 0.0f, full = 0.0f;

                for (int c = 0; c < nc; ++c)
                {
                    const float x = ch[c][i];
                    low[c] = split.process (x, c);
                    high[c] = x - low[c];       // le haut, exactement le complément (rien ne change si on ne baisse pas)
                    // Précis : le détecteur n'écoute qu'une bande étroite autour de la FRÉQUENCE (ignore cymbales et souffle)
                    sib = juce::jmax (sib, std::abs (precise ? band.process (x, c) * 1.4f : high[c]));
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
                    frames.addInput (std::abs (ch[c][i]));

                    if (listen)
                        ch[c][i] = high[c];
                    else if (splitBand)
                        ch[c][i] = low[c] + g * high[c];
                    else
                        ch[c][i] *= g;

                    frames.addOutput (std::abs (ch[c][i]));
                }

                frames.addReduction (-grDb);
                frames.tick (analyzer);
                maxReduction = juce::jmax (maxReduction, -grDb);
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[0] = level;
            }
        }

    private:
        int frq, thr, rng, mode, det, rel, lst, prc;
        double sr = 44100.0;
        Dsp::Biquad split, band;
        Rack::FrameWriter frames;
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
            gn = i ("gain"); ceil = i ("ceiling"); rel = i ("release"); lev = i ("leveler"); arc = i ("autoRelease");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            limiter.prepare (sr);
            loudness.prepare (sr);
            gainSmoothing = Dsp::timeCoef (sr, 0.010);
            levelerEnv.setTimes (sr, 0.300, 0.300);
            levelerAttack = Dsp::timeCoef (sr, 0.300);
            levelerRelease = Dsp::timeCoef (sr, 1.000);
            slowGrCoef = Dsp::timeCoef (sr, 0.300);
            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            limiter.reset();
            loudness.reset();
            first = true;
            levelerEnv.value = 0.0f;
            levelerDb = slowGr = 0.0f;
        }

        int getLatencySamples() const override      { return Dsp::TruePeakLimiter::latencyFor (sr); }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            limiter.setCeilingDb (p[ceil]);
            // Relâchement automatique : plus long quand la baisse dure (pas de pompage), court sur un pic isolé
            const bool automatic = p[arc] > 0.5f;
            limiter.setReleaseSeconds (juce::jlimit (0.001, 3.0, p[rel] / 1000.0 * (automatic ? 1.0 + slowGr / 3.0 : 1.0)));
            const float target = dbToGain (p[gn]);
            // Niveleur : un compresseur lent (2:1 à 4:1) 10 dB sous le plafond, avant le limiteur : moins de travail
            // pour lui, un son plus égal. 0 % : absent (comme avant).
            const float levelerAmount = p[lev] / 100.0f, levelerThreshold = p[ceil] - 10.0f;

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

                if (levelerAmount > 0.0f)
                {
                    const float sq = nc > 1 ? 0.5f * (s[0] * s[0] + s[1] * s[1]) : s[0] * s[0];
                    const float rmsDb = 10.0f * std::log10 (levelerEnv.process (sq) * 2.0f + 1.0e-12f);
                    const float t = Dsp::compressorGainDb (rmsDb, levelerThreshold, 1.0f + 3.0f * levelerAmount, 6.0f);
                    levelerDb = t + (levelerDb - t) * (t < levelerDb ? levelerAttack : levelerRelease);
                    const float lg = dbToGain (levelerDb);

                    for (int c = 0; c < nc; ++c)
                        s[c] *= lg;
                }

                limiter.processFrame (s, nc);

                for (int c = 0; c < nc; ++c)
                {
                    ch[c][i] = s[c];
                    frames.addOutput (std::abs (s[c]));
                }

                if (frames.count == frames.period - 1)
                {
                    const float red = -gainToDb (limiter.takeMinGain()) - levelerDb;
                    slowGr = red + (slowGr - red) * std::pow (slowGrCoef, (float) frames.period);
                    frames.addReduction (red);
                    maxReduction = juce::jmax (maxReduction, red);
                }

                frames.tick (analyzer);
            }

            loudness.process (ch, nc, n);

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[4] = loudness.getShortTerm();
                meters->values[5] = loudness.getIntegrated();
            }
        }

    private:
        int gn, ceil, rel, lev, arc;
        double sr = 44100.0;
        Dsp::TruePeakLimiter limiter;
        Dsp::Envelope levelerEnv;
        Rack::FrameWriter frames;
        float levelerDb = 0.0f, levelerAttack = 0.0f, levelerRelease = 0.0f, slowGr = 0.0f, slowGrCoef = 0.0f;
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

namespace
{
    Preset dynPreset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }
}

const Descriptor& gateDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartGate";
        d.name = "Gate";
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
            toggle ("autoThreshold", "Seuil automatique (suit le bruit de fond)", "SEUIL AUTO", false),
            Dyn::themeParam (6),
        };
        d.sections = {
            { "MODE", { "mode", "autoThreshold" } },
            { "SEUIL", { "threshold", "ratio", "range", "hysteresis" } },
            { "TEMPS", { "attack", "hold", "release" } },
            { "DÉTECTEUR"_fr, { "keyHpf", "keyLpf" } },
        };
        d.presets = {
            dynPreset ("Vocals", "Vocal Noise Gate", { { "threshold", -50 }, { "range", 18 }, { "attack", 1 }, { "hold", 80 },
                                                       { "release", 250 }, { "hysteresis", 4 }, { "theme", 6 } }),
            dynPreset ("Vocals", "Vocal Soft Expander", { { "mode", 1 }, { "threshold", -45 }, { "ratio", 2 }, { "range", 12 }, { "release", 200 } }),
            dynPreset ("Vocals", "Auto Noise Floor", { { "threshold", -70 }, { "range", 15 }, { "hold", 100 }, { "release", 300 }, { "autoThreshold", 1 } }),
            dynPreset ("Vocals", "Podcast Room Cleaner", { { "mode", 1 }, { "threshold", -70 }, { "ratio", 3 }, { "range", 20 }, { "release", 250 },
                                                           { "autoThreshold", 1 }, { "keyHpf", 100 } }),
            dynPreset ("Drums", "Tight Kick Gate", { { "threshold", -30 }, { "range", 60 }, { "attack", 0.1f }, { "hold", 20 }, { "release", 60 },
                                                     { "keyHpf", 30 }, { "keyLpf", 1000 } }),
            dynPreset ("Drums", "Snare Gate", { { "threshold", -28 }, { "range", 40 }, { "attack", 0.1f }, { "hold", 30 }, { "release", 100 },
                                                { "keyHpf", 150 }, { "keyLpf", 6000 } }),
            dynPreset ("Drums", "Tom Gate", { { "threshold", -32 }, { "range", 30 }, { "attack", 0.5f }, { "hold", 80 }, { "release", 250 },
                                              { "keyHpf", 60 }, { "keyLpf", 1500 } }),
            dynPreset ("Guitars", "Amp Hum Gate", { { "threshold", -55 }, { "range", 30 }, { "hold", 60 }, { "release", 180 }, { "hysteresis", 6 } }),
            dynPreset ("Bass", "Bass Noise Gate", { { "threshold", -50 }, { "range", 20 }, { "hold", 100 }, { "release", 200 }, { "keyLpf", 2000 } }),
            dynPreset ("Keys", "Keys Soft Expander", { { "mode", 1 }, { "threshold", -55 }, { "ratio", 1.5f }, { "range", 10 }, { "release", 400 } }),
            dynPreset ("Creative", "Chopper Gate", { { "threshold", -18 }, { "range", 80 }, { "attack", 0.05f }, { "hold", 0 }, { "release", 20 },
                                                     { "hysteresis", 0 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<GateProcessor> (gateDescriptor()); };

        const int iMode = d.indexOf ("mode"), iThr = d.indexOf ("threshold"), iRange = d.indexOf ("range"), iRatio = d.indexOf ("ratio");
        Rack::Info info;
        info.kind = Rack::Kind::gate;
        info.lineId = "threshold";
        info.transfer = [=] (const float* p, float in)
        {
            if (p[iMode] < 0.5f)
                return in > p[iThr] ? in : in - p[iRange];

            return in + Dsp::expanderGainDb (in, p[iThr], p[iRatio], 6.0f, p[iRange]);
        };
        info.status = [] (EditorHost& h)
        {
            auto& m = h.getMeters();
            juce::String s = m.values[1].load() > 0.5f ? juce::String ("Ouvert : le son passe") : juce::String ("Fermé : le son est baissé"_fr);

            if (auto* a = h.getParam ("autoThreshold"); a != nullptr && a->get() > 0.5f)
                s << "   Seuil auto : "_fr << commaNumber (m.values[2].load(), 1) << " dB";

            return s;
        };
        info.help = "Gate : règle le SEUIL juste au-dessus du bruit (glisse la ligne pointillée sur l'écran). PROFONDEUR : de "
                    "combien le bruit est baissé. MAINTIEN et RELÂCHEMENT évitent de couper la fin des mots. SEUIL AUTO : le seuil "
                    "suit tout seul le bruit de fond (6 dB au-dessus), sans descendre sous le SEUIL réglé. Expander : baisse plus "
                    "en douceur. Le DÉTECTEUR peut n'écouter qu'une partie du son (ex. la grosse caisse)."_fr;
        Rack::attach (d, std::move (info));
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
        d.name = "De-Esser";
        d.shortName = "De-Esser";
        d.menuHint = "baisse les « s » trop forts"_fr;
        d.category = "Dynamique";
        d.tagline = "Baisse les « s », « ch » et « t » seulement quand ils dépassent. Relatif : le seuil suit le volume de la voix."_fr;
        d.params = {
            hz ("frequency", "Fréquence"_fr, "FRÉQUENCE"_fr, 2000.0f, 12000.0f, 6500.0f, 5500.0f),
            db ("threshold", "Seuil", "SEUIL", -60.0f, 0.0f, -30.0f),
            choice ("detection", "Détection"_fr, "DÉTECTION"_fr, { "Relative", "Absolue" }, 0),
            db ("range", "Réduction maximale"_fr, "RÉDUCTION MAX"_fr, 0.0f, 24.0f, 8.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 10.0f, 200.0f, 60.0f, 50.0f),
            choice ("mode", "Ce qui est baissé"_fr, "BAISSER"_fr, { "Aigus", "Tout" }, 0),
            toggle ("listen", "Écouter les « s »"_fr, "ÉCOUTER"_fr, false),
            choice ("precision", "Détecteur large ou précis"_fr, "DÉTECTEUR"_fr, { "Large", "Précis"_fr }, 0),
            Dyn::themeParam (7),
        };
        d.sections = {
            { "DÉTECTION"_fr, { "frequency", "threshold", "detection", "precision" } },
            { "RÉDUCTION"_fr, { "range", "release", "mode" } },
            { "OREILLE", { "listen" } },
        };
        d.presets = {
            dynPreset ("Vocals", "Male Vocal", { { "frequency", 5500 }, { "threshold", -28 }, { "range", 8 }, { "theme", 7 } }),
            dynPreset ("Vocals", "Female Vocal", { { "frequency", 7500 }, { "threshold", -28 }, { "range", 8 } }),
            dynPreset ("Vocals", "Gentle De-Ess", { { "threshold", -24 }, { "range", 5 } }),
            dynPreset ("Vocals", "Heavy Sibilance", { { "threshold", -34 }, { "range", 12 } }),
            dynPreset ("Vocals", "Precise Ess Only", { { "frequency", 6800 }, { "threshold", -30 }, { "range", 10 }, { "precision", 1 } }),
            dynPreset ("Vocals", "Rap Vocal Fast", { { "frequency", 6000 }, { "threshold", -30 }, { "range", 9 }, { "release", 30 } }),
            dynPreset ("Vocals", "Backing Vocals Soft", { { "frequency", 7000 }, { "threshold", -26 }, { "range", 6 }, { "release", 80 } }),
            dynPreset ("Drums", "Hi-Hat Tamer", { { "frequency", 9000 }, { "threshold", -26 }, { "range", 6 }, { "detection", 1 } }),
            dynPreset ("Guitars", "Acoustic String Squeak", { { "frequency", 4500 }, { "threshold", -30 }, { "range", 6 }, { "precision", 1 } }),
            dynPreset ("Mix Bus", "Mix Bus De-Ess", { { "mode", 1 }, { "range", 4 }, { "threshold", -26 } }),
            dynPreset ("Mastering", "Master Sibilance", { { "frequency", 7000 }, { "range", 3 }, { "threshold", -24 }, { "precision", 1 } }),
            dynPreset ("Creative", "Listen to the S", { { "listen", 1 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<DeEsserProcessor> (deEsserDescriptor()); };

        Rack::Info info;
        info.kind = Rack::Kind::deEsser;
        info.lineId = "threshold";
        info.status = [] (EditorHost& h)
        {
            if (auto* l = h.getParam ("listen"); l != nullptr && l->get() > 0.5f)
                return juce::String ("Écoute des « s » : seulement la bande détectée (remets ÉCOUTER sur Non ensuite)"_fr);

            return juce::String ("Astuce : ÉCOUTER, puis cherche la FRÉQUENCE où les « s » sifflent le plus"_fr);
        };
        info.help = "De-Esser : active ÉCOUTER, cherche la FRÉQUENCE où les « s » sifflent le plus, désactive ÉCOUTER, puis baisse "
                    "le SEUIL jusqu'à ce que les « s » soient doux (la réduction s'affiche en rouge). Relative : le seuil suit le "
                    "volume de la voix. Précis : le détecteur n'écoute qu'une bande étroite (ignore cymbales et souffle). "
                    "BAISSER Aigus : seuls les aigus baissent (le plus naturel)."_fr;
        Rack::attach (d, std::move (info));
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
        d.name = "Transient";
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
        d.name = "Limiter";
        d.shortName = "Limiter";
        d.menuHint = "limiteur / maximiseur à crête réelle"_fr;
        d.category = "Dynamique";
        d.tagline = "Rien ne dépasse le plafond (crête réelle, 2 ms d'avance). Le Gain pousse le son vers le plafond : plus fort, plus serré."_fr;
        d.params = {
            db ("gain", "Gain", "GAIN", 0.0f, 24.0f, 0.0f),
            db ("ceiling", "Plafond (crête réelle)"_fr, "PLAFOND"_fr, -12.0f, 0.0f, -1.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 1.0f, 1000.0f, 120.0f, 100.0f),
            percent ("leveler", "Niveleur (compresseur lent avant)", "NIVELEUR", 0.0f, 100.0f, 0.0f),
            toggle ("autoRelease", "Relâchement automatique"_fr, "AUTO", false),
            Dyn::themeParam (9),
        };
        d.sections = {
            { "LIMITEUR", { "gain", "ceiling", "release", "autoRelease" } },
            { "NIVELEUR", { "leveler" } },
        };
        d.presets = {
            dynPreset ("Mastering", "Streaming -1 dBTP", { { "ceiling", -1 }, { "release", 120 }, { "theme", 9 } }),
            dynPreset ("Mastering", "Transparent", { { "release", 250 } }),
            dynPreset ("Mastering", "Loud Maximizer", { { "gain", 6 }, { "release", 60 }, { "autoRelease", 1 } }),
            dynPreset ("Mastering", "Leveled Master", { { "gain", 4 }, { "leveler", 50 }, { "autoRelease", 1 } }),
            dynPreset ("Mix Bus", "Bus Safety", { { "ceiling", -0.3f }, { "release", 50 } }),
            dynPreset ("Mix Bus", "Mix Leveler", { { "gain", 2 }, { "leveler", 70 }, { "release", 150 } }),
            dynPreset ("Vocals", "Vocal Peak Limit", { { "gain", 3 }, { "ceiling", -3 }, { "release", 40 } }),
            dynPreset ("Drums", "Drum Peak Limit", { { "gain", 4 }, { "ceiling", -1 }, { "release", 15 } }),
            dynPreset ("Bass", "Bass Even", { { "gain", 3 }, { "ceiling", -2 }, { "leveler", 60 }, { "release", 150 } }),
            dynPreset ("Creative", "Pumping Limit", { { "gain", 14 }, { "release", 250 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<LimiterProcessor> (limiterDescriptor()); };

        Rack::Info info;
        info.kind = Rack::Kind::limiter;
        info.lineId = "ceiling";
        info.status = [] (EditorHost& h)
        {
            auto& m = h.getMeters();
            return "Sortie : court terme "_fr + commaNumber (m.values[4].load(), 1) + " LUFS, depuis le début de la lecture "_fr
                     + commaNumber (m.values[5].load(), 1) + " LUFS";
        };
        info.help = "Limiter : règle le PLAFOND (-1 dB pour le streaming), puis monte le GAIN en écoutant. Rien ne dépasse le "
                    "plafond (crête réelle). NIVELEUR : un compresseur lent avant le limiteur, pour un son plus égal. AUTO : le "
                    "relâchement s'allonge quand la baisse dure (pas de pompage). Le pied de la fenêtre montre le volume en LUFS."_fr;
        Rack::attach (d, std::move (info));
        return d;
    }();

    return d;
}

} // namespace Fx
