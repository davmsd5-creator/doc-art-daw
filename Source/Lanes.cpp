#include "Lanes.h"
#include "VocalSession.h"

#include <map>
#include <set>

namespace Lanes
{

static const juce::Identifier laneID ("docartLane"), takeID ("docartTake"), activeID ("docartActive"),
                              hiddenID ("docartHidden"), nextTakeID ("docartNextTake"), soloLaneID ("docartSoloLane");

// Les prises de l'étape 3 (une liste de fichiers sur chaque clip), converties à l'ouverture
static const juce::Identifier oldTakesID ("DOCART_TAKES"), oldSourceID ("source"), oldAnchorID ("anchor");

// Fondus enchaînés aux raccords (V6, étape 5)
static const juce::Identifier xfadeClipID ("docartXfade"), compFadeID ("docartCompFade"),
                              xfInID ("docartXfIn"), xfOutID ("docartXfOut"),
                              xfPrevInID ("docartXfPrevIn"), xfPrevOutID ("docartXfPrevOut"),
                              xfPrevInTypeID ("docartXfPrevInType"), xfPrevOutTypeID ("docartXfPrevOutType");

// Les prises supprimées, gardées dans la piste pour pouvoir les récupérer
static const juce::Identifier trashID ("DOCART_TRASH"), trashItemID ("DELETED"), trashWhenID ("when"), trashNameID ("takeName");
static constexpr int maxTrashItems = 30;

static constexpr double tiny = 0.002;            // deux instants à moins de 2 ms : le même endroit
static constexpr double sliver = 0.05;           // un bout de prise de moins de 50 ms ne compte pas
static constexpr double joinFadeSeconds = 0.008; // petit fondu à chaque raccord entre deux prises

using Range = te::TimeRange;
using IDs = juce::Array<te::EditItemID>;

//==============================================================================
static juce::UndoManager* undoFor (te::Edit& e)     { return &e.getUndoManager(); }
static void removeCrossfades (te::AudioTrack&);

static double startOf (const te::Clip& c)          { return c.getPosition().getStart().inSeconds(); }
static double endOf (const te::Clip& c)            { return c.getPosition().getEnd().inSeconds(); }
static juce::File sourceOf (te::Clip& c)           { return c.getSourceFileReference().getFile(); }
static double seconds (te::TimePosition t)         { return t.inSeconds(); }
static double lengthOf (Range r)                   { return r.getLength().inSeconds(); }

bool isCrossfadeClip (const te::Clip& c)    { return (bool) c.state.getProperty (xfadeClipID, false); }

/** Les clips audio de la piste (sans les petits bouts ajoutés pour les fondus enchaînés). */
static juce::Array<te::AudioClipBase*> audioClips (te::AudioTrack& t)
{
    juce::Array<te::AudioClipBase*> r;

    for (auto c : t.getClips())
        if (auto a = dynamic_cast<te::AudioClipBase*> (c))
            if (! isCrossfadeClip (*a))
                r.add (a);

    return r;
}

static void sortByStart (juce::Array<te::AudioClipBase*>& clips)
{
    std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return startOf (*a) < startOf (*b); });
}

static juce::Array<te::AudioClipBase*> laneClips (te::AudioTrack& t, int lane)
{
    juce::Array<te::AudioClipBase*> r;

    for (auto c : audioClips (t))
        if (getLane (*c) == lane)
            r.add (c);

    sortByStart (r);
    return r;
}

/** Les clips d'une prise dans un couloir (take < 0 : tout le couloir). */
static juce::Array<te::AudioClipBase*> takeClips (te::AudioTrack& t, int lane, int take)
{
    auto clips = laneClips (t, lane);

    if (take >= 0)
        clips.removeIf ([take] (te::AudioClipBase* c) { return getTakeNumber (*c) != take; });

    return clips;
}

/** Trie et fusionne des zones qui se touchent. */
static juce::Array<Range> mergeRanges (juce::Array<Range> ranges)
{
    std::sort (ranges.begin(), ranges.end(), [] (const Range& a, const Range& b) { return a.getStart() < b.getStart(); });
    juce::Array<Range> out;

    for (auto& r : ranges)
    {
        if (lengthOf (r) <= tiny)
            continue;

        if (! out.isEmpty() && seconds (r.getStart()) <= seconds (out.getLast().getEnd()) + tiny)
            out.set (out.size() - 1, out.getLast().getUnionWith (r));
        else
            out.add (r);
    }

    return out;
}

//==============================================================================
int getLane (const te::Clip& c)          { return juce::jmax (0, (int) c.state.getProperty (laneID, 0)); }
int getTakeNumber (const te::Clip& c)    { return juce::jmax (0, (int) c.state.getProperty (takeID, 0)); }
bool isActive (const te::Clip& c)        { return (bool) c.state.getProperty (activeID, true); }

static bool isHiddenClip (const te::Clip& c)    { return (bool) c.state.getProperty (hiddenID, false); }

static void setLane (te::Clip& c, int lane)
{
    if (getLane (c) != lane || ! c.state.hasProperty (laneID))
        c.state.setProperty (laneID, lane, undoFor (c.edit));
}

static void setTake (te::Clip& c, int take)
{
    c.state.setProperty (takeID, take, undoFor (c.edit));
}

static void setActive (te::Clip& c, bool shouldBeActive)
{
    if (isActive (c) != shouldBeActive || ! c.state.hasProperty (activeID))
        c.state.setProperty (activeID, shouldBeActive, undoFor (c.edit));
}

int getNumLanes (te::AudioTrack& t)
{
    int n = 0;

    for (auto c : audioClips (t))
        n = juce::jmax (n, getLane (*c) + 1);

    return n;
}

bool hasLanes (te::AudioTrack& t)
{
    return getNumLanes (t) >= 2;
}

juce::Array<te::Clip*> getClipsOnLane (te::AudioTrack& t, int lane)
{
    juce::Array<te::Clip*> r;

    for (auto c : laneClips (t, lane))
        r.add (c);

    return r;
}

juce::String getLaneName (te::AudioTrack& t, int lane)
{
    juce::Array<int> takes;
    juce::String otherName;

    for (auto c : laneClips (t, lane))
    {
        if (const int k = getTakeNumber (*c); k > 0)
            takes.addIfNotAlreadyThere (k);
        else if (otherName.isEmpty())
            otherName = c->getName();
    }

    takes.sort();

    if (takes.size() == 1 && otherName.isEmpty())
        return "Prise " + juce::String (takes[0]);

    if (! takes.isEmpty())
    {
        juce::StringArray numbers;

        for (auto k : takes)
            numbers.add (juce::String (k));

        auto text = "Prises " + numbers.joinIntoString (", ");

        if (otherName.isNotEmpty())
            text << " + " << otherName;

        return text;
    }

    return otherName.isNotEmpty() ? otherName : "Couloir " + juce::String (lane + 1);
}

te::Clip* getClipAt (te::AudioTrack& t, int lane, te::TimePosition time)
{
    for (auto c : laneClips (t, lane))
        if (seconds (time) >= startOf (*c) && seconds (time) < endOf (*c))
            return c;

    return nullptr;
}

bool isLaneUsed (te::AudioTrack& t, int lane)
{
    for (auto c : laneClips (t, lane))
        if (isActive (*c))
            return true;

    return false;
}

bool isLaneHidden (te::AudioTrack& t, int lane)
{
    auto clips = laneClips (t, lane);
    return ! clips.isEmpty() && isHiddenClip (*clips.getFirst());
}

juce::Array<int> getShownLanes (te::AudioTrack& t)
{
    const int n = getNumLanes (t);
    std::vector<int> state ((size_t) n, 0);   // 0 = vide, 1 = visible, 2 = masqué

    for (auto c : audioClips (t))
    {
        auto& s = state[(size_t) getLane (*c)];

        if (s == 0)
            s = isHiddenClip (*c) ? 2 : 1;
    }

    juce::Array<int> shown;

    for (int lane = 0; lane < n; ++lane)
        if (state[(size_t) lane] != 2)
            shown.add (lane);

    return shown;
}

int getNumHiddenLanes (te::AudioTrack& t)
{
    return getNumLanes (t) - getShownLanes (t).size();
}

//==============================================================================
// Écouter une prise seule
int getSoloLane (const te::AudioTrack& t)
{
    return (int) t.state.getProperty (soloLaneID, -1);
}

static void setSoloLaneValue (te::AudioTrack& t, int lane)
{
    if (getSoloLane (t) != lane)
        t.state.setProperty (soloLaneID, lane, nullptr);   // une façon d'écouter, pas une modification du projet
}

void syncEngine (te::AudioTrack& t)
{
    int solo = getSoloLane (t);

    if (solo >= getNumLanes (t))
        solo = -1;

    for (auto c : t.getClips())
    {
        if (dynamic_cast<te::AudioClipBase*> (c) == nullptr)
            continue;

        // Les bouts des fondus enchaînés font partie du montage (on ne les entend pas quand on écoute une prise seule)
        const bool mute = isCrossfadeClip (*c) ? solo >= 0
                                               : (solo >= 0 ? getLane (*c) != solo : ! isActive (*c));

        // Le moteur audio suit le montage : c'est un reflet, il n'entre pas dans l'historique (Annuler)
        if ((bool) c->state.getProperty (te::IDs::mute, false) != mute)
            c->state.setProperty (te::IDs::mute, mute, nullptr);
    }
}

void syncEngine (te::Edit& edit)
{
    for (auto t : EditHelpers::getTracks (edit))
        syncEngine (*t);
}

void setSoloLane (te::AudioTrack& t, int lane)
{
    setSoloLaneValue (t, (lane < 0 || lane >= getNumLanes (t)) ? -1 : lane);
    syncEngine (t);
}

//==============================================================================
// Mécanique du montage
/** Coupe tous les clips de la piste (tous les couloirs) qui passent par cet instant. */
static void splitAllAt (te::AudioTrack& t, te::TimePosition time)
{
    const double x = seconds (time);

    for (auto c : audioClips (t))
        if (x > startOf (*c) + tiny && x < endOf (*c) - tiny)
            t.splitClip (*c, time);
}

static void splitLaneAt (te::AudioTrack& t, int lane, te::TimePosition time)
{
    const double x = seconds (time);

    for (auto c : laneClips (t, lane))
        if (x > startOf (*c) + tiny && x < endOf (*c) - tiny)
            t.splitClip (*c, time);
}

/** Garde le couloir `lane` sur `range`. Si `exclusive`, les autres couloirs se taisent sur toute la zone,
    sinon seulement là où ce couloir a du son. */
static void applyComp (te::AudioTrack& t, int lane, Range range, bool exclusive)
{
    removeCrossfades (t);   // les morceaux exactement à leur place avant de couper
    juce::Array<Range> parts;

    if (exclusive)
    {
        parts.add (range);
    }
    else
    {
        for (auto c : laneClips (t, lane))
        {
            auto r = c->getEditTimeRange().getIntersectionWith (range);

            if (lengthOf (r) > tiny)
                parts.add (r);
        }
    }

    for (auto& p : mergeRanges (parts))
    {
        splitAllAt (t, p.getStart());
        splitAllAt (t, p.getEnd());

        for (auto c : audioClips (t))
            if (startOf (*c) >= seconds (p.getStart()) - tiny && endOf (*c) <= seconds (p.getEnd()) + tiny)
                setActive (*c, getLane (*c) == lane);
    }
}

/** Un tout petit bout gardé, collé à un morceau d'une autre prise : on ne le garde pas (pas de miettes). */
static void removeSlivers (te::AudioTrack& t)
{
    auto clips = audioClips (t);

    for (auto* c : clips)
    {
        if (! isActive (*c) || endOf (*c) - startOf (*c) >= sliver)
            continue;

        for (auto* o : clips)
        {
            if (o == c || ! isActive (*o) || getLane (*o) == getLane (*c))
                continue;

            if (std::abs (endOf (*o) - startOf (*c)) < 0.0005 || std::abs (endOf (*c) - startOf (*o)) < 0.0005)
            {
                setActive (*c, false);
                break;
            }
        }
    }
}

/** Coupe faite à la main (étape 5) : on retient où elle tombe dans le fichier, pour que le morceau de droite
    garde sa coupe même s'il est déplacé (le moteur peut couper ailleurs, ça ne compte pas). */
static const juce::Identifier userCutID ("docartCut");

void markUserCut (te::Clip& c)
{
    c.state.setProperty (userCutID, c.getPosition().getOffset().inSeconds(), undoFor (c.edit));
}

bool startsAtUserCut (const te::Clip& c)
{
    return c.state.hasProperty (userCutID)
        && std::abs ((double) c.state.getProperty (userCutID) - c.getPosition().getOffset().inSeconds()) < 0.0005;
}

/** Deux morceaux voisins de la même prise, dans le même état, dont le son se suit sans coupure. */
static bool isSeamless (te::AudioClipBase& a, te::AudioClipBase& b)
{
    if (std::abs (endOf (a) - startOf (b)) > 0.0005)
        return false;

    if (getTakeNumber (a) != getTakeNumber (b) || isHiddenClip (a) != isHiddenClip (b))
        return false;

    if (dynamic_cast<te::WaveAudioClip*> (&a) == nullptr || dynamic_cast<te::WaveAudioClip*> (&b) == nullptr)
        return false;

    if (sourceOf (a) != sourceOf (b) || std::abs (a.getSpeedRatio() - b.getSpeedRatio()) > 1.0e-6
         || std::abs (a.getGainDB() - b.getGainDB()) > 0.01f)
        return false;

    const double expectedOffset = a.getPosition().getOffset().inSeconds() + a.getPosition().getLength().inSeconds();
    return std::abs (b.getPosition().getOffset().inSeconds() - expectedOffset) < 0.0005;
}

/** Deux morceaux voisins de la même prise, dans le même état : on les recolle (sauf une coupe faite à la main). */
static bool canJoin (te::AudioClipBase& a, te::AudioClipBase& b)
{
    return isActive (a) == isActive (b) && isSeamless (a, b) && ! startsAtUserCut (b);
}

static void heal (te::AudioTrack& t)
{
    const int numLanes = getNumLanes (t);

    for (int lane = 0; lane < numLanes; ++lane)
    {
        for (bool merged = true; merged;)
        {
            merged = false;
            auto clips = laneClips (t, lane);

            for (int i = 0; i + 1 < clips.size(); ++i)
            {
                auto* a = clips[i];
                auto* b = clips[i + 1];

                if (! canJoin (*a, *b))
                    continue;

                const auto fadeOut = b->getFadeOut();
                const auto end = b->getPosition().getEnd();
                const auto pa = a->getPosition();
                b->removeFromParent();
                a->setPosition ({ { pa.getStart(), end }, pa.getOffset() });
                a->setFadeOut (fadeOut);
                merged = true;
                break;
            }
        }
    }
}

//==============================================================================
// Fondus enchaînés aux raccords (V6, étape 5)
double getCompFadeSeconds (te::AudioTrack& t)
{
    return juce::jlimit (0.0, 0.2, (double) t.state.getProperty (compFadeID, 0.010));
}

juce::Array<double> getCompFadeChoices()
{
    return { 0.0, 0.005, 0.010, 0.020, 0.040, 0.080 };
}

/** Un fondu posé par le studio sur un bord de morceau : on retient celui d'avant (et où était le bord dans le fichier). */
static void setJoinFadeIn (te::AudioClipBase& c, double seconds, te::AudioFadeCurve::Type type)
{
    auto* um = undoFor (c.edit);

    if (! c.state.hasProperty (xfInID))
    {
        c.state.setProperty (xfInID, c.getPosition().getOffset().inSeconds(), um);
        c.state.setProperty (xfPrevInID, c.getFadeIn().inSeconds(), um);
        c.state.setProperty (xfPrevInTypeID, (int) c.getFadeInType(), um);
    }

    c.setFadeIn (te::TimeDuration::fromSeconds (seconds));
    c.setFadeInType (type);
}

static void setJoinFadeOut (te::AudioClipBase& c, double seconds, te::AudioFadeCurve::Type type)
{
    auto* um = undoFor (c.edit);

    if (! c.state.hasProperty (xfOutID))
    {
        const auto pos = c.getPosition();
        c.state.setProperty (xfOutID, pos.getOffset().inSeconds() + pos.getLength().inSeconds(), um);
        c.state.setProperty (xfPrevOutID, c.getFadeOut().inSeconds(), um);
        c.state.setProperty (xfPrevOutTypeID, (int) c.getFadeOutType(), um);
    }

    c.setFadeOut (te::TimeDuration::fromSeconds (seconds));
    c.setFadeOutType (type);
}

/** Enlève les fondus enchaînés : les bouts ajoutés partent, les bords retrouvent leurs fondus d'avant.
    Se fait au début de chaque changement du montage (les morceaux sont alors exactement à leur place). */
static void removeCrossfades (te::AudioTrack& t)
{
    juce::Array<te::Clip*> extra;

    for (auto c : t.getClips())
        if (isCrossfadeClip (*c))
            extra.add (c);

    for (auto c : extra)
        c->removeFromParent();

    auto* um = undoFor (t.edit);

    for (auto c : audioClips (t))
    {
        const auto pos = c->getPosition();

        if (c->state.hasProperty (xfInID))
        {
            // Seulement si ce bord est toujours celui où le fondu avait été posé (pas une coupe faite depuis)
            if (std::abs ((double) c->state.getProperty (xfInID) - pos.getOffset().inSeconds()) < 1.0e-4)
            {
                c->setFadeIn (te::TimeDuration::fromSeconds ((double) c->state.getProperty (xfPrevInID, 0.0)));
                c->setFadeInType ((te::AudioFadeCurve::Type) (int) c->state.getProperty (xfPrevInTypeID, (int) te::AudioFadeCurve::linear));
            }

            c->state.removeProperty (xfInID, um);
            c->state.removeProperty (xfPrevInID, um);
            c->state.removeProperty (xfPrevInTypeID, um);
        }

        if (c->state.hasProperty (xfOutID))
        {
            const double edge = pos.getOffset().inSeconds() + pos.getLength().inSeconds();

            if (std::abs ((double) c->state.getProperty (xfOutID) - edge) < 1.0e-4)
            {
                c->setFadeOut (te::TimeDuration::fromSeconds ((double) c->state.getProperty (xfPrevOutID, 0.0)));
                c->setFadeOutType ((te::AudioFadeCurve::Type) (int) c->state.getProperty (xfPrevOutTypeID, (int) te::AudioFadeCurve::linear));
            }

            c->state.removeProperty (xfOutID, um);
            c->state.removeProperty (xfPrevOutID, um);
            c->state.removeProperty (xfPrevOutTypeID, um);
        }
    }
}

/** Un petit bout du même fichier que `from`, placé sur `range` (le son qui continue de l'autre côté du raccord). */
static te::AudioClipBase* addCrossfadeClip (te::AudioTrack& t, te::AudioClipBase& from, Range range)
{
    const auto pos = from.getPosition();
    const auto offset = pos.getOffset() + (range.getStart() - pos.getStart());

    if (offset < 0_td)
        return nullptr;

    auto s = from.state.createCopy();
    t.edit.createNewItemID().writeID (s, nullptr);

    for (auto id : { laneID, takeID, activeID, hiddenID, xfInID, xfOutID, xfPrevInID, xfPrevOutID, xfPrevInTypeID, xfPrevOutTypeID })
        s.removeProperty (id, nullptr);

    s.setProperty (xfadeClipID, true, nullptr);
    s.setProperty (te::IDs::mute, false, nullptr);

    auto* c = dynamic_cast<te::AudioClipBase*> (t.insertClipWithState (s));

    if (c == nullptr)
        return nullptr;

    c->setPosition ({ range, offset });
    c->setFadeIn ({});
    c->setFadeOut ({});
    return c;
}

static double sourceAfterEnd (te::AudioClipBase& c)
{
    const auto pos = c.getPosition();
    return c.getSourceLength().inSeconds() - (pos.getOffset().inSeconds() + pos.getLength().inSeconds());
}

static bool canUseSource (te::AudioClipBase& c)
{
    return dynamic_cast<te::WaveAudioClip*> (&c) != nullptr
        && std::abs (c.getSpeedRatio() - 1.0) < 1.0e-6
        && ! c.isLooping();
}

/** À chaque raccord entre deux morceaux joués : un fondu enchaîné (ou, faute de son autour, un petit fondu). */
static void applyCrossfades (te::AudioTrack& t)
{
    juce::Array<te::AudioClipBase*> active;

    for (auto c : audioClips (t))
        if (isActive (*c))
            active.add (c);

    struct Join { te::AudioClipBase* a; te::AudioClipBase* b; };
    std::vector<Join> joins;

    for (auto* a : active)
        for (auto* b : active)
            if (a != b && std::abs (endOf (*a) - startOf (*b)) < 0.0005 && ! isSeamless (*a, *b))   // une coupe dans un son continu : rien
                joins.push_back ({ a, b });

    const double wanted = getCompFadeSeconds (t);

    for (auto& j : joins)
    {
        auto& a = *j.a;
        auto& b = *j.b;
        const double len = juce::jmin (wanted, 0.4 * (endOf (a) - startOf (a)), 0.4 * (endOf (b) - startOf (b)));
        const auto join = a.getPosition().getEnd();

        if (len >= 0.002)
        {
            // Le passage d'avant continue après le raccord dans son fichier : il baisse pendant que le suivant monte
            if (canUseSource (a) && sourceAfterEnd (a) >= len + 0.0005)
            {
                if (auto* x = addCrossfadeClip (t, a, { join, join + te::TimeDuration::fromSeconds (len) }))
                {
                    x->setFadeOut (te::TimeDuration::fromSeconds (len));
                    x->setFadeOutType (te::AudioFadeCurve::convex);
                    setJoinFadeOut (a, 0.0, te::AudioFadeCurve::linear);
                    setJoinFadeIn (b, len, te::AudioFadeCurve::convex);
                    continue;
                }
            }

            // Sinon : le passage suivant commence un peu avant, en montant, pendant que celui d'avant baisse
            if (canUseSource (b) && b.getPosition().getOffset().inSeconds() >= len + 0.0005)
            {
                if (auto* x = addCrossfadeClip (t, b, { join - te::TimeDuration::fromSeconds (len), join }))
                {
                    x->setFadeIn (te::TimeDuration::fromSeconds (len));
                    x->setFadeInType (te::AudioFadeCurve::convex);
                    setJoinFadeOut (a, len, te::AudioFadeCurve::convex);
                    setJoinFadeIn (b, 0.0, te::AudioFadeCurve::linear);
                    continue;
                }
            }
        }

        // Pas de son de part et d'autre (ou fondu réglé à 0) : deux petits fondus, sans clic
        const double shortFade = juce::jmin (joinFadeSeconds, 0.4 * (endOf (a) - startOf (a)), 0.4 * (endOf (b) - startOf (b)));

        if (a.getFadeOut().inSeconds() < shortFade)
            setJoinFadeOut (a, shortFade, te::AudioFadeCurve::linear);

        if (b.getFadeIn().inSeconds() < shortFade)
            setJoinFadeIn (b, shortFade, te::AudioFadeCurve::linear);
    }
}

void setCompFadeSeconds (te::AudioTrack& t, double seconds)
{
    removeCrossfades (t);
    t.state.setProperty (compFadeID, juce::jlimit (0.0, 0.2, seconds), undoFor (t.edit));
    applyCrossfades (t);
    syncEngine (t);
}

/** Les couloirs vides disparaissent : les couloirs restants sont renumérotés dans le même ordre. */
static void compactLanes (te::AudioTrack& t)
{
    std::set<int> used;

    for (auto c : audioClips (t))
        used.insert (getLane (*c));

    std::map<int, int> newIndex;
    int i = 0;

    for (auto lane : used)
        newIndex[lane] = i++;

    // Chaque clip rangé porte son numéro de couloir (un clip sans numéro = un son qui vient d'arriver)
    for (auto c : audioClips (t))
        if (const int lane = getLane (*c); newIndex[lane] != lane || ! c->state.hasProperty (laneID))
            setLane (*c, newIndex[lane]);

    if (const int solo = getSoloLane (t); solo >= 0)
    {
        auto it = newIndex.find (solo);
        setSoloLaneValue (t, it == newIndex.end() ? -1 : it->second);
    }
}

/** Range la piste après chaque changement, puis met le moteur audio à jour. */
static void tidy (te::AudioTrack& t)
{
    removeCrossfades (t);
    removeSlivers (t);
    heal (t);
    compactLanes (t);
    applyCrossfades (t);
    syncEngine (t);
}

/** Le premier trou (aucun morceau joué) dans la zone, s'il y en a un. */
static std::optional<Range> firstHole (te::AudioTrack& t, Range r)
{
    juce::Array<Range> covered;

    for (auto c : audioClips (t))
    {
        if (! isActive (*c))
            continue;

        auto i = c->getEditTimeRange().getIntersectionWith (r);

        if (lengthOf (i) > tiny)
            covered.add (i);
    }

    auto pos = r.getStart();

    for (auto& cv : mergeRanges (covered))
    {
        if (seconds (cv.getStart()) > seconds (pos) + sliver)
            return Range (pos, cv.getStart());

        pos = std::max (pos, cv.getEnd());
    }

    if (seconds (r.getEnd()) > seconds (pos) + sliver)
        return Range (pos, r.getEnd());

    return {};
}

/** Là où plus rien n'est joué (prise supprimée ou déplacée), la prise la plus récente qui reste prend le relais. */
static void fillGaps (te::AudioTrack& t, const juce::Array<Range>& ranges)
{
    for (auto r : ranges)
    {
        for (int guard = 0; guard < 200; ++guard)
        {
            auto hole = firstHole (t, r);

            if (! hole)
                break;

            int bestLane = -1, bestTake = -1;

            for (auto c : audioClips (t))
            {
                if (isActive (*c) || lengthOf (c->getEditTimeRange().getIntersectionWith (*hole)) <= tiny)
                    continue;

                const int take = getTakeNumber (*c), lane = getLane (*c);

                if (take > bestTake || (take == bestTake && lane > bestLane))
                {
                    bestTake = take;
                    bestLane = lane;
                }
            }

            if (bestLane < 0)
            {
                if (seconds (r.getEnd()) - seconds (hole->getEnd()) <= tiny)
                    break;

                r = Range (hole->getEnd(), r.getEnd());
                continue;
            }

            applyComp (t, bestLane, *hole, false);
        }
    }
}

/** Le premier couloir visible qui n'a rien à cet endroit (sinon un nouveau couloir en dessous). */
static int lowestFreeLane (te::AudioTrack& t, Range r, const IDs& ignore)
{
    for (int lane = 0;; ++lane)
    {
        bool busy = false;

        for (auto c : audioClips (t))
        {
            if (ignore.contains (c->itemID) || getLane (*c) != lane)
                continue;

            if (isHiddenClip (*c) || lengthOf (c->getEditTimeRange().getIntersectionWith (r)) > tiny)
            {
                busy = true;
                break;
            }
        }

        if (! busy)
            return lane;
    }
}

int peekNextTakeNumber (const te::AudioTrack& t)
{
    int n = juce::jmax (1, (int) t.state.getProperty (nextTakeID, 1));

    for (auto c : audioClips (const_cast<te::AudioTrack&> (t)))
        n = juce::jmax (n, getTakeNumber (*c) + 1);

    return n;
}

static int nextTakeNumber (te::AudioTrack& t)
{
    int n = juce::jmax (1, (int) t.state.getProperty (nextTakeID, 1));

    for (auto c : audioClips (t))
        n = juce::jmax (n, getTakeNumber (*c) + 1);

    t.state.setProperty (nextTakeID, n + 1, undoFor (t.edit));
    return n;
}

//==============================================================================
// Choisir ses passages
bool activateRange (te::AudioTrack& t, int lane, Range range)
{
    if (lengthOf (range) < sliver)
        return activateSegmentAt (t, lane, range.getStart());

    bool hasSound = false;

    for (auto c : laneClips (t, lane))
        hasSound = hasSound || lengthOf (c->getEditTimeRange().getIntersectionWith (range)) > tiny;

    if (! hasSound)
        return false;

    applyComp (t, lane, range, false);
    tidy (t);
    return true;
}

bool activateSegmentAt (te::AudioTrack& t, int lane, te::TimePosition time)
{
    if (auto c = getClipAt (t, lane, time))
    {
        applyComp (t, lane, c->getEditTimeRange(), false);
        tidy (t);
        return true;
    }

    return false;
}

void activateWholeTake (te::AudioTrack& t, int lane, int take)
{
    juce::Array<Range> ranges;

    for (auto c : takeClips (t, lane, take))
        ranges.add (c->getEditTimeRange());

    for (auto& r : mergeRanges (ranges))
        applyComp (t, lane, r, false);

    tidy (t);
}

void activateWholeLane (te::AudioTrack& t, int lane)
{
    activateWholeTake (t, lane, -1);
}

juce::Array<int> getTakesOnLane (te::AudioTrack& t, int lane)
{
    juce::Array<int> takes;

    for (auto c : laneClips (t, lane))
        takes.addIfNotAlreadyThere (getTakeNumber (*c));

    takes.sort();
    return takes;
}

//==============================================================================
// Gérer les prises
void setLaneHidden (te::AudioTrack& t, int lane, bool hidden)
{
    for (auto c : laneClips (t, lane))
        if (isHiddenClip (*c) != hidden)
            c->state.setProperty (hiddenID, hidden, undoFor (t.edit));

    if (hidden && getSoloLane (t) == lane)
        setSoloLane (t, -1);
}

void showAllLanes (te::AudioTrack& t)
{
    for (auto c : audioClips (t))
        if (isHiddenClip (*c))
            c->state.setProperty (hiddenID, false, undoFor (t.edit));
}

//==============================================================================
// Les prises supprimées (V6, étape 5)
/** Range des clips supprimés dans la corbeille de la piste (une entrée par prise), pour pouvoir les récupérer. */
static void addToTrash (te::AudioTrack& t, const juce::Array<te::AudioClipBase*>& clips)
{
    if (clips.isEmpty())
        return;

    auto* um = undoFor (t.edit);
    auto trash = t.state.getChildWithName (trashID);

    if (! trash.isValid())
    {
        trash = juce::ValueTree (trashID);
        t.state.appendChild (trash, um);
    }

    // Une entrée par prise (numéro de prise et fichier)
    std::map<juce::String, juce::ValueTree> items;
    const auto when = juce::Time::getCurrentTime();

    for (auto* c : clips)
    {
        const auto key = juce::String (getTakeNumber (*c)) + "|" + sourceOf (*c).getFullPathName();
        auto& item = items[key];

        if (! item.isValid())
        {
            item = juce::ValueTree (trashItemID);
            item.setProperty (takeID, getTakeNumber (*c), nullptr);
            item.setProperty (trashNameID, getTakeNumber (*c) > 0 ? "Prise " + juce::String (getTakeNumber (*c)) : c->getName(), nullptr);
            item.setProperty (trashWhenID, when.toMilliseconds(), nullptr);
        }

        auto copy = c->state.createCopy();
        copy.setProperty (te::IDs::mute, false, nullptr);

        for (auto id : { xfInID, xfOutID, xfPrevInID, xfPrevOutID, xfPrevInTypeID, xfPrevOutTypeID })
            copy.removeProperty (id, nullptr);

        item.appendChild (copy, nullptr);
    }

    for (auto& [key, item] : items)
        trash.appendChild (item, um);

    while (trash.getNumChildren() > maxTrashItems)
        trash.removeChild (0, um);
}

juce::Array<DeletedTake> getDeletedTakes (te::AudioTrack& t)
{
    juce::Array<DeletedTake> list;
    auto trash = t.state.getChildWithName (trashID);

    for (int i = trash.getNumChildren(); --i >= 0;)
    {
        auto item = trash.getChild (i);
        DeletedTake d;
        d.index = i;
        d.take = (int) item.getProperty (takeID, 0);
        d.name = item.getProperty (trashNameID).toString();
        d.when = juce::Time ((juce::int64) item.getProperty (trashWhenID, 0)).formatted ("%d/%m %H:%M");

        double start = 1.0e12, end = 0.0;

        for (auto clipState : item)
        {
            const double s = (double) clipState.getProperty (te::IDs::start, 0.0);
            const double l = (double) clipState.getProperty (te::IDs::length, 0.0);
            start = juce::jmin (start, s);
            end = juce::jmax (end, s + l);
        }

        if (item.getNumChildren() == 0)
            continue;

        d.range = { te::TimePosition::fromSeconds (start), te::TimePosition::fromSeconds (juce::jmax (start, end)) };
        list.add (d);
    }

    return list;
}

bool restoreDeletedTake (te::AudioTrack& t, int index)
{
    auto trash = t.state.getChildWithName (trashID);
    auto item = trash.getChild (index);

    if (! item.isValid() || item.getNumChildren() == 0)
        return false;

    removeCrossfades (t);
    auto* um = undoFor (t.edit);
    const int lane = getNumLanes (t);   // un couloir neuf, tout en bas
    juce::Array<Range> ranges;
    int restored = 0;

    for (auto clipState : item)
    {
        auto s = clipState.createCopy();
        t.edit.createNewItemID().writeID (s, nullptr);
        s.setProperty (laneID, lane, nullptr);
        s.setProperty (activeID, false, nullptr);
        s.setProperty (hiddenID, false, nullptr);

        if (auto c = t.insertClipWithState (s))
        {
            ranges.add (c->getEditTimeRange());
            ++restored;
        }
    }

    trash.removeChild (item, um);

    if (restored == 0)
        return false;

    // Là où plus rien n'était joué, la prise récupérée prend la place ; ailleurs on la choisit quand on veut
    fillGaps (t, mergeRanges (ranges));
    tidy (t);
    return true;
}

void deleteTake (te::AudioTrack& t, int lane, int take)
{
    auto clips = takeClips (t, lane, take);

    if (clips.isEmpty())
        return;

    const bool wholeLane = clips.size() == laneClips (t, lane).size();
    juce::Array<Range> wasPlaying;

    for (auto c : clips)
        if (isActive (*c))
            wasPlaying.add (c->getEditTimeRange());

    removeCrossfades (t);
    addToTrash (t, clips);

    for (auto c : clips)
        c->removeFromParent();

    // Le couloir est vide : ceux du dessous remontent
    if (wholeLane)
    {
        for (auto c : audioClips (t))
            if (getLane (*c) > lane)
                setLane (*c, getLane (*c) - 1);

        if (const int solo = getSoloLane (t); solo == lane)
            setSoloLaneValue (t, -1);
        else if (solo > lane)
            setSoloLaneValue (t, solo - 1);
    }

    fillGaps (t, mergeRanges (wasPlaying));
    tidy (t);
}

void deleteLane (te::AudioTrack& t, int lane)
{
    deleteTake (t, lane, -1);
}

bool moveLane (te::AudioTrack& t, int lane, int delta)
{
    const int other = lane + delta;
    const int n = getNumLanes (t);

    if (lane < 0 || lane >= n || other < 0 || other >= n || other == lane)
        return false;

    auto a = laneClips (t, lane);
    auto b = laneClips (t, other);

    for (auto c : a)
        setLane (*c, other);

    for (auto c : b)
        setLane (*c, lane);

    if (const int solo = getSoloLane (t); solo == lane)
        setSoloLaneValue (t, other);
    else if (solo == other)
        setSoloLaneValue (t, lane);

    syncEngine (t);
    return true;
}

int deleteUnusedTakes (te::AudioTrack& t)
{
    removeCrossfades (t);
    juce::Array<te::AudioClipBase*> unused;

    for (auto c : audioClips (t))
        if (! isActive (*c))
            unused.add (c);

    addToTrash (t, unused);

    for (auto c : unused)
        c->removeFromParent();

    setSoloLaneValue (t, -1);
    tidy (t);
    return unused.size();
}

void deleteClips (te::Edit& edit, const juce::Array<te::Clip*>& clips)
{
    IDs tracks;
    juce::ReferenceCountedArray<te::Clip> toDelete;

    for (auto c : clips)
    {
        if (c == nullptr)
            continue;

        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            tracks.addIfNotAlreadyThere (t->itemID);

        toDelete.add (c);
    }

    for (auto c : toDelete)
        c->removeFromParent();

    for (auto id : tracks)
        if (auto t = te::findAudioTrackForID (edit, id))
            tidy (*t);
}

/** Enlève un passage d'un couloir (le reste de la prise reste là). */
static void removePassage (te::AudioTrack& t, int lane, Range range)
{
    juce::Array<Range> wasPlaying;

    for (auto c : laneClips (t, lane))
    {
        auto r = c->getEditTimeRange().getIntersectionWith (range);

        if (lengthOf (r) > tiny && isActive (*c))
            wasPlaying.add (r);
    }

    splitLaneAt (t, lane, range.getStart());
    splitLaneAt (t, lane, range.getEnd());

    for (auto c : laneClips (t, lane))
        if (startOf (*c) >= seconds (range.getStart()) - tiny && endOf (*c) <= seconds (range.getEnd()) + tiny)
            c->removeFromParent();

    fillGaps (t, mergeRanges (wasPlaying));
    tidy (t);
}

te::AudioTrack* sendToNewTrack (te::AudioTrack& t, int lane, std::optional<Range> passage, bool move, int take)
{
    auto clips = takeClips (t, lane, take);

    if (clips.isEmpty())
        return nullptr;

    if (passage && lengthOf (*passage) < sliver)
        return nullptr;

    // La nouvelle piste garde le nom de la prise : « Prise 3 »
    auto name = take > 0 ? "Prise " + juce::String (take) : t.getName() + " - " + getLaneName (t, lane);

    if (passage)
        name << " (mesure " << (t.edit.tempoSequence.toBarsAndBeats (passage->getStart()).bars + 1) << ")";

    const auto role = VocalSession::getRole (t);
    const bool vocal = VocalSession::isVocal (role) || role == VocalSession::Role::other;
    auto* nt = VocalSession::addTrackBelow (t, name, vocal ? VocalSession::Role::voice : VocalSession::Role::other);

    if (nt == nullptr)
        return nullptr;

    int copied = 0;

    for (auto c : clips)
    {
        auto r = c->getEditTimeRange();

        if (passage)
            r = r.getIntersectionWith (*passage);

        if (lengthOf (r) <= tiny)
            continue;

        auto s = c->state.createCopy();
        t.edit.createNewItemID().writeID (s, nullptr);
        s.removeProperty (laneID, nullptr);
        s.removeProperty (activeID, nullptr);
        s.removeProperty (hiddenID, nullptr);
        s.setProperty (te::IDs::mute, false, nullptr);

        if (auto nc = nt->insertClipWithState (s))
        {
            const auto pos = nc->getPosition();

            if (r.getStart() > pos.getStart() || r.getEnd() < pos.getEnd())
                nc->setPosition ({ r, pos.getOffset() + (r.getStart() - pos.getStart()) });

            ++copied;
        }
    }

    tidy (*nt);

    if (move && copied > 0)
    {
        if (passage)
            removePassage (t, lane, *passage);
        else
            deleteTake (t, lane, take);
    }

    return nt;
}

void placeNewClip (te::AudioTrack& t, te::Clip& clip)
{
    const auto r = clip.getEditTimeRange();
    setLane (clip, lowestFreeLane (t, r, { clip.itemID }));
    applyComp (t, getLane (clip), r, false);
    tidy (t);
}

//==============================================================================
// Édition des clips (étape 5)
void claimPlace (te::AudioTrack& t, te::Clip& clip)
{
    placeNewClip (t, clip);
}

void playLaneOn (te::AudioTrack& t, int lane, Range range)
{
    if (lengthOf (range) > tiny)
        applyComp (t, lane, range, false);

    tidy (t);
}

te::Clip* findActiveNeighbour (te::AudioTrack& t, const te::Clip& exclude, te::TimePosition time, bool startingThere)
{
    for (auto c : audioClips (t))
    {
        if (c == &exclude || ! isActive (*c) || getLane (*c) == getLane (exclude))
            continue;

        if (std::abs ((startingThere ? startOf (*c) : endOf (*c)) - seconds (time)) < 0.0005)
            return c;
    }

    return nullptr;
}

te::Clip* findContinuation (te::AudioTrack& t, const te::Clip& clip, bool after)
{
    auto* self = dynamic_cast<te::AudioClipBase*> (const_cast<te::Clip*> (&clip));

    if (self == nullptr)
        return nullptr;

    for (auto c : laneClips (t, getLane (clip)))
    {
        if (c == self)
            continue;

        if (after ? (isSeamless (*self, *c) && ! startsAtUserCut (*c))
                  : (isSeamless (*c, *self) && ! startsAtUserCut (*self)))
            return c;
    }

    return nullptr;
}

void tidyTrack (te::AudioTrack& t)
{
    tidy (t);
}

//==============================================================================
// Enregistrement
Snapshot takeSnapshot (te::Edit& edit)
{
    Snapshot s;
    s.valid = true;

    for (auto t : EditHelpers::getTracks (edit))
        for (auto c : t->getClips())
            s.clipIDsBefore.add (c->itemID);

    return s;
}

/** Un enregistrement en boucle arrive en un seul clip avec la liste de ses passages (format du moteur audio) :
    chaque passage devient son propre clip. Le premier élément est le clip lui-même (premier passage). */
static juce::Array<te::AudioClipBase*> expandPasses (te::AudioTrack& t, te::AudioClipBase& clip)
{
    juce::Array<te::AudioClipBase*> passes;
    passes.add (&clip);

    auto list = clip.state.getChildWithName (te::IDs::TAKES);

    if (! list.isValid())
        return passes;

    juce::Array<juce::File> files;

    for (auto take : list)
    {
        if ((bool) take.getProperty (te::IDs::isComp, false))
            continue;

        auto f = te::SourceFileReference::findFileFromString (clip.edit, take.getProperty (te::IDs::source).toString());

        if (f.existsAsFile())
            files.addIfNotAlreadyThere (f);
    }

    // Nos couloirs remplacent la liste du moteur
    clip.state.removeChild (list, nullptr);

    auto* wc = dynamic_cast<te::WaveAudioClip*> (&clip);

    if (files.size() < 2 || wc == nullptr)
        return passes;

    const auto pos = clip.getPosition();

    if (sourceOf (clip) != files[0])
    {
        wc->getSourceFileReference().setToFile (files[0], te::SourceFileReference::PathStyle::chooseBest, false);
        clip.setOffset ({});
    }

    for (int k = 1; k < files.size(); ++k)
    {
        te::AudioFile af (clip.edit.engine, files[k]);
        const double len = juce::jmin (pos.getLength().inSeconds(), af.getLength());

        if (len < sliver)
            continue;

        auto nc = t.insertWaveClip (clip.getName(), files[k],
                                     { { pos.getStart(), pos.getStart() + te::TimeDuration::fromSeconds (len) }, {} }, false);

        if (nc != nullptr)
            passes.add (nc.get());
    }

    return passes;
}

/** Le dernier passage complet de la boucle (un passage interrompu juste après la fin de la boucle ne compte pas). */
static int lastCompletePass (const juce::Array<te::AudioClipBase*>& passes, double loopLength)
{
    const double tolerance = juce::jmin (0.5, loopLength * 0.1);

    for (int k = passes.size(); --k >= 0;)
        if (endOf (*passes[k]) - startOf (*passes[k]) >= loopLength - tolerance)
            return k;

    return passes.size() - 1;
}

/** Range des prises dans leurs couloirs (dans l'ordre), avec leurs numéros de prise. */
static void placePasses (te::AudioTrack& t, const juce::Array<te::AudioClipBase*>& passes, IDs& unplaced)
{
    for (auto p : passes)
    {
        // Le clip qu'on range ne se gêne pas lui-même ; les clips pas encore rangés non plus
        setLane (*p, lowestFreeLane (t, p->getEditTimeRange(), unplaced));
        unplaced.removeFirstMatchingValue (p->itemID);
        const int take = nextTakeNumber (t);
        setTake (*p, take);
        p->setName ("Prise " + juce::String (take));     // Prise 1, Prise 2, Prise 3... dans l'ordre où on a chanté
        setActive (*p, true);
    }
}

int adoptRecording (te::Edit& edit, const Snapshot& before)
{
    int tracksWithLanes = 0;

    for (auto t : EditHelpers::getTracks (edit))
    {
        juce::Array<te::AudioClipBase*> fresh;

        for (auto c : audioClips (*t))
        {
            // Une prise déjà rangée ne bouge plus
            if (dynamic_cast<te::WaveAudioClip*> (c) == nullptr || c->state.hasProperty (takeID))
                continue;

            const bool isNew = before.valid ? ! before.clipIDsBefore.contains (c->itemID)
                                            : (EditHelpers::isArmed (*t) && ! c->state.hasProperty (laneID));

            if (isNew)
                fresh.add (c);
        }

        if (fresh.isEmpty())
            continue;

        sortByStart (fresh);

        struct Recording
        {
            juce::Array<te::AudioClipBase*> passes;
            Range range;
        };

        std::vector<Recording> recordings;
        IDs unplaced;

        for (auto c : fresh)
        {
            Recording r;
            r.range = c->getEditTimeRange();
            r.passes = expandPasses (*t, *c);

            for (auto p : r.passes)
                unplaced.add (p->itemID);

            recordings.push_back (r);
        }

        // Chaque prise (chaque passage de la boucle) dans son couloir, dans l'ordre où on a chanté
        for (auto& r : recordings)
            placePasses (*t, r.passes, unplaced);

        // La nouvelle prise est jouée, comme dans Cubase. En boucle : le dernier passage complet, sur toute la boucle.
        for (auto& r : recordings)
        {
            if (r.passes.size() == 1)
            {
                applyComp (*t, getLane (*r.passes[0]), r.range, false);
            }
            else
            {
                const int winner = lastCompletePass (r.passes, lengthOf (r.range));
                applyComp (*t, getLane (*r.passes[winner]), r.range, true);
            }
        }

        setSoloLaneValue (*t, -1);
        tidy (*t);

        if (hasLanes (*t))
            ++tracksWithLanes;
    }

    return tracksWithLanes;
}

//==============================================================================
// Ouverture d'une session
/** Les prises du moteur audio restées dans une session (boucles) : chaque passage dans son couloir,
    la prise qui était jouée reste jouée. */
static bool convertEngineTakes (te::AudioTrack& t)
{
    bool converted = false;

    for (auto c : audioClips (t))
    {
        if (! c->state.getChildWithName (te::IDs::TAKES).isValid())
            continue;

        converted = true;
        const auto current = sourceOf (*c);
        const auto range = c->getEditTimeRange();
        auto passes = expandPasses (t, *c);

        if (passes.size() < 2)
            continue;

        int winner = passes.size() - 1;

        for (int k = 0; k < passes.size(); ++k)
            if (sourceOf (*passes[k]) == current)
                winner = k;

        IDs unplaced;

        for (auto p : passes)
            unplaced.add (p->itemID);

        placePasses (t, passes, unplaced);
        applyComp (t, getLane (*passes[winner]), range, true);
    }

    return converted;
}

/** Les prises de l'étape 3 (une liste de fichiers par clip) deviennent des couloirs. Le montage est gardé. */
static bool convertStep3Takes (te::AudioTrack& t)
{
    struct Piece
    {
        juce::File file;
        Range range;
    };

    struct Group
    {
        juce::Array<juce::File> files;
        juce::Array<double> anchors;    // où commence chaque fichier dans le morceau (secondes)
        std::vector<Piece> pieces;
        Range extent;
    };

    std::vector<Group> groups;
    juce::ReferenceCountedArray<te::Clip> oldClips;

    for (auto c : audioClips (t))
    {
        auto list = c->state.getChildWithName (oldTakesID);

        if (! list.isValid())
            continue;

        juce::Array<juce::File> files;
        juce::Array<double> anchors;
        const double clipAnchor = (c->getPosition().getStart() - c->getPosition().getOffset()).inSeconds();

        for (auto take : list)
        {
            files.add (te::SourceFileReference::findFileFromString (c->edit, take.getProperty (oldSourceID).toString()));
            anchors.add (take.hasProperty (oldAnchorID) ? (double) take.getProperty (oldAnchorID) : clipAnchor);
        }

        if (files.isEmpty())
            continue;

        Group* group = nullptr;

        for (auto& g : groups)
            if (g.files == files)
                group = &g;

        if (group == nullptr)
        {
            groups.push_back ({ files, anchors, {}, c->getEditTimeRange() });
            group = &groups.back();
        }

        group->pieces.push_back ({ sourceOf (*c), c->getEditTimeRange() });
        group->extent = group->extent.getUnionWith (c->getEditTimeRange());
        oldClips.add (c);
    }

    if (groups.empty())
        return false;

    for (auto c : oldClips)
        c->removeFromParent();

    for (auto& g : groups)
    {
        juce::Array<te::AudioClipBase*> created;

        for (int i = 0; i < g.files.size(); ++i)
        {
            created.add (nullptr);
            te::AudioFile af (t.edit.engine, g.files[i]);

            if (! af.isValid())
                continue;

            const auto fileStart = te::TimePosition::fromSeconds (g.anchors[i]);
            const auto r = g.extent.getIntersectionWith (Range (fileStart, te::TimeDuration::fromSeconds (af.getLength())));

            if (lengthOf (r) < 0.01)
                continue;

            auto nc = t.insertWaveClip (g.files[i].getFileNameWithoutExtension(), g.files[i],
                                         { r, te::TimeDuration::fromSeconds (seconds (r.getStart()) - g.anchors[i]) }, false);

            if (nc == nullptr)
                continue;

            setLane (*nc, lowestFreeLane (t, r, { nc->itemID }));
            setTake (*nc, nextTakeNumber (t));
            setActive (*nc, false);
            created.set (i, nc.get());
        }

        // Le montage de l'étape 3 : chaque morceau gardait sa prise
        for (auto& p : g.pieces)
        {
            const int k = g.files.indexOf (p.file);

            if (k >= 0 && created[k] != nullptr)
                applyComp (t, getLane (*created[k]), p.range, false);
        }
    }

    return true;
}

/** Une session des versions d'avant : des raccords entre prises sans fondu enchaîné. */
static bool needsCrossfades (te::AudioTrack& t)
{
    juce::Array<te::AudioClipBase*> active;

    for (auto c : audioClips (t))
    {
        if (c->state.hasProperty (xfInID) || c->state.hasProperty (xfOutID))
            return false;

        if (isActive (*c))
            active.add (c);
    }

    for (auto* a : active)
        for (auto* b : active)
            if (a != b && std::abs (endOf (*a) - startOf (*b)) < 0.0005 && ! isSeamless (*a, *b))
                return true;

    return false;
}

void prepareEdit (te::Edit& edit)
{
    bool converted = false;

    for (auto t : EditHelpers::getTracks (edit))
    {
        if (t->state.hasProperty (soloLaneID))
            t->state.removeProperty (soloLaneID, nullptr);

        const bool step3 = convertStep3Takes (*t);
        const bool engineTakes = convertEngineTakes (*t);

        if (step3 || engineTakes || needsCrossfades (*t))
        {
            converted = true;
            tidy (*t);
        }
        else
        {
            syncEngine (*t);
        }
    }

    // La conversion n'est pas une action de l'utilisateur : rien à annuler
    if (converted)
        edit.getUndoManager().clearUndoHistory();
}

//==============================================================================
/** Remet tout de suite les clips de la piste dans l'ordre (même règle que le moteur), dans l'action en cours.
    Sinon le moteur le fait un peu plus tard, et sur un Mac ce rangement peut devenir une étape d'annulation
    invisible à part : Cmd+Z l'annulait au lieu d'annuler le geste. */
void sortClipsNow (te::Track& t)
{
    struct Sorter
    {
        static int getPriority (const juce::Identifier& i)
        {
            if (i == te::IDs::AUTOMATIONTRACK)  return 0;
            if (te::Clip::isClipState (i))      return 1;
            if (i == te::IDs::PLUGIN)           return 2;
            if (i == te::IDs::OUTPUTDEVICES)    return 3;
            if (i == te::IDs::LFOS)             return 4;

            return -1;
        }

        int compareElements (const juce::ValueTree& first, const juce::ValueTree& second) const noexcept
        {
            auto priority = getPriority (first.getType()) - getPriority (second.getType());

            if (priority != 0)
                return priority;

            if (te::Clip::isClipState (first) && te::Clip::isClipState (second))
            {
                double t1 = first[te::IDs::start];
                double t2 = second[te::IDs::start];
                return t1 < t2 ? -1 : (t2 < t1 ? 1 : 0);
            }

            return 0;
        }
    };

    Sorter sorter;
    t.state.sort (sorter, &t.edit.getUndoManager(), true);
}

} // namespace Lanes
