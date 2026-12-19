// =============================================================================
//  Les égaliseurs analogiques (phase 8) : Pultec, API, Neve, SSL. Chacun a ses filtres (leur forme, leurs
//  fréquences, leur façon de réagir au gain) et son étage de couleur, qui s'entend vraiment :
//    - Pultec : filtres passifs (le grave qu'on monte et qu'on baisse en même temps creuse juste au-dessus),
//      étage à lampe (harmoniques paires : chaleur), graves et aigus musicaux, bande d'air ;
//    - API : largeur proportionnelle (plus on monte, plus la cloche se resserre : punch, présence),
//      étage d'ampli à transistors (harmoniques impaires franches) ;
//    - Neve : plateau grave à bosse, médium large, transformateurs (les graves s'épaississent : densité),
//      étage classe A (paires + impaires : chaleur) ;
//    - SSL : précision de console (les gains sont exacts, 4 bandes entièrement réglables, filtres), étage
//      très propre (rien d'ajouté tant que CONSOLE est à 0).
//  La courbe de l'écran est calculée avec les mêmes filtres que le son (à bas niveau, la couleur ne compte pas).
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"
#include "Fx/FxEqScreen.h"

namespace Fx
{

namespace
{
    int I (const Descriptor& d, const char* id)     { const int i = d.indexOf (id); jassert (i >= 0); return i; }

    Preset preset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }

    constexpr int maxSections = 12;

    /** Les filtres d'un égaliseur pour ces réglages (et la fréquence d'échantillonnage). */
    struct Design
    {
        Dsp::Coeffs c[maxSections];
        int n = 0;

        void add (const Dsp::Coeffs& x)     { if (n < maxSections) c[n++] = x; }

        float db (double f, double sr) const
        {
            double sum = 0.0;

            for (int i = 0; i < n; ++i)
                sum += Eq::dbAt (c[i], f, sr);

            return (float) sum;
        }
    };

    enum class Colour { pultec, api, neve, ssl };

    /** Le traitement commun : les filtres (refaits à chaque bloc, les réglages glissent déjà), puis l'étage de couleur. */
    class AnalogProcessor  : public Processor
    {
    public:
        AnalogProcessor (std::function<void (const float*, double, Design&)> d, Colour c, int driveIndex)
            : design (std::move (d)), colour (c), drive (driveIndex) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            dcBlock.c = Dsp::highPass1 (sr, 8.0);
            lowSplit.c = Dsp::lowPass1 (sr, 150.0);
            reset();
        }

        void reset() override
        {
            for (auto& f : filters)
                f.reset();

            dcBlock.reset();
            lowSplit.reset();
            designed.n = 0;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            Design now;
            design (p, sr, now);

            if (now.n != designed.n)
                for (auto& f : filters)
                    f.reset();

            for (int i = 0; i < now.n; ++i)
                filters[(size_t) i].c = now.c[i];

            designed = now;
            nc = juce::jmin (nc, 2);
            const float amount = drive >= 0 ? p[drive] / 100.0f : 0.0f;

            for (int c = 0; c < nc; ++c)
            {
                float* d = ch[c];

                for (int i = 0; i < n; ++i)
                {
                    float y = d[i];

                    for (int s = 0; s < now.n; ++s)
                        y = filters[(size_t) s].process (y, c);

                    d[i] = character (y, c, amount);
                }
            }
        }

    private:
        inline float character (float x, int ch, float amount) noexcept
        {
            switch (colour)
            {
                case Colour::pultec:
                {
                    // Étage à lampe : asymétrique (harmoniques paires), le continu retiré ensuite
                    const float y = Dyn::satTube (x, 0.15f + amount * 2.5f);
                    return dcBlock.process (y, ch);
                }

                case Colour::api:
                    // Ampli à transistors : symétrique, franc (harmoniques impaires)
                    return Dyn::satOdd (x, 0.1f + amount * 2.2f);

                case Colour::neve:
                {
                    // Transformateur : les graves saturent plus (ils s'épaississent), puis l'étage classe A
                    const float low = lowSplit.process (x, ch);
                    float y = x - low + Dyn::satOdd (low, 0.4f + amount * 3.5f);
                    y = Dyn::satTube (y, 0.1f + amount * 1.4f);
                    return dcBlock.process (y, ch);
                }

                case Colour::ssl:
                default:
                    // Console : propre ; CONSOLE ajoute un peu d'impaires, seulement si on la pousse
                    return amount > 0.0f ? Dyn::satOdd (x, amount * 1.2f) : x;
            }
        }

        std::function<void (const float*, double, Design&)> design;
        Colour colour;
        int drive = -1;
        double sr = 44100.0;
        std::array<Dsp::Biquad, maxSections> filters;
        Dsp::Biquad dcBlock, lowSplit;
        Design designed;
    };

    /** Pente de 18 dB/oct (1er ordre + Butterworth du 2e ordre). */
    void highPass18 (Design& d, double sr, double f)
    {
        d.add (Dsp::highPass1 (sr, f));
        d.add (Dsp::highPass (sr, f, 1.0));
    }

    /** La fenêtre commune, avec l'écran de courbe et ses poignées. */
    void attachCurveWindow (Descriptor& d, std::function<void (const float*, double, Design&)> design, std::vector<Eq::Node> nodes,
                            float rangeDb, juce::String help, int width, int height)
    {
        Rack::Info info;
        info.kind = Rack::Kind::equalizer;
        info.width = width;
        info.height = height;
        info.help = std::move (help);
        info.screen = [design, nodes, rangeDb] (EditorHost& h) -> std::unique_ptr<Rack::Screen>
        {
            Eq::ScreenSpec s;
            s.rangeDb = rangeDb;
            s.nodes = nodes;
            s.response = [design] (const float* p, const float*, double f)
            {
                Design x;
                design (p, Eq::displaySampleRate, x);
                return x.db (f, Eq::displaySampleRate);
            };
            s.hint = "Glisser une poignée : fréquence et niveau ; molette : largeur ; double-clic : remise à zéro"_fr;
            return std::make_unique<Eq::CurveScreen> (h, std::move (s));
        };

        Rack::attach (d, info);
    }

    Eq::Node node (const juce::String& label, const juce::String& freqId, std::vector<float> choices, const juce::String& gainId,
                   bool onCurve, juce::uint32 colour, const juce::String& qId = {}, const juce::String& onId = {}, bool invert = false)
    {
        Eq::Node n;
        n.label = label;
        n.freqId = freqId;
        n.freqChoices = std::move (choices);
        n.gainId = gainId;
        n.gainOnCurve = onCurve;
        n.colour = juce::Colour (colour);
        n.qId = qId;
        n.onId = onId;
        n.invertGain = invert;
        return n;
    }
}

//==============================================================================
//  Pultec
//==============================================================================
const Descriptor& pultecDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartPultec";
        d.name = d.shortName = "Pultec";
        d.menuHint = "chaleur, graves et aigus musicaux (lampe)";
        d.category = "EQ";
        d.tagline = "Graves : monter et baisser en même temps creuse juste au-dessus. Aigus larges ou serrés, bande d'air à 16 kHz. Lampe : chaleur."_fr;

        static const std::vector<float> lowF { 20, 30, 60, 100 }, highF { 3000, 4000, 5000, 8000, 10000, 12000, 16000 }, attF { 5000, 10000, 20000 };
        d.params.push_back (choice ("lowFreq", "Graves : fréquence"_fr, "FRÉQUENCE"_fr, { "20 Hz", "30 Hz", "60 Hz", "100 Hz" }, 2));
        d.params.push_back (plain ("lowBoost", "Graves : monter", "MONTER", 0.0f, 10.0f, 0.0f, 1));
        d.params.push_back (plain ("lowAtten", "Graves : baisser", "BAISSER", 0.0f, 10.0f, 0.0f, 1));
        d.params.push_back (choice ("highFreq", "Aigus : fréquence"_fr, "FRÉQUENCE"_fr, { "3 kHz", "4 kHz", "5 kHz", "8 kHz", "10 kHz", "12 kHz", "16 kHz" }, 4));
        d.params.push_back (plain ("highBoost", "Aigus : monter", "MONTER", 0.0f, 10.0f, 0.0f, 1));
        d.params.push_back (plain ("bandwidth", "Aigus : largeur (0 étroit, 10 large)"_fr, "LARGEUR", 0.0f, 10.0f, 5.0f, 1));
        d.params.push_back (choice ("attenFreq", "Aigus baissés : fréquence"_fr, "FRÉQUENCE"_fr, { "5 kHz", "10 kHz", "20 kHz" }, 1));
        d.params.push_back (plain ("highAtten", "Aigus : baisser", "BAISSER", 0.0f, 10.0f, 0.0f, 1));
        d.params.push_back (percent ("tube", "Lampe (chaleur)", "LAMPE", 0.0f, 100.0f, 35.0f));
        d.params.push_back (Dyn::themeParam (1));

        d.sections = { { "GRAVES", { "lowFreq", "lowBoost", "lowAtten" } },
                       { "AIGUS", { "highFreq", "highBoost", "bandwidth" } },
                       { "AIGUS BAISSÉS"_fr, { "attenFreq", "highAtten" } },
                       { "LAMPE", { "tube" } } };

        const int iLowF = I (d, "lowFreq"), iLowB = I (d, "lowBoost"), iLowA = I (d, "lowAtten"), iHighF = I (d, "highFreq"),
                  iHighB = I (d, "highBoost"), iBw = I (d, "bandwidth"), iAttF = I (d, "attenFreq"), iHighA = I (d, "highAtten");

        auto design = [=] (const float* p, double sr, Design& x)
        {
            const double lf = lowF[(size_t) juce::jlimit (0, 3, juce::roundToInt (p[iLowF]))];
            const double hf = highF[(size_t) juce::jlimit (0, 6, juce::roundToInt (p[iHighF]))];
            const double af = attF[(size_t) juce::jlimit (0, 2, juce::roundToInt (p[iAttF]))];

            // Le grave monté : un plateau doux ; le grave baissé : un plateau plus haut et plus large (le creux)
            // (toutes les sections sont toujours là, même à zéro : un réglage qui passe par zéro ne fait pas de clic)
            // (monter 10 + baisser 10 à 60 Hz : environ +7 dB vers 30 Hz et un creux de -4 dB vers 150 Hz)
            x.add (Dsp::shelf (sr, lf, 0.9, p[iLowB] * 1.35, false));
            x.add (Dsp::shelf (sr, lf * 1.8, 0.35, -p[iLowA] * 0.8, false));

            // Les aigus montés : une cloche, de serrée (0) à très large (10)
            x.add (Dsp::peak (sr, hf, 2.5 * std::pow (0.35 / 2.5, p[iBw] / 10.0), p[iHighB] * 1.8));
            x.add (Dsp::shelf (sr, af, 0.6, -p[iHighA] * 2.0, true));
        };

        d.presets = {
            preset ("Vocals", "Vocal Air Band", { { "highFreq", 6 }, { "highBoost", 4 }, { "bandwidth", 9 }, { "attenFreq", 2 }, { "highAtten", 1 } }),
            preset ("Vocals", "Vocal Warm Body", { { "lowFreq", 3 }, { "lowBoost", 3 }, { "lowAtten", 2 }, { "highFreq", 4 }, { "highBoost", 2 }, { "tube", 50 } }),
            preset ("Vocals", "Vocal Silky Top", { { "highFreq", 5 }, { "highBoost", 3 }, { "bandwidth", 8 }, { "attenFreq", 1 }, { "highAtten", 2 } }),
            preset ("Drums", "Kick Low End Trick", { { "lowFreq", 2 }, { "lowBoost", 6 }, { "lowAtten", 4 }, { "tube", 45 } }),
            preset ("Bass", "Bass Fat and Tight", { { "lowFreq", 1 }, { "lowBoost", 5 }, { "lowAtten", 3 }, { "highFreq", 0 }, { "highBoost", 2 }, { "bandwidth", 3 } }),
            preset ("Guitars", "Acoustic Shine", { { "lowFreq", 3 }, { "lowAtten", 3 }, { "highFreq", 4 }, { "highBoost", 3 }, { "bandwidth", 6 } }),
            preset ("Keys", "Piano Glow", { { "lowFreq", 2 }, { "lowBoost", 2 }, { "highFreq", 5 }, { "highBoost", 2 }, { "bandwidth", 9 }, { "tube", 45 } }),
            preset ("Mix Bus", "Mix Bus Sweetener", { { "lowFreq", 1 }, { "lowBoost", 2 }, { "lowAtten", 1 }, { "highFreq", 6 }, { "highBoost", 2 }, { "bandwidth", 10 } }),
            preset ("Mastering", "Master Subtle Lift", { { "lowFreq", 1 }, { "lowBoost", 1.5f }, { "highFreq", 6 }, { "highBoost", 1.5f }, { "bandwidth", 10 },
                                                         { "tube", 20 }, { "theme", 3 } }),
            preset ("Creative", "Warm Tube Drive", { { "tube", 100 }, { "lowFreq", 2 }, { "lowBoost", 3 }, { "highFreq", 3 }, { "highBoost", 3 }, { "theme", 8 } }),
        };

        d.createProcessor = [design, tube = I (d, "tube")] { return std::make_unique<AnalogProcessor> (design, Colour::pultec, tube); };

        attachCurveWindow (d, design,
                           { node ("Graves", "lowFreq", lowF, "lowBoost", true, 0xff3dd68c),
                             node ("Aigus", "highFreq", highF, "highBoost", true, 0xfff5a524, "bandwidth"),
                             node ("Air", "attenFreq", attF, "highAtten", true, 0xff4fb3ff, {}, {}, true) },
                           18.0f,
                           "Pultec : un égaliseur à lampe, passif.\n\nGRAVES : MONTER et BAISSER à la même fréquence en même temps : le "
                           "grave monte et un creux se forme juste au-dessus (graves pleins mais nets). AIGUS : une cloche, LARGEUR de "
                           "étroite (0) à très large (10) ; 16 kHz large = la bande d'air. AIGUS BAISSÉS : adoucir le haut. LAMPE : "
                           "la chaleur de l'étage à lampe (harmoniques paires), plus forte quand le son est fort.\n\nÉcran : glisser "
                           "une poignée à gauche / droite = fréquence, en haut / bas = monter (ou baisser pour la poignée Air) ; "
                           "molette sur Aigus = largeur ; double-clic = remise à zéro."_fr,
                           1000, 620);
        return d;
    }();

    return d;
}

//==============================================================================
//  API
//==============================================================================
const Descriptor& apiEqDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartApiEq";
        d.name = d.shortName = "API";
        d.menuHint = "punch et présence"_fr;
        d.category = "EQ";
        d.tagline = "3 bandes à largeur proportionnelle : plus tu montes, plus la cloche se resserre. PUNCH : l'ampli qui pousse."_fr;

        static const std::vector<float> lowF { 50, 100, 200, 300, 400 }, midF { 400, 800, 1500, 3000, 5000 }, highF { 5000, 7000, 10000, 12500, 15000 };
        d.params.push_back (choice ("lowFreq", "Graves : fréquence"_fr, "FRÉQUENCE"_fr, { "50 Hz", "100 Hz", "200 Hz", "300 Hz", "400 Hz" }, 1));
        d.params.push_back (db ("lowGain", "Graves : niveau", "NIVEAU", -12.0f, 12.0f, 0.0f));
        d.params.push_back (choice ("lowShape", "Graves : forme", "FORME", { "Plateau", "Cloche" }, 0));
        d.params.push_back (choice ("midFreq", "Médium : fréquence"_fr, "FRÉQUENCE"_fr, { "400 Hz", "800 Hz", "1,5 kHz", "3 kHz", "5 kHz" }, 2));
        d.params.push_back (db ("midGain", "Médium : niveau"_fr, "NIVEAU", -12.0f, 12.0f, 0.0f));
        d.params.push_back (choice ("highFreq", "Aigus : fréquence"_fr, "FRÉQUENCE"_fr, { "5 kHz", "7 kHz", "10 kHz", "12,5 kHz", "15 kHz" }, 2));
        d.params.push_back (db ("highGain", "Aigus : niveau", "NIVEAU", -12.0f, 12.0f, 0.0f));
        d.params.push_back (choice ("highShape", "Aigus : forme", "FORME", { "Plateau", "Cloche" }, 0));
        d.params.push_back (toggle ("filter", "Filtre (garde 50 Hz - 15 kHz)", "FILTRE", false));
        d.params.push_back (percent ("drive", "Punch (l'ampli pousse)", "PUNCH", 0.0f, 100.0f, 30.0f));
        d.params.push_back (Dyn::themeParam (2));

        d.sections = { { "GRAVES", { "lowFreq", "lowGain", "lowShape" } },
                       { "MÉDIUM"_fr, { "midFreq", "midGain" } },
                       { "AIGUS", { "highFreq", "highGain", "highShape" } },
                       { "AMPLI", { "filter", "drive" } } };

        const int iLowF = I (d, "lowFreq"), iLowG = I (d, "lowGain"), iLowS = I (d, "lowShape"), iMidF = I (d, "midFreq"), iMidG = I (d, "midGain"),
                  iHighF = I (d, "highFreq"), iHighG = I (d, "highGain"), iHighS = I (d, "highShape"), iFilter = I (d, "filter");

        auto design = [=] (const float* p, double sr, Design& x)
        {
            // Largeur proportionnelle : la cloche se resserre quand le gain grandit
            auto propQ = [] (float g) { return 0.4 + 0.13 * std::abs ((double) g); };
            const double lf = lowF[(size_t) juce::jlimit (0, 4, juce::roundToInt (p[iLowF]))];
            const double mf = midF[(size_t) juce::jlimit (0, 4, juce::roundToInt (p[iMidF]))];
            const double hf = highF[(size_t) juce::jlimit (0, 4, juce::roundToInt (p[iHighF]))];

            if (p[iFilter] > 0.5f)
            {
                x.add (Dsp::highPass (sr, 50.0, 0.7071));
                x.add (Dsp::lowPass (sr, 15000.0, 0.7071));
            }

            x.add (p[iLowS] > 0.5f ? Dsp::peak (sr, lf, propQ (p[iLowG]), p[iLowG]) : Dsp::shelf (sr, lf, 0.55 + 0.02 * std::abs (p[iLowG]), p[iLowG], false));
            x.add (Dsp::peak (sr, mf, propQ (p[iMidG]), p[iMidG]));
            x.add (p[iHighS] > 0.5f ? Dsp::peak (sr, hf, propQ (p[iHighG]), p[iHighG]) : Dsp::shelf (sr, hf, 0.55 + 0.02 * std::abs (p[iHighG]), p[iHighG], true));
        };

        d.presets = {
            preset ("Vocals", "Vocal Presence Push", { { "midFreq", 3 }, { "midGain", 3 }, { "lowFreq", 1 }, { "lowGain", -2 }, { "highFreq", 2 }, { "highGain", 2 } }),
            preset ("Vocals", "Rap Vocal Punch", { { "lowFreq", 2 }, { "lowGain", 2 }, { "lowShape", 1 }, { "midFreq", 3 }, { "midGain", 4 }, { "drive", 55 } }),
            preset ("Drums", "Kick Thump and Snap", { { "lowFreq", 0 }, { "lowGain", 5 }, { "lowShape", 1 }, { "midFreq", 0 }, { "midGain", -4 }, { "highFreq", 0 },
                                                      { "highGain", 4 }, { "highShape", 1 }, { "drive", 50 } }),
            preset ("Drums", "Snare Crack", { { "lowFreq", 2 }, { "lowGain", 3 }, { "lowShape", 1 }, { "midFreq", 4 }, { "midGain", 4 }, { "drive", 45 } }),
            preset ("Bass", "Bass Growl", { { "lowFreq", 1 }, { "lowGain", 3 }, { "midFreq", 1 }, { "midGain", 4 }, { "filter", 1 }, { "drive", 60 } }),
            preset ("Guitars", "Electric Guitar Bite", { { "lowFreq", 1 }, { "lowGain", -3 }, { "midFreq", 3 }, { "midGain", 3 }, { "highFreq", 0 }, { "highGain", 2 } }),
            preset ("Keys", "Keys Forward", { { "midFreq", 2 }, { "midGain", 2 }, { "highFreq", 2 }, { "highGain", 2 } }),
            preset ("Mix Bus", "Mix Bus Punch", { { "lowFreq", 0 }, { "lowGain", 2 }, { "midFreq", 3 }, { "midGain", 1.5f }, { "highFreq", 3 }, { "highGain", 2 },
                                                  { "drive", 40 } }),
            preset ("Mastering", "Master Gentle Punch", { { "lowFreq", 0 }, { "lowGain", 1 }, { "highFreq", 4 }, { "highGain", 1 }, { "drive", 15 }, { "theme", 3 } }),
            preset ("Creative", "Driven Midrange", { { "midFreq", 1 }, { "midGain", 8 }, { "filter", 1 }, { "drive", 100 }, { "theme", 8 } }),
        };

        d.createProcessor = [design, drive = I (d, "drive")] { return std::make_unique<AnalogProcessor> (design, Colour::api, drive); };

        attachCurveWindow (d, design,
                           { node ("Graves", "lowFreq", lowF, "lowGain", false, 0xff3dd68c),
                             node ("Médium"_fr, "midFreq", midF, "midGain", false, 0xfff2d024),
                             node ("Aigus", "highFreq", highF, "highGain", false, 0xffd66bd6) },
                           15.0f,
                           "API : 3 bandes, fréquences choisies parmi 5 chacune. La largeur est proportionnelle : un petit réglage "
                           "est large et doux, un grand réglage se resserre (punch, présence sans brouiller). FORME : plateau ou "
                           "cloche pour les graves et les aigus. FILTRE : garde 50 Hz - 15 kHz. PUNCH : l'ampli à transistors qui "
                           "pousse (harmoniques impaires franches).\n\nÉcran : glisser une poignée = fréquence (les 5 choix) et niveau ; "
                           "double-clic = 0 dB."_fr,
                           1000, 620);
        return d;
    }();

    return d;
}

//==============================================================================
//  Neve
//==============================================================================
const Descriptor& neveEqDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartNeveEq";
        d.name = d.shortName = "Neve";
        d.menuHint = "chaleur et densité (transformateurs)"_fr;
        d.category = "EQ";
        d.tagline = "Plateau grave à bosse, médium large, aigus à 12 kHz. DENSITÉ : les transformateurs épaississent les graves."_fr;

        static const std::vector<float> hpF { 20, 50, 80, 160, 300 }, lowF { 35, 60, 110, 220 }, midF { 360, 700, 1600, 3200, 4800, 7200 }, highF { 12000 };
        d.params.push_back (choice ("hpf", "Coupe-bas (18 dB/oct)", "COUPE-BAS", { "Arrêt"_fr, "50 Hz", "80 Hz", "160 Hz", "300 Hz" }, 0));
        d.params.push_back (choice ("lowFreq", "Graves : fréquence"_fr, "FRÉQUENCE"_fr, { "35 Hz", "60 Hz", "110 Hz", "220 Hz" }, 2));
        d.params.push_back (db ("lowGain", "Graves : niveau", "NIVEAU", -16.0f, 16.0f, 0.0f));
        d.params.push_back (choice ("midFreq", "Médium : fréquence"_fr, "FRÉQUENCE"_fr, { "360 Hz", "700 Hz", "1,6 kHz", "3,2 kHz", "4,8 kHz", "7,2 kHz" }, 2));
        d.params.push_back (db ("midGain", "Médium : niveau"_fr, "NIVEAU", -18.0f, 18.0f, 0.0f));
        d.params.push_back (db ("highGain", "Aigus 12 kHz : niveau", "NIVEAU", -16.0f, 16.0f, 0.0f));
        d.params.push_back (percent ("drive", "Densité (transformateurs, classe A)"_fr, "DENSITÉ"_fr, 0.0f, 100.0f, 40.0f));
        d.params.push_back (Dyn::themeParam (6));

        d.sections = { { "COUPE-BAS", { "hpf" } },
                       { "GRAVES", { "lowFreq", "lowGain" } },
                       { "MÉDIUM"_fr, { "midFreq", "midGain" } },
                       { "AIGUS 12 kHz", { "highGain" } },
                       { "COULEUR", { "drive" } } };

        const int iHp = I (d, "hpf"), iLowF = I (d, "lowFreq"), iLowG = I (d, "lowGain"), iMidF = I (d, "midFreq"), iMidG = I (d, "midGain"),
                  iHighG = I (d, "highGain");

        auto design = [=] (const float* p, double sr, Design& x)
        {
            const int hp = juce::jlimit (0, 4, juce::roundToInt (p[iHp]));

            if (hp > 0)
                highPass18 (x, sr, hpF[(size_t) hp]);

            // Le plateau grave a une bosse (et un petit creux au-dessus quand on monte) : Q au-dessus de 0,707
            x.add (Dsp::shelf (sr, lowF[(size_t) juce::jlimit (0, 3, juce::roundToInt (p[iLowF]))], 1.1, p[iLowG], false));
            x.add (Dsp::peak (sr, midF[(size_t) juce::jlimit (0, 5, juce::roundToInt (p[iMidF]))], 1.4, p[iMidG]));
            x.add (Dsp::shelf (sr, 12000.0, 0.6, p[iHighG], true));
        };

        d.presets = {
            preset ("Vocals", "Vocal Thick and Present", { { "hpf", 2 }, { "lowFreq", 2 }, { "lowGain", 2 }, { "midFreq", 3 }, { "midGain", 3 }, { "highGain", 2 },
                                                           { "drive", 50 } }),
            preset ("Vocals", "Vocal Warm Air", { { "hpf", 2 }, { "midFreq", 1 }, { "midGain", -2 }, { "highGain", 4 }, { "drive", 40 } }),
            preset ("Drums", "Drum Bus Weight", { { "hpf", 0 }, { "lowFreq", 1 }, { "lowGain", 4 }, { "midFreq", 4 }, { "midGain", 3 }, { "drive", 65 } }),
            preset ("Drums", "Snare Fat", { { "hpf", 2 }, { "lowFreq", 3 }, { "lowGain", 4 }, { "midFreq", 4 }, { "midGain", 2 }, { "drive", 55 } }),
            preset ("Bass", "Bass Big Bottom", { { "lowFreq", 1 }, { "lowGain", 5 }, { "midFreq", 1 }, { "midGain", 3 }, { "drive", 70 } }),
            preset ("Guitars", "Guitar Thick Mids", { { "hpf", 2 }, { "midFreq", 2 }, { "midGain", 4 }, { "highGain", -2 }, { "drive", 60 } }),
            preset ("Keys", "Keys Rich Body", { { "hpf", 1 }, { "lowFreq", 2 }, { "lowGain", 2 }, { "highGain", 2 }, { "drive", 45 } }),
            preset ("Mix Bus", "Mix Bus Density", { { "lowFreq", 1 }, { "lowGain", 1.5f }, { "highGain", 1.5f }, { "drive", 55 } }),
            preset ("Mastering", "Master Analog Weight", { { "lowFreq", 0 }, { "lowGain", 1 }, { "highGain", 1 }, { "drive", 25 }, { "theme", 3 } }),
            preset ("Creative", "Saturated Console", { { "hpf", 3 }, { "midFreq", 2 }, { "midGain", 6 }, { "drive", 100 }, { "theme", 8 } }),
        };

        d.createProcessor = [design, drive = I (d, "drive")] { return std::make_unique<AnalogProcessor> (design, Colour::neve, drive); };

        attachCurveWindow (d, design,
                           { node ("Coupe-bas", "hpf", hpF, {}, true, 0xff4fb3ff),
                             node ("Graves", "lowFreq", lowF, "lowGain", false, 0xff3dd68c),
                             node ("Médium"_fr, "midFreq", midF, "midGain", false, 0xfff2d024),
                             node ("Aigus", {}, highF, "highGain", false, 0xffd66bd6) },
                           18.0f,
                           "Neve : une tranche de console à transformateurs.\n\nCOUPE-BAS : 18 dB/oct. GRAVES : un plateau avec sa "
                           "bosse (et un léger creux au-dessus quand on monte). MÉDIUM : une cloche large, 6 fréquences. AIGUS : un "
                           "plateau à 12 kHz. DENSITÉ : les transformateurs (les graves saturent un peu plus, ils s'épaississent) et "
                           "l'étage classe A (chaleur), plus présents quand le son est fort.\n\nÉcran : glisser une poignée = "
                           "fréquence et niveau ; double-clic = 0 dB."_fr,
                           1000, 620);
        return d;
    }();

    return d;
}

//==============================================================================
//  SSL
//==============================================================================
const Descriptor& sslEqDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartSslEq";
        d.name = d.shortName = "SSL";
        d.menuHint = "égaliseur de console, précis (pas le SSL Bus)"_fr;
        d.category = "EQ";
        d.tagline = "4 bandes réglables au dixième, coupe-bas et coupe-haut : la précision d'une console. Propre tant que CONSOLE est à 0."_fr;

        d.params.push_back (toggle ("hpOn", "Coupe-bas : allumé"_fr, "COUPE-BAS", false));
        d.params.push_back (hz ("hpFreq", "Coupe-bas : fréquence (18 dB/oct)"_fr, "FRÉQUENCE"_fr, 16.0f, 350.0f, 80.0f, 80.0f));
        d.params.push_back (toggle ("lpOn", "Coupe-haut : allumé"_fr, "COUPE-HAUT", false));
        d.params.push_back (hz ("lpFreq", "Coupe-haut : fréquence (12 dB/oct)"_fr, "FRÉQUENCE"_fr, 3000.0f, 22000.0f, 18000.0f, 9000.0f));
        d.params.push_back (hz ("lfFreq", "Graves : fréquence"_fr, "FRÉQUENCE"_fr, 30.0f, 450.0f, 100.0f, 100.0f));
        d.params.push_back (db ("lfGain", "Graves : niveau", "NIVEAU", -15.0f, 15.0f, 0.0f));
        d.params.push_back (toggle ("lfBell", "Graves : en cloche", "CLOCHE", false));
        d.params.push_back (hz ("lmfFreq", "Bas-médium : fréquence"_fr, "FRÉQUENCE"_fr, 200.0f, 2500.0f, 600.0f, 700.0f));
        d.params.push_back (db ("lmfGain", "Bas-médium : niveau"_fr, "NIVEAU", -15.0f, 15.0f, 0.0f));
        d.params.push_back (plain ("lmfQ", "Bas-médium : largeur (Q)"_fr, "Q", 0.5f, 2.5f, 1.0f, 2));
        d.params.push_back (hz ("hmfFreq", "Haut-médium : fréquence"_fr, "FRÉQUENCE"_fr, 600.0f, 7000.0f, 2500.0f, 2000.0f));
        d.params.push_back (db ("hmfGain", "Haut-médium : niveau"_fr, "NIVEAU", -15.0f, 15.0f, 0.0f));
        d.params.push_back (plain ("hmfQ", "Haut-médium : largeur (Q)"_fr, "Q", 0.5f, 2.5f, 1.0f, 2));
        d.params.push_back (hz ("hfFreq", "Aigus : fréquence"_fr, "FRÉQUENCE"_fr, 1500.0f, 16000.0f, 8000.0f, 6000.0f));
        d.params.push_back (db ("hfGain", "Aigus : niveau", "NIVEAU", -15.0f, 15.0f, 0.0f));
        d.params.push_back (toggle ("hfBell", "Aigus : en cloche", "CLOCHE", false));
        d.params.push_back (choice ("curve", "Largeur des cloches : classique (fixe) ou proportionnelle au gain", "COURBE", { "Classique", "Proportionnelle" }, 0));
        d.params.push_back (percent ("drive", "Console (un peu de couleur si on pousse)", "CONSOLE", 0.0f, 100.0f, 0.0f));
        d.params.push_back (Dyn::themeParam (4));

        d.sections = { { "FILTRES", { "hpOn", "hpFreq", "lpOn", "lpFreq" } },
                       { "GRAVES", { "lfFreq", "lfGain", "lfBell" } },
                       { "BAS-MÉDIUM"_fr, { "lmfFreq", "lmfGain", "lmfQ" } },
                       { "HAUT-MÉDIUM"_fr, { "hmfFreq", "hmfGain", "hmfQ" } },
                       { "AIGUS", { "hfFreq", "hfGain", "hfBell" } },
                       { "CONSOLE", { "curve", "drive" } } };

        const int iHpOn = I (d, "hpOn"), iHpF = I (d, "hpFreq"), iLpOn = I (d, "lpOn"), iLpF = I (d, "lpFreq"), iLfF = I (d, "lfFreq"), iLfG = I (d, "lfGain"),
                  iLfB = I (d, "lfBell"), iLmF = I (d, "lmfFreq"), iLmG = I (d, "lmfGain"), iLmQ = I (d, "lmfQ"), iHmF = I (d, "hmfFreq"), iHmG = I (d, "hmfGain"),
                  iHmQ = I (d, "hmfQ"), iHfF = I (d, "hfFreq"), iHfG = I (d, "hfGain"), iHfB = I (d, "hfBell"), iCurve = I (d, "curve");

        auto design = [=] (const float* p, double sr, Design& x)
        {
            const bool prop = juce::roundToInt (p[iCurve]) == 1;
            auto q = [prop] (float baseQ, float g) { return prop ? baseQ * (0.5 + std::abs ((double) g) / 15.0) : (double) baseQ; };

            if (p[iHpOn] > 0.5f)    highPass18 (x, sr, p[iHpF]);
            if (p[iLpOn] > 0.5f)    x.add (Dsp::lowPass (sr, p[iLpF], 0.7071));

            x.add (p[iLfB] > 0.5f ? Dsp::peak (sr, p[iLfF], q (1.0f, p[iLfG]), p[iLfG]) : Dsp::shelf (sr, p[iLfF], prop ? 0.9 : 0.7071, p[iLfG], false));

            x.add (Dsp::peak (sr, p[iLmF], q (p[iLmQ], p[iLmG]), p[iLmG]));
            x.add (Dsp::peak (sr, p[iHmF], q (p[iHmQ], p[iHmG]), p[iHmG]));
            x.add (p[iHfB] > 0.5f ? Dsp::peak (sr, p[iHfF], q (1.0f, p[iHfG]), p[iHfG]) : Dsp::shelf (sr, p[iHfF], prop ? 0.9 : 0.7071, p[iHfG], true));
        };

        d.presets = {
            preset ("Vocals", "Vocal Console Polish", { { "hpOn", 1 }, { "hpFreq", 90 }, { "lmfFreq", 350 }, { "lmfGain", -2.5f }, { "hmfFreq", 3500 },
                                                        { "hmfGain", 2 }, { "hfFreq", 10000 }, { "hfGain", 2.5f } }),
            preset ("Vocals", "Vocal Nasal Fix", { { "hpOn", 1 }, { "hpFreq", 80 }, { "lmfFreq", 1000 }, { "lmfGain", -4 }, { "lmfQ", 2.2f } }),
            preset ("Drums", "Kick Console Shape", { { "lfFreq", 60 }, { "lfGain", 4 }, { "lfBell", 1 }, { "lmfFreq", 350 }, { "lmfGain", -5 }, { "lmfQ", 1.8f },
                                                     { "hmfFreq", 3500 }, { "hmfGain", 4 }, { "curve", 1 } }),
            preset ("Drums", "Overheads Clean Air", { { "hpOn", 1 }, { "hpFreq", 150 }, { "hfFreq", 12000 }, { "hfGain", 3 } }),
            preset ("Bass", "Bass Console Tight", { { "hpOn", 1 }, { "hpFreq", 35 }, { "lfFreq", 80 }, { "lfGain", 2 }, { "lmfFreq", 300 }, { "lmfGain", -3 },
                                                    { "hmfFreq", 800 }, { "hmfGain", 2 } }),
            preset ("Guitars", "Guitar Clean Cut", { { "hpOn", 1 }, { "hpFreq", 100 }, { "lpOn", 1 }, { "lpFreq", 11000 }, { "hmfFreq", 2500 }, { "hmfGain", 2 } }),
            preset ("Keys", "Keys Make Room", { { "hpOn", 1 }, { "hpFreq", 120 }, { "lmfFreq", 450 }, { "lmfGain", -2 }, { "hmfFreq", 2500 }, { "hmfGain", -1.5f } }),
            preset ("Mix Bus", "Mix Bus Precision", { { "lfFreq", 50 }, { "lfGain", 1 }, { "hfFreq", 12000 }, { "hfGain", 1.5f } }),
            preset ("Mastering", "Master Surgical Clean", { { "hpOn", 1 }, { "hpFreq", 20 }, { "lmfFreq", 250 }, { "lmfGain", -1 }, { "lmfQ", 1.5f }, { "theme", 3 } }),
            preset ("Creative", "Pushed Console", { { "drive", 100 }, { "hmfFreq", 2000 }, { "hmfGain", 6 }, { "curve", 1 }, { "theme", 8 } }),
        };

        d.createProcessor = [design, drive = I (d, "drive")] { return std::make_unique<AnalogProcessor> (design, Colour::ssl, drive); };

        attachCurveWindow (d, design,
                           { node ("Coupe-bas", "hpFreq", {}, {}, true, 0xff4fb3ff, {}, "hpOn"),
                             node ("Graves", "lfFreq", {}, "lfGain", false, 0xff3dd68c),
                             node ("Bas-méd."_fr, "lmfFreq", {}, "lmfGain", false, 0xffa3e048, "lmfQ"),
                             node ("Haut-méd."_fr, "hmfFreq", {}, "hmfGain", false, 0xfff5a524, "hmfQ"),
                             node ("Aigus", "hfFreq", {}, "hfGain", false, 0xffd66bd6),
                             node ("Coupe-haut", "lpFreq", {}, {}, true, 0xff9a8cff, {}, "lpOn") },
                           18.0f,
                           "SSL : l'égaliseur d'une tranche de console (rien à voir avec le compresseur SSL Bus).\n\n4 bandes "
                           "réglables librement : GRAVES et AIGUS en plateau (ou en CLOCHE), BAS-MÉDIUM et HAUT-MÉDIUM avec leur "
                           "largeur (Q). FILTRES : coupe-bas 18 dB/oct, coupe-haut 12 dB/oct. COURBE : Classique (largeur fixe) ou "
                           "Proportionnelle (la cloche se resserre quand le gain grandit). CONSOLE : propre à 0, un peu de couleur si "
                           "on pousse.\n\nÉcran : glisser une poignée = fréquence et niveau (Maj = fin) ; molette = largeur ; "
                           "double-clic = 0 dB (ou allumer / éteindre un filtre)."_fr,
                           1100, 640);
        return d;
    }();

    return d;
}

} // namespace Fx
