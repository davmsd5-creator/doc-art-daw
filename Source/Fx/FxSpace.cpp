// =============================================================================
//  L'espace (V6, étape 3) : DOC ART Reverb (6 espaces) et DOC ART Delay (tempo)
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDsp.h"
#include "Fx/FxUi.h"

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

    /** Mélange : le son sec reste entier jusqu'à 50 %, puis baisse ; l'effet monte jusqu'à 50 %, puis reste entier. */
    inline void mixGains (float mix, float& dry, float& wet)
    {
        dry = juce::jmin (1.0f, 2.0f * (1.0f - mix));
        wet = juce::jmin (1.0f, 2.0f * mix);
    }

    //==============================================================================
    // Reverb
    //==============================================================================
    struct Space
    {
        float size, diffusion, earlyLevel, earlySpread, modulation, density;
    };

    //                         taille  diffusion  réflexions  étalement(ms)  modulation(ms)  densité
    const Space spaces[6] = { { 0.50f, 0.60f,     1.00f,      25.0f,         0.15f,          0.70f },   // Pièce
                              { 0.75f, 0.65f,     0.80f,      40.0f,         0.20f,          0.75f },   // Studio
                              { 1.30f, 0.70f,     0.60f,      70.0f,         0.30f,          0.80f },   // Salle
                              { 0.90f, 0.75f,     0.00f,      20.0f,         0.25f,          0.90f },   // Plaque
                              { 2.00f, 0.72f,     0.40f,      110.0f,        0.35f,          0.80f },   // Cathédrale
                              { 0.35f, 0.55f,     1.20f,      15.0f,         0.10f,          0.60f } }; // Ambiance

    const float lineMs[8] = { 29.7f, 34.9f, 39.7f, 44.3f, 49.1f, 55.3f, 61.9f, 67.7f };
    const float diffuserMs[4] = { 3.1f, 4.7f, 6.3f, 8.9f };
    const float erTimes[8] = { 0.13f, 0.21f, 0.29f, 0.38f, 0.47f, 0.59f, 0.73f, 0.89f };

    class ReverbProcessor  : public Processor
    {
    public:
        explicit ReverbProcessor (const Descriptor& d)
        {
            Index i (d);
            spc = i ("space"); sz = i ("size"); dec = i ("decay"); pre = i ("predelay"); dmp = i ("damping");
            lc = i ("lowCut"); hc = i ("highCut"); er = i ("early"); wd = i ("width"); md = i ("modulation"); mx = i ("mix");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            const auto samples = [this] (double ms) { return (int) std::ceil (ms * 0.001 * sr); };
            preL.prepare (samples (260.0));
            preR.prepare (samples (260.0));
            erL.prepare (samples (260.0));
            erR.prepare (samples (260.0));

            for (auto& l : lines)
                l.prepare (samples (300.0));

            for (auto& ch : diffusers)
                for (auto& a : ch)
                    a.prepare (samples (40.0));

            reset();
        }

        void reset() override
        {
            preL.reset(); preR.reset(); erL.reset(); erR.reset();

            for (auto& l : lines)
                l.reset();

            for (auto& ch : diffusers)
                for (auto& a : ch)
                    a.reset();

            std::fill (std::begin (damp), std::end (damp), 0.0f);
            lowL.reset(); lowR.reset(); highL.reset(); highR.reset();
            designedLow = designedHigh = -1.0f;
            phase = 0.0;
        }

        double getTailSeconds (const float* p) const override
        {
            return juce::jlimit (0.5, 30.0, (double) p[dec] * 1.3 + p[pre] / 1000.0 + 0.2);
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const auto& space = spaces[juce::jlimit (0, 5, juce::roundToInt (p[spc]))];
            const float sizeScale = space.size * p[sz] / 100.0f;
            const float rt60 = juce::jmax (0.1f, p[dec]);
            const float preSamples = juce::jmax (2.0f, p[pre] * 0.001f * (float) sr);
            const float dampCoef = std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (p[dmp], 0.45f * (float) sr) / (float) sr);
            const float modDepth = space.modulation * p[md] / 100.0f * 0.001f * (float) sr;
            const float earlyGain = space.earlyLevel * p[er] / 100.0f;
            const float width = p[wd] / 100.0f;
            float dryGain, wetGain;
            mixGains (p[mx] / 100.0f, dryGain, wetGain);

            if (p[lc] != designedLow)
            {
                lowL.c = lowR.c = Dsp::highPass (sr, p[lc], 0.7071);
                designedLow = p[lc];
            }

            if (p[hc] != designedHigh)
            {
                highL.c = highR.c = Dsp::lowPass (sr, juce::jmin ((double) p[hc], 0.45 * sr), 0.7071);
                designedHigh = p[hc];
            }

            float length[8], gain[8];

            for (int i = 0; i < 8; ++i)
            {
                length[i] = lineMs[i] * sizeScale * 0.001f * (float) sr;
                gain[i] = std::pow (10.0f, -3.0f * length[i] / (rt60 * (float) sr));    // -60 dB en rt60 secondes
            }

            float diffusionDelay[4];

            for (int i = 0; i < 4; ++i)
                diffusionDelay[i] = juce::jmax (2.0f, diffuserMs[i] * juce::jmin (1.5f, sizeScale) * 0.001f * (float) sr);

            const float g = space.diffusion;
            const float erSpread = space.earlySpread * juce::jmin (2.0f, p[sz] / 100.0f) * 0.001f * (float) sr;
            const double phaseStep = juce::MathConstants<double>::twoPi * 0.31 / sr;

            for (int s = 0; s < n; ++s)
            {
                const float inL = ch[0][s], inR = nc > 1 ? ch[1][s] : inL;
                preL.push (inL);
                preR.push (inR);
                float l = preL.read (preSamples), r = preR.read (preSamples);

                // Les premières réflexions
                erL.push (l);
                erR.push (r);
                float eL = 0.0f, eR = 0.0f;

                if (earlyGain > 0.0f)
                {
                    for (int k = 0; k < 8; ++k)
                    {
                        const float tapGain = (k % 2 == 0 ? 0.7f : -0.6f) * (1.0f - (float) k / 10.0f);
                        eL += tapGain * erL.at (juce::jmax (1, (int) (erTimes[k] * erSpread)));
                        eR += tapGain * erR.at (juce::jmax (1, (int) (erTimes[k] * erSpread * 1.07f)));
                    }
                }

                // La diffusion (passe-tout en série)
                for (int k = 0; k < 4; ++k)
                {
                    l = diffusers[0][(size_t) k].process (l, diffusionDelay[k], g);
                    r = diffusers[1][(size_t) k].process (r, diffusionDelay[k] * 1.13f, g);
                }

                // Le réseau de retards (8 lignes, matrice de Householder, amortissement des aigus)
                float y[8];
                float sum = 0.0f;
                phase += phaseStep;

                for (int i = 0; i < 8; ++i)
                {
                    const float mod = modDepth * (float) std::sin (phase * (1.0 + 0.17 * i) + i * 0.7);
                    const float x = lines[(size_t) i].read (juce::jmax (4.0f, length[i] + mod));
                    damp[i] = x + (damp[i] - x) * dampCoef;
                    y[i] = damp[i] * gain[i];
                    sum += y[i];
                }

                sum *= 2.0f / 8.0f;
                float lateL = 0.0f, lateR = 0.0f;

                for (int i = 0; i < 8; ++i)
                {
                    const float feed = y[i] - sum + space.density * ((i % 2 == 0) ? l : r) * 0.5f;
                    lines[(size_t) i].push (feed);
                    lateL += ((i & 1) ? -y[i] : y[i]);
                    lateR += ((i & 2) ? -y[i] : y[i]);
                }

                float wetL = (eL * earlyGain + lateL * 0.35f);
                float wetR = (eR * earlyGain + lateR * 0.35f);
                wetL = highL.process (lowL.process (wetL, 0), 0);
                wetR = highR.process (lowR.process (wetR, 0), 0);

                const float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * width;
                wetL = mid + side;
                wetR = mid - side;

                ch[0][s] = inL * dryGain + wetL * wetGain;

                if (nc > 1)
                    ch[1][s] = inR * dryGain + wetR * wetGain;
            }

            if (phase > 1.0e6)
                phase = std::fmod (phase, juce::MathConstants<double>::twoPi);
        }

    private:
        /** Passe-tout de Schroeder (diffusion). */
        struct Diffuser
        {
            Dsp::DelayLine line;

            void prepare (int maxSamples)   { line.prepare (maxSamples); }
            void reset()                    { line.reset(); }

            inline float process (float x, float delay, float g) noexcept
            {
                const float delayed = line.at (juce::jmax (1, (int) delay));
                const float v = x + g * delayed;
                line.push (v);
                return delayed - g * v;
            }
        };

        int spc, sz, dec, pre, dmp, lc, hc, er, wd, md, mx;
        double sr = 44100.0, phase = 0.0;
        Dsp::DelayLine preL, preR, erL, erR;
        std::array<Dsp::DelayLine, 8> lines;
        std::array<std::array<Diffuser, 4>, 2> diffusers;
        float damp[8] {};
        Dsp::Biquad lowL, lowR, highL, highR;
        float designedLow = -1.0f, designedHigh = -1.0f;
    };

    /** Le dessin de la reverb : le silence du pré-délai, les premières réflexions, la queue qui descend. */
    class ReverbDisplay  : public juce::Component,
                           public Refreshable
    {
    public:
        explicit ReverbDisplay (EditorHost& h) : host (h) {}

        void refresh() override
        {
            const auto key = std::make_tuple (param (host, "space"), param (host, "size"), param (host, "decay"), param (host, "predelay"),
                                              param (host, "early"), param (host, "damping"), host.isBypassed());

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
            auto plot = a.reduced (12.0f, 24.0f);
            const float decay = param (host, "decay"), predelay = param (host, "predelay") / 1000.0f;
            const float total = juce::jmax (0.5f, predelay + decay * 1.1f);
            auto toX = [plot, total] (float t) { return plot.getX() + plot.getWidth() * juce::jlimit (0.0f, 1.0f, t / total); };
            auto toY = [plot] (float db) { return plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, -db / 66.0f); };

            g.setColour (Theme::border.withAlpha (0.7f));

            for (float db = -12.0f; db >= -60.0f; db -= 12.0f)
                g.fillRect (plot.getX(), toY (db), plot.getWidth(), 1.0f);

            // Les premières réflexions
            const auto& space = spaces[juce::jlimit (0, 5, juce::roundToInt (param (host, "space")))];
            const float early = space.earlyLevel * param (host, "early") / 100.0f;
            const float spread = space.earlySpread * juce::jmin (2.0f, param (host, "size") / 100.0f) / 1000.0f;
            g.setColour (Theme::monitor.withAlpha (0.9f));

            for (int k = 0; k < 8 && early > 0.0f; ++k)
            {
                const float level = gainToDb (early * 0.7f * (1.0f - (float) k / 10.0f));
                const float x = toX (predelay + erTimes[k] * spread);
                g.fillRect (x - 1.0f, toY (level), 2.0f, plot.getBottom() - toY (level));
            }

            // La queue : -60 dB en « durée » secondes
            juce::Path tail, fill;
            const float start = predelay + 0.01f;
            tail.startNewSubPath (toX (start), toY (-6.0f));
            fill.startNewSubPath (toX (start), plot.getBottom());
            fill.lineTo (toX (start), toY (-6.0f));

            for (int i = 1; i <= 60; ++i)
            {
                const float t = start + decay * 1.1f * (float) i / 60.0f;
                const float db = -6.0f - 60.0f * (t - start) / decay;
                tail.lineTo (toX (t), toY (db));
                fill.lineTo (toX (t), toY (db));
            }

            fill.lineTo (toX (start + decay * 1.1f), plot.getBottom());
            fill.closeSubPath();
            const auto colour = host.isBypassed() ? Theme::textFaint : Theme::gold;
            g.setColour (colour.withAlpha (0.15f));
            g.fillPath (fill);
            g.setColour (colour);
            g.strokePath (tail, juce::PathStrokeType (2.0f));

            g.setColour (Theme::textFaint);
            g.setFont (Theme::captionFont());
            g.drawText ("PRÉ-DÉLAI, RÉFLEXIONS (BLEU), PUIS LA QUEUE : -60 dB EN "_fr + commaNumber (decay, 1) + " s",
                        getLocalBounds().reduced (12, 6).removeFromTop (14), juce::Justification::centredLeft, false);
            g.drawText ("0 s", (int) plot.getX(), (int) plot.getBottom() + 4, 40, 12, juce::Justification::centredLeft, false);
            g.drawText (commaNumber (total, 1) + " s", (int) plot.getRight() - 60, (int) plot.getBottom() + 4, 60, 12,
                        juce::Justification::centredRight, false);
        }

    private:
        EditorHost& host;
        std::tuple<float, float, float, float, float, float, bool> last;
    };

    //==============================================================================
    // Delay
    //==============================================================================
    const double noteBeats[] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0, 4.0 };

    juce::StringArray noteNames()
    {
        return { "1/32", "1/16 triolet", "1/16", "1/16 pointée"_fr, "1/8 triolet", "1/8", "1/8 pointée"_fr, "1/4 triolet", "1/4",
                 "1/4 pointée"_fr, "1/2", "1/2 pointée"_fr, "1 mesure" };
    }

    double delaySeconds (const float* p, int syncIndex, int noteIndex, int timeIndex, double bpm)
    {
        if (p[syncIndex] > 0.5f)
            return noteBeats[juce::jlimit (0, 12, juce::roundToInt (p[noteIndex]))] * 60.0 / juce::jlimit (30.0, 300.0, bpm);

        return p[timeIndex] / 1000.0;
    }

    class DelayProcessor  : public Processor
    {
    public:
        explicit DelayProcessor (const Descriptor& d)
        {
            Index i (d);
            syn = i ("sync"); nte = i ("note"); tim = i ("time"); fb = i ("feedback"); mode = i ("mode");
            lc = i ("lowCut"); hc = i ("highCut"); tape = i ("tape"); drv = i ("drive"); dk = i ("ducking"); mx = i ("mix");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;
            lineL.prepare ((int) (4.2 * sr));
            lineR.prepare ((int) (4.2 * sr));
            glide = Dsp::timeCoef (sr, 0.12);
            duck.setTimes (sr, 0.005, 0.250);
            reset();
        }

        void reset() override
        {
            lineL.reset();
            lineR.reset();
            lowL.reset(); lowR.reset(); highL.reset(); highR.reset();
            designedLow = designedHigh = -1.0f;
            current = -1.0f;
            duck.value = 0.0f;
            phase = 0.0;
        }

        double getTailSeconds (const float* p) const override
        {
            const double time = delaySeconds (p, syn, nte, tim, 120.0);
            const double feedback = juce::jlimit (0.0, 0.98, (double) p[fb] / 100.0);
            const double repeats = feedback > 0.001 ? std::log (0.001) / std::log (feedback) : 1.0;
            return juce::jlimit (0.1, 30.0, time * (repeats + 1.0));
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext& ctx) noexcept override
        {
            const float target = (float) juce::jlimit (2.0, 4.0 * sr, delaySeconds (p, syn, nte, tim, ctx.bpm) * sr);

            if (current < 0.0f)
                current = target;

            const float feedback = juce::jlimit (0.0f, 0.98f, p[fb] / 100.0f);
            const int m = juce::roundToInt (p[mode]);
            const float wowDepth = p[tape] / 100.0f * 0.0025f * (float) sr;
            const float drive = p[drv] / 100.0f, driveGain = 1.0f + 3.0f * drive;
            const float ducking = p[dk] / 100.0f;
            float dryGain, wetGain;
            mixGains (p[mx] / 100.0f, dryGain, wetGain);

            if (p[lc] != designedLow)
            {
                lowL.c = lowR.c = Dsp::highPass (sr, p[lc], 0.7071);
                designedLow = p[lc];
            }

            if (p[hc] != designedHigh)
            {
                highL.c = highR.c = Dsp::lowPass (sr, juce::jmin ((double) p[hc], 0.45 * sr), 0.7071);
                designedHigh = p[hc];
            }

            const double phaseStep = juce::MathConstants<double>::twoPi * 0.7 / sr;

            for (int s = 0; s < n; ++s)
            {
                current = target + (current - target) * glide;
                phase += phaseStep;
                const float wow = wowDepth > 0.0f ? wowDepth * (float) (0.7 * std::sin (phase) + 0.3 * std::sin (phase * 5.3)) : 0.0f;
                const float inL = ch[0][s], inR = nc > 1 ? ch[1][s] : inL;

                float readL = lineL.read (juce::jmax (2.0f, current + wow));
                float readR = lineR.read (juce::jmax (2.0f, current + wow));

                auto colour = [&] (float x, Dsp::Biquad& lo, Dsp::Biquad& hi)
                {
                    x = hi.process (lo.process (x, 0), 0);
                    return drive > 0.0f ? std::tanh (x * driveGain) / driveGain : x;
                };

                const float fbL = colour (readL, lowL, highL), fbR = colour (readR, lowR, highR);

                if (m == 1)        // ping-pong : l'écho part à gauche, puis passe de l'un à l'autre
                {
                    lineL.push (0.5f * (inL + inR) + fbR * feedback);
                    lineR.push (fbL * feedback);
                }
                else if (m == 2)   // mono
                {
                    lineL.push (0.5f * (inL + inR) + fbL * feedback);
                    lineR.push (0.0f);
                    readR = readL;
                }
                else               // stéréo
                {
                    lineL.push (inL + fbL * feedback);
                    lineR.push (inR + fbR * feedback);
                }

                const float env = duck.process (juce::jmax (std::abs (inL), std::abs (inR)));
                const float duckGain = ducking > 0.0f ? dbToGain (-ducking * 18.0f * juce::jlimit (0.0f, 1.0f, (gainToDb (env) + 50.0f) / 40.0f)) : 1.0f;

                ch[0][s] = inL * dryGain + readL * wetGain * duckGain;

                if (nc > 1)
                    ch[1][s] = inR * dryGain + readR * wetGain * duckGain;
            }

            if (phase > 1.0e6)
                phase = std::fmod (phase, juce::MathConstants<double>::twoPi);
        }

    private:
        int syn, nte, tim, fb, mode, lc, hc, tape, drv, dk, mx;
        double sr = 44100.0, phase = 0.0;
        Dsp::DelayLine lineL, lineR;
        Dsp::Biquad lowL, lowR, highL, highR;
        Dsp::Envelope duck;
        float designedLow = -1.0f, designedHigh = -1.0f, current = -1.0f, glide = 0.0f;
    };

    /** Le dessin du delay : les échos dans le temps (gauche en or, droite en bleu). */
    class DelayDisplay  : public juce::Component,
                          public Refreshable
    {
    public:
        explicit DelayDisplay (EditorHost& h) : host (h) {}

        void refresh() override
        {
            const auto key = std::make_tuple (param (host, "sync"), param (host, "note"), param (host, "time"), param (host, "feedback"),
                                              param (host, "mode"), host.getBpm(), host.isBypassed());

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
            auto plot = a.reduced (12.0f, 24.0f);

            const auto& d = host.getDescriptor();
            std::vector<float> p;

            for (auto& s : d.params)
                p.push_back (param (host, s.id.toRawUTF8()));

            const double time = delaySeconds (p.data(), d.indexOf ("sync"), d.indexOf ("note"), d.indexOf ("time"), host.getBpm());
            const float feedback = juce::jlimit (0.0f, 0.98f, param (host, "feedback") / 100.0f);
            const int mode = juce::roundToInt (param (host, "mode"));
            const double span = juce::jmax (0.5, time * 8.5);
            auto toX = [plot, span] (double t) { return plot.getX() + plot.getWidth() * (float) juce::jlimit (0.0, 1.0, t / span); };

            g.setColour (Theme::textDim);
            g.fillRect (toX (0.0) - 1.5f, plot.getY(), 3.0f, plot.getHeight());

            for (int k = 1; k <= 8; ++k)
            {
                const float level = std::pow (feedback, (float) (k - 1));

                if (level < 0.01f)
                    break;

                const bool right = mode == 1 && (k % 2 == 0);
                const float h = plot.getHeight() * std::sqrt (level);
                g.setColour ((host.isBypassed() ? Theme::textFaint : (right ? Theme::monitor : Theme::gold)).withAlpha (0.9f));
                g.fillRect (toX (time * k) - 2.0f, plot.getBottom() - h, 4.0f, h);
            }

            g.setColour (Theme::textFaint);
            g.setFont (Theme::captionFont());
            const auto label = (param (host, "sync") > 0.5f ? noteNames()[juce::jlimit (0, 12, juce::roundToInt (param (host, "note")))]
                                                                 + " à "_fr + juce::String (host.getBpm(), 1).replaceCharacter ('.', ',') + " BPM = "
                                                            : juce::String ("Temps libre : "))
                               + juce::String (juce::roundToInt (time * 1000.0)) + " ms"
                               + (mode == 1 ? juce::String (" (ping-pong : gauche en or, droite en bleu)") : juce::String());
            g.drawText (label.toUpperCase(), getLocalBounds().reduced (12, 6).removeFromTop (14), juce::Justification::centredLeft, false);
        }

    private:
        EditorHost& host;
        std::tuple<float, float, float, float, float, double, bool> last;
    };
}

//==============================================================================
const Descriptor& reverbDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartReverb";
        d.name = "DOC ART Reverb";
        d.shortName = "Reverb";
        d.menuHint = "6 espaces : pièce, studio, salle, plaque, cathédrale, ambiance"_fr;
        d.category = "Espace";
        d.tagline = "Réverbération : choisis l'espace, sa taille et sa durée. Sur une piste d'effet (envoi), mets le mélange à 100 %."_fr;
        d.params = {
            choice ("space", "Espace", "ESPACE", { "Pièce"_fr, "Studio", "Salle", "Plaque", "Cathédrale"_fr, "Ambiance" }, 1),
            percent ("size", "Taille", "TAILLE", 20.0f, 200.0f, 100.0f),
            seconds ("decay", "Durée (-60 dB)"_fr, "DURÉE"_fr, 0.2f, 20.0f, 2.0f, 2.0f),
            ms ("predelay", "Pré-délai"_fr, "PRÉ-DÉLAI"_fr, 0.0f, 250.0f, 20.0f, 40.0f),
            percent ("early", "Premières réflexions"_fr, "RÉFLEXIONS"_fr, 0.0f, 100.0f, 50.0f),
            hz ("damping", "Amortissement des aigus", "AMORTISSEMENT", 1000.0f, 20000.0f, 7000.0f),
            hz ("lowCut", "Coupe-bas de la reverb", "COUPE-BAS", 20.0f, 1000.0f, 120.0f),
            hz ("highCut", "Coupe-haut de la reverb", "COUPE-HAUT", 2000.0f, 20000.0f, 12000.0f),
            percent ("modulation", "Modulation", "MODULATION", 0.0f, 100.0f, 30.0f),
            percent ("width", "Largeur", "LARGEUR", 0.0f, 150.0f, 100.0f),
            percent ("mix", "Mélange"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 30.0f),
        };
        d.sections = {
            { "ESPACE", { "space", "size", "decay", "predelay", "early" } },
            { "COULEUR", { "damping", "lowCut", "highCut", "modulation" } },
            { "SORTIE", { "width", "mix" } },
        };
        d.presets = {
            { "Voix : plaque brillante", { { "space", 3 }, { "decay", 1.8f }, { "predelay", 40 }, { "damping", 9000 }, { "lowCut", 200 } } },
            { "Voix : salle douce (kizomba)", { { "space", 2 }, { "decay", 2.6f }, { "predelay", 30 }, { "damping", 6000 }, { "lowCut", 150 } } },
            { "Voix : petite pièce (rap)"_fr, { { "space", 0 }, { "decay", 0.8f }, { "predelay", 10 }, { "early", 70 } } },
            { "Chœurs : grande salle"_fr, { { "space", 2 }, { "size", 140 }, { "decay", 3.5f }, { "predelay", 20 }, { "width", 130 } } },
            { "Ambiance (colle sans queue)", { { "space", 5 }, { "decay", 0.5f }, { "early", 80 } } },
            { "Cathédrale (effet)"_fr, { { "space", 4 }, { "decay", 7.0f }, { "predelay", 60 }, { "modulation", 45 } } },
            { "Piste d'effet (100 % reverb)", { { "space", 1 }, { "decay", 2.2f }, { "mix", 100 } } },
        };
        d.createProcessor = [] { return std::make_unique<ReverbProcessor> (reverbDescriptor()); };
        d.createDisplay = [] (EditorHost& h) -> std::unique_ptr<juce::Component> { return std::make_unique<ReverbDisplay> (h); };
        d.displayHeight = 150;
        d.width = 1000;
        d.height = 410;
        return d;
    }();

    return d;
}

const Descriptor& delayDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartDelay";
        d.name = "DOC ART Delay";
        d.shortName = "Delay";
        d.menuHint = "écho synchronisé au tempo, ping-pong"_fr;
        d.category = "Espace";
        d.tagline = "Écho calé sur le tempo de la session (ou en millisecondes), stéréo, ping-pong ou mono, avec filtres, effet bande et ducking."_fr;
        d.params = {
            toggle ("sync", "Synchro au tempo", "SYNCHRO", true),
            choice ("note", "Valeur de note", "NOTE", noteNames(), 6),
            ms ("time", "Temps (sans synchro)", "TEMPS", 1.0f, 2000.0f, 375.0f, 300.0f),
            percent ("feedback", "Répétitions"_fr, "RÉPÉTITIONS"_fr, 0.0f, 95.0f, 35.0f),
            choice ("mode", "Mode", "MODE", { "Stéréo"_fr, "Ping-pong", "Mono" }, 0),
            hz ("lowCut", "Coupe-bas des échos"_fr, "COUPE-BAS", 20.0f, 2000.0f, 200.0f),
            hz ("highCut", "Coupe-haut des échos"_fr, "COUPE-HAUT", 1000.0f, 20000.0f, 6000.0f),
            percent ("tape", "Effet bande (pleurage)", "BANDE", 0.0f, 100.0f, 0.0f),
            percent ("drive", "Saturation des échos"_fr, "SATURATION", 0.0f, 100.0f, 0.0f),
            percent ("ducking", "Ducking (baisse quand ça chante)", "DUCKING", 0.0f, 100.0f, 0.0f),
            percent ("mix", "Mélange"_fr, "MÉLANGE"_fr, 0.0f, 100.0f, 25.0f),
        };
        d.sections = {
            { "TEMPS", { "sync", "note", "time", "feedback", "mode" } },
            { "COULEUR DES ÉCHOS"_fr, { "lowCut", "highCut", "tape", "drive" } },
            { "SORTIE", { "ducking", "mix" } },
        };
        d.presets = {
            { "Voix : 1/8 pointée (afro)"_fr, { { "note", 6 }, { "feedback", 30 }, { "ducking", 40 }, { "highCut", 5000 } } },
            { "Voix : 1/4 doux", { { "note", 8 }, { "feedback", 25 }, { "ducking", 50 }, { "highCut", 4500 }, { "tape", 20 } } },
            { "Ping-pong large", { { "note", 5 }, { "mode", 1 }, { "feedback", 40 } } },
            { "Slapback (rockabilly)", { { "sync", 0 }, { "time", 110 }, { "feedback", 5 }, { "mode", 2 }, { "mix", 35 } } },
            { "Écho de bande (dub)"_fr, { { "note", 8 }, { "feedback", 65 }, { "tape", 60 }, { "drive", 50 }, { "highCut", 3500 } } },
            { "Piste d'effet (100 % delay)", { { "note", 6 }, { "feedback", 30 }, { "mix", 100 } } },
        };
        d.createProcessor = [] { return std::make_unique<DelayProcessor> (delayDescriptor()); };
        d.createDisplay = [] (EditorHost& h) -> std::unique_ptr<juce::Component> { return std::make_unique<DelayDisplay> (h); };
        d.displayHeight = 130;
        d.wantsTempo = true;
        d.width = 1000;
        d.height = 400;
        return d;
    }();

    return d;
}

} // namespace Fx
