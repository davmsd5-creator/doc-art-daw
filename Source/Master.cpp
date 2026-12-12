#include "Master.h"
#include "Presets.h"

//==============================================================================
// Le traitement
//==============================================================================
namespace
{
    constexpr float ln10Over20 = 0.11512925464970229f;
    constexpr float glueKneeDb = 6.0f;

    int lookaheadFor (double sampleRate)
    {
        return juce::jmax (8, juce::roundToInt (0.002 * sampleRate));
    }

    void setHighPass (double& b0, double& b1, double& b2, double& a1, double& a2, double fs, double f0)
    {
        const double w0 = juce::MathConstants<double>::twoPi * juce::jmin (f0, 0.45 * fs) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.7071067811865476);
        const double a0 = 1.0 + alpha;
        b0 = (1.0 + cw) * 0.5 / a0;
        b1 = -(1.0 + cw) / a0;
        b2 = (1.0 + cw) * 0.5 / a0;
        a1 = -2.0 * cw / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void setShelf (double& b0, double& b1, double& b2, double& a1, double& a2, double fs, double f0, double gainDb, bool high)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = juce::MathConstants<double>::twoPi * juce::jmin (f0, 0.42 * fs) / fs;
        const double cw = std::cos (w0), sw = std::sin (w0);
        const double alpha = sw / 2.0 * std::sqrt (2.0);
        const double k = 2.0 * std::sqrt (A) * alpha;
        double B0, B1, B2, A0, A1, A2;

        if (high)
        {
            B0 = A * ((A + 1.0) + (A - 1.0) * cw + k);
            B1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw);
            B2 = A * ((A + 1.0) + (A - 1.0) * cw - k);
            A0 = (A + 1.0) - (A - 1.0) * cw + k;
            A1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw);
            A2 = (A + 1.0) - (A - 1.0) * cw - k;
        }
        else
        {
            B0 = A * ((A + 1.0) - (A - 1.0) * cw + k);
            B1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw);
            B2 = A * ((A + 1.0) - (A - 1.0) * cw - k);
            A0 = (A + 1.0) + (A - 1.0) * cw + k;
            A1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw);
            A2 = (A + 1.0) + (A - 1.0) * cw - k;
        }

        b0 = B0 / A0;
        b1 = B1 / A0;
        b2 = B2 / A0;
        a1 = A1 / A0;
        a2 = A2 / A0;
    }
}

int MasterDsp::latencyFor (double sampleRate)
{
    return Loudness::TruePeakDetector::halfTaps + lookaheadFor (sampleRate) - 1;
}

void MasterDsp::prepare (double sr)
{
    sampleRate = sr;
    lookahead = lookaheadFor (sr);
    latency = latencyFor (sr);

    minValues.assign ((size_t) lookahead + 1, 1.0f);
    minIndexes.assign ((size_t) lookahead + 1, 0);
    averageRing.assign ((size_t) lookahead, 1.0f);

    for (auto& d : delayLines)
        d.assign ((size_t) latency, 0.0f);

    compAttack = (float) std::exp (-1.0 / (0.030 * sr));
    compRelease = (float) std::exp (-1.0 / (0.250 * sr));
    releaseStep = (float) (1.0 - std::exp (-1.0 / (0.120 * sr)));
    gainSmoothing = (float) std::exp (-1.0 / (0.010 * sr));

    const auto s = settings;
    settings.gainDb += 1.0f;        // force le calcul de tous les réglages
    setSettings (s);
    updateFilters();                // la fréquence d'échantillonnage a pu changer
    reset();
}

void MasterDsp::reset()
{
    lowCut.reset();
    bass.reset();
    air.reset();
    compGrDb = 0.0f;

    for (auto& d : detectors)
        d.reset();

    lastInterval[0] = lastInterval[1] = 0.0f;
    minHead = minSize = 0;
    sampleIndex = 0;
    std::fill (averageRing.begin(), averageRing.end(), 1.0f);
    averageSum = (double) lookahead;
    averagePos = 0;
    releasedGain = 1.0f;

    for (auto& d : delayLines)
        std::fill (d.begin(), d.end(), 0.0f);

    delayPos = 0;
    gainLin = targetGainLin;
    compressionDb = limitingDb = maxLimitingDb = 0.0f;
}

void MasterDsp::setSettings (const Settings& s)
{
    if (s == settings)
        return;

    const bool toneChanged = s.lowCutHz != settings.lowCutHz || s.bassDb != settings.bassDb || s.airDb != settings.airDb;
    settings = s;
    targetGainLin = juce::Decibels::decibelsToGain (s.gainDb);
    compThreshold = -6.0f - 12.0f * juce::jlimit (0.0f, 1.0f, s.glue);
    compRatio = 1.0f + 2.0f * juce::jlimit (0.0f, 1.0f, s.glue);
    ceilingLin = juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, 0.0f, s.ceilingDb));
    internalCeiling = ceilingLin * juce::Decibels::decibelsToGain (-0.1f);     // une petite marge de sécurité

    if (toneChanged || lowCut.b0 == 1.0)
        updateFilters();
}

void MasterDsp::updateFilters()
{
    setHighPass (lowCut.b0, lowCut.b1, lowCut.b2, lowCut.a1, lowCut.a2, sampleRate, settings.lowCutHz);
    setShelf (bass.b0, bass.b1, bass.b2, bass.a1, bass.a2, sampleRate, 100.0, settings.bassDb, false);
    setShelf (air.b0, air.b1, air.b2, air.a1, air.a2, sampleRate, 10000.0, settings.airDb, true);
}

void MasterDsp::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    const int nc = juce::jmin (2, numChannels);

    if (nc <= 0 || numSamples <= 0 || averageRing.empty())
        return;

    const bool useGlue = settings.glue > 0.001f;
    const float slope = 1.0f / compRatio - 1.0f;
    const int capacity = (int) minValues.size();
    float maxCompression = 0.0f, minGain = 1.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        gainLin = targetGainLin + (gainLin - targetGainLin) * gainSmoothing;
        float s[2] = { 0.0f, 0.0f };

        // 1-2) Gain et ton
        for (int c = 0; c < nc; ++c)
        {
            float x = channels[c][i] * gainLin;
            x = lowCut.process (x, c);
            x = bass.process (x, c);
            s[c] = air.process (x, c);
        }

        // 3) La colle (les deux canaux ensemble, pour garder l'image stéréo)
        if (useGlue)
        {
            const float level = juce::jmax (std::abs (s[0]), std::abs (s[1]));
            const float over = (level > 1.0e-6f ? 20.0f * std::log10 (level) : -120.0f) - compThreshold;
            float target = 0.0f;

            if (2.0f * over > glueKneeDb)
            {
                target = slope * over;
            }
            else if (2.0f * over > -glueKneeDb)
            {
                const float t = over + glueKneeDb * 0.5f;
                target = slope * t * t / (2.0f * glueKneeDb);
            }

            compGrDb = target + (compGrDb - target) * (target < compGrDb ? compAttack : compRelease);
            const float g = std::exp (compGrDb * ln10Over20);
            s[0] *= g;
            s[1] *= g;
            maxCompression = juce::jmax (maxCompression, -compGrDb);
        }

        // 4) Le limiteur : la crête réelle autour de l'échantillon, liée entre les canaux
        float peak = 0.0f;

        for (int c = 0; c < nc; ++c)
        {
            const float interval = detectors[c].push (s[c]);
            peak = juce::jmax (peak, interval, lastInterval[c]);
            lastInterval[c] = interval;
        }

        const float required = peak > internalCeiling ? internalCeiling / peak : 1.0f;

        // Le plus petit gain demandé sur les `lookahead` derniers échantillons (file monotone)
        while (minSize > 0 && minValues[(size_t) ((minHead + minSize - 1) % capacity)] >= required)
            --minSize;

        const int tail = (minHead + minSize) % capacity;
        minValues[(size_t) tail] = required;
        minIndexes[(size_t) tail] = sampleIndex;
        ++minSize;

        while (minIndexes[(size_t) minHead] <= sampleIndex - lookahead)
        {
            minHead = (minHead + 1) % capacity;
            --minSize;
        }

        ++sampleIndex;

        // Remontée douce (120 ms), puis moyenne sur la fenêtre : le gain est déjà bas quand la crête arrive
        releasedGain = juce::jmin (minValues[(size_t) minHead], releasedGain + (1.0f - releasedGain) * releaseStep);
        averageSum += (double) releasedGain - (double) averageRing[(size_t) averagePos];
        averageRing[(size_t) averagePos] = releasedGain;
        averagePos = (averagePos + 1) % lookahead;
        const float g = (float) (averageSum / (double) lookahead);
        minGain = juce::jmin (minGain, g);

        for (int c = 0; c < nc; ++c)
        {
            auto& line = delayLines[c];
            const float delayed = line[(size_t) delayPos];
            line[(size_t) delayPos] = s[c];
            channels[c][i] = juce::jlimit (-ceilingLin, ceilingLin, delayed * g);
        }

        delayPos = (delayPos + 1) % latency;
    }

    const float limiting = minGain < 1.0f ? -juce::Decibels::gainToDecibels (minGain, -100.0f) : 0.0f;
    compressionDb = maxCompression;
    limitingDb = limiting;

    if (limiting > maxLimitingDb.load())
        maxLimitingDb = limiting;
}

juce::AudioBuffer<float> MasterDsp::renderOffline (const juce::AudioBuffer<float>& in, double sampleRate, const Settings& s, float* maxLimiting)
{
    MasterDsp dsp;
    dsp.setSettings (s);
    dsp.prepare (sampleRate);

    const int nc = juce::jlimit (1, 2, in.getNumChannels()), n = in.getNumSamples(), delay = dsp.getLatencySamples();
    juce::AudioBuffer<float> out (nc, n), chunk (nc, 4096);
    out.clear();

    // Morceau par morceau ; le résultat est écrit `delay` échantillons plus tôt (le retard du limiteur est retiré)
    for (int pos = 0; pos < n + delay; pos += 4096)
    {
        const int len = juce::jmin (4096, n + delay - pos);
        chunk.clear();

        for (int c = 0; c < nc; ++c)
            if (pos < n)
                chunk.copyFrom (c, 0, in, juce::jmin (c, in.getNumChannels() - 1), pos, juce::jmin (len, n - pos));

        float* p[2] = { chunk.getWritePointer (0), nc > 1 ? chunk.getWritePointer (1) : nullptr };
        dsp.process (p, nc, len);

        for (int i = 0; i < len; ++i)
        {
            const int dest = pos + i - delay;

            if (dest >= 0 && dest < n)
                for (int c = 0; c < nc; ++c)
                    out.setSample (c, dest, chunk.getSample (c, i));
        }
    }

    if (maxLimiting != nullptr)
        *maxLimiting = dsp.getMaxLimitingDb();

    return out;
}

//==============================================================================
// L'effet
//==============================================================================
const char* MasterPlugin::xmlTypeName = "docartMaster";

namespace
{
    const juce::Identifier gainID ("msGain"), lowCutID ("msLowCut"), bassID ("msBass"), airID ("msAir"),
                           glueID ("msGlue"), ceilingID ("msCeiling");

    juce::String comma (float v, int decimals = 1)  { return juce::String (v, decimals).replaceCharacter ('.', ','); }
    juce::String signedDb (float v)                 { return (v > 0.04f ? "+" : "") + comma (v) + " dB"; }
    juce::String hzText (float v)                   { return juce::String (juce::roundToInt (v)) + " Hz"; }
    juce::String percentText (float v)              { return juce::String (juce::roundToInt (v)) + " %"; }
    juce::String ceilingText (float v)              { return comma (v) + " dBTP"; }
}

MasterPlugin::MasterPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();

    gainValue.referTo (state, gainID, um, 0.0f);
    lowCutValue.referTo (state, lowCutID, um, 25.0f);
    bassValue.referTo (state, bassID, um, 0.0f);
    airValue.referTo (state, airID, um, 0.0f);
    glueValue.referTo (state, glueID, um, 25.0f);
    ceilingValue.referTo (state, ceilingID, um, -1.0f);

    auto make = [this] (const char* id, const juce::String& name, juce::NormalisableRange<float> range,
                        std::function<juce::String (float)> toText, juce::CachedValue<float>& value)
    {
        auto p = addParam (id, name, range, toText, [] (const juce::String& s) { return s.replaceCharacter (',', '.').getFloatValue(); });
        p->attachToCurrentValue (value);
        return p;
    };

    gain       = make ("gain", "Gain", { -12.0f, 24.0f }, signedDb, gainValue);
    lowCutFreq = make ("lowcut", "Coupe-bas", { 10.0f, 60.0f }, hzText, lowCutValue);
    bass       = make ("bass", "Grave", { -4.0f, 4.0f }, signedDb, bassValue);
    air        = make ("air", "Air", { -4.0f, 4.0f }, signedDb, airValue);
    glue       = make ("glue", "Colle", { 0.0f, 100.0f }, percentText, glueValue);
    ceiling    = make ("ceiling", "Plafond", { -3.0f, -0.1f }, ceilingText, ceilingValue);
}

MasterPlugin::~MasterPlugin()
{
    notifyListenersOfDeletion();

    for (auto p : getAllParams())
        p->detachFromCurrentValue();
}

juce::Array<te::AutomatableParameter*> MasterPlugin::getAllParams() const
{
    return { gain.get(), lowCutFreq.get(), bass.get(), air.get(), glue.get(), ceiling.get() };
}

MasterDsp::Settings MasterPlugin::getSettings() const
{
    MasterDsp::Settings s;
    s.gainDb = gain->getCurrentValue();
    s.lowCutHz = lowCutFreq->getCurrentValue();
    s.bassDb = bass->getCurrentValue();
    s.airDb = air->getCurrentValue();
    s.glue = glue->getCurrentValue() / 100.0f;
    s.ceilingDb = ceiling->getCurrentValue();
    return s;
}

void MasterPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    dsp.setSettings (getSettings());
    dsp.prepare (sampleRate);
    meter.prepare (sampleRate);
    reset();
}

void MasterPlugin::deinitialise() {}

void MasterPlugin::reset()
{
    dsp.reset();

    for (auto& p : outputPeak)
        p.reset();
}

void MasterPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    SCOPED_REALTIME_CHECK

    auto& buffer = *fc.destBuffer;
    const int nc = juce::jmin (2, buffer.getNumChannels());
    const int start = fc.bufferStartSample, num = fc.bufferNumSamples;

    if (nc == 0 || num <= 0)
        return;

    // La loudness intégrée repart de zéro à chaque lecture (ou sur demande de la fenêtre)
    if (meterResetRequested.exchange (false) || (fc.isPlaying && ! wasPlaying))
    {
        meter.reset();
        peakHold = 0.0f;
        truePeakDb = -100.0f;
    }

    wasPlaying = fc.isPlaying;

    float* data[2] = { buffer.getWritePointer (0, start), nc > 1 ? buffer.getWritePointer (1, start) : nullptr };
    dsp.setSettings (getSettings());
    dsp.process (data, nc, num);
    meter.process (data, nc, num);

    float peak = 0.0f;

    for (int c = 0; c < nc; ++c)
        for (int i = 0; i < num; ++i)
            peak = juce::jmax (peak, outputPeak[c].push (data[c][i]));

    if (peak >= peakHold)
    {
        peakHold = peak;
        peakHoldSamples = (int) (2.0 * sampleRate);
    }
    else if ((peakHoldSamples -= num) <= 0)
    {
        peakHold = juce::jmax (peak, peakHold * 0.97f);
    }

    truePeakDb = peakHold > 1.0e-6f ? juce::Decibels::gainToDecibels (peakHold) : -100.0f;
}

void MasterPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, gainValue, lowCutValue, bassValue, airValue, glueValue, ceilingValue);

    for (auto p : getAllParams())
        p->updateFromAttachedValue();
}

//==============================================================================
std::vector<MasterPlugin::Preset> MasterPlugin::getPresets()
{
    //        nom                                   coupe-bas  grave   air   colle  plafond
    return {
        { "Streaming naturel",                         25.0f,  0.0f,  0.5f, 20.0f, -1.0f },
        { "Afro / kizomba (chaud)",                    28.0f,  1.0f,  1.0f, 30.0f, -1.0f },
        { "Voix devant (brillant)",                    30.0f, -0.5f,  2.0f, 25.0f, -1.0f },
        { "Doux (garde les nuances)",                  20.0f,  0.0f,  0.0f, 10.0f, -1.0f },
        { "Serré (plus de punch)"_fr,                  30.0f,  0.5f,  1.0f, 45.0f, -1.0f },
        { "Neutre (limiteur seul)",                    10.0f,  0.0f,  0.0f,  0.0f, -1.0f },
    };
}

void MasterPlugin::applyPreset (const Preset& p)
{
    const std::pair<te::AutomatableParameter*, float> values[] = {
        { lowCutFreq.get(), p.lowCutHz }, { bass.get(), p.bassDb }, { air.get(), p.airDb },
        { glue.get(), p.gluePercent }, { ceiling.get(), p.ceilingDb } };

    for (auto& v : values)
        v.first->setParameter (v.second, juce::sendNotification);
}

//==============================================================================
// La fenêtre de « DOC ART Master »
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

    struct MasterEditor  : public te::Plugin::EditorComponent,
                           private juce::Timer
    {
        MasterEditor (MasterPlugin& p) : plugin (p)
        {
            auto add = [this] (te::AutomatableParameter& param, const juce::String& label, float def)
            {
                addAndMakeVisible (knobs.add (new Knob (param, label, def)));
            };

            add (*plugin.lowCutFreq, "COUPE-BAS", 25.0f);
            add (*plugin.bass, "GRAVE", 0.0f);
            add (*plugin.air, "AIR", 0.0f);
            add (*plugin.glue, "COLLE", 25.0f);
            add (*plugin.gain, "GAIN", 0.0f);
            add (*plugin.ceiling, "PLAFOND", -1.0f);

            juce::StringArray names;

            for (auto& pr : MasterPlugin::getPresets())
                names.add (pr.name);

            presets = std::make_unique<PresetBar> (plugin, names, [this] (int i)
            {
                auto list = MasterPlugin::getPresets();

                if (juce::isPositiveAndBelow (i, (int) list.size()))
                    plugin.applyPreset (list[(size_t) i]);
            });

            addAndMakeVisible (*presets);

            resetButton.setButtonText ("Remettre à zéro"_fr);
            resetButton.setColour (juce::TextButton::buttonColourId, Theme::surface3);
            resetButton.onClick = [this] { plugin.requestMeterReset(); };
            addAndMakeVisible (resetButton);

            setSize (780, 430);
            startTimerHz (12);
        }

        bool allowWindowResizing() override                                 { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override  { return nullptr; }

        void timerCallback() override
        {
            for (auto* k : knobs)
                k->sync();

            limitingShown = juce::jmax (plugin.getLimitingDb(), limitingShown * 0.85f);
            compressionShown = juce::jmax (plugin.getCompressionDb(), compressionShown * 0.85f);
            repaint (meterArea);
        }

        static juce::Colour colourFor (float lufs)
        {
            if (lufs < -99.0f)
                return Theme::textFaint;

            return std::abs (lufs + 14.0f) <= 1.0f ? Theme::play : (lufs > -13.0f ? Theme::mute : Theme::text);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::surface1);
            auto header = getLocalBounds().removeFromTop (44);
            g.setColour (Theme::gold);
            g.setFont (Theme::font (17.0f, true));
            g.drawText ("DOC ART Master", header.reduced (16, 0), juce::Justification::centredLeft, false);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawText ("le master pour le streaming : -14 LUFS, crête sous -1 dBTP"_fr, header.reduced (16, 0).withTrimmedLeft (152),
                        juce::Justification::centredLeft, false);

            const juce::String sectionNames[] = { "TON", "VOLUME" };

            for (int s = 0; s < 2; ++s)
            {
                auto r = sectionBounds[s];
                g.setColour (Theme::surface2);
                g.fillRoundedRectangle (r.toFloat(), 6.0f);
                g.setColour (Theme::textFaint);
                g.setFont (Theme::captionFont());
                g.drawText (sectionNames[s], r.removeFromTop (18).reduced (8, 0), juce::Justification::centredLeft, false);
            }

            // Les vumètres
            auto m = meterArea;
            g.setColour (Theme::surface2);
            g.fillRoundedRectangle (m.toFloat(), 6.0f);
            m = m.reduced (12, 8);

            auto numbers = m.removeFromLeft (330);
            const float values[] = { plugin.getIntegratedLufs(), plugin.getShortTermLufs(), plugin.getMomentaryLufs() };
            const juce::String labels[] = { "INTÉGRÉE (TOUT LE MORCEAU)"_fr, "COURT TERME (3 S)", "MOMENTANÉE"_fr };

            for (int k = 0; k < 3; ++k)
            {
                auto row = numbers.removeFromTop (k == 0 ? 52 : 30);
                g.setColour (Theme::textFaint);
                g.setFont (Theme::captionFont());
                g.drawText (labels[k], row.removeFromTop (14), juce::Justification::centredLeft, false);
                g.setColour (colourFor (values[k]));
                g.setFont (Theme::font (k == 0 ? 28.0f : 15.0f, true));
                g.drawText (Loudness::lufsText (values[k]), row, juce::Justification::centredLeft, false);
            }

            // La barre de loudness (court terme), de -30 à -6 LUFS, avec l'objectif à -14
            auto bar = numbers.removeFromTop (22).withTrimmedTop (6);
            auto xOf = [bar] (float lufs) { return (float) bar.getX() + (float) bar.getWidth() * juce::jlimit (0.0f, 1.0f, (lufs + 30.0f) / 24.0f); };
            g.setColour (juce::Colour (0xff0b0c0d));
            g.fillRect (bar);
            g.setColour (colourFor (values[1]).withAlpha (0.8f));
            g.fillRect (juce::Rectangle<float> ((float) bar.getX(), (float) bar.getY(), xOf (values[1]) - (float) bar.getX(), (float) bar.getHeight()));
            g.setColour (Theme::goldBright);
            g.fillRect (juce::Rectangle<float> (xOf (-14.0f) - 1.0f, (float) bar.getY() - 3.0f, 2.0f, (float) bar.getHeight() + 6.0f));
            g.setColour (Theme::textFaint);
            g.setFont (Theme::font (10.5f));
            g.drawText ("objectif -14", juce::Rectangle<int> ((int) xOf (-14.0f) - 40, bar.getBottom() + 2, 80, 12), juce::Justification::centred, false);

            // À droite : la crête réelle, le limiteur, la colle
            auto right = m.withTrimmedLeft (16);
            const float tp = plugin.getTruePeakDb();
            const bool over = tp > plugin.ceiling->getCurrentValue() + 0.1f;
            g.setColour (Theme::textFaint);
            g.setFont (Theme::captionFont());
            g.drawText ("CRÊTE RÉELLE (MAX)"_fr, right.removeFromTop (14), juce::Justification::centredLeft, false);
            g.setColour (over ? Theme::record : Theme::text);
            g.setFont (Theme::font (17.0f, true));
            g.drawText (Loudness::dbtpText (tp), right.removeFromTop (24), juce::Justification::centredLeft, false);
            right.removeFromTop (6);

            auto gr = [&g, &right] (const juce::String& label, float db, float full)
            {
                auto row = right.removeFromTop (16);
                g.setColour (Theme::textFaint);
                g.setFont (Theme::captionFont());
                g.drawText (label, row.removeFromLeft (84), juce::Justification::centredLeft, false);
                g.setColour (juce::Colour (0xff0b0c0d));
                g.fillRect (row);
                g.setColour (Theme::gold);
                g.fillRect (row.toFloat().withWidth ((float) row.getWidth() * juce::jlimit (0.0f, 1.0f, db / full)));
                g.setColour (Theme::text);
                g.setFont (Theme::font (11.0f, true));
                g.drawText ((db >= 0.05f ? "-" : "") + comma (db) + " dB", row.reduced (4, 0), juce::Justification::centredRight, false);
                right.removeFromTop (6);
            };

            gr ("LIMITEUR", limitingShown, 12.0f);
            gr ("COLLE", compressionShown, 6.0f);

            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawFittedText ("Projet > Préparer le master pour le streaming règle le Gain tout seul pour -14 LUFS. "
                              "À la main : lis INTÉGRÉE en écoutant tout le morceau, et monte le Gain jusqu'à -14."_fr,
                              right.removeFromTop (44), juce::Justification::topLeft, 3, 1.0f);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 0);
            auto header = r.removeFromTop (44);
            presets->setBounds (header.removeFromRight (230).reduced (0, 9));
            meterArea = r.removeFromBottom (190).withTrimmedBottom (10);
            resetButton.setBounds (meterArea.getX() + 222, meterArea.getY() + 30, 116, 24);
            r.removeFromBottom (8);

            const int unit = (r.getWidth() - 8) / 2;
            int k = 0;

            for (int s = 0; s < 2; ++s)
            {
                auto sec = r.removeFromLeft (unit);
                r.removeFromLeft (8);
                sectionBounds[s] = sec;
                auto inner = sec.withTrimmedTop (20).reduced (2, 6);
                const int kw = inner.getWidth() / 3;

                for (int i = 0; i < 3; ++i)
                    knobs[k++]->setBounds (inner.removeFromLeft (kw));
            }
        }

        MasterPlugin& plugin;
        juce::OwnedArray<Knob> knobs;
        std::unique_ptr<PresetBar> presets;
        juce::TextButton resetButton;
        juce::Rectangle<int> sectionBounds[2], meterArea;
        float limitingShown = 0.0f, compressionShown = 0.0f;
    };
}

std::unique_ptr<te::Plugin::EditorComponent> MasterPlugin::createEditor()
{
    return std::make_unique<MasterEditor> (*this);
}
