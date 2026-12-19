// =============================================================================
//  Comp Pro (phase 6) : le compresseur moderne de DOC ART.
//  9 styles, seuil, ratio, genou, attaque, relâchement (auto), maintien, plage, lookahead,
//  détection crête / RMS, coupe-bas du sidechain, sidechain externe, écoute du sidechain,
//  stéréo liée / déliée, mid / side, compensation auto / manuelle, mélange parallèle.
//  Le style Clean refait exactement l'ancien Compresseur : les anciens projets sonnent pareil.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxCompPro.h"
#include "Fx/FxDsp.h"

namespace Fx
{
std::unique_ptr<juce::Component> createCompProEditor (EditorHost&);     // FxCompProUi.cpp

namespace CompPro
{
    namespace
    {
        enum ReleaseShape { logRelease, optoRelease, linearRelease };

        /** Ce qui fait chaque style (tout reste mesurable : le ratio, au-dessus du genou, est toujours exact). */
        struct Style
        {
            const char* name;
            float kneeAdd;          // dB ajoutés au genou
            float attackMul, releaseMul;
            float programDependence;    // 0 : relâchement fixe ; 1 : il s'allonge quand ça compresse longtemps
            float rmsMs;            // fenêtre de la détection RMS
            ReleaseShape release;
            float minDetectorHpf;   // coupe-bas minimal du détecteur (Hz)
        };

        const Style styles[] = {
            { "Clean",     0.0f, 1.0f, 1.0f, 0.0f, 10.0f, logRelease,    20.0f },   // transparent (l'ancien Compresseur)
            { "Classic",   3.0f, 1.3f, 1.2f, 0.35f, 15.0f, logRelease,   20.0f },   // rond, un peu plus lent
            { "Opto",      6.0f, 1.8f, 1.0f, 0.0f, 20.0f, optoRelease,   20.0f },   // cellule optique : doux, queue longue
            { "Vocal",     4.0f, 1.0f, 1.0f, 0.5f, 15.0f, logRelease,    80.0f },   // nivelle la voix, ignore les graves
            { "Mastering", 2.0f, 1.5f, 1.4f, 0.6f, 30.0f, logRelease,    20.0f },   // très discret
            { "Bus",       2.0f, 1.0f, 1.0f, 0.8f, 15.0f, logRelease,    20.0f },   // colle, relâchement selon la musique
            { "Punch",     0.0f, 3.0f, 0.6f, 0.2f, 10.0f, logRelease,    20.0f },   // laisse passer l'attaque, revient vite
            { "Pumping",   0.0f, 0.7f, 1.0f, 0.0f, 10.0f, linearRelease, 20.0f },   // remonte à vitesse constante : ça pompe
            { "Smooth",    8.0f, 1.6f, 1.6f, 0.5f, 40.0f, logRelease,    20.0f },   // le plus doux
        };

        constexpr int numStyles = (int) std::size (styles);

        const Style& styleAt (float v)  { return styles[juce::jlimit (0, numStyles - 1, juce::roundToInt (v))]; }
    }

    juce::StringArray getStyleNames()
    {
        juce::StringArray names;

        for (auto& s : styles)
            names.add (s.name);

        return names;
    }

    const ThemeColours& getTheme (int index)
    {
        static const ThemeColours themes[] = {
            { "1 Or",       juce::Colour (0xffd4a843), juce::Colour (0xff57d68d), juce::Colour (0xffe5484d), juce::Colour (0xff121214) },
            { "2 Rubis",    juce::Colour (0xffe0565b), juce::Colour (0xfff2c14e), juce::Colour (0xffff6b6b), juce::Colour (0xff160f11) },
            { "3 Émeraude"_fr, juce::Colour (0xff3ecf8e), juce::Colour (0xff9be15d), juce::Colour (0xffe5484d), juce::Colour (0xff0e1512) },
            { "4 Saphir",   juce::Colour (0xff4f8ef7), juce::Colour (0xff57d6c8), juce::Colour (0xffe5484d), juce::Colour (0xff0e1118) },
            { "5 Améthyste"_fr, juce::Colour (0xffa77bf3), juce::Colour (0xff7fd1f7), juce::Colour (0xffef5d8f), juce::Colour (0xff130f19) },
            { "6 Cuivre",   juce::Colour (0xffd9844a), juce::Colour (0xffe8c872), juce::Colour (0xffe5484d), juce::Colour (0xff17110d) },
            { "7 Glace",    juce::Colour (0xff8fd3f0), juce::Colour (0xffc6f0ff), juce::Colour (0xffff7a7a), juce::Colour (0xff0d1316) },
            { "8 Rose",     juce::Colour (0xfff07ab8), juce::Colour (0xffffc3e1), juce::Colour (0xffff5c5c), juce::Colour (0xff180f15) },
            { "9 Citron",   juce::Colour (0xffc5e14b), juce::Colour (0xff6fe08f), juce::Colour (0xffe5484d), juce::Colour (0xff12140c) },
            { "0 Argent",   juce::Colour (0xffc9cdd3), juce::Colour (0xffe9ecef), juce::Colour (0xffe5484d), juce::Colour (0xff111213) },
        };

        return themes[juce::jlimit (0, (int) std::size (themes) - 1, index)];
    }

    int getNumThemes()      { return 10; }

    float effectiveKnee (int style, float knee)
    {
        return knee + styles[juce::jlimit (0, numStyles - 1, style)].kneeAdd;
    }

    float autoMakeupDb (int style, float threshold, float ratio, float knee)
    {
        // La moitié de la baisse que subirait un signal à -10 dB : le volume perçu reste proche (l'ancien calcul)
        return -0.5f * Dsp::compressorGainDb (-10.0f, threshold, ratio, effectiveKnee (style, knee));
    }

    juce::StringArray getPresetCategories()
    {
        return { "Vocals", "Drums", "Bass", "Guitars", "Keys", "Mix Bus", "Mastering", "Creative" };
    }
}

namespace
{
    /** Les indices des paramètres, trouvés une fois pour toutes. */
    struct Index
    {
        explicit Index (const Descriptor& d) : desc (d) {}
        int operator() (const char* id) const   { const int i = desc.indexOf (id); jassert (i >= 0); return i; }
        const Descriptor& desc;
    };

    //==============================================================================
    class CompProProcessor  : public Processor
    {
    public:
        explicit CompProProcessor (const Descriptor& d)
        {
            Index i (d);
            thr = i ("threshold"); rat = i ("ratio"); att = i ("attack"); rel = i ("release"); autoRel = i ("autoRelease");
            kn = i ("knee"); det = i ("detection"); hpf = i ("sidechainHpf"); mk = i ("makeup"); autoMk = i ("autoMakeup");
            mx = i ("mix"); sty = i ("style"); rng = i ("range"); la = i ("lookahead"); hld = i ("hold"); lnk = i ("link");
            sm = i ("stereoMode"); lis = i ("scListen");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            sustainCoef = Dsp::timeCoef (sr, 0.4);
            maxDelay = (int) std::ceil (0.020 * sr) + 2;
            delay.setSize (2, maxDelay + 1);
            frameLength = juce::jmax (32, (int) (sr / 100.0));    // une trame d'affichage toutes les 10 ms
            reset();
        }

        void reset() override
        {
            filter.reset();
            delay.clear();
            writePos = 0;

            for (int c = 0; c < 2; ++c)
            {
                ms[c] = 0.0f;
                grDb[c] = 0.0f;
                sustained[c] = 0.0f;
                holdLeft[c] = 0;
            }

            designedHpf = -1.0f;
            designedRms = -1.0f;
            frameCount = 0;
            frameIn = frameOut = 0.0f;
            frameGr = 0.0f;
        }

        int latencyFor (float lookaheadMs) const
        {
            return juce::jlimit (0, juce::jmax (0, maxDelay - 2), juce::roundToInt (lookaheadMs * 0.001 * sr));
        }

        int getLatencyFor (const float* p) const override      { return latencyFor (p[la]); }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext& ctx) noexcept override
        {
            const auto& style = CompPro::styleAt (p[sty]);
            const int styleIndex = juce::jlimit (0, CompPro::numStyles - 1, juce::roundToInt (p[sty]));
            const float threshold = p[thr], ratio = p[rat], mix = p[mx] / 100.0f;
            const float knee = CompPro::effectiveKnee (styleIndex, p[kn]);
            const float range = p[rng];
            const bool limited = range < 59.95f;
            const bool rms = p[det] > 0.5f, autoRelease = p[autoRel] > 0.5f;
            const float aCoef = Dsp::timeCoef (sr, p[att] * style.attackMul / 1000.0);
            const double releaseMs = p[rel] * style.releaseMul;
            const float rFixed = Dsp::timeCoef (sr, releaseMs / 1000.0);
            const float makeup = p[mk] + (p[autoMk] > 0.5f ? CompPro::autoMakeupDb (styleIndex, threshold, ratio, p[kn]) : 0.0f);
            const float link = juce::jlimit (0.0f, 1.0f, p[lnk] / 100.0f);
            const bool midSide = p[sm] > 0.5f && nc == 2;
            const bool listen = p[lis] > 0.5f;
            const int holdSamples = (int) (p[hld] * 0.001 * sr);
            const int lookahead = latencyFor (p[la]);
            const float linearStep = (float) (24.0 / juce::jmax (1.0, releaseMs * 0.001 * sr));   // 24 dB par temps de relâchement

            const float hpfFreq = juce::jmax (p[hpf], style.minDetectorHpf);

            if (hpfFreq != designedHpf)
            {
                filter.c = Dsp::highPass (sr, hpfFreq, 0.7071);
                designedHpf = hpfFreq;
            }

            if (style.rmsMs != designedRms)
            {
                rmsCoef = Dsp::timeCoef (sr, style.rmsMs / 1000.0);
                designedRms = style.rmsMs;
            }

            const bool filtering = hpfFreq > 21.0f;
            const bool external = ctx.sidechain != nullptr && ctx.numSidechainChannels > 0;
            const int detChannels = (external || nc > 1) ? 2 : 1;
            float maxReduction = 0.0f, level = -120.0f;
            float* d0 = delay.getWritePointer (0);
            float* d1 = delay.getWritePointer (1);
            const int size = delay.getNumSamples();

            for (int i = 0; i < n; ++i)
            {
                float x[2];
                x[0] = ch[0][i];
                x[1] = nc > 1 ? ch[1][i] : x[0];

                frameIn = juce::jmax (frameIn, std::abs (x[0]), std::abs (x[1]));

                if (midSide)
                {
                    const float m = 0.5f * (x[0] + x[1]), s = 0.5f * (x[0] - x[1]);
                    x[0] = m;
                    x[1] = s;
                }

                // Le détecteur : notre son, ou la piste du sidechain externe
                float fd[2], a[2];

                for (int c = 0; c < detChannels; ++c)
                {
                    const float src = external ? ctx.sidechain[juce::jmin (c, ctx.numSidechainChannels - 1)][i] : x[c];
                    fd[c] = filtering ? filter.process (src, c) : src;
                    a[c] = std::abs (fd[c]);
                }

                if (detChannels == 1)
                {
                    fd[1] = fd[0];
                    a[1] = a[0];
                }

                const float linked = juce::jmax (a[0], a[1]);
                const int envChannels = nc > 1 ? 2 : 1;
                float k[2] = { 1.0f, 1.0f };

                for (int c = 0; c < envChannels; ++c)
                {
                    const float d = linked * link + a[c] * (1.0f - link);
                    float lv;

                    if (rms)
                    {
                        ms[c] = d * d + (ms[c] - d * d) * rmsCoef;
                        lv = ms[c] > 1.0e-12f ? 10.0f * std::log10 (ms[c]) : -120.0f;
                    }
                    else
                    {
                        lv = gainToDb (d);
                    }

                    level = juce::jmax (level, lv);
                    float target = Dsp::compressorGainDb (lv, threshold, ratio, knee);

                    if (limited)
                        target = juce::jmax (target, -range);

                    if (target < grDb[c])
                    {
                        grDb[c] = target + (grDb[c] - target) * aCoef;
                        holdLeft[c] = holdSamples;
                    }
                    else if (holdLeft[c] > 0)
                    {
                        --holdLeft[c];      // maintien : la réduction reste avant de relâcher
                    }
                    else if (style.release == CompPro::linearRelease)
                    {
                        grDb[c] = juce::jmin (target, grDb[c] + linearStep);
                    }
                    else
                    {
                        float rCoef = rFixed;

                        if (autoRelease || style.programDependence > 0.0f)
                        {
                            // Relâchement selon la musique : court après un coup isolé, long quand ça compresse sans arrêt
                            sustained[c] = -grDb[c] + (sustained[c] + grDb[c]) * sustainCoef;
                            const float held = juce::jlimit (0.0f, 1.0f, sustained[c] / juce::jmax (0.5f, -grDb[c] + 0.5f));
                            double factor = 1.0 + 2.0 * style.programDependence * held;

                            if (autoRelease)
                                factor *= 0.4 + 2.6 * held;

                            rCoef = Dsp::timeCoef (sr, factor * releaseMs / 1000.0);
                        }

                        if (style.release == CompPro::optoRelease)
                        {
                            // Cellule optique : rapide tant que ça compresse fort, puis une longue queue près de 0 dB
                            const double depth = juce::jlimit (0.0, 1.0, -grDb[c] / 6.0);
                            rCoef = Dsp::timeCoef (sr, (3.0 - 2.4 * depth) * releaseMs / 1000.0);
                        }

                        grDb[c] = target + (grDb[c] - target) * rCoef;
                    }

                    const float g = dbToGain (grDb[c] + makeup);
                    k[c] = 1.0f + mix * (g - 1.0f);
                    maxReduction = juce::jmax (maxReduction, -grDb[c]);
                }

                if (envChannels == 1)
                    k[1] = k[0];

                // Lookahead : le son est retardé, la réduction arrive donc juste avant le coup
                d0[writePos] = x[0];
                d1[writePos] = x[1];
                int readPos = writePos - lookahead;
                if (readPos < 0)
                    readPos += size;

                float y0 = d0[readPos] * k[0], y1 = d1[readPos] * k[1];

                if (++writePos >= size)
                    writePos = 0;

                if (midSide)
                {
                    const float l = y0 + y1, r = y0 - y1;
                    y0 = l;
                    y1 = r;
                }

                if (listen)
                    y0 = y1 = 0.5f * (fd[0] + fd[1]);    // on entend ce que le détecteur écoute

                ch[0][i] = y0;

                if (nc > 1)
                    ch[1][i] = y1;

                frameOut = juce::jmax (frameOut, std::abs (y0), std::abs (y1));
                frameGr = juce::jmin (frameGr, juce::jmin (grDb[0], envChannels > 1 ? grDb[1] : grDb[0]));

                if (++frameCount >= frameLength)
                {
                    if (analyzer != nullptr)
                    {
                        const float f[CompPro::frameValues] = { gainToDb (frameIn), gainToDb (frameOut), frameGr };
                        analyzer->pushValues (f, CompPro::frameValues);
                    }

                    frameCount = 0;
                    frameIn = frameOut = 0.0f;
                    frameGr = 0.0f;
                }
            }

            if (meters != nullptr)
            {
                Meters::raise (meters->reduction, maxReduction);
                meters->values[0] = level;
                meters->values[1] = makeup;
                meters->values[2] = (float) lookahead;
            }
        }

    private:
        int thr, rat, att, rel, autoRel, kn, det, hpf, mk, autoMk, mx, sty, rng, la, hld, lnk, sm, lis;
        double sr = 44100.0;
        Dsp::Biquad filter;
        juce::AudioBuffer<float> delay;
        int maxDelay = 1, writePos = 0, frameLength = 441, frameCount = 0;
        float ms[2] {}, grDb[2] {}, sustained[2] {};
        int holdLeft[2] {};
        float rmsCoef = 0.0f, sustainCoef = 0.0f, designedHpf = -1.0f, designedRms = -1.0f;
        float frameIn = 0.0f, frameOut = 0.0f, frameGr = 0.0f;
    };

    Preset preset (const char* category, const char* name, int theme, std::vector<std::pair<juce::String, float>> values)
    {
        values.push_back ({ "theme", (float) theme });
        Preset p;
        p.name = name;
        p.category = category;
        p.values = std::move (values);
        return p;
    }

    // Thèmes (index) : 0 Or, 1 Rubis, 2 Émeraude, 3 Saphir, 4 Améthyste, 5 Cuivre, 6 Glace, 7 Rose, 8 Citron, 9 Argent
    // Styles (index) : 0 Clean, 1 Classic, 2 Opto, 3 Vocal, 4 Mastering, 5 Bus, 6 Punch, 7 Pumping, 8 Smooth
    std::vector<Preset> factoryPresets()
    {
        return {
            // Vocals (les noms des rôles vocaux restent : la bibliothèque et les chaînes les utilisent)
            preset ("Vocals", "Modern Lead", 0, { { "style", 3 }, { "threshold", -20 }, { "ratio", 3 }, { "attack", 12 }, { "release", 140 }, { "knee", 6 } }),
            preset ("Vocals", "Afrobeat Lead", 0, { { "style", 3 }, { "threshold", -24 }, { "ratio", 4 }, { "attack", 5 }, { "release", 80 }, { "knee", 3 }, { "sidechainHpf", 90 } }),
            preset ("Vocals", "Smooth Lead", 0, { { "style", 8 }, { "threshold", -18 }, { "ratio", 2 }, { "attack", 25 }, { "release", 250 }, { "knee", 9 } }),
            preset ("Vocals", "Nice Pumping", 0, { { "style", 7 }, { "threshold", -26 }, { "ratio", 4 }, { "attack", 3 }, { "release", 180 }, { "knee", 4 }, { "mix", 85 } }),
            preset ("Vocals", "Rap Upfront", 0, { { "style", 6 }, { "threshold", -24 }, { "ratio", 5 }, { "attack", 4 }, { "release", 70 }, { "knee", 2 }, { "sidechainHpf", 100 } }),
            preset ("Vocals", "Soft Opto Voice", 0, { { "style", 2 }, { "threshold", -22 }, { "ratio", 3 }, { "attack", 10 }, { "release", 200 }, { "knee", 6 } }),
            preset ("Vocals", "Choir Compression", 0, { { "style", 1 }, { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 30 }, { "release", 300 }, { "knee", 9 } }),
            preset ("Vocals", "Harmony Control", 0, { { "style", 3 }, { "threshold", -22 }, { "ratio", 3.5f }, { "attack", 15 }, { "release", 180 }, { "knee", 6 } }),
            preset ("Vocals", "Soft Backings", 0, { { "style", 8 }, { "threshold", -18 }, { "ratio", 2 }, { "attack", 30 }, { "release", 280 }, { "knee", 9 } }),
            preset ("Vocals", "Present Backings", 0, { { "style", 3 }, { "threshold", -23 }, { "ratio", 3.5f }, { "attack", 10 }, { "release", 120 }, { "knee", 4 } }),
            preset ("Vocals", "Aggressive Ad-libs", 0, { { "style", 6 }, { "threshold", -26 }, { "ratio", 6 }, { "attack", 3 }, { "release", 70 }, { "knee", 2 } }),
            preset ("Vocals", "Smooth Ad-libs", 0, { { "style", 8 }, { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 18 }, { "release", 200 }, { "knee", 8 } }),
            preset ("Vocals", "Clean Speech", 0, { { "style", 0 }, { "threshold", -19 }, { "ratio", 2.5f }, { "attack", 8 }, { "release", 160 }, { "knee", 8 }, { "sidechainHpf", 100 } }),
            preset ("Vocals", "Podcast Voice", 0, { { "style", 3 }, { "threshold", -21 }, { "ratio", 3 }, { "attack", 6 }, { "release", 130 }, { "knee", 6 }, { "sidechainHpf", 80 } }),
            preset ("Vocals", "Parallel Vocal Punch", 0, { { "style", 0 }, { "threshold", -35 }, { "ratio", 8 }, { "attack", 2 }, { "release", 100 }, { "mix", 40 } }),
            preset ("Vocals", "Vocal Leveler", 0, { { "style", 3 }, { "threshold", -28 }, { "ratio", 2.5f }, { "attack", 20 }, { "release", 300 }, { "knee", 12 }, { "autoRelease", 1 } }),

            // Drums
            preset ("Drums", "Kick Snap", 1, { { "style", 6 }, { "threshold", -18 }, { "ratio", 4 }, { "attack", 15 }, { "release", 60 }, { "knee", 2 }, { "detection", 0 } }),
            preset ("Drums", "Snare Crack", 1, { { "style", 6 }, { "threshold", -20 }, { "ratio", 5 }, { "attack", 8 }, { "release", 80 }, { "knee", 2 }, { "detection", 0 } }),
            preset ("Drums", "Drum Bus Glue", 1, { { "style", 5 }, { "threshold", -16 }, { "ratio", 4 }, { "attack", 30 }, { "release", 100 }, { "knee", 4 }, { "autoRelease", 1 } }),
            preset ("Drums", "Room Smash", 1, { { "style", 7 }, { "threshold", -38 }, { "ratio", 20 }, { "attack", 0.5f }, { "release", 120 }, { "mix", 35 }, { "detection", 0 } }),
            preset ("Drums", "Parallel Drums", 1, { { "style", 0 }, { "threshold", -34 }, { "ratio", 10 }, { "attack", 1 }, { "release", 90 }, { "mix", 40 }, { "detection", 0 } }),
            preset ("Drums", "Hi-Hat Tamer", 1, { { "style", 0 }, { "threshold", -22 }, { "ratio", 3 }, { "attack", 2 }, { "release", 60 }, { "knee", 6 }, { "sidechainHpf", 300 } }),

            // Bass
            preset ("Bass", "Bass Even", 5, { { "style", 2 }, { "threshold", -22 }, { "ratio", 4 }, { "attack", 20 }, { "release", 200 }, { "knee", 6 } }),
            preset ("Bass", "Bass Punch", 5, { { "style", 6 }, { "threshold", -20 }, { "ratio", 5 }, { "attack", 12 }, { "release", 90 }, { "knee", 3 } }),
            preset ("Bass", "808 Control", 5, { { "style", 0 }, { "threshold", -16 }, { "ratio", 6 }, { "attack", 5 }, { "release", 150 }, { "knee", 4 }, { "lookahead", 5 } }),
            preset ("Bass", "Kick Duck (Sidechain)", 5, { { "style", 7 }, { "threshold", -30 }, { "ratio", 8 }, { "attack", 1 }, { "release", 150 }, { "knee", 2 }, { "detection", 0 } }),
            preset ("Bass", "Smooth Sub", 5, { { "style", 8 }, { "threshold", -20 }, { "ratio", 3 }, { "attack", 30 }, { "release", 300 }, { "knee", 10 } }),

            // Guitars
            preset ("Guitars", "Acoustic Natural", 2, { { "style", 0 }, { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 150 }, { "knee", 8 } }),
            preset ("Guitars", "Strum Leveler", 2, { { "style", 2 }, { "threshold", -24 }, { "ratio", 3 }, { "attack", 10 }, { "release", 220 }, { "knee", 6 } }),
            preset ("Guitars", "Electric Sustain", 2, { { "style", 1 }, { "threshold", -28 }, { "ratio", 6 }, { "attack", 5 }, { "release", 300 }, { "knee", 4 } }),
            preset ("Guitars", "Afro Guitar Pluck", 2, { { "style", 6 }, { "threshold", -20 }, { "ratio", 4 }, { "attack", 10 }, { "release", 80 }, { "knee", 3 } }),
            preset ("Guitars", "Funk Chop", 2, { { "style", 6 }, { "threshold", -22 }, { "ratio", 5 }, { "attack", 6 }, { "release", 60 }, { "knee", 2 }, { "detection", 0 } }),

            // Keys
            preset ("Keys", "Piano Gentle", 3, { { "style", 8 }, { "threshold", -20 }, { "ratio", 2 }, { "attack", 20 }, { "release", 250 }, { "knee", 10 } }),
            preset ("Keys", "Piano Pop", 3, { { "style", 1 }, { "threshold", -22 }, { "ratio", 3 }, { "attack", 12 }, { "release", 150 }, { "knee", 6 } }),
            preset ("Keys", "Pad Breathing", 3, { { "style", 7 }, { "threshold", -28 }, { "ratio", 4 }, { "attack", 10 }, { "release", 250 }, { "knee", 6 } }),
            preset ("Keys", "Synth Lead Tight", 3, { { "style", 0 }, { "threshold", -18 }, { "ratio", 4 }, { "attack", 5 }, { "release", 100 }, { "knee", 4 } }),
            preset ("Keys", "Organ Smooth", 3, { { "style", 2 }, { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 300 }, { "knee", 8 } }),

            // Mix Bus
            preset ("Mix Bus", "Bus Glue", 4, { { "style", 5 }, { "threshold", -14 }, { "ratio", 2 }, { "attack", 30 }, { "release", 200 }, { "knee", 6 }, { "autoRelease", 1 } }),
            preset ("Mix Bus", "Vocal Bus Glue", 4, { { "style", 5 }, { "threshold", -16 }, { "ratio", 1.8f }, { "attack", 30 }, { "release", 300 }, { "autoRelease", 1 }, { "knee", 6 } }),
            preset ("Mix Bus", "Vocal Density", 4, { { "style", 1 }, { "threshold", -28 }, { "ratio", 5 }, { "attack", 8 }, { "release", 110 }, { "mix", 55 }, { "knee", 4 } }),
            preset ("Mix Bus", "Afrobeat Vocal Density", 4, { { "style", 1 }, { "threshold", -32 }, { "ratio", 6 }, { "attack", 4 }, { "release", 90 }, { "mix", 45 }, { "sidechainHpf", 90 } }),
            preset ("Mix Bus", "Gentle Mix Bus", 4, { { "style", 4 }, { "threshold", -12 }, { "ratio", 1.5f }, { "attack", 30 }, { "release", 300 }, { "knee", 10 } }),
            preset ("Mix Bus", "Wide Bus (Mid/Side)", 4, { { "style", 5 }, { "threshold", -16 }, { "ratio", 2 }, { "attack", 25 }, { "release", 200 }, { "stereoMode", 1 }, { "link", 50 } }),

            // Mastering
            preset ("Mastering", "Master Transparent", 6, { { "style", 4 }, { "threshold", -10 }, { "ratio", 1.5f }, { "attack", 30 }, { "release", 250 }, { "knee", 12 }, { "lookahead", 5 } }),
            preset ("Mastering", "Master Glue", 6, { { "style", 4 }, { "threshold", -12 }, { "ratio", 2 }, { "attack", 20 }, { "release", 200 }, { "knee", 10 }, { "autoRelease", 1 } }),
            preset ("Mastering", "Master Punch", 6, { { "style", 6 }, { "threshold", -12 }, { "ratio", 2 }, { "attack", 25 }, { "release", 120 }, { "knee", 6 } }),
            preset ("Mastering", "Master Peak Catch", 6, { { "style", 0 }, { "threshold", -6 }, { "ratio", 10 }, { "attack", 0.5f }, { "release", 80 }, { "knee", 3 }, { "lookahead", 10 }, { "detection", 0 } }),
            preset ("Mastering", "Master Wide (Mid/Side)", 6, { { "style", 4 }, { "threshold", -12 }, { "ratio", 1.8f }, { "attack", 25 }, { "release", 220 }, { "knee", 10 }, { "stereoMode", 1 }, { "link", 60 } }),

            // Creative
            preset ("Creative", "Big Pump", 7, { { "style", 7 }, { "threshold", -34 }, { "ratio", 10 }, { "attack", 1 }, { "release", 250 }, { "knee", 2 } }),
            preset ("Creative", "Crushed", 7, { { "style", 0 }, { "threshold", -45 }, { "ratio", 30 }, { "attack", 0.2f }, { "release", 60 }, { "detection", 0 } }),
            preset ("Creative", "New York Parallel", 7, { { "style", 1 }, { "threshold", -35 }, { "ratio", 8 }, { "attack", 2 }, { "release", 100 }, { "mix", 40 } }),
            preset ("Creative", "Breathing Room", 7, { { "style", 7 }, { "threshold", -30 }, { "ratio", 6 }, { "attack", 5 }, { "release", 400 }, { "hold", 50 } }),
            preset ("Creative", "Lo-Fi Squash", 9, { { "style", 6 }, { "threshold", -40 }, { "ratio", 20 }, { "attack", 0.1f }, { "release", 40 }, { "sidechainHpf", 400 } }),
            preset ("Creative", "Side Only Squeeze", 8, { { "style", 0 }, { "threshold", -30 }, { "ratio", 6 }, { "attack", 10 }, { "release", 150 }, { "stereoMode", 1 }, { "link", 0 } }),
        };
    }
}

//==============================================================================
int CompPro::upgradeLegacyCompressors (juce::ValueTree state)
{
    // Phase 6 : l'ancien « Compresseur » du moteur devient Comp Pro, avec ses réglages (style Clean, détection crête,
    // genou dur, compensation manuelle = son ancien gain de sortie). Ses automations, en d'autres unités, ne sont pas reprises.
    int converted = 0;

    if (state.hasType (te::IDs::PLUGIN) && state[te::IDs::type].toString() == "compressor")
    {
        auto get = [&] (const juce::Identifier& id, float def) { return state.hasProperty (id) ? (float) state[id] : def; };
        const float thresholdGain = get (te::IDs::threshold, juce::Decibels::decibelsToGain (-6.0f));
        const float ratioValue = get (te::IDs::ratio, 0.5f);       // le moteur range 1 / ratio
        const float attackMs = get (te::IDs::attack, 100.0f);
        const float releaseMs = get (te::IDs::release, 100.0f);
        const float outDb = get (te::IDs::outputDb, 0.0f);

        for (auto id : { te::IDs::threshold, te::IDs::ratio, te::IDs::attack, te::IDs::release, te::IDs::outputDb,
                         te::IDs::inputDb, te::IDs::sidechainTrigger })
            state.removeProperty (id, nullptr);

        for (int i = state.getNumChildren(); --i >= 0;)
            if (state.getChild (i).hasType (te::IDs::AUTOMATIONCURVE))
                state.removeChild (i, nullptr);

        state.setProperty (te::IDs::type, "docartComp", nullptr);
        state.setProperty ("fx_threshold", juce::jlimit (-60.0f, 0.0f, gainToDb (thresholdGain)), nullptr);
        state.setProperty ("fx_ratio", juce::jlimit (1.0f, 100.0f, ratioValue > 0.01f ? 1.0f / ratioValue : 100.0f), nullptr);
        state.setProperty ("fx_attack", juce::jlimit (0.01f, 250.0f, attackMs), nullptr);
        state.setProperty ("fx_release", juce::jlimit (5.0f, 2500.0f, releaseMs), nullptr);
        state.setProperty ("fx_makeup", juce::jlimit (-12.0f, 24.0f, outDb), nullptr);
        state.setProperty ("fx_autoMakeup", 0.0f, nullptr);
        state.setProperty ("fx_knee", 0.0f, nullptr);
        state.setProperty ("fx_detection", 0.0f, nullptr);
        return 1;
    }

    for (int i = 0; i < state.getNumChildren(); ++i)
        converted += upgradeLegacyCompressors (state.getChild (i));

    return converted;
}

float CompPro::transfer (const float* p, float inDb)
{
    const auto& d = compDescriptor();
    auto v = [&] (const char* id) { return p[d.indexOf (id)]; };
    const int style = juce::jlimit (0, numStyles - 1, juce::roundToInt (v ("style")));
    const float t = v ("threshold"), r = v ("ratio"), k = v ("knee");
    float gr = Dsp::compressorGainDb (inDb, t, r, effectiveKnee (style, k));

    if (v ("range") < 59.95f)
        gr = juce::jmax (gr, -v ("range"));

    const float makeup = v ("makeup") + (v ("autoMakeup") > 0.5f ? autoMakeupDb (style, t, r, k) : 0.0f);
    return inDb + gr + makeup;
}

const Descriptor& compDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartComp";
        d.name = "Comp Pro";
        d.shortName = "Comp Pro";
        d.menuHint = "compresseur complet, 9 styles, sidechain";
        d.category = "Dynamique";
        d.tagline = "Ce qui dépasse le seuil est baissé selon le ratio. Styles, sidechain, lookahead, mid/side, mélange parallèle."_fr;
        // Les 11 premiers identifiants sont ceux de l'ancien Compresseur, mêmes valeurs par défaut : les anciens projets
        // s'ouvrent à l'identique. Les nouveaux réglages partent de valeurs neutres (style Clean = l'ancien son).
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -60.0f, 0.0f, -18.0f),
            ratio ("ratio", "Ratio", "RATIO", 1.0f, 100.0f, 4.0f, 4.0f),
            db ("knee", "Genou", "GENOU", 0.0f, 36.0f, 6.0f),
            ms ("attack", "Attaque", "ATTAQUE", 0.01f, 250.0f, 10.0f, 10.0f, 2),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 2500.0f, 120.0f, 150.0f),
            toggle ("autoRelease", "Relâchement automatique"_fr, "AUTO", false),
            choice ("detection", "Détection"_fr, "DÉTECTION"_fr, { "Crête"_fr, "RMS" }, 1),
            hz ("sidechainHpf", "Coupe-bas du sidechain", "COUPE-BAS SC", 20.0f, 500.0f, 20.0f, 80.0f),
            db ("makeup", "Gain de compensation", "COMPENSATION", -12.0f, 24.0f, 0.0f),
            toggle ("autoMakeup", "Compensation automatique", "AUTO", true),
            percent ("mix", "Mélange (parallèle)"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f),
            choice ("style", "Style", "STYLE", CompPro::getStyleNames(), 0),
            db ("range", "Plage (réduction maximale)"_fr, "PLAGE", 0.0f, 60.0f, 60.0f, 0),
            ms ("lookahead", "Lookahead (anticipation)", "LOOKAHEAD", 0.0f, 20.0f, 0.0f, 0.0f, 1),
            ms ("hold", "Maintien"_fr, "MAINTIEN"_fr, 0.0f, 500.0f, 0.0f, 50.0f, 0),
            percent ("link", "Liaison stéréo"_fr, "LIAISON"_fr, 0.0f, 100.0f, 100.0f),
            choice ("stereoMode", "Mode stéréo"_fr, "MODE", { "Gauche / droite", "Mid / side" }, 0),
            toggle ("scListen", "Écouter le sidechain"_fr, "ÉCOUTE SC"_fr, false),
            choice ("theme", "Thème de couleur"_fr, "THÈME"_fr, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" }, 0),
        };

        for (auto& p : d.params)
            if (p.id == "lookahead" || p.id == "theme")
                p.instant = true;

        d.sections = {
            { "COMPRESSION", { "threshold", "ratio", "knee", "style" } },
            { "TEMPS", { "attack", "release", "autoRelease", "hold" } },
            { "SIDECHAIN", { "detection", "sidechainHpf", "scListen", "lookahead" } },
            { "SORTIE", { "makeup", "autoMakeup", "mix", "range" } },
        };
        d.presets = factoryPresets();
        d.createProcessor = [] { return std::make_unique<CompProProcessor> (compDescriptor()); };
        d.createEditor = [] (EditorHost& h) { return createCompProEditor (h); };
        d.analyzerCapacity = 4096;
        d.sidechain = true;
        d.latencyCanChange = true;
        d.width = 1000;
        d.height = 640;
        d.resizable = true;
        d.minWidth = 900;
        d.minHeight = 600;
        return d;
    }();

    return d;
}

} // namespace Fx
