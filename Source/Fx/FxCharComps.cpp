// =============================================================================
//  Les compresseurs à caractère de la famille Dynamique (phase 6, suite) :
//  SSL Bus, 1176, Opto, LA-2A, ASA-6A, Vari-Mu, D-Comp, et les parallèles Parallèle Comp, Devil Doc, MV2.
//  Un seul moteur (CharComp) réglé autrement pour chacun : détecteur, courbe, temps, cellule optique,
//  relâchement automatique, lampe ou transistor, filtres du détecteur, mélange parallèle.
//  Les références servent à comprendre le comportement ; aucun code, nom de marque ou dessin repris.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"

namespace Fx
{

namespace
{
    using Dyn::CompCore;

    //==============================================================================
    /** Ce que chaque compresseur règle, en plus du cœur. */
    struct Setup
    {
        float inputDb = 0.0f;           // poussée avant le compresseur (1176, Vari-Mu, Devil Doc)
        float makeupDb = 0.0f;          // gain après
        float mix = 1.0f;               // 1 = tout compressé ; 0 = tout naturel
        float scHpf = 0.0f;             // coupe-bas du détecteur (Hz, 0 = non)
        float emphasisDb = 0.0f;        // aigus ajoutés au détecteur (il réagit plus aux « s » et aux cymbales)
        float colour = 0.0f;            // quantité de couleur
        int colourType = 0;             // 0 : aucune, 1 : lampe, 2 : transistor
        bool colourFollowsGr = false;   // la couleur grandit avec la réduction (FET)
        float colourDriveDb = 0.0f;     // le son est poussé de tant dans la saturation, puis ramené (Devil Doc)
        bool midSide = false;           // deux compresseurs : milieu et côtés
        float wetLowpass = 0.0f;        // aigus coupés sur la partie compressée (Hz, 0 = non)
        float wetTiltDb = 0.0f;         // timbre de la partie compressée (+ : plus clair, - : plus sombre)
    };

    using Configure = void (*) (const float* p, CompCore&, Setup&);

    /** La courbe statique pour l'écran : sortie (dB) pour une entrée (dB) avec ces réglages. */
    float staticTransfer (Configure configure, const float* p, float inDb)
    {
        CompCore core;
        Setup s;
        configure (p, core, s);
        const float level = inDb + s.inputDb;
        float g = 0.0f;

        switch (core.curve)
        {
            case CompCore::Curve::standard:
            case CompCore::Curve::feedback: g = Dsp::compressorGainDb (level, core.threshold, core.ratio, core.knee); break;
            case CompCore::Curve::variMu:   g = Dyn::variMuGainDb (level, core.threshold, core.ratio, core.variMuWidth); break;
        }

        const float wet = level + juce::jmax (-core.range, g) + s.makeupDb;
        const float mixed = s.mix * dbToGain (wet) + (1.0f - s.mix) * dbToGain (inDb);
        return gainToDb (mixed);
    }

    //==============================================================================
    class CharComp  : public Processor
    {
    public:
        CharComp (const Descriptor& d, Configure c) : configure (c), mixIndex (d.indexOf ("mix")) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;

            for (auto& c : cores)
                c.prepare (sr);

            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            for (auto& c : cores)
                c.reset();

            for (auto* f : { &scHp, &emphasis, &wetLp, &tiltLow, &tiltHigh })
                f->reset();

            prevOut[0] = prevOut[1] = 0.0f;
            designed = {};
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            Setup s;
            configure (p, cores[0], s);
            copySettings (cores[0], cores[1]);
            cores[0].update();
            cores[1].update();
            designFilters (s);

            const bool feedback = cores[0].curve == CompCore::Curve::feedback;
            const bool useHp = s.scHpf > 21.0f, useEmph = s.emphasisDb > 0.05f, useLp = s.wetLowpass > 0.0f && s.wetLowpass < 19500.0f;
            const bool useTilt = std::abs (s.wetTiltDb) > 0.05f;
            const float inGain = dbToGain (s.inputDb), makeup = dbToGain (s.makeupDb), mix = juce::jlimit (0.0f, 1.0f, s.mix);
            const bool ms = s.midSide && nc > 1;
            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                float dry[2] = { ch[0][i], nc > 1 ? ch[1][i] : 0.0f };
                float x[2] = { dry[0], dry[1] };

                if (ms)
                {
                    x[0] = (dry[0] + dry[1]) * 0.5f;
                    x[1] = (dry[0] - dry[1]) * 0.5f;
                }

                float sc[2] = { 0.0f, 0.0f };

                for (int c = 0; c < nc; ++c)
                {
                    x[c] *= inGain;
                    float k = feedback ? prevOut[c] : x[c];

                    if (useHp)      k = scHp.process (k, c);
                    if (useEmph)    k = emphasis.process (k, c);

                    sc[c] = std::abs (k);
                    frames.addInput (std::abs (dry[c]));
                }

                float g[2];

                if (ms)
                {
                    g[0] = cores[0].process (sc[0]);
                    g[1] = cores[1].process (sc[1]);
                }
                else
                {
                    g[0] = g[1] = cores[0].process (nc > 1 ? juce::jmax (sc[0], sc[1]) : sc[0]);
                }

                for (int c = 0; c < nc; ++c)
                {
                    float y = x[c] * dbToGain (g[c]);

                    if (s.colourType != 0 && s.colour > 0.0f)
                    {
                        const float k = s.colour * (s.colourFollowsGr ? 0.25f + (-g[c]) / 8.0f : 1.0f);
                        const float drive = s.colourDriveDb > 0.0f ? dbToGain (s.colourDriveDb) : 1.0f;
                        y = (s.colourType == 1 ? Dyn::satTube (y * drive, k) : Dyn::satOdd (y * drive, k)) / drive;
                    }

                    prevOut[c] = y;

                    if (useLp)
                        y = wetLp.process (y, c);

                    if (useTilt)
                        y = tiltHigh.process (tiltLow.process (y, c), c);

                    x[c] = y * makeup;
                }

                if (ms)
                {
                    const float m = x[0], side = x[1];
                    x[0] = m + side;
                    x[1] = m - side;
                }

                for (int c = 0; c < nc; ++c)
                {
                    const float out = dry[c] + (x[c] - dry[c]) * mix;
                    ch[c][i] = out;
                    frames.addOutput (std::abs (out));
                }

                const float red = -juce::jmin (g[0], g[1]);
                maxReduction = juce::jmax (maxReduction, red);
                frames.addReduction (red);
                frames.tick (analyzer);
            }

            if (meters != nullptr)
                Meters::raise (meters->reduction, maxReduction);
        }

    private:
        static void copySettings (const CompCore& a, CompCore& b)
        {
            b.threshold = a.threshold; b.ratio = a.ratio; b.knee = a.knee; b.range = a.range; b.variMuWidth = a.variMuWidth;
            b.attackSeconds = a.attackSeconds; b.releaseSeconds = a.releaseSeconds; b.slowReleaseSeconds = a.slowReleaseSeconds;
            b.rms = a.rms; b.curve = a.curve; b.shape = a.shape; b.programRelease = a.programRelease;
        }

        void designFilters (const Setup& s)
        {
            if (s.scHpf != designed.scHpf)
                scHp.c = Dsp::highPass (sr, juce::jmax (20.0f, s.scHpf), 0.7071);

            if (s.emphasisDb != designed.emphasisDb)
                emphasis.c = Dsp::shelf (sr, 3000.0, 0.7071, s.emphasisDb, true);

            if (s.wetLowpass != designed.wetLowpass && s.wetLowpass > 0.0f)
                wetLp.c = Dsp::lowPass (sr, juce::jmin ((double) s.wetLowpass, 0.45 * sr), 0.7071);

            if (s.wetTiltDb != designed.wetTiltDb)
            {
                tiltLow.c = Dsp::shelf (sr, 250.0, 0.7071, -s.wetTiltDb * 0.5, false);
                tiltHigh.c = Dsp::shelf (sr, 3500.0, 0.7071, s.wetTiltDb * 0.5, true);
            }

            designed = s;
        }

        Configure configure;
        int mixIndex;
        double sr = 44100.0;
        CompCore cores[2];
        Dsp::Biquad scHp, emphasis, wetLp, tiltLow, tiltHigh;
        Setup designed;
        float prevOut[2] {};
        Rack::FrameWriter frames;
    };

    //==============================================================================
    // Les réglages de chacun : des paramètres vers le moteur
    //==============================================================================
    int I (const Descriptor& d, const char* id)     { const int i = d.indexOf (id); jassert (i >= 0); return i; }

    // ---- SSL Bus : VCA de bus, temps fixes, relâchement automatique, coupe-bas du détecteur
    void configureBus (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = busCompDescriptor();
        static const int thr = I (d, "threshold"), rat = I (d, "ratio"), att = I (d, "attack"), rel = I (d, "release"),
                         mk = I (d, "makeup"), hp = I (d, "scHpf"), mix = I (d, "mix");
        const float ratios[] = { 2.0f, 4.0f, 10.0f };
        const double attacks[] = { 0.0001, 0.0003, 0.001, 0.003, 0.010, 0.030 };
        const double releases[] = { 0.1, 0.3, 0.6, 1.2 };
        const int r = juce::jlimit (0, 4, juce::roundToInt (p[rel]));

        c.threshold = p[thr];
        c.ratio = ratios[juce::jlimit (0, 2, juce::roundToInt (p[rat]))];
        c.knee = 2.0f;
        c.attackSeconds = attacks[juce::jlimit (0, 5, juce::roundToInt (p[att]))];
        c.shape = r == 4 ? CompCore::Release::dual : CompCore::Release::log;
        c.releaseSeconds = r == 4 ? 0.1 : releases[r];
        c.slowReleaseSeconds = 1.2;
        s.makeupDb = p[mk];
        s.scHpf = p[hp] > 21.0f ? p[hp] : 0.0f;
        s.mix = p[mix] / 100.0f;
        s.colourType = 2;
        s.colour = 0.25f;
    }

    // ---- 1176 : FET, très rapide, poussée d'entrée vers un seuil fixe, ratios 4 / 8 / 12 / 20 / tous
    void configureFet (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = fetDescriptor();
        static const int in = I (d, "input"), out = I (d, "output"), att = I (d, "attack"), rel = I (d, "release"),
                         rat = I (d, "ratio"), mix = I (d, "mix");
        const int r = juce::jlimit (0, 4, juce::roundToInt (p[rat]));
        const float ratios[] = { 4.0f, 8.0f, 12.0f, 20.0f, 30.0f };
        const float knees[] = { 6.0f, 4.0f, 3.0f, 2.0f, 0.0f };

        c.threshold = -24.0f;
        c.ratio = ratios[r];
        c.knee = knees[r];
        c.attackSeconds = p[att] / 1000.0 * (r == 4 ? 0.5 : 1.0);
        c.releaseSeconds = p[rel] / 1000.0;
        s.inputDb = p[in];
        s.makeupDb = p[out];
        s.mix = p[mix] / 100.0f;
        s.colourType = 2;
        s.colour = r == 4 ? 1.6f : 0.6f;
        s.colourFollowsGr = true;
    }

    // ---- Opto : cellule optique douce, vitesse, aigus dans le détecteur
    void configureOpto (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = optoDescriptor();
        static const int thr = I (d, "threshold"), rat = I (d, "ratio"), spd = I (d, "speed"), gn = I (d, "gain"),
                         emp = I (d, "emphasis"), mix = I (d, "mix");
        const float speed = p[spd] / 100.0f;

        c.threshold = p[thr];
        c.ratio = p[rat];
        c.knee = 10.0f;
        c.rms = true;
        c.shape = CompCore::Release::opto;
        c.attackSeconds = 0.030 - 0.027 * speed;
        c.releaseSeconds = 0.06;
        c.slowReleaseSeconds = 0.5 + 3.0 * (1.0 - speed);
        s.makeupDb = p[gn];
        s.emphasisDb = p[emp] * 0.12f;
        s.mix = p[mix] / 100.0f;
        s.colourType = 1;
        s.colour = 0.15f;
    }

    // ---- LA-2A : contre-réaction optique, Réduction (peak reduction), Gain, Compresser / Limiter
    void configureLa2a (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = la2aDescriptor();
        static const int pr = I (d, "peakReduction"), gn = I (d, "gain"), md = I (d, "mode"), emp = I (d, "emphasis"), mix = I (d, "mix");
        const bool limit = p[md] > 0.5f;

        c.curve = CompCore::Curve::feedback;
        c.threshold = 2.0f - p[pr] * 0.6f;     // 0 : rien ne bouge ; 40 : -22 dB ; 100 : -58 dB
        c.ratio = limit ? 10.0f : 3.0f;
        c.knee = limit ? 6.0f : 12.0f;
        c.rms = true;
        c.shape = CompCore::Release::opto;
        c.attackSeconds = 0.010;
        c.releaseSeconds = 0.06;
        c.slowReleaseSeconds = 1.5;
        s.makeupDb = p[gn];
        s.emphasisDb = p[emp] * 0.12f;
        s.mix = p[mix] / 100.0f;
        s.colourType = 1;
        s.colour = 0.25f;
    }

    // ---- ASA-6A : lampe à contre-réaction, 6 temps, quantité de lampe
    void configureAsa (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = asaDescriptor();
        static const int thr = I (d, "threshold"), rat = I (d, "ratio"), tm = I (d, "time"), tube = I (d, "tube"),
                         gn = I (d, "gain"), mix = I (d, "mix");
        const double attacks[] = { 0.0005, 0.002, 0.005, 0.010, 0.020, 0.030 };
        const double releases[] = { 0.05, 0.12, 0.25, 0.5, 1.0, 0.3 };
        const int t = juce::jlimit (0, 5, juce::roundToInt (p[tm]));

        c.curve = CompCore::Curve::feedback;
        c.threshold = p[thr];
        c.ratio = p[rat];
        c.knee = 8.0f;
        c.rms = true;
        c.attackSeconds = attacks[t];
        c.releaseSeconds = releases[t];
        c.shape = t == 5 ? CompCore::Release::dual : CompCore::Release::log;
        c.slowReleaseSeconds = 2.0;
        s.makeupDb = p[gn];
        s.mix = p[mix] / 100.0f;
        s.colourType = 1;
        s.colour = 0.2f + p[tube] * 0.015f;
    }

    // ---- Vari-Mu : le ratio grandit avec le niveau, 6 constantes de temps, stéréo ou milieu / côtés
    void configureVariMu (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = variMuDescriptor();
        static const int in = I (d, "input"), thr = I (d, "threshold"), tm = I (d, "time"), md = I (d, "mode"),
                         out = I (d, "output"), mix = I (d, "mix");
        const double attacks[] = { 0.0002, 0.0002, 0.0004, 0.0004, 0.0004, 0.0002 };
        const double releases[] = { 0.3, 0.8, 2.0, 5.0, 2.0, 0.3 };
        const double slow[] = { 1.0, 1.0, 1.0, 1.0, 10.0, 10.0 };
        const int t = juce::jlimit (0, 5, juce::roundToInt (p[tm]));

        c.curve = CompCore::Curve::variMu;
        c.threshold = p[thr];
        c.ratio = 12.0f;
        c.variMuWidth = 15.0f;
        c.rms = true;
        c.attackSeconds = attacks[t];
        c.releaseSeconds = releases[t];
        c.shape = t >= 4 ? CompCore::Release::dual : CompCore::Release::log;
        c.slowReleaseSeconds = slow[t];
        s.inputDb = p[in];
        s.makeupDb = p[out];
        s.midSide = p[md] > 0.5f;
        s.mix = p[mix] / 100.0f;
        s.colourType = 1;
        s.colour = 0.45f;
    }

    // ---- D-Comp : simple et musical, relâchement automatique, caractère optique ou électro, chaud ou doux
    void configureDComp (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = dCompDescriptor();
        static const int thr = I (d, "threshold"), rat = I (d, "ratio"), att = I (d, "attack"), rel = I (d, "release"),
                         arc = I (d, "autoRelease"), chr = I (d, "character"), col = I (d, "colour"), gn = I (d, "gain"), mix = I (d, "mix");

        c.threshold = p[thr];
        c.ratio = p[rat];
        c.knee = 4.0f;
        c.rms = true;
        c.attackSeconds = p[att] / 1000.0;
        c.releaseSeconds = p[rel] / 1000.0;
        c.shape = p[arc] > 0.5f ? CompCore::Release::dual : CompCore::Release::log;
        c.slowReleaseSeconds = juce::jmax (0.5, p[rel] / 1000.0 * 4.0);
        c.programRelease = p[chr] < 0.5f ? 0.8f : -0.6f;
        s.makeupDb = p[gn];
        s.mix = p[mix] / 100.0f;
        s.colourType = p[col] < 0.5f ? 1 : 0;
        s.colour = 0.35f;
    }

    // ---- Parallèle Comp : compression forte mélangée au son naturel, timbre de la partie compressée
    void configureParallel (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = parallelDescriptor();
        static const int amt = I (d, "amount"), att = I (d, "attack"), rel = I (d, "release"), tone = I (d, "tone"), mix = I (d, "mix");
        const float a = p[amt] / 100.0f;

        c.threshold = -10.0f - a * 35.0f;
        c.ratio = 4.0f + a * 12.0f;
        c.knee = 2.0f;
        c.attackSeconds = p[att] / 1000.0;
        c.releaseSeconds = p[rel] / 1000.0;
        s.makeupDb = -0.8f * Dsp::compressorGainDb (-14.0f, c.threshold, c.ratio, c.knee);   // la partie compressée revient au niveau
        s.wetTiltDb = p[tone] * 0.06f;
        s.mix = p[mix] / 100.0f;
        s.colourType = 2;
        s.colour = 0.3f;
    }

    // ---- Devil Doc : écrasement poussé, lampe, aigus coupés, mélangé au son naturel
    void configureDevil (const float* p, CompCore& c, Setup& s)
    {
        static const auto& d = devilDocDescriptor();
        static const int cr = I (d, "crush"), dk = I (d, "darkness"), ds = I (d, "distortion"), mix = I (d, "mix"), lvl = I (d, "level");
        const float crush = p[cr] / 100.0f;

        c.threshold = -30.0f;
        c.ratio = 20.0f;
        c.knee = 0.0f;
        c.attackSeconds = 0.0002;
        c.releaseSeconds = 0.05;
        s.inputDb = crush * 24.0f;
        s.makeupDb = 12.0f - (12.0f + s.inputDb) / 20.0f + p[lvl];
        s.colourType = 1;
        s.colour = 0.5f + p[ds] * 0.02f;
        s.colourDriveDb = p[ds] * 0.3f;     // jusqu'à +30 dB dans la lampe : la partie écrasée sature franchement
        s.wetLowpass = 20000.0f * std::pow (0.06f, p[dk] / 100.0f);
        s.mix = p[mix] / 100.0f;
    }

    //==============================================================================
    // MV2 : remonte les détails faibles (compression vers le haut) et baisse les forts
    //==============================================================================
    class Mv2Processor  : public Processor
    {
    public:
        explicit Mv2Processor (const Descriptor& d) : lo (I (d, "low")), hi (I (d, "high")), gn (I (d, "gain")) {}

        static float gainFor (float levelDb, float low, float high) noexcept
        {
            // Bas niveau : sous -30 dB, le son remonte (ratio 3:1 vers le haut), jusqu'à +24 dB ; le silence n'est pas remonté
            constexpr float upThreshold = -30.0f;
            float up = 0.0f;

            if (levelDb < upThreshold)
            {
                up = juce::jmin (24.0f * low, (upThreshold - levelDb) * (2.0f / 3.0f));
                up *= juce::jlimit (0.0f, 1.0f, (levelDb + 90.0f) / 20.0f);
            }

            // Haut niveau : le seuil descend avec le bouton (0 -> 0 dB, 100 -> -30 dB), ratio 4:1
            const float down = Dsp::compressorGainDb (levelDb, -30.0f * high, 4.0f, 6.0f);
            return up + down;
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            rmsCoef = Dsp::timeCoef (sr, 0.010);
            attack = Dsp::timeCoef (sr, 0.003);
            release = Dsp::timeCoef (sr, 0.080);
            frames.prepare (sr);
            reset();
        }

        void reset() override       { ms = 0.0f; g = 0.0f; }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const float low = p[lo] / 100.0f, high = p[hi] / 100.0f, out = dbToGain (p[gn]);
            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                float peak = 0.0f, sq = 0.0f;

                for (int c = 0; c < nc; ++c)
                {
                    peak = juce::jmax (peak, std::abs (ch[c][i]));
                    sq = juce::jmax (sq, ch[c][i] * ch[c][i]);
                    frames.addInput (std::abs (ch[c][i]));
                }

                ms = sq + (ms - sq) * rmsCoef;
                const float t = gainFor (gainToDb (std::sqrt (ms) * 1.41421356f), low, high);
                g = t + (g - t) * (t < g ? attack : release);
                const float gain = dbToGain (g) * out;

                for (int c = 0; c < nc; ++c)
                {
                    ch[c][i] *= gain;
                    frames.addOutput (std::abs (ch[c][i]));
                }

                maxReduction = juce::jmax (maxReduction, -g);
                frames.addReduction (juce::jmax (0.0f, -g));
                frames.tick (analyzer);
                juce::ignoreUnused (peak);
            }

            if (meters != nullptr)
                Meters::raise (meters->reduction, juce::jmax (0.0f, maxReduction));
        }

    private:
        int lo, hi, gn;
        double sr = 44100.0;
        float rmsCoef = 0.0f, attack = 0.0f, release = 0.0f, ms = 0.0f, g = 0.0f;
        Rack::FrameWriter frames;
    };

    //==============================================================================
    /** Un réglage d'usine, plus court à écrire. */
    Preset preset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }

    Rack::Info compInfo (Configure c, const char* lineId, juce::String help)
    {
        Rack::Info info;
        info.kind = Rack::Kind::compressor;
        info.transfer = [c] (const float* p, float inDb) { return staticTransfer (c, p, inDb); };
        info.lineId = lineId;
        info.help = std::move (help);
        return info;
    }
}

//==============================================================================
const Descriptor& busCompDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartBusComp";
        d.name = d.shortName = "SSL Bus";
        d.menuHint = "compresseur de bus : colle les chœurs, les groupes, le mix"_fr;
        d.category = "Dynamique";
        d.tagline = "Colle les chœurs, les groupes et le mix. Relâchement Auto : il suit la musique."_fr;
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -40.0f, 0.0f, -12.0f),
            choice ("ratio", "Ratio", "RATIO", { "2:1", "4:1", "10:1" }, 1),
            db ("makeup", "Gain de compensation", "GAIN", 0.0f, 20.0f, 0.0f),
            choice ("attack", "Attaque (ms)", "ATTAQUE (ms)", { "0,1", "0,3", "1", "3", "10", "30" }, 3),
            choice ("release", "Relâchement (s)"_fr, "RELÂCHEMENT (s)"_fr, { "0,1", "0,3", "0,6", "1,2", "Auto" }, 4),
            hz ("scHpf", "Coupe-bas du détecteur"_fr, "COUPE-BAS SC", 20.0f, 400.0f, 20.0f, 100.0f),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (3),
        };
        d.sections = {
            { "COMPRESSION", { "threshold", "ratio", "makeup" } },
            { "TEMPS", { "attack", "release" } },
            { "DÉTECTEUR ET MIX"_fr, { "scHpf", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Backing Vocals Glue", { { "threshold", -16 }, { "ratio", 1 }, { "attack", 3 }, { "release", 4 }, { "makeup", 3 }, { "theme", 3 } }),
            preset ("Vocals", "Vocal Group Gentle", { { "threshold", -12 }, { "ratio", 0 }, { "attack", 4 }, { "release", 4 }, { "makeup", 2 }, { "theme", 3 } }),
            preset ("Vocals", "Choir Smooth", { { "threshold", -14 }, { "ratio", 0 }, { "attack", 5 }, { "release", 3 }, { "makeup", 2 }, { "theme", 5 } }),
            preset ("Drums", "Drum Bus Punch", { { "threshold", -18 }, { "ratio", 1 }, { "attack", 4 }, { "release", 1 }, { "makeup", 4 }, { "theme", 1 } }),
            preset ("Drums", "Drum Bus Smash", { { "threshold", -28 }, { "ratio", 2 }, { "attack", 0 }, { "release", 0 }, { "makeup", 8 }, { "mix", 50 }, { "theme", 1 } }),
            preset ("Bass", "Bass Group Steady", { { "threshold", -14 }, { "ratio", 1 }, { "attack", 3 }, { "release", 4 }, { "makeup", 2 } }),
            preset ("Guitars", "Guitar Bus Glue", { { "threshold", -12 }, { "ratio", 0 }, { "attack", 4 }, { "release", 2 }, { "makeup", 2 }, { "scHpf", 80 } }),
            preset ("Keys", "Keys Bus Soft", { { "threshold", -10 }, { "ratio", 0 }, { "attack", 5 }, { "release", 4 }, { "makeup", 1 } }),
            preset ("Mix Bus", "Mix Glue 2 dB", { { "threshold", -10 }, { "ratio", 0 }, { "attack", 4 }, { "release", 4 }, { "makeup", 2 }, { "scHpf", 60 }, { "theme", 3 } }),
            preset ("Mix Bus", "Mix Glue 4 dB", { { "threshold", -16 }, { "ratio", 1 }, { "attack", 4 }, { "release", 4 }, { "makeup", 4 }, { "scHpf", 60 }, { "theme", 3 } }),
            preset ("Mix Bus", "Afrobeat Mix Bounce", { { "threshold", -14 }, { "ratio", 1 }, { "attack", 3 }, { "release", 1 }, { "makeup", 3 }, { "scHpf", 90 }, { "theme", 2 } }),
            preset ("Mastering", "Master Gentle Glue", { { "threshold", -8 }, { "ratio", 0 }, { "attack", 5 }, { "release", 4 }, { "makeup", 1 }, { "scHpf", 60 }, { "theme", 0 } }),
            preset ("Creative", "Parallel Crush", { { "threshold", -36 }, { "ratio", 2 }, { "attack", 0 }, { "release", 0 }, { "makeup", 14 }, { "mix", 35 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (busCompDescriptor(), configureBus); };
        Rack::attach (d, compInfo (configureBus, "threshold",
            "SSL Bus colle plusieurs sons ensemble (chœurs, batterie, mix). Commence en ratio 2:1 ou 4:1, attaque 10 ou 30 ms, "
            "relâchement Auto, et baisse le seuil jusqu'à 2 à 4 dB de réduction sur l'aiguille. COUPE-BAS SC : les graves ne font plus pomper."_fr));
        return d;
    }();

    return d;
}

const Descriptor& fetDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartFet";
        d.name = d.shortName = "1176";
        d.menuHint = "compresseur FET rapide et agressif, parfait sur le lead";
        d.category = "Dynamique";
        d.tagline = "Rapide et agressif : la voix lead reste devant. Plus de POUSSÉE = plus de compression."_fr;
        d.params = {
            db ("input", "Poussée (entrée du compresseur)"_fr, "POUSSÉE"_fr, 0.0f, 48.0f, 18.0f),
            db ("output", "Niveau de sortie du compresseur", "NIVEAU", -40.0f, 12.0f, -8.0f),
            ms ("attack", "Attaque", "ATTAQUE", 0.02f, 0.8f, 0.2f, 0.2f, 2),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 50.0f, 1100.0f, 300.0f, 300.0f, 0),
            choice ("ratio", "Ratio", "RATIO", { "4", "8", "12", "20", "Tous" }, 0),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (1),
        };
        d.sections = {
            { "NIVEAUX", { "input", "output" } },
            { "TEMPS", { "attack", "release" } },
            { "RATIO ET MIX", { "ratio", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Lead Vocal Upfront", { { "input", 20 }, { "output", -10 }, { "attack", 0.3f }, { "release", 250 }, { "ratio", 0 }, { "theme", 1 } }),
            preset ("Vocals", "Lead Vocal Aggressive", { { "input", 28 }, { "output", -16 }, { "attack", 0.1f }, { "release", 150 }, { "ratio", 1 }, { "theme", 1 } }),
            preset ("Vocals", "Rap Vocal Control", { { "input", 24 }, { "output", -13 }, { "attack", 0.15f }, { "release", 120 }, { "ratio", 2 }, { "theme", 8 } }),
            preset ("Vocals", "Ad-libs Bite", { { "input", 30 }, { "output", -18 }, { "attack", 0.05f }, { "release", 100 }, { "ratio", 3 } }),
            preset ("Drums", "Snare Crack", { { "input", 22 }, { "output", -12 }, { "attack", 0.6f }, { "release", 80 }, { "ratio", 1 }, { "theme", 2 } }),
            preset ("Drums", "Room Mics All Buttons", { { "input", 34 }, { "output", -22 }, { "attack", 0.02f }, { "release", 60 }, { "ratio", 4 }, { "mix", 60 }, { "theme", 8 } }),
            preset ("Bass", "Bass Grip", { { "input", 20 }, { "output", -10 }, { "attack", 0.4f }, { "release", 400 }, { "ratio", 0 } }),
            preset ("Guitars", "Guitar Sustain", { { "input", 24 }, { "output", -12 }, { "attack", 0.5f }, { "release", 600 }, { "ratio", 1 } }),
            preset ("Keys", "Piano Even", { { "input", 16 }, { "output", -7 }, { "attack", 0.6f }, { "release", 500 }, { "ratio", 0 } }),
            preset ("Creative", "All Buttons Parallel", { { "input", 40 }, { "output", -24 }, { "attack", 0.02f }, { "release", 50 }, { "ratio", 4 }, { "mix", 40 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (fetDescriptor(), configureFet); };
        Rack::attach (d, compInfo (configureFet, {},
            "1176 : le seuil est fixe, c'est la POUSSÉE qui fait compresser ; le NIVEAU remet le volume. ATTAQUE très rapide (0,02 à 0,8 ms). "
            "Ratio 4 pour la voix, 8 à 20 pour serrer, « Tous » pour l'effet écrasé (à mélanger avec MIX)."_fr));
        return d;
    }();

    return d;
}

const Descriptor& optoDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartOpto";
        d.name = d.shortName = "Opto";
        d.menuHint = "compression optique douce et musicale";
        d.category = "Dynamique";
        d.tagline = "Doux et musical : la cellule optique revient vite puis lentement, sans pomper."_fr;
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -50.0f, 0.0f, -20.0f),
            ratio ("ratio", "Ratio", "RATIO", 1.5f, 10.0f, 3.0f, 3.0f),
            percent ("speed", "Vitesse (lente à rapide)"_fr, "VITESSE", 0.0f, 100.0f, 50.0f),
            db ("gain", "Gain de compensation", "GAIN", 0.0f, 24.0f, 0.0f),
            percent ("emphasis", "Aigus dans le détecteur"_fr, "AIGUS SC", 0.0f, 100.0f, 0.0f),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (2),
        };
        d.sections = {
            { "COMPRESSION", { "threshold", "ratio", "gain" } },
            { "CARACTÈRE"_fr, { "speed", "emphasis", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Vocal Smooth Leveler", { { "threshold", -24 }, { "ratio", 3 }, { "speed", 40 }, { "gain", 4 }, { "theme", 2 } }),
            preset ("Vocals", "Soft Ballad Vocal", { { "threshold", -20 }, { "ratio", 2 }, { "speed", 25 }, { "gain", 3 }, { "theme", 5 } }),
            preset ("Vocals", "Backing Vocals Silk", { { "threshold", -22 }, { "ratio", 2.5f }, { "speed", 50 }, { "gain", 3 }, { "emphasis", 30 } }),
            preset ("Bass", "Bass Opto Even", { { "threshold", -24 }, { "ratio", 4 }, { "speed", 35 }, { "gain", 5 }, { "theme", 4 } }),
            preset ("Guitars", "Acoustic Guitar Soft", { { "threshold", -20 }, { "ratio", 3 }, { "speed", 60 }, { "gain", 3 } }),
            preset ("Keys", "Keys Gentle", { { "threshold", -18 }, { "ratio", 2 }, { "speed", 30 }, { "gain", 2 } }),
            preset ("Mix Bus", "Mix Opto Touch", { { "threshold", -12 }, { "ratio", 1.5f }, { "speed", 20 }, { "gain", 1 }, { "theme", 0 } }),
            preset ("Drums", "Drum Room Opto", { { "threshold", -30 }, { "ratio", 6 }, { "speed", 80 }, { "gain", 8 }, { "mix", 50 } }),
            preset ("Creative", "Slow Opto Swell", { { "threshold", -36 }, { "ratio", 8 }, { "speed", 0 }, { "gain", 10 }, { "theme", 6 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (optoDescriptor(), configureOpto); };
        Rack::attach (d, compInfo (configureOpto, "threshold",
            "Opto : compression douce. Règle le SEUIL pour 3 à 6 dB sur l'aiguille, puis le GAIN. VITESSE à gauche = plus lent et "
            "plus doux. AIGUS SC : il réagit plus aux sons brillants (« s », cymbales)."_fr));
        return d;
    }();

    return d;
}

const Descriptor& la2aDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartLa2a";
        d.name = d.shortName = "LA-2A";
        d.menuHint = "compresseur optique à lampe, deux boutons"_fr;
        d.category = "Dynamique";
        d.tagline = "Deux boutons : RÉDUCTION et GAIN. L'aiguille montre ce qui est baissé."_fr;
        d.params = {
            percent ("peakReduction", "Réduction (peak reduction)"_fr, "RÉDUCTION"_fr, 0.0f, 100.0f, 40.0f),
            db ("gain", "Gain", "GAIN", -10.0f, 24.0f, 0.0f),
            choice ("mode", "Mode", "MODE", { "Compresser", "Limiter" }, 0),
            percent ("emphasis", "Aigus dans le détecteur"_fr, "AIGUS SC", 0.0f, 100.0f, 0.0f),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (0),
        };
        d.sections = {
            { "LES DEUX BOUTONS", { "peakReduction", "gain" } },
            { "RÉGLAGES"_fr, { "mode", "emphasis", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Lead Vocal Classic", { { "peakReduction", 45 }, { "gain", 4 }, { "theme", 0 } }),
            preset ("Vocals", "Lead Vocal After 1176", { { "peakReduction", 35 }, { "gain", 3 }, { "theme", 0 } }),
            preset ("Vocals", "Smooth R&B Vocal", { { "peakReduction", 55 }, { "gain", 6 }, { "emphasis", 20 }, { "theme", 5 } }),
            preset ("Vocals", "Spoken Voice Even", { { "peakReduction", 60 }, { "gain", 7 }, { "mode", 1 } }),
            preset ("Bass", "Bass Warm Level", { { "peakReduction", 55 }, { "gain", 6 }, { "theme", 4 } }),
            preset ("Guitars", "Clean Guitar Silk", { { "peakReduction", 40 }, { "gain", 4 } }),
            preset ("Keys", "Rhodes Glow", { { "peakReduction", 35 }, { "gain", 3 } }),
            preset ("Mix Bus", "Mix Touch", { { "peakReduction", 20 }, { "gain", 1 } }),
            preset ("Drums", "Drum Room Limit", { { "peakReduction", 70 }, { "gain", 9 }, { "mode", 1 }, { "mix", 50 } }),
            preset ("Creative", "Heavy Leveling", { { "peakReduction", 85 }, { "gain", 12 }, { "mode", 1 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (la2aDescriptor(), configureLa2a); };
        Rack::attach (d, compInfo (configureLa2a, {},
            "LA-2A : tourne RÉDUCTION jusqu'à 3 à 6 dB sur l'aiguille, puis GAIN pour retrouver le volume. Compresser = doux, "
            "Limiter = plus ferme. Il revient vite puis lentement (cellule optique), il ne pompe pas."_fr));
        return d;
    }();

    return d;
}

const Descriptor& asaDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartAsa6a";
        d.name = d.shortName = "ASA-6A";
        d.menuHint = "compresseur à lampes, 6 temps"_fr;
        d.category = "Dynamique";
        d.tagline = "Compresseur à lampes : chaleur et densité. 6 temps, du plus rapide (1) au plus lent (5) ; 6 = automatique."_fr;
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -40.0f, 0.0f, -18.0f),
            ratio ("ratio", "Ratio", "RATIO", 1.5f, 10.0f, 3.0f, 3.0f),
            choice ("time", "Temps (attaque et relâchement)"_fr, "TEMPS", { "1", "2", "3", "4", "5", "6" }, 2),
            percent ("tube", "Lampe (chaleur)", "LAMPE", 0.0f, 100.0f, 30.0f),
            db ("gain", "Gain", "GAIN", -12.0f, 24.0f, 0.0f),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (4),
        };
        d.sections = {
            { "COMPRESSION", { "threshold", "ratio", "gain" } },
            { "LAMPE ET TEMPS", { "time", "tube", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Warm Lead Vocal", { { "threshold", -20 }, { "ratio", 3 }, { "time", 2 }, { "tube", 40 }, { "gain", 3 }, { "theme", 4 } }),
            preset ("Vocals", "Gospel Vocal Body", { { "threshold", -22 }, { "ratio", 4 }, { "time", 3 }, { "tube", 50 }, { "gain", 4 } }),
            preset ("Vocals", "Airy Pop Vocal", { { "threshold", -16 }, { "ratio", 2.5f }, { "time", 1 }, { "tube", 20 }, { "gain", 2 } }),
            preset ("Drums", "Tube Drum Bus", { { "threshold", -18 }, { "ratio", 4 }, { "time", 1 }, { "tube", 60 }, { "gain", 3 }, { "theme", 1 } }),
            preset ("Bass", "Tube Bass Weight", { { "threshold", -20 }, { "ratio", 4 }, { "time", 3 }, { "tube", 55 }, { "gain", 3 } }),
            preset ("Guitars", "Electric Guitar Warmth", { { "threshold", -16 }, { "ratio", 3 }, { "time", 2 }, { "tube", 45 }, { "gain", 2 } }),
            preset ("Keys", "Organ Thickener", { { "threshold", -18 }, { "ratio", 2.5f }, { "time", 4 }, { "tube", 35 }, { "gain", 2 } }),
            preset ("Mix Bus", "Tube Mix Glue", { { "threshold", -10 }, { "ratio", 2 }, { "time", 5 }, { "tube", 25 }, { "gain", 1 }, { "theme", 0 } }),
            preset ("Mastering", "Tube Master Warmth", { { "threshold", -8 }, { "ratio", 1.5f }, { "time", 5 }, { "tube", 20 }, { "gain", 1 } }),
            preset ("Creative", "Saturated Squash", { { "threshold", -34 }, { "ratio", 10 }, { "time", 0 }, { "tube", 100 }, { "gain", 8 }, { "mix", 60 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (asaDescriptor(), configureAsa); };
        Rack::attach (d, compInfo (configureAsa, "threshold",
            "ASA-6A : compresseur à lampes. TEMPS 1 = rapide (batterie), 3 = voix, 5 = lent (bus), 6 = automatique. "
            "LAMPE ajoute de la chaleur (harmoniques paires), surtout quand on pousse."_fr));
        return d;
    }();

    return d;
}

const Descriptor& variMuDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartVariMu";
        d.name = d.shortName = "Vari-Mu";
        d.menuHint = "compresseur à lampes Vari-Mu : chaleur et colle"_fr;
        d.category = "Dynamique";
        d.tagline = "Chaleur et colle : plus le son est fort, plus il compresse (ratio qui grandit)."_fr;
        d.params = {
            db ("input", "Poussée (entrée)"_fr, "POUSSÉE"_fr, 0.0f, 24.0f, 6.0f),
            db ("threshold", "Seuil", "SEUIL", -30.0f, 0.0f, -12.0f),
            choice ("time", "Constante de temps", "TEMPS", { "1", "2", "3", "4", "5", "6" }, 1),
            choice ("mode", "Stéréo liée ou milieu / côtés"_fr, "MODE", { "Stéréo"_fr, "M/S" }, 0),
            db ("output", "Niveau de sortie", "NIVEAU", -24.0f, 12.0f, -4.0f),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (5),
        };
        d.sections = {
            { "NIVEAUX", { "input", "threshold", "output" } },
            { "TEMPS ET MODE", { "time", "mode", "mix" } },
        };
        d.presets = {
            preset ("Mix Bus", "Mix Bus Warm Glue", { { "input", 4 }, { "threshold", -10 }, { "time", 4 }, { "output", -2 }, { "theme", 5 } }),
            preset ("Mix Bus", "Mix Bus M/S Width", { { "input", 4 }, { "threshold", -10 }, { "time", 4 }, { "mode", 1 }, { "output", -2 } }),
            preset ("Mastering", "Master Tube Glue", { { "input", 2 }, { "threshold", -8 }, { "time", 5 }, { "output", -1 }, { "theme", 0 } }),
            preset ("Mastering", "Master Gentle Lift", { { "input", 3 }, { "threshold", -6 }, { "time", 3 }, { "output", -1 } }),
            preset ("Vocals", "Vocal Velvet", { { "input", 8 }, { "threshold", -14 }, { "time", 1 }, { "output", -5 }, { "theme", 5 } }),
            preset ("Vocals", "Backing Vocals Blend", { { "input", 6 }, { "threshold", -12 }, { "time", 2 }, { "output", -4 } }),
            preset ("Drums", "Drum Bus Tube", { { "input", 10 }, { "threshold", -14 }, { "time", 0 }, { "output", -6 }, { "theme", 1 } }),
            preset ("Bass", "Bass Round", { { "input", 8 }, { "threshold", -12 }, { "time", 2 }, { "output", -5 } }),
            preset ("Keys", "Piano Warm", { { "input", 6 }, { "threshold", -10 }, { "time", 3 }, { "output", -3 } }),
            preset ("Creative", "Tube Pump", { { "input", 18 }, { "threshold", -20 }, { "time", 0 }, { "output", -10 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (variMuDescriptor(), configureVariMu); };
        Rack::attach (d, compInfo (configureVariMu, "threshold",
            "Vari-Mu : POUSSÉE et SEUIL règlent la compression, le ratio grandit tout seul avec le niveau (doux puis ferme). "
            "TEMPS 1 à 4 = de rapide à lent ; 5 et 6 = automatiques. M/S : le milieu et les côtés sont compressés à part."_fr));
        return d;
    }();

    return d;
}

const Descriptor& dCompDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartDComp";
        d.name = d.shortName = "D-Comp";
        d.menuHint = "simple et musical, très utilisé sur la voix"_fr;
        d.category = "Dynamique";
        d.tagline = "Simple et musical. RELÂCHEMENT AUTO suit la voix ; Opto = plus doux, Électro = plus vif."_fr;
        d.params = {
            db ("threshold", "Seuil", "SEUIL", -60.0f, 0.0f, -20.0f),
            ratio ("ratio", "Ratio", "RATIO", 1.0f, 20.0f, 3.0f, 4.0f),
            ms ("attack", "Attaque", "ATTAQUE", 0.5f, 100.0f, 10.0f, 10.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 3000.0f, 200.0f, 300.0f, 0),
            toggle ("autoRelease", "Relâchement automatique"_fr, "RELÂCHEMENT AUTO"_fr, true),
            choice ("character", "Caractère"_fr, "CARACTÈRE"_fr, { "Opto", "Électro"_fr }, 1),
            choice ("colour", "Timbre", "TIMBRE", { "Chaud", "Doux" }, 0),
            db ("gain", "Gain", "GAIN", -12.0f, 24.0f, 0.0f),
            percent ("mix", "Mix parallèle"_fr, "MIX", 0.0f, 100.0f, 100.0f),
            Dyn::themeParam (6),
        };
        d.sections = {
            { "COMPRESSION", { "threshold", "ratio", "gain" } },
            { "TEMPS", { "attack", "release", "autoRelease" } },
            { "CARACTÈRE"_fr, { "character", "colour", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Vocal Everyday", { { "threshold", -22 }, { "ratio", 3 }, { "attack", 8 }, { "release", 150 }, { "gain", 4 }, { "theme", 6 } }),
            preset ("Vocals", "Vocal Opto Smooth", { { "threshold", -24 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 300 }, { "character", 0 }, { "gain", 4 } }),
            preset ("Vocals", "Rap Vocal Tight", { { "threshold", -26 }, { "ratio", 5 }, { "attack", 3 }, { "release", 80 }, { "gain", 7 }, { "theme", 8 } }),
            preset ("Vocals", "Podcast Voice", { { "threshold", -28 }, { "ratio", 4 }, { "attack", 10 }, { "release", 200 }, { "gain", 8 }, { "colour", 1 } }),
            preset ("Drums", "Kick Punch", { { "threshold", -18 }, { "ratio", 4 }, { "attack", 30 }, { "release", 60 }, { "autoRelease", 0 }, { "gain", 3 } }),
            preset ("Drums", "Snare Body", { { "threshold", -20 }, { "ratio", 4 }, { "attack", 15 }, { "release", 90 }, { "autoRelease", 0 }, { "gain", 3 } }),
            preset ("Bass", "Bass Even", { { "threshold", -22 }, { "ratio", 4 }, { "attack", 20 }, { "release", 250 }, { "gain", 4 }, { "theme", 4 } }),
            preset ("Guitars", "Guitar Smooth", { { "threshold", -18 }, { "ratio", 3 }, { "attack", 20 }, { "release", 300 }, { "gain", 3 } }),
            preset ("Keys", "Piano Natural", { { "threshold", -16 }, { "ratio", 2 }, { "attack", 25 }, { "release", 400 }, { "gain", 2 }, { "colour", 1 } }),
            preset ("Mix Bus", "Mix Gentle", { { "threshold", -12 }, { "ratio", 1.5f }, { "attack", 30 }, { "release", 500 }, { "gain", 1 }, { "colour", 1 } }),
            preset ("Creative", "Parallel Vocal Thick", { { "threshold", -36 }, { "ratio", 10 }, { "attack", 1 }, { "release", 60 }, { "gain", 14 }, { "mix", 35 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (dCompDescriptor(), configureDComp); };
        Rack::attach (d, compInfo (configureDComp, "threshold",
            "D-Comp : SEUIL, RATIO, GAIN suffisent. RELÂCHEMENT AUTO suit la voix (rapide sur les attaques, lent sur les notes tenues). "
            "Opto : plus il baisse, plus il revient doucement ; Électro : plus vif. Chaud ajoute un peu de couleur, Doux reste propre."_fr));
        return d;
    }();

    return d;
}

const Descriptor& parallelDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartParallel";
        d.name = d.shortName = "Parallèle Comp"_fr;
        d.menuHint = "compression parallèle créative, accès rapide"_fr;
        d.category = "Dynamique";
        d.tagline = "La voix compressée fort, mélangée à la voix naturelle : plus de corps sans perdre la vie."_fr;
        d.params = {
            percent ("amount", "Quantité de compression"_fr, "QUANTITÉ"_fr, 0.0f, 100.0f, 50.0f),
            ms ("attack", "Attaque", "ATTAQUE", 0.1f, 50.0f, 5.0f, 5.0f),
            ms ("release", "Relâchement"_fr, "RELÂCHEMENT"_fr, 20.0f, 800.0f, 120.0f, 150.0f, 0),
            percent ("tone", "Timbre de la partie compressée (sombre à clair)"_fr, "TIMBRE", -100.0f, 100.0f, 0.0f),
            percent ("mix", "Mélange (compressé / naturel)"_fr, "MIX", 0.0f, 100.0f, 40.0f),
            Dyn::themeParam (6),
        };
        d.sections = {
            { "COMPRESSION", { "amount", "attack", "release" } },
            { "MÉLANGE"_fr, { "tone", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Vocal Thickener", { { "amount", 60 }, { "attack", 3 }, { "release", 100 }, { "tone", 20 }, { "mix", 35 }, { "theme", 6 } }),
            preset ("Vocals", "Vocal Presence Lift", { { "amount", 50 }, { "attack", 5 }, { "release", 120 }, { "tone", 50 }, { "mix", 30 } }),
            preset ("Vocals", "Rap Vocal Density", { { "amount", 75 }, { "attack", 1 }, { "release", 80 }, { "tone", 30 }, { "mix", 40 }, { "theme", 8 } }),
            preset ("Drums", "New York Drums", { { "amount", 85 }, { "attack", 1 }, { "release", 60 }, { "tone", 10 }, { "mix", 45 }, { "theme", 1 } }),
            preset ("Drums", "Snare Fatten", { { "amount", 70 }, { "attack", 8 }, { "release", 90 }, { "tone", -10 }, { "mix", 40 } }),
            preset ("Bass", "Bass Sustain Blend", { { "amount", 60 }, { "attack", 10 }, { "release", 200 }, { "tone", -30 }, { "mix", 35 } }),
            preset ("Guitars", "Guitar Body", { { "amount", 55 }, { "attack", 8 }, { "release", 150 }, { "tone", 0 }, { "mix", 30 } }),
            preset ("Keys", "Piano Density", { { "amount", 45 }, { "attack", 10 }, { "release", 200 }, { "tone", 10 }, { "mix", 30 } }),
            preset ("Mix Bus", "Mix Parallel Lift", { { "amount", 40 }, { "attack", 10 }, { "release", 200 }, { "tone", 0 }, { "mix", 20 } }),
            preset ("Creative", "Squashed Air", { { "amount", 100 }, { "attack", 0.1f }, { "release", 40 }, { "tone", 100 }, { "mix", 30 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (parallelDescriptor(), configureParallel); };
        Rack::attach (d, compInfo (configureParallel, {},
            "Parallèle Comp : QUANTITÉ écrase la copie compressée (elle revient toute seule au bon volume), MIX la mélange à la voix "
            "naturelle (30 à 40 % pour commencer). TIMBRE rend la partie compressée plus claire ou plus sombre."_fr));
        return d;
    }();

    return d;
}

const Descriptor& devilDocDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartDevilDoc";
        d.name = d.shortName = "Devil Doc";
        d.menuHint = "compression parallèle agressive et colorée"_fr;
        d.category = "Dynamique";
        d.tagline = "Écrase, colore et assombrit, puis mélange au son naturel : agressif et plein."_fr;
        d.params = {
            percent ("crush", "Écrasement"_fr, "ÉCRASEMENT"_fr, 0.0f, 100.0f, 50.0f),
            percent ("darkness", "Obscurité (aigus coupés)"_fr, "OBSCURITÉ"_fr, 0.0f, 100.0f, 30.0f),
            percent ("distortion", "Distorsion", "DISTORSION", 0.0f, 100.0f, 30.0f),
            db ("level", "Niveau de la partie écrasée"_fr, "NIVEAU", -24.0f, 6.0f, 0.0f),
            percent ("mix", "Mélange (écrasé / naturel)"_fr, "MIX", 0.0f, 100.0f, 40.0f),
            Dyn::themeParam (1),
        };
        d.sections = {
            { "ÉCRASEMENT"_fr, { "crush", "distortion", "darkness" } },
            { "MÉLANGE"_fr, { "level", "mix" } },
        };
        d.presets = {
            preset ("Vocals", "Vocal Grit", { { "crush", 45 }, { "darkness", 20 }, { "distortion", 30 }, { "mix", 25 }, { "theme", 1 } }),
            preset ("Vocals", "Rap Vocal Devil", { { "crush", 65 }, { "darkness", 30 }, { "distortion", 50 }, { "mix", 30 }, { "theme", 8 } }),
            preset ("Vocals", "Dark Ad-libs", { { "crush", 70 }, { "darkness", 70 }, { "distortion", 40 }, { "mix", 50 } }),
            preset ("Drums", "Drum Room Destroy", { { "crush", 90 }, { "darkness", 40 }, { "distortion", 60 }, { "mix", 40 }, { "theme", 1 } }),
            preset ("Drums", "Snare Dirt", { { "crush", 60 }, { "darkness", 20 }, { "distortion", 50 }, { "mix", 30 } }),
            preset ("Bass", "Bass Growl", { { "crush", 55 }, { "darkness", 50 }, { "distortion", 70 }, { "mix", 35 } }),
            preset ("Guitars", "Guitar Fuzz Blend", { { "crush", 75 }, { "darkness", 35 }, { "distortion", 80 }, { "mix", 30 } }),
            preset ("Keys", "Lo-Fi Keys", { { "crush", 50 }, { "darkness", 75 }, { "distortion", 40 }, { "mix", 45 }, { "theme", 6 } }),
            preset ("Mix Bus", "Mix Bus Attitude", { { "crush", 40 }, { "darkness", 25 }, { "distortion", 20 }, { "mix", 15 } }),
            preset ("Creative", "Full Devil", { { "crush", 100 }, { "darkness", 60 }, { "distortion", 100 }, { "mix", 60 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<CharComp> (devilDocDescriptor(), configureDevil); };
        Rack::attach (d, compInfo (configureDevil, {},
            "Devil Doc : ÉCRASEMENT pousse le son dans un compresseur très fort (il revient tout seul au bon volume), DISTORSION "
            "ajoute de la lampe, OBSCURITÉ coupe les aigus de la partie écrasée. MIX la mélange au son naturel."_fr));
        return d;
    }();

    return d;
}

const Descriptor& mv2Descriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartMv2";
        d.name = d.shortName = "MV2";
        d.menuHint = "remonte les détails faibles sans écraser les forts"_fr;
        d.category = "Dynamique";
        d.tagline = "BAS NIVEAU remonte les détails faibles (souffles, fins de phrase) ; HAUT NIVEAU baisse les plus forts."_fr;
        d.params = {
            percent ("low", "Remonter les détails faibles"_fr, "BAS NIVEAU", 0.0f, 100.0f, 30.0f),
            percent ("high", "Baisser les forts", "HAUT NIVEAU", 0.0f, 100.0f, 0.0f),
            db ("gain", "Gain de sortie", "GAIN", -24.0f, 24.0f, 0.0f),
            Dyn::themeParam (5),
        };
        d.sections = { { "NIVEAUX", { "low", "high", "gain" } } };
        d.presets = {
            preset ("Vocals", "Vocal Detail Lift", { { "low", 40 }, { "high", 10 }, { "theme", 5 } }),
            preset ("Vocals", "Whisper Vocal Upfront", { { "low", 70 }, { "high", 20 }, { "gain", -2 } }),
            preset ("Vocals", "Spoken Word Even", { { "low", 55 }, { "high", 35 }, { "gain", 2 } }),
            preset ("Drums", "Drum Room Ambience", { { "low", 60 }, { "high", 30 } }),
            preset ("Bass", "Bass Even Notes", { { "low", 40 }, { "high", 40 }, { "gain", 2 } }),
            preset ("Guitars", "Acoustic Detail", { { "low", 45 }, { "high", 15 } }),
            preset ("Keys", "Piano Soft Notes", { { "low", 50 }, { "high", 10 } }),
            preset ("Mix Bus", "Mix Density", { { "low", 25 }, { "high", 15 }, { "gain", -1 } }),
            preset ("Mastering", "Master Low Level Lift", { { "low", 15 }, { "high", 5 } }),
            preset ("Creative", "Everything Upfront", { { "low", 100 }, { "high", 60 }, { "gain", -4 }, { "theme", 8 } }),
        };
        d.createProcessor = [] { return std::make_unique<Mv2Processor> (mv2Descriptor()); };
        Rack::Info info;
        info.kind = Rack::Kind::compressor;
        info.transfer = [] (const float* p, float inDb)
        {
            static const int lo = mv2Descriptor().indexOf ("low"), hi = mv2Descriptor().indexOf ("high"), gn = mv2Descriptor().indexOf ("gain");
            return inDb + Mv2Processor::gainFor (inDb, p[lo] / 100.0f, p[hi] / 100.0f) + p[gn];
        };
        info.help = "MV2 : BAS NIVEAU remonte ce qui est faible (sous -30 dB) sans remonter le silence ; HAUT NIVEAU baisse ce qui est fort. "
                    "Les deux ensemble rendent la voix plus égale et plus proche."_fr;
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

} // namespace Fx
