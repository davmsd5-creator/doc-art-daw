#include "Markers.h"

namespace Markers
{

static te::MarkerTrack* getTrack (te::Edit& edit, bool create)
{
    if (create)
        edit.ensureMarkerTrack();

    return edit.getMarkerTrack();
}

juce::Array<te::MarkerClip*> getAll (te::Edit& edit)
{
    juce::Array<te::MarkerClip*> list;

    if (auto t = getTrack (edit, false))
        for (auto c : t->getClips())
            if (auto m = dynamic_cast<te::MarkerClip*> (c))
                list.add (m);

    std::stable_sort (list.begin(), list.end(), [] (te::MarkerClip* a, te::MarkerClip* b)
                      { return a->getPosition().getStart() < b->getPosition().getStart(); });
    return list;
}

te::TimePosition getTime (const te::MarkerClip& m)     { return m.getPosition().getStart(); }
juce::String getName (const te::MarkerClip& m)         { return m.getName(); }
int getNumber (const te::MarkerClip& m)                { return const_cast<te::MarkerClip&> (m).getMarkerID(); }

te::MarkerClip* add (te::Edit& edit, te::TimePosition time, const juce::String& name)
{
    if (getTrack (edit, true) == nullptr)
        return nullptr;

    auto& mm = edit.getMarkerManager();
    const int number = mm.getNextUniqueID();

    // Un repère est un instant : sa longueur ne sert pas (un temps, pour qu'il se voie dans le moteur)
    auto& tempo = edit.tempoSequence.getTempoAt (time);
    auto clip = mm.createMarker (number, juce::jmax (0_tp, time), tempo.getApproxBeatLength(), te::Clip::syncBarsBeats, nullptr);

    if (clip == nullptr)
        return nullptr;

    clip->setName (name.isNotEmpty() ? name : "Repère "_fr + juce::String (number));
    return dynamic_cast<te::MarkerClip*> (clip.get());
}

void rename (te::MarkerClip& m, const juce::String& name)
{
    if (name.trim().isNotEmpty())
        m.setName (name.trim());
}

void move (te::MarkerClip& m, te::TimePosition t)
{
    m.setStart (juce::jmax (0_tp, t), false, true);
}

void remove (te::MarkerClip& m)
{
    m.removeFromParent();
}

te::MarkerClip* next (te::Edit& edit, te::TimePosition t)
{
    for (auto m : getAll (edit))
        if (getTime (*m) > t + te::TimeDuration::fromSeconds (0.001))
            return m;

    return nullptr;
}

te::MarkerClip* previous (te::Edit& edit, te::TimePosition t)
{
    te::MarkerClip* found = nullptr;

    // Juste après un repère (pendant la lecture, ou quand on vient d'y aller) : on va au précédent, pas au même
    for (auto m : getAll (edit))
        if (getTime (*m) < t - te::TimeDuration::fromSeconds (0.05))
            found = m;

    return found;
}

te::MarkerClip* findNear (te::Edit& edit, te::TimePosition t, double maxSeconds)
{
    te::MarkerClip* best = nullptr;
    double bestDistance = maxSeconds;

    for (auto m : getAll (edit))
    {
        const double d = std::abs ((getTime (*m) - t).inSeconds());

        if (d <= bestDistance)
        {
            bestDistance = d;
            best = m;
        }
    }

    return best;
}

juce::String describe (te::Edit& edit)
{
    juce::StringArray parts;

    for (auto m : getAll (edit))
        parts.add (juce::String (getNumber (*m)) + " " + getName (*m) + " (" + EditHelpers::formatBarsBeats (edit, getTime (*m)).upToLastOccurrenceOf (" . ", false, false) + ")");

    return parts.joinIntoString (", ");
}

juce::Colour getColour()
{
    return juce::Colour (0xff5aa9ff);
}

} // namespace Markers
