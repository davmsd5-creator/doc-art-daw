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

juce::Identifier NativePlugin::propertyFor (const Fx::ParamSpec& spec)
{
    return juce::Identifier ("fx_" + spec.id);
}

bool NativePlugin::isLegacyProperty (const juce::String& id)
{
    // Ces noms appartiennent au moteur : une ancienne valeur rangée dessous n'en est pas une
    return id != "type" && id != "id" && id != "enabled" && id != "name";
}

namespace
{
    /** Taille mini / maxi de l'intérieur de la fenêtre : on y ajoute le cadre (la barre de titre du Mac compte dans la fenêtre). */
    struct ContentConstrainer  : public juce::ComponentBoundsConstrainer
    {
        juce::Component* content = nullptr;
        int minW = 1, minH = 1, maxW = 4000, maxH = 4000;
        double aspect = 0.0;            // > 0 : proportions fixes (fenêtre à l'échelle)

        void checkBounds (juce::Rectangle<int>& bounds, const juce::Rectangle<int>& previous, const juce::Rectangle<int>& limits,
                          bool top, bool left, bool bottom, bool right) override
        {
            int dw = 0, dh = 0;

            if (content != nullptr)
                if (auto* window = content->getTopLevelComponent(); window != nullptr && window != content)
                {
                    dw = window->getWidth() - content->getWidth();
                    dh = window->getHeight() - content->getHeight();

                    if (auto* peer = window->getPeer())
                    {
                        const auto frame = peer->getFrameSize();
                        dw += frame.getLeftAndRight();
                        dh += frame.getTopAndBottom();
                    }
                }

            setSizeLimits (minW + dw, minH + dh, maxW + dw, maxH + dh);
            juce::ComponentBoundsConstrainer::checkBounds (bounds, previous, limits, top, left, bottom, right);

            if (aspect > 0.0)
            {
                // Proportions gardées : la hauteur suit la largeur (ou l'inverse si on ne tire que le haut / le bas)
                const bool byHeight = (top || bottom) && ! (left || right);
                int w = bounds.getWidth() - dw, h = bounds.getHeight() - dh;

                if (byHeight)
                    w = juce::jlimit (minW, maxW, juce::roundToInt (h * aspect));
                else
                    w = juce::jlimit (minW, maxW, w);

                h = juce::roundToInt (w / aspect);
                const auto oldBottom = bounds.getBottom(), oldRight = bounds.getRight();
                bounds.setSize (w + dw, h + dh);

                if (top)
                    bounds.setY (oldBottom - bounds.getHeight());

                if (left)
                    bounds.setX (oldRight - bounds.getWidth());
            }
        }
    };

    struct NativeEditorComponent  : public te::Plugin::EditorComponent
    {
        explicit NativeEditorComponent (NativePlugin& p) : plugin (p), editor (Fx::createEditor (p))
        {
            addAndMakeVisible (*editor);

            const auto& d = p.getDescriptor();
            int w = editor->getWidth(), h = editor->getHeight();

            if (d.resizable)
            {
                // Taille mini = la taille prévue ; on garde la taille choisie par l'utilisateur dans le projet
                const int minW = juce::jmax (1, d.minWidth > 0 ? d.minWidth : d.width), minH = juce::jmax (1, d.minHeight > 0 ? d.minHeight : d.height);
                constrainer.content = this;
                constrainer.minW = minW;
                constrainer.minH = minH;
                constrainer.maxW = minW * 3;
                constrainer.maxH = minH * 3;
                const int savedW = (int) p.getWindowProperty ("width"), savedH = (int) p.getWindowProperty ("height");

                if (savedW > 0 && savedH > 0)
                {
                    w = savedW;
                    h = savedH;
                }

                w = juce::jlimit (minW, minW * 3, w);
                h = juce::jlimit (minH, minH * 3, h);
            }

            if (d.scalable)
            {
                // Même dessin à toutes les tailles : l'effet est dessiné à sa taille de base, puis agrandi
                baseW = juce::jmax (1, editor->getWidth());
                baseH = juce::jmax (1, editor->getHeight());
                const double saved = (double) p.getWindowProperty ("scale");
                const double scale = saved > 0.0 ? juce::jlimit (0.5, 2.0, saved) : 1.0;
                constrainer.content = this;
                constrainer.minW = juce::roundToInt (baseW * 0.5);
                constrainer.minH = juce::roundToInt (baseH * 0.5);
                constrainer.maxW = baseW * 2;
                constrainer.maxH = baseH * 2;
                constrainer.aspect = (double) baseW / (double) baseH;
                w = juce::roundToInt (baseW * scale);
                h = juce::roundToInt (baseH * scale);
            }

            setSize (w, h);
            ready = true;
        }

        void resized() override
        {
            const auto& d = plugin.getDescriptor();

            if (d.scalable)
            {
                const double scale = baseW > 0 ? juce::jlimit (0.25, 4.0, (double) getWidth() / (double) baseW) : 1.0;
                editor->setBounds (0, 0, baseW, baseH);
                editor->setTransform (juce::AffineTransform::scale ((float) scale));

                if (ready)
                {
                    const double saved = (double) plugin.getWindowProperty ("scale");

                    // Seulement quand l'utilisateur change la taille : ouvrir la fenêtre ne modifie pas le projet
                    if (std::abs (scale - (saved > 0.0 ? saved : 1.0)) > 0.004)
                        plugin.setWindowProperty ("scale", scale);
                }

                return;
            }

            editor->setBounds (getLocalBounds());

            // Les effets à taille fixe ne lisent ni n'écrivent aucun réglage de taille

            if (! ready || ! d.resizable)
                return;

            const int savedW = (int) plugin.getWindowProperty ("width"), savedH = (int) plugin.getWindowProperty ("height");
            const bool unchanged = savedW > 0 ? (getWidth() == savedW && getHeight() == savedH)
                                              : (getWidth() == d.width && getHeight() == d.height);

            // Seulement quand l'utilisateur change la taille : ouvrir la fenêtre ne modifie pas le projet
            if (getWidth() > 0 && getHeight() > 0 && ! unchanged)
            {
                plugin.setWindowProperty ("width", getWidth());
                plugin.setWindowProperty ("height", getHeight());
            }
        }

        bool allowWindowResizing() override                                 { return plugin.getDescriptor().resizable || plugin.getDescriptor().scalable; }
        juce::ComponentBoundsConstrainer* getBoundsConstrainer() override  { return allowWindowResizing() ? &constrainer : nullptr; }

        NativePlugin& plugin;
        std::unique_ptr<juce::Component> editor;
        ContentConstrainer constrainer;
        int baseW = 0, baseH = 0;
        bool ready = false;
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
        // Les valeurs sont rangées sous « fx_<id> » : jamais de collision avec les propriétés du moteur
        // (« type », « id », « enabled »...). Les projets de la V6, étapes 1 et 2, sont repris.
        const auto property = propertyFor (*s);

        if (! state.hasProperty (property) && state.hasProperty (juce::Identifier (s->id)) && isLegacyProperty (s->id))
        {
            state.setProperty (property, state.getProperty (juce::Identifier (s->id)), nullptr);
            state.removeProperty (juce::Identifier (s->id), nullptr);
        }

        auto cv = std::make_unique<juce::CachedValue<float>>();
        cv->referTo (state, property, um, s->def);

        auto p = addParam (s->id, s->name, s->getRange(),
                           [s] (float v) { return s->toText (v); },
                           [s] (const juce::String& t) { return s->fromText (t); });
        p->attachToCurrentValue (*cv);

        handles.push_back (std::make_unique<Handle> (*this, *p, *s));
        values.push_back (std::move (cv));
        params.push_back (p);
    }

    current.resize (descriptor.params.size(), 0.0f);
    smoothers.resize (descriptor.params.size());
    processor = descriptor.createProcessor();
    processor->meters = &meters;

    if (descriptor.analyzerCapacity > 0)
    {
        analyzer = std::make_unique<Fx::SampleFifo> (descriptor.analyzerCapacity);
        processor->analyzer = analyzer.get();
    }

    if (descriptor.wantsTempo)
        timerCallback();    // le minuteur ne tourne que pendant que le plugin est initialisé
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

    // Les paramètres partent de leur valeur actuelle : pas de glissement au démarrage du rendu
    for (size_t i = 0; i < descriptor.params.size(); ++i)
        smoothers[i].reset (params[i]->getCurrentValue());

    if (descriptor.wantsTempo || descriptor.latencyCanChange)
    {
        timerCallback();
        startTimerHz (4);
    }
    inGain = Fx::dbToGain (params[specs.size() - 2]->getCurrentValue());
    outGain = Fx::dbToGain (params[specs.size() - 1]->getCurrentValue());
}

// Sans ça, un plugin gardé en vie après la fermeture de sa session (copie d'export, historique)
// continuait de lire le tempo d'une session détruite : plantage.
void NativePlugin::deinitialise()
{
    stopTimer();
}

void NativePlugin::reset()
{
    processor->reset();
}

double NativePlugin::getLatencySeconds()
{
    std::vector<float> v (descriptor.params.size());

    for (size_t i = 0; i < v.size(); ++i)
        v[i] = params[i]->getCurrentValue();

    reportedLatency = processor->getLatencyFor (v.data());
    return reportedLatency / juce::jmax (1.0, sampleRate);
}

void NativePlugin::getChannelNames (juce::StringArray* ins, juce::StringArray* outs)
{
    te::Plugin::getChannelNames (ins, outs);

    if (descriptor.sidechain && ins != nullptr)
    {
        ins->add ("Sidechain gauche");
        ins->add ("Sidechain droite");
    }
}

juce::StringArray NativePlugin::getSidechainChoices()
{
    return getSidechainSourceNames (false);
}

juce::String NativePlugin::getSidechainTrackName()
{
    if (! getSidechainSourceID().isValid())
        return {};

    for (auto& c : getSidechainChoices())
        if (c.fromFirstOccurrenceOf (". ", false, false) == getSidechainSourceName())
            return c;

    return {};
}

void NativePlugin::setSidechainTrack (const juce::String& choice)
{
    edit.getUndoManager().beginNewTransaction (choice.isEmpty() ? "Sidechain interne" : "Sidechain : " + choice);

    setSidechainSourceByName (choice);     // vide : plus de source (les fils restent, sans effet)

    edit.restartPlayback();     // le graphe du son change : la piste du sidechain y est branchée
}

juce::var NativePlugin::getWindowProperty (const juce::String& key) const
{
    return state.getProperty (juce::Identifier ("docartWin_" + key));
}

void NativePlugin::setWindowProperty (const juce::String& key, const juce::var& v)
{
    state.setProperty (juce::Identifier ("docartWin_" + key), v, nullptr);
}

juce::String NativePlugin::captureState() const
{
    juce::StringArray parts;

    for (size_t i = 0; i < descriptor.params.size(); ++i)
        parts.add (descriptor.params[i].id + "=" + juce::String (params[i]->getCurrentValue(), 6));

    return parts.joinIntoString (";");
}

void NativePlugin::restoreState (const juce::String& text, const juce::String& undoName)
{
    if (text.isEmpty())
        return;

    edit.getUndoManager().beginNewTransaction (undoName);

    for (auto& part : juce::StringArray::fromTokens (text, ";", {}))
        if (auto p = getParameterById (part.upToFirstOccurrenceOf ("=", false, false)))
            p->setParameter (part.fromFirstOccurrenceOf ("=", false, false).getFloatValue(), juce::sendNotificationSync);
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

    // Chaque réglage glisse vers sa cible (~20 ms) : tourner un bouton ou une automation
    // ne fait pas de clic. Les paramètres à choix (forme, mode...) changent tout de suite.
    for (size_t i = 0; i < np; ++i)
    {
        const float target = params[i]->getCurrentValue();
        current[i] = descriptor.params[i].isChoice() || descriptor.params[i].instant ? target
                                                      : smoothers[i].next (target, n, sampleRate);
    }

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

    // Sidechain externe : le moteur ajoute les canaux de la piste choisie après les deux nôtres
    const float* sc[2] = {};
    const bool scLive = descriptor.sidechain && buffer.getNumChannels() > 2 && getSidechainSourceID().isValid();

    if (scLive)
    {
        sc[0] = buffer.getReadPointer (2, start);
        sc[1] = buffer.getNumChannels() > 3 ? buffer.getReadPointer (3, start) : sc[0];
        ctx.sidechain = sc;
        ctx.numSidechainChannels = 2;
    }

    sidechainLive = scLive;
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
        const auto property = propertyFor (*specs[i]);

        if (v.hasProperty (property))
            *values[i] = (float) v.getProperty (property);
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
    if (descriptor.wantsTempo)
    {
        auto& tempo = edit.tempoSequence;
        bpm = tempo.getTempoAt (edit.getTransport().getPosition()).getBpm();
    }

    // Une latence qui suit un réglage (lookahead) : le rendu est relancé pour que le moteur la compense
    if (descriptor.latencyCanChange)
    {
        std::vector<float> v (descriptor.params.size());

        for (size_t i = 0; i < v.size(); ++i)
            v[i] = params[i]->getCurrentValue();

        if (processor->getLatencyFor (v.data()) != reportedLatency)
        {
            reportedLatency = processor->getLatencyFor (v.data());
            edit.restartPlayback();
        }
    }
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
