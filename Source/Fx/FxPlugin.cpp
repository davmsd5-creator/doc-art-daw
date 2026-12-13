#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"
#include "Fx/FxUi.h"
#include "Presets.h"

//==============================================================================
struct NativePlugin::Handle  : public Fx::ParamHandle
{
    Handle (NativePlugin& o, te::AutomatableParameter& p, const Fx::ParamSpec& s) : owner (o), param (p)
    {
        spec = &s;
    }

    float get() const override      { return param.getCurrentValue(); }

    void set (float v) override
    {
        if (spec->isChoice())
            v = (float) juce::roundToInt (v);

        param.setParameter (juce::jlimit (spec->min, spec->max, v), juce::sendNotification);
    }

    void beginGesture() override
    {
        owner.edit.getUndoManager().beginNewTransaction (owner.getName() + " : " + spec->name);
        param.parameterChangeGestureBegin();
    }

    void endGesture() override      { param.parameterChangeGestureEnd(); }

    NativePlugin& owner;
    te::AutomatableParameter& param;
};

namespace
{
    struct NativeEditorComponent  : public te::Plugin::EditorComponent
    {
        explicit NativeEditorComponent (NativePlugin& p) : editor (Fx::createEditor (p))
        {
            addAndMakeVisible (*editor);
            setSize (editor->getWidth(), editor->getHeight());
        }

        void resized() override                                             { editor->setBounds (getLocalBounds()); }
        bool allowWindowResizing() override                                 { return false; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override  { return nullptr; }

        std::unique_ptr<juce::Component> editor;
    };

    /** Applique un gain qui glisse de `from` à `to` sur le bloc (pas de clic quand on tourne Entrée / Sortie). */
    void applyGain (float* const* ch, int nc, int n, float from, float to)
    {
        if (std::abs (from - to) < 1.0e-6f)
        {
            if (std::abs (to - 1.0f) > 1.0e-6f)
                for (int c = 0; c < nc; ++c)
                    juce::FloatVectorOperations::multiply (ch[c], to, n);

            return;
        }

        const float step = (to - from) / (float) juce::jmax (1, n);

        for (int c = 0; c < nc; ++c)
        {
            float g = from;

            for (int i = 0; i < n; ++i)
            {
                g += step;
                ch[c][i] *= g;
            }
        }
    }
}

//==============================================================================
NativePlugin::NativePlugin (te::PluginCreationInfo info, const Fx::Descriptor& d) : te::Plugin (info), descriptor (d)
{
    for (auto& s : descriptor.params)
        specs.push_back (&s);

    specs.push_back (&Fx::inputSpec());
    specs.push_back (&Fx::outputSpec());

    auto um = getUndoManager();

    for (auto* s : specs)
    {
        auto cv = std::make_unique<juce::CachedValue<float>>();
        cv->referTo (state, juce::Identifier (s->id), um, s->def);

        auto p = addParam (s->id, s->name, s->getRange(),
                           [s] (float v) { return s->toText (v); },
                           [s] (const juce::String& t) { return s->fromText (t); });
        p->attachToCurrentValue (*cv);

        handles.push_back (std::make_unique<Handle> (*this, *p, *s));
        values.push_back (std::move (cv));
        params.push_back (p);
    }

    current.resize (descriptor.params.size(), 0.0f);
    processor = descriptor.createProcessor();
    processor->meters = &meters;

    if (descriptor.analyzerCapacity > 0)
    {
        analyzer = std::make_unique<Fx::SampleFifo> (descriptor.analyzerCapacity);
        processor->analyzer = analyzer.get();
    }

    if (descriptor.wantsTempo)
    {
        timerCallback();
        startTimerHz (4);
    }
}

NativePlugin::~NativePlugin()
{
    stopTimer();
    notifyListenersOfDeletion();

    for (auto& p : params)
        p->detachFromCurrentValue();
}

void NativePlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    processor->prepare (sampleRate, juce::jmax (16, info.blockSizeSamples));
    inGain = Fx::dbToGain (params[specs.size() - 2]->getCurrentValue());
    outGain = Fx::dbToGain (params[specs.size() - 1]->getCurrentValue());
}

void NativePlugin::deinitialise() {}

void NativePlugin::reset()
{
    processor->reset();
}

double NativePlugin::getLatencySeconds()
{
    return processor->getLatencySamples() / juce::jmax (1.0, sampleRate);
}

double NativePlugin::getTailLength() const
{
    std::vector<float> v (descriptor.params.size());

    for (size_t i = 0; i < v.size(); ++i)
        v[i] = params[i]->getCurrentValue();

    return processor->getTailSeconds (v.data());
}

void NativePlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    SCOPED_REALTIME_CHECK

    auto& buffer = *fc.destBuffer;
    const int nc = juce::jmin (2, buffer.getNumChannels());
    const int start = fc.bufferStartSample, n = fc.bufferNumSamples;

    if (nc == 0 || n <= 0)
        return;

    const size_t np = descriptor.params.size();

    for (size_t i = 0; i < np; ++i)
        current[i] = params[i]->getCurrentValue();

    const float targetIn = Fx::dbToGain (params[np]->getCurrentValue());
    const float targetOut = Fx::dbToGain (params[np + 1]->getCurrentValue());
    float* ch[2] = { buffer.getWritePointer (0, start), nc > 1 ? buffer.getWritePointer (1, start) : nullptr };

    applyGain (ch, nc, n, inGain, targetIn);
    inGain = targetIn;

    for (int c = 0; c < 2; ++c)
        Fx::Meters::raise (meters.in[c], buffer.getMagnitude (juce::jmin (c, nc - 1), start, n));

    Fx::ProcessContext ctx;
    ctx.sampleRate = sampleRate;
    ctx.bpm = bpm.load();
    ctx.playing = fc.isPlaying;
    processor->process (ch, nc, n, current.data(), ctx);

    applyGain (ch, nc, n, outGain, targetOut);
    outGain = targetOut;

    // Sécurité : un calcul qui part à l'infini ne doit jamais atteindre les haut-parleurs
    for (int c = 0; c < nc; ++c)
    {
        const float peak = buffer.getMagnitude (c, start, n);

        if (! std::isfinite (peak))
        {
            buffer.clear (start, n);
            processor->reset();
            return;
        }

        Fx::Meters::raise (meters.out[c], peak);

        if (nc == 1)
            Fx::Meters::raise (meters.out[1], peak);
    }
}

void NativePlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    for (size_t i = 0; i < specs.size(); ++i)
    {
        const juce::Identifier id (specs[i]->id);

        if (v.hasProperty (id))
            *values[i] = (float) v.getProperty (id);
    }

    for (auto& p : params)
        p->updateFromAttachedValue();
}

std::unique_ptr<te::Plugin::EditorComponent> NativePlugin::createEditor()
{
    return std::make_unique<NativeEditorComponent> (*this);
}

Fx::ParamHandle* NativePlugin::getParam (const juce::String& id)
{
    for (size_t i = 0; i < specs.size(); ++i)
        if (specs[i]->id == id)
            return handles[i].get();

    return nullptr;
}

bool NativePlugin::isBypassed() const
{
    return ! const_cast<NativePlugin*> (this)->isEnabled();
}

void NativePlugin::setBypassed (bool b)
{
    edit.getUndoManager().beginNewTransaction (b ? "Contourner « "_fr + getName() + " »"_fr : "Rallumer « "_fr + getName() + " »"_fr);
    setEnabled (! b);
}

std::unique_ptr<juce::Component> NativePlugin::createPresetBar()
{
    juce::StringArray names;

    for (auto& p : descriptor.presets)
        names.add (p.name);

    return std::make_unique<PresetBar> (*this, names, [this] (int i) { applyFactoryPreset (i); });
}

void NativePlugin::applyFactoryPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) descriptor.presets.size()))
        return;

    auto& preset = descriptor.presets[(size_t) index];
    edit.getUndoManager().beginNewTransaction ("Réglage « "_fr + preset.name + " »"_fr);

    for (size_t i = 0; i < specs.size(); ++i)
    {
        const bool inOut = i >= descriptor.params.size();
        float value = specs[i]->def;
        bool found = false;

        for (auto& [id, v] : preset.values)
            if (id == specs[i]->id)
            {
                value = v;
                found = true;
            }

        if (inOut && ! found)
            continue;       // un réglage d'usine ne touche pas à l'Entrée / Sortie, sauf s'il le dit

        params[i]->setParameter (value, juce::sendNotification);
    }
}

te::AutomatableParameter* NativePlugin::getParameterById (const juce::String& id) const
{
    for (size_t i = 0; i < specs.size(); ++i)
        if (specs[i]->id == id)
            return params[i].get();

    return nullptr;
}

float NativePlugin::getValue (const juce::String& id) const
{
    auto p = getParameterById (id);
    return p != nullptr ? p->getCurrentValue() : 0.0f;
}

void NativePlugin::setValue (const juce::String& id, float value)
{
    if (auto p = getParameterById (id))
        p->setParameter (value, juce::sendNotificationSync);
}

void NativePlugin::timerCallback()
{
    auto& tempo = edit.tempoSequence;
    bpm = tempo.getTempoAt (edit.getTransport().getPosition()).getBpm();
}

//==============================================================================
namespace Fx
{
    std::vector<NativeEffect> getNativeEffects()
    {
        std::vector<NativeEffect> list;

        for (auto* d : getAllDescriptors())
            list.push_back ({ d->xmlType, d->name + " (" + d->menuHint + ")", d->category });

        return list;
    }

    const Descriptor* findDescriptor (const juce::String& xmlType)
    {
        for (auto* d : getAllDescriptors())
            if (d->xmlType == xmlType)
                return d;

        return nullptr;
    }
}
