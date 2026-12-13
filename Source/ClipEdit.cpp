#include "ClipEdit.h"

namespace ClipEdit
{

static constexpr double tiny = 0.002;          // deux instants à moins de 2 ms : le même endroit
static constexpr double minLength = 0.01;      // un clip garde au moins 10 ms

static double startOf (const te::Clip& c)      { return c.getPosition().getStart().inSeconds(); }
static double endOf (const te::Clip& c)        { return c.getPosition().getEnd().inSeconds(); }
static te::TimePosition at (double s)          { return te::TimePosition::fromSeconds (juce::jmax (0.0, s)); }

static te::AudioClipBase* audioClip (te::Clip& c)   { return dynamic_cast<te::AudioClipBase*> (&c); }

//==============================================================================
te::AudioTrack* getTrack (const te::Clip& c)
{
    return dynamic_cast<te::AudioTrack*> (c.getTrack());
}

bool isEditable (const te::Clip& c)
{
    if (dynamic_cast<const te::WaveAudioClip*> (&c) == nullptr)
        return false;

    // Les petits bouts des fondus enchaînés appartiennent au studio, pas à l'utilisateur
    if (Lanes::isCrossfadeClip (c))
        return false;

    auto t = getTrack (c);
    return t != nullptr && Tracks::canHoldClips (*t);
}

juce::Array<te::Clip*> getSelected (te::SelectionManager& sm)
{
    juce::Array<te::Clip*> clips;

    for (auto s : sm.getSelectedObjects())
        if (auto c = dynamic_cast<te::Clip*> (s))
            if (isEditable (*c))
                clips.add (c);

    return clips;
}

juce::Array<te::Clip*> getAllPlayedClips (te::Edit& edit)
{
    juce::Array<te::Clip*> clips;

    for (auto t : getClipTracksInOrder (edit))
        for (auto c : t->getClips())
            if (isEditable (*c) && Lanes::isActive (*c))
                clips.add (c);

    return clips;
}

static void sortByStart (juce::Array<te::Clip*>& clips)
{
    std::stable_sort (clips.begin(), clips.end(), [] (te::Clip* a, te::Clip* b) { return startOf (*a) < startOf (*b); });
}

//==============================================================================
// Scinder
juce::Array<te::Clip*> split (const juce::Array<te::Clip*>& clips, te::TimePosition time)
{
    juce::Array<te::Clip*> rights;
    juce::Array<te::AudioTrack*> tracks;
    const double x = time.inSeconds();

    juce::ReferenceCountedArray<te::Clip> todo;

    for (auto c : clips)
        if (c != nullptr && isEditable (*c) && x > startOf (*c) + tiny && x < endOf (*c) - tiny)
            todo.add (c);

    for (auto c : todo)
    {
        auto t = getTrack (*c);

        if (auto right = t->splitClip (*c, time))
        {
            Lanes::markUserCut (*right);
            rights.add (right);
            tracks.addIfNotAlreadyThere (t);
        }
    }

    for (auto t : tracks)
        Lanes::tidyTrack (*t);

    return rights;
}

juce::Array<te::Clip*> splitAtPlayhead (te::Edit& edit, te::SelectionManager& sm, te::AudioTrack* selectedTrack)
{
    auto candidates = getSelected (sm);

    if (candidates.isEmpty())
    {
        juce::Array<te::AudioTrack*> tracks;

        if (selectedTrack != nullptr && Tracks::canHoldClips (*selectedTrack))
            tracks.add (selectedTrack);
        else
            tracks = getClipTracksInOrder (edit);

        for (auto t : tracks)
            for (auto c : t->getClips())
                if (isEditable (*c) && Lanes::isActive (*c))
                    candidates.add (c);
    }

    return split (candidates, edit.getTransport().getPosition());
}

//==============================================================================
// Déplacer, copier
juce::Array<te::AudioTrack*> getClipTracksInOrder (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto& item : Tracks::getTracksInOrder (edit, true))
        if (auto at = dynamic_cast<te::AudioTrack*> (item.track))
            if (Tracks::canHoldClips (*at))
                list.add (at);

    return list;
}

int trackDeltaBetween (te::Edit& edit, te::AudioTrack* from, te::AudioTrack* to)
{
    auto order = getClipTracksInOrder (edit);
    const int a = order.indexOf (from), b = order.indexOf (to);
    return (a < 0 || b < 0) ? 0 : b - a;
}

juce::Array<te::Clip*> move (te::Edit& edit, const juce::Array<te::Clip*>& clipsIn, te::TimeDuration delta, int trackDelta, bool copy)
{
    juce::Array<te::Clip*> clips;

    for (auto c : clipsIn)
        if (c != nullptr && isEditable (*c))
            clips.add (c);

    if (clips.isEmpty())
        return {};

    sortByStart (clips);
    auto order = getClipTracksInOrder (edit);

    // Aucun clip ne part hors des pistes ni avant le début
    int lowest = std::numeric_limits<int>::max(), highest = -1;
    double earliest = std::numeric_limits<double>::max();

    for (auto c : clips)
    {
        const int i = order.indexOf (getTrack (*c));

        if (i >= 0)
        {
            lowest = juce::jmin (lowest, i);
            highest = juce::jmax (highest, i);
        }

        earliest = juce::jmin (earliest, startOf (*c));
    }

    if (highest < 0)
        trackDelta = 0;
    else
        trackDelta = juce::jlimit (-lowest, order.size() - 1 - highest, trackDelta);

    const double d = juce::jmax (delta.inSeconds(), -earliest);

    struct Placed
    {
        te::Clip::Ptr clip;
        te::AudioTrack* track = nullptr;
    };

    std::vector<Placed> placed;
    juce::Array<te::AudioTrack*> leftBehind;
    juce::ReferenceCountedArray<te::Clip> keep;

    for (auto c : clips)
        keep.add (c);

    for (auto c : keep)
    {
        auto src = getTrack (*c);
        const int i = order.indexOf (src);
        auto dst = (trackDelta != 0 && i >= 0) ? order[i + trackDelta] : src;

        te::Clip::Ptr target (c);

        if (copy)
            target = te::duplicateClip (*c);

        if (target == nullptr || dst == nullptr)
            continue;

        if (dst != src && ! target->moveTo (*dst))
            continue;

        target->setStart (at (startOf (*target) + d), false, true);

        if (! copy)
            leftBehind.addIfNotAlreadyThere (src);

        placed.push_back ({ target, dst });
    }

    // Là où un clip arrive, c'est lui qu'on entend
    for (auto& p : placed)
        if (p.clip->getParent() != nullptr)
            Lanes::claimPlace (*p.track, *p.clip);

    for (auto t : leftBehind)
        Lanes::tidyTrack (*t);

    juce::Array<te::Clip*> result;

    for (auto& p : placed)
        if (p.clip->getParent() != nullptr)
            result.add (p.clip.get());

    return result;
}

juce::Array<te::Clip*> duplicate (te::Edit& edit, const juce::Array<te::Clip*>& clipsIn)
{
    juce::Array<te::Clip*> clips;

    for (auto c : clipsIn)
        if (c != nullptr && isEditable (*c))
            clips.add (c);

    if (clips.isEmpty())
        return {};

    double first = std::numeric_limits<double>::max(), last = 0.0;

    for (auto c : clips)
    {
        first = juce::jmin (first, startOf (*c));
        last = juce::jmax (last, endOf (*c));
    }

    return move (edit, clips, te::TimeDuration::fromSeconds (last - first), 0, true);
}

//==============================================================================
// Presse-papiers
namespace
{
    struct ClipboardItem
    {
        juce::ValueTree state;
        int trackOffset = 0;
        double startOffset = 0.0;
    };

    struct Clipboard
    {
        juce::ValueTree editState;      // la session d'où viennent les clips (les fichiers y sont rangés)
        std::vector<ClipboardItem> items;
    };

    Clipboard& clipboard()
    {
        static Clipboard c;
        return c;
    }
}

void copyToClipboard (const juce::Array<te::Clip*>& clipsIn)
{
    juce::Array<te::Clip*> clips;

    for (auto c : clipsIn)
        if (c != nullptr && isEditable (*c))
            clips.add (c);

    if (clips.isEmpty())
        return;

    auto& edit = clips.getFirst()->edit;
    auto order = getClipTracksInOrder (edit);
    int firstTrack = std::numeric_limits<int>::max();
    double first = std::numeric_limits<double>::max();

    for (auto c : clips)
    {
        firstTrack = juce::jmin (firstTrack, juce::jmax (0, order.indexOf (getTrack (*c))));
        first = juce::jmin (first, startOf (*c));
    }

    auto& cb = clipboard();
    cb.items.clear();
    cb.editState = edit.state;

    for (auto c : clips)
        cb.items.push_back ({ c->state.createCopy(), juce::jmax (0, order.indexOf (getTrack (*c))) - firstTrack, startOf (*c) - first });
}

bool canPaste (te::Edit& edit)
{
    return clipboard().editState == edit.state && ! clipboard().items.empty();
}

juce::Array<te::Clip*> paste (te::Edit& edit, te::AudioTrack& firstTrack, te::TimePosition time)
{
    if (! canPaste (edit))
        return {};

    auto order = getClipTracksInOrder (edit);
    int base = order.indexOf (&firstTrack);

    if (base < 0)
        return {};

    std::vector<std::pair<te::Clip::Ptr, te::AudioTrack*>> placed;

    for (auto& item : clipboard().items)
    {
        auto dst = order[juce::jlimit (0, order.size() - 1, base + item.trackOffset)];
        auto state = item.state.createCopy();
        te::EditItemID::remapIDs (state, nullptr, edit);

        if (auto c = te::insertClipCopy (*dst, te::ClipCopy::fromClipboardState (state, false)))
        {
            c->setStart (at (time.inSeconds() + item.startOffset), false, true);
            placed.push_back ({ c, dst });
        }
    }

    juce::Array<te::Clip*> result;

    for (auto& p : placed)
        if (p.first->getParent() != nullptr)
            Lanes::claimPlace (*p.second, *p.first);

    for (auto& p : placed)
        if (p.first->getParent() != nullptr)
            result.add (p.first.get());

    return result;
}

//==============================================================================
// Rallonger, raccourcir
te::TimeRange getTrimLimits (te::Clip& c)
{
    const auto pos = c.getPosition();
    const double start = startOf (c), end = endOf (c), offset = pos.getOffset().inSeconds();
    double earliest = juce::jmax (0.0, start - offset);
    double latest = start - offset + c.getMaximumLength().inSeconds();

    if (auto t = getTrack (c))
    {
        // La prise continue dans son couloir : on peut aller jusqu'au bout de ce morceau
        auto before = Lanes::findContinuation (*t, c, false);
        auto after = Lanes::findContinuation (*t, c, true);

        for (auto o : Lanes::getClipsOnLane (*t, Lanes::getLane (c)))
        {
            if (o == &c)
                continue;

            if (endOf (*o) <= start + tiny)
                earliest = juce::jmax (earliest, o == before ? startOf (*o) : endOf (*o));

            if (startOf (*o) >= end - tiny)
                latest = juce::jmin (latest, o == after ? endOf (*o) : startOf (*o));
        }
    }

    return { at (earliest), at (juce::jmax (earliest, latest)) };
}

bool trimEnd (te::Clip& c, te::TimePosition newEnd)
{
    auto t = getTrack (c);

    if (t == nullptr || ! isEditable (c))
        return false;

    te::Clip::Ptr keep (&c);
    const int lane = Lanes::getLane (c);
    const double start = startOf (c), oldEnd = endOf (c);
    const auto limits = getTrimLimits (c);
    const double target = juce::jlimit (start + minLength, juce::jmax (start + minLength, limits.getEnd().inSeconds()), newEnd.inSeconds());

    if (target > oldEnd + tiny)
    {
        if (auto cont = Lanes::findContinuation (*t, c, true))
        {
            // La prise continue dans son couloir : elle est jouée plus loin (la limite entre les prises bouge)
            Lanes::playLaneOn (*t, lane, { at (oldEnd), at (juce::jmin (target, endOf (*cont))) });
            return true;
        }

        c.setEnd (at (target), true);
        Lanes::playLaneOn (*t, lane, { at (oldEnd), at (target) });
        return true;
    }

    if (target < oldEnd - tiny)
    {
        // Une autre prise jouait juste après : elle prend le relais sur la partie libérée
        auto neighbour = Lanes::findActiveNeighbour (*t, c, at (oldEnd), true);
        const int otherLane = neighbour != nullptr ? Lanes::getLane (*neighbour) : -1;

        c.setEnd (at (target), true);

        if (otherLane >= 0)
            Lanes::playLaneOn (*t, otherLane, { at (target), at (oldEnd) });
        else
            Lanes::tidyTrack (*t);

        return true;
    }

    return false;
}

bool trimStart (te::Clip& c, te::TimePosition newStart)
{
    auto t = getTrack (c);

    if (t == nullptr || ! isEditable (c))
        return false;

    te::Clip::Ptr keep (&c);
    const int lane = Lanes::getLane (c);
    const double oldStart = startOf (c), end = endOf (c);
    const auto limits = getTrimLimits (c);
    const double target = juce::jlimit (juce::jmin (limits.getStart().inSeconds(), end - minLength), end - minLength, newStart.inSeconds());

    if (target < oldStart - tiny)
    {
        if (auto prev = Lanes::findContinuation (*t, c, false))
        {
            Lanes::playLaneOn (*t, lane, { at (juce::jmax (target, startOf (*prev))), at (oldStart) });
            return true;
        }

        c.setStart (at (target), true, false);
        Lanes::playLaneOn (*t, lane, { at (target), at (oldStart) });
        return true;
    }

    if (target > oldStart + tiny)
    {
        auto neighbour = Lanes::findActiveNeighbour (*t, c, at (oldStart), false);
        const int otherLane = neighbour != nullptr ? Lanes::getLane (*neighbour) : -1;

        c.setStart (at (target), true, false);

        if (otherLane >= 0)
            Lanes::playLaneOn (*t, otherLane, { at (oldStart), at (target) });
        else
            Lanes::tidyTrack (*t);

        return true;
    }

    return false;
}

//==============================================================================
// Fondus
double getFadeIn (te::Clip& c)      { auto a = audioClip (c); return a != nullptr ? a->getFadeIn().inSeconds() : 0.0; }
double getFadeOut (te::Clip& c)     { auto a = audioClip (c); return a != nullptr ? a->getFadeOut().inSeconds() : 0.0; }

void setFadeIn (te::Clip& c, double seconds)
{
    if (auto a = audioClip (c))
    {
        const double room = juce::jmax (0.0, a->getPosition().getLength().inSeconds() - a->getFadeOut().inSeconds());
        a->setFadeIn (te::TimeDuration::fromSeconds (juce::jlimit (0.0, room, seconds)));
    }
}

void setFadeOut (te::Clip& c, double seconds)
{
    if (auto a = audioClip (c))
    {
        const double room = juce::jmax (0.0, a->getPosition().getLength().inSeconds() - a->getFadeIn().inSeconds());
        a->setFadeOut (te::TimeDuration::fromSeconds (juce::jlimit (0.0, room, seconds)));
    }
}

te::AudioFadeCurve::Type getFadeInShape (te::Clip& c)    { auto a = audioClip (c); return a != nullptr ? a->getFadeInType() : te::AudioFadeCurve::linear; }
te::AudioFadeCurve::Type getFadeOutShape (te::Clip& c)   { auto a = audioClip (c); return a != nullptr ? a->getFadeOutType() : te::AudioFadeCurve::linear; }
void setFadeInShape (te::Clip& c, te::AudioFadeCurve::Type type)    { if (auto a = audioClip (c)) a->setFadeInType (type); }
void setFadeOutShape (te::Clip& c, te::AudioFadeCurve::Type type)   { if (auto a = audioClip (c)) a->setFadeOutType (type); }

juce::String getShapeName (te::AudioFadeCurve::Type type)
{
    switch (type)
    {
        case te::AudioFadeCurve::convex:    return "Douce (convexe)";
        case te::AudioFadeCurve::concave:   return "Rapide (concave)";
        case te::AudioFadeCurve::sCurve:    return "En S";
        case te::AudioFadeCurve::linear:
        default:                            return "Linéaire"_fr;
    }
}

float getFadeGain (te::AudioFadeCurve::Type type, float alpha)
{
    return te::AudioFadeCurve::alphaToGainForType (type, juce::jlimit (0.0f, 1.0f, alpha));
}

//==============================================================================
// Volume du clip
float getGainDb (te::Clip& c)       { auto a = audioClip (c); return a != nullptr ? a->getGainDB() : 0.0f; }

void setGainDb (te::Clip& c, float db)
{
    if (auto a = audioClip (c))
        a->setGainDB (juce::jlimit (minGainDb, maxGainDb, db));
}

juce::String formatGain (float db)
{
    if (std::abs (db) < 0.05f)
        return "0 dB";

    return (db > 0 ? "+" : "") + juce::String (db, 1) + " dB";
}

float measurePeak (te::Clip& c)
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (&c);

    if (wc == nullptr)
        return 0.0f;

    auto file = wc->getPlaybackFile().getFile();
    auto& fm = c.edit.engine.getAudioFileFormatManager().readFormatManager;
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr)
        return 0.0f;

    const auto pos = c.getPosition();
    const double speed = juce::jmax (0.01, wc->getSpeedRatio());
    const auto s1 = (juce::int64) (pos.getOffset().inSeconds() * speed * reader->sampleRate);
    const auto s2 = juce::jmin (reader->lengthInSamples,
                                (juce::int64) ((pos.getOffset().inSeconds() + pos.getLength().inSeconds()) * speed * reader->sampleRate));

    if (s2 <= s1)
        return 0.0f;

    const int numChannels = (int) juce::jmin (8u, reader->numChannels);
    juce::HeapBlock<juce::Range<float>> levels ((size_t) numChannels);
    reader->readMaxLevels (s1, s2 - s1, levels.get(), numChannels);

    float peak = 0.0f;

    for (int ch = 0; ch < numChannels; ++ch)
        peak = juce::jmax (peak, levels[ch].getEnd(), -levels[ch].getStart());

    return peak;
}

bool normalise (te::Clip& c, float targetDb)
{
    const float peak = measurePeak (c);

    if (peak < 1.0e-5f)
        return false;

    setGainDb (c, targetDb - juce::Decibels::gainToDecibels (peak));
    return true;
}

} // namespace ClipEdit
