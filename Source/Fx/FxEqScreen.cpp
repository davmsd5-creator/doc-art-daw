// =============================================================================
//  Les écrans de la famille Égaliseurs (phase 8) : la courbe (mêmes filtres que le son), les poignées à glisser,
//  l'analyseur avant / après avec les fréquences repérées, et les 31 curseurs de l'EQ 31 bandes.
// =============================================================================

#include "Fx/FxEqScreen.h"
#include "Fx/FxCompPro.h"
#include "Fx/FxUi.h"

namespace Fx::Eq
{

namespace
{
    int widthOf (const juce::Font& f, const juce::String& s)     { return juce::GlyphArrangement::getStringWidthInt (f, s); }

    void gestureSet (ParamHandle& p, float v)
    {
        p.beginGesture();
        p.set (juce::jlimit (p.getSpec().min, p.getSpec().max, v));
        p.endGesture();
    }

    juce::String hzText (double f)
    {
        if (f < 1000.0)
            return juce::String (juce::roundToInt (f)) + " Hz";

        return commaNumber ((float) (f / 1000.0), f < 10000.0 ? 2 : 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (",") + " kHz";
    }

    constexpr float specFloor = -96.0f;
}

//==============================================================================
CurveScreen::CurveScreen (EditorHost& h, ScreenSpec s) : host (h), spec (std::move (s))
{
    preRing.assign ((size_t) fftSize, 0.0f);
    postRing.assign ((size_t) fftSize, 0.0f);
    work.assign ((size_t) fftSize * 2, 0.0f);
    window.assign ((size_t) fftSize, 0.0f);
    preShown.assign ((size_t) fftSize / 2 + 1, specFloor);
    postShown.assign ((size_t) fftSize / 2 + 1, specFloor);
    gridPower.assign ((size_t) gridSize, 0.0);

    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / (float) (fftSize - 1));

    setOpaque (false);
}

CurveScreen::~CurveScreen() = default;

const CompPro::ThemeColours& CurveScreen::colours() const     { return theme ? theme() : CompPro::getTheme (0); }

float CurveScreen::value (const juce::String& id) const
{
    auto* p = const_cast<EditorHost&> (host).getParam (id);
    return p != nullptr ? p->get() : 0.0f;
}

void CurveScreen::setParam (const juce::String& id, float v)
{
    if (auto* p = host.getParam (id))
        gestureSet (*p, v);
}

void CurveScreen::gather (std::vector<float>& out) const
{
    auto& d = host.getDescriptor();
    out.resize (d.params.size());

    for (size_t i = 0; i < d.params.size(); ++i)
        out[i] = value (d.params[i].id);
}

int CurveScreen::analyzerMode() const
{
    return spec.spectrum && spec.analyzerId.isNotEmpty() ? juce::roundToInt (value (spec.analyzerId)) : 0;
}

float CurveScreen::responseAt (double f, bool now) const
{
    if (! spec.response)
        return 0.0f;

    std::vector<float> p;
    gather (p);
    return spec.response (p.data(), now ? live.data() : nullptr, f);
}

//==============================================================================
double CurveScreen::freqAt (float x) const
{
    return 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) (x - plot.getX()) / (double) juce::jmax (1.0f, plot.getWidth())));
}

float CurveScreen::xFor (double f) const
{
    return plot.getX() + plot.getWidth() * (float) (std::log (juce::jlimit (20.0, 20000.0, f) / 20.0) / std::log (1000.0));
}

float CurveScreen::yFor (float db) const
{
    return plot.getCentreY() - juce::jlimit (-1.05f, 1.05f, db / spec.rangeDb) * plot.getHeight() * 0.5f;
}

float CurveScreen::dbAt (float y) const
{
    return (plot.getCentreY() - y) / (plot.getHeight() * 0.5f) * spec.rangeDb;
}

double CurveScreen::nodeFreq (int k) const
{
    auto& n = spec.nodes[(size_t) k];

    if (! n.freqChoices.empty())
        return n.freqChoices[(size_t) juce::jlimit (0, (int) n.freqChoices.size() - 1, juce::roundToInt (value (n.freqId)))];

    return value (n.freqId);
}

bool CurveScreen::nodeOn (int k) const
{
    auto& n = spec.nodes[(size_t) k];
    return n.onId.isEmpty() || value (n.onId) > 0.5f;
}

juce::Point<float> CurveScreen::nodePos (int k) const
{
    auto& n = spec.nodes[(size_t) k];
    const double f = nodeFreq (k);
    const float db = n.gainId.isNotEmpty() && ! n.gainOnCurve ? value (n.gainId) : responseAt (f, false);
    return { xFor (f), yFor (db) };
}

int CurveScreen::nodeAt (juce::Point<float> p) const
{
    int best = -1;
    float bestDistance = 12.0f;

    for (int k = 0; k < (int) spec.nodes.size(); ++k)
    {
        const float d = nodePos (k).getDistanceFrom (p);

        // la bande choisie passe devant les autres
        if (d < bestDistance || (d < 12.0f && selectedBand && spec.nodes[(size_t) k].band == selectedBand()))
        {
            best = k;
            bestDistance = d;
        }
    }

    return best;
}

//==============================================================================
void CurveScreen::resized()
{
    plot = getLocalBounds().toFloat().reduced (8.0f, 6.0f).withTrimmedBottom (14.0f).withTrimmedRight (30.0f);
}

void CurveScreen::tick()
{
    // Ce que l'effet envoie : gains des bandes dynamiques, hauteur suivie...
    auto& m = host.getMeters();

    for (size_t i = 0; i < live.size(); ++i)
        live[i] = m.values[i].load (std::memory_order_relaxed);

    pullAnalyzer();
    repaint();
}

void CurveScreen::pullAnalyzer()
{
    auto* fifo = host.getAnalyzer();

    if (fifo == nullptr || ! spec.spectrum)
        return;

    float buf[2048];
    float before[1024];
    int got, total = 0;

    while ((got = fifo->pull (buf, 2048)) > 0)
    {
        int nb = 0;

        for (int i = 0; i + 1 < got; i += 2)
        {
            preRing[(size_t) ringPos] = buf[i];
            postRing[(size_t) ringPos] = buf[i + 1];
            ringPos = (ringPos + 1) & (fftSize - 1);
            before[nb++] = buf[i];
        }

        receivedBefore (before, nb);
        total += got / 2;

        if (got < 2048)
            break;
    }

    sinceFft += total;

    const int mode = analyzerMode();

    if (sinceFft < 512)
    {
        // Plus rien n'arrive : le spectre retombe doucement
        for (auto* shown : { &preShown, &postShown })
            for (auto& v : *shown)
                v = juce::jmax (specFloor, v - 1.5f);

        return;
    }

    sinceFft = 0;
    haveSpectrum = true;
    const double sr = juce::jmax (8000.0, host.getSampleRate());

    auto analyse = [this] (const std::vector<float>& ring, std::vector<float>& shown, std::vector<double>* grid, double rate)
    {
        std::fill (work.begin(), work.end(), 0.0f);

        for (int i = 0; i < fftSize; ++i)
            work[(size_t) i] = ring[(size_t) ((ringPos + i) & (fftSize - 1))] * window[(size_t) i];

        fft.performFrequencyOnlyForwardTransform (work.data(), true);

        for (int b = 0; b <= fftSize / 2; ++b)
        {
            const float db = gainToDb (work[(size_t) b] * (4.0f / fftSize));
            shown[(size_t) b] = juce::jmax (db, shown[(size_t) b] - 1.2f);
        }

        if (grid != nullptr)
        {
            const double binHz = rate / fftSize;

            for (int g = 0; g < gridSize; ++g)
            {
                const double f = gridFreq (g);
                const int b0 = juce::jmax (1, (int) std::ceil (f * std::pow (2.0, -1.0 / 48.0) / binHz));
                const int b1 = (int) std::floor (f * std::pow (2.0, 1.0 / 48.0) / binHz);
                double sum = 0.0;
                int count = 0;

                for (int b = b0; b <= b1 && b < fftSize / 2; ++b, ++count)
                {
                    const double a = work[(size_t) b] * (4.0 / fftSize);
                    sum += a * a;
                }

                if (count == 0)
                {
                    const double a = work[(size_t) juce::jlimit (1, fftSize / 2 - 1, (int) std::round (f / binHz))] * (4.0 / fftSize);
                    sum = a * a;
                    count = 1;
                }

                (*grid)[(size_t) g] = (*grid)[(size_t) g] * 0.9 + 0.1 * (sum / count);
            }
        }
    };

    analyse (preRing, preShown, mode == 2 ? &gridPower : nullptr, sr);
    analyse (postRing, postShown, mode != 2 ? &gridPower : nullptr, sr);

    if (++peakTicks >= 6)
    {
        peakTicks = 0;
        std::vector<float> db ((size_t) gridSize);

        for (int g = 0; g < gridSize; ++g)
            db[(size_t) g] = (float) (10.0 * std::log10 (gridPower[(size_t) g] + 1.0e-14));

        peaks = *std::max_element (db.begin(), db.end()) > -80.0f ? findPeaks (db) : std::vector<Peak>();
    }
}

//==============================================================================
void CurveScreen::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff0d0e11));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    paintGrid (g);

    if (analyzerMode() != 0)
    {
        paintSpectrum (g);
        paintPeaks (g);
    }

    paintCurves (g);
    paintNodes (g);
    paintOverlay (g);

    if (spec.hint.isNotEmpty())
    {
        auto font = Theme::font (10.5f);
        g.setFont (font);
        g.setColour (Theme::textFaint);
        const auto r = plot.withTrimmedTop (plot.getHeight() - 15.0f).reduced (4.0f, 0.0f);

        if (widthOf (font, spec.hint) < (int) r.getWidth())
            g.drawText (spec.hint, r, juce::Justification::centredLeft, false);
    }
}

void CurveScreen::paintGrid (juce::Graphics& g)
{
    g.setFont (Theme::font (10.0f));

    for (double f : { 30.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = xFor (f);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (Theme::textFaint);
        g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + " k" : juce::String ((int) f),
                    juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 1.0f, 40.0f, 12.0f), juce::Justification::centred, false);
    }

    const int step = spec.rangeDb > 20.0f ? 12 : 6;

    for (int db = -(int) spec.rangeDb / step * step; db <= (int) spec.rangeDb; db += step)
    {
        const float y = yFor ((float) db);
        g.setColour (juce::Colours::white.withAlpha (db == 0 ? 0.14f : 0.05f));
        g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (Theme::textFaint);
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (plot.getRight() + 3.0f, y - 6.0f, 27.0f, 12.0f),
                    juce::Justification::centredLeft, false);
    }
}

void CurveScreen::paintSpectrum (juce::Graphics& g)
{
    if (! haveSpectrum)
        return;

    const int mode = analyzerMode();
    const double sr = juce::jmax (8000.0, host.getSampleRate()), binHz = sr / fftSize;
    auto specY = [this] (float db) { return plot.getBottom() - juce::jlimit (0.0f, 1.0f, (db - specFloor) / -specFloor) * plot.getHeight(); };

    auto pathOf = [&] (const std::vector<float>& shown)
    {
        juce::Path p;
        p.startNewSubPath (plot.getX(), plot.getBottom());

        for (float x = plot.getX(); x <= plot.getRight(); x += 2.0f)
        {
            const int b0 = juce::jlimit (1, fftSize / 2, (int) (freqAt (x) / binHz));
            const int b1 = juce::jlimit (b0, fftSize / 2, (int) (freqAt (x + 2.0f) / binHz));
            float db = specFloor;

            for (int b = b0; b <= b1; ++b)
                db = juce::jmax (db, shown[(size_t) b]);

            p.lineTo (x, specY (db));
        }

        p.lineTo (plot.getRight(), plot.getBottom());
        p.closeSubPath();
        return p;
    };

    const auto& t = colours();

    if (mode == 2 || mode == 3)
    {
        const auto p = pathOf (preShown);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillPath (p);
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    if (mode == 1 || mode == 3)
    {
        const auto p = pathOf (postShown);
        g.setColour (t.accent.withAlpha (0.13f));
        g.fillPath (p);
        g.setColour (t.accent.withAlpha (0.45f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
}

void CurveScreen::paintPeaks (juce::Graphics& g)
{
    peakMarks.clear();
    const auto& t = colours();
    auto font = Theme::font (10.0f, true);
    g.setFont (font);
    std::vector<juce::Rectangle<float>> used;

    for (auto& p : peaks)
    {
        const float x = xFor (p.freq);
        const float y = plot.getBottom() - juce::jlimit (0.0f, 1.0f, (p.db - specFloor) / -specFloor) * plot.getHeight();
        const auto colour = p.resonance ? t.reduction : Theme::textDim;
        juce::Path tri;
        tri.addTriangle (x - 4.0f, y - 9.0f, x + 4.0f, y - 9.0f, x, y - 3.0f);
        g.setColour (colour);
        g.fillPath (tri);

        const auto text = hzText (p.freq) + (p.resonance ? " !" : "");
        const float w = (float) widthOf (font, text) + 6.0f;
        auto r = juce::Rectangle<float> (x - w * 0.5f, juce::jmax (plot.getY(), y - 23.0f), w, 13.0f);
        r = r.withX (juce::jlimit (plot.getX(), plot.getRight() - w, r.getX()));
        bool clash = false;

        for (auto& u : used)
            clash = clash || u.intersects (r);

        if (! clash)
        {
            used.push_back (r);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (colour);
            g.drawText (text, r, juce::Justification::centred, false);
        }

        peakMarks.push_back ({ r.getUnion (juce::Rectangle<float> (x - 6.0f, y - 11.0f, 12.0f, 10.0f)), p });
    }
}

void CurveScreen::paintCurves (juce::Graphics& g)
{
    if (! spec.response)
        return;

    const auto& t = colours();
    std::vector<float> p;
    gather (p);
    const bool moving = spec.moves && spec.moves (p.data());
    juce::Path still, now;
    const int points = juce::jmax (80, (int) plot.getWidth() / 2);

    for (int k = 0; k <= points; ++k)
    {
        const float x = plot.getX() + plot.getWidth() * (float) k / (float) points;
        const double f = freqAt (x);
        const float y0 = yFor (spec.response (p.data(), nullptr, f));
        const float y1 = moving ? yFor (spec.response (p.data(), live.data(), f)) : y0;

        if (k == 0) { still.startNewSubPath (x, y0); now.startNewSubPath (x, y1); }
        else        { still.lineTo (x, y0); now.lineTo (x, y1); }
    }

    // Une ombre sous la courbe, de la ligne 0 dB à la courbe
    juce::Path fill (moving ? now : still);
    fill.lineTo (plot.getRight(), yFor (0.0f));
    fill.lineTo (plot.getX(), yFor (0.0f));
    fill.closeSubPath();
    g.setColour (t.curve.withAlpha (0.10f));
    g.fillPath (fill);

    if (moving)
    {
        juce::Path dashed;
        const float dashes[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, still, dashes, 2);
        g.setColour (t.curve.withAlpha (0.5f));
        g.fillPath (dashed);
    }

    g.setColour (t.curve);
    g.strokePath (moving ? now : still, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

std::vector<juce::Rectangle<float>> CurveScreen::labelRects() const
{
    std::vector<juce::Rectangle<float>> out;
    auto font = Theme::font (10.5f, true);

    for (int k = 0; k < (int) spec.nodes.size(); ++k)
    {
        const auto pos = nodePos (k);
        const float w = (float) widthOf (font, spec.nodes[(size_t) k].label) + 4.0f, r = 8.0f;
        const juce::Rectangle<float> above (pos.x - w * 0.5f, pos.y - r - 15.0f, w, 13.0f), below (pos.x - w * 0.5f, pos.y + r + 2.0f, w, 13.0f);
        auto fits = [&] (juce::Rectangle<float> c)
        {
            if (! plot.contains (c))
                return false;

            for (auto& o : out)
                if (o.intersects (c))
                    return false;

            return true;
        };

        juce::Rectangle<float> chosen = pos.y > plot.getY() + 22.0f ? above : below;

        for (auto c : { above, below, above.translated (w * 0.5f + r + 2.0f, 13.0f), above.translated (-(w * 0.5f + r + 2.0f), 13.0f),
                        below.translated (0.0f, 14.0f), above.translated (0.0f, -14.0f) })
            if (fits (c))
            {
                chosen = c;
                break;
            }

        out.push_back (chosen);
    }

    return out;
}

void CurveScreen::paintNodes (juce::Graphics& g)
{
    const auto& t = colours();
    const int chosen = selectedBand ? selectedBand() : -1;
    auto font = Theme::font (10.5f, true);
    g.setFont (font);
    const auto rects = labelRects();

    for (int k = 0; k < (int) spec.nodes.size(); ++k)
    {
        auto& n = spec.nodes[(size_t) k];
        const auto pos = nodePos (k);
        const bool on = nodeOn (k), hot = k == dragging || k == hover || (n.band >= 0 && n.band == chosen);
        const float r = hot ? 8.0f : 6.5f;

        g.setColour ((on ? n.colour : juce::Colour (0xff55575e)).withAlpha (hot ? 1.0f : 0.85f));
        g.fillEllipse (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (pos.x - r, pos.y - r, r * 2.0f, r * 2.0f, 1.2f);

        if (n.band >= 0 && n.band == chosen)
        {
            g.setColour (t.accent);
            g.drawEllipse (pos.x - r - 3.0f, pos.y - r - 3.0f, (r + 3.0f) * 2.0f, (r + 3.0f) * 2.0f, 1.4f);
        }

        g.setColour (on ? Theme::text : Theme::textFaint);
        g.drawText (n.label, rects[(size_t) k], juce::Justification::centred, false);
    }

    // La bande sous la souris : ses valeurs
    const int shownNode = dragging >= 0 ? dragging : hover;

    if (shownNode >= 0)
    {
        auto& n = spec.nodes[(size_t) shownNode];
        juce::String text = n.label + " : " + hzText (nodeFreq (shownNode));

        if (n.gainId.isNotEmpty())
            if (auto* p = const_cast<EditorHost&> (host).getParam (n.gainId))
                text << "  " << p->getText();

        if (n.qId.isNotEmpty())
            if (auto* p = const_cast<EditorHost&> (host).getParam (n.qId))
                text << "  Q " << p->getText();

        auto f = Theme::font (11.5f, true);
        g.setFont (f);
        const float w = (float) widthOf (f, text) + 12.0f;
        const juce::Rectangle<float> r (plot.getX() + 4.0f, plot.getY() + 4.0f, w, 18.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Theme::text);
        g.drawText (text, r, juce::Justification::centred, false);
    }
}

//==============================================================================
void CurveScreen::mouseDown (const juce::MouseEvent& e)
{
    if (auto* parent = getParentComponent())
        parent->grabKeyboardFocus();

    if (overlayMouseDown (e))
        return;

    const int k = nodeAt (e.position);

    if (k < 0)
    {
        for (auto& [r, p] : peakMarks)
            if (r.contains (e.position) && p.resonance)
            {
                resonanceClicked (p);
                if (changed) changed();
                return;
            }

        return;
    }

    auto& n = spec.nodes[(size_t) k];

    if (n.band >= 0 && selectBand)
        selectBand (n.band);

    if (e.mods.isPopupMenu())
    {
        showNodeMenu (k);
        return;
    }

    dragging = k;
    dragOrigin = e.position;
    dragFreqStart = value (n.freqId);
    dragGainStart = n.gainId.isNotEmpty() ? value (n.gainId) : 0.0f;

    for (auto& id : { n.freqId, n.gainId })
        if (id.isNotEmpty())
            if (auto* p = host.getParam (id))
                p->beginGesture();
}

void CurveScreen::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;

    auto& n = spec.nodes[(size_t) dragging];
    const bool fine = e.mods.isShiftDown();
    const float dx = e.position.x - dragOrigin.x, dy = e.position.y - dragOrigin.y;

    // Fréquence : la souris (Maj = fin) ; un choix : le plus proche
    if (auto* p = host.getParam (n.freqId))
    {
        if (! n.freqChoices.empty())
        {
            const double target = fine ? n.freqChoices[(size_t) juce::jlimit (0, (int) n.freqChoices.size() - 1, juce::roundToInt (dragFreqStart))]
                                           * std::pow (2.0, dx / plot.getWidth() * 2.0)
                                       : freqAt (e.position.x);
            int best = 0;

            for (int c = 1; c < (int) n.freqChoices.size(); ++c)
                if (std::abs (std::log (n.freqChoices[(size_t) c] / target)) < std::abs (std::log (n.freqChoices[(size_t) best] / target)))
                    best = c;

            p->set ((float) best);
        }
        else
        {
            const double f = fine ? dragFreqStart * std::pow (2.0, dx / plot.getWidth() * 2.0) : freqAt (e.position.x);
            p->set (juce::jlimit (p->getSpec().min, p->getSpec().max, (float) f));
        }
    }

    // Gain : la souris (absolu) ; Maj = fin ; posé sur la courbe : en relatif
    if (n.gainId.isNotEmpty())
        if (auto* p = host.getParam (n.gainId))
        {
            const auto& s = p->getSpec();
            float v;

            if (n.gainOnCurve)
                v = dragGainStart - (n.invertGain ? -dy : dy) * (s.max - s.min) / (plot.getHeight() * 0.6f) * (fine ? 0.2f : 1.0f);
            else if (fine)
                v = dragGainStart - dy * (2.0f * spec.rangeDb / plot.getHeight()) * 0.2f;
            else
                v = dbAt (e.position.y);

            p->set (juce::jlimit (s.min, s.max, v));
        }

    if (changed)
        changed();
}

void CurveScreen::mouseUp (const juce::MouseEvent&)
{
    if (dragging >= 0)
    {
        auto& n = spec.nodes[(size_t) dragging];

        for (auto& id : { n.freqId, n.gainId })
            if (id.isNotEmpty())
                if (auto* p = host.getParam (id))
                    p->endGesture();
    }

    dragging = -1;
}

void CurveScreen::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int k = nodeAt (e.position);

    if (k >= 0)
    {
        auto& n = spec.nodes[(size_t) k];

        if (n.onId.isNotEmpty())
            setParam (n.onId, nodeOn (k) ? 0.0f : 1.0f);
        else if (n.gainId.isNotEmpty())
            if (auto* p = host.getParam (n.gainId))
                gestureSet (*p, p->getSpec().def);
    }
    else if (plot.contains (e.position))
    {
        doubleClickEmpty (freqAt (e.position.x), dbAt (e.position.y));
    }

    if (changed)
        changed();
}

void CurveScreen::mouseMove (const juce::MouseEvent& e)
{
    const int k = nodeAt (e.position);

    if (k != hover)
    {
        hover = k;
        repaint();
    }

    bool overPeak = false;

    for (auto& [r, p] : peakMarks)
        overPeak = overPeak || (p.resonance && r.contains (e.position));

    setMouseCursor (k >= 0 ? juce::MouseCursor::DraggingHandCursor : overPeak ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void CurveScreen::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    int k = nodeAt (e.position);

    if (k < 0 && selectedBand)
        for (int i = 0; i < (int) spec.nodes.size(); ++i)
            if (spec.nodes[(size_t) i].band == selectedBand() && e.position.getDistanceFrom (nodePos (i)) < 60.0f)
                k = i;

    if (k < 0)
        return;

    auto& n = spec.nodes[(size_t) k];
    const float delta = (w.deltaY + w.deltaX) * (e.mods.isShiftDown() ? 0.25f : 1.0f);

    if (n.qId.isNotEmpty())
    {
        // Une largeur (Q) : par multiplication ; un autre réglage (0 à 10...) : par pas
        if (auto* p = host.getParam (n.qId))
            gestureSet (*p, p->getSpec().min > 0.0f ? p->get() * std::pow (2.0f, delta * 1.5f)
                                                    : p->get() + delta * (p->getSpec().max - p->getSpec().min) * 0.1f);
    }
    else if (n.gainId.isNotEmpty() && n.gainOnCurve)
    {
        if (auto* p = host.getParam (n.gainId))
            gestureSet (*p, p->get() + delta * (p->getSpec().max - p->getSpec().min) * 0.1f);
    }

    if (changed)
        changed();
}

void CurveScreen::showNodeMenu (int k)
{
    auto& n = spec.nodes[(size_t) k];
    juce::PopupMenu m;

    if (n.onId.isNotEmpty())
        m.addItem (nodeOn (k) ? "Éteindre la bande (double-clic)"_fr : "Allumer la bande (double-clic)", [this, id = n.onId, on = nodeOn (k)]
        {
            setParam (id, on ? 0.0f : 1.0f);
            if (changed) changed();
        });

    if (n.gainId.isNotEmpty())
        m.addItem (n.gainOnCurve ? "Remettre à zéro"_fr : "Gain à 0 dB"_fr, [this, id = n.gainId]
        {
            if (auto* p = host.getParam (id))
                gestureSet (*p, p->getSpec().def);
            if (changed) changed();
        });

    addNodeMenuItems (k, m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

//==============================================================================
bool CurveScreen::action (const juce::String& a)
{
    // node:k:freq:gain = glisser la poignée k jusqu'à cette fréquence et ce gain (comme à la souris)
    if (a.startsWith ("node:"))
    {
        juce::StringArray parts;
        parts.addTokens (a, ":", {});
        const int k = parts[1].getIntValue();

        if (! juce::isPositiveAndBelow (k, (int) spec.nodes.size()) || parts.size() < 4)
            return false;

        const auto from = nodePos (k);
        const juce::Point<float> to (xFor (parts[2].getDoubleValue()), yFor (parts[3].getFloatValue()));
        auto mods = juce::ModifierKeys();
        const auto time = juce::Time::getCurrentTime();
        juce::MouseEvent down (juce::Desktop::getInstance().getMainMouseSource(), from, mods, 1.0f, 0, 0, 0, 0, this, this, time, from, time, 1, false);
        juce::MouseEvent drag (juce::Desktop::getInstance().getMainMouseSource(), to, mods.withFlags (juce::ModifierKeys::leftButtonModifier),
                               1.0f, 0, 0, 0, 0, this, this, time, from, time, 1, false);
        mouseDown (down);
        mouseDrag (drag);
        mouseUp (drag);
        return dragging < 0;
    }

    if (a.startsWith ("dblnode:"))
    {
        const int k = a.fromFirstOccurrenceOf (":", false, false).getIntValue();

        if (! juce::isPositiveAndBelow (k, (int) spec.nodes.size()))
            return false;

        const auto pos = nodePos (k);
        const auto time = juce::Time::getCurrentTime();
        mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, {}, 1.0f, 0, 0, 0, 0, this, this, time, pos, time, 2, false));
        return true;
    }

    if (a.startsWith ("wheel:"))
    {
        juce::StringArray parts;
        parts.addTokens (a, ":", {});
        const int k = parts[1].getIntValue();

        if (! juce::isPositiveAndBelow (k, (int) spec.nodes.size()))
            return false;

        const auto pos = nodePos (k);
        juce::MouseWheelDetails w {};
        w.deltaY = parts[2].getFloatValue();
        const auto time = juce::Time::getCurrentTime();
        mouseWheelMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, {}, 1.0f, 0, 0, 0, 0, this, this, time, pos, time, 0, false), w);
        return true;
    }

    if (a == "tick")
    {
        tick();
        return true;
    }

    return false;
}

juce::String CurveScreen::state (const juce::String& what)
{
    if (what.startsWith ("response:"))      return juce::String (responseAt (what.fromFirstOccurrenceOf (":", false, false).getDoubleValue(), false), 3);
    if (what.startsWith ("live:"))          return juce::String (responseAt (what.fromFirstOccurrenceOf (":", false, false).getDoubleValue(), true), 3);
    if (what == "nodes")                    return juce::String ((int) spec.nodes.size());
    if (what == "spectrum")                 return haveSpectrum ? "1" : "0";

    if (what == "peaks")
    {
        juce::StringArray list;

        for (auto& p : peaks)
            list.add (juce::String (p.freq, 1) + (p.resonance ? "!" : ""));

        return list.joinIntoString (" ");
    }

    if (what == "overlaps" || what == "overlapsDetail")
    {
        // Les étiquettes des poignées : aucune trop longue, aucune hors de l'écran, aucune sur une autre
        juce::StringArray detail;
        auto font = Theme::font (10.5f, true);
        const auto rects = labelRects();

        for (int k = 0; k < (int) spec.nodes.size(); ++k)
        {
            const auto& label = spec.nodes[(size_t) k].label;

            if (widthOf (font, label) > 70 || ! plot.contains (rects[(size_t) k]))
                detail.add (label);

            for (int o = 0; o < k; ++o)
                if (rects[(size_t) o].intersects (rects[(size_t) k]))
                    detail.add (spec.nodes[(size_t) o].label + " / " + label);
        }

        return what == "overlaps" ? juce::String (detail.size()) : detail.joinIntoString (", ");
    }

    return {};
}

//==============================================================================
//  EQ 31 bandes
//==============================================================================
GraphicScreen::GraphicScreen (EditorHost& h, juce::StringArray gainIds, std::vector<float> f, juce::String range,
                              std::function<float (const float*, double)> resp)
    : host (h), ids (std::move (gainIds)), freqs (std::move (f)), rangeId (std::move (range)), response (std::move (resp))
{
}

float GraphicScreen::value (const juce::String& id) const
{
    auto* p = const_cast<EditorHost&> (host).getParam (id);
    return p != nullptr ? p->get() : 0.0f;
}

float GraphicScreen::maxGain() const
{
    return rangeId.isNotEmpty() && value (rangeId) < 0.5f ? 6.0f : 12.0f;
}

void GraphicScreen::resized()
{
    auto r = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
    labels = r.removeFromBottom (26.0f);
    area = r.withTrimmedRight (30.0f).withTrimmedTop (16.0f);
}

int GraphicScreen::columnAt (float x) const
{
    return juce::jlimit (0, ids.size() - 1, (int) ((x - area.getX()) / area.getWidth() * (float) ids.size()));
}

float GraphicScreen::yForGain (float db) const
{
    return area.getCentreY() - juce::jlimit (-1.0f, 1.0f, db / maxGain()) * area.getHeight() * 0.5f;
}

float GraphicScreen::gainForY (float y) const
{
    return juce::jlimit (-1.0f, 1.0f, (area.getCentreY() - y) / (area.getHeight() * 0.5f)) * maxGain();
}

/** `db` : le gain affiché (selon la plage) ; le réglage enregistré va de -12 à +12. */
void GraphicScreen::setGain (int k, float db, bool)
{
    if (auto* p = host.getParam (ids[k]))
    {
        if (std::find (touched.begin(), touched.end(), k) == touched.end())
        {
            touched.push_back (k);
            p->beginGesture();
        }

        p->set (juce::jlimit (-12.0f, 12.0f, db * 12.0f / maxGain()));
    }
}

void GraphicScreen::paint (juce::Graphics& g)
{
    const auto& t = theme ? theme() : CompPro::getTheme (0);
    g.setColour (juce::Colour (0xff0d0e11));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    const float maxDb = maxGain();
    g.setFont (Theme::font (10.0f));

    for (float db : { -maxDb, -maxDb / 2.0f, 0.0f, maxDb / 2.0f, maxDb })
    {
        const float y = yForGain (db);
        g.setColour (juce::Colours::white.withAlpha (db == 0.0f ? 0.16f : 0.05f));
        g.drawHorizontalLine ((int) y, area.getX(), area.getRight());
        g.setColour (Theme::textFaint);
        g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (area.getRight() + 3.0f, y - 6.0f, 27.0f, 12.0f),
                    juce::Justification::centredLeft, false);
    }

    const float colW = area.getWidth() / (float) ids.size();
    auto labelFont = Theme::font (10.0f);

    for (int k = 0; k < ids.size(); ++k)
    {
        const float cx = area.getX() + colW * ((float) k + 0.5f);
        const float gain = value (ids[k]) * maxDb / 12.0f;
        const bool hot = k == hover || k == lastColumn;

        // La glissière, et la part réglée (du 0 au curseur)
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRoundedRectangle (cx - 1.5f, area.getY(), 3.0f, area.getHeight(), 1.5f);
        const float y0 = yForGain (0.0f), y1 = yForGain (gain);
        g.setColour ((gain < 0.0f ? t.reduction : t.accent).withAlpha (0.55f));
        g.fillRect (juce::Rectangle<float> (cx - 2.0f, juce::jmin (y0, y1), 4.0f, std::abs (y1 - y0)));

        // Le curseur
        const float w = juce::jmin (18.0f, colW * 0.75f);
        g.setColour (hot ? t.accent : juce::Colour (0xffd9d9dd));
        g.fillRoundedRectangle (cx - w * 0.5f, y1 - 4.0f, w, 8.0f, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawHorizontalLine ((int) y1, cx - w * 0.5f + 2.0f, cx + w * 0.5f - 2.0f);

        // La fréquence, une sur deux par ligne
        const float f = freqs[(size_t) k];
        juce::String text = f < 1000.0f ? juce::String ((int) std::round (f))
                                        : commaNumber (f / 1000.0f, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (",") + "k";
        g.setFont (labelFont);
        g.setColour (hot ? Theme::text : Theme::textFaint);
        const float ly = labels.getY() + ((k % 2) == 0 ? 0.0f : 13.0f);
        g.drawText (text, juce::Rectangle<float> (cx - colW, ly, colW * 2.0f, 13.0f), juce::Justification::centred, false);
    }

    // La vraie courbe (les bandes voisines se mélangent un peu, comme sur un vrai égaliseur graphique)
    if (response)
    {
        std::vector<float> p;
        auto& d = host.getDescriptor();
        p.resize (d.params.size());

        for (size_t i = 0; i < d.params.size(); ++i)
            p[i] = value (d.params[i].id);

        juce::Path curve;

        for (float x = area.getX(); x <= area.getRight(); x += 2.0f)
        {
            // Même placement que les curseurs : les centres de colonne sont aux fréquences des bandes
            const float pos = (x - area.getX()) / colW - 0.5f;
            const int k0 = juce::jlimit (0, (int) freqs.size() - 2, (int) std::floor (pos));
            const float frac = juce::jlimit (-0.5f, 1.5f, pos - (float) k0);
            const double f = freqs[(size_t) k0] * std::pow ((double) freqs[(size_t) k0 + 1] / freqs[(size_t) k0], (double) frac);
            const float y = yForGain (response (p.data(), juce::jlimit (15.0, 22000.0, f)));

            if (x == area.getX())   curve.startNewSubPath (x, y);
            else                    curve.lineTo (x, y);
        }

        g.setColour (t.curve.withAlpha (0.9f));
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // La valeur du curseur sous la souris
    const int shown = lastColumn >= 0 ? lastColumn : hover;

    if (shown >= 0)
    {
        auto f = Theme::font (11.5f, true);
        const float fr = freqs[(size_t) shown];
        const auto text = (fr < 1000.0f ? juce::String ((int) std::round (fr)) + " Hz" : commaNumber (fr / 1000.0f, 2) + " kHz")
                        + " : " + (value (ids[shown]) >= 0.0f ? "+" : "") + commaNumber (value (ids[shown]) * maxDb / 12.0f, 1) + " dB";
        g.setFont (f);
        const float w = (float) widthOf (f, text) + 12.0f;
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (area.getX(), area.getY() - 16.0f, w, 15.0f, 4.0f);
        g.setColour (Theme::text);
        g.drawText (text, juce::Rectangle<float> (area.getX(), area.getY() - 16.0f, w, 15.0f), juce::Justification::centred, false);
    }
}

void GraphicScreen::mouseDown (const juce::MouseEvent& e)
{
    if (auto* parent = getParentComponent())
        parent->grabKeyboardFocus();

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem ("Tout à 0 dB (à plat)"_fr, [this] { resetAll (false); });
        m.addItem ("Inverser la courbe", [this] { resetAll (true); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        return;
    }

    const int k = columnAt (e.position.x);
    lastColumn = k;
    touched.clear();

    if (e.mods.isShiftDown())
    {
        fineColumn = k;
        fineStart = value (ids[k]) * maxGain() / 12.0f;
        setGain (k, fineStart, false);
    }
    else
    {
        fineColumn = -1;
        painting = true;
        setGain (k, gainForY (e.position.y), false);
    }

    if (changed)
        changed();
}

void GraphicScreen::mouseDrag (const juce::MouseEvent& e)
{
    if (fineColumn >= 0)
    {
        setGain (fineColumn, fineStart - (float) e.getDistanceFromDragStartY() * maxGain() * 2.0f / area.getHeight() * 0.2f, false);
    }
    else if (painting)
    {
        // En travers : chaque colonne traversée prend la hauteur de la souris (on dessine la courbe)
        const int k = columnAt (e.position.x);
        const int from = lastColumn < 0 ? k : lastColumn;

        for (int c = juce::jmin (from, k); c <= juce::jmax (from, k); ++c)
            setGain (c, gainForY (e.position.y), false);

        lastColumn = k;
    }

    if (changed)
        changed();
}

void GraphicScreen::mouseUp (const juce::MouseEvent&)
{
    for (int k : touched)
        if (auto* p = host.getParam (ids[k]))
            p->endGesture();

    touched.clear();
    painting = false;
    fineColumn = -1;
    lastColumn = -1;
}

void GraphicScreen::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto* p = host.getParam (ids[columnAt (e.position.x)]))
        gestureSet (*p, 0.0f);

    if (changed)
        changed();
}

void GraphicScreen::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int k = columnAt (e.position.x);

    if (auto* p = host.getParam (ids[k]))
        gestureSet (*p, p->get() + (w.deltaY + w.deltaX) * (e.mods.isShiftDown() ? 1.0f : 4.0f) * 12.0f / maxGain());

    if (changed)
        changed();
}

void GraphicScreen::mouseMove (const juce::MouseEvent& e)
{
    const int k = area.withBottom (labels.getBottom()).contains (e.position) ? columnAt (e.position.x) : -1;

    if (k != hover)
    {
        hover = k;
        repaint();
    }
}

void GraphicScreen::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void GraphicScreen::resetAll (bool invert)
{
    for (auto& id : ids)
        if (auto* p = host.getParam (id))
            gestureSet (*p, invert ? -p->get() : 0.0f);

    if (changed)
        changed();
}

bool GraphicScreen::action (const juce::String& a)
{
    // paint:x1:y1:x2:y2 en fractions de la zone des curseurs (0 à 1) : un glissé de souris
    if (a.startsWith ("paint:") || a.startsWith ("click:"))
    {
        juce::StringArray parts;
        parts.addTokens (a, ":", {});
        auto at = [this, &parts] (int i) { return juce::Point<float> (area.getX() + area.getWidth() * parts[i].getFloatValue(),
                                                                      area.getY() + area.getHeight() * parts[i + 1].getFloatValue()); };
        const auto from = at (1), to = a.startsWith ("paint:") ? at (3) : at (1);
        const auto time = juce::Time::getCurrentTime();
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        const auto mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        mouseDown (juce::MouseEvent (src, from, mods, 1.0f, 0, 0, 0, 0, this, this, time, from, time, 1, false));
        mouseDrag (juce::MouseEvent (src, to, mods, 1.0f, 0, 0, 0, 0, this, this, time, from, time, 1, false));
        mouseUp (juce::MouseEvent (src, to, {}, 1.0f, 0, 0, 0, 0, this, this, time, from, time, 1, false));
        return true;
    }

    if (a.startsWith ("dbl:"))
    {
        const auto pos = juce::Point<float> (area.getX() + area.getWidth() * a.fromFirstOccurrenceOf (":", false, false).getFloatValue(), area.getCentreY());
        const auto time = juce::Time::getCurrentTime();
        mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, {}, 1.0f, 0, 0, 0, 0, this, this, time, pos, time, 2, false));
        return true;
    }

    if (a == "flat")    { resetAll (false); return true; }
    if (a == "invert")  { resetAll (true); return true; }
    return false;
}

juce::String GraphicScreen::state (const juce::String& what)
{
    if (what.startsWith ("response:") && response)
    {
        std::vector<float> p;
        auto& d = host.getDescriptor();
        p.resize (d.params.size());

        for (size_t i = 0; i < d.params.size(); ++i)
            p[i] = value (d.params[i].id);

        return juce::String (response (p.data(), what.fromFirstOccurrenceOf (":", false, false).getDoubleValue()), 3);
    }

    if (what == "overlaps" || what == "overlapsDetail")
    {
        // Les étiquettes de fréquence : une sur deux par ligne, chacune doit tenir dans deux colonnes
        juce::StringArray detail;
        const float colW = area.getWidth() / (float) juce::jmax (1, ids.size());
        auto font = Theme::font (10.0f);

        for (int k = 0; k < ids.size(); ++k)
        {
            const float f = freqs[(size_t) k];
            const juce::String text = f < 1000.0f ? juce::String ((int) std::round (f))
                                                  : commaNumber (f / 1000.0f, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (",") + "k";

            if ((float) widthOf (font, text) > colW * 2.0f - 2.0f)
                detail.add (text);
        }

        return what == "overlaps" ? juce::String (detail.size()) : detail.joinIntoString (", ");
    }

    return {};
}

} // namespace Fx::Eq
