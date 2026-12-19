// =============================================================================
//  La couleur et la stéréo (V6, étape 3) : DOC ART Saturation (et exciter),
//  DOC ART Stéréo (largeur par bande, graves en mono, analyse de phase)
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDsp.h"
#include "Fx/FxUi.h"
#include <juce_dsp/juce_dsp.h>

namespace Fx
{

namespace
{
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
    // Saturation
    //==============================================================================
    /** Les 4 caractères : bande (doux, symétrique), lampe (asymétrique : harmoniques paires), transistor (plus dur), doux (arctangente). */
    inline float shape (int type, float x) noexcept
    {
        switch (type)
        {
            case 1:  return std::tanh (x + 0.25f) - 0.24491866f;                            // lampe (tanh (0,25) retiré : pas de continu)
            case 2:  return x / std::pow (1.0f + std::pow (std::abs (x), 2.5f), 0.4f);       // transistor
            case 3:  return 0.63661977f * std::atan (1.5707963f * x);                        // doux
            default: return std::tanh (x);                                                   // bande
        }
    }

    /** La part ajoutée par l'exciter : inchangée jusqu'à 1 (0 dBFS), puis arrondie en douceur vers 2 (+6 dBFS), jamais
        au-delà. Avec beaucoup de saturation, sans volume constant, elle pouvait dépasser +24 dBFS. */
    inline float limitExciter (float e) noexcept
    {
        const float a = std::abs (e);

        if (a <= 1.0f)
            return e;

        const float y = 1.0f + std::tanh (a - 1.0f);
        return e < 0.0f ? -y : y;
    }

    /** Le gain qui garde le même volume (pour un sinus à -18 dBFS) : calculé quand le réglage change. */
    float compensationFor (int type, float driveGain)
    {
        constexpr int points = 64;
        const float amp = juce::Decibels::decibelsToGain (-18.0f) * 1.41421356f;
        double inPower = 0.0, outPower = 0.0;

        for (int i = 0; i < points; ++i)
        {
            const float x = amp * (float) std::sin (juce::MathConstants<double>::twoPi * i / points);
            const float y = shape (type, x * driveGain);
            inPower += x * x;
            outPower += y * y;
        }

        return outPower > 1.0e-12 ? (float) std::sqrt (inPower / outPower) : 1.0f;
    }

    class SaturationProcessor  : public Processor
    {
    public:
        explicit SaturationProcessor (const Descriptor& d)
        {
            Index i (d);
            drv = i ("drive"); typ = i ("type"); exc = i ("exciter"); exf = i ("exciterFreq"); ton = i ("tone");
            agc = i ("autoGain"); mx = i ("mix");
        }

        void prepare (double sampleRate, int maxBlock) override
        {
            sr = sampleRate;
            oversampling = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
            oversampling->initProcessing ((size_t) maxBlock);
            latency = (int) std::round (oversampling->getLatencyInSamples());
            dryL.prepare (latency + 8);
            dryR.prepare (latency + 8);
            reset();
        }

        void reset() override
        {
            if (oversampling != nullptr)
                oversampling->reset();

            dryL.reset();
            dryR.reset();
            exciterHp.reset();
            exciterPost.reset();
            toneL.reset();
            toneR.reset();
            designedFreq = designedTone = -1000.0f;
            lastType = -1;
            lastDrive = -1000.0f;
        }

        int getLatencySamples() const override      { return latency; }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const int type = juce::jlimit (0, 3, juce::roundToInt (p[typ]));
            const float driveGain = dbToGain (p[drv]);

            if (type != lastType || p[drv] != lastDrive)
            {
                compensation = compensationFor (type, driveGain);
                lastType = type;
                lastDrive = p[drv];
            }

            const double osRate = sr * 4.0;

            if (p[exf] != designedFreq)
            {
                exciterHp.c = Dsp::highPass (osRate, p[exf], 0.7071);
                exciterPost.c = Dsp::highPass (osRate, p[exf], 0.7071);
                designedFreq = p[exf];
            }

            if (p[ton] != designedTone)
            {
                toneL.c = toneR.c = Dsp::shelf (sr, 3000.0, 0.7071, p[ton], true);
                designedTone = p[ton];
            }

            const float excite = p[exc] / 100.0f;
            const float outGain = p[agc] > 0.5f ? compensation : 1.0f;
            const float mix = p[mx] / 100.0f;

            // Le son sec, retardé comme le son traité (pour le mélange)
            float dryBuffer[2][512];
            const bool useDry = mix < 0.999f;

            for (int pos = 0; pos < n; pos += 512)
            {
                const int len = juce::jmin (512, n - pos);
                float* block[2] = { ch[0] + pos, nc > 1 ? ch[1] + pos : nullptr };

                if (useDry)
                {
                    for (int i = 0; i < len; ++i)
                    {
                        dryL.push (block[0][i]);
                        dryBuffer[0][i] = latency > 0 ? dryL.at (latency) : block[0][i];

                        if (nc > 1)
                        {
                            dryR.push (block[1][i]);
                            dryBuffer[1][i] = latency > 0 ? dryR.at (latency) : block[1][i];
                        }
                    }
                }

                juce::dsp::AudioBlock<float> audio (block, (size_t) nc, (size_t) len);
                auto up = oversampling->processSamplesUp (audio);

                for (size_t c = 0; c < up.getNumChannels(); ++c)
                {
                    float* d = up.getChannelPointer (c);

                    for (size_t i = 0; i < up.getNumSamples(); ++i)
                    {
                        const float x = d[i];
                        float y = shape (type, x * driveGain);

                        if (excite > 0.0f)
                        {
                            // L'exciter : les aigus seuls sont saturés, et seules les harmoniques créées sont ajoutées
                            const float high = exciterHp.process (x, (int) c);
                            const float harm = exciterPost.process (std::tanh (high * 4.0f) * 0.25f - high * 0.25f, (int) c);
                            y += limitExciter (excite * 4.0f * harm * driveGain);
                        }

                        d[i] = y * outGain;
                    }
                }

                oversampling->processSamplesDown (audio);

                for (int c = 0; c < nc; ++c)
                {
                    auto& tone = c == 0 ? toneL : toneR;

                    for (int i = 0; i < len; ++i)
                    {
                        float y = block[c][i];

                        if (std::abs (p[ton]) > 0.01f)
                            y = tone.process (y, 0);

                        block[c][i] = useDry ? dryBuffer[c][i] + mix * (y - dryBuffer[c][i]) : y;
                    }
                }
            }
        }

    private:
        int drv, typ, exc, exf, ton, agc, mx;
        double sr = 44100.0;
        int latency = 0, lastType = -1;
        std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
        Dsp::DelayLine dryL, dryR;
        Dsp::Biquad exciterHp, exciterPost, toneL, toneR;
        float designedFreq = -1000.0f, designedTone = -1000.0f, lastDrive = -1000.0f, compensation = 1.0f;
    };

    /** La courbe de saturation : ce que devient le signal (entrée -1..1 -> sortie). */
    class SaturationDisplay  : public juce::Component,
                               public Refreshable
    {
    public:
        explicit SaturationDisplay (EditorHost& h) : host (h) {}

        void refresh() override
        {
            const auto key = std::make_tuple (param (host, "drive"), param (host, "type"), param (host, "autoGain"), host.isBypassed());

            if (key != last)
            {
                last = key;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto a = getLocalBounds().toFloat();
            g.setColour (juce::Colour (0xff0c0d0f));
            g.fillRoundedRectangle (a, 6.0f);
            auto plot = a.reduced (12.0f, 22.0f).withSizeKeepingCentre (juce::jmin (a.getWidth() - 24.0f, (a.getHeight() - 44.0f) * 2.2f),
                                                                       a.getHeight() - 44.0f);
            const int type = juce::jlimit (0, 3, juce::roundToInt (param (host, "type")));
            const float drive = dbToGain (param (host, "drive"));
            const float comp = param (host, "autoGain") > 0.5f ? compensationFor (type, drive) : 1.0f;

            g.setColour (Theme::border.withAlpha (0.7f));
            g.fillRect (plot.getCentreX(), plot.getY(), 1.0f, plot.getHeight());
            g.fillRect (plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
            g.setColour (Theme::textFaint.withAlpha (0.5f));
            g.drawLine (plot.getX(), plot.getBottom(), plot.getRight(), plot.getY(), 1.0f);

            juce::Path curve;

            for (int i = 0; i <= 200; ++i)
            {
                const float x = -1.0f + 2.0f * (float) i / 200.0f;
                const float y = juce::jlimit (-1.2f, 1.2f, shape (type, x * drive) * comp);
                const auto pt = juce::Point<float> (plot.getX() + (x + 1.0f) * 0.5f * plot.getWidth(),
                                                    plot.getCentreY() - y * 0.5f * plot.getHeight() / 1.2f * 1.2f);
                i == 0 ? curve.startNewSubPath (pt) : curve.lineTo (pt);
            }

            g.setColour (host.isBypassed() ? Theme::textFaint : Theme::goldBright);
            g.strokePath (curve, juce::PathStrokeType (2.0f));
            g.setColour (Theme::textFaint);
            g.setFont (Theme::captionFont());
            g.drawText ("CE QUE DEVIENT LE SIGNAL (ENTRÉE EN BAS, SORTIE EN HAUT) : PLUS LA COURBE SE PLIE, PLUS ÇA SATURE"_fr,
                        getLocalBounds().reduced (12, 6).removeFromTop (14), juce::Justification::centredLeft, false);
        }

    private:
        EditorHost& host;
        std::tuple<float, float, float, bool> last;
    };

    //==============================================================================
    // Stéréo
    //==============================================================================
    class ImagerProcessor  : public Processor
    {
    public:
        explicit ImagerProcessor (const Descriptor& d)
        {
            Index i (d);
            lw = i ("lowWidth"); mw = i ("midWidth"); hw = i ("highWidth"); lf = i ("lowFreq"); hf = i ("highFreq");
            mono = i ("monoBass"); bal = i ("balance");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            corrCoef = Dsp::timeCoef (sr, 0.3);
            reset();
        }

        void reset() override
        {
            for (auto* f : { &low1, &high1, &low2, &high2 })
                f->reset();

            comp.reset();
            designedLow = designedHigh = -1.0f;
            sLR = sLL = sRR = 0.0f;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            if (nc < 2)
                return;     // en mono, il n'y a pas d'image stéréo

            if (p[lf] != designedLow || p[hf] != designedHigh)
            {
                const double f1 = p[lf], f2 = juce::jmax ((double) p[hf], f1 * 1.5);
                low1.set (sr, f1, false);
                high1.set (sr, f1, true);
                low2.set (sr, f2, false);
                high2.set (sr, f2, true);
                comp.c = Dsp::allPass (sr, f2, 0.7071067811865476);
                designedLow = p[lf];
                designedHigh = p[hf];
            }

            const float widths[3] = { p[mono] > 0.5f ? 0.0f : p[lw] / 100.0f, p[mw] / 100.0f, p[hw] / 100.0f };
            const float balance = p[bal] / 100.0f;
            const float gainL = balance > 0.0f ? 1.0f - balance : 1.0f, gainR = balance < 0.0f ? 1.0f + balance : 1.0f;
            float peakL = 0.0f, peakR = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                float outL = 0.0f, outR = 0.0f;
                const float in[2] = { ch[0][i], ch[1][i] };
                float band[3][2];

                for (int c = 0; c < 2; ++c)
                {
                    const float low = comp.process (low1.process (in[c], c), c);        // le bas passe aussi par le 2e filtre (en phase)
                    const float rest = high1.process (in[c], c);
                    band[0][c] = low;
                    band[1][c] = low2.process (rest, c);
                    band[2][c] = high2.process (rest, c);
                }

                for (int b = 0; b < 3; ++b)
                {
                    const float mid = 0.5f * (band[b][0] + band[b][1]);
                    const float side = 0.5f * (band[b][0] - band[b][1]) * widths[b];
                    outL += mid + side;
                    outR += mid - side;
                }

                outL *= gainL;
                outR *= gainR;
                ch[0][i] = outL;
                ch[1][i] = outR;

                sLR = outL * outR + (sLR - outL * outR) * corrCoef;
                sLL = outL * outL + (sLL - outL * outL) * corrCoef;
                sRR = outR * outR + (sRR - outR * outR) * corrCoef;
                peakL = juce::jmax (peakL, std::abs (outL));
                peakR = juce::jmax (peakR, std::abs (outR));
            }

            if (meters != nullptr)
            {
                const float denominator = std::sqrt (sLL * sRR);
                meters->values[0] = denominator > 1.0e-10f ? juce::jlimit (-1.0f, 1.0f, sLR / denominator) : 1.0f;
                Meters::raise (meters->values[1], peakL);
                Meters::raise (meters->values[2], peakR);
            }

            if (analyzer != nullptr)
                analyzer->pushStereo (ch, nc, n);
        }

        float getCorrelation() const    { const float d = std::sqrt (sLL * sRR); return d > 1.0e-10f ? sLR / d : 1.0f; }

    private:
        int lw, mw, hw, lf, hf, mono, bal;
        double sr = 44100.0;
        Dsp::LinkwitzRiley low1, high1, low2, high2;
        Dsp::Biquad comp;
        float designedLow = -1.0f, designedHigh = -1.0f, sLR = 0.0f, sLL = 0.0f, sRR = 0.0f, corrCoef = 0.0f;
    };

    /** Le goniomètre (la forme du son stéréo), la corrélation de phase et la largeur de chaque bande. */
    class ImagerDisplay  : public juce::Component,
                           public Refreshable
    {
    public:
        explicit ImagerDisplay (EditorHost& h) : host (h)
        {
            points.reserve (4096);
        }

        void refresh() override
        {
            points.clear();

            if (auto* fifo = host.getAnalyzer())
            {
                float temp[8192];
                const int got = fifo->pull (temp, 8192);

                for (int i = 0; i + 1 < got && points.size() < 4096; i += 2)
                    points.push_back ({ temp[i], temp[i + 1] });
            }

            const float target = host.getMeters().values[0].load();
            correlation = correlation * 0.7f + target * 0.3f;
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto a = getLocalBounds().toFloat();
            const auto background = juce::Colour (0xff0c0d0f);

            // Le goniomètre
            auto scope = a.removeFromLeft (a.getHeight()).reduced (2.0f);
            g.setColour (background);
            g.fillRoundedRectangle (scope, 6.0f);
            const auto c = scope.getCentre();
            const float r = scope.getWidth() * 0.45f;
            g.setColour (Theme::border.withAlpha (0.8f));
            g.drawLine (c.x, scope.getY() + 6.0f, c.x, scope.getBottom() - 6.0f, 1.0f);
            g.drawLine (scope.getX() + 6.0f, c.y, scope.getRight() - 6.0f, c.y, 1.0f);
            g.drawLine (c.x - r * 0.7f, c.y - r * 0.7f, c.x + r * 0.7f, c.y + r * 0.7f, 1.0f);
            g.drawLine (c.x - r * 0.7f, c.y + r * 0.7f, c.x + r * 0.7f, c.y - r * 0.7f, 1.0f);
            g.setColour ((host.isBypassed() ? Theme::textFaint : Theme::goldBright).withAlpha (0.55f));

            for (auto& pt : points)
            {
                const float side = (pt.first - pt.second) * 0.7071f, mid = (pt.first + pt.second) * 0.7071f;
                g.fillRect (c.x + juce::jlimit (-1.0f, 1.0f, side) * r, c.y - juce::jlimit (-1.0f, 1.0f, mid) * r, 1.5f, 1.5f);
            }

            g.setColour (Theme::textFaint);
            g.setFont (Theme::captionFont());
            g.drawText ("L", scope.reduced (8.0f).toNearestInt(), juce::Justification::topLeft, false);
            g.drawText ("R", scope.reduced (8.0f).toNearestInt(), juce::Justification::topRight, false);

            a.removeFromLeft (10.0f);

            // La corrélation de phase
            auto corr = a.removeFromBottom (44.0f);
            g.setColour (background);
            g.fillRoundedRectangle (corr, 6.0f);
            auto bar = corr.reduced (12.0f, 0.0f).withTrimmedTop (20.0f).withHeight (12.0f);
            g.setColour (Theme::surface3);
            g.fillRect (bar);
            const float x = bar.getX() + bar.getWidth() * (correlation + 1.0f) * 0.5f;
            g.setColour (correlation < 0.0f ? Theme::record : (correlation < 0.3f ? Theme::mute : Theme::play));
            g.fillRect (juce::Rectangle<float> (juce::jmin (x, bar.getCentreX()), bar.getY(), std::abs (x - bar.getCentreX()), bar.getHeight()));
            g.setColour (Theme::text);
            g.fillRect (bar.getCentreX(), bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
            g.setColour (Theme::textFaint);
            g.drawText ("PHASE : -1 (LES CANAUX S'ANNULENT EN MONO)          +1 (MONO)    ACTUELLE : "_fr + commaNumber (correlation, 2),
                        corr.reduced (12.0f, 4.0f).withHeight (14.0f).toNearestInt(), juce::Justification::centredLeft, false);

            a.removeFromBottom (8.0f);

            // La largeur de chaque bande
            g.setColour (background);
            g.fillRoundedRectangle (a, 6.0f);
            const juce::String names[3] = { "GRAVES", "MÉDIUMS"_fr, "AIGUS" };
            const char* ids[3] = { "lowWidth", "midWidth", "highWidth" };
            auto cols = a.reduced (12.0f, 24.0f);
            const float w = cols.getWidth() / 3.0f;

            for (int b = 0; b < 3; ++b)
            {
                auto cell = cols.withX (cols.getX() + w * (float) b).withWidth (w).reduced (8.0f, 0.0f);
                const float width = (b == 0 && param (host, "monoBass") > 0.5f) ? 0.0f : param (host, ids[b]) / 100.0f;
                const float span = cell.getWidth() * 0.5f * juce::jlimit (0.02f, 1.0f, width / 2.0f + 0.02f);
                g.setColour (Theme::surface3);
                g.fillRoundedRectangle (cell.withTrimmedBottom (18.0f), 4.0f);
                g.setColour ((host.isBypassed() ? Theme::textFaint : Theme::gold).withAlpha (0.8f));
                g.fillRoundedRectangle (juce::Rectangle<float> (cell.getCentreX() - span, cell.getY() + 6.0f, span * 2.0f,
                                                                cell.getHeight() - 30.0f), 4.0f);
                g.setColour (Theme::textDim);
                g.drawText (names[b] + "  " + juce::String (juce::roundToInt (width * 100.0f)) + " %",
                            cell.withTop (cell.getBottom() - 16.0f).toNearestInt(), juce::Justification::centred, false);
            }

            g.setColour (Theme::textFaint);
            g.drawText ("LARGEUR PAR BANDE (100 % = INCHANGÉ, 0 % = MONO)"_fr, a.reduced (12.0f, 6.0f).withHeight (14.0f).toNearestInt(),
                        juce::Justification::centredLeft, false);
        }

    private:
        EditorHost& host;
        std::vector<std::pair<float, float>> points;
        float correlation = 1.0f;
    };
}

//==============================================================================
const Descriptor& saturationDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartSaturation";
        d.name = "Saturation";
        d.shortName = "Saturation";
        d.menuHint = "saturation et exciter (bande, lampe, transistor)";
        d.category = "Couleur";
        d.tagline = "De la chaleur et de la présence : harmoniques de bande, de lampe ou de transistor (4 fois suréchantillonné), et exciter pour les aigus."_fr;
        d.params = {
            db ("drive", "Saturation (gain)", "SATURATION", 0.0f, 30.0f, 6.0f),
            choice ("type", "Caractère"_fr, "CARACTÈRE"_fr, { "Bande", "Lampe", "Transistor", "Doux" }, 0),
            percent ("exciter", "Exciter (brillance)", "EXCITER", 0.0f, 100.0f, 0.0f),
            hz ("exciterFreq", "Exciter : à partir de", "À PARTIR DE"_fr, 1000.0f, 12000.0f, 4000.0f),
            db ("tone", "Ton (aigus)", "TON", -6.0f, 6.0f, 0.0f),
            toggle ("autoGain", "Volume constant", "VOLUME CONSTANT", true),
            percent ("mix", "Mélange"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 100.0f),
        };
        d.sections = {
            { "SATURATION", { "drive", "type", "autoGain" } },
            { "EXCITER", { "exciter", "exciterFreq" } },
            { "SORTIE", { "tone", "mix" } },
        };
        d.presets = {
            { "Voix : chaleur de bande", { { "drive", 6 }, { "type", 0 }, { "mix", 70 } } },
            { "Voix : lampe (présence)", { { "drive", 9 }, { "type", 1 }, { "exciter", 20 }, { "exciterFreq", 5000 } } },
            { "Voix : brillance (exciter)", { { "drive", 0 }, { "exciter", 45 }, { "exciterFreq", 6000 } } },
            { "Basse / 808 : grogne", { { "drive", 15 }, { "type", 2 }, { "mix", 60 } } },
            { "Bus : colle douce", { { "drive", 4 }, { "type", 3 }, { "mix", 50 } } },
            { "Radio cassée (effet)"_fr, { { "drive", 26 }, { "type", 2 }, { "tone", -6 }, { "autoGain", 1 } } },
        };
        d.createProcessor = [] { return std::make_unique<SaturationProcessor> (saturationDescriptor()); };
        d.createDisplay = [] (EditorHost& h) -> std::unique_ptr<juce::Component> { return std::make_unique<SaturationDisplay> (h); };
        d.displayHeight = 150;
        d.width = 860;
        d.height = 410;
        return d;
    }();

    return d;
}

const Descriptor& imagerDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartImager";
        d.name = "Stéréo"_fr;
        d.shortName = "Stereo";
        d.menuHint = "largeur par bande, graves en mono, phase"_fr;
        d.category = "Stéréo"_fr;
        d.tagline = "Élargit ou resserre l'image (graves, médiums, aigus séparément), met les graves en mono, et montre la phase."_fr;
        d.params = {
            percent ("lowWidth", "Largeur des graves", "GRAVES", 0.0f, 200.0f, 100.0f),
            percent ("midWidth", "Largeur des médiums"_fr, "MÉDIUMS"_fr, 0.0f, 200.0f, 100.0f),
            percent ("highWidth", "Largeur des aigus", "AIGUS", 0.0f, 200.0f, 100.0f),
            hz ("lowFreq", "Graves jusqu'à"_fr, "GRAVES JUSQU'À"_fr, 40.0f, 1000.0f, 200.0f),
            hz ("highFreq", "Aigus à partir de"_fr, "AIGUS DÈS"_fr, 1000.0f, 12000.0f, 4000.0f),
            toggle ("monoBass", "Graves en mono", "GRAVES EN MONO", false),
            percent ("balance", "Balance", "BALANCE", -100.0f, 100.0f, 0.0f),
        };
        d.sections = {
            { "LARGEUR", { "lowWidth", "midWidth", "highWidth" } },
            { "BANDES", { "lowFreq", "highFreq", "monoBass" } },
            { "SORTIE", { "balance" } },
        };
        d.presets = {
            { "Neutre", {} },
            { "Mix : graves en mono (club)", { { "monoBass", 1 }, { "lowFreq", 120 } } },
            { "Chœurs : plus larges", { { "midWidth", 150 }, { "highWidth", 160 } } },
            { "Beat : aigus larges, graves serrés", { { "lowWidth", 60 }, { "highWidth", 140 }, { "lowFreq", 150 } } },
            { "Vérifier en mono", { { "lowWidth", 0 }, { "midWidth", 0 }, { "highWidth", 0 } } },
        };
        d.createProcessor = [] { return std::make_unique<ImagerProcessor> (imagerDescriptor()); };
        d.createDisplay = [] (EditorHost& h) -> std::unique_ptr<juce::Component> { return std::make_unique<ImagerDisplay> (h); };
        d.displayHeight = 190;
        d.analyzerCapacity = 16384;
        d.width = 880;
        d.height = 450;
        return d;
    }();

    return d;
}

} // namespace Fx
