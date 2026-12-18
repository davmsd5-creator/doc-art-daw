#include "Denoise.h"
#include "Presets.h"

const char* DenoisePlugin::xmlTypeName = "docartNettoyage";

namespace
{
    const juce::Identifier reductionID ("dnReduction"), sensitivityID ("dnSensitivity"), gateRangeID ("dnGateRange"),
                           gateThresholdID ("dnGateThreshold"), gateReleaseID ("dnGateRelease");

    juce::String db (float v)       { return juce::String (v, 1) + " dB"; }
    juce::String reductionText (float v) { return v < 0.05f ? juce::String ("aucune") : "-" + juce::String (v, 1) + " dB"; }
    juce::String rangeText (float v) { return v < 0.05f ? juce::String ("éteinte"_fr) : "-" + juce::String (v, 1) + " dB"; }
    juce::String ms (float v)       { return juce::String (juce::roundToInt (v)) + " ms"; }

    float coeffFor (double sampleRate, float milliseconds)
    {
        return (float) std::exp (-1.0 / (juce::jmax (0.05, (double) milliseconds) * 0.001 * sampleRate));
    }
}

DenoisePlugin::DenoisePlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();

    reductionValue.referTo (state, reductionID, um, 12.0f);
    sensitivityValue.referTo (state, sensitivityID, um, 6.0f);
    gateRangeValue.referTo (state, gateRangeID, um, 0.0f);
    gateThresholdValue.referTo (state, gateThresholdID, um, -50.0f);
    gateReleaseValue.referTo (state, gateReleaseID, um, 120.0f);

    auto make = [this] (const char* id, const juce::String& name, juce::NormalisableRange<float> range,
                        std::function<juce::String (float)> toText, juce::CachedValue<float>& value)
    {
        auto p = addParam (id, name, range, toText, [] (const juce::String& s) { return s.getFloatValue(); });
        p->attachToCurrentValue (value);
        return p;
    };

    juce::NormalisableRange<float> releaseRange (20.0f, 500.0f);
    releaseRange.setSkewForCentre (120.0f);

    reduction     = make ("reduction", "Réduction du bruit"_fr, { 0.0f, 30.0f }, reductionText, reductionValue);
    sensitivity   = make ("sensitivity", "Seuil au-dessus du bruit", { 0.0f, 12.0f }, db, sensitivityValue);
    gateRange     = make ("gaterange", "Porte : profondeur", { 0.0f, 40.0f }, rangeText, gateRangeValue);
    gateThreshold = make ("gatethreshold", "Porte : seuil", { -80.0f, -20.0f }, db, gateThresholdValue);
    gateRelease   = make ("gaterelease", "Porte : relâchement"_fr, releaseRange, ms, gateReleaseValue);
}

DenoisePlugin::~DenoisePlugin()
{
    notifyListenersOfDeletion();

    for (auto p : getAllParams())
        p->detachFromCurrentValue();
}

juce::Array<te::AutomatableParameter*> DenoisePlugin::getAllParams() const
{
    return { reduction.get(), sensitivity.get(), gateRange.get(), gateThreshold.get(), gateRelease.get() };
}

void DenoisePlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    fft = std::make_unique<juce::dsp::FFT> (fftOrder);
    window.resize ((size_t) fftSize);
    frame.assign ((size_t) fftSize * 2, 0.0f);

    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);

    // La remise à l'échelle : un aller-retour (transformée puis inverse) doit rendre le son tel quel ;
    // les fenêtres (analyse et synthèse) se recouvrent 4 fois : leur somme au carré vaut 1,5
    std::vector<float> test ((size_t) fftSize * 2, 0.0f);

    for (int i = 0; i < fftSize; ++i)
        test[(size_t) i] = std::sin ((float) i * 0.37f) + 0.5f;

    const float before = test[(size_t) fftSize / 3];
    fft->performRealOnlyForwardTransform (test.data());
    fft->performRealOnlyInverseTransform (test.data());
    const float roundTrip = std::abs (before) > 1.0e-6f ? test[(size_t) fftSize / 3] / before : 1.0f;

    double sumSq = 0.0;

    for (auto w : window)
        sumSq += (double) w * w;

    scale = (float) ((double) hopSize / sumSq) / (std::abs (roundTrip) > 1.0e-6f ? roundTrip : 1.0f);

    smoothedPower.assign ((size_t) numBins, 0.0f);
    subMin.assign ((size_t) numBins, std::numeric_limits<float>::max());
    noise.assign ((size_t) numBins, 0.0f);
    gains.assign ((size_t) numBins, 1.0f);
    framePower.assign ((size_t) numBins, 0.0f);
    wanted.assign ((size_t) numBins, 1.0f);
    decision.assign ((size_t) numBins, 0.0f);

    for (auto& spec : spectra)
        spec.assign ((size_t) fftSize * 2, 0.0f);

    pastMins.assign ((size_t) subWindows, std::vector<float> ((size_t) numBins, std::numeric_limits<float>::max()));

    for (auto& c : channels)
    {
        c.inRing.assign ((size_t) fftSize, 0.0f);
        c.outRing.assign ((size_t) fftSize, 0.0f);
    }

    reset();
}

void DenoisePlugin::deinitialise() {}

void DenoisePlugin::reset()
{
    for (auto& c : channels)
    {
        std::fill (c.inRing.begin(), c.inRing.end(), 0.0f);
        std::fill (c.outRing.begin(), c.outRing.end(), 0.0f);
        c.pos = 0;
        c.hopCount = 0;
    }

    // Le bruit déjà appris est gardé (la lecture qui repart ne le fait pas réapprendre)
    std::fill (gains.begin(), gains.end(), 1.0f);
    std::fill (decision.begin(), decision.end(), 0.0f);
    framesAfterReset = 0;
    gateEnv = 0.0f;
    gateGain = 1.0f;
    gateHold = 0;
}

//==============================================================================
void DenoisePlugin::updateNoiseEstimate()
{
    // Les premières trames après une remise à zéro contiennent encore du silence numérique, comme les passages
    // tout à fait muets (avant un clip) : ils ne disent rien du bruit de fond, on ne les apprend pas
    double frameTotal = 0.0;

    for (auto p : framePower)
        frameTotal += p;

    if (frameTotal < 1.0e-9)
    {
        framesAfterReset = 0;       // après du silence, les trames suivantes sont encore à moitié vides
        return;
    }

    if (++framesAfterReset <= fftSize / hopSize)
        return;

    // Le niveau de chaque bande, lissé ; le plus bas sur ~1,5 s (8 morceaux de 16 trames) : le bruit de fond
    const bool first = framesSinceStart == 0;

    for (int k = 0; k < numBins; ++k)
    {
        auto& s = smoothedPower[(size_t) k];
        s = first ? framePower[(size_t) k] : 0.8f * s + 0.2f * framePower[(size_t) k];
        subMin[(size_t) k] = juce::jmin (subMin[(size_t) k], s);
    }

    if (++subCount >= subLength)
    {
        pastMins[(size_t) pastIndex] = subMin;
        pastIndex = (pastIndex + 1) % subWindows;
        pastFilled = juce::jmin (pastFilled + 1, subWindows);
        std::fill (subMin.begin(), subMin.end(), std::numeric_limits<float>::max());
        subCount = 0;
    }

    constexpr float bias = 2.0f;     // le plus bas d'un niveau qui fluctue est plus bas que sa moyenne
    double total = 0.0;

    for (int k = 0; k < numBins; ++k)
    {
        float m = subMin[(size_t) k];

        for (int w = 0; w < pastFilled; ++w)
            m = juce::jmin (m, pastMins[(size_t) w][(size_t) k]);

        if (m == std::numeric_limits<float>::max())
            m = smoothedPower[(size_t) k];

        noise[(size_t) k] = bias * m;
        total += noise[(size_t) k];
    }

    // Le niveau du bruit appris, en dB (Parseval : la puissance des bandes ramenée au son)
    double windowSq = 0.0;

    for (auto w : window)
        windowSq += (double) w * w;

    const double meanSquare = (2.0 / fftSize) * total / juce::jmax (1.0e-9, windowSq);
    noiseFloorDb = (float) (10.0 * std::log10 (meanSquare + 1.0e-14));
    ++framesSinceStart;
}

void DenoisePlugin::processFrame (int)
{
    const int numCh = numActiveChannels;
    const float reductionDb = reduction->getCurrentValue();
    const float gmin = juce::Decibels::decibelsToGain (-reductionDb);
    const float threshold = std::pow (10.0f, sensitivity->getCurrentValue() / 10.0f);

    // 1) Le spectre de chaque voie, et leur puissance moyenne
    std::fill (framePower.begin(), framePower.end(), 0.0f);

    for (int ch = 0; ch < numCh; ++ch)
    {
        auto& c = channels[ch];
        auto& spec = spectra[ch];
        std::fill (spec.begin(), spec.end(), 0.0f);

        for (int i = 0; i < fftSize; ++i)
            spec[(size_t) i] = c.inRing[(size_t) ((c.pos + i) % fftSize)] * window[(size_t) i];

        fft->performRealOnlyForwardTransform (spec.data(), true);

        for (int k = 0; k < numBins; ++k)
        {
            const float re = spec[(size_t) k * 2], im = spec[(size_t) k * 2 + 1];
            framePower[(size_t) k] += (re * re + im * im) / (float) numCh;
        }
    }

    updateNoiseEstimate();

    // 2) Le gain de chaque bande : baissée si elle ne dépasse pas assez le bruit. La décision se prend sur un niveau
    //    lissé (3 bandes voisines, 2 trames) : le bruit ne passe plus par à-coups (« bruit musical »)
    double weighted = 0.0, totalPower = 0.0;

    for (int k = 0; k < numBins; ++k)
    {
        const float a = framePower[(size_t) juce::jmax (0, k - 1)], b = framePower[(size_t) k], c = framePower[(size_t) juce::jmin (numBins - 1, k + 1)];
        auto& d = decision[(size_t) k];
        d = 0.5f * d + 0.5f * (0.25f * a + 0.5f * b + 0.25f * c);

        const float p = juce::jmax (d, 1.0e-20f);
        const float g = reductionDb < 0.05f ? 1.0f : juce::jmax (gmin, 1.0f - std::sqrt (threshold * noise[(size_t) k] / p));
        auto& prev = gains[(size_t) k];
        prev = g > prev ? g : prev + 0.5f * (g - prev);      // s'ouvre tout de suite, se referme en ~25 ms
        wanted[(size_t) k] = prev;
        weighted += (double) framePower[(size_t) k] * prev * prev;
        totalPower += framePower[(size_t) k];
    }

    currentReductionDb = totalPower > 0.0 ? (float) (-10.0 * std::log10 (juce::jmax (1.0e-12, weighted / totalPower))) : 0.0f;

    // 3) Retour au son, par recouvrement des trames
    for (int ch = 0; ch < numCh; ++ch)
    {
        auto& spec = spectra[ch];
        auto& c = channels[ch];

        for (int k = 0; k < numBins; ++k)
        {
            spec[(size_t) k * 2] *= wanted[(size_t) k];
            spec[(size_t) k * 2 + 1] *= wanted[(size_t) k];
        }

        fft->performRealOnlyInverseTransform (spec.data());

        for (int i = 0; i < fftSize; ++i)
            c.outRing[(size_t) ((c.pos + i) % fftSize)] += spec[(size_t) i] * window[(size_t) i] * scale;
    }
}

void DenoisePlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fft == nullptr)
        return;

    SCOPED_REALTIME_CHECK

    auto& buffer = *fc.destBuffer;
    numActiveChannels = juce::jmin (2, buffer.getNumChannels());
    const int start = fc.bufferStartSample, num = fc.bufferNumSamples;

    if (numActiveChannels == 0 || num <= 0)
        return;

    float* data[2] = { buffer.getWritePointer (0, start), numActiveChannels > 1 ? buffer.getWritePointer (1, start) : nullptr };

    const float range = gateRange->getCurrentValue();
    const float gateThresholdGain = juce::Decibels::decibelsToGain (gateThreshold->getCurrentValue());
    const float closedGain = juce::Decibels::decibelsToGain (-range);
    const float envRelease = coeffFor (sampleRate, 50.0f), openCoeff = coeffFor (sampleRate, 1.0f);
    const float closeCoeff = coeffFor (sampleRate, gateRelease->getCurrentValue());
    const int holdSamples = (int) (0.05 * sampleRate);

    for (int i = 0; i < num; ++i)
    {
        for (int ch = 0; ch < numActiveChannels; ++ch)
        {
            auto& c = channels[ch];
            c.inRing[(size_t) c.pos] = data[ch][i];
            data[ch][i] = c.outRing[(size_t) c.pos];
            c.outRing[(size_t) c.pos] = 0.0f;
        }

        // Toutes les voies avancent ensemble
        for (int ch = 0; ch < numActiveChannels; ++ch)
            channels[ch].pos = (channels[ch].pos + 1) % fftSize;

        if (++channels[0].hopCount >= hopSize)
        {
            channels[0].hopCount = 0;
            processFrame (0);
        }

        // La porte, sur le son nettoyé
        if (range > 0.05f)
        {
            float level = 0.0f;

            for (int ch = 0; ch < numActiveChannels; ++ch)
                level = juce::jmax (level, std::abs (data[ch][i]));

            gateEnv = level > gateEnv ? level : gateEnv * envRelease;
            bool open = gateOpen.load();

            if (gateEnv > gateThresholdGain)
            {
                open = true;
                gateHold = holdSamples;
            }
            else if (gateEnv < gateThresholdGain * 0.7f && --gateHold <= 0)
            {
                open = false;
            }

            gateOpen = open;
            const float target = open ? 1.0f : closedGain;
            const float coeff = target > gateGain ? openCoeff : closeCoeff;
            gateGain = target + (gateGain - target) * coeff;

            for (int ch = 0; ch < numActiveChannels; ++ch)
                data[ch][i] *= gateGain;
        }
        else
        {
            gateGain = 1.0f;
            gateOpen = true;
        }
    }
}

void DenoisePlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, reductionValue, sensitivityValue, gateRangeValue, gateThresholdValue, gateReleaseValue);

    for (auto p : getAllParams())
        p->updateFromAttachedValue();
}

//==============================================================================
std::vector<DenoisePlugin::Preset> DenoisePlugin::getPresets()
{
    //        nom                                             réduction  seuil  porte  seuil porte  relâche
    return {
        { "Léger (garde l'air)"_fr,                              8.0f,  4.0f,  0.0f, -50.0f, 120.0f },
        { "Moyen",                                              14.0f,  6.0f,  0.0f, -50.0f, 120.0f },
        { "Fort (bruit de fond fort)",                          24.0f,  8.0f,  0.0f, -50.0f, 120.0f },
        { "Chambre avec ventilateur",                           18.0f,  6.0f, 12.0f, -48.0f, 150.0f },
        { "Porte seule (silence entre les phrases)",             0.0f,  6.0f, 30.0f, -45.0f, 120.0f },
        { "Neutre (rien)",                                       0.0f,  6.0f,  0.0f, -50.0f, 120.0f },
    };
}

void DenoisePlugin::applyPreset (const Preset& p)
{
    const std::pair<te::AutomatableParameter*, float> values[] = {
        { reduction.get(), p.reduction }, { sensitivity.get(), p.sensitivity }, { gateRange.get(), p.gateRange },
        { gateThreshold.get(), p.gateThreshold }, { gateRelease.get(), p.gateRelease } };

    for (auto& v : values)
        v.first->setParameter (v.second, juce::sendNotification);
}

//==============================================================================
// La fenêtre de « DOC ART Nettoyage »
//==============================================================================
namespace
{
    struct Knob  : public juce::Component
    {
        Knob (te::AutomatableParameter& p, const juce::String& label, float defaultValue) : param (p)
        {
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            auto range = p.getValueRange();
            slider.setNormalisableRange ({ (double) range.getStart(), (double) range.getEnd(),
                                           [r = p.valueRange] (double, double, double v) { return (double) r.convertFrom0to1 ((float) v); },
                                           [r = p.valueRange] (double, double, double v) { return (double) r.convertTo0to1 ((float) v); } });
            slider.setValue (p.getCurrentValue(), juce::dontSendNotification);
            slider.setDoubleClickReturnValue (true, defaultValue);
            slider.setWantsKeyboardFocus (false);
            slider.setColour (juce::Slider::rotarySliderFillColourId, Theme::gold);
            slider.onDragStart = [this] { param.getEdit().getUndoManager().beginNewTransaction (param.getParameterName()); };
            slider.onValueChange = [this] { param.setParameter ((float) slider.getValue(), juce::sendNotification); };
            addAndMakeVisible (slider);

            name.setText (label, juce::dontSendNotification);
            name.setJustificationType (juce::Justification::centred);
            name.setFont (Theme::font (11.0f, true));
            name.setColour (juce::Label::textColourId, Theme::textDim);
            addAndMakeVisible (name);

            value.setJustificationType (juce::Justification::centred);
            value.setFont (Theme::font (11.0f));
            value.setColour (juce::Label::textColourId, Theme::text);
            addAndMakeVisible (value);
            sync();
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
            name.setBounds (r.removeFromTop (16));
            value.setBounds (r.removeFromBottom (16));
            slider.setBounds (r.reduced (4));
        }

        te::AutomatableParameter& param;
        juce::Slider slider;
        juce::Label name, value;
    };

    struct DenoiseEditor  : public te::Plugin::EditorComponent,
                            private juce::Timer
    {
        DenoiseEditor (DenoisePlugin& p) : plugin (p)
        {
            auto add = [this] (te::AutomatableParameter& param, const juce::String& label, float def)
            {
                addAndMakeVisible (knobs.add (new Knob (param, label, def)));
            };

            add (*plugin.reduction, "RÉDUCTION"_fr, 12.0f);
            add (*plugin.sensitivity, "SEUIL", 6.0f);
            add (*plugin.gateRange, "PROFONDEUR", 0.0f);
            add (*plugin.gateThreshold, "SEUIL", -50.0f);
            add (*plugin.gateRelease, "RELÂCHE"_fr, 120.0f);

            juce::StringArray names;

            for (auto& pr : DenoisePlugin::getPresets())
                names.add (pr.name);

            presets = std::make_unique<PresetBar> (plugin, names, [this] (int i)
            {
                auto list = DenoisePlugin::getPresets();

                if (juce::isPositiveAndBelow (i, (int) list.size()))
                    plugin.applyPreset (list[(size_t) i]);
            });

            addAndMakeVisible (*presets);
            setSize (620, 300);
            startTimerHz (15);
        }

        bool allowWindowResizing() override                                 { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override  { return nullptr; }

        void timerCallback() override
        {
            for (auto* k : knobs)
                k->sync();

            reductionShown = juce::jmax (plugin.getCurrentReductionDb(), reductionShown * 0.8f);
            repaint (meterArea);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::surface1);
            auto header = getLocalBounds().removeFromTop (44);
            g.setColour (Theme::gold);
            g.setFont (Theme::font (17.0f, true));
            g.drawText (DenoisePlugin::getPluginName(), header.reduced (16, 0), juce::Justification::centredLeft, false);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawText ("le bruit de fond, appris tout seul", header.reduced (16, 0).withTrimmedLeft (178), juce::Justification::centredLeft, false);

            const juce::String sectionNames[] = { "RÉDUCTION DU BRUIT"_fr, "PORTE (SILENCE ENTRE LES PHRASES)" };

            for (int s = 0; s < 2; ++s)
            {
                auto r = sectionBounds[s];
                g.setColour (Theme::surface2);
                g.fillRoundedRectangle (r.toFloat(), 6.0f);
                g.setColour (Theme::textFaint);
                g.setFont (Theme::captionFont());
                g.drawText (sectionNames[s], r.removeFromTop (18).reduced (8, 0), juce::Justification::centredLeft, false);
            }

            auto m = meterArea;
            g.setFont (Theme::font (11.0f, true));
            g.setColour (Theme::textDim);
            const float floor = plugin.getNoiseFloorDb();
            g.drawText ("BRUIT DE FOND APPRIS : " + (floor > -110.0f ? juce::String (juce::roundToInt (floor)) + " dB" : juce::String ("-")),
                        m.removeFromTop (16), juce::Justification::centredLeft, false);
            m.removeFromTop (4);

            auto bar = m.removeFromTop (14);
            g.setColour (Theme::textFaint);
            g.drawText ("RETIRÉ"_fr, bar.removeFromLeft (64), juce::Justification::centredLeft, false);
            g.setColour (juce::Colour (0xff0b0c0d));
            g.fillRect (bar);
            g.setColour (Theme::gold);
            g.fillRect (bar.toFloat().withWidth ((float) bar.getWidth() * juce::jlimit (0.0f, 1.0f, reductionShown / 30.0f)));
            g.setColour (Theme::text);
            g.drawText ("-" + juce::String (reductionShown, 1) + " dB", bar.reduced (4, 0), juce::Justification::centredRight, false);

            g.setColour (plugin.isGateOpen() ? Theme::gold : Theme::textFaint);
            g.drawText (plugin.gateRange->getCurrentValue() < 0.05f ? juce::String ("porte éteinte"_fr)
                                                                    : (plugin.isGateOpen() ? juce::String ("porte ouverte") : juce::String ("porte fermée"_fr)),
                        meterArea.withTrimmedTop (34), juce::Justification::centredRight, false);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 0);
            auto header = r.removeFromTop (44);
            presets->setBounds (header.removeFromRight (230).reduced (0, 9));
            meterArea = r.removeFromBottom (60).reduced (4, 6);

            const int widths[] = { 2, 3 };
            const int unit = (r.getWidth() - 8) / 5;
            int k = 0;

            for (int s = 0; s < 2; ++s)
            {
                auto sec = r.removeFromLeft (unit * widths[s]);
                r.removeFromLeft (8);
                sectionBounds[s] = sec;
                auto inner = sec.withTrimmedTop (20).reduced (2, 6);
                const int kw = inner.getWidth() / widths[s];

                for (int i = 0; i < widths[s]; ++i)
                    knobs[k++]->setBounds (inner.removeFromLeft (kw));
            }
        }

        DenoisePlugin& plugin;
        juce::OwnedArray<Knob> knobs;
        std::unique_ptr<PresetBar> presets;
        juce::Rectangle<int> sectionBounds[2], meterArea;
        float reductionShown = 0.0f;
    };
}

std::unique_ptr<te::Plugin::EditorComponent> DenoisePlugin::createEditor()
{
    return std::make_unique<DenoiseEditor> (*this);
}
