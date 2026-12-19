// =============================================================================
//  EQ Pro D 4 (phase 8) : l'égaliseur moderne. Il remplace l'ancien « EQ » générique : même type dans les
//  projets et mêmes réglages (coupe-bas, grave, 4 cloches, aigu, coupe-haut), donc les anciens projets
//  s'ouvrent avec le même son. En plus :
//    - par bande : forme (cloche, encoche, inclinaison), Stéréo / Mid / Side, écoute en solo,
//      bande dynamique (le moteur de l'Égaliseur dynamique de la famille Multibande : suiveur et genou),
//      suivi de la hauteur de la voix (la bande se déplace avec la note chantée) ;
//    - analyseur avant / après derrière la courbe, fréquences dominantes et celles qui ressortent trop ;
//    - Match : le spectre de la piste comparé à une référence, une proposition de courbe à valider ;
//    - niveau compensé (A/B et contournement au même volume), niveau de sortie.
//  Tous les réglages glissent (20 ms) : pas de clic quand on tourne un bouton ou qu'une automatisation bouge.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDynCommon.h"
#include "Fx/FxEqScreen.h"
#include "Fx/FxCompPro.h"
#include "Fx/FxUi.h"

namespace Fx
{

namespace
{
    enum class Kind { highPass, low, bell, high, lowPass };

    struct BandInfo
    {
        const char* prefix;
        const char* name;
        Kind kind;
        float minFreq, maxFreq, defFreq;
        juce::uint32 colour;
    };

    constexpr int numBands = 8, numGainBands = 6;

    const BandInfo bandInfos[numBands] = {
        { "hp",   "Coupe-bas",      Kind::highPass, 20.0f,   1000.0f,  80.0f,    0xff4fb3ff },
        { "low",  "Grave",          Kind::low,      20.0f,   1000.0f,  100.0f,   0xff3dd68c },
        { "lm",   "Bas-médium",     Kind::bell,     40.0f,   4000.0f,  300.0f,   0xffa3e048 },
        { "m",    "Médium",         Kind::bell,     100.0f,  8000.0f,  1000.0f,  0xfff2d024 },
        { "hm",   "Haut-médium",    Kind::bell,     300.0f,  16000.0f, 3000.0f,  0xfff5a524 },
        { "pr",   "Présence",       Kind::bell,     1000.0f, 20000.0f, 6000.0f,  0xffe5484d },
        { "high", "Aigu",           Kind::high,     1000.0f, 20000.0f, 10000.0f, 0xffd66bd6 },
        { "lp",   "Coupe-haut",     Kind::lowPass,  1000.0f, 22000.0f, 18000.0f, 0xff9a8cff },
    };

    const int slopeOrders[6] = { 1, 2, 3, 4, 6, 8 };

    juce::String pid (int band, const char* what)   { return juce::String (bandInfos[band].prefix) + what; }
    juce::String bandNameOf (int band)               { return juce::String::fromUTF8 (bandInfos[band].name); }
    bool hasGain (Kind k)       { return k == Kind::low || k == Kind::bell || k == Kind::high; }
    bool hasSlope (Kind k)      { return k == Kind::highPass || k == Kind::lowPass; }
    int gainIndex (int band)    { return hasGain (bandInfos[band].kind) ? band - 1 : -1; }   // 0 à 5 : Grave à Aigu

    /** Les valeurs d'une bande à un instant (fréquence et gain : ceux qui s'entendent). */
    struct BandValues
    {
        bool on = false, solo = false, track = false, dyn = false;
        float freq = 1000.0f, gain = 0.0f, q = 0.71f, thr = -24.0f, range = -6.0f;
        int type = 0, slope = 3, mode = 0;
    };

    /** Les sections de filtre d'une bande (partagé par le son et par la courbe affichée). */
    int designBand (int band, double sr, const BandValues& v, Dsp::Coeffs out[4])
    {
        const auto kind = bandInfos[band].kind;

        if (hasSlope (kind))
        {
            const int order = slopeOrders[juce::jlimit (0, 5, v.slope)];
            bool firstOrder = false;
            const auto qs = Dsp::butterworthQs (order, firstOrder);
            int n = 0;

            if (firstOrder)
                out[n++] = kind == Kind::highPass ? Dsp::highPass1 (sr, v.freq) : Dsp::lowPass1 (sr, v.freq);

            for (auto q : qs)
                if (n < 4)
                    out[n++] = kind == Kind::highPass ? Dsp::highPass (sr, v.freq, q) : Dsp::lowPass (sr, v.freq, q);

            return n;
        }

        if (kind == Kind::low || kind == Kind::high)
            out[0] = v.type == 0 ? Dsp::shelf (sr, v.freq, v.q, v.gain, kind == Kind::high) : Dsp::peak (sr, v.freq, v.q, v.gain);
        else if (v.type == 1)
            out[0] = Eq::notch (sr, v.freq, v.q);
        else if (v.type == 2)
            out[0] = Eq::tilt (sr, v.freq, v.gain);
        else
            out[0] = Dsp::peak (sr, v.freq, v.q, v.gain);

        return 1;
    }

    /** L'écoute en solo : ce que la bande touche (passe-bande, ou la zone d'un plateau). */
    Dsp::Coeffs listenFilter (int band, double sr, const BandValues& v)
    {
        const auto kind = bandInfos[band].kind;

        if (kind == Kind::low && v.type == 0)   return Dsp::lowPass (sr, v.freq, 0.7071);
        if (kind == Kind::high && v.type == 0)  return Dsp::highPass (sr, v.freq, 0.7071);
        if (hasSlope (kind))                    return Dsp::bandPass (sr, v.freq, 0.7071);
        return Dsp::bandPass (sr, v.freq, juce::jmax (0.3f, v.q));
    }

    /** Ce que surveille une bande dynamique (comme l'Égaliseur dynamique de la famille Multibande). */
    Dsp::Coeffs detectorFilter (int band, double sr, const BandValues& v)
    {
        const auto kind = bandInfos[band].kind;

        if (kind == Kind::low && v.type == 0)   return Dsp::lowPass (sr, v.freq, 0.7071);
        if (kind == Kind::high && v.type == 0)  return Dsp::highPass (sr, v.freq, 0.7071);
        return Dsp::bandPass (sr, v.freq, juce::jlimit (0.3f, 10.0f, v.q));
    }

    //==============================================================================
    /** Les indices des paramètres, trouvés une fois. */
    struct Idx
    {
        struct Band { int on = -1, type = -1, slope = -1, freq = -1, gain = -1, q = -1, mode = -1, solo = -1, track = -1, dyn = -1, thr = -1, range = -1; };
        std::array<Band, numBands> bands;
        int analyzer = -1, trackRef = -1, dynAtt = -1, dynRel = -1, autoGain = -1;

        Idx() = default;
        explicit Idx (const Descriptor& d)
        {
            for (int b = 0; b < numBands; ++b)
            {
                auto& x = bands[(size_t) b];
                x.on = d.indexOf (pid (b, "On"));
                x.type = d.indexOf (pid (b, "Type"));
                x.slope = d.indexOf (pid (b, "Slope"));
                x.freq = d.indexOf (pid (b, "Freq"));
                x.gain = d.indexOf (pid (b, "Gain"));
                x.q = d.indexOf (pid (b, "Q"));
                x.mode = d.indexOf (pid (b, "Mode"));
                x.solo = d.indexOf (pid (b, "Solo"));
                x.track = d.indexOf (pid (b, "Track"));
                x.dyn = d.indexOf (pid (b, "Dyn"));
                x.thr = d.indexOf (pid (b, "Thr"));
                x.range = d.indexOf (pid (b, "Range"));
            }

            analyzer = d.indexOf ("analyzer");
            trackRef = d.indexOf ("trackRef");
            dynAtt = d.indexOf ("dynAtt");
            dynRel = d.indexOf ("dynRel");
            autoGain = d.indexOf ("autoGain");
        }

        BandValues values (const float* p, int b) const
        {
            auto& x = bands[(size_t) b];
            auto get = [p] (int i, float def) { return i >= 0 ? p[i] : def; };
            BandValues v;
            v.on = get (x.on, 0.0f) > 0.5f;
            v.freq = get (x.freq, 1000.0f);
            v.gain = get (x.gain, 0.0f);
            v.q = get (x.q, 0.71f);
            v.type = juce::roundToInt (get (x.type, 0.0f));
            v.slope = juce::roundToInt (get (x.slope, 3.0f));
            v.mode = juce::roundToInt (get (x.mode, 0.0f));
            v.solo = get (x.solo, 0.0f) > 0.5f;
            v.track = get (x.track, 0.0f) > 0.5f;
            v.dyn = get (x.dyn, 0.0f) > 0.5f;
            v.thr = get (x.thr, -24.0f);
            v.range = get (x.range, -6.0f);
            return v;
        }

        bool anySolo (const float* p) const
        {
            for (int b = 0; b < numBands; ++b)
                if (bands[(size_t) b].solo >= 0 && p[bands[(size_t) b].solo] > 0.5f && p[bands[(size_t) b].on] > 0.5f)
                    return true;

            return false;
        }

        /** La fréquence et le gain qui s'entendent : `live` = gains dynamiques (0 à 5), hauteur, déplacement (7). */
        BandValues heard (const float* p, const float* live, int b) const
        {
            auto v = values (p, b);

            if (live != nullptr)
            {
                if (v.track)
                    v.freq = juce::jlimit (10.0f, 22000.0f, v.freq * std::exp2 (live[7]));

                if (v.dyn && gainIndex (b) >= 0)
                    v.gain += live[gainIndex (b)];
            }

            return v;
        }

        /** La courbe (dB) à la fréquence f, calculée avec les mêmes filtres que le son. */
        float response (const float* p, const float* live, double f, double sr = Eq::displaySampleRate) const
        {
            if (anySolo (p))
            {
                std::complex<double> sum = 0.0;

                for (int b = 0; b < numBands; ++b)
                {
                    const auto v = heard (p, live, b);

                    if (v.on && v.solo)
                        sum += Mb::response (listenFilter (b, sr, v), f, sr);
                }

                return Eq::dbOf (sum);
            }

            double db = 0.0;

            for (int b = 0; b < numBands; ++b)
            {
                const auto v = heard (p, live, b);

                if (! v.on)
                    continue;

                Dsp::Coeffs c[4];
                const int n = designBand (b, sr, v, c);

                for (int s = 0; s < n; ++s)
                    db += Eq::dbAt (c[s], f, sr);
            }

            return (float) db;
        }

        bool moves (const float* p) const
        {
            for (int b = 0; b < numBands; ++b)
            {
                const auto v = values (p, b);

                if (v.on && (v.track || (v.dyn && gainIndex (b) >= 0)))
                    return true;
            }

            return false;
        }
    };

    //==============================================================================
    class EqProcessor  : public Processor
    {
    public:
        explicit EqProcessor (const Idx& i) : idx (i) {}

        void prepare (double sampleRate, int maxBlockSize) override
        {
            sr = sampleRate;
            capacity = juce::jmax (64, maxBlockSize);

            for (auto* v : { &preL, &preR, &monoPre, &monoPost })
                v->assign ((size_t) capacity, 0.0f);

            for (auto& b : bands)
            {
                b.freq.prepare (sr, 0.02);
                b.gain.prepare (sr, 0.02);
                b.q.prepare (sr, 0.02);
                b.wet.prepare (sr, 0.02);
            }

            trackSmooth.prepare (sr, 0.03);
            compSmooth.prepare (sr, 0.08);
            tracker.prepare (sr);
            reset();
        }

        void reset() override
        {
            for (auto& b : bands)
            {
                for (auto& s : b.sections)
                    s.reset();

                b.listen.reset();
                b.detector.reset();
                b.follower.reset();
                b.detectorFreq = -1.0f;
                b.active = false;
                b.mode = -1;
            }

            tracker.reset();
            trackLog = trackTarget = 0.0f;
            trackSmooth.snap (0.0f);
            preEnergy = postEnergy = 0.0;
            compSmooth.snap (1.0f);
            needsSnap = true;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            for (int off = 0; off < n; off += capacity)
            {
                float* part[2] = { ch[0] + off, nc > 1 ? ch[1] + off : nullptr };
                processChunk (part, nc, juce::jmin (capacity, n - off), p);
            }
        }

    private:
        struct Band
        {
            std::array<Dsp::Biquad, 4> sections;
            Dsp::Biquad listen, detector;
            Mb::BandFollower follower;
            int numSections = 0, slope = -1, type = -1, mode = -1;
            Dsp::Smoother freq, gain, q, wet;
            float designedFreq = -1.0f, designedGain = -1000.0f, designedQ = -1.0f, detectorFreq = -1.0f, detectorQ = -1.0f;
            float dynGain = 0.0f;
            bool active = false;
        };

        void processChunk (float* const* ch, int nc, int n, const float* p) noexcept
        {
            float* L = ch[0];
            float* R = nc > 1 ? ch[1] : nullptr;

            for (int i = 0; i < n; ++i)
            {
                preL[(size_t) i] = L[i];
                preR[(size_t) i] = R != nullptr ? R[i] : L[i];
            }

            const int mode = idx.analyzer >= 0 ? juce::roundToInt (p[idx.analyzer]) : 0;
            const bool solo = idx.anySolo (p);
            const bool autoGain = idx.autoGain >= 0 && p[idx.autoGain] > 0.5f;
            const float ref = idx.trackRef >= 0 ? juce::jmax (20.0f, p[idx.trackRef]) : 220.0f;
            const float att = Dsp::timeCoef (sr, (idx.dynAtt >= 0 ? p[idx.dynAtt] : 10.0f) / 1000.0);
            const float rel = Dsp::timeCoef (sr, (idx.dynRel >= 0 ? p[idx.dynRel] : 150.0f) / 1000.0);
            bool anyTrack = false;

            for (int b = 0; b < numBands; ++b)
            {
                const auto v = idx.values (p, b);
                anyTrack = anyTrack || (v.on && v.track);
            }

            // M/S : les bandes Mid ne touchent que le milieu, les bandes Side que les côtés (stéréo : les deux)
            if (R != nullptr && ! solo)
                for (int i = 0; i < n; ++i)
                {
                    const float l = L[i], r = R[i];
                    L[i] = 0.5f * (l + r);
                    R[i] = 0.5f * (l - r);
                }

            float maxCut = 0.0f;

            for (int pos = 0; pos < n; pos += 16)
            {
                const int len = juce::jmin (16, n - pos);

                // La hauteur de la voix : la note chantée déplace les bandes suivies (tenue entre deux notes)
                if (anyTrack)
                {
                    for (int i = 0; i < len; ++i)
                        tracker.push (0.5f * (preL[(size_t) (pos + i)] + preR[(size_t) (pos + i)]));

                    if (const float f0 = tracker.getFrequency(); f0 > 0.0f)
                        trackTarget = juce::jlimit (-3.0f, 3.0f, std::log2 (f0 / ref));

                    trackLog = trackSmooth.advance (trackTarget, len);
                }
                else
                {
                    trackTarget = 0.0f;
                    trackLog = trackSmooth.advance (0.0f, len);
                }

                if (solo)
                {
                    soloBlock (L, R, pos, len, p);
                    continue;
                }

                for (int bi = 0; bi < numBands; ++bi)
                {
                    auto& b = bands[(size_t) bi];
                    const auto target = idx.values (p, bi);
                    const auto kind = bandInfos[bi].kind;
                    const float logF = std::log2 (juce::jmax (5.0f, target.freq)), logQ = std::log2 (juce::jmax (0.05f, target.q));
                    bool force = false;

                    if (needsSnap)
                    {
                        b.freq.snap (logF);
                        b.gain.snap (target.gain);
                        b.q.snap (logQ);
                        b.wet.snap (target.on ? 1.0f : 0.0f);
                        force = true;
                    }
                    else
                    {
                        b.freq.advance (logF, len);
                        b.gain.advance (target.gain, len);
                        b.q.advance (logQ, len);
                        b.wet.advance (target.on ? 1.0f : 0.0f, len);
                    }

                    if (target.slope != b.slope || target.type != b.type || target.mode != b.mode)
                    {
                        for (auto& s : b.sections)
                            s.reset();

                        b.slope = target.slope;
                        b.type = target.type;
                        b.mode = target.mode;
                        force = true;
                    }

                    BandValues v = target;
                    v.freq = juce::jlimit (10.0f, (float) (0.45 * sr), std::exp2 (b.freq.current + (target.track ? trackLog : 0.0f)));
                    v.q = std::exp2 (b.q.current);
                    v.gain = b.gain.current;

                    // Bande dynamique : elle ne bouge que quand sa fréquence dépasse le seuil (son qui arrive)
                    if (gainIndex (bi) >= 0)
                    {
                        if (target.on && target.dyn)
                        {
                            if (std::abs (v.freq - b.detectorFreq) > 0.003f * v.freq || std::abs (v.q - b.detectorQ) > 0.01f || force)
                            {
                                b.detector.c = detectorFilter (bi, sr, v);
                                b.detectorFreq = v.freq;
                                b.detectorQ = v.q;
                            }

                            const float detRel = Dsp::timeCoef (sr, juce::jlimit (0.002, 0.05, 1.5 / (double) juce::jmax (20.0f, v.freq * 0.5f)));

                            for (int i = 0; i < len; ++i)
                            {
                                const float dl = b.detector.process (preL[(size_t) (pos + i)], 0), dr = b.detector.process (preR[(size_t) (pos + i)], 1);
                                const float over = Mb::overKnee (b.follower.detect (juce::jmax (std::abs (dl), std::abs (dr)), detRel) - target.thr, 3.0f);
                                const float aim = target.range < 0.0f ? juce::jmax (target.range, -over * (2.0f / 3.0f))
                                                                      : juce::jmin (target.range, over * (2.0f / 3.0f));
                                b.dynGain = b.follower.smooth (aim, att, rel, target.range < 0.0f);
                            }
                        }
                        else if (b.dynGain != 0.0f)
                        {
                            b.dynGain = std::abs (b.dynGain) < 0.01f ? 0.0f : b.follower.smooth (0.0f, att, rel, false);
                            b.follower.env = 0.0f;
                        }

                        v.gain += b.dynGain;
                        maxCut = juce::jmax (maxCut, -b.dynGain);
                    }

                    const bool notch = kind == Kind::bell && target.type == 1;
                    const bool active = b.wet.current > 1.0e-4f
                                     && (hasSlope (kind) || notch || std::abs (v.gain) > 0.005f || std::abs (target.gain) > 0.005f || target.dyn);

                    if (! active)
                    {
                        b.active = false;
                        continue;
                    }

                    if (! b.active)
                    {
                        for (auto& s : b.sections)
                            s.reset();

                        b.active = true;
                        force = true;
                    }

                    if (force || std::abs (v.freq - b.designedFreq) > 1.0e-4f * v.freq || std::abs (v.gain - b.designedGain) > 1.0e-4f
                        || std::abs (v.q - b.designedQ) > 1.0e-4f * v.q)
                    {
                        Dsp::Coeffs c[4];
                        b.numSections = designBand (bi, sr, v, c);

                        for (int s = 0; s < b.numSections; ++s)
                            b.sections[(size_t) s].c = c[s];

                        b.designedFreq = v.freq;
                        b.designedGain = v.gain;
                        b.designedQ = v.q;
                    }

                    const float w = b.wet.current;

                    for (int c = 0; c < (R != nullptr ? 2 : 1); ++c)
                    {
                        // Mid : le milieu seulement ; Side : les côtés seulement (rien en mono)
                        if ((target.mode == 1 && c == 1) || (target.mode == 2 && (c == 0 || R == nullptr)))
                            continue;

                        float* d = (c == 0 ? L : R) + pos;

                        for (int i = 0; i < len; ++i)
                        {
                            float y = d[i];

                            for (int s = 0; s < b.numSections; ++s)
                                y = b.sections[(size_t) s].process (y, c);

                            d[i] = w >= 0.9999f ? y : d[i] + w * (y - d[i]);
                        }
                    }
                }

                needsSnap = false;

                // Niveau compensé : la sortie garde le volume de l'entrée (moyenne sur ~1 s)
                double ePre = 0.0, ePost = 0.0;

                for (int i = 0; i < len; ++i)
                {
                    const float a = preL[(size_t) (pos + i)], b2 = preR[(size_t) (pos + i)];
                    ePre += (double) a * a + (double) b2 * b2;
                    const float m = L[pos + i], s = R != nullptr ? R[pos + i] : 0.0f;
                    ePost += R != nullptr ? 2.0 * ((double) m * m + (double) s * s) : 2.0 * (double) m * m;
                }

                const double k = 1.0 - std::exp (-len / (sr * 1.0));
                preEnergy += (ePre / len - preEnergy) * k;
                postEnergy += (ePost / len - postEnergy) * k;

                if (autoGain)
                {
                    float aim = compSmooth.current;

                    if (preEnergy > 1.0e-10 && postEnergy > 1.0e-12)
                        aim = (float) juce::jlimit (0.125, 8.0, std::sqrt (preEnergy / postEnergy));

                    const float g0 = compSmooth.current, g1 = compSmooth.advance (aim, len);

                    for (int i = 0; i < len; ++i)
                    {
                        const float g = g0 + (g1 - g0) * (float) (i + 1) / (float) len;
                        L[pos + i] *= g;

                        if (R != nullptr)
                            R[pos + i] *= g;
                    }
                }
                else
                {
                    compSmooth.snap (1.0f);
                }
            }

            if (R != nullptr && ! solo)
                for (int i = 0; i < n; ++i)
                {
                    const float m = L[i], s = R[i];
                    L[i] = m + s;
                    R[i] = m - s;
                }

            // Ce que voit la fenêtre : gains dynamiques, hauteur suivie
            if (meters != nullptr)
            {
                for (int b = 0; b < numBands; ++b)
                    if (gainIndex (b) >= 0)
                        meters->values[gainIndex (b)].store (bands[(size_t) b].dynGain, std::memory_order_relaxed);

                meters->values[6].store (anyTrack ? tracker.getFrequency() : 0.0f, std::memory_order_relaxed);
                meters->values[7].store (trackLog, std::memory_order_relaxed);
                Meters::raise (meters->reduction, maxCut);
            }

            // L'analyseur : des paires (avant, après)
            if (analyzer != nullptr && mode != 0)
            {
                for (int i = 0; i < n; ++i)
                {
                    monoPre[(size_t) i] = 0.5f * (preL[(size_t) i] + preR[(size_t) i]);
                    monoPost[(size_t) i] = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                }

                const float* pair[2] = { monoPre.data(), monoPost.data() };
                analyzer->pushStereo (pair, 2, n);
            }
        }

        /** Écoute en solo : seulement ce que touchent les bandes écoutées. */
        void soloBlock (float* L, float* R, int pos, int len, const float* p) noexcept
        {
            for (int i = 0; i < len; ++i)
            {
                L[pos + i] = 0.0f;

                if (R != nullptr)
                    R[pos + i] = 0.0f;
            }

            for (int bi = 0; bi < numBands; ++bi)
            {
                auto v = idx.values (p, bi);

                if (! (v.on && v.solo))
                    continue;

                auto& b = bands[(size_t) bi];

                if (v.track)
                    v.freq = juce::jlimit (10.0f, (float) (0.45 * sr), v.freq * std::exp2 (trackLog));

                b.listen.c = listenFilter (bi, sr, v);

                for (int i = 0; i < len; ++i)
                {
                    L[pos + i] += b.listen.process (preL[(size_t) (pos + i)], 0);

                    if (R != nullptr)
                        R[pos + i] += b.listen.process (preR[(size_t) (pos + i)], 1);
                }
            }

            needsSnap = true;
        }

        const Idx idx;
        std::array<Band, numBands> bands;
        Eq::PitchTracker tracker;
        Dsp::Smoother trackSmooth, compSmooth;
        std::vector<float> preL, preR, monoPre, monoPost;
        double sr = 44100.0, preEnergy = 0.0, postEnergy = 0.0;
        float trackLog = 0.0f, trackTarget = 0.0f;
        int capacity = 512;
        bool needsSnap = true;
    };

    //==============================================================================
    /** Un petit bouton de l'écran (Match, Appliquer, Annuler). */
    class ScreenButton  : public juce::Component
    {
    public:
        explicit ScreenButton (juce::String t) : text (std::move (t)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

        std::function<void()> onClick;
        std::function<juce::Colour()> accent;
        juce::String text;

        static juce::Font font()    { return Theme::font (11.5f, true); }
        int neededWidth() const     { return juce::GlyphArrangement::getStringWidthInt (font(), text) + 16; }

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat().reduced (0.5f);
            const auto c = accent ? accent() : Theme::gold;
            g.setColour (juce::Colours::black.withAlpha (isMouseOver() ? 0.75f : 0.55f));
            g.fillRoundedRectangle (b, 4.0f);
            g.setColour (c.withAlpha (0.8f));
            g.drawRoundedRectangle (b, 4.0f, 1.0f);
            g.setFont (font());
            g.setColour (Theme::text);
            g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (getLocalBounds().contains (e.getPosition()) && onClick)
                onClick();
        }

        void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    };

    //==============================================================================
    /** L'écran de l'EQ Pro D 4 : la courbe, l'analyseur, la hauteur suivie, Match. */
    class EqProScreen  : public Eq::CurveScreen
    {
    public:
        EqProScreen (EditorHost& h, Eq::ScreenSpec s, const Idx& i) : CurveScreen (h, std::move (s)), idx (i)
        {
            for (auto* b : { &matchButton, &applyButton, &cancelButton })
            {
                b->accent = [this] { return colours().accent; };
                addChildComponent (*b);
            }

            matchButton.setVisible (true);
            matchButton.onClick = [this] { chooseReference(); };
            applyButton.onClick = [this] { applyProposal(); };
            cancelButton.onClick = [this] { cancelProposal(); };
        }

        ~EqProScreen() override
        {
            alive->store (false);
        }

        void resized() override
        {
            CurveScreen::resized();
            auto top = plot.toNearestInt().removeFromTop (22).withTrimmedRight (4);
            matchButton.setBounds (top.removeFromRight (matchButton.neededWidth()).withTrimmedTop (4));
            top.removeFromRight (6);
            cancelButton.setBounds (top.removeFromRight (cancelButton.neededWidth()).withTrimmedTop (4));
            top.removeFromRight (6);
            applyButton.setBounds (top.removeFromRight (applyButton.neededWidth()).withTrimmedTop (4));
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
            const int band = selectedBand ? selectedBand() : -1;

            if (c == 'm')       { chooseReference(); return true; }
            if (c == 'd' && juce::isPositiveAndBelow (band, numBands) && gainIndex (band) >= 0)     { toggle (pid (band, "Dyn")); return true; }
            if (c == 't' && juce::isPositiveAndBelow (band, numBands))                              { toggle (pid (band, "Track")); return true; }
            return false;
        }

        void tick() override
        {
            CurveScreen::tick();

            // Match : quand la référence et la piste sont prêtes, la proposition s'affiche (à valider)
            if (! reference.empty() && proposal.empty() && ! proposalRefused && track.getSeconds (sampleRate()) >= 3.0)
                makeProposal();

            applyButton.setVisible (! proposal.empty());
            cancelButton.setVisible (! proposal.empty());
        }

        bool action (const juce::String& a) override
        {
            if (a.startsWith ("matchReference:"))
            {
                analyseReference (juce::File (a.fromFirstOccurrenceOf (":", false, false)), false);
                return ! reference.empty();
            }

            if (a == "matchApply")      { applyProposal(); return true; }
            if (a == "matchCancel")     { cancelProposal(); return true; }

            if (a.startsWith ("resonance:"))
            {
                Eq::Peak p;
                p.freq = a.fromFirstOccurrenceOf (":", false, false).getFloatValue();
                p.resonance = true;
                resonanceClicked (p);
                return true;
            }

            if (a.startsWith ("dblEmpty:"))
            {
                juce::StringArray parts;
                parts.addTokens (a, ":", {});
                doubleClickEmpty (parts[1].getDoubleValue(), parts[2].getFloatValue());
                return true;
            }

            return CurveScreen::action (a);
        }

        juce::String state (const juce::String& what) override
        {
            if (what == "match")        return proposal.empty() ? (reference.empty() ? "aucune" : "reference") : "proposition";
            if (what == "trackSeconds") return juce::String (track.getSeconds (sampleRate()), 1);
            if (what == "pitch")        return juce::String (live[6], 1);

            if (what == "proposal")
            {
                juce::StringArray parts;

                for (auto& [id, v] : proposal)
                    parts.add (id + "=" + juce::String (v, 2));

                return parts.joinIntoString (";");
            }

            if (what.startsWith ("proposalResponse:"))
                return juce::String (proposalResponse (what.fromFirstOccurrenceOf (":", false, false).getDoubleValue()), 3);

            return CurveScreen::state (what);
        }

    protected:
        void paintOverlay (juce::Graphics& g) override
        {
            const auto& t = colours();

            // La note suivie
            std::vector<float> p;
            gather (p);
            bool tracking = false;

            for (int b = 0; b < numBands; ++b)
            {
                const auto v = idx.values (p.data(), b);
                tracking = tracking || (v.on && v.track);
            }

            juce::String line;

            if (tracking)
                line = live[6] > 0.0f ? "Voix suivie : "_fr + juce::String (juce::roundToInt (live[6])) + " Hz (" + Eq::noteName (live[6]) + ")"
                                      : juce::String ("Voix suivie : en attente d'une note"_fr);

            if (matchStatus.isNotEmpty())
                line = line.isEmpty() ? matchStatus : line + "   " + matchStatus;

            if (line.isNotEmpty())
            {
                auto f = Theme::font (11.0f, true);
                g.setFont (f);
                const float right = (float) (applyButton.isVisible() ? applyButton.getX() : matchButton.getX()) - 8.0f;
                const juce::Rectangle<float> r (plot.getX() + 4.0f, plot.getY() + 26.0f, juce::jmax (40.0f, right - plot.getX() - 4.0f), 16.0f);
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.fillRoundedRectangle (r.withWidth (juce::jmin (r.getWidth(), (float) juce::GlyphArrangement::getStringWidthInt (f, line) + 12.0f)), 4.0f);
                g.setColour (t.accent);
                g.drawFittedText (line, r.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            }

            // La proposition Match, en pointillés épais
            if (! proposal.empty())
            {
                juce::Path path;

                for (float x = plot.getX(); x <= plot.getRight(); x += 3.0f)
                {
                    const float y = yFor (proposalResponse (freqAt (x)));

                    if (x == plot.getX())   path.startNewSubPath (x, y);
                    else                    path.lineTo (x, y);
                }

                juce::Path dashed;
                const float dashes[] = { 8.0f, 5.0f };
                juce::PathStrokeType (2.2f).createDashedStroke (dashed, path, dashes, 2);
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                g.fillPath (dashed);
            }
        }

        void addNodeMenuItems (int node, juce::PopupMenu& m) override
        {
            const int b = spec.nodes[(size_t) node].band;
            const auto kind = bandInfos[b].kind;
            m.addSeparator();

            auto choiceMenu = [this, &m] (const juce::String& title, const juce::String& id)
            {
                if (auto* p = host.getParam (id))
                {
                    juce::PopupMenu sub;
                    auto& choices = p->getSpec().choices;

                    for (int c = 0; c < choices.size(); ++c)
                        sub.addItem (choices[c], true, juce::roundToInt (p->get()) == c, [this, id, c] { setParam (id, (float) c); if (changed) changed(); });

                    m.addSubMenu (title, sub);
                }
            };

            choiceMenu (hasSlope (kind) ? "Pente" : "Forme", pid (b, hasSlope (kind) ? "Slope" : "Type"));
            choiceMenu ("Stéréo / Mid / Side"_fr, pid (b, "Mode"));
            m.addItem ("Écouter la bande seule (touche S)"_fr, true, value (pid (b, "Solo")) > 0.5f, [this, b] { toggle (pid (b, "Solo")); });

            if (gainIndex (b) >= 0)
                m.addItem ("Bande dynamique (touche D)", true, value (pid (b, "Dyn")) > 0.5f, [this, b] { toggle (pid (b, "Dyn")); });

            m.addItem ("Suivre la voix (touche T)", true, value (pid (b, "Track")) > 0.5f, [this, b] { toggle (pid (b, "Track")); });
        }

        void doubleClickEmpty (double freq, float db) override
        {
            // Allume la bande éteinte la plus proche qui peut aller à cette fréquence, et la pose là
            std::vector<float> p;
            gather (p);
            int best = -1;
            double bestDistance = 1.0e9;

            for (int b = 0; b < numBands; ++b)
            {
                const auto v = idx.values (p.data(), b);

                if (v.on || freq < bandInfos[b].minFreq || freq > bandInfos[b].maxFreq)
                    continue;

                const double d = std::abs (std::log2 (freq / v.freq)) + (hasGain (bandInfos[b].kind) ? 0.0 : 2.0);

                if (d < bestDistance)
                {
                    best = b;
                    bestDistance = d;
                }
            }

            if (best < 0)
                return;

            std::vector<std::pair<juce::String, float>> values { { pid (best, "On"), 1.0f }, { pid (best, "Freq"), (float) freq } };

            if (hasGain (bandInfos[best].kind))
                values.push_back ({ pid (best, "Gain"), juce::jlimit (-18.0f, 18.0f, db) });

            apply (values, "EQ Pro D 4 : bande ajoutée"_fr);

            if (selectBand)
                selectBand (best);
        }

        void resonanceClicked (const Eq::Peak& peak) override
        {
            // Une cloche étroite qui baisse cette fréquence : la plus proche des 4 cloches (une éteinte d'abord)
            std::vector<float> p;
            gather (p);
            int best = -1;
            double bestScore = 1.0e9;

            for (int b = 2; b <= 5; ++b)
            {
                const auto v = idx.values (p.data(), b);

                if (peak.freq < bandInfos[b].minFreq || peak.freq > bandInfos[b].maxFreq)
                    continue;

                const double score = std::abs (std::log2 (peak.freq / v.freq)) + (v.on && std::abs (v.gain) > 0.05f ? 4.0 : 0.0);

                if (score < bestScore)
                {
                    best = b;
                    bestScore = score;
                }
            }

            if (best < 0)
                return;

            apply ({ { pid (best, "On"), 1.0f }, { pid (best, "Type"), 0.0f }, { pid (best, "Freq"), peak.freq },
                     { pid (best, "Gain"), -4.0f }, { pid (best, "Q"), 4.0f } }, "EQ Pro D 4 : fréquence qui ressort baissée"_fr);

            if (selectBand)
                selectBand (best);
        }

        void receivedBefore (const float* mono, int n) override
        {
            // Match écoute la piste : seulement quand il y a du son (pas les silences)
            double e = 0.0;

            for (int i = 0; i < n; ++i)
                e += (double) mono[i] * mono[i];

            if (n > 0 && e / n > 1.0e-7)
                track.add (mono, n);
        }

    private:
        double sampleRate() const   { return juce::jmax (8000.0, host.getSampleRate()); }

        void toggle (const juce::String& id)
        {
            setParam (id, value (id) > 0.5f ? 0.0f : 1.0f);

            if (changed)
                changed();
        }

        /** Plusieurs réglages d'un coup : un seul pas d'Annuler. */
        void apply (const std::vector<std::pair<juce::String, float>>& values, const juce::String& undoName)
        {
            if (auto* plugin = dynamic_cast<NativePlugin*> (&host))
            {
                juce::StringArray parts;

                for (auto& [id, v] : values)
                    parts.add (id + "=" + juce::String (v, 6));

                plugin->restoreState (parts.joinIntoString (";"), undoName);
            }
            else
            {
                for (auto& [id, v] : values)
                    setParam (id, v);
            }

            if (changed)
                changed();
        }

        void chooseReference()
        {
            chooser = std::make_unique<juce::FileChooser> ("Match : choisis la voix ou le titre de référence"_fr, juce::File(),
                                                           "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
            juce::Component::SafePointer<EqProScreen> sp (this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [sp] (const juce::FileChooser& fc)
            {
                if (sp != nullptr && fc.getResult().existsAsFile())
                    sp->analyseReference (fc.getResult(), true);
            });
        }

        /** Le spectre moyen de la référence (jusqu'à 10 minutes), en tâche de fond ou tout de suite (tests). */
        void analyseReference (const juce::File& file, bool background)
        {
            proposal.clear();
            proposalRefused = false;
            matchStatus = "Match : analyse de « "_fr + file.getFileNameWithoutExtension() + " »..."_fr;

            auto work = [file]() -> std::vector<float>
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

                if (reader == nullptr)
                    return {};

                Eq::SpectrumAverage avg;
                const int chunk = 32768;
                juce::AudioBuffer<float> buf ((int) juce::jmax (1u, reader->numChannels), chunk);
                std::vector<float> mono ((size_t) chunk);
                const juce::int64 total = juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 600.0));

                for (juce::int64 pos = 0; pos < total; pos += chunk)
                {
                    const int len = (int) juce::jmin ((juce::int64) chunk, total - pos);
                    reader->read (&buf, 0, len, pos, true, true);

                    for (int i = 0; i < len; ++i)
                    {
                        float s = 0.0f;

                        for (int c = 0; c < buf.getNumChannels(); ++c)
                            s += buf.getSample (c, i);

                        mono[(size_t) i] = s / (float) buf.getNumChannels();
                    }

                    avg.add (mono.data(), len);
                }

                return avg.gridDb (reader->sampleRate);
            };

            if (! background)
            {
                reference = work();
                matchStatus = reference.empty() ? juce::String ("Match : fichier illisible"_fr) : juce::String ("Match : référence prête"_fr);
                return;
            }

            juce::Component::SafePointer<EqProScreen> sp (this);
            auto flag = alive;
            juce::Thread::launch ([work, sp, flag]
            {
                auto grid = work();

                juce::MessageManager::callAsync ([sp, flag, grid]
                {
                    if (! flag->load() || sp == nullptr)
                        return;

                    sp->reference = grid;
                    sp->matchStatus = grid.empty() ? juce::String ("Match : fichier illisible"_fr)
                                                   : sp->track.getSeconds (sp->sampleRate()) < 3.0
                                                        ? juce::String ("Match : lance la lecture de ta piste quelques secondes"_fr)
                                                        : juce::String();
                    sp->repaint();
                });
            });
        }

        void makeProposal()
        {
            proposal = Eq::proposeMatch (track.gridDb (sampleRate()), reference);
            matchStatus = proposal.empty() ? juce::String ("Match : rien à proposer"_fr) : juce::String ("Match : proposition en pointillés, à valider"_fr);
            resized();
        }

        void applyProposal()
        {
            if (proposal.empty())
                return;

            apply (proposal, "EQ Pro D 4 : Match"_fr);
            proposal.clear();
            proposalRefused = true;
            matchStatus = "Match : appliqué (Cmd+Z pour revenir)"_fr;
        }

        void cancelProposal()
        {
            proposal.clear();
            proposalRefused = true;
            matchStatus = {};
        }

        float proposalResponse (double f) const
        {
            std::vector<float> p;
            gather (p);
            auto& d = host.getDescriptor();

            for (auto& [id, v] : proposal)
                if (const int i = d.indexOf (id); i >= 0)
                    p[(size_t) i] = v;

            return idx.response (p.data(), nullptr, f);
        }

        const Idx idx;
        ScreenButton matchButton { "Match" }, applyButton { "Appliquer" }, cancelButton { "Annuler" };
        std::unique_ptr<juce::FileChooser> chooser;
        Eq::SpectrumAverage track;
        std::vector<float> reference;
        std::vector<std::pair<juce::String, float>> proposal;
        bool proposalRefused = false;
        juce::String matchStatus;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    };

    Preset preset (const char* category, const char* name, std::vector<std::pair<juce::String, float>> values)
    {
        return { name, std::move (values), category };
    }
}

//==============================================================================
namespace Eq
{
    /** Match : la courbe qui rapproche le spectre de la piste de celui de la référence. Le volume ne compte pas
        (les deux spectres sont alignés sur 150 Hz - 6 kHz), la différence est lissée au tiers d'octave et
        approchée par les bandes de l'EQ Pro D 4 : un plateau grave, un plateau aigu, et jusqu'à 4 cloches posées
        là où l'écart est le plus grand ; les gains sont ajustés ensemble (moindres carrés). */
    std::vector<std::pair<juce::String, float>> proposeMatch (const std::vector<float>& current, const std::vector<float>& ref)
    {
        if ((int) current.size() != gridSize || (int) ref.size() != gridSize)
            return {};

        std::vector<float> diff ((size_t) gridSize, 0.0f);
        std::vector<int> used;

        for (int g = 0; g < gridSize; ++g)
        {
            const double f = gridFreq (g);
            const bool valid = f >= 30.0 && f <= 16000.0 && current[(size_t) g] > -120.0f && ref[(size_t) g] > -120.0f;
            diff[(size_t) g] = valid ? ref[(size_t) g] - current[(size_t) g] : 0.0f;

            if (valid)
                used.push_back (g);
        }

        if (used.size() < 40)
            return {};

        diff = smoothGrid (diff, 1.0 / 3.0);
        double mean = 0.0;
        int count = 0;

        for (int g : used)
            if (gridFreq (g) >= 150.0 && gridFreq (g) <= 6000.0)
            {
                mean += diff[(size_t) g];
                ++count;
            }

        mean /= juce::jmax (1, count);

        for (auto& v : diff)
            v = juce::jlimit (-12.0f, 12.0f, (float) (v - mean));

        // Les bandes : plateau grave (120 Hz), 4 cloches, plateau aigu (9 kHz)
        struct Fit { int band; float freq, q; };
        std::vector<Fit> fits { { 1, 120.0f, 0.71f }, { 6, 9000.0f, 0.71f } };

        auto model = [&] (const std::vector<Fit>& fs, const std::vector<double>& gains, int g)
        {
            double db = 0.0;

            for (size_t k = 0; k < fs.size(); ++k)
            {
                BandValues v;
                v.on = true;
                v.freq = fs[k].freq;
                v.q = fs[k].q;
                v.gain = (float) gains[k];
                Dsp::Coeffs c[4];
                const int n = designBand (fs[k].band, displaySampleRate, v, c);

                for (int s = 0; s < n; ++s)
                    db += dbAt (c[s], gridFreq (g));
            }

            return db;
        };

        auto fitGains = [&] (const std::vector<Fit>& fs)
        {
            std::vector<double> gains (fs.size(), 0.0);

            for (int iter = 0; iter < 6; ++iter)
            {
                const size_t m = fs.size();
                std::vector<std::vector<double>> a (m, std::vector<double> (m, 0.0));
                std::vector<double> b (m, 0.0), dx;

                for (int g : used)
                {
                    const double base = model (fs, gains, g), r = diff[(size_t) g] - base;
                    std::vector<double> j (m);

                    for (size_t k = 0; k < m; ++k)
                    {
                        auto g2 = gains;
                        g2[k] += 1.0;
                        j[k] = model (fs, g2, g) - base;
                    }

                    for (size_t r1 = 0; r1 < m; ++r1)
                    {
                        b[r1] += j[r1] * r;

                        for (size_t c1 = 0; c1 < m; ++c1)
                            a[r1][c1] += j[r1] * j[c1];
                    }
                }

                for (size_t k = 0; k < m; ++k)
                    a[k][k] += 0.05 * (double) used.size() / 24.0;    // un peu de retenue : pas de gains extrêmes

                if (! solve (a, b, dx))
                    break;

                for (size_t k = 0; k < m; ++k)
                    gains[k] = juce::jlimit (-12.0, 12.0, gains[k] + dx[k]);
            }

            return gains;
        };

        auto gains = fitGains (fits);

        // Les cloches : là où l'écart restant est le plus grand (au moins 2/3 d'octave entre elles)
        std::vector<float> rest ((size_t) gridSize, 0.0f);

        for (int g : used)
            rest[(size_t) g] = diff[(size_t) g] - (float) model (fits, gains, g);

        std::vector<float> centres;

        for (int k = 0; k < 4; ++k)
        {
            int best = -1;
            float bestValue = 0.75f;

            for (int g : used)
            {
                const double f = gridFreq (g);
                bool near = false;

                for (auto c : centres)
                    near = near || std::abs (std::log2 (f / c)) < 2.0 / 3.0;

                if (f >= 150.0 && f <= 10000.0 && ! near && std::abs (rest[(size_t) g]) > bestValue)
                {
                    best = g;
                    bestValue = std::abs (rest[(size_t) g]);
                }
            }

            if (best < 0)
                break;

            centres.push_back ((float) gridFreq (best));
        }

        std::sort (centres.begin(), centres.end());
        const int bellBands[4] = { 2, 3, 4, 5 };

        for (size_t k = 0; k < centres.size(); ++k)
        {
            const int b = bellBands[k + (centres.size() < 4 && centres[k] > 2500.0f ? 4 - centres.size() : 0)];
            fits.push_back ({ b, juce::jlimit (bandInfos[b].minFreq, bandInfos[b].maxFreq, centres[k]), 1.0f });
        }

        gains = fitGains (fits);

        std::vector<std::pair<juce::String, float>> out;

        for (int b = 1; b <= 6; ++b)
        {
            bool found = false;

            for (size_t k = 0; k < fits.size(); ++k)
                if (fits[k].band == b)
                {
                    found = true;
                    out.push_back ({ pid (b, "On"), 1.0f });
                    out.push_back ({ pid (b, "Type"), 0.0f });
                    out.push_back ({ pid (b, "Freq"), fits[k].freq });
                    out.push_back ({ pid (b, "Gain"), (float) std::round (gains[k] * 10.0) / 10.0f });
                    out.push_back ({ pid (b, "Q"), fits[k].q });
                    out.push_back ({ pid (b, "Dyn"), 0.0f });
                    out.push_back ({ pid (b, "Track"), 0.0f });
                }

            if (! found)
                out.push_back ({ pid (b, "Gain"), 0.0f });
        }

        return out;
    }
}

//==============================================================================
const Descriptor& eqDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartEq";
        d.name = "EQ Pro D 4";
        d.shortName = "EQ Pro D 4";
        d.menuHint = "égaliseur moderne : analyseur, bandes dynamiques, suivi de la voix, Match"_fr;
        d.category = "EQ";
        d.tagline = "8 bandes : glisse les poignées, molette = largeur, double-clic = allumer, clic droit = forme, Mid / Side, "
                    "dynamique, suivi de la voix. Match : rapprocher le son d'une référence."_fr;

        const juce::StringArray slopes { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };

        for (int b = 0; b < numBands; ++b)
        {
            const auto& info = bandInfos[b];
            const auto name = bandNameOf (b);
            const bool defaultOn = info.kind != Kind::highPass && info.kind != Kind::lowPass;

            // Les réglages d'origine (mêmes identifiants : les anciens projets les retrouvent)
            d.params.push_back (toggle (pid (b, "On"), name + " : allumée"_fr, "BANDE", defaultOn));

            if (info.kind == Kind::low || info.kind == Kind::high)
                d.params.push_back (choice (pid (b, "Type"), name + " : forme", "FORME", { "Plateau", "Cloche" }, 0));

            if (hasSlope (info.kind))
                d.params.push_back (choice (pid (b, "Slope"), name + " : pente", "PENTE", slopes, info.kind == Kind::highPass ? 3 : 1));

            d.params.push_back (hz (pid (b, "Freq"), name + " : fréquence"_fr, "FRÉQUENCE"_fr, info.minFreq, info.maxFreq, info.defFreq));

            if (hasGain (info.kind))
            {
                d.params.push_back (db (pid (b, "Gain"), name + " : gain", "GAIN", -18.0f, 18.0f, 0.0f));
                auto q = info.kind != Kind::bell ? plain (pid (b, "Q"), name + " : largeur (Q)", "Q", 0.3f, 4.0f, 0.71f, 2, 1.0f)
                                                 : plain (pid (b, "Q"), name + " : largeur (Q)", "Q", 0.1f, 18.0f, 1.0f, 2, 1.5f);
                d.params.push_back (q);
            }

            // Phase 8 : forme des cloches, Stéréo / Mid / Side, solo, suivi de la voix, dynamique
            if (info.kind == Kind::bell)
                d.params.push_back (choice (pid (b, "Type"), name + " : forme", "FORME", { "Cloche", "Encoche", "Inclinaison" }, 0));

            d.params.push_back (choice (pid (b, "Mode"), name + " : stéréo, milieu (Mid) ou côtés (Side)"_fr, "PLACE", { "Stéréo"_fr, "Mid", "Side" }, 0));
            d.params.push_back (toggle (pid (b, "Solo"), name + " : écouter la bande seule"_fr, "SOLO", false));
            d.params.push_back (toggle (pid (b, "Track"), name + " : suivre la hauteur de la voix", "SUIT LA VOIX", false));

            if (hasGain (info.kind))
            {
                d.params.push_back (toggle (pid (b, "Dyn"), name + " : bande dynamique", "DYNAMIQUE", false));
                d.params.push_back (db (pid (b, "Thr"), name + " : seuil (dynamique)", "SEUIL", -60.0f, 0.0f, -24.0f));
                d.params.push_back (db (pid (b, "Range"), name + " : plage (- baisse, + monte)", "PLAGE", -18.0f, 18.0f, -6.0f));
            }
        }

        auto analyzer = choice ("analyzer", "Analyseur de spectre", "ANALYSEUR", { "Arrêt"_fr, "Après"_fr, "Avant", "Avant + après"_fr }, 3);
        analyzer.instant = true;
        d.params.push_back (analyzer);
        d.params.push_back (hz ("trackRef", "Suivi de la voix : note de référence (les bandes sont réglées pour elle)"_fr, "NOTE DE RÉF."_fr,
                                55.0f, 880.0f, 220.0f, 220.0f));
        d.params.push_back (ms ("dynAtt", "Bandes dynamiques : attaque", "ATTAQUE", 0.5f, 200.0f, 10.0f, 15.0f));
        d.params.push_back (ms ("dynRel", "Bandes dynamiques : relâchement"_fr, "RELÂCHEMENT"_fr, 5.0f, 2000.0f, 150.0f, 150.0f, 0));
        d.params.push_back (toggle ("autoGain", "Niveau compensé (A/B au même volume)"_fr, "NIVEAU COMPENSÉ"_fr, false));
        d.params.push_back (Dyn::themeParam (0));

        // Une page par bande (ligne 1), sa dynamique et les réglages communs (ligne 2)
        for (int b = 0; b < numBands; ++b)
        {
            const auto kind = bandInfos[b].kind;
            Section s { bandNameOf (b).toUpperCase().replace ("é"_fr, "É"_fr), { pid (b, "On") } };

            if (hasSlope (kind))
                s.ids.add (pid (b, "Slope"));
            else
                s.ids.add (pid (b, "Type"));

            s.ids.add (pid (b, "Freq"));

            if (hasGain (kind))
            {
                s.ids.add (pid (b, "Gain"));
                s.ids.add (pid (b, "Q"));
            }

            s.ids.addArray ({ pid (b, "Mode"), pid (b, "Solo"), pid (b, "Track") });
            d.sections.push_back (s);

            if (hasGain (kind))
                d.sections.push_back ({ "DYNAMIQUE " + juce::String (b), { pid (b, "Dyn"), pid (b, "Thr"), pid (b, "Range") } });
        }

        // Le titre de la dynamique d'une bande : « DYNAMIQUE » (le chiffre ne sert qu'à les distinguer ici)
        for (auto& s : d.sections)
            if (s.title.startsWith ("DYNAMIQUE "))
                s.title = "DYNAMIQUE";

        d.sections.push_back ({ "ANALYSEUR", { "analyzer" } });
        d.sections.push_back ({ "VOIX", { "trackRef" } });
        d.sections.push_back ({ "TEMPS", { "dynAtt", "dynRel" } });
        d.sections.push_back ({ "NIVEAU", { "autoGain" } });

        d.presets = {
            preset ("Vocals", "Vocal Clean Low End", { { "hpOn", 1 }, { "hpFreq", 80 }, { "hpSlope", 3 }, { "lmGain", -3 }, { "lmFreq", 300 }, { "lmQ", 1.2f } }),
            preset ("Vocals", "Vocal Presence and Air", { { "hpOn", 1 }, { "hpFreq", 90 }, { "hmFreq", 3000 }, { "hmGain", 2.5f }, { "hmQ", 1.0f },
                                                          { "highFreq", 12000 }, { "highGain", 2.0f } }),
            preset ("Vocals", "Vocal Less Nasal", { { "hpOn", 1 }, { "hpFreq", 80 }, { "mFreq", 1000 }, { "mGain", -3 }, { "mQ", 2.0f } }),
            preset ("Vocals", "Vocal Soft Kizomba", { { "hpOn", 1 }, { "hpFreq", 70 }, { "lmFreq", 250 }, { "lmGain", 1 }, { "lmQ", 0.8f },
                                                      { "prFreq", 5000 }, { "prGain", -1.5f }, { "highFreq", 10000 }, { "highGain", 1.5f } }),
            preset ("Vocals", "Vocal Harshness Tamer", { { "hpOn", 1 }, { "hpFreq", 90 }, { "prFreq", 3500 }, { "prQ", 2.5f }, { "prGain", 0 },
                                                         { "prDyn", 1 }, { "prThr", -32 }, { "prRange", -6 }, { "dynAtt", 3 }, { "dynRel", 80 } }),
            preset ("Vocals", "Vocal Follow Harsh Harmonic", { { "hpOn", 1 }, { "hpFreq", 90 }, { "hmFreq", 2200 }, { "hmGain", -4 }, { "hmQ", 6 },
                                                               { "hmTrack", 1 }, { "trackRef", 220 } }),
            preset ("Vocals", "Vocal Telephone", { { "hpOn", 1 }, { "hpFreq", 400 }, { "lpOn", 1 }, { "lpFreq", 3500 }, { "lpSlope", 3 }, { "mFreq", 1500 },
                                                   { "mGain", 4 }, { "mQ", 1.0f } }),
            preset ("Drums", "Kick Punch and Click", { { "hpOn", 1 }, { "hpFreq", 30 }, { "hpSlope", 1 }, { "lowFreq", 60 }, { "lowGain", 3 },
                                                       { "lmFreq", 350 }, { "lmGain", -4 }, { "lmQ", 1.5f }, { "hmFreq", 4000 }, { "hmGain", 3 } }),
            preset ("Drums", "Snare Body and Crack", { { "hpOn", 1 }, { "hpFreq", 80 }, { "lmFreq", 200 }, { "lmGain", 2 }, { "mFreq", 900 },
                                                       { "mGain", -2.5f }, { "mQ", 3 }, { "prFreq", 5000 }, { "prGain", 3 } }),
            preset ("Bass", "Bass Clarity", { { "hpOn", 1 }, { "hpFreq", 35 }, { "hpSlope", 3 }, { "lmFreq", 250 }, { "lmGain", -3 }, { "lmQ", 1.2f },
                                              { "hmFreq", 900 }, { "hmGain", 2 }, { "lpOn", 1 }, { "lpFreq", 9000 }, { "lpSlope", 1 } }),
            preset ("Guitars", "Acoustic Guitar Sparkle", { { "hpOn", 1 }, { "hpFreq", 90 }, { "lmFreq", 220 }, { "lmGain", -3 }, { "highFreq", 9000 },
                                                            { "highGain", 3 } }),
            preset ("Keys", "Piano Warm Clarity", { { "hpOn", 1 }, { "hpFreq", 50 }, { "lmFreq", 400 }, { "lmGain", -2 }, { "prFreq", 5000 }, { "prGain", 1.5f } }),
            preset ("Mix Bus", "Beat Room for Vocals", { { "hpOn", 1 }, { "hpFreq", 30 }, { "hpSlope", 1 }, { "hmFreq", 2500 }, { "hmGain", -3 },
                                                         { "hmQ", 1.4f }, { "hmMode", 1 } }),
            preset ("Mix Bus", "Bus Air and Clarity", { { "lowFreq", 100 }, { "lowGain", 1 }, { "highFreq", 12000 }, { "highGain", 2 } }),
            preset ("Mastering", "Master Gentle Tilt", { { "mType", 2 }, { "mFreq", 900 }, { "mGain", 1.5f }, { "autoGain", 1 }, { "theme", 3 } }),
            preset ("Mastering", "Master Low End Control", { { "hpOn", 1 }, { "hpFreq", 25 }, { "hpSlope", 3 }, { "lowFreq", 90 }, { "lowGain", 0 },
                                                             { "lowDyn", 1 }, { "lowThr", -18 }, { "lowRange", -4 }, { "theme", 3 } }),
            preset ("Creative", "Wide Side Air", { { "highFreq", 8000 }, { "highGain", 4 }, { "highMode", 2 }, { "lowFreq", 150 }, { "lowGain", 0 },
                                                   { "hpOn", 1 }, { "hpFreq", 120 }, { "hpMode", 2 }, { "theme", 8 } }),
            preset ("Creative", "Lo-Fi Radio Band", { { "hpOn", 1 }, { "hpFreq", 500 }, { "hpSlope", 5 }, { "lpOn", 1 }, { "lpFreq", 3000 },
                                                      { "lpSlope", 5 }, { "mFreq", 1200 }, { "mGain", 6 }, { "theme", 8 } }),
        };

        const Idx idx (d);
        d.createProcessor = [idx] { return std::make_unique<EqProcessor> (idx); };
        d.analyzerCapacity = 1 << 16;

        Rack::Info info;
        info.kind = Rack::Kind::equalizer;
        info.width = 1100;
        info.height = 700;
        info.help = "EQ Pro D 4 : 8 bandes (coupe-bas, grave, 4 cloches, aigu, coupe-haut).\n\n"
                    "Écran : glisser une poignée = fréquence et gain (Maj = fin) ; molette = largeur (Q) ; double-clic sur une "
                    "poignée = allumer / éteindre ; double-clic ailleurs = allumer une bande à cet endroit ; clic droit = forme, "
                    "Stéréo / Mid / Side, solo, dynamique, suivi de la voix. Clic sur une fréquence rouge (« ! », elle ressort "
                    "trop) = une cloche étroite la baisse.\n\n"
                    "Analyseur : gris = le son avant l'EQ, couleur = après. Les fréquences dominantes sont notées.\n"
                    "Bande dynamique : elle ne bouge que quand sa fréquence passe le SEUIL (jusqu'à la PLAGE).\n"
                    "Suit la voix : la bande se déplace avec la note chantée ; NOTE DE RÉF. = la note pour laquelle elle est réglée.\n"
                    "Match (touche M) : joue ta piste quelques secondes, choisis une voix ou un titre de référence : la courbe "
                    "proposée s'affiche en pointillés, Appliquer ou Annuler.\n"
                    "NIVEAU COMPENSÉ : la sortie garde le volume de l'entrée (A/B et contournement au même niveau).\n\n"
                    "Touches : [ et ] = bande, S = solo, X = allumer / éteindre, D = dynamique, T = suivre la voix, M = Match."_fr;

        info.bands.count = numBands;
        info.bands.name = [] (int b) { return bandNameOf (b); };
        info.bands.bandOf = [] (const juce::String& id) -> int
        {
            for (int b = 0; b < numBands; ++b)
            {
                const juce::String prefix (bandInfos[b].prefix);

                if (id.startsWith (prefix) && id.length() > prefix.length() && juce::CharacterFunctions::isUpperCase (id[prefix.length()]))
                    return b;
            }

            return -1;
        };
        info.bands.idFor = [] (int b, const juce::String& suffix) { return pid (juce::jlimit (0, numBands - 1, b), suffix.toRawUTF8()); };
        info.bands.secondRow = [] (const juce::String& id) { return id.endsWith ("Dyn") || id.endsWith ("Thr") || id.endsWith ("Range"); };
        info.bands.soloSuffix = "Solo";
        info.bands.bypassSuffix = "On";
        info.bands.gainSuffix = "Gain";
        info.bands.thresholdSuffix = "Thr";

        info.screen = [idx] (EditorHost& h) -> std::unique_ptr<Rack::Screen>
        {
            Eq::ScreenSpec s;
            s.rangeDb = 18.0f;
            s.spectrum = true;
            s.analyzerId = "analyzer";
            s.response = [idx] (const float* p, const float* live, double f) { return idx.response (p, live, f); };
            s.moves = [idx] (const float* p) { return idx.moves (p); };

            for (int b = 0; b < numBands; ++b)
            {
                Eq::Node n;
                n.label = juce::String (b + 1);
                n.freqId = pid (b, "Freq");
                n.gainId = hasGain (bandInfos[b].kind) ? pid (b, "Gain") : juce::String();
                n.qId = hasGain (bandInfos[b].kind) ? pid (b, "Q") : juce::String();
                n.onId = pid (b, "On");
                n.band = b;
                n.colour = juce::Colour (bandInfos[b].colour);
                s.nodes.push_back (n);
            }

            return std::make_unique<EqProScreen> (h, std::move (s), idx);
        };

        Rack::attach (d, info);
        d.analyzerCapacity = 1 << 16;
        return d;
    }();

    return d;
}

} // namespace Fx
