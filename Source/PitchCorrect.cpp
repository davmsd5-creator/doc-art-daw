#include "PitchCorrect.h"
#include "VocalSession.h"
#include "Presets.h"

const char* PitchCorrectPlugin::xmlTypeName = "docartJustesse";

namespace
{
    const juce::Identifier speedID ("pcSpeed"), amountID ("pcAmount"), followID ("pcFollow"), keyID ("pcKey"), scaleID ("pcScale");

    // Les notes de chaque gamme, à partir de la tonique
    const int majorSteps[] = { 0, 2, 4, 5, 7, 9, 11 };
    const int minorSteps[] = { 0, 2, 3, 5, 7, 8, 10 };

    bool inScale (int pitchClass, int root, int scale)
    {
        if (scale == PitchCorrectPlugin::chromatic)
            return true;

        const int degree = ((pitchClass - root) % 12 + 12) % 12;
        const int* steps = scale == PitchCorrectPlugin::major ? majorSteps : minorSteps;

        for (int i = 0; i < 7; ++i)
            if (steps[i] == degree)
                return true;

        return false;
    }

    float cubic (float y0, float y1, float y2, float y3, float t)
    {
        // Hermite (Catmull-Rom)
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }
}

PitchCorrectPlugin::PitchCorrectPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    speedValue.referTo (state, speedID, um, 20.0f);
    amountValue.referTo (state, amountID, um, 100.0f);
    followValue.referTo (state, followID, um, 1.0f);
    keyValue.referTo (state, keyID, um, 9.0f);
    scaleValue.referTo (state, scaleID, um, (float) minor);

    const auto notes = VocalSession::getNoteNames();

    speed = addParam ("speed", "Vitesse", { 0.0f, 200.0f },
                      [] (float v) { return v < 0.5f ? juce::String ("0 ms (robot)") : juce::String (juce::roundToInt (v)) + " ms"; },
                      [] (const juce::String& s) { return s.getFloatValue(); });
    amount = addParam ("amount", "Intensité"_fr, { 0.0f, 100.0f },
                       [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; },
                       [] (const juce::String& s) { return s.getFloatValue(); });
    follow = addParam ("follow", "Suivre la tonalité de la session"_fr, { 0.0f, 1.0f, 1.0f },
                       [] (float v) { return v > 0.5f ? juce::String ("oui") : juce::String ("non"); },
                       [] (const juce::String& s) { return s.startsWithIgnoreCase ("o") ? 1.0f : 0.0f; });
    key = addParam ("key", "Tonalité"_fr, { 0.0f, 11.0f, 1.0f },
                    [notes] (float v) { return notes[juce::jlimit (0, 11, juce::roundToInt (v))]; },
                    [] (const juce::String& s) { return s.getFloatValue(); });
    scale = addParam ("scale", "Gamme", { 0.0f, 2.0f, 1.0f },
                      [] (float v) { return getScaleName (juce::roundToInt (v)); },
                      [] (const juce::String& s) { return s.getFloatValue(); });

    speed->attachToCurrentValue (speedValue);
    amount->attachToCurrentValue (amountValue);
    follow->attachToCurrentValue (followValue);
    key->attachToCurrentValue (keyValue);
    scale->attachToCurrentValue (scaleValue);

    timerCallback();    // le minuteur ne tourne que pendant que le plugin est initialisé (voir plus bas)
}

PitchCorrectPlugin::~PitchCorrectPlugin()
{
    stopTimer();
    notifyListenersOfDeletion();

    for (auto p : getAllParams())
        p->detachFromCurrentValue();
}

juce::Array<te::AutomatableParameter*> PitchCorrectPlugin::getAllParams() const
{
    return { speed.get(), amount.get(), follow.get(), key.get(), scale.get() };
}

juce::String PitchCorrectPlugin::getScaleName (int s)
{
    switch (s)
    {
        case major:     return "Majeure";
        case chromatic: return "Chromatique (toutes les notes)";
        case minor:
        default:        return "Mineure";
    }
}

void PitchCorrectPlugin::timerCallback()
{
    // La tonalité de la session (lue ici, sur le fil principal ; le son la lit sans attendre)
    sessionRoot = VocalSession::getKeyRoot (edit);
    sessionScale = VocalSession::isMinor (edit) ? minor : major;
}

int PitchCorrectPlugin::getCurrentRoot() const
{
    return follow->getCurrentValue() > 0.5f ? sessionRoot.load() : juce::jlimit (0, 11, juce::roundToInt (key->getCurrentValue()));
}

int PitchCorrectPlugin::getCurrentScale() const
{
    return follow->getCurrentValue() > 0.5f ? sessionScale.load() : juce::jlimit (0, 2, juce::roundToInt (scale->getCurrentValue()));
}

int PitchCorrectPlugin::nearestNoteInScale (float midi, int root, int s)
{
    const int base = (int) std::floor (midi);
    int best = base;
    float bestDistance = 100.0f;

    for (int n = base - 3; n <= base + 4; ++n)
    {
        if (! inScale (((n % 12) + 12) % 12, root, s))
            continue;

        const float d = std::abs ((float) n - midi);

        if (d < bestDistance)
        {
            bestDistance = d;
            best = n;
        }
    }

    return best;
}

void PitchCorrectPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    antiAlias.setCoefficients (juce::IIRCoefficients::makeLowPass (sampleRate, sampleRate * 0.2, 0.707));
    decimated.assign ((size_t) decimatedWindow, 0.0f);
    yinWork.assign ((size_t) decimatedWindow, 0.0f);
    yinDiff.assign ((size_t) integration + 1, 0.0f);
    ring.assign ((size_t) bufferSize, 0.0f);
    reset();
    timerCallback();
    startTimerHz (4);
}

// Sans ça, un plugin gardé en vie après la fermeture de sa session (copie d'export, historique)
// continuait de lire la tonalité d'une session détruite : plantage.
void PitchCorrectPlugin::deinitialise()
{
    stopTimer();
}

void PitchCorrectPlugin::reset()
{
    std::fill (decimated.begin(), decimated.end(), 0.0f);
    std::fill (ring.begin(), ring.end(), 0.0f);
    antiAlias.reset();
    decimatedWrite = samplesSinceAnalysis = 0;
    decimatePhase = false;
    lastPeriods[0] = lastPeriods[1] = lastPeriods[2] = 0.0f;
    periodSamples = 0.0f;
    targetShift = smoothShift = 0.0f;
    writeIndex = 0;
    readA = -nominalDelaySeconds * sampleRate;
    readB = readA;
    crossfading = false;
    fade = 0.0f;
    ratio = 1.0f;
    detectedMidi = -1.0f;
    currentShift = 0.0f;
}

float PitchCorrectPlugin::readAt (double position) const
{
    const auto i = (juce::int64) std::floor (position);
    const float t = (float) (position - (double) i);
    const int mask = bufferSize - 1;
    auto at = [this, mask] (juce::int64 k) { return k < 0 ? 0.0f : ring[(size_t) (k & mask)]; };
    return cubic (at (i - 1), at (i), at (i + 1), at (i + 2), t);
}

void PitchCorrectPlugin::analyse()
{
    // YIN sur les 1024 derniers échantillons (à la moitié de la fréquence d'échantillonnage)
    const int n = decimatedWindow;

    for (int i = 0; i < n; ++i)
        yinWork[(size_t) i] = decimated[(size_t) ((decimatedWrite + i) % n)];

    double energy = 0.0;

    for (int i = n - integration; i < n; ++i)
        energy += (double) yinWork[(size_t) i] * yinWork[(size_t) i];

    const double rateD = sampleRate * 0.5;
    const int tauMin = juce::jmax (2, (int) (rateD / 1100.0));
    const int tauMax = juce::jmin (integration, (int) (rateD / 65.0));
    float found = 0.0f;

    if (energy / integration > 1.0e-5)     // assez fort pour être une voix (au-dessus de -50 dB)
    {
        const float* x = yinWork.data() + (n - integration - tauMax);
        yinDiff[0] = 1.0f;
        double running = 0.0;
        int best = -1;

        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double d = 0.0;

            for (int j = 0; j < integration; ++j)
            {
                const float diff = x[j + tauMax] - x[j + tauMax - tau];
                d += (double) diff * diff;
            }

            running += d;
            yinDiff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
        }

        for (int tau = tauMin; tau < tauMax; ++tau)
        {
            if (yinDiff[(size_t) tau] < 0.15f)
            {
                while (tau + 1 < tauMax && yinDiff[(size_t) tau + 1] < yinDiff[(size_t) tau])
                    ++tau;

                best = tau;
                break;
            }
        }

        if (best > tauMin && best < tauMax - 1)
        {
            // Interpolation parabolique autour du minimum
            const float a = yinDiff[(size_t) best - 1], b = yinDiff[(size_t) best], c = yinDiff[(size_t) best + 1];
            const float denom = a - 2.0f * b + c;
            const float offset = std::abs (denom) > 1.0e-9f ? 0.5f * (a - c) / denom : 0.0f;
            found = ((float) best + juce::jlimit (-0.5f, 0.5f, offset)) * 2.0f;   // période à la vraie fréquence d'échantillonnage
        }
    }

    // Médiane des trois dernières mesures : évite les sauts d'octave isolés
    lastPeriods[0] = lastPeriods[1];
    lastPeriods[1] = lastPeriods[2];
    lastPeriods[2] = found;
    float sorted[3] = { lastPeriods[0], lastPeriods[1], lastPeriods[2] };
    std::sort (std::begin (sorted), std::end (sorted));
    periodSamples = found > 0.0f ? (sorted[1] > 0.0f ? sorted[1] : found) : 0.0f;

    const float hopSeconds = (float) (hop * 2 / sampleRate);

    if (periodSamples > 0.0f)
    {
        const float f0 = (float) (sampleRate / periodSamples);
        const float midi = 69.0f + 12.0f * std::log2 (f0 / 440.0f);
        const int target = nearestNoteInScale (midi, getCurrentRoot(), getCurrentScale());
        targetShift = ((float) target - midi) * juce::jlimit (0.0f, 1.0f, amount->getCurrentValue() * 0.01f);
        detectedMidi = midi;

        // Vitesse : 0 ms = la note saute d'un coup (effet robot)
        const float speedMs = speed->getCurrentValue();

        if (speedMs < 0.5f)
            smoothShift = targetShift;
        else
            smoothShift += (targetShift - smoothShift) * (1.0f - std::exp (-hopSeconds * 1000.0f / speedMs));
    }
    else
    {
        // Pas de note (souffle, consonne, silence) : on revient doucement à la hauteur d'origine
        detectedMidi = -1.0f;
        smoothShift += (0.0f - smoothShift) * (1.0f - std::exp (-hopSeconds * 1000.0f / 40.0f));
    }

    currentShift = smoothShift;
}

void PitchCorrectPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || ring.empty())
        return;

    SCOPED_REALTIME_CHECK

    auto& buffer = *fc.destBuffer;
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    const int start = fc.bufferStartSample, num = fc.bufferNumSamples;

    if (numChannels == 0 || num <= 0)
        return;

    float* left = buffer.getWritePointer (0, start);
    float* right = numChannels > 1 ? buffer.getWritePointer (1, start) : nullptr;

    const double minDelay = 0.004 * sampleRate, maxDelay = 0.040 * sampleRate, jumpMin = 0.015 * sampleRate;
    const float ratioSmooth = std::exp (-1.0f / (0.002f * (float) sampleRate));
    const int mask = bufferSize - 1;

    for (int i = 0; i < num; ++i)
    {
        const float in = right != nullptr ? 0.5f * (left[i] + right[i]) : left[i];

        // Le son pour la mesure : filtré puis un échantillon sur deux
        const float filtered = antiAlias.processSingleSampleRaw (in);
        decimatePhase = ! decimatePhase;

        if (decimatePhase)
        {
            decimated[(size_t) decimatedWrite] = filtered;
            decimatedWrite = (decimatedWrite + 1) % decimatedWindow;

            if (++samplesSinceAnalysis >= hop)
            {
                samplesSinceAnalysis = 0;
                analyse();
            }
        }

        ring[(size_t) (writeIndex & mask)] = in;
        ++writeIndex;

        const float targetRatio = std::exp2 (smoothShift / 12.0f);
        ratio = ratioSmooth * ratio + (1.0f - ratioSmooth) * targetRatio;

        float out = readAt (readA);

        if (crossfading)
        {
            out = (1.0f - fade) * out + fade * readAt (readB);
            fade += fadeStep;
            readB += ratio;

            if (fade >= 1.0f)
            {
                crossfading = false;
                readA = readB;
            }
        }

        readA += ratio;

        if (! crossfading)
        {
            // Le retard sort de sa zone : on recolle le son une période (ou plusieurs) plus loin, en fondu
            const double delay = (double) writeIndex - readA;
            const double period = periodSamples > 0.0f ? (double) periodSamples : 0.0;

            if (delay < minDelay || delay > maxDelay)
            {
                double jump = jumpMin;

                if (period > 0.0)
                    jump = std::ceil (jumpMin / period) * period;

                readB = delay < minDelay ? readA - jump : readA + jump;

                if ((double) writeIndex - readB < minDelay)
                    readB = (double) writeIndex - minDelay - (period > 0.0 ? period : 0.0);

                const int length = period > 0.0 ? juce::jlimit (64, 1024, juce::roundToInt (period)) : 256;
                fadeStep = 1.0f / (float) length;
                fade = 0.0f;
                crossfading = true;
            }
        }

        left[i] = out;

        if (right != nullptr)
            right[i] = out;
    }
}

void PitchCorrectPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, speedValue, amountValue, followValue, keyValue, scaleValue);

    for (auto p : getAllParams())
        p->updateFromAttachedValue();
}

//==============================================================================
// La fenêtre de « DOC ART Justesse »
//==============================================================================
namespace
{
    struct PitchKnob  : public juce::Component
    {
        PitchKnob (te::AutomatableParameter& p, const juce::String& label, float def) : param (p)
        {
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            slider.setRange (p.getValueRange().getStart(), p.getValueRange().getEnd());
            slider.setValue (p.getCurrentValue(), juce::dontSendNotification);
            slider.setDoubleClickReturnValue (true, def);
            slider.setWantsKeyboardFocus (false);
            slider.setColour (juce::Slider::rotarySliderFillColourId, Theme::gold);
            slider.onDragStart = [this] { param.getEdit().getUndoManager().beginNewTransaction (param.getParameterName()); };
            slider.onValueChange = [this] { param.setParameter ((float) slider.getValue(), juce::sendNotification); };
            addAndMakeVisible (slider);

            for (auto* l : { &name, &value })
            {
                l->setJustificationType (juce::Justification::centred);
                addAndMakeVisible (*l);
            }

            name.setText (label, juce::dontSendNotification);
            name.setFont (Theme::font (11.5f, true));
            name.setColour (juce::Label::textColourId, Theme::textDim);
            value.setFont (Theme::font (12.0f));
            value.setColour (juce::Label::textColourId, Theme::text);
        }

        void sync()
        {
            if (! slider.isMouseButtonDown())
                slider.setValue (param.getCurrentValue(), juce::dontSendNotification);

            value.setText (param.getCurrentValueAsString(), juce::dontSendNotification);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            name.setBounds (r.removeFromTop (18));
            value.setBounds (r.removeFromBottom (18));
            slider.setBounds (r.reduced (6));
        }

        te::AutomatableParameter& param;
        juce::Slider slider;
        juce::Label name, value;
    };

    struct PitchEditor  : public te::Plugin::EditorComponent,
                          private juce::Timer
    {
        PitchEditor (PitchCorrectPlugin& p) : plugin (p), speedKnob (*p.speed, "VITESSE", 20.0f), amountKnob (*p.amount, "INTENSITÉ"_fr, 100.0f),
                                              presets (p)
        {
            addAndMakeVisible (speedKnob);
            addAndMakeVisible (amountKnob);
            addAndMakeVisible (presets);

            keyBox.addItem ("Suivre la session", 100);
            const auto notes = VocalSession::getNoteNames();

            for (int i = 0; i < 12; ++i)
                keyBox.addItem (notes[i], i + 1);

            scaleBox.addItem ("Majeure", 1);
            scaleBox.addItem ("Mineure", 2);
            scaleBox.addItem ("Chromatique (toutes les notes)", 3);

            keyBox.onChange = [this]
            {
                plugin.edit.getUndoManager().beginNewTransaction ("Tonalité de la justesse"_fr);
                const int id = keyBox.getSelectedId();

                if (id == 100)
                {
                    plugin.follow->setParameter (1.0f, juce::sendNotification);
                }
                else if (id >= 1)
                {
                    plugin.follow->setParameter (0.0f, juce::sendNotification);
                    plugin.key->setParameter ((float) (id - 1), juce::sendNotification);
                }
            };

            scaleBox.onChange = [this]
            {
                plugin.edit.getUndoManager().beginNewTransaction ("Gamme de la justesse");
                plugin.scale->setParameter ((float) (scaleBox.getSelectedId() - 1), juce::sendNotification);
            };

            for (auto* c : { &keyBox, &scaleBox })
            {
                c->setColour (juce::ComboBox::backgroundColourId, Theme::surface3);
                c->setColour (juce::ComboBox::textColourId, Theme::text);
                addAndMakeVisible (*c);
            }

            setSize (520, 300);
            timerCallback();
            startTimerHz (15);
        }

        bool allowWindowResizing() override                                 { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override  { return nullptr; }

        void timerCallback() override
        {
            speedKnob.sync();
            amountKnob.sync();

            const bool following = plugin.follow->getCurrentValue() > 0.5f;
            keyBox.setSelectedId (following ? 100 : juce::roundToInt (plugin.key->getCurrentValue()) + 1, juce::dontSendNotification);
            scaleBox.setSelectedId (plugin.getCurrentScale() + 1, juce::dontSendNotification);
            scaleBox.setEnabled (! following);

            detected = plugin.getDetectedMidi();
            correction = plugin.getCorrection();
            repaint (displayArea);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::surface1);
            g.setColour (Theme::gold);
            g.setFont (Theme::font (17.0f, true));
            g.drawText (PitchCorrectPlugin::getPluginName(), 16, 0, 240, 44, juce::Justification::centredLeft, false);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawText ("correction en direct", 176, 0, 150, 44, juce::Justification::centredLeft, false);

            g.setColour (Theme::textFaint);
            g.setFont (Theme::captionFont());
            g.drawText ("TONALITÉ"_fr, keyBox.getBounds().translated (0, -16).withHeight (14), juce::Justification::centredLeft, false);
            g.drawText ("GAMME", scaleBox.getBounds().translated (0, -16).withHeight (14), juce::Justification::centredLeft, false);

            // Ce que l'effet entend : la note chantée et la correction
            auto r = displayArea;
            g.setColour (Theme::surface2);
            g.fillRoundedRectangle (r.toFloat(), 6.0f);
            r.reduce (12, 8);

            const auto notes = VocalSession::getNoteNames();
            const int sc = plugin.getCurrentScale();
            const juce::String scaleText = sc == PitchCorrectPlugin::chromatic ? juce::String ("chromatique (toutes les notes)")
                                                                               : VocalSession::getKeyName (plugin.getCurrentRoot(), sc == PitchCorrectPlugin::minor);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawText ("Gamme : "_fr + scaleText, r.removeFromTop (16), juce::Justification::centredLeft, true);

            g.setColour (Theme::text);
            g.setFont (Theme::font (22.0f, true));

            if (detected >= 0.0f)
            {
                const int nearest = juce::roundToInt (detected);
                const int cents = juce::roundToInt ((detected - (float) nearest) * 100.0f);
                g.drawText (notes[((nearest % 12) + 12) % 12] + juce::String (nearest / 12 - 1) + "  "
                              + (cents >= 0 ? "+" : "") + juce::String (cents) + " cents",
                            r.removeFromTop (30), juce::Justification::centredLeft, false);
            }
            else
            {
                g.setColour (Theme::textFaint);
                g.drawText ("pas de note", r.removeFromTop (30), juce::Justification::centredLeft, false);
            }

            // Barre de correction : de -100 à +100 cents
            auto bar = r.removeFromTop (14).toFloat();
            g.setColour (juce::Colour (0xff0b0c0d));
            g.fillRoundedRectangle (bar, 3.0f);
            const float c = juce::jlimit (-1.0f, 1.0f, correction);
            const float mid = bar.getCentreX();
            g.setColour (Theme::gold);
            g.fillRect (c >= 0.0f ? juce::Rectangle<float> (mid, bar.getY(), bar.getWidth() * 0.5f * c, bar.getHeight())
                                  : juce::Rectangle<float> (mid + bar.getWidth() * 0.5f * c, bar.getY(), -bar.getWidth() * 0.5f * c, bar.getHeight()));
            g.setColour (Theme::text);
            g.fillRect (mid - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
            g.setFont (Theme::font (10.5f));
            g.drawText ("correction : "_fr + (correction >= 0.0f ? "+" : "") + juce::String (juce::roundToInt (correction * 100.0f)) + " cents",
                        r.removeFromTop (16), juce::Justification::centredLeft, false);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (16, 0);
            presets.setBounds (r.removeFromTop (44).removeFromRight (170).reduced (0, 9));
            auto knobs = r.removeFromLeft (220);
            speedKnob.setBounds (knobs.removeFromLeft (110).removeFromTop (130));
            amountKnob.setBounds (knobs.removeFromLeft (110).removeFromTop (130));
            r.removeFromLeft (16);
            r.removeFromTop (16);
            keyBox.setBounds (r.removeFromTop (26));
            r.removeFromTop (22);
            scaleBox.setBounds (r.removeFromTop (26));
            displayArea = getLocalBounds().reduced (16, 0).withTrimmedTop (184).withTrimmedBottom (12);
        }

        PitchCorrectPlugin& plugin;
        PitchKnob speedKnob, amountKnob;
        PresetBar presets;
        juce::ComboBox keyBox, scaleBox;
        juce::Rectangle<int> displayArea;
        float detected = -1.0f, correction = 0.0f;
    };
}

std::unique_ptr<te::Plugin::EditorComponent> PitchCorrectPlugin::createEditor()
{
    return std::make_unique<PitchEditor> (*this);
}
