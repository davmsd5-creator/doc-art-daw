#include "VoiceChain.h"
#include "Presets.h"

const char* VoiceChainPlugin::xmlTypeName = "docartVoix";

namespace
{
    const juce::Identifier lowCutID ("vxLowCut"), mudID ("vxMud"), presenceID ("vxPresence"), airID ("vxAir"),
                           deEssFreqID ("vxDeEssFreq"), deEssAmountID ("vxDeEss"), thresholdID ("vxThreshold"), ratioID ("vxRatio"),
                           attackID ("vxAttack"), releaseID ("vxRelease"), saturationID ("vxSaturation"), outputID ("vxOutput");

    juce::String hz (float v)       { return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }
    juce::String db (float v)       { return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB"; }
    juce::String ms (float v)       { return juce::String (juce::roundToInt (v)) + " ms"; }
    juce::String pct (float v)      { return juce::String (juce::roundToInt (v)) + " %"; }
    juce::String ratioText (float v) { return juce::String (v, 1) + ":1"; }

    float coeffFor (double sampleRate, float milliseconds)
    {
        return (float) std::exp (-1.0 / (juce::jmax (0.05, (double) milliseconds) * 0.001 * sampleRate));
    }
}

VoiceChainPlugin::VoiceChainPlugin (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();

    lowCutValue.referTo (state, lowCutID, um, 90.0f);
    mudValue.referTo (state, mudID, um, -2.0f);
    presenceValue.referTo (state, presenceID, um, 2.0f);
    airValue.referTo (state, airID, um, 2.0f);
    deEssFreqValue.referTo (state, deEssFreqID, um, 6500.0f);
    deEssAmountValue.referTo (state, deEssAmountID, um, 5.0f);
    thresholdValue.referTo (state, thresholdID, um, -18.0f);
    ratioValue.referTo (state, ratioID, um, 3.0f);
    attackValue.referTo (state, attackID, um, 10.0f);
    releaseValue.referTo (state, releaseID, um, 120.0f);
    saturationValue.referTo (state, saturationID, um, 10.0f);
    outputValue.referTo (state, outputID, um, 0.0f);

    auto make = [this] (const char* id, const juce::String& name, juce::NormalisableRange<float> range,
                        std::function<juce::String (float)> toText, juce::CachedValue<float>& value)
    {
        auto p = addParam (id, name, range, toText, [] (const juce::String& s) { return s.getFloatValue(); });
        p->attachToCurrentValue (value);
        return p;
    };

    auto skewed = [] (float lo, float hi, float centre) { juce::NormalisableRange<float> r (lo, hi); r.setSkewForCentre (centre); return r; };

    lowCut      = make ("lowcut", "Coupe-bas", skewed (20.0f, 400.0f, 100.0f), hz, lowCutValue);
    mud         = make ("mud", "Boue (300 Hz)", { -9.0f, 3.0f }, db, mudValue);
    presence    = make ("presence", "Présence (3 kHz)"_fr, { -6.0f, 9.0f }, db, presenceValue);
    air         = make ("air", "Air (12 kHz)", { -6.0f, 9.0f }, db, airValue);
    deEssFreq   = make ("deessfreq", "De-esser : fréquence"_fr, skewed (3000.0f, 10000.0f, 6000.0f), hz, deEssFreqValue);
    deEssAmount = make ("deess", "De-esser : intensité"_fr, { 0.0f, 15.0f }, db, deEssAmountValue);
    threshold   = make ("threshold", "Compresseur : seuil", { -40.0f, 0.0f }, db, thresholdValue);
    ratio       = make ("ratio", "Compresseur : ratio", skewed (1.0f, 10.0f, 3.0f), ratioText, ratioValue);
    attack      = make ("attack", "Compresseur : attaque", skewed (1.0f, 50.0f, 10.0f), ms, attackValue);
    release     = make ("release", "Compresseur : relâchement"_fr, skewed (30.0f, 500.0f, 120.0f), ms, releaseValue);
    saturation  = make ("saturation", "Saturation (chaleur)", { 0.0f, 100.0f }, pct, saturationValue);
    output      = make ("output", "Volume de sortie", { -12.0f, 12.0f }, db, outputValue);
}

VoiceChainPlugin::~VoiceChainPlugin()
{
    notifyListenersOfDeletion();

    for (auto p : getAllParams())
        p->detachFromCurrentValue();
}

juce::Array<te::AutomatableParameter*> VoiceChainPlugin::getAllParams() const
{
    return { lowCut.get(), mud.get(), presence.get(), air.get(), deEssFreq.get(), deEssAmount.get(),
             threshold.get(), ratio.get(), attack.get(), release.get(), saturation.get(), output.get() };
}

void VoiceChainPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    sibilantSplit.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    sibilantSplit.prepare ({ sampleRate, (juce::uint32) juce::jmax (1, info.blockSizeSamples), 2 });
    updateCoefficients (true);
    reset();
}

void VoiceChainPlugin::deinitialise() {}

void VoiceChainPlugin::reset()
{
    for (int ch = 0; ch < 2; ++ch)
    {
        hpf[ch].reset();
        mudEq[ch].reset();
        presenceEq[ch].reset();
        airEq[ch].reset();
    }

    sibilantSplit.reset();
    envHigh = envLow = 0.0f;
    deEssGain = 1.0f;
    compGr = compDetector = 0.0f;
}

void VoiceChainPlugin::updateCoefficients (bool force)
{
    const float lc = lowCut->getCurrentValue(), m = mud->getCurrentValue(), p = presence->getCurrentValue(),
                a = air->getCurrentValue(), df = deEssFreq->getCurrentValue();
    const double nyquistSafe = sampleRate * 0.45;

    if (force || lc != lastLowCut)
    {
        lastLowCut = lc;
        auto c = juce::IIRCoefficients::makeHighPass (sampleRate, juce::jmin ((double) lc, nyquistSafe), 0.707);
        hpf[0].setCoefficients (c);
        hpf[1].setCoefficients (c);
    }

    if (force || m != lastMud)
    {
        lastMud = m;
        auto c = juce::IIRCoefficients::makePeakFilter (sampleRate, 300.0, 1.0, juce::Decibels::decibelsToGain (m));
        mudEq[0].setCoefficients (c);
        mudEq[1].setCoefficients (c);
    }

    if (force || p != lastPresence)
    {
        lastPresence = p;
        auto c = juce::IIRCoefficients::makePeakFilter (sampleRate, juce::jmin (3200.0, nyquistSafe), 0.9, juce::Decibels::decibelsToGain (p));
        presenceEq[0].setCoefficients (c);
        presenceEq[1].setCoefficients (c);
    }

    if (force || a != lastAir)
    {
        lastAir = a;
        auto c = juce::IIRCoefficients::makeHighShelf (sampleRate, juce::jmin (12000.0, nyquistSafe), 0.7, juce::Decibels::decibelsToGain (a));
        airEq[0].setCoefficients (c);
        airEq[1].setCoefficients (c);
    }

    if (force || df != lastDeEssFreq)
    {
        lastDeEssFreq = df;
        sibilantSplit.setCutoffFrequency ((float) juce::jmin ((double) df, nyquistSafe));
    }
}

void VoiceChainPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    SCOPED_REALTIME_CHECK

    updateCoefficients (false);

    auto& buffer = *fc.destBuffer;
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    const int start = fc.bufferStartSample, num = fc.bufferNumSamples;

    if (numChannels == 0 || num <= 0)
        return;

    float* data[2] = { buffer.getWritePointer (0, start), numChannels > 1 ? buffer.getWritePointer (1, start) : nullptr };

    // Réglages du bloc
    const float deEssMax = deEssAmount->getCurrentValue();
    const float th = threshold->getCurrentValue(), r = juce::jmax (1.0f, ratio->getCurrentValue());
    const float attackCoeff = coeffFor (sampleRate, attack->getCurrentValue());
    const float releaseCoeff = coeffFor (sampleRate, release->getCurrentValue());
    const float makeupDb = -th * (1.0f - 1.0f / r) * 0.5f;          // gain automatique : la voix garde à peu près son niveau
    const float sat = saturation->getCurrentValue() * 0.01f;
    const float drive = 1.0f + 3.0f * sat;
    const float outGain = juce::Decibels::decibelsToGain (output->getCurrentValue());
    const float envAttack = coeffFor (sampleRate, 0.5f), envRelease = coeffFor (sampleRate, 60.0f);
    const float gainSmooth = coeffFor (sampleRate, 2.0f);
    const float detectorRelease = coeffFor (sampleRate, 30.0f);
    const float knee = 6.0f;

    float maxDeEss = 0.0f, maxComp = 0.0f;

    for (int i = 0; i < num; ++i)
    {
        float low[2], high[2];
        float levelHigh = 0.0f, levelLow = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float v = data[ch][i];
            v = hpf[ch].processSingleSampleRaw (v);
            v = mudEq[ch].processSingleSampleRaw (v);
            v = presenceEq[ch].processSingleSampleRaw (v);
            v = airEq[ch].processSingleSampleRaw (v);

            // La voix d'un côté, les aigus (« s », « ch ») de l'autre : les deux se rajoutent sans déphasage
            sibilantSplit.processSample (ch, v, low[ch], high[ch]);
            levelHigh = juce::jmax (levelHigh, std::abs (high[ch]));
            levelLow = juce::jmax (levelLow, std::abs (low[ch]));
        }

        // De-esser : les aigus sont baissés seulement quand ils s'approchent du niveau de la voix
        // (une voix chantée a ses aigus 20 à 30 dB sous le reste ; un « s » les a au même niveau)
        envHigh = levelHigh > envHigh ? envAttack * envHigh + (1.0f - envAttack) * levelHigh : envRelease * envHigh + (1.0f - envRelease) * levelHigh;
        envLow = levelLow > envLow ? envAttack * envLow + (1.0f - envAttack) * levelLow : envRelease * envLow + (1.0f - envRelease) * levelLow;

        float reduction = 0.0f;

        if (deEssMax > 0.01f && envHigh > 1.0e-5f)
        {
            const float overDb = juce::Decibels::gainToDecibels (envHigh) - juce::Decibels::gainToDecibels (envLow * 0.25f + 1.0e-6f);
            reduction = juce::jlimit (0.0f, deEssMax, overDb * 1.5f);
        }

        const float targetGain = juce::Decibels::decibelsToGain (-reduction);
        deEssGain = gainSmooth * deEssGain + (1.0f - gainSmooth) * targetGain;
        maxDeEss = juce::jmax (maxDeEss, -juce::Decibels::gainToDecibels (deEssGain));

        float x[2], peak = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            x[ch] = low[ch] + high[ch] * deEssGain;
            peak = juce::jmax (peak, std::abs (x[ch]));
        }

        // Compresseur (les deux canaux ensemble), détecteur de crête puis attaque / relâchement, genou doux
        compDetector = juce::jmax (peak, compDetector * detectorRelease);
        const float levelDb = juce::Decibels::gainToDecibels (compDetector, -120.0f);
        const float over = levelDb - th;
        float targetGr = 0.0f;

        if (over > knee * 0.5f)
            targetGr = over * (1.0f - 1.0f / r);
        else if (over > -knee * 0.5f)
            targetGr = (1.0f - 1.0f / r) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

        compGr = targetGr > compGr ? attackCoeff * compGr + (1.0f - attackCoeff) * targetGr
                                   : releaseCoeff * compGr + (1.0f - releaseCoeff) * targetGr;
        maxComp = juce::jmax (maxComp, compGr);

        const float g = juce::Decibels::decibelsToGain (makeupDb - compGr) * outGain;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float v = x[ch] * g;

            // Saturation douce (chaleur), mélangée au son direct
            if (sat > 0.001f)
                v = (1.0f - sat) * v + sat * std::tanh (drive * v) / drive;

            data[ch][i] = v;
        }
    }

    deEssReduction = maxDeEss;
    compReduction = maxComp;
}

void VoiceChainPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, lowCutValue, mudValue, presenceValue, airValue, deEssFreqValue, deEssAmountValue,
                                      thresholdValue, ratioValue, attackValue, releaseValue, saturationValue, outputValue);

    for (auto p : getAllParams())
        p->updateFromAttachedValue();
}

//==============================================================================
std::vector<VoiceChainPlugin::Preset> VoiceChainPlugin::getPresets()
{
    //        nom                          coupe  boue  prés.  air  de-ess  int.  seuil ratio att.  rel.  sat.  sortie
    return {
        { "Lead afro (brillante)",          100, -2.5f, 3.0f, 3.5f, 6500, 6.0f, -20.0f, 3.5f, 8.0f, 110.0f, 15.0f, 0.0f },
        { "Lead douce (kizomba, zouk)",       85, -1.5f, 1.5f, 2.0f, 6000, 4.0f, -16.0f, 2.5f, 15.0f, 180.0f, 8.0f, 0.0f },
        { "Rap / parlé"_fr,                  110, -3.0f, 4.0f, 2.0f, 7000, 6.0f, -22.0f, 4.5f, 5.0f, 90.0f, 20.0f, 0.0f },
        { "Chœurs (en retrait)"_fr,           150, -3.0f, -1.0f, 3.0f, 6500, 7.0f, -20.0f, 3.0f, 12.0f, 150.0f, 5.0f, -2.0f },
        { "Ad-libs (présents)"_fr,            130, -2.0f, 4.5f, 2.5f, 7000, 5.0f, -24.0f, 5.0f, 4.0f, 80.0f, 30.0f, -1.0f },
        { "Neutre (tout à plat)"_fr,           20, 0.0f, 0.0f, 0.0f, 6500, 0.0f, 0.0f, 1.0f, 10.0f, 120.0f, 0.0f, 0.0f },
        // Rôles vocaux (cahier des charges V6) : mêmes réglages que la bibliothèque centrale
        { "Afrobeat Lead",                    100, -2.5f, 3.0f, 3.5f, 6500, 6.0f, -20.0f, 3.5f, 8.0f, 110.0f, 15.0f, 0.0f },
        { "Modern Lead",                       90, -2.0f, 2.5f, 3.0f, 6800, 5.0f, -19.0f, 3.0f, 10.0f, 130.0f, 10.0f, 0.0f },
        { "Smooth Lead",                       85, -1.5f, 1.5f, 2.0f, 6000, 4.0f, -16.0f, 2.5f, 15.0f, 180.0f, 8.0f, 0.0f },
        { "Choir Compression",                150, -3.0f, -1.0f, 3.0f, 6500, 7.0f, -20.0f, 3.0f, 12.0f, 150.0f, 5.0f, -2.0f },
        { "Soft Backings",                    140, -2.5f, 0.0f, 2.5f, 6200, 6.0f, -18.0f, 2.5f, 18.0f, 200.0f, 5.0f, -3.0f },
        { "Aggressive Ad-libs",               130, -2.0f, 4.5f, 2.5f, 7000, 5.0f, -24.0f, 5.0f, 4.0f, 80.0f, 30.0f, -1.0f },
        { "Clean Speech",                      90, -2.0f, 2.0f, 1.5f, 6500, 5.0f, -18.0f, 2.5f, 8.0f, 150.0f, 5.0f, 0.0f },
    };
}

void VoiceChainPlugin::applyPreset (const Preset& p)
{
    const std::pair<te::AutomatableParameter*, float> values[] = {
        { lowCut.get(), p.lowCut }, { mud.get(), p.mud }, { presence.get(), p.presence }, { air.get(), p.air },
        { deEssFreq.get(), p.deEssFreq }, { deEssAmount.get(), p.deEssAmount }, { threshold.get(), p.threshold },
        { ratio.get(), p.ratio }, { attack.get(), p.attack }, { release.get(), p.release },
        { saturation.get(), p.saturation }, { output.get(), p.output } };

    for (auto& v : values)
        v.first->setParameter (v.second, juce::sendNotification);
}

//==============================================================================
// La fenêtre de « DOC ART Voix »
//==============================================================================
namespace
{
    /** Un bouton rond relié à un réglage de l'effet (annulable, double-clic : valeur de départ). */
    struct ParamKnob  : public juce::Component
    {
        ParamKnob (te::AutomatableParameter& p, const juce::String& label, float defaultValue) : param (p)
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

    struct VoiceChainEditor  : public te::Plugin::EditorComponent,
                               private juce::Timer
    {
        VoiceChainEditor (VoiceChainPlugin& p) : plugin (p)
        {
            auto add = [this] (te::AutomatableParameter& param, const juce::String& label, float def)
            {
                addAndMakeVisible (knobs.add (new ParamKnob (param, label, def)));
            };

            add (*plugin.lowCut, "COUPE-BAS", 90.0f);
            add (*plugin.mud, "BOUE", -2.0f);
            add (*plugin.presence, "PRÉSENCE"_fr, 2.0f);
            add (*plugin.air, "AIR", 2.0f);
            add (*plugin.deEssFreq, "FRÉQUENCE"_fr, 6500.0f);
            add (*plugin.deEssAmount, "INTENSITÉ"_fr, 5.0f);
            add (*plugin.threshold, "SEUIL", -18.0f);
            add (*plugin.ratio, "RATIO", 3.0f);
            add (*plugin.attack, "ATTAQUE", 10.0f);
            add (*plugin.release, "RELÂCHE"_fr, 120.0f);
            add (*plugin.saturation, "CHALEUR", 10.0f);
            add (*plugin.output, "SORTIE", 0.0f);

            juce::StringArray names;

            for (auto& pr : VoiceChainPlugin::getPresets())
                names.add (pr.name);

            presets = std::make_unique<PresetBar> (plugin, names, [this] (int i)
            {
                auto list = VoiceChainPlugin::getPresets();

                if (juce::isPositiveAndBelow (i, (int) list.size()))
                    plugin.applyPreset (list[(size_t) i]);
            });

            addAndMakeVisible (*presets);

            setSize (760, 330);
            startTimerHz (20);
        }

        bool allowWindowResizing() override                                 { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override  { return nullptr; }

        void timerCallback() override
        {
            for (auto* k : knobs)
                k->sync();

            deEss = juce::jmax (plugin.getDeEssReduction(), deEss * 0.85f);
            comp = juce::jmax (plugin.getCompReduction(), comp * 0.85f);
            repaint (meterArea);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::surface1);
            auto header = getLocalBounds().removeFromTop (44);
            g.setColour (Theme::gold);
            g.setFont (Theme::font (17.0f, true));
            g.drawText (VoiceChainPlugin::getPluginName(), header.reduced (16, 0), juce::Justification::centredLeft, false);
            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.5f));
            g.drawText ("la chaîne voix en un effet"_fr, header.reduced (16, 0).withTrimmedLeft (130), juce::Justification::centredLeft, false);

            const juce::String sectionNames[] = { "ÉGALISEUR"_fr, "DE-ESSER", "COMPRESSEUR", "COULEUR" };

            for (int s = 0; s < 4; ++s)
            {
                auto r = sectionBounds[s];
                g.setColour (Theme::surface2);
                g.fillRoundedRectangle (r.toFloat(), 6.0f);
                g.setColour (Theme::textFaint);
                g.setFont (Theme::captionFont());
                g.drawText (sectionNames[s], r.removeFromTop (18).reduced (8, 0), juce::Justification::centredLeft, false);
            }

            // Réduction de gain du de-esser et du compresseur
            auto m = meterArea;
            auto drawBar = [&g] (juce::Rectangle<int> r, float dbValue, const juce::String& label)
            {
                g.setColour (Theme::textFaint);
                g.setFont (Theme::font (10.0f, true));
                g.drawText (label, r.removeFromLeft (64), juce::Justification::centredLeft, false);
                g.setColour (juce::Colour (0xff0b0c0d));
                g.fillRect (r);
                const float w = (float) r.getWidth() * juce::jlimit (0.0f, 1.0f, dbValue / 15.0f);
                g.setColour (Theme::gold);
                g.fillRect (r.toFloat().withWidth (w));
                g.setColour (Theme::text);
                g.drawText ("-" + juce::String (dbValue, 1) + " dB", r.reduced (4, 0), juce::Justification::centredRight, false);
            };

            drawBar (m.removeFromTop (14), deEss, "DE-ESSER");
            m.removeFromTop (4);
            drawBar (m.removeFromTop (14), comp, "COMPRESSION");
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 0);
            auto header = r.removeFromTop (44);
            presets->setBounds (header.removeFromRight (230).reduced (0, 9));
            meterArea = r.removeFromBottom (44).reduced (4, 6);

            const int widths[] = { 4, 2, 4, 2 };
            const int unit = (r.getWidth() - 3 * 8) / 12;
            int k = 0;

            for (int s = 0; s < 4; ++s)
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

        VoiceChainPlugin& plugin;
        juce::OwnedArray<ParamKnob> knobs;
        std::unique_ptr<PresetBar> presets;
        juce::Rectangle<int> sectionBounds[4], meterArea;
        float deEss = 0.0f, comp = 0.0f;
    };
}

std::unique_ptr<te::Plugin::EditorComponent> VoiceChainPlugin::createEditor()
{
    return std::make_unique<VoiceChainEditor> (*this);
}
