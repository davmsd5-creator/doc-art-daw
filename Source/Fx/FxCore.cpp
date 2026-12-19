#include "Fx/FxCore.h"

namespace Fx
{

juce::String commaNumber (float v, int decimals)
{
    if (std::abs (v) < 0.5f * std::pow (10.0f, (float) -decimals))
        v = 0.0f;   // pas de « -0,0 »

    return juce::String (v, decimals).replaceCharacter ('.', ',');
}

//==============================================================================
juce::NormalisableRange<float> ParamSpec::getRange() const
{
    juce::NormalisableRange<float> r (min, max);

    if (unit == Unit::choice)
        r.interval = 1.0f;
    else if (centre > min && centre < max)
        r.setSkewForCentre (centre);

    return r;
}

juce::String ParamSpec::toText (float v) const
{
    switch (unit)
    {
        case Unit::choice:
        {
            const int i = juce::jlimit (0, juce::jmax (0, choices.size() - 1), juce::roundToInt (v));
            return choices[i];
        }

        case Unit::db:
            return (isBipolar() && v > 0.0f && std::abs (v) >= 0.5f * std::pow (10.0f, (float) -decimals) ? "+" : "")
                     + commaNumber (v, decimals) + " dB";

        case Unit::hz:
            if (v >= 1000.0f)
                return commaNumber (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz";

            return (v < 100.0f && decimals > 0 ? commaNumber (v, 1) : juce::String (juce::roundToInt (v))) + " Hz";

        case Unit::ms:
            if (v >= 1000.0f)
                return commaNumber (v / 1000.0f, 2) + " s";

            return commaNumber (v, v < 10.0f ? juce::jmax (1, decimals) : (v < 100.0f ? juce::jmin (decimals, 1) : 0)) + " ms";

        case Unit::seconds:
            return commaNumber (v, decimals) + " s";

        case Unit::percent:
            return juce::String (juce::roundToInt (v)) + " %";

        case Unit::ratio:
            if (v >= max - 0.001f && max >= 20.0f)
                return juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x9e:1"));

            return commaNumber (v, v < 10.0f ? 1 : 0) + ":1";

        case Unit::plain:
        default:
            return commaNumber (v, decimals);
    }
}

float ParamSpec::fromText (const juce::String& text) const
{
    auto t = text.trim();

    if (unit == Unit::choice)
    {
        for (int i = 0; i < choices.size(); ++i)
            if (choices[i].equalsIgnoreCase (t))
                return (float) i;

        return juce::jlimit (min, max, (float) t.getIntValue());
    }

    const bool kilo = t.containsIgnoreCase ("k") && unit == Unit::hz;
    const bool secondsGiven = unit == Unit::ms && t.endsWithIgnoreCase ("s") && ! t.endsWithIgnoreCase ("ms");
    float v = t.replaceCharacter (',', '.').retainCharacters ("0123456789.-+").getFloatValue();

    if (kilo)
        v *= 1000.0f;

    if (secondsGiven)
        v *= 1000.0f;

    return juce::jlimit (min, max, v);
}

//==============================================================================
static ParamSpec makeSpec (const juce::String& id, const juce::String& name, const juce::String& label,
                           float min, float max, float def, Unit unit, int decimals, float centre)
{
    ParamSpec s;
    s.id = id;
    s.name = name;
    s.label = label;
    s.min = min;
    s.max = max;
    s.def = def;
    s.unit = unit;
    s.decimals = decimals;
    s.centre = centre;
    return s;
}

ParamSpec db (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, int decimals)
{
    return makeSpec (id, name, label, min, max, def, Unit::db, decimals, 0.0f);
}

ParamSpec hz (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre)
{
    return makeSpec (id, name, label, min, max, def, Unit::hz, 0,
                     centre > 0.0f ? centre : std::sqrt (min * max));     // logarithmique par défaut
}

ParamSpec ms (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre, int decimals)
{
    return makeSpec (id, name, label, min, max, def, Unit::ms, decimals, centre);
}

ParamSpec percent (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def)
{
    return makeSpec (id, name, label, min, max, def, Unit::percent, 0, 0.0f);
}

ParamSpec ratio (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre)
{
    return makeSpec (id, name, label, min, max, def, Unit::ratio, 1, centre);
}

ParamSpec plain (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, int decimals, float centre)
{
    return makeSpec (id, name, label, min, max, def, Unit::plain, decimals, centre);
}

ParamSpec seconds (const juce::String& id, const juce::String& name, const juce::String& label, float min, float max, float def, float centre)
{
    return makeSpec (id, name, label, min, max, def, Unit::seconds, 1, centre);
}

ParamSpec choice (const juce::String& id, const juce::String& name, const juce::String& label, juce::StringArray choices, int def)
{
    auto s = makeSpec (id, name, label, 0.0f, (float) juce::jmax (1, choices.size() - 1), (float) def, Unit::choice, 0, 0.0f);
    s.choices = std::move (choices);
    return s;
}

ParamSpec toggle (const juce::String& id, const juce::String& name, const juce::String& label, bool def)
{
    return choice (id, name, label, { "Non", "Oui" }, def ? 1 : 0);
}

const ParamSpec& inputSpec()
{
    static const ParamSpec s = db ("in", "Entrée"_fr, "ENTRÉE"_fr, -24.0f, 24.0f, 0.0f);
    return s;
}

const ParamSpec& outputSpec()
{
    static const ParamSpec s = db ("out", "Sortie", "SORTIE", -24.0f, 24.0f, 0.0f);
    return s;
}

int Descriptor::indexOf (const juce::String& id) const
{
    for (size_t i = 0; i < params.size(); ++i)
        if (params[i].id == id)
            return (int) i;

    return -1;
}

//==============================================================================
void SampleFifo::push (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (numChannels <= 0 || numSamples <= 0)
        return;

    int s1, n1, s2, n2;
    fifo.prepareToWrite (numSamples, s1, n1, s2, n2);

    auto write = [&] (int dest, int count, int srcOffset)
    {
        for (int i = 0; i < count; ++i)
        {
            float v = channels[0][srcOffset + i];

            if (numChannels > 1)
                v = 0.5f * (v + channels[1][srcOffset + i]);

            buffer[(size_t) (dest + i)] = v;
        }
    };

    write (s1, n1, 0);
    write (s2, n2, n1);
    fifo.finishedWrite (n1 + n2);
}

void SampleFifo::pushValues (const float* values, int count) noexcept
{
    if (count <= 0 || fifo.getFreeSpace() < count)
        return;     // la fenêtre ne lit plus : on n'écrase rien, on laisse tomber

    int s1, n1, s2, n2;
    fifo.prepareToWrite (count, s1, n1, s2, n2);

    for (int i = 0; i < n1; ++i)
        buffer[(size_t) (s1 + i)] = values[i];

    for (int i = 0; i < n2; ++i)
        buffer[(size_t) (s2 + i)] = values[n1 + i];

    fifo.finishedWrite (n1 + n2);
}

void SampleFifo::pushStereo (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (numChannels <= 0 || numSamples <= 0)
        return;

    int s1, n1, s2, n2;
    fifo.prepareToWrite (numSamples * 2, s1, n1, s2, n2);
    const int total = n1 + n2;
    int k = 0;

    for (int i = 0; i < numSamples && k + 1 < total; ++i)
    {
        const float l = channels[0][i];
        const float r = numChannels > 1 ? channels[1][i] : l;

        for (const float v : { l, r })
        {
            const int index = k < n1 ? s1 + k : s2 + (k - n1);
            buffer[(size_t) index] = v;
            ++k;
        }
    }

    fifo.finishedWrite (k);
}

int SampleFifo::pull (float* dest, int maxSamples) noexcept
{
    int s1, n1, s2, n2;
    fifo.prepareToRead (maxSamples, s1, n1, s2, n2);

    if (n1 > 0)
        std::copy (buffer.begin() + s1, buffer.begin() + s1 + n1, dest);

    if (n2 > 0)
        std::copy (buffer.begin() + s2, buffer.begin() + s2 + n2, dest + n1);

    fifo.finishedRead (n1 + n2);
    return n1 + n2;
}

} // namespace Fx
