// =============================================================================
//  DOC ART EQ : égaliseur paramétrique 8 bandes + analyseur de spectre
//  Coupe-bas et coupe-haut (6 à 48 dB/oct, Butterworth), grave et aigu (plateau
//  ou cloche), 4 cloches. Tous les réglages glissent (20 ms) : pas de clic quand
//  on tourne un bouton ou qu'une automatisation bouge.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxDsp.h"
#include "Fx/FxUi.h"
#include <juce_dsp/juce_dsp.h>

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

    const BandInfo bandInfos[8] = {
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
    bool hasGain (Kind k)       { return k == Kind::low || k == Kind::bell || k == Kind::high; }
    bool hasSlope (Kind k)      { return k == Kind::highPass || k == Kind::lowPass; }
    bool hasType (Kind k)       { return k == Kind::low || k == Kind::high; }

    /** Les valeurs d'une bande à un instant. */
    struct BandValues
    {
        bool on = false;
        float freq = 1000.0f, gain = 0.0f, q = 0.71f;
        int type = 0, slope = 3;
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

        if (hasType (kind) && v.type == 0)
            out[0] = Dsp::shelf (sr, v.freq, v.q, v.gain, kind == Kind::high);
        else
            out[0] = Dsp::peak (sr, v.freq, v.q, v.gain);

        return 1;
    }

    /** Les indices des paramètres d'une bande dans le descripteur. */
    struct BandIndices
    {
        int on = -1, freq = -1, gain = -1, q = -1, type = -1, slope = -1;
    };

    BandIndices indicesFor (const Descriptor& d, int band)
    {
        BandIndices b;
        b.on = d.indexOf (pid (band, "On"));
        b.freq = d.indexOf (pid (band, "Freq"));
        b.gain = d.indexOf (pid (band, "Gain"));
        b.q = d.indexOf (pid (band, "Q"));
        b.type = d.indexOf (pid (band, "Type"));
        b.slope = d.indexOf (pid (band, "Slope"));
        return b;
    }

    BandValues valuesFrom (const float* p, const BandIndices& i)
    {
        BandValues v;
        v.on = i.on >= 0 && p[i.on] > 0.5f;
        v.freq = i.freq >= 0 ? p[i.freq] : 1000.0f;
        v.gain = i.gain >= 0 ? p[i.gain] : 0.0f;
        v.q = i.q >= 0 ? p[i.q] : 0.71f;
        v.type = i.type >= 0 ? juce::roundToInt (p[i.type]) : 0;
        v.slope = i.slope >= 0 ? juce::roundToInt (p[i.slope]) : 3;
        return v;
    }

    //==============================================================================
    class EqProcessor  : public Processor
    {
    public:
        explicit EqProcessor (const Descriptor& d) : descriptor (d)
        {
            for (int b = 0; b < 8; ++b)
                bands[(size_t) b].index = indicesFor (d, b);

            analyzerMode = d.indexOf ("analyzer");
        }

        void prepare (double sampleRate, int) override
        {
            sr = sampleRate;

            for (auto& b : bands)
            {
                b.freq.prepare (sr, 0.02);
                b.gain.prepare (sr, 0.02);
                b.q.prepare (sr, 0.02);
                b.wet.prepare (sr, 0.02);
            }

            reset();
        }

        void reset() override
        {
            for (auto& b : bands)
                for (auto& s : b.sections)
                    s.reset();

            needsSnap = true;
        }

        void process (float* const* ch, int nc, int n, const float* p, const ProcessContext&) noexcept override
        {
            const int mode = analyzerMode >= 0 ? juce::roundToInt (p[analyzerMode]) : 0;

            if (analyzer != nullptr && mode == 2)
                analyzer->push (ch, nc, n);

            for (int pos = 0; pos < n; pos += 16)
            {
                const int len = juce::jmin (16, n - pos);

                for (int bi = 0; bi < 8; ++bi)
                {
                    auto& b = bands[(size_t) bi];
                    const auto target = valuesFrom (p, b.index);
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

                    if (target.slope != b.slope || target.type != b.type)
                    {
                        if (target.slope != b.slope && hasSlope (kind))
                            for (auto& s : b.sections)
                                s.reset();

                        b.slope = target.slope;
                        b.type = target.type;
                        force = true;
                    }

                    const bool active = b.wet.current > 1.0e-4f
                                     && (hasSlope (kind) || std::abs (b.gain.current) > 0.005f || std::abs (target.gain) > 0.005f);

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

                    const float f = std::exp2 (b.freq.current), q = std::exp2 (b.q.current), g = b.gain.current;

                    if (force || std::abs (f - b.designedFreq) > 1.0e-4f * f || std::abs (g - b.designedGain) > 1.0e-4f
                        || std::abs (q - b.designedQ) > 1.0e-4f * q)
                    {
                        BandValues v;
                        v.on = true;
                        v.freq = f;
                        v.gain = g;
                        v.q = q;
                        v.type = b.type;
                        v.slope = b.slope;
                        Dsp::Coeffs c[4];
                        b.numSections = designBand (bi, sr, v, c);

                        for (int s = 0; s < b.numSections; ++s)
                            b.sections[(size_t) s].c = c[s];

                        b.designedFreq = f;
                        b.designedGain = g;
                        b.designedQ = q;
                    }

                    const float w = b.wet.current;

                    for (int c = 0; c < nc; ++c)
                    {
                        float* d = ch[c] + pos;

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
            }

            if (analyzer != nullptr && mode == 1)
                analyzer->push (ch, nc, n);
        }

    private:
        struct Band
        {
            BandIndices index;
            std::array<Dsp::Biquad, 4> sections;
            int numSections = 0, slope = -1, type = -1;
            Dsp::Smoother freq, gain, q, wet;
            float designedFreq = -1.0f, designedGain = -1000.0f, designedQ = -1.0f;
            bool active = false;
        };

        const Descriptor& descriptor;
        std::array<Band, 8> bands;
        int analyzerMode = -1;
        double sr = 44100.0;
        bool needsSnap = true;
    };

    //==============================================================================
    /** L'écran de l'EQ : courbe, analyseur, poignées des bandes, et les réglages de la bande choisie. */
    class EqDisplay  : public juce::Component,
                       public Refreshable
    {
    public:
        explicit EqDisplay (EditorHost& h) : host (h), fft (12)
        {
            for (int b = 0; b < 8; ++b)
            {
                auto& set = controls[(size_t) b];
                const auto kind = bandInfos[b].kind;
                set.on = std::make_unique<ChoiceBox> (*host.getParam (pid (b, "On")));
                set.freq = std::make_unique<Knob> (*host.getParam (pid (b, "Freq")), juce::Colour (bandInfos[b].colour));

                if (hasGain (kind))
                {
                    set.gain = std::make_unique<Knob> (*host.getParam (pid (b, "Gain")), juce::Colour (bandInfos[b].colour));
                    set.q = std::make_unique<Knob> (*host.getParam (pid (b, "Q")), juce::Colour (bandInfos[b].colour));
                }

                if (hasType (kind))
                    set.mode = std::make_unique<ChoiceBox> (*host.getParam (pid (b, "Type")));

                if (hasSlope (kind))
                    set.mode = std::make_unique<ChoiceBox> (*host.getParam (pid (b, "Slope")));

                for (auto* c : set.all())
                    addChildComponent (c);
            }

            analyzerChoice = std::make_unique<ChoiceBox> (*host.getParam ("analyzer"));
            addAndMakeVisible (*analyzerChoice);
            spectrum.assign (fftSize / 2, -120.0f);
            input.assign (fftSize, 0.0f);
            select (3);
        }

        void select (int band)
        {
            selected = band;

            for (int b = 0; b < 8; ++b)
                for (auto* c : controls[(size_t) b].all())
                    c->setVisible (b == band);

            resized();
            repaint();
        }

        int getSelected() const     { return selected; }

        //==============================================================================
        void refresh() override
        {
            for (auto* c : controls[(size_t) selected].all())
                if (auto* r = dynamic_cast<Refreshable*> (c))
                    r->refresh();

            analyzerChoice->refresh();
            updateSpectrum();
            updateCurve();
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto area = graphArea().toFloat();
            g.setColour (juce::Colour (0xff0c0d0f));
            g.fillRoundedRectangle (area, 6.0f);
            g.setColour (Theme::border);
            g.drawRoundedRectangle (area.reduced (0.5f), 6.0f, 1.0f);

            // La grille
            g.setFont (Theme::font (10.0f));

            for (const float f : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
            {
                const float x = freqToX (f);
                g.setColour (Theme::border.withAlpha (0.7f));
                g.fillRect (x, area.getY(), 1.0f, area.getHeight());
                g.setColour (Theme::textFaint);
                g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f),
                            (int) x + 3, (int) area.getBottom() - 14, 30, 12, juce::Justification::centredLeft, false);
            }

            for (const float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
            {
                const float y = dbToY (db);
                g.setColour (db == 0.0f ? Theme::textFaint.withAlpha (0.6f) : Theme::border.withAlpha (0.7f));
                g.fillRect (area.getX(), y, area.getWidth(), 1.0f);
                g.setColour (Theme::textFaint);
                g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), (int) area.getX() + 4, (int) y - 12, 30, 11,
                            juce::Justification::centredLeft, false);
            }

            // L'analyseur
            if (analyzerOn())
            {
                juce::Path spec;
                bool started = false;

                for (int px = 0; px <= (int) area.getWidth(); px += 2)
                {
                    const float x = area.getX() + (float) px;
                    const float y = spectrumToY (spectrumAt (xToFreq (x), xToFreq (x + 2.0f)));

                    if (! started)
                    {
                        spec.startNewSubPath (x, area.getBottom());
                        started = true;
                    }

                    spec.lineTo (x, y);
                }

                spec.lineTo (area.getRight(), area.getBottom());
                spec.closeSubPath();
                g.setColour (Theme::monitor.withAlpha (0.13f));
                g.fillPath (spec);
                g.setColour (Theme::monitor.withAlpha (0.35f));
                g.strokePath (spec, juce::PathStrokeType (1.0f));
            }

            // La courbe de la bande choisie, puis la courbe totale
            if (! curveBand.empty())
            {
                juce::Path p;

                for (size_t i = 0; i < curveBand.size(); ++i)
                {
                    const float x = area.getX() + area.getWidth() * (float) i / (float) (curveBand.size() - 1);
                    const float y = dbToY (curveBand[i]);
                    i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
                }

                g.setColour (juce::Colour (bandInfos[selected].colour).withAlpha (0.55f));
                g.strokePath (p, juce::PathStrokeType (1.2f));
            }

            if (! curveTotal.empty())
            {
                juce::Path p, fill;

                for (size_t i = 0; i < curveTotal.size(); ++i)
                {
                    const float x = area.getX() + area.getWidth() * (float) i / (float) (curveTotal.size() - 1);
                    const float y = dbToY (curveTotal[i]);

                    if (i == 0)
                    {
                        p.startNewSubPath (x, y);
                        fill.startNewSubPath (x, dbToY (0.0f));
                    }
                    else
                    {
                        p.lineTo (x, y);
                    }

                    fill.lineTo (x, y);
                }

                fill.lineTo (area.getRight(), dbToY (0.0f));
                fill.closeSubPath();
                g.setColour (Theme::gold.withAlpha (0.10f));
                g.fillPath (fill);
                g.setColour (Theme::goldBright);
                g.strokePath (p, juce::PathStrokeType (2.0f));
            }

            // Les poignées
            for (int b = 0; b < 8; ++b)
            {
                const auto pos = nodePosition (b);
                const bool on = bandValues (b).on;
                const auto colour = juce::Colour (bandInfos[b].colour);
                const float r = b == selected ? 9.0f : 7.5f;

                g.setColour (on ? colour : colour.withAlpha (0.25f));
                g.fillEllipse (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f);
                g.setColour (b == selected ? Theme::text : juce::Colours::black.withAlpha (0.6f));
                g.drawEllipse (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f, b == selected ? 2.0f : 1.0f);
                g.setColour (on ? juce::Colours::black : Theme::textDim);
                g.setFont (Theme::font (10.0f, true));
                g.drawText (juce::String (b + 1), juce::Rectangle<float> (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f),
                            juce::Justification::centred, false);
            }

            // Les boutons des bandes
            auto strip = stripArea();
            drawPanel (g, strip);
            auto buttons = bandButtonsArea();
            const int w = buttons.getWidth() / 8;

            for (int b = 0; b < 8; ++b)
            {
                auto cell = buttons.withX (buttons.getX() + b * w).withWidth (w).reduced (2, 0);
                const bool on = bandValues (b).on;
                const auto colour = juce::Colour (bandInfos[b].colour);
                g.setColour (b == selected ? Theme::surface4 : Theme::surface3);
                g.fillRoundedRectangle (cell.toFloat(), 4.0f);

                if (b == selected)
                {
                    g.setColour (colour);
                    g.drawRoundedRectangle (cell.toFloat().reduced (0.5f), 4.0f, 1.5f);
                }

                g.setColour (on ? colour : colour.withAlpha (0.25f));
                g.fillEllipse ((float) cell.getX() + 6.0f, (float) cell.getCentreY() - 4.0f, 8.0f, 8.0f);
                g.setColour (on ? Theme::text : Theme::textFaint);
                g.setFont (Theme::font (10.5f, b == selected));
                g.drawFittedText (juce::String::fromUTF8 (bandInfos[b].name), cell.withTrimmedLeft (17).reduced (2, 0),
                                  juce::Justification::centredLeft, 1, 0.75f);
            }

            if (host.isBypassed())
            {
                g.setColour (Theme::textDim);
                g.setFont (Theme::font (13.0f, true));
                g.drawText ("Contourné : le son passe sans égalisation"_fr, area.toNearestInt(), juce::Justification::centred, false);
            }
        }

        void resized() override
        {
            auto strip = stripArea().reduced (8, 6);
            strip.removeFromTop (26);   // les boutons des bandes
            auto row = strip.withTrimmedTop (4);
            analyzerChoice->setBounds (row.removeFromRight (120).withSizeKeepingCentre (120, 44));
            auto& set = controls[(size_t) selected];
            set.on->setBounds (row.removeFromLeft (80).withSizeKeepingCentre (76, 44));

            for (auto* k : { set.freq.get(), set.gain.get(), set.q.get() })
                if (k != nullptr)
                    k->setBounds (row.removeFromLeft (84));

            if (set.mode != nullptr)
                set.mode->setBounds (row.removeFromLeft (120).withSizeKeepingCentre (116, 44));
        }

        //==============================================================================
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (bandButtonsArea().contains (e.getPosition()))
            {
                const int b = juce::jlimit (0, 7, (e.x - bandButtonsArea().getX()) / juce::jmax (1, bandButtonsArea().getWidth() / 8));
                select (b);

                if (e.getNumberOfClicks() > 1)
                    toggleBand (b);

                return;
            }

            dragging = findNode (e.position);

            if (dragging < 0)
                return;

            select (dragging);

            if (e.mods.isPopupMenu())
            {
                showBandMenu (dragging);
                dragging = -1;
                return;
            }

            auto* on = host.getParam (pid (dragging, "On"));
            auto* f = host.getParam (pid (dragging, "Freq"));
            auto* g = hasGain (bandInfos[dragging].kind) ? host.getParam (pid (dragging, "Gain")) : nullptr;
            f->beginGesture();

            if (g != nullptr)
                g->beginGesture();

            if (on->get() < 0.5f)
                on->set (1.0f);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging < 0)
                return;

            const auto& info = bandInfos[dragging];
            auto* f = host.getParam (pid (dragging, "Freq"));
            f->set (juce::jlimit (info.minFreq, info.maxFreq, xToFreq (e.position.x)));

            if (hasGain (info.kind))
                host.getParam (pid (dragging, "Gain"))->set (juce::jlimit (-18.0f, 18.0f, yToDb (e.position.y)));

            refresh();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging < 0)
                return;

            host.getParam (pid (dragging, "Freq"))->endGesture();

            if (hasGain (bandInfos[dragging].kind))
                host.getParam (pid (dragging, "Gain"))->endGesture();

            dragging = -1;
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (! graphArea().contains (e.getPosition()))
                return;

            const int node = findNode (e.position);

            if (node >= 0)
            {
                toggleBand (node);
                return;
            }

            // Double-clic dans le vide : la première cloche éteinte vient à cet endroit
            for (int b = 2; b <= 5; ++b)
            {
                if (! bandValues (b).on)
                {
                    const auto& info = bandInfos[b];
                    auto* on = host.getParam (pid (b, "On"));
                    auto* f = host.getParam (pid (b, "Freq"));
                    auto* g = host.getParam (pid (b, "Gain"));
                    on->beginGesture();
                    on->set (1.0f);
                    f->set (juce::jlimit (info.minFreq, info.maxFreq, xToFreq (e.position.x)));
                    g->set (juce::jlimit (-18.0f, 18.0f, yToDb (e.position.y)));
                    on->endGesture();
                    select (b);
                    return;
                }
            }
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const int node = findNode (e.position) >= 0 ? findNode (e.position) : selected;
            const auto kind = bandInfos[node].kind;
            const float dir = w.deltaY >= 0.0f ? 1.0f : -1.0f;

            if (hasGain (kind))
            {
                auto* q = host.getParam (pid (node, "Q"));
                q->beginGesture();
                q->set (q->get() * std::pow (1.12f, dir));
                q->endGesture();
            }
            else
            {
                auto* s = host.getParam (pid (node, "Slope"));
                s->beginGesture();
                s->set (s->get() + dir);
                s->endGesture();
            }

            refresh();
        }

    private:
        struct ControlSet
        {
            std::unique_ptr<ChoiceBox> on, mode;
            std::unique_ptr<Knob> freq, gain, q;

            std::vector<juce::Component*> all()
            {
                std::vector<juce::Component*> v;

                for (juce::Component* c : { (juce::Component*) on.get(), (juce::Component*) mode.get(), (juce::Component*) freq.get(),
                                            (juce::Component*) gain.get(), (juce::Component*) q.get() })
                    if (c != nullptr)
                        v.push_back (c);

                return v;
            }
        };

        juce::Rectangle<int> stripArea() const          { return getLocalBounds().removeFromBottom (128); }
        juce::Rectangle<int> graphArea() const          { return getLocalBounds().withTrimmedBottom (136); }
        juce::Rectangle<int> bandButtonsArea() const    { return stripArea().reduced (8, 6).removeFromTop (24); }

        float freqToX (float f) const
        {
            auto a = graphArea().toFloat();
            return a.getX() + a.getWidth() * std::log (juce::jmax (1.0f, f) / 20.0f) / std::log (1000.0f);
        }

        float xToFreq (float x) const
        {
            auto a = graphArea().toFloat();
            return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - a.getX()) / a.getWidth()));
        }

        float dbToY (float db) const
        {
            auto a = graphArea().toFloat().reduced (0.0f, 10.0f);
            return a.getCentreY() - juce::jlimit (-20.0f, 20.0f, db) / 18.0f * (a.getHeight() * 0.5f);
        }

        float yToDb (float y) const
        {
            auto a = graphArea().toFloat().reduced (0.0f, 10.0f);
            return (a.getCentreY() - y) / (a.getHeight() * 0.5f) * 18.0f;
        }

        float spectrumToY (float db) const
        {
            auto a = graphArea().toFloat();
            return a.getBottom() - juce::jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f) * a.getHeight();
        }

        BandValues bandValues (int b) const
        {
            BandValues v;
            auto get = [this, b] (const char* what, float def)
            {
                auto* p = const_cast<EditorHost&> (host).getParam (pid (b, what));
                return p != nullptr ? p->get() : def;
            };

            v.on = get ("On", 0.0f) > 0.5f;
            v.freq = get ("Freq", 1000.0f);
            v.gain = get ("Gain", 0.0f);
            v.q = get ("Q", 0.71f);
            v.type = juce::roundToInt (get ("Type", 0.0f));
            v.slope = juce::roundToInt (get ("Slope", 3.0f));
            return v;
        }

        juce::Point<float> nodePosition (int b) const
        {
            const auto v = bandValues (b);
            return { freqToX (v.freq), dbToY (hasGain (bandInfos[b].kind) ? v.gain : 0.0f) };
        }

        int findNode (juce::Point<float> p) const
        {
            if (nodePosition (selected).getDistanceFrom (p) < 11.0f)
                return selected;

            int best = -1;
            float bestDistance = 11.0f;

            for (int b = 0; b < 8; ++b)
            {
                const float d = nodePosition (b).getDistanceFrom (p);

                if (d < bestDistance)
                {
                    best = b;
                    bestDistance = d;
                }
            }

            return best;
        }

        void toggleBand (int b)
        {
            auto* on = host.getParam (pid (b, "On"));
            on->beginGesture();
            on->set (on->get() > 0.5f ? 0.0f : 1.0f);
            on->endGesture();
            refresh();
        }

        void showBandMenu (int b)
        {
            juce::PopupMenu m;
            const bool on = bandValues (b).on;
            m.addItem (on ? "Éteindre la bande"_fr : "Allumer la bande", [this, b] { toggleBand (b); });

            if (hasGain (bandInfos[b].kind))
                m.addItem ("Gain à 0 dB"_fr, [this, b]
                {
                    auto* g = host.getParam (pid (b, "Gain"));
                    g->beginGesture();
                    g->set (0.0f);
                    g->endGesture();
                });

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        bool analyzerOn() const
        {
            auto* p = const_cast<EditorHost&> (host).getParam ("analyzer");
            return p != nullptr && p->get() > 0.5f;
        }

        void updateSpectrum()
        {
            auto* fifo = host.getAnalyzer();

            if (fifo == nullptr)
                return;

            float temp[4096];
            int got = 0, received = 0;

            while ((got = fifo->pull (temp, 4096)) > 0)
            {
                for (int i = 0; i < got; ++i)
                {
                    input[(size_t) writePos] = temp[i];
                    writePos = (writePos + 1) % fftSize;
                }

                received += got;
                newSamples += got;
            }

            if (newSamples < fftSize / 2)
            {
                if (received == 0)
                    for (auto& s : spectrum)
                        s = juce::jmax (-120.0f, s - 1.0f);    // plus de son : l'analyseur retombe

                return;
            }

            newSamples = 0;
            std::vector<float> work ((size_t) fftSize * 2, 0.0f);

            for (int i = 0; i < fftSize; ++i)
            {
                const float window = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
                work[(size_t) i] = input[(size_t) ((writePos + i) % fftSize)] * window;
            }

            fft.performFrequencyOnlyForwardTransform (work.data());
            const float norm = 4.0f / (float) fftSize;   // une sinusoïde à 0 dBFS ressort à 0 dB

            for (int i = 0; i < fftSize / 2; ++i)
            {
                const float db = gainToDb (work[(size_t) i] * norm);
                auto& s = spectrum[(size_t) i];
                s = db > s ? db : s * 0.75f + db * 0.25f;
            }
        }

        float spectrumAt (float f0, float f1) const
        {
            const double sr = juce::jmax (8000.0, host.getSampleRate());
            const double binWidth = sr / fftSize;
            const int a = juce::jlimit (1, fftSize / 2 - 1, (int) (f0 / binWidth));
            const int b = juce::jlimit (a, fftSize / 2 - 1, (int) (f1 / binWidth));
            float best = -120.0f;

            for (int i = a; i <= b; ++i)
                best = juce::jmax (best, spectrum[(size_t) i]);

            return best;
        }

        void updateCurve()
        {
            std::vector<float> state;

            for (int b = 0; b < 8; ++b)
            {
                const auto v = bandValues (b);
                state.insert (state.end(), { v.on ? 1.0f : 0.0f, v.freq, v.gain, v.q, (float) v.type, (float) v.slope });
            }

            state.push_back ((float) selected);
            state.push_back ((float) getWidth());

            if (state == lastState)
                return;

            lastState = state;
            const double sr = juce::jmax (8000.0, host.getSampleRate());
            constexpr int points = 240;
            curveTotal.assign (points, 0.0f);
            curveBand.assign (points, 0.0f);

            for (int b = 0; b < 8; ++b)
            {
                const auto v = bandValues (b);

                if (! v.on && b != selected)
                    continue;

                Dsp::Coeffs c[4];
                const int n = designBand (b, sr, v, c);

                for (int i = 0; i < points; ++i)
                {
                    const double f = 20.0 * std::pow (1000.0, (double) i / (points - 1));
                    double mag = 1.0;

                    for (int s = 0; s < n; ++s)
                        mag *= c[s].magnitude (juce::jmin (f, 0.499 * sr), sr);

                    const float db = (float) (20.0 * std::log10 (juce::jmax (1.0e-6, mag)));

                    if (v.on)
                        curveTotal[(size_t) i] += db;

                    if (b == selected)
                        curveBand[(size_t) i] = v.on ? db : 0.0f;
                }
            }
        }

        static constexpr int fftSize = 4096;

        EditorHost& host;
        std::array<ControlSet, 8> controls;
        std::unique_ptr<ChoiceBox> analyzerChoice;
        juce::dsp::FFT fft;
        std::vector<float> spectrum, input;
        int writePos = 0, newSamples = 0, selected = 3, dragging = -1;
        std::vector<float> curveTotal, curveBand, lastState;
    };
}

//==============================================================================
const Descriptor& eqDescriptor()
{
    static const Descriptor d = []
    {
        Descriptor d;
        d.xmlType = "docartEq";
        d.name = "DOC ART EQ";
        d.shortName = "EQ";
        d.menuHint = "égaliseur paramétrique + analyseur"_fr;
        d.category = "EQ";
        d.tagline = "8 bandes : coupe-bas et coupe-haut jusqu'à 48 dB/oct, plateaux ou cloches, analyseur de spectre. "
                    "Glisse les poignées, molette = largeur (Q), double-clic = ajouter une bande."_fr;

        const juce::StringArray slopes { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
        const juce::StringArray types { "Plateau", "Cloche" };

        for (int b = 0; b < 8; ++b)
        {
            const auto& info = bandInfos[b];
            const auto name = juce::String::fromUTF8 (info.name);
            const bool defaultOn = info.kind != Kind::highPass && info.kind != Kind::lowPass;
            d.params.push_back (toggle (pid (b, "On"), name + " : allumée"_fr, "BANDE", defaultOn));

            if (hasType (info.kind))
                d.params.push_back (choice (pid (b, "Type"), name + " : forme", "FORME", types, 0));

            if (hasSlope (info.kind))
                d.params.push_back (choice (pid (b, "Slope"), name + " : pente", "PENTE", slopes, info.kind == Kind::highPass ? 3 : 1));

            d.params.push_back (hz (pid (b, "Freq"), name + " : fréquence"_fr, "FRÉQUENCE"_fr, info.minFreq, info.maxFreq, info.defFreq));

            if (hasGain (info.kind))
            {
                d.params.push_back (db (pid (b, "Gain"), name + " : gain", "GAIN", -18.0f, 18.0f, 0.0f));
                auto q = hasType (info.kind) ? plain (pid (b, "Q"), name + " : largeur (Q)", "Q", 0.3f, 4.0f, 0.71f, 2, 1.0f)
                                             : plain (pid (b, "Q"), name + " : largeur (Q)", "Q", 0.1f, 18.0f, 1.0f, 2, 1.5f);
                d.params.push_back (q);
            }
        }

        d.params.push_back (choice ("analyzer", "Analyseur", "ANALYSEUR", { "Arrêt"_fr, "Après l'EQ"_fr, "Avant l'EQ"_fr }, 1));

        d.presets = {
            { "Neutre", {} },
            { "Voix : nettoyer le bas", { { "hpOn", 1 }, { "hpFreq", 80 }, { "hpSlope", 3 }, { "lmGain", -3 }, { "lmFreq", 300 }, { "lmQ", 1.2f } } },
            { "Voix : présence et air"_fr, { { "hpOn", 1 }, { "hpFreq", 90 }, { "hmFreq", 3000 }, { "hmGain", 2.5f }, { "hmQ", 1.0f },
                                             { "highFreq", 12000 }, { "highGain", 2.0f } } },
            { "Voix : moins nasale", { { "hpOn", 1 }, { "hpFreq", 80 }, { "mFreq", 1000 }, { "mGain", -3 }, { "mQ", 2.0f } } },
            { "Voix douce (kizomba, zouk)", { { "hpOn", 1 }, { "hpFreq", 70 }, { "lmFreq", 250 }, { "lmGain", 1 }, { "lmQ", 0.8f },
                                              { "prFreq", 5000 }, { "prGain", -1.5f }, { "highFreq", 10000 }, { "highGain", 1.5f } } },
            { "Beat : de la place pour la voix", { { "hpOn", 1 }, { "hpFreq", 30 }, { "hpSlope", 1 }, { "hmFreq", 2500 }, { "hmGain", -3 },
                                                   { "hmQ", 1.4f } } },
            { "Téléphone"_fr, { { "hpOn", 1 }, { "hpFreq", 400 }, { "lpOn", 1 }, { "lpFreq", 3500 }, { "lpSlope", 3 }, { "mFreq", 1500 },
                             { "mGain", 4 }, { "mQ", 1.0f } } },
            { "Bus : air et clarté"_fr, { { "lowFreq", 100 }, { "lowGain", 1 }, { "highFreq", 12000 }, { "highGain", 2 } } },
        };

        d.createProcessor = [] { return std::make_unique<EqProcessor> (eqDescriptor()); };
        d.createDisplay = [] (EditorHost& h) -> std::unique_ptr<juce::Component> { return std::make_unique<EqDisplay> (h); };
        d.analyzerCapacity = 32768;
        d.width = 960;
        d.height = 540;
        return d;
    }();

    return d;
}

} // namespace Fx
