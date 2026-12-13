#include "Fx/FxDisplays.h"

namespace Fx
{

DynamicsDisplay::DynamicsDisplay (EditorHost& h, Config c) : host (h), config (std::move (c)), meter (config.range)
{
    history.assign (120, 0.0f);
    historyDown.assign (120, 0.0f);
    addAndMakeVisible (meter);
}

void DynamicsDisplay::refresh()
{
    auto& m = host.getMeters();
    const float reduction = Meters::take (m.reduction);
    level = m.values[0].load();

    if (config.bipolar)
    {
        history[(size_t) historyPos] = Meters::take (m.values[2]);
        historyDown[(size_t) historyPos] = Meters::take (m.values[3]);
        meter.push (historyDown[(size_t) historyPos]);
    }
    else
    {
        history[(size_t) historyPos] = reduction;
        meter.push (reduction);
    }

    historyPos = (historyPos + 1) % (int) history.size();
    repaint();
}

void DynamicsDisplay::resized()
{
    auto r = getLocalBounds();
    meter.setBounds (r.removeFromRight (34).reduced (4, 22));
    r.removeFromRight (6);

    if (config.transfer)
    {
        curveArea = r.removeFromLeft (juce::jmin (r.getHeight(), r.getWidth() / 3));
        r.removeFromLeft (8);
    }
    else
    {
        curveArea = {};
    }

    historyArea = r;
}

void DynamicsDisplay::paint (juce::Graphics& g)
{
    const auto background = juce::Colour (0xff0c0d0f);

    // La courbe de transfert
    if (! curveArea.isEmpty())
    {
        auto a = curveArea.toFloat();
        g.setColour (background);
        g.fillRoundedRectangle (a, 6.0f);
        auto plot = a.reduced (8.0f);
        auto toX = [plot] (float db) { return plot.getX() + plot.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
        auto toY = [plot] (float db) { return plot.getBottom() - plot.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };

        g.setColour (Theme::border.withAlpha (0.7f));

        for (const float db : { -48.0f, -36.0f, -24.0f, -12.0f })
        {
            g.fillRect (toX (db), plot.getY(), 1.0f, plot.getHeight());
            g.fillRect (plot.getX(), toY (db), plot.getWidth(), 1.0f);
        }

        g.setColour (Theme::textFaint.withAlpha (0.5f));
        g.drawLine (plot.getX(), plot.getBottom(), plot.getRight(), plot.getY(), 1.0f);

        juce::Path curve;

        for (int i = 0; i <= 120; ++i)
        {
            const float in = -60.0f + 60.0f * (float) i / 120.0f;
            const float out = config.transfer (in);
            i == 0 ? curve.startNewSubPath (toX (in), toY (out)) : curve.lineTo (toX (in), toY (out));
        }

        g.setColour (host.isBypassed() ? Theme::textFaint : Theme::goldBright);
        g.strokePath (curve, juce::PathStrokeType (2.0f));

        if (config.showLevelDot && level > -60.0f && ! host.isBypassed())
        {
            const float x = toX (level), y = toY (config.transfer (level));
            g.setColour (Theme::text);
            g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
        }

        g.setColour (Theme::textFaint);
        g.setFont (Theme::captionFont());
        g.drawText ("ENTRÉE / SORTIE"_fr, curveArea.reduced (10, 6), juce::Justification::topLeft, false);
    }

    // L'historique
    auto a = historyArea.toFloat();
    g.setColour (background);
    g.fillRoundedRectangle (a, 6.0f);
    auto plot = a.reduced (8.0f, 22.0f);
    const int n = (int) history.size();
    const float step = plot.getWidth() / (float) (n - 1);
    const float zeroY = config.bipolar ? plot.getCentreY() : plot.getY();
    const float scale = (config.bipolar ? plot.getHeight() * 0.5f : plot.getHeight()) / config.range;

    g.setColour (Theme::border.withAlpha (0.7f));

    for (float db = 6.0f; db < config.range; db += 6.0f)
    {
        g.fillRect (plot.getX(), zeroY + db * scale, plot.getWidth(), 1.0f);

        if (config.bipolar)
            g.fillRect (plot.getX(), zeroY - db * scale, plot.getWidth(), 1.0f);
    }

    g.setColour (Theme::textFaint.withAlpha (0.6f));
    g.fillRect (plot.getX(), zeroY, plot.getWidth(), 1.0f);

    auto drawSeries = [&] (const std::vector<float>& values, float direction, juce::Colour colour)
    {
        juce::Path p;
        p.startNewSubPath (plot.getX(), zeroY);

        for (int i = 0; i < n; ++i)
        {
            const float v = juce::jlimit (0.0f, config.range, values[(size_t) ((historyPos + i) % n)]);
            p.lineTo (plot.getX() + step * (float) i, zeroY + direction * v * scale);
        }

        p.lineTo (plot.getRight(), zeroY);
        p.closeSubPath();
        g.setColour (colour.withAlpha (0.35f));
        g.fillPath (p);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (1.2f));
    };

    if (config.bipolar)
    {
        drawSeries (history, -1.0f, Theme::gold);
        drawSeries (historyDown, 1.0f, Theme::monitor);
    }
    else
    {
        drawSeries (history, 1.0f, Theme::gold);
    }

    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText (config.historyTitle, historyArea.reduced (10, 4).removeFromTop (14), juce::Justification::centredLeft, false);

    if (config.status)
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (11.5f));
        g.drawText (config.status(), historyArea.reduced (10, 4).removeFromBottom (14), juce::Justification::centredLeft, true);
    }
}

} // namespace Fx
