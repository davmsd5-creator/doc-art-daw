#include "Takes.h"

namespace Takes
{

static const juce::Identifier takesID ("DOCART_TAKES");
static const juce::Identifier takeID ("DOCART_TAKE");
static const juce::Identifier sourceID ("source");

// "anchor" : la place dans le morceau (en secondes) du tout début du fichier de la prise.
// Le décalage du clip se recalcule avec : décalage = début du clip - anchor.
static const juce::Identifier anchorID ("anchor");

//==============================================================================
static juce::ValueTree getList (const te::Clip& c)
{
    return c.state.getChildWithName (takesID);
}

static juce::File getSourceFile (te::Clip& c)
{
    return c.getSourceFileReference().getFile();
}

static double getClipAnchor (te::Clip& c)
{
    auto pos = c.getPosition();
    return (pos.getStart() - pos.getOffset()).inSeconds();
}

static void writeList (te::Clip& c, const juce::Array<juce::File>& files, const juce::Array<double>& anchors)
{
    auto old = getList (c);

    if (old.isValid())
        c.state.removeChild (old, nullptr);

    if (files.size() < 2)
        return;

    juce::ValueTree list (takesID);

    for (int i = 0; i < files.size(); ++i)
    {
        juce::ValueTree take (takeID);
        te::SourceFileReference sfr (c.edit, take, sourceID);
        sfr.setToFile (files[i], te::SourceFileReference::PathStyle::chooseBest, false);
        take.setProperty (anchorID, anchors[i], nullptr);
        list.appendChild (take, nullptr);
    }

    c.state.appendChild (list, nullptr);
}

/** Toutes les prises du clip (ou son seul son), avec la place de chaque fichier dans le morceau. */
static void getAllTakes (te::Clip& c, juce::Array<juce::File>& files, juce::Array<double>& anchors)
{
    auto list = getList (c);

    for (auto take : list)
    {
        files.add (te::SourceFileReference::findFileFromString (c.edit, take.getProperty (sourceID).toString()));
        anchors.add (take.hasProperty (anchorID) ? (double) take.getProperty (anchorID) : getClipAnchor (c));
    }

    if (files.isEmpty())
    {
        files.add (getSourceFile (c));
        anchors.add (getClipAnchor (c));
    }
}

//==============================================================================
int getNumTakes (const te::Clip& c)
{
    return getList (c).getNumChildren();
}

juce::File getTakeFile (te::Clip& c, int index)
{
    auto take = getList (c).getChild (index);

    if (! take.isValid())
        return {};

    return te::SourceFileReference::findFileFromString (c.edit, take.getProperty (sourceID).toString());
}

int getActiveTake (te::Clip& c)
{
    const auto current = getSourceFile (c);

    for (int i = 0; i < getNumTakes (c); ++i)
        if (getTakeFile (c, i) == current)
            return i;

    return -1;
}

bool setActiveTake (te::Clip& c, int index)
{
    auto file = getTakeFile (c, index);

    if (! file.existsAsFile())
        return false;

    if (getSourceFile (c) != file)
        c.getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::chooseBest, false);

    // Chaque prise a sa place : le décalage du clip suit la prise choisie
    auto take = getList (c).getChild (index);

    if (take.hasProperty (anchorID))
    {
        const double offset = juce::jmax (0.0, c.getPosition().getStart().inSeconds() - (double) take.getProperty (anchorID));

        if (std::abs (offset - c.getPosition().getOffset().inSeconds()) > 0.0001)
            c.setOffset (te::TimeDuration::fromSeconds (offset));
    }

    return true;
}

int getMaxTakesOnTrack (te::AudioTrack& t)
{
    int n = 0;

    for (auto c : t.getClips())
        n = juce::jmax (n, getNumTakes (*c));

    return n;
}

void forgetOtherTakes (te::Clip& c)
{
    auto list = getList (c);

    if (list.isValid())
        c.state.removeChild (list, &c.edit.getUndoManager());
}

//==============================================================================
Snapshot takeSnapshot (te::Edit& edit)
{
    Snapshot s;

    for (auto t : EditHelpers::getTracks (edit))
    {
        for (auto c : t->getClips())
            s.clipIDsBefore.add (c->itemID);

        if (! EditHelpers::isArmed (*t))
            continue;

        for (auto c : t->getClips())
        {
            if (dynamic_cast<te::WaveAudioClip*> (c) == nullptr)
                continue;

            Snapshot::ClipInfo info;
            info.trackID = t->itemID;
            info.clipID = c->itemID;
            info.start = c->getPosition().getStart().inSeconds();
            getAllTakes (*c, info.takeFiles, info.takeAnchors);
            s.clips.push_back (info);
        }
    }

    return s;
}

static void adoptEngineTakesImpl (te::Edit& edit, bool activateNewest)
{
    for (auto t : EditHelpers::getTracks (edit))
    {
        for (auto c : t->getClips())
        {
            auto engineTakes = c->state.getChildWithName (te::IDs::TAKES);

            if (! engineTakes.isValid() || engineTakes.getNumChildren() == 0)
                continue;

            juce::Array<juce::File> files;

            for (auto take : engineTakes)
            {
                if ((bool) take.getProperty (te::IDs::isComp, false))
                    continue;

                auto f = te::SourceFileReference::findFileFromString (edit, take.getProperty (te::IDs::source).toString());

                if (f.existsAsFile())
                    files.addIfNotAlreadyThere (f);
            }

            // Le moteur ne gère plus ces prises : c'est notre liste qui compte
            c->state.removeChild (engineTakes, nullptr);

            if (files.size() < 2 || getNumTakes (*c) > 0)
                continue;

            const auto current = getSourceFile (*c);
            juce::Array<double> anchors;

            for (int i = 0; i < files.size(); ++i)
                anchors.add (getClipAnchor (*c));

            writeList (*c, files, anchors);

            // Après un enregistrement en boucle, c'est le dernier passage qui est joué (comme dans Cubase)
            if (activateNewest || ! files.contains (current))
                setActiveTake (*c, files.size() - 1);
        }
    }
}

void adoptEngineTakes (te::Edit& edit)
{
    adoptEngineTakesImpl (edit, false);
}

int adoptRecordedTakes (te::Edit& edit, const Snapshot& before)
{
    adoptEngineTakesImpl (edit, true);

    for (auto t : EditHelpers::getTracks (edit))
    {
        for (auto c : t->getClips())
        {
            if (before.clipIDsBefore.contains (c->itemID) || dynamic_cast<te::WaveAudioClip*> (c) == nullptr)
                continue;

            // Nouvelle prise : on reprend les prises des anciens clips qui commençaient au même endroit
            const double start = c->getPosition().getStart().inSeconds();
            juce::Array<juce::File> combined;
            juce::Array<double> anchors;

            for (auto& old : before.clips)
            {
                if (old.trackID != t->itemID || std::abs (old.start - start) >= 0.05)
                    continue;

                for (int i = 0; i < old.takeFiles.size(); ++i)
                {
                    if (old.takeFiles[i].existsAsFile() && ! combined.contains (old.takeFiles[i]))
                    {
                        combined.add (old.takeFiles[i]);
                        anchors.add (old.takeAnchors[i]);
                    }
                }
            }

            if (combined.isEmpty())
                continue;

            juce::Array<juce::File> newFiles;
            juce::Array<double> newAnchors;
            getAllTakes (*c, newFiles, newAnchors);

            for (int i = 0; i < newFiles.size(); ++i)
            {
                if (! combined.contains (newFiles[i]))
                {
                    combined.add (newFiles[i]);
                    anchors.add (newAnchors[i]);
                }
            }

            writeList (*c, combined, anchors);
            setActiveTake (*c, combined.size() - 1);   // la nouvelle prise est jouée
        }
    }

    int count = 0;

    for (auto t : EditHelpers::getTracks (edit))
        for (auto c : t->getClips())
            if (getNumTakes (*c) >= 2)
                ++count;

    return count;
}

//==============================================================================
static void smoothJoins (te::AudioTrack& track)
{
    juce::Array<te::AudioClipBase*> clips;

    for (auto c : track.getClips())
        if (auto ac = dynamic_cast<te::AudioClipBase*> (c))
            if (getNumTakes (*ac) > 0)
                clips.add (ac);

    std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });

    // Petit fondu de 8 ms à chaque raccord entre deux morceaux, pour éviter les clics
    const auto fade = te::TimeDuration::fromSeconds (0.008);

    for (int i = 0; i + 1 < clips.size(); ++i)
    {
        auto* a = clips[i];
        auto* b = clips[i + 1];

        if (std::abs ((a->getPosition().getEnd() - b->getPosition().getStart()).inSeconds()) < 0.002)
        {
            if (a->getFadeOut() < fade)
                a->setFadeOut (fade);

            if (b->getFadeIn() < fade)
                b->setFadeIn (fade);
        }
    }
}

void useTakeAt (te::AudioTrack& track, int take, te::TimePosition time)
{
    for (auto c : track.getClips())
    {
        auto pos = c->getPosition();

        if (getNumTakes (*c) > take && time >= pos.getStart() && time < pos.getEnd())
            setActiveTake (*c, take);
    }
}

void useTakeEverywhere (te::AudioTrack& track, int take)
{
    for (auto c : track.getClips())
        if (getNumTakes (*c) > take)
            setActiveTake (*c, take);
}

void useTakeForRange (te::AudioTrack& track, int take, te::TimeRange range)
{
    if (range.getLength() < te::TimeDuration::fromSeconds (0.02))
    {
        useTakeAt (track, take, range.getStart());
        return;
    }

    const auto eps = te::TimeDuration::fromSeconds (0.005);

    auto splitAt = [&] (te::TimePosition t)
    {
        auto clips = track.getClips();

        for (auto c : clips)
        {
            auto pos = c->getPosition();

            if (getNumTakes (*c) > 0 && t > pos.getStart() + eps && t < pos.getEnd() - eps)
            {
                track.splitClip (*c, t);
                return;
            }
        }
    };

    splitAt (range.getStart());
    splitAt (range.getEnd());

    for (auto c : track.getClips())
    {
        auto pos = c->getPosition();

        if (getNumTakes (*c) > take && pos.getStart() >= range.getStart() - eps && pos.getEnd() <= range.getEnd() + eps)
            setActiveTake (*c, take);
    }

    smoothJoins (track);
}

} // namespace Takes
