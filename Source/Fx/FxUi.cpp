#include "Fx/FxUi.h"

namespace Fx
{

namespace
{
    constexpr float startAngle = juce::MathConstants<float>::pi * 1.2f;
    constexpr float endAngle = juce::MathConstants<float>::pi * 2.8f;
}

void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (Theme::surface2);
    g.fillRoundedRectangle (r.toFloat(), 6.0f);
    g.setColour (Theme::border);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);

    if (title.isNotEmpty())
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::captionFont());
        g.drawText (title, r.removeFromTop (20).reduced (10, 0), juce::Justification::centredLeft, false);
    }
}

float meterY (float db, juce::Rectangle<float> area, float minDb, float maxDb)
{
    const float t = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
    return area.getBottom() - t * area.getHeight();
}

//==============================================================================
Knob::Knob (ParamHandle& p, juce::Colour c) : param (p), accent (c)
{
    shown = param.get();
    setTooltip (param.getSpec().name + juce::String (" : double-clic = valeur par défaut, Maj = réglage fin"_fr));
}

void Knob::refresh()
{
    const float v = param.get();

    if (v != shown)
    {
        shown = v;
        repaint();
    }
}

void Knob::paint (juce::Graphics& g)
{
    auto& spec = param.getSpec();
    auto b = getLocalBounds().toFloat();
    auto labelArea = b.removeFromTop (15.0f);
    auto valueArea = b.removeFromBottom (16.0f);

    g.setColour (Theme::textDim);
    g.setFont (Theme::captionFont());
    g.drawFittedText (spec.label, labelArea.toNearestInt(), juce::Justification::centred, 1, 0.6f);

    g.setColour (isMouseOverOrDragging() ? Theme::goldBright : Theme::text);
    g.setFont (Theme::font (11.5f, true));
    g.drawText (param.getText(), valueArea, juce::Justification::centred, false);

    const float size = juce::jmin (b.getWidth(), b.getHeight()) - 4.0f;
    auto knob = juce::Rectangle<float> (size, size).withCentre (b.getCentre());
    const float radius = size * 0.5f, cx = knob.getCentreX(), cy = knob.getCentreY();
    const auto range = spec.getRange();
    const float norm = range.convertTo0to1 (juce::jlimit (spec.min, spec.max, shown));
    const float angle = startAngle + norm * (endAngle - startAngle);
    const float from = spec.isBipolar() ? startAngle + range.convertTo0to1 (0.0f) * (endAngle - startAngle) : startAngle;

    juce::Path track;
    track.addCentredArc (cx, cy, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, endAngle, true);
    g.setColour (Theme::surface4);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path arc;
        arc.addCentredArc (cx, cy, radius - 2.0f, radius - 2.0f, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent);
        g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    const float body = radius - 7.0f;
    g.setGradientFill (juce::ColourGradient (Theme::surface4, cx, cy - body, Theme::surface2, cx, cy + body, false));
    g.fillEllipse (cx - body, cy - body, body * 2.0f, body * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.drawEllipse (cx - body, cy - body, body * 2.0f, body * 2.0f, 1.0f);

    const auto tip = juce::Point<float> (cx, cy).getPointOnCircumference (body * 0.82f, angle);
    const auto base = juce::Point<float> (cx, cy).getPointOnCircumference (body * 0.30f, angle);
    g.setColour (Theme::text);
    g.drawLine ({ base, tip }, 2.2f);
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem ("Valeur par défaut ("_fr + param.getSpec().toText (param.getSpec().def) + ")", [this]
        {
            param.beginGesture();
            param.set (param.getSpec().def);
            param.endGesture();
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        return;
    }

    dragStart = param.getSpec().getRange().convertTo0to1 (param.get());
    dragOrigin = e.position;
    param.beginGesture();
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        return;

    const float delta = ((dragOrigin.y - e.position.y) + (e.position.x - dragOrigin.x)) / (e.mods.isShiftDown() ? 900.0f : 220.0f);
    const auto range = param.getSpec().getRange();
    param.set (range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, dragStart + delta)));
    refresh();
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        param.endGesture();
}

void Knob::mouseDoubleClick (const juce::MouseEvent&)
{
    param.beginGesture();
    param.set (param.getSpec().def);
    param.endGesture();
    refresh();
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto range = param.getSpec().getRange();
    const float step = (w.deltaY >= 0.0f ? 1.0f : -1.0f) * (e.mods.isShiftDown() ? 0.002f : 0.01f);
    param.beginGesture();
    param.set (range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (param.get()) + step)));
    param.endGesture();
    refresh();
}

//==============================================================================
ChoiceBox::ChoiceBox (ParamHandle& p, bool label) : param (p), showLabel (label)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ChoiceBox::refresh()
{
    const int v = juce::roundToInt (param.get());

    if (v != shown)
    {
        shown = v;
        repaint();
    }
}

void ChoiceBox::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();

    if (showLabel)
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::captionFont());
        g.drawFittedText (param.getSpec().label, b.removeFromTop (15.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
        b.removeFromTop (2.0f);
    }

    auto box = b.withSizeKeepingCentre (b.getWidth() - 4.0f, juce::jmin (24.0f, b.getHeight()));
    const bool on = param.getSpec().choices.size() == 2 && param.getSpec().choices[0] == "Non" && juce::roundToInt (param.get()) == 1;
    g.setColour (on ? Theme::gold.withAlpha (0.25f) : Theme::surface3);
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (isMouseOver() ? Theme::goldDim : Theme::border);
    g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (on ? Theme::goldBright : Theme::text);
    g.setFont (Theme::font (11.5f, true));
    g.drawFittedText (param.getText(), box.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.8f);
}

void ChoiceBox::mouseDown (const juce::MouseEvent&)
{
    auto& spec = param.getSpec();

    // Oui / Non : un clic change directement
    if (spec.choices.size() == 2 && spec.choices[0] == "Non")
    {
        param.beginGesture();
        param.set (juce::roundToInt (param.get()) == 1 ? 0.0f : 1.0f);
        param.endGesture();
        refresh();
        return;
    }

    juce::PopupMenu m;
    const int current = juce::roundToInt (param.get());

    for (int i = 0; i < spec.choices.size(); ++i)
        m.addItem (i + 1, spec.choices[i], true, i == current);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                     [sp = juce::Component::SafePointer<ChoiceBox> (this)] (int result)
    {
        if (sp == nullptr || result <= 0)
            return;

        sp->param.beginGesture();
        sp->param.set ((float) (result - 1));
        sp->param.endGesture();
        sp->refresh();
    });
}

//==============================================================================
void LevelMeter::push (float peakL, float peakR)
{
    const float peaks[2] = { peakL, peakR };

    for (int c = 0; c < 2; ++c)
    {
        const float db = gainToDb (peaks[c]);
        level[c] = juce::jmax (db, level[c] - 1.2f);

        if (db >= hold[c])
        {
            hold[c] = db;
            holdTicks[c] = 45;
        }
        else if (--holdTicks[c] <= 0)
        {
            hold[c] -= 1.5f;
        }
    }

    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const float w = (b.getWidth() - 3.0f) * 0.5f;

    for (int c = 0; c < 2; ++c)
    {
        auto bar = juce::Rectangle<float> (b.getX() + (float) c * (w + 3.0f), b.getY(), w, b.getHeight());
        g.setColour (juce::Colour (0xff0b0c0d));
        g.fillRoundedRectangle (bar, 2.0f);

        const float top = meterY (level[c], bar);
        auto fill = bar.withTop (top);

        if (! fill.isEmpty())
        {
            g.setGradientFill (juce::ColourGradient (Theme::meterRed, bar.getX(), meterY (0.0f, bar),
                                                     Theme::meterGreen, bar.getX(), meterY (-18.0f, bar), false));
            g.fillRect (fill);
        }

        if (hold[c] > -60.0f)
        {
            g.setColour (hold[c] > -0.1f ? Theme::meterRed : Theme::text.withAlpha (0.8f));
            g.fillRect (bar.getX(), meterY (hold[c], bar) - 1.0f, w, 2.0f);
        }
    }

    g.setColour (Theme::textFaint.withAlpha (0.6f));

    for (const float db : { 0.0f, -12.0f, -24.0f, -48.0f })
        g.fillRect (b.getX(), meterY (db, b), b.getWidth(), 1.0f);
}

//==============================================================================
void ReductionMeter::push (float db)
{
    const float next = juce::jmax (db, shown * 0.85f);

    if (std::abs (next - shown) > 0.01f)
    {
        shown = next;
        repaint();
    }
}

void ReductionMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    auto label = b.removeFromBottom (16.0f);
    g.setColour (juce::Colour (0xff0b0c0d));
    g.fillRoundedRectangle (b, 2.0f);
    g.setColour (Theme::gold);
    g.fillRect (b.withHeight (b.getHeight() * juce::jlimit (0.0f, 1.0f, shown / range)));
    g.setColour (Theme::text);
    g.setFont (Theme::font (10.5f, true));
    g.drawText ((shown >= 0.05f ? "-" : "") + commaNumber (shown, 1), label, juce::Justification::centred, false);
}

//==============================================================================
Editor::Editor (EditorHost& h) : host (h)
{
    auto& d = host.getDescriptor();

    presets = host.createPresetBar();

    if (presets != nullptr)
        addAndMakeVisible (*presets);

    bypassButton.setClickingTogglesState (false);
    bypassButton.onClick = [this]
    {
        host.setBypassed (! host.isBypassed());
        updateBypassButton();
        repaint();
    };
    addAndMakeVisible (bypassButton);
    updateBypassButton();

    inputKnob = std::make_unique<Knob> (*host.getParam ("in"));
    outputKnob = std::make_unique<Knob> (*host.getParam ("out"));
    addAndMakeVisible (*inputKnob);
    addAndMakeVisible (*outputKnob);
    addAndMakeVisible (inputMeter);
    addAndMakeVisible (outputMeter);

    if (d.createDisplay)
    {
        display = d.createDisplay (host);

        if (display != nullptr)
        {
            addAndMakeVisible (*display);

            if (auto* r = dynamic_cast<Refreshable*> (display.get()))
                refreshables.push_back (r);
        }
    }

    for (auto& section : d.sections)
    {
        for (auto& id : section.ids)
        {
            auto* p = host.getParam (id);

            if (p == nullptr)
                continue;

            juce::Component* c = p->getSpec().isChoice() ? static_cast<juce::Component*> (new ChoiceBox (*p))
                                                          : static_cast<juce::Component*> (new Knob (*p));
            c->setComponentID (id);
            controls.add (c);
            addAndMakeVisible (c);
            refreshables.push_back (dynamic_cast<Refreshable*> (c));
        }
    }

    setSize (d.width, d.height);
    startTimerHz (30);
}

Editor::~Editor()
{
    stopTimer();
}

Knob* Editor::findKnob (const juce::String& id) const
{
    for (auto* c : controls)
        if (c->getComponentID() == id)
            return dynamic_cast<Knob*> (c);

    return nullptr;
}

void Editor::updateBypassButton()
{
    const bool bypassed = host.isBypassed();
    bypassButton.setButtonText (bypassed ? "CONTOURNÉ"_fr : "ACTIF");
    bypassButton.setColour (juce::TextButton::buttonColourId, bypassed ? Theme::surface3 : Theme::gold.withAlpha (0.85f));
    bypassButton.setColour (juce::TextButton::textColourOffId, bypassed ? Theme::textDim : juce::Colours::black);
    bypassButton.setTooltip (bypassed ? "L'effet est contourné : le son passe sans traitement. Clic : le rallumer."_fr
                                      : "Clic : contourner l'effet (comparer avec et sans)."_fr);
}

void Editor::paint (juce::Graphics& g)
{
    auto& d = host.getDescriptor();
    g.fillAll (Theme::surface1);

    auto header = getLocalBounds().removeFromTop (46);
    g.setColour (Theme::surface2);
    g.fillRect (header);
    g.setColour (Theme::border);
    g.fillRect (header.removeFromBottom (1));

    g.setColour (Theme::gold);
    g.setFont (Theme::font (17.0f, true));
    const int nameWidth = juce::roundToInt (juce::GlyphArrangement::getStringWidth (Theme::font (17.0f, true), d.name)) + 14;
    g.drawText (d.name, 16, 0, nameWidth, 46, juce::Justification::centredLeft, false);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (11.5f));
    g.drawFittedText (d.tagline, 16 + nameWidth, 0, getWidth() - nameWidth - 380, 46, juce::Justification::centredLeft, 2, 0.9f);

    for (auto& [area, title] : sectionAreas)
        drawPanel (g, area, title);

    if (host.isBypassed())
    {
        auto body = getLocalBounds().withTrimmedTop (46);
        g.setColour (Theme::surface1.withAlpha (0.55f));
        g.fillRect (body);
    }
}

void Editor::resized()
{
    auto& d = host.getDescriptor();
    auto r = getLocalBounds();
    auto header = r.removeFromTop (46);
    bypassButton.setBounds (header.removeFromRight (112).reduced (10, 10));

    if (presets != nullptr)
        presets->setBounds (header.removeFromRight (236).reduced (2, 9));

    r = r.reduced (10, 8);
    auto left = r.removeFromLeft (68);
    auto right = r.removeFromRight (68);
    inputKnob->setBounds (left.removeFromTop (86));
    inputMeter.setBounds (left.reduced (20, 6));
    outputKnob->setBounds (right.removeFromTop (86));
    outputMeter.setBounds (right.reduced (20, 6));
    r = r.reduced (8, 0);

    if (display != nullptr)
    {
        if (d.sections.empty() || d.displayHeight <= 0)
        {
            display->setBounds (r);
            r = {};
        }
        else
        {
            display->setBounds (r.removeFromTop (d.displayHeight));
            r.removeFromTop (8);
        }
    }

    sectionAreas.clear();

    if (d.sections.empty() || r.isEmpty())
        return;

    int units = 0;

    for (auto& s : d.sections)
        units += juce::jmax (1, s.ids.size());

    const int gap = 8;
    const float unit = (float) (r.getWidth() - gap * ((int) d.sections.size() - 1)) / (float) juce::jmax (1, units);
    int controlIndex = 0;
    float x = (float) r.getX();

    for (auto& s : d.sections)
    {
        const int n = juce::jmax (1, s.ids.size());
        auto area = juce::Rectangle<int> (juce::roundToInt (x), r.getY(), juce::roundToInt (unit * (float) n), r.getHeight());
        sectionAreas.push_back ({ area, s.title });
        x += unit * (float) n + (float) gap;

        auto inner = area.withTrimmedTop (20).reduced (4, 6);
        const int knobHeight = juce::jmin (inner.getHeight(), 104);
        inner = inner.withSizeKeepingCentre (inner.getWidth(), knobHeight);

        for (int i = 0; i < s.ids.size() && controlIndex < controls.size(); ++i)
        {
            auto cell = inner.removeFromLeft (juce::roundToInt (unit));
            auto* c = controls[controlIndex++];

            if (dynamic_cast<ChoiceBox*> (c) != nullptr)
                c->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, 44));
            else
                c->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth(), 84), knobHeight));
        }
    }
}

void Editor::timerCallback()
{
    auto& m = host.getMeters();
    inputMeter.push (Meters::take (m.in[0]), Meters::take (m.in[1]));
    outputMeter.push (Meters::take (m.out[0]), Meters::take (m.out[1]));
    inputKnob->refresh();
    outputKnob->refresh();

    for (auto* r : refreshables)
        if (r != nullptr)
            r->refresh();

    const bool bypassed = host.isBypassed();

    if ((bypassButton.getButtonText() == "ACTIF") == bypassed)
    {
        updateBypassButton();
        repaint();
    }
}

std::unique_ptr<juce::Component> createEditor (EditorHost& host)
{
    if (host.getDescriptor().createEditor)
        return host.getDescriptor().createEditor (host);

    return std::make_unique<Editor> (host);
}

} // namespace Fx
