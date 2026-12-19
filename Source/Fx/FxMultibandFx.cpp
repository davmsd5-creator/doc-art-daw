// =============================================================================
//  La famille Multibande (phase 7) : Doc C4, Doc C6, MB Pro, Égaliseur dynamique, Saturation multibande.
//  Le son est partagé en bandes (Linkwitz-Riley 4e ordre, passe-tout de compensation : sans traitement, la
//  somme des bandes rend le son au même niveau à toutes les fréquences), chaque bande a sa dynamique, puis
//  les bandes sont rassemblées. L'écran montre la courbe calculée avec les mêmes filtres que le son.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"
#include "Fx/FxMultiband.h"

namespace Fx
{

namespace
{
    using Mb::bandId;

    int I (const Descriptor& d, const juce::String& id)     { const int i = d.indexOf (id); jassert (i >= 0); return i; }

    Preset preset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }

    juce::String bandName (int b)       { return "Bande " + juce::String (b + 1) + " : "; }

    /** Les trames de l'écran : une valeur par bande (la plus forte des 10 dernières ms). */
    struct BandFrames
    {
        std::array<float, Mb::maxBands> values {};

        inline void keepLargest (int b, float v) noexcept
        {
            if (std::abs (v) > std::abs (values[(size_t) b]))
                values[(size_t) b] = v;
        }

        inline void keepMax (int b, float v) noexcept       { values[(size_t) b] = juce::jmax (values[(size_t) b], v); }
        void clear (float v = 0.0f) noexcept                { values.fill (v); }
    };

    /** Le temps de retombée du détecteur d'une bande : assez long pour ne pas suivre chaque onde des graves. */
    float detectorRelease (double sr, float lowEdgeHz)
    {
        return Dsp::timeCoef (sr, juce::jlimit (0.002, 0.05, 1.5 / (double) juce::jmax (20.0f, lowEdgeHz)));
    }

    /** Le gain de chaque bande dans le mélange (sec / traité, solos) : gEff = (1 - mix) + mix x g. */
    void mixGains (float* gains, int n, const bool* solo, bool anySolo, float mix)
    {
        for (int b = 0; b < n; ++b)
            gains[b] = anySolo && ! solo[b] ? 0.0f : (1.0f - mix) + mix * gains[b];
    }

    //==============================================================================
    // Doc C4 / Doc C6 : seuil + plage par bande (plage négative = compression, positive = expansion vers le haut)
    //==============================================================================
    struct CIdx
    {
        int bands = 4;
        bool sidechain = false;
        int thr[Mb::maxBands] {}, range[Mb::maxBands] {}, att[Mb::maxBands] {}, rel[Mb::maxBands] {}, gain[Mb::maxBands] {},
            sc[Mb::maxBands] {}, solo[Mb::maxBands] {}, byp[Mb::maxBands] {}, x[Mb::maxBands] {};
        int knee = 0, arc = 0, mix = 0;

        CIdx() = default;
        CIdx (const Descriptor& d, int n, bool withSidechain) : bands (n), sidechain (withSidechain)
        {
            for (int b = 0; b < n; ++b)
            {
                thr[b] = I (d, bandId (b, "thr"));
                range[b] = I (d, bandId (b, "range"));
                att[b] = I (d, bandId (b, "att"));
                rel[b] = I (d, bandId (b, "rel"));
                gain[b] = I (d, bandId (b, "gain"));
                sc[b] = withSidechain ? I (d, bandId (b, "sc")) : -1;
                solo[b] = I (d, bandId (b, "solo"));
                byp[b] = I (d, bandId (b, "byp"));
            }

            for (int k = 0; k < n - 1; ++k)
                x[k] = I (d, "x" + juce::String (k + 1));

            knee = I (d, "knee");
            arc = I (d, "arc");
            mix = I (d, "mix");
        }

        void crossovers (const float* p, float* out) const
        {
            for (int k = 0; k < bands - 1; ++k)
                out[k] = p[x[k]];
        }

        /** La courbe de l'écran : `live` = le gain que fait chaque bande en ce moment (dB, signé). */
        float response (const float* p, const float* live, double f) const
        {
            float xs[Mb::maxBands] {}, g[Mb::maxBands] {};
            bool solo_[Mb::maxBands] {}, anySolo = false;
            crossovers (p, xs);

            for (int b = 0; b < bands; ++b)
            {
                solo_[b] = p[solo[b]] > 0.5f;
                anySolo = anySolo || solo_[b];
                g[b] = p[byp[b]] > 0.5f ? 1.0f : dbToGain (p[gain[b]] + (live != nullptr ? live[b] : 0.0f));
            }

            mixGains (g, bands, solo_, anySolo, p[mix] / 100.0f);
            return Mb::sumResponseDb (xs, bands, g, f);
        }
    };

    class DocCProcessor  : public Processor
    {
    public:
        explicit DocCProcessor (const CIdx& i) : idx (i) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            cross.prepare (sr);
            scCross.prepare (sr);
            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            cross.reset();
            scCross.reset();

            for (auto& f : followers)
                f.reset();

            slow.fill (0.0f);
            bandFrames.clear();
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext& ctx) noexcept override
        {
            const int N = idx.bands;
            float xs[Mb::maxBands] {};
            idx.crossovers (p, xs);
            cross.set (xs, N);
            const bool external = idx.sidechain && ctx.sidechain != nullptr && ctx.numSidechainChannels > 0;

            if (external)
                scCross.set (xs, N);

            float thr[Mb::maxBands], range[Mb::maxBands], att[Mb::maxBands], rel[Mb::maxBands], gain[Mb::maxBands], detRel[Mb::maxBands];
            bool useSc[Mb::maxBands], solo[Mb::maxBands], byp[Mb::maxBands], anySolo = false, anySc = false;
            const float knee = p[idx.knee], mix = p[idx.mix] / 100.0f;
            const bool arc = p[idx.arc] > 0.5f;
            float sortedX[Mb::maxBands] {};
            Mb::sanitize (xs, N - 1, sortedX);

            for (int b = 0; b < N; ++b)
            {
                thr[b] = p[idx.thr[b]];
                range[b] = p[idx.range[b]];
                att[b] = Dsp::timeCoef (sr, p[idx.att[b]] / 1000.0);
                // Relâchement automatique : une réduction tenue relâche plus lentement (pas de pompage)
                rel[b] = Dsp::timeCoef (sr, p[idx.rel[b]] / 1000.0 * (arc ? 1.0 + slow[(size_t) b] / 4.0 : 1.0));
                gain[b] = p[idx.gain[b]];
                detRel[b] = detectorRelease (sr, b == 0 ? 30.0f : sortedX[b - 1]);
                useSc[b] = external && idx.sc[b] >= 0 && p[idx.sc[b]] > 0.5f;
                anySc = anySc || useSc[b];
                solo[b] = p[idx.solo[b]] > 0.5f;
                byp[b] = p[idx.byp[b]] > 0.5f;
                anySolo = anySolo || solo[b];
            }

            const int scChannels = external ? juce::jmin (2, ctx.numSidechainChannels) : 0;
            float blockMax[Mb::maxBands] {};
            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                float bl[Mb::maxBands], br[Mb::maxBands], sl[Mb::maxBands] {}, sR[Mb::maxBands] {};
                const float inL = ch[0][i], inR = nc > 1 ? ch[1][i] : inL;
                cross.process (inL, 0, bl);

                if (nc > 1)     cross.process (inR, 1, br);
                else            std::copy (bl, bl + N, br);

                if (anySc)
                {
                    scCross.process (ctx.sidechain[0][i], 0, sl);

                    if (scChannels > 1)     scCross.process (ctx.sidechain[1][i], 1, sR);
                    else                    std::copy (sl, sl + N, sR);
                }

                float wetL = 0.0f, wetR = 0.0f, dryL = 0.0f, dryR = 0.0f, reduction = 0.0f;

                for (int b = 0; b < N; ++b)
                {
                    float g = 0.0f;
                    auto& fol = followers[(size_t) b];

                    if (byp[b])
                    {
                        fol.gainDb = 0.0f;
                    }
                    else
                    {
                        const float det = useSc[b] ? juce::jmax (std::abs (sl[b]), std::abs (sR[b])) : juce::jmax (std::abs (bl[b]), std::abs (br[b]));
                        const float over = Mb::overKnee (fol.detect (det, detRel[b]) - thr[b], knee);
                        const float target = range[b] < 0.0f ? juce::jmax (range[b], -0.5f * over) : juce::jmin (range[b], 0.5f * over);
                        g = fol.smooth (target, att[b], rel[b], range[b] < 0.0f);
                        bandFrames.keepLargest (b, g);
                        blockMax[b] = juce::jmax (blockMax[b], std::abs (g));
                        reduction = juce::jmax (reduction, -g);
                    }

                    if (anySolo && ! solo[b])
                        continue;

                    const float lin = byp[b] ? 1.0f : dbToGain (g + gain[b]);
                    wetL += bl[b] * lin;
                    wetR += br[b] * lin;
                    dryL += bl[b];
                    dryR += br[b];
                }

                const float outL = dryL + (wetL - dryL) * mix, outR = dryR + (wetR - dryR) * mix;
                frames.addInput (juce::jmax (std::abs (inL), std::abs (inR)));
                ch[0][i] = outL;

                if (nc > 1)
                    ch[1][i] = outR;

                frames.addOutput (juce::jmax (std::abs (outL), std::abs (outR)));
                frames.addReduction (reduction);
                maxReduction = juce::jmax (maxReduction, reduction);
                frames.tick (analyzer, bandFrames.values.data(), N);

                if (frames.count == 0)
                    bandFrames.clear();
            }

            // La réduction tenue de chaque bande (pour le relâchement automatique)
            const float k = (float) std::exp (-(double) n / (0.3 * sr));

            for (int b = 0; b < N; ++b)
                slow[(size_t) b] = blockMax[b] + (slow[(size_t) b] - blockMax[b]) * k;

            if (meters != nullptr)
                Meters::raise (meters->reduction, maxReduction);
        }

    private:
        CIdx idx;
        double sr = 44100.0;
        Mb::Crossover cross, scCross;
        std::array<Mb::BandFollower, Mb::maxBands> followers;
        std::array<float, Mb::maxBands> slow {};
        Rack::FrameWriter frames;
        BandFrames bandFrames;
    };

    std::vector<ParamSpec> docCParams (int n, bool sidechain, const std::vector<float>& crossovers, int theme)
    {
        std::vector<ParamSpec> ps;

        for (int b = 0; b < n; ++b)
        {
            const auto nm = bandName (b);
            ps.push_back (db (bandId (b, "thr"), nm + "seuil", "SEUIL", -60.0f, 0.0f, -20.0f));
            ps.push_back (db (bandId (b, "range"), nm + "plage (- compresse, + expanse)", "PLAGE", -24.0f, 18.0f, -6.0f));
            ps.push_back (ms (bandId (b, "att"), nm + "attaque", "ATTAQUE", 0.5f, 500.0f, b == 0 ? 20.0f : 10.0f, 20.0f));
            ps.push_back (ms (bandId (b, "rel"), nm + "relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 5000.0f, b == 0 ? 200.0f : 120.0f, 150.0f, 0));
            ps.push_back (db (bandId (b, "gain"), nm + "gain", "GAIN", -18.0f, 18.0f, 0.0f));

            if (sidechain)
                ps.push_back (choice (bandId (b, "sc"), nm + "détection (interne ou sidechain)"_fr, "DÉTECTION"_fr, { "Interne", "Sidechain" }, 0));

            ps.push_back (toggle (bandId (b, "solo"), nm + "solo", "SOLO", false));
            ps.push_back (toggle (bandId (b, "byp"), nm + "bypass", "BYPASS", false));
        }

        for (int k = 0; k < n - 1; ++k)
            ps.push_back (hz ("x" + juce::String (k + 1), "Séparation "_fr + juce::String (k + 1) + " (bandes " + juce::String (k + 1) + " et " + juce::String (k + 2) + ")",
                              "SÉP. "_fr + juce::String (k + 1), 30.0f, 16000.0f, crossovers[(size_t) k], 1000.0f));

        ps.push_back (db ("knee", "Genou (douceur du seuil)", "GENOU", 0.0f, 24.0f, 6.0f));
        ps.push_back (toggle ("arc", "Relâchement automatique"_fr, "AUTO", true));
        ps.push_back (percent ("mix", "Mélange (traité / direct)"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f));
        ps.push_back (Dyn::themeParam (theme));
        return ps;
    }

    /** Les majuscules, accents compris (« Bas-médium » -> « BAS-MÉDIUM »). */
    juce::String upperFr (const juce::String& s)
    {
        return s.toUpperCase().replace ("é"_fr, "É"_fr).replace ("è"_fr, "È"_fr).replace ("à"_fr, "À"_fr);
    }

    std::vector<Section> bandSections (int n, const juce::StringArray& ids, const juce::StringArray& names)
    {
        std::vector<Section> sections;

        for (int b = 0; b < n; ++b)
        {
            Section s;
            s.title = "BANDE " + juce::String (b + 1) + (names.size() > b ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + upperFr (names[b]) : juce::String());

            for (auto& id : ids)
                s.ids.add (bandId (b, id));

            sections.push_back (s);
        }

        return sections;
    }

    Section crossoverSection (int n)
    {
        Section s { "SÉPARATIONS"_fr, {} };

        for (int k = 0; k < n - 1; ++k)
            s.ids.add ("x" + juce::String (k + 1));

        return s;
    }

    Rack::Info multibandInfo (int n, juce::StringArray names, juce::String help)
    {
        Rack::Info info;
        info.kind = Rack::Kind::multiband;
        info.width = 1000;
        info.height = 620;
        info.help = std::move (help);
        info.bands.count = n;
        info.bands.name = [names] (int b) { return juce::isPositiveAndBelow (b, names.size()) ? names[b] : juce::String (b + 1); };

        for (int k = 0; k < n - 1; ++k)
            info.bands.handles.add ("x" + juce::String (k + 1));

        info.bands.soloSuffix = "solo";
        info.bands.bypassSuffix = "byp";
        info.bands.gainSuffix = "gain";
        info.bands.thresholdSuffix = "thr";
        return info;
    }

    const juce::String bandGestures =
        "Écran : clic sur une bande = la choisir ; glisser haut / bas = son gain (Maj = fin) ; molette = son seuil ; "
        "double-clic = solo ; clic droit = menu ; glisser une ligne verticale = la fréquence de séparation. "
        "Touches : [ et ] = bande précédente / suivante, S = solo, X = bypass de la bande. "
        "Courbe pleine : ce que fait l'effet en ce moment ; pointillés : la courbe au repos."_fr;

    Descriptor makeDocC (int n)
    {
        const bool six = n == 6;
        Descriptor d;
        d.xmlType = six ? "docartC6" : "docartC4";
        d.name = d.shortName = six ? "Doc C6" : "Doc C4";
        d.menuHint = six ? "compresseur 6 bandes, sidechain par bande" : "compresseur 4 bandes";
        d.category = "Multibande";
        d.tagline = "Chaque bande : SEUIL et PLAGE (négative = compresse, positive = remonte). Rien ne bouge sous le seuil."_fr;
        const juce::StringArray names = six ? juce::StringArray { "Sub", "Graves", "Bas-médium"_fr, "Médium"_fr, "Présence"_fr, "Aigus" }
                                            : juce::StringArray { "Graves", "Bas-médium"_fr, "Haut-médium"_fr, "Aigus" };
        d.params = docCParams (n, six, six ? std::vector<float> { 80.0f, 250.0f, 1000.0f, 3500.0f, 9000.0f } : std::vector<float> { 150.0f, 1200.0f, 6000.0f }, six ? 6 : 5);
        juce::StringArray ids { "thr", "range", "att", "rel", "gain" };

        if (six)
            ids.add ("sc");

        ids.addArray (juce::StringArray { "solo", "byp" });
        d.sections = bandSections (n, ids, names);
        d.sections.push_back (crossoverSection (n));
        d.sections.push_back ({ "GLOBAL", { "knee", "arc", "mix" } });
        d.sidechain = six;
        return d;
    }

    /** Un réglage d'usine pour Doc C4 / C6 : (seuil, plage, gain) par bande, puis le reste. */
    Preset docCPreset (const char* category, const char* name, std::vector<std::array<float, 3>> bands, std::vector<std::pair<juce::String, float>> extra = {})
    {
        std::vector<std::pair<juce::String, float>> values;

        for (size_t b = 0; b < bands.size(); ++b)
        {
            values.push_back ({ bandId ((int) b, "thr"), bands[b][0] });
            values.push_back ({ bandId ((int) b, "range"), bands[b][1] });
            values.push_back ({ bandId ((int) b, "gain"), bands[b][2] });
        }

        values.insert (values.end(), extra.begin(), extra.end());
        return preset (category, name, std::move (values));
    }

    //==============================================================================
    // MB Pro : 2 à 6 bandes, compresseur ou expandeur par bande, ratio, plage, avance (lookahead)
    //==============================================================================
    struct ProIdx
    {
        int bands = 0, knee = 0, look = 0, mix = 0;
        int thr[Mb::maxBands] {}, ratio[Mb::maxBands] {}, range[Mb::maxBands] {}, att[Mb::maxBands] {}, rel[Mb::maxBands] {},
            gain[Mb::maxBands] {}, mode[Mb::maxBands] {}, solo[Mb::maxBands] {}, byp[Mb::maxBands] {}, x[Mb::maxBands] {};

        ProIdx() = default;
        explicit ProIdx (const Descriptor& d)
        {
            bands = I (d, "bands");

            for (int b = 0; b < Mb::maxBands; ++b)
            {
                thr[b] = I (d, bandId (b, "thr"));
                ratio[b] = I (d, bandId (b, "ratio"));
                range[b] = I (d, bandId (b, "range"));
                att[b] = I (d, bandId (b, "att"));
                rel[b] = I (d, bandId (b, "rel"));
                gain[b] = I (d, bandId (b, "gain"));
                mode[b] = I (d, bandId (b, "mode"));
                solo[b] = I (d, bandId (b, "solo"));
                byp[b] = I (d, bandId (b, "byp"));
            }

            for (int k = 0; k < Mb::maxBands - 1; ++k)
                x[k] = I (d, "x" + juce::String (k + 1));

            knee = I (d, "knee");
            look = I (d, "lookahead");
            mix = I (d, "mix");
        }

        int numBands (const float* p) const     { return juce::jlimit (2, Mb::maxBands, juce::roundToInt (p[bands]) + 2); }

        void crossovers (const float* p, float* out) const
        {
            for (int k = 0; k < Mb::maxBands - 1; ++k)
                out[k] = p[x[k]];
        }

        float response (const float* p, const float* live, double f) const
        {
            const int N = numBands (p);
            float xs[Mb::maxBands] {}, g[Mb::maxBands] {};
            bool solo_[Mb::maxBands] {}, anySolo = false;
            crossovers (p, xs);

            for (int b = 0; b < N; ++b)
            {
                solo_[b] = p[solo[b]] > 0.5f;
                anySolo = anySolo || solo_[b];
                g[b] = p[byp[b]] > 0.5f ? 1.0f : dbToGain (p[gain[b]] - (live != nullptr ? live[b] : 0.0f));
            }

            mixGains (g, N, solo_, anySolo, p[mix] / 100.0f);
            return Mb::sumResponseDb (xs, N, g, f);
        }
    };

    constexpr double proLookaheads[] = { 0.0, 0.002, 0.005 };

    class MbProProcessor  : public Processor
    {
    public:
        explicit MbProProcessor (const ProIdx& i) : idx (i) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            cross.prepare (sr);
            frames.prepare (sr);
            delaySize = juce::nextPowerOfTwo ((int) std::ceil (sr * 0.005) + 4);

            for (auto& line : delay)
                line.assign ((size_t) delaySize, 0.0f);

            reset();
        }

        void reset() override
        {
            cross.reset();

            for (auto& f : followers)
                f.reset();

            for (auto& line : delay)
                std::fill (line.begin(), line.end(), 0.0f);

            writePos = 0;
            bandFrames.clear();
        }

        int lookaheadSamples (const float* p) const
        {
            return juce::roundToInt (proLookaheads[juce::jlimit (0, 2, juce::roundToInt (p[idx.look]))] * sr);
        }

        int getLatencySamples() const override                  { return 0; }
        int getLatencyFor (const float* p) const override       { return lookaheadSamples (p); }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const int N = idx.numBands (p);
            float xs[Mb::maxBands] {}, sortedX[Mb::maxBands] {};
            idx.crossovers (p, xs);
            cross.set (xs, N);
            Mb::sanitize (xs, N - 1, sortedX);

            float thr[Mb::maxBands], ratio[Mb::maxBands], range[Mb::maxBands], att[Mb::maxBands], rel[Mb::maxBands], gain[Mb::maxBands], detRel[Mb::maxBands];
            bool expand[Mb::maxBands], solo[Mb::maxBands], byp[Mb::maxBands], anySolo = false;
            const float knee = p[idx.knee], mix = p[idx.mix] / 100.0f;
            const int look = juce::jmin (lookaheadSamples (p), delaySize - 1);

            for (int b = 0; b < N; ++b)
            {
                thr[b] = p[idx.thr[b]];
                ratio[b] = p[idx.ratio[b]];
                range[b] = p[idx.range[b]];
                att[b] = Dsp::timeCoef (sr, p[idx.att[b]] / 1000.0);
                rel[b] = Dsp::timeCoef (sr, p[idx.rel[b]] / 1000.0);
                gain[b] = p[idx.gain[b]];
                expand[b] = p[idx.mode[b]] > 0.5f;
                solo[b] = p[idx.solo[b]] > 0.5f;
                byp[b] = p[idx.byp[b]] > 0.5f;
                anySolo = anySolo || solo[b];
                detRel[b] = detectorRelease (sr, b == 0 ? 30.0f : sortedX[b - 1]);
            }

            const int mask = delaySize - 1;
            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                float bl[Mb::maxBands], br[Mb::maxBands];
                const float inL = ch[0][i], inR = nc > 1 ? ch[1][i] : inL;
                cross.process (inL, 0, bl);

                if (nc > 1)     cross.process (inR, 1, br);
                else            std::copy (bl, bl + N, br);

                float wetL = 0.0f, wetR = 0.0f, dryL = 0.0f, dryR = 0.0f, reduction = 0.0f;
                const int readPos = (writePos - look) & mask;

                for (int b = 0; b < N; ++b)
                {
                    // Le détecteur écoute la bande tout de suite ; le son de la bande arrive avec l'avance de retard
                    auto& lineL = delay[(size_t) (b * 2)];
                    auto& lineR = delay[(size_t) (b * 2 + 1)];
                    lineL[(size_t) writePos] = bl[b];
                    lineR[(size_t) writePos] = br[b];
                    const float dl = lineL[(size_t) readPos], dr = lineR[(size_t) readPos];
                    auto& fol = followers[(size_t) b];
                    float g = 0.0f;

                    if (byp[b])
                    {
                        fol.gainDb = 0.0f;
                    }
                    else
                    {
                        const float level = fol.detect (juce::jmax (std::abs (bl[b]), std::abs (br[b])), detRel[b]);
                        const float target = expand[b] ? Dsp::expanderGainDb (level, thr[b], ratio[b], knee, range[b])
                                                       : juce::jmax (-range[b], Dsp::compressorGainDb (level, thr[b], ratio[b], knee));
                        g = fol.smooth (target, att[b], rel[b], ! expand[b]);
                        bandFrames.keepMax (b, -g);
                        reduction = juce::jmax (reduction, -g);
                    }

                    if (anySolo && ! solo[b])
                        continue;

                    const float lin = byp[b] ? 1.0f : dbToGain (g + gain[b]);
                    wetL += dl * lin;
                    wetR += dr * lin;
                    dryL += dl;
                    dryR += dr;
                }

                writePos = (writePos + 1) & mask;
                const float outL = dryL + (wetL - dryL) * mix, outR = dryR + (wetR - dryR) * mix;
                frames.addInput (juce::jmax (std::abs (inL), std::abs (inR)));
                ch[0][i] = outL;

                if (nc > 1)
                    ch[1][i] = outR;

                frames.addOutput (juce::jmax (std::abs (outL), std::abs (outR)));
                frames.addReduction (reduction);
                maxReduction = juce::jmax (maxReduction, reduction);
                frames.tick (analyzer, bandFrames.values.data(), Mb::maxBands);

                if (frames.count == 0)
                    bandFrames.clear();
            }

            if (meters != nullptr)
                Meters::raise (meters->reduction, maxReduction);
        }

    private:
        ProIdx idx;
        double sr = 44100.0;
        Mb::Crossover cross;
        std::array<Mb::BandFollower, Mb::maxBands> followers;
        std::array<std::vector<float>, Mb::maxBands * 2> delay;
        int delaySize = 256, writePos = 0;
        Rack::FrameWriter frames;
        BandFrames bandFrames;
    };

    Preset proPreset (const char* category, const char* name, int numBands, std::vector<std::array<float, 4>> bands,
                      std::vector<std::pair<juce::String, float>> extra = {})
    {
        // (seuil, ratio, gain, mode) par bande
        std::vector<std::pair<juce::String, float>> values { { "bands", (float) (numBands - 2) } };

        for (size_t b = 0; b < bands.size(); ++b)
        {
            values.push_back ({ bandId ((int) b, "thr"), bands[b][0] });
            values.push_back ({ bandId ((int) b, "ratio"), bands[b][1] });
            values.push_back ({ bandId ((int) b, "gain"), bands[b][2] });
            values.push_back ({ bandId ((int) b, "mode"), bands[b][3] });
        }

        values.insert (values.end(), extra.begin(), extra.end());
        return preset (category, name, std::move (values));
    }

    //==============================================================================
    // Égaliseur dynamique : 4 bandes qui ne bougent que quand leur fréquence dépasse le seuil
    //==============================================================================
    constexpr int eqBands = 4;

    struct EqIdx
    {
        int type[eqBands] {}, freq[eqBands] {}, q[eqBands] {}, thr[eqBands] {}, range[eqBands] {}, att[eqBands] {}, rel[eqBands] {},
            solo[eqBands] {}, byp[eqBands] {};
        int mix = 0;

        EqIdx() = default;
        explicit EqIdx (const Descriptor& d)
        {
            for (int b = 0; b < eqBands; ++b)
            {
                type[b] = I (d, bandId (b, "type"));
                freq[b] = I (d, bandId (b, "freq"));
                q[b] = I (d, bandId (b, "q"));
                thr[b] = I (d, bandId (b, "thr"));
                range[b] = I (d, bandId (b, "range"));
                att[b] = I (d, bandId (b, "att"));
                rel[b] = I (d, bandId (b, "rel"));
                solo[b] = I (d, bandId (b, "solo"));
                byp[b] = I (d, bandId (b, "byp"));
            }

            mix = I (d, "mix");
        }

        static Dsp::Coeffs filterFor (int type, double sr, double f, double q, double gainDb)
        {
            if (type == 1)  return Dsp::shelf (sr, f, 0.7071, gainDb, false);
            if (type == 2)  return Dsp::shelf (sr, f, 0.7071, gainDb, true);
            return Dsp::peak (sr, f, q, gainDb);
        }

        static Dsp::Coeffs detectorFor (int type, double sr, double f, double q)
        {
            if (type == 1)  return Dsp::lowPass (sr, f, 0.7071);
            if (type == 2)  return Dsp::highPass (sr, f, 0.7071);
            return Dsp::bandPass (sr, f, q);
        }

        /** Live : le gain de chaque bande en ce moment ; au repos (pointillés) : jusqu'où chaque bande peut aller. */
        float response (const float* p, const float* live, double f) const
        {
            const double sr = Mb::displaySampleRate;
            bool anySolo = false;

            for (int b = 0; b < eqBands; ++b)
                anySolo = anySolo || p[solo[b]] > 0.5f;

            if (anySolo)
            {
                std::complex<double> sum = 0.0;

                for (int b = 0; b < eqBands; ++b)
                    if (p[solo[b]] > 0.5f)
                        sum += Mb::response (detectorFor (juce::roundToInt (p[type[b]]), sr, p[freq[b]], p[q[b]]), f, sr);

                return (float) (20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (sum))));
            }

            double db = 0.0;
            const float wet = p[mix] / 100.0f;

            for (int b = 0; b < eqBands; ++b)
                if (p[byp[b]] < 0.5f)
                {
                    const float g = (live != nullptr ? live[b] : p[range[b]]) * wet;
                    db += 20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (Mb::response (filterFor (juce::roundToInt (p[type[b]]), sr, p[freq[b]], p[q[b]], g), f, sr))));
                }

            return (float) db;
        }
    };

    class DynEqProcessor  : public Processor
    {
    public:
        explicit DynEqProcessor (const EqIdx& i) : idx (i) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            for (int b = 0; b < eqBands; ++b)
            {
                filters[b].reset();
                filters[b].c = {};
                detectors[b].reset();
                followers[b].reset();
                designed[b] = 0.0f;
                designedType[b] = -1;
            }

            bandFrames.clear();
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            int type[eqBands];
            float f[eqBands], q[eqBands], thr[eqBands], range[eqBands], att[eqBands], rel[eqBands], detRel[eqBands];
            bool solo[eqBands], byp[eqBands], anySolo = false;
            const float mix = p[idx.mix] / 100.0f;

            for (int b = 0; b < eqBands; ++b)
            {
                type[b] = juce::jlimit (0, 2, juce::roundToInt (p[idx.type[b]]));
                f[b] = p[idx.freq[b]];
                q[b] = p[idx.q[b]];
                thr[b] = p[idx.thr[b]];
                range[b] = p[idx.range[b]];
                att[b] = Dsp::timeCoef (sr, p[idx.att[b]] / 1000.0);
                rel[b] = Dsp::timeCoef (sr, p[idx.rel[b]] / 1000.0);
                detRel[b] = detectorRelease (sr, type[b] == 1 ? 30.0f : f[b] * 0.5f);
                solo[b] = p[idx.solo[b]] > 0.5f;
                byp[b] = p[idx.byp[b]] > 0.5f;
                anySolo = anySolo || solo[b];

                // La détection suit la fréquence, le type et la largeur
                if (type[b] != designedType[b] || f[b] != detectorF[b] || q[b] != detectorQ[b])
                {
                    detectors[b].c = EqIdx::detectorFor (type[b], sr, f[b], q[b]);
                    detectorF[b] = f[b];
                    detectorQ[b] = q[b];
                    redesign (b, type[b], f[b], q[b], designed[b]);
                }
            }

            float maxReduction = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                const float inL = ch[0][i], inR = nc > 1 ? ch[1][i] : inL;
                float yL = inL, yR = inR, listenL = 0.0f, listenR = 0.0f;
                const bool step = (++counter & 15) == 0;

                for (int b = 0; b < eqBands; ++b)
                {
                    // Le niveau de la fréquence surveillée, sur le son qui arrive
                    const float dl = detectors[b].process (inL, 0), dr = nc > 1 ? detectors[b].process (inR, 1) : dl;

                    if (solo[b])
                    {
                        listenL += dl;
                        listenR += dr;
                    }

                    if (byp[b])
                    {
                        followers[b].gainDb = 0.0f;

                        if (designed[b] != 0.0f)
                            redesign (b, type[b], f[b], q[b], 0.0f);

                        continue;
                    }

                    const float over = Mb::overKnee (followers[b].detect (juce::jmax (std::abs (dl), std::abs (dr)), detRel[b]) - thr[b], 3.0f);
                    const float target = (range[b] < 0.0f ? juce::jmax (range[b], -over * (2.0f / 3.0f)) : juce::jmin (range[b], over * (2.0f / 3.0f))) * mix;
                    const float g = followers[b].smooth (target, att[b], rel[b], range[b] < 0.0f);
                    bandFrames.keepLargest (b, g);
                    maxReduction = juce::jmax (maxReduction, -g);

                    // Les coefficients suivent le gain (tous les 16 échantillons, quand il a bougé)
                    if (step && std::abs (g - designed[b]) > 0.05f)
                        redesign (b, type[b], f[b], q[b], g);

                    yL = filters[b].process (yL, 0);

                    if (nc > 1)
                        yR = filters[b].process (yR, 1);
                }

                if (anySolo)
                {
                    yL = listenL;
                    yR = listenR;
                }

                frames.addInput (juce::jmax (std::abs (inL), std::abs (inR)));
                ch[0][i] = yL;

                if (nc > 1)
                    ch[1][i] = yR;

                frames.addOutput (juce::jmax (std::abs (yL), std::abs (yR)));
                frames.addReduction (juce::jmax (0.0f, maxReduction));
                frames.tick (analyzer, bandFrames.values.data(), eqBands);

                if (frames.count == 0)
                    bandFrames.clear();
            }

            if (meters != nullptr)
                Meters::raise (meters->reduction, juce::jmax (0.0f, maxReduction));
        }

    private:
        void redesign (int b, int type, float f, float q, float gainDb) noexcept
        {
            filters[b].c = EqIdx::filterFor (type, sr, f, q, gainDb);
            designed[b] = gainDb;
            designedType[b] = type;
        }

        EqIdx idx;
        double sr = 44100.0;
        Dsp::Biquad filters[eqBands], detectors[eqBands];
        Mb::BandFollower followers[eqBands];
        float designed[eqBands] {}, detectorF[eqBands] {}, detectorQ[eqBands] {};
        int designedType[eqBands] {};
        unsigned int counter = 0;
        Rack::FrameWriter frames;
        BandFrames bandFrames;
    };

    Preset eqPreset (const char* category, const char* name, std::vector<std::array<float, 5>> bands, std::vector<std::pair<juce::String, float>> extra = {})
    {
        // (type, fréquence, seuil, plage, largeur Q) par bande
        std::vector<std::pair<juce::String, float>> values;

        for (size_t b = 0; b < bands.size(); ++b)
        {
            values.push_back ({ bandId ((int) b, "type"), bands[b][0] });
            values.push_back ({ bandId ((int) b, "freq"), bands[b][1] });
            values.push_back ({ bandId ((int) b, "thr"), bands[b][2] });
            values.push_back ({ bandId ((int) b, "range"), bands[b][3] });
            values.push_back ({ bandId ((int) b, "q"), bands[b][4] });
        }

        values.insert (values.end(), extra.begin(), extra.end());
        return preset (category, name, std::move (values));
    }

    //==============================================================================
    // Saturation multibande : la chaleur par zones ; sous GRAVES PROPRES, rien n'est saturé
    //==============================================================================
    constexpr int satBands = 4;

    struct SatIdx
    {
        int drive[satBands] {}, gain[satBands] {}, solo[satBands] {}, byp[satBands] {}, x[satBands - 1] {};
        int clean = 0, type = 0, mix = 0;

        SatIdx() = default;
        explicit SatIdx (const Descriptor& d)
        {
            for (int b = 0; b < satBands; ++b)
            {
                drive[b] = I (d, bandId (b, "drive"));
                gain[b] = I (d, bandId (b, "gain"));
                solo[b] = I (d, bandId (b, "solo"));
                byp[b] = I (d, bandId (b, "byp"));
            }

            for (int k = 0; k < satBands - 1; ++k)
                x[k] = I (d, "x" + juce::String (k + 1));

            clean = I (d, "clean");
            type = I (d, "type");
            mix = I (d, "mix");
        }

        /** Les séparations internes : GRAVES PROPRES, puis les trois séparations des bandes (5 bandes en tout). */
        void crossovers (const float* p, float* out) const
        {
            out[0] = p[clean];

            for (int k = 0; k < satBands - 1; ++k)
                out[k + 1] = p[x[k]];
        }

        float response (const float* p, const float*, double f) const
        {
            float xs[Mb::maxBands] {}, g[Mb::maxBands] {};
            bool solo_[Mb::maxBands] {}, anySolo = false;
            crossovers (p, xs);
            g[0] = 1.0f;

            for (int b = 0; b < satBands; ++b)
            {
                solo_[b + 1] = p[solo[b]] > 0.5f;
                anySolo = anySolo || solo_[b + 1];
                g[b + 1] = p[byp[b]] > 0.5f ? 1.0f : dbToGain (p[gain[b]]);
            }

            mixGains (g, satBands + 1, solo_, anySolo, p[mix] / 100.0f);
            return Mb::sumResponseDb (xs, satBands + 1, g, f);
        }
    };

    inline float saturate (int type, float x, float k) noexcept
    {
        if (k < 1.0e-4f)
            return x;

        if (type == 0)  return Dyn::satTube (x, k);                     // Lampe : paires et impaires
        if (type == 1)  return std::atan (k * x) / k;                   // Bande : arrondi doux
        return Dyn::satOdd (x, k);                                      // Transistor : impaires, plus franc
    }

    class MbSatProcessor  : public Processor
    {
    public:
        explicit MbSatProcessor (const SatIdx& i) : idx (i) {}

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            cross.prepare (sr);
            frames.prepare (sr);
            reset();
        }

        void reset() override
        {
            cross.reset();
            bandFrames.clear (-120.0f);
            peaks.fill (0.0f);
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            constexpr int N = satBands + 1;
            float xs[Mb::maxBands] {};
            idx.crossovers (p, xs);
            cross.set (xs, N);

            float k[N] {}, lin[N] {};
            bool solo[N] {}, byp[N] {}, anySolo = false;
            const int type = juce::jlimit (0, 2, juce::roundToInt (p[idx.type]));
            const float mix = p[idx.mix] / 100.0f;
            lin[0] = 1.0f;

            for (int b = 0; b < satBands; ++b)
            {
                k[b + 1] = dbToGain (p[idx.drive[b]]) - 1.0f;
                lin[b + 1] = dbToGain (p[idx.gain[b]]);
                solo[b + 1] = p[idx.solo[b]] > 0.5f;
                byp[b + 1] = p[idx.byp[b]] > 0.5f;
                anySolo = anySolo || solo[b + 1];
            }

            for (int i = 0; i < n; ++i)
            {
                float bl[Mb::maxBands], br[Mb::maxBands];
                const float inL = ch[0][i], inR = nc > 1 ? ch[1][i] : inL;
                cross.process (inL, 0, bl);

                if (nc > 1)     cross.process (inR, 1, br);
                else            std::copy (bl, bl + N, br);

                float wetL = 0.0f, wetR = 0.0f, dryL = 0.0f, dryR = 0.0f;

                for (int b = 0; b < N; ++b)
                {
                    if (anySolo && ! solo[b])
                        continue;

                    float l = bl[b], r = br[b];

                    // Bande 0 : sous GRAVES PROPRES, jamais saturée
                    if (b > 0 && ! byp[b])
                    {
                        l = saturate (type, l, k[b]) * lin[b];
                        r = saturate (type, r, k[b]) * lin[b];
                        peaks[(size_t) b - 1] = juce::jmax (peaks[(size_t) b - 1], std::abs (l), std::abs (r));
                    }

                    wetL += l;
                    wetR += r;
                    dryL += bl[b];
                    dryR += br[b];
                }

                const float outL = dryL + (wetL - dryL) * mix, outR = dryR + (wetR - dryR) * mix;
                frames.addInput (juce::jmax (std::abs (inL), std::abs (inR)));
                ch[0][i] = outL;

                if (nc > 1)
                    ch[1][i] = outR;

                frames.addOutput (juce::jmax (std::abs (outL), std::abs (outR)));

                if (frames.count == frames.period - 1)
                    for (int b = 0; b < satBands; ++b)
                        bandFrames.values[(size_t) b] = gainToDb (peaks[(size_t) b]);

                frames.tick (analyzer, bandFrames.values.data(), satBands);

                if (frames.count == 0)
                    peaks.fill (0.0f);
            }
        }

    private:
        SatIdx idx;
        double sr = 44100.0;
        Mb::Crossover cross;
        std::array<float, satBands> peaks {};
        Rack::FrameWriter frames;
        BandFrames bandFrames;
    };
}

//==============================================================================
const Descriptor& docC4Descriptor()
{
    static const Descriptor d = []
    {
        auto d = makeDocC (4);
        d.presets = {
            docCPreset ("Mastering", "Master Glue", { { -24, -3, 0 }, { -24, -2, 0 }, { -24, -2, 0 }, { -26, -3, 0 } }, { { "theme", 5 } }),
            docCPreset ("Mastering", "Master Low Control", { { -22, -6, 0 }, { -30, -1, 0 }, { -30, -1, 0 }, { -30, -1, 0 } }),
            docCPreset ("Mastering", "Master Air Lift", { { -30, -2, 0 }, { -30, -1, 0 }, { -28, -2, 0 }, { -36, 3, 1 } }),
            docCPreset ("Mix Bus", "Mix Bus Balance", { { -20, -4, 0 }, { -22, -3, 0 }, { -22, -3, 0 }, { -24, -3, 0 } }, { { "mix", 70 } }),
            docCPreset ("Vocals", "Vocal Body and Air", { { -30, -6, -2 }, { -24, -4, 0 }, { -22, -4, 0 }, { -28, -3, 1 } }),
            docCPreset ("Drums", "Drum Bus Punch", { { -18, -4, 1 }, { -20, -6, -1 }, { -20, -3, 0 }, { -24, -2, 1 } }, { { "x1", 120 } }),
            docCPreset ("Bass", "Bass Even Out", { { -20, -6, 0 }, { -22, -6, 0 }, { -30, -2, 0 }, { -40, 0, 0 } }, { { "x1", 90 }, { "x2", 400 }, { "x3", 2500 } }),
            docCPreset ("Guitars", "Guitar Tame Mids", { { -30, 0, 0 }, { -24, -5, 0 }, { -22, -5, 0 }, { -30, -2, 0 } }),
            docCPreset ("Keys", "Piano Smooth", { { -28, -3, 0 }, { -26, -3, 0 }, { -24, -4, 0 }, { -30, -2, 0 } }),
            docCPreset ("Creative", "Upward Detail", { { -40, 4, -2 }, { -40, 4, -2 }, { -40, 4, -2 }, { -40, 4, -2 } }, { { "theme", 8 } }),
        };
        const CIdx idx (d, 4, false);
        d.createProcessor = [idx] { return std::make_unique<DocCProcessor> (idx); };
        auto info = multibandInfo (4, { "Graves", "Bas-médium"_fr, "Haut-médium"_fr, "Aigus" },
            "Doc C4 : quatre bandes, chacune avec son SEUIL et sa PLAGE. PLAGE négative : la bande est baissée (au plus de la "
            "plage) quand elle passe le seuil ; positive : elle est remontée (expansion vers le haut). Rien ne bouge sous le "
            "seuil. AUTO : le relâchement suit la musique. MÉLANGE : traité et direct, sans décalage de phase.\n\n"_fr + bandGestures);
        info.bands.bars = Rack::Bands::Bars::signedGain;
        info.bands.response = [idx] (const float* p, const float* live, double f) { return idx.response (p, live, f); };
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

const Descriptor& docC6Descriptor()
{
    static const Descriptor d = []
    {
        auto d = makeDocC (6);
        d.presets = {
            docCPreset ("Mastering", "Master Six Band Glue", { { -26, -2, 0 }, { -24, -3, 0 }, { -24, -2, 0 }, { -24, -2, 0 }, { -26, -2, 0 }, { -28, -2, 0 } }, { { "theme", 6 } }),
            docCPreset ("Mastering", "Master Mud and Harsh", { { -30, -1, 0 }, { -30, -2, 0 }, { -24, -5, 0 }, { -30, -2, 0 }, { -24, -5, 0 }, { -30, -1, 0 } }),
            docCPreset ("Mix Bus", "Mix Bus Kick Duck Bass", { { -30, -6, 0 }, { -30, -4, 0 }, { -40, 0, 0 }, { -40, 0, 0 }, { -40, 0, 0 }, { -40, 0, 0 } },
                        { { "b1sc", 1 }, { "b2sc", 1 }, { "b1att", 2 }, { "b2att", 2 }, { "b1rel", 120 }, { "b2rel", 120 } }),
            docCPreset ("Vocals", "Vocal Duck Under Beat", { { -40, 0, 0 }, { -40, 0, 0 }, { -30, -3, 0 }, { -28, -4, 0 }, { -28, -4, 0 }, { -40, 0, 0 } },
                        { { "b3sc", 1 }, { "b4sc", 1 }, { "b5sc", 1 } }),
            docCPreset ("Vocals", "Vocal Six Band Polish", { { -40, -6, -6 }, { -30, -4, -1 }, { -24, -4, 0 }, { -24, -3, 0 }, { -22, -5, 0 }, { -30, -2, 1 } }),
            docCPreset ("Drums", "Drum Bus Shape", { { -20, -3, 1 }, { -18, -4, 0 }, { -20, -6, -1 }, { -24, -3, 0 }, { -24, -2, 1 }, { -30, -2, 1 } }),
            docCPreset ("Bass", "Bass Six Band Control", { { -22, -6, 0 }, { -22, -6, 0 }, { -24, -4, 0 }, { -30, -2, 0 }, { -40, 0, 0 }, { -40, 0, 0 } }),
            docCPreset ("Guitars", "Guitar Bus Smooth", { { -40, 0, 0 }, { -30, -2, 0 }, { -24, -4, 0 }, { -22, -4, 0 }, { -24, -4, 0 }, { -30, -1, 0 } }),
            docCPreset ("Keys", "Keys Mid Tamer", { { -40, 0, 0 }, { -30, -2, 0 }, { -24, -4, 0 }, { -24, -4, 0 }, { -28, -2, 0 }, { -30, -1, 0 } }),
            docCPreset ("Creative", "Six Band Squeeze", { { -36, -12, 2 }, { -36, -12, 2 }, { -36, -12, 2 }, { -36, -12, 2 }, { -36, -12, 2 }, { -36, -12, 2 } }, { { "theme", 8 } }),
        };
        const CIdx idx (d, 6, true);
        d.createProcessor = [idx] { return std::make_unique<DocCProcessor> (idx); };
        auto info = multibandInfo (6, { "Sub", "Graves", "Bas-médium"_fr, "Médium"_fr, "Présence"_fr, "Aigus" },
            "Doc C6 : six bandes, chacune avec son SEUIL et sa PLAGE (négative : baisse au-dessus du seuil ; positive : remonte). "
            "DÉTECTION : Interne = la bande s'écoute elle-même ; Sidechain = elle écoute la même bande d'une autre piste (branche-la "
            "dans les entrées 3 et 4 de l'effet), par exemple les graves de la basse qui se poussent sous le kick. Sans sidechain "
            "branché, la bande s'écoute elle-même.\n\n"_fr + bandGestures);
        info.bands.bars = Rack::Bands::Bars::signedGain;
        info.bands.response = [idx] (const float* p, const float* live, double f) { return idx.response (p, live, f); };
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

const Descriptor& mbProDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartMbPro";
        d.name = d.shortName = "MB Pro";
        d.menuHint = "multibande de 2 à 6 bandes, compresseur ou expandeur par bande"_fr;
        d.category = "Multibande";
        d.tagline = "BANDES : de 2 à 6. Chaque bande compresse ou expanse, avec son seuil, son ratio et sa plage."_fr;

        d.params.push_back (choice ("bands", "Nombre de bandes", "BANDES", { "2", "3", "4", "5", "6" }, 2));
        const float defaultsX[] = { 120.0f, 1000.0f, 5000.0f, 9000.0f, 14000.0f };

        for (int b = 0; b < Mb::maxBands; ++b)
        {
            const auto nm = bandName (b);
            d.params.push_back (db (bandId (b, "thr"), nm + "seuil", "SEUIL", -60.0f, 0.0f, -18.0f));
            d.params.push_back (ratio (bandId (b, "ratio"), nm + "ratio", "RATIO", 1.0f, 20.0f, 2.0f, 4.0f));
            d.params.push_back (db (bandId (b, "range"), nm + "plage (baisse au plus)", "PLAGE", 0.0f, 36.0f, 12.0f));
            d.params.push_back (ms (bandId (b, "att"), nm + "attaque", "ATTAQUE", 0.1f, 250.0f, 10.0f, 15.0f));
            d.params.push_back (ms (bandId (b, "rel"), nm + "relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 2500.0f, 150.0f, 200.0f, 0));
            d.params.push_back (db (bandId (b, "gain"), nm + "gain", "GAIN", -18.0f, 18.0f, 0.0f));
            d.params.push_back (choice (bandId (b, "mode"), nm + "mode", "MODE", { "Compresseur", "Expandeur" }, 0));
            d.params.push_back (toggle (bandId (b, "solo"), nm + "solo", "SOLO", false));
            d.params.push_back (toggle (bandId (b, "byp"), nm + "bypass", "BYPASS", false));
        }

        for (int k = 0; k < Mb::maxBands - 1; ++k)
            d.params.push_back (hz ("x" + juce::String (k + 1), "Séparation "_fr + juce::String (k + 1), "SÉP. "_fr + juce::String (k + 1), 30.0f, 16000.0f, defaultsX[k], 1000.0f));

        d.params.push_back (db ("knee", "Genou (douceur du seuil)", "GENOU", 0.0f, 24.0f, 6.0f));
        d.params.push_back (choice ("lookahead", "Avance (lookahead)", "AVANCE", { "0 ms", "2 ms", "5 ms" }, 0));
        d.params.back().instant = true;
        d.params.push_back (percent ("mix", "Mélange (traité / direct)"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f));
        d.params.push_back (Dyn::themeParam (7));

        d.sections = bandSections (Mb::maxBands, { "thr", "ratio", "range", "att", "rel", "gain", "mode", "solo", "byp" }, {});
        d.sections.push_back ({ "BANDES", { "bands" } });
        d.sections.push_back (crossoverSection (Mb::maxBands));
        d.sections.push_back ({ "GLOBAL", { "knee", "lookahead", "mix" } });

        d.presets = {
            proPreset ("Mastering", "Master 4 Band Gentle", 4, { { -20, 1.5f, 0, 0 }, { -22, 1.5f, 0, 0 }, { -22, 1.5f, 0, 0 }, { -24, 1.5f, 0, 0 } }, { { "lookahead", 2 }, { "theme", 7 } }),
            proPreset ("Mastering", "Master Tight Low End", 3, { { -18, 3, 0, 0 }, { -30, 1.2f, 0, 0 }, { -30, 1.2f, 0, 0 } }, { { "x1", 100 }, { "x2", 4000 }, { "lookahead", 1 } }),
            proPreset ("Mix Bus", "Mix Bus 3 Band", 3, { { -20, 2, 0, 0 }, { -22, 2, 0, 0 }, { -24, 2, 0, 0 } }, { { "x1", 150 }, { "x2", 3000 }, { "mix", 60 } }),
            proPreset ("Vocals", "Vocal De-Mud and Harsh", 4, { { -40, 1, 0, 0 }, { -26, 3, 0, 0 }, { -24, 3, 0, 0 }, { -40, 1, 0, 0 } }, { { "x1", 150 }, { "x2", 500 }, { "x3", 4000 } }),
            proPreset ("Vocals", "Vocal Breath Reducer", 3, { { -60, 1, 0, 0 }, { -45, 3, 0, 1 }, { -50, 2, 0, 1 } }, { { "x1", 200 }, { "x2", 3000 }, { "b2range", 10 }, { "b3range", 10 } }),
            proPreset ("Drums", "Drum Room Tightener", 3, { { -35, 2.5f, 0, 1 }, { -40, 2, 0, 1 }, { -40, 2, 0, 1 } }, { { "x1", 200 }, { "x2", 3000 }, { "b1range", 12 }, { "b2range", 12 }, { "b3range", 12 } }),
            proPreset ("Bass", "Bass Two Band Control", 2, { { -20, 4, 0, 0 }, { -24, 2, 0, 0 } }, { { "x1", 120 } }),
            proPreset ("Guitars", "Guitar Fizz Tamer", 3, { { -40, 1, 0, 0 }, { -30, 1.5f, 0, 0 }, { -28, 4, 0, 0 } }, { { "x1", 200 }, { "x2", 4500 } }),
            proPreset ("Keys", "Keys Even Dynamics", 4, { { -26, 2, 0, 0 }, { -24, 2, 0, 0 }, { -24, 2, 0, 0 }, { -28, 2, 0, 0 } }),
            proPreset ("Creative", "Six Band Smash", 6, { { -40, 8, 3, 0 }, { -40, 8, 3, 0 }, { -40, 8, 3, 0 }, { -40, 8, 3, 0 }, { -40, 8, 3, 0 }, { -40, 8, 3, 0 } },
                       { { "x1", 90 }, { "x2", 300 }, { "x3", 1200 }, { "x4", 4000 }, { "x5", 10000 }, { "theme", 8 } }),
        };

        const ProIdx idx (d);
        d.createProcessor = [idx] { return std::make_unique<MbProProcessor> (idx); };
        d.latencyCanChange = true;
        auto info = multibandInfo (Mb::maxBands, {},
            "MB Pro : choisis le nombre de BANDES (2 à 6). Chaque bande : MODE Compresseur (baisse au-dessus du seuil) ou "
            "Expandeur (baisse sous le seuil : souffle, repisse, résonance de pièce), SEUIL, RATIO, PLAGE (la baisse la plus "
            "grande), ATTAQUE, RELÂCHEMENT, GAIN. AVANCE : la bande est baissée juste avant le coup, sans le laisser passer.\n\n"_fr + bandGestures);
        info.bands.active = [idx] (const float* p) { return idx.numBands (p); };
        info.bands.bars = Rack::Bands::Bars::reduction;
        info.bands.response = [idx] (const float* p, const float* live, double f) { return idx.response (p, live, f); };
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

const Descriptor& dynEqDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartDynEq";
        d.name = d.shortName = "Égaliseur dynamique"_fr;
        d.menuHint = "4 bandes qui ne bougent que quand la fréquence dépasse"_fr;
        d.category = "Multibande";
        d.tagline = "Chaque bande ne travaille que quand sa fréquence passe le SEUIL : le reste du temps, le son est intact."_fr;
        const float freqs[] = { 100.0f, 400.0f, 2500.0f, 7000.0f };
        const int types[] = { 1, 0, 0, 2 };

        for (int b = 0; b < eqBands; ++b)
        {
            const auto nm = bandName (b);
            d.params.push_back (choice (bandId (b, "type"), nm + "forme", "FORME", { "Cloche", "Graves", "Aigus" }, types[b]));
            d.params.push_back (hz (bandId (b, "freq"), nm + "fréquence"_fr, "FRÉQUENCE"_fr, 20.0f, 20000.0f, freqs[b], 1000.0f));
            d.params.push_back (plain (bandId (b, "q"), nm + "largeur (Q)", "LARGEUR", 0.3f, 10.0f, 1.0f, 2, 1.5f));
            d.params.push_back (db (bandId (b, "thr"), nm + "seuil", "SEUIL", -60.0f, 0.0f, -20.0f));
            d.params.push_back (db (bandId (b, "range"), nm + "plage (- baisse, + monte)", "PLAGE", -24.0f, 12.0f, -6.0f));
            d.params.push_back (ms (bandId (b, "att"), nm + "attaque", "ATTAQUE", 0.5f, 200.0f, 5.0f, 15.0f));
            d.params.push_back (ms (bandId (b, "rel"), nm + "relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 2000.0f, 120.0f, 150.0f, 0));
            d.params.push_back (toggle (bandId (b, "solo"), nm + "écoute (ce que la bande surveille)"_fr, "ÉCOUTE"_fr, false));
            d.params.push_back (toggle (bandId (b, "byp"), nm + "bypass", "BYPASS", false));
        }

        d.params.push_back (percent ("mix", "Quantité (toutes les bandes)"_fr, "QUANTITÉ"_fr, 0.0f, 200.0f, 100.0f));
        d.params.push_back (Dyn::themeParam (0));

        d.sections = bandSections (eqBands, { "type", "freq", "q", "thr", "range", "att", "rel", "solo", "byp" }, {});
        d.sections.push_back ({ "GLOBAL", { "mix" } });

        d.presets = {
            eqPreset ("Vocals", "Vocal Harshness Control", { { 1, 100, -60, 0, 1 }, { 0, 350, -30, 0, 1 }, { 0, 3200, -28, -5, 2 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Vocals", "Vocal Mud Only When Loud", { { 1, 100, -60, 0, 1 }, { 0, 300, -24, -5, 1.5f }, { 0, 2500, -60, 0, 1 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Vocals", "Vocal Proximity Fix", { { 1, 180, -26, -6, 1 }, { 0, 400, -60, 0, 1 }, { 0, 2500, -60, 0, 1 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Mastering", "Master Resonance Guard", { { 1, 60, -18, -3, 1 }, { 0, 250, -24, -2, 2 }, { 0, 3000, -26, -2, 2 }, { 2, 9000, -28, -2, 1 } }, { { "theme", 3 } }),
            eqPreset ("Mix Bus", "Mix Bus Low End Tamer", { { 1, 90, -16, -4, 1 }, { 0, 400, -60, 0, 1 }, { 0, 2500, -60, 0, 1 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Drums", "Snare Ring Control", { { 1, 100, -60, 0, 1 }, { 0, 900, -26, -6, 5 }, { 0, 2500, -60, 0, 1 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Bass", "Bass Boom Control", { { 1, 80, -20, -6, 1 }, { 0, 200, -24, -3, 2 }, { 0, 2500, -60, 0, 1 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Guitars", "Acoustic Boom and Pick", { { 1, 150, -24, -4, 1 }, { 0, 400, -60, 0, 1 }, { 0, 3500, -28, -3, 2 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Keys", "Piano Low Mid Control", { { 1, 100, -60, 0, 1 }, { 0, 250, -26, -4, 1.2f }, { 0, 2500, -60, 0, 1 }, { 2, 8000, -60, 0, 1 } }),
            eqPreset ("Creative", "Air When Quiet", { { 1, 100, -60, 0, 1 }, { 0, 400, -60, 0, 1 }, { 0, 2500, -60, 0, 1 }, { 2, 9000, -40, 6, 1 } }, { { "theme", 8 } }),
        };

        const EqIdx idx (d);
        d.createProcessor = [idx] { return std::make_unique<DynEqProcessor> (idx); };

        Rack::Info info;
        info.kind = Rack::Kind::multiband;
        info.width = 1000;
        info.height = 620;
        info.help = "Égaliseur dynamique : chaque bande surveille sa fréquence (FORME, FRÉQUENCE, LARGEUR). Tant qu'elle reste "
                    "sous le SEUIL, la bande ne fait rien ; quand elle dépasse, la bande baisse (PLAGE négative) ou monte (PLAGE "
                    "positive), au plus de la plage. ÉCOUTE : entendre seulement ce que la bande surveille. QUANTITÉ : toutes "
                    "les bandes ensemble.\n\nÉcran : clic sur une ligne verticale = choisir la bande, la glisser = sa fréquence ; "
                    "glisser haut / bas = sa plage ; molette = son seuil ; double-clic = écoute ; clic droit = menu. Touches : "
                    "[ et ] = bande, S = écoute, X = bypass. Courbe pleine : ce que fait l'égaliseur en ce moment ; pointillés : "
                    "jusqu'où chaque bande peut aller."_fr;
        info.bands.count = eqBands;
        info.bands.handlesAreBands = true;

        for (int b = 0; b < eqBands; ++b)
            info.bands.handles.add (bandId (b, "freq"));

        info.bands.name = [] (int b) { return juce::String (b + 1); };
        info.bands.soloSuffix = "solo";
        info.bands.bypassSuffix = "byp";
        info.bands.gainSuffix = "range";
        info.bands.thresholdSuffix = "thr";
        info.bands.bars = Rack::Bands::Bars::signedGain;
        info.bands.response = [idx] (const float* p, const float* live, double f) { return idx.response (p, live, f); };
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

const Descriptor& mbSatDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartMbSat";
        d.name = d.shortName = "Saturation multibande";
        d.menuHint = "la chaleur par zones, graves propres";
        d.category = "Multibande";
        d.tagline = "CHALEUR bande par bande ; sous GRAVES PROPRES, rien n'est saturé : les graves restent nets."_fr;
        const float defaultsX[] = { 400.0f, 2500.0f, 7000.0f };
        const float defaultsDrive[] = { 4.0f, 6.0f, 6.0f, 3.0f };

        for (int b = 0; b < satBands; ++b)
        {
            const auto nm = bandName (b);
            d.params.push_back (db (bandId (b, "drive"), nm + "chaleur (saturation)", "CHALEUR", 0.0f, 24.0f, defaultsDrive[b]));
            d.params.push_back (db (bandId (b, "gain"), nm + "niveau", "NIVEAU", -18.0f, 12.0f, 0.0f));
            d.params.push_back (toggle (bandId (b, "solo"), nm + "solo", "SOLO", false));
            d.params.push_back (toggle (bandId (b, "byp"), nm + "bypass", "BYPASS", false));
        }

        for (int k = 0; k < satBands - 1; ++k)
            d.params.push_back (hz ("x" + juce::String (k + 1), "Séparation "_fr + juce::String (k + 1), "SÉP. "_fr + juce::String (k + 1), 60.0f, 16000.0f, defaultsX[k], 1000.0f));

        d.params.push_back (hz ("clean", "Graves propres (rien de saturé en dessous)"_fr, "GRAVES PROPRES", 20.0f, 300.0f, 120.0f, 100.0f));
        d.params.push_back (choice ("type", "Couleur de la saturation", "COULEUR", { "Lampe", "Bande", "Transistor" }, 0));
        d.params.push_back (percent ("mix", "Mélange (traité / direct)"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f));
        d.params.push_back (Dyn::themeParam (2));

        d.sections = bandSections (satBands, { "drive", "gain", "solo", "byp" }, { "Bas", "Bas-médium"_fr, "Haut-médium"_fr, "Aigus" });
        d.sections.push_back (crossoverSection (satBands));
        d.sections.push_back ({ "GLOBAL", { "clean", "type", "mix" } });

        auto sat = [] (const char* category, const char* name, std::array<float, 4> drive, std::vector<std::pair<juce::String, float>> extra)
        {
            std::vector<std::pair<juce::String, float>> values;

            for (int b = 0; b < satBands; ++b)
                values.push_back ({ bandId (b, "drive"), drive[(size_t) b] });

            values.insert (values.end(), extra.begin(), extra.end());
            return preset (category, name, std::move (values));
        };

        d.presets = {
            sat ("Vocals", "Vocal Warm Presence", { 2, 5, 8, 3 }, { { "type", 0 }, { "clean", 150 } }),
            sat ("Vocals", "Vocal Silk Air", { 0, 2, 4, 8 }, { { "type", 1 }, { "x3", 8000 } }),
            sat ("Drums", "Drum Bus Crunch", { 3, 8, 10, 4 }, { { "type", 2 }, { "clean", 90 }, { "mix", 70 } }),
            sat ("Bass", "Bass Growl Clean Sub", { 6, 10, 6, 0 }, { { "type", 0 }, { "clean", 100 }, { "x1", 300 }, { "x2", 1200 }, { "x3", 5000 } }),
            sat ("Guitars", "Guitar Bus Warmth", { 3, 6, 6, 2 }, { { "type", 1 } }),
            sat ("Keys", "Keys Tape Glow", { 2, 4, 4, 2 }, { { "type", 1 }, { "mix", 80 } }),
            sat ("Mix Bus", "Mix Bus Analog Color", { 1, 2, 2, 1.5f }, { { "type", 1 }, { "clean", 120 } }),
            sat ("Mastering", "Master Gentle Harmonics", { 0.5f, 1.5f, 1.5f, 1 }, { { "type", 0 }, { "clean", 120 }, { "mix", 60 }, { "theme", 3 } }),
            sat ("Creative", "Lo-Fi Mid Drive", { 0, 18, 14, 0 }, { { "type", 2 }, { "b4gain", -8 }, { "theme", 8 } }),
        };

        const SatIdx idx (d);
        d.createProcessor = [idx] { return std::make_unique<MbSatProcessor> (idx); };

        auto info = multibandInfo (satBands, { "Bas", "Bas-médium"_fr, "Haut-médium"_fr, "Aigus" },
            "Saturation multibande : CHALEUR = combien chaque bande est saturée, NIVEAU = son volume. COULEUR : Lampe (ronde), "
            "Bande (douce), Transistor (franche). GRAVES PROPRES : sous cette fréquence, le son n'est jamais saturé (les graves "
            "restent nets et puissants).\n\n"_fr + bandGestures);
        info.bands.gainSuffix = "gain";
        info.bands.thresholdSuffix = "drive";
        info.bands.bars = Rack::Bands::Bars::level;
        info.bands.response = [idx] (const float* p, const float* live, double f) { return idx.response (p, live, f); };
        Rack::attach (d, info);
        return d;
    }();

    return d;
}

} // namespace Fx
