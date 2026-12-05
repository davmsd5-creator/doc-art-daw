#include <set>

#include "Tracks.h"

namespace Tracks
{
using R = VocalSession::Role;

static const juce::Identifier collapsedProperty ("docartCollapsed");
static constexpr int numAuxBuses = 32;          // le moteur gère 32 bus d'envoi

//==============================================================================
// Les sortes de pistes
//==============================================================================
juce::String getTypeName (NewType t)
{
    switch (t)
    {
        case NewType::audioMono:    return "Audio mono";
        case NewType::audioStereo:  return "Audio stéréo"_fr;
        case NewType::group:        return "Groupe";
        case NewType::fx:           return "Effet";
        case NewType::folder:       return "Dossier";
    }

    return {};
}

juce::String getTypeHelp (NewType t)
{
    switch (t)
    {
        case NewType::audioMono:    return "Pour chanter : une voix, un micro. Elle prend une entrée mono de ta carte son."_fr;
        case NewType::audioStereo:  return "Pour un son stéréo : un beat, un instrument, deux micros. Elle prend une paire d'entrées (1 + 2...)."_fr;
        case NewType::group:        return "Plusieurs pistes y envoient leur son : un seul fader et un seul mute pour toutes (ex. tous les chœurs)."_fr;
        case NewType::fx:           return "Une réverb, un delay... partagé : les pistes y envoient un peu de leur son (clic droit, « Envois »)."_fr;
        case NewType::folder:       return "Pour ranger : on met des pistes dedans, on le ferme pour gagner de la place. Son mute coupe tout le dossier."_fr;
    }

    return {};
}

juce::String getDefaultName (NewType t)
{
    switch (t)
    {
        case NewType::audioMono:    return "Voix";
        case NewType::audioStereo:  return "Audio";
        case NewType::group:        return "Groupe";
        case NewType::fx:           return "Effet";
        case NewType::folder:       return "Dossier";
    }

    return {};
}

bool isFolder (const te::Track& t)
{
    return dynamic_cast<const te::FolderTrack*> (&t) != nullptr;
}

bool isGroupTrack (const te::Track& t)
{
    return dynamic_cast<const te::AudioTrack*> (&t) != nullptr && VocalSession::isGroupRole (VocalSession::getRole (t));
}

int getFxBus (const te::AudioTrack& t)
{
    for (auto p : t.pluginList)
        if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (p))
            return ret->busNumber.get();

    return -1;
}

bool isFxTrack (const te::Track& t)
{
    if (auto at = dynamic_cast<const te::AudioTrack*> (&t))
        return VocalSession::isFxRole (VocalSession::getRole (t)) || getFxBus (*at) >= 0;

    return false;
}

bool canHoldClips (const te::Track& t)
{
    return dynamic_cast<const te::AudioTrack*> (&t) != nullptr && ! isGroupTrack (t) && ! isFxTrack (t);
}

//==============================================================================
// Dossiers et ordre d'affichage
//==============================================================================
static bool isShownTrack (const te::Track& t)
{
    return dynamic_cast<const te::AudioTrack*> (&t) != nullptr || isFolder (t);
}

juce::Array<te::Track*> getTopLevelTracks (te::Edit& edit)
{
    juce::Array<te::Track*> list;

    edit.getTrackList().visitAllTopLevel ([&] (te::Track& t)
    {
        if (isShownTrack (t))
            list.add (&t);

        return true;
    });

    return list;
}

juce::Array<te::Track*> getChildren (te::Edit& edit, te::FolderTrack* parent)
{
    if (parent == nullptr)
        return getTopLevelTracks (edit);

    juce::Array<te::Track*> list;

    for (auto t : parent->getAllSubTracks (false))
        if (isShownTrack (*t))
            list.add (t);

    return list;
}

juce::Array<te::FolderTrack*> getFolders (te::Edit& edit)
{
    juce::Array<te::FolderTrack*> list;

    for (auto& item : getTracksInOrder (edit, false))
        if (auto f = dynamic_cast<te::FolderTrack*> (item.track))
            list.add (f);

    return list;
}

bool isCollapsed (const te::Track& t)
{
    return isFolder (t) && (bool) t.state.getProperty (collapsedProperty, false);
}

void setCollapsed (te::Track& t, bool collapsed)
{
    if (isFolder (t))
        t.state.setProperty (collapsedProperty, collapsed, nullptr);   // comme l'affichage : pas dans « Annuler »
}

int getDepth (const te::Track& t)
{
    int depth = 0;

    for (auto p = t.getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
        ++depth;

    return depth;
}

bool canGoInto (te::Track& t, te::FolderTrack& folder)
{
    if (&t == &folder)
        return false;

    for (auto p = folder.getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
        if (p == &t)
            return false;

    return true;
}

static void collect (te::Track& t, int depth, bool skipCollapsed, std::vector<Item>& out)
{
    if (! isShownTrack (t))
        return;

    out.push_back ({ &t, depth });

    if (auto folder = dynamic_cast<te::FolderTrack*> (&t))
        if (! (skipCollapsed && isCollapsed (*folder)))
            for (auto child : folder->getAllSubTracks (false))
                collect (*child, depth + 1, skipCollapsed, out);
}

std::vector<Item> getTracksInOrder (te::Edit& edit, bool skipInsideCollapsedFolders)
{
    std::vector<Item> out;

    for (auto t : getTopLevelTracks (edit))
        collect (*t, 0, skipInsideCollapsedFolders, out);

    return out;
}

//==============================================================================
// Sorties
//==============================================================================
juce::Array<te::AudioTrack*> getGroupTracks (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : te::getAudioTracks (edit))
        if (isGroupTrack (*t))
            list.add (t);

    return list;
}

juce::Array<te::AudioTrack*> getPossibleOutputs (te::AudioTrack& track)
{
    juce::Array<te::AudioTrack*> list;

    for (auto g : getGroupTracks (track.edit))
        if (g != &track && ! g->getOutput().feedsInto (&track))
            list.add (g);

    return list;
}

bool setOutput (te::AudioTrack& track, te::AudioTrack* destination)
{
    if (destination == nullptr)
    {
        if (track.getOutput().getDestinationTrack() != nullptr || ! track.getOutput().usesDefaultAudioOut())
            track.getOutput().setOutputToDefaultDevice (false);

        return true;
    }

    if (destination == &track || destination->getOutput().feedsInto (&track))
        return false;

    if (track.getOutput().getDestinationTrack() != destination)
        track.getOutput().setOutputToTrack (destination);

    return track.getOutput().getDestinationTrack() == destination;
}

juce::String getOutputName (te::AudioTrack& track)
{
    if (auto dest = track.getOutput().getDestinationTrack())
        return dest->getName();

    return "Master";
}

juce::Array<te::AudioTrack*> getSources (te::AudioTrack& group)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : te::getAudioTracks (group.edit))
        if (t->getOutput().getDestinationTrack() == &group)
            list.add (t);

    return list;
}

te::AudioTrack* getDefaultOutput (te::Edit& edit, NewType type)
{
    if (type == NewType::audioMono || type == NewType::fx)
        return VocalSession::findTrack (edit, R::bus);

    return nullptr;
}

//==============================================================================
// Envois
//==============================================================================
juce::Array<te::AudioTrack*> getFxTracks (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : te::getAudioTracks (edit))
        if (getFxBus (*t) >= 0)
            list.add (t);

    return list;
}

int getFreeFxBus (te::Edit& edit)
{
    std::set<int> used;

    for (auto t : te::getAudioTracks (edit))
    {
        for (auto p : t->pluginList)
        {
            if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (p))
                used.insert (ret->busNumber.get());
            else if (auto send = dynamic_cast<te::AuxSendPlugin*> (p))
                used.insert (send->getBusNumber());
        }
    }

    for (int bus = 0; bus < numAuxBuses; ++bus)
        if (used.count (bus) == 0)
            return bus;

    return -1;
}

bool canSend (te::AudioTrack& t)
{
    return getFxBus (t) < 0;
}

float getSendDb (te::AudioTrack& t, int bus)
{
    if (auto send = VocalSession::getSend (t, bus))
        return send->getGainDb();

    return -100.0f;
}

void setSendDb (te::AudioTrack& t, int bus, float db)
{
    if (! canSend (t) || bus < 0)
        return;

    if (auto send = VocalSession::getSend (t, bus))
    {
        send->setGainDb (db);
        return;
    }

    auto plugin = t.edit.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});

    if (auto send = dynamic_cast<te::AuxSendPlugin*> (plugin.get()))
    {
        send->busNumber = bus;
        send->setGainDb (db);

        // Après le volume de la piste (envoi post-fader, comme dans Cubase)
        const int volumeIndex = t.pluginList.indexOf (t.getVolumePlugin());
        t.pluginList.insertPlugin (plugin, volumeIndex >= 0 ? volumeIndex + 1 : -1, nullptr);
    }
}

juce::Array<te::AudioTrack*> getSendingTracks (te::Edit& edit, int bus)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : te::getAudioTracks (edit))
        if (auto send = VocalSession::getSend (*t, bus))
            if (send->getGainDb() > -99.0f)
                list.add (t);

    return list;
}

//==============================================================================
// Ajouter
//==============================================================================
InsertPlace getInsertPlace (te::Edit& edit, te::Track* selected)
{
    InsertPlace place;

    if (selected != nullptr && ! isShownTrack (*selected))
        selected = nullptr;

    if (auto folder = dynamic_cast<te::FolderTrack*> (selected))
    {
        place.parent = folder;
        auto children = getChildren (edit, folder);
        place.after = children.isEmpty() ? nullptr : children.getLast();
        return place;
    }

    if (selected != nullptr)
    {
        place.parent = selected->getParentFolderTrack();
        place.after = selected;
        return place;
    }

    auto top = getTopLevelTracks (edit);
    place.after = top.isEmpty() ? nullptr : top.getLast();
    return place;
}

juce::String describeInsertPlace (te::Edit& edit, te::Track* selected)
{
    auto place = getInsertPlace (edit, selected);

    if (dynamic_cast<te::FolderTrack*> (selected) != nullptr)
        return "dans le dossier « "_fr + selected->getName() + " »"_fr;

    if (place.after != nullptr && place.after == selected)
        return "sous la piste « "_fr + selected->getName() + " »"_fr
                 + (place.parent != nullptr ? " (dans le dossier « "_fr + place.parent->getName() + " »)"_fr : juce::String());

    return "à la fin de la liste des pistes"_fr;
}

static void setupFxTrack (te::AudioTrack& t, int bus, const juce::String& effectType, const juce::String& name)
{
    auto& edit = t.edit;

    if (auto ret = edit.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}))
    {
        if (auto r = dynamic_cast<te::AuxReturnPlugin*> (ret.get()))
            r->busNumber = bus;

        t.pluginList.insertPlugin (ret, 0, nullptr);
    }

    edit.setAuxBusName (bus, name);

    if (effectType.isEmpty())
        return;

    if (auto fx = edit.getPluginCache().createNewPlugin (effectType, {}))
    {
        // Réglages de départ, comme les retours Reverb et Delay de la session voix : 100 % d'effet
        if (auto rv = dynamic_cast<te::ReverbPlugin*> (fx.get()))
        {
            rv->setRoomSize (0.62f);
            rv->setDamp (0.45f);
            rv->setWidth (1.0f);
            rv->setDry (0.0f);
            rv->setWet (0.34f);
        }
        else if (auto d = dynamic_cast<te::DelayPlugin*> (fx.get()))
        {
            d->mixValue = 1.0f;
            d->feedbackValue = -9.0f;
            d->lengthMs = juce::jlimit (20, 2000, juce::roundToInt (60000.0 / juce::jmax (30.0, EditHelpers::getBpm (edit)) * 0.75));
        }

        t.pluginList.insertPlugin (fx, 1, nullptr);
    }
}

juce::Array<te::Track*> addTracks (te::Edit& edit, const NewTracks& o, te::Track* selected)
{
    juce::Array<te::Track*> created;
    const int count = juce::jlimit (1, 1000, o.count);
    auto place = getInsertPlace (edit, selected);
    const auto base = o.name.trim().isNotEmpty() ? o.name.trim() : getDefaultName (o.type);
    const int existing = te::getAudioTracks (edit).size() + getFolders (edit).size();

    edit.getUndoManager().beginNewTransaction (count > 1 ? "Ajouter des pistes" : "Ajouter une piste");

    te::Track* after = place.after;

    for (int i = 0; i < count; ++i)
    {
        const auto name = count > 1 ? base + " " + juce::String (i + 1) : base;
        const te::TrackInsertPoint insertPoint (place.parent, after);
        te::Track* track = nullptr;

        if (o.type == NewType::folder)
        {
            if (auto folder = edit.insertNewFolderTrack (insertPoint, nullptr, false))
                track = folder.get();
        }
        else
        {
            int bus = -1;

            if (o.type == NewType::fx && (bus = getFreeFxBus (edit)) < 0)
                break;   // plus de bus d'effet libre (32 au total)

            auto at = edit.insertNewAudioTrack (insertPoint, nullptr, true);

            if (at == nullptr)
                break;

            track = at.get();
            at->setName (name);

            switch (o.type)
            {
                case NewType::audioMono:
                case NewType::audioStereo:
                {
                    const bool stereo = o.type == NewType::audioStereo;
                    VocalSession::setRole (*at, stereo ? R::other : R::voice);
                    EditHelpers::setStereoTrack (*at, stereo);

                    if (o.inputName != "-")
                    {
                        te::InputDeviceInstance* input = nullptr;

                        if (o.inputName.isNotEmpty())
                        {
                            for (auto in : EditHelpers::getWaveInputs (edit))
                                if (EditHelpers::getInputName (in) == o.inputName)
                                    input = in;
                        }
                        else
                        {
                            input = EditHelpers::getDefaultInputFor (*at);
                        }

                        if (input != nullptr)
                            EditHelpers::setTrackInput (*at, input);
                    }

                    break;
                }

                case NewType::group:
                    VocalSession::setRole (*at, R::group);
                    break;

                case NewType::fx:
                    VocalSession::setRole (*at, R::fx);
                    setupFxTrack (*at, bus, o.effectType, name);
                    break;

                case NewType::folder:
                    break;
            }

            // Sortie : le Master, le groupe choisi, ou la sortie conseillée
            te::AudioTrack* dest = nullptr;

            if (! o.outputToMaster)
                dest = o.outputTrack.isValid() ? te::findAudioTrackForID (edit, o.outputTrack)
                                               : getDefaultOutput (edit, o.type);

            setOutput (*at, dest);
        }

        if (track == nullptr)
            break;

        track->setName (name);

        if (o.colour.getAlpha() != 0)
            track->setColour (o.colour);
        else if (o.type == NewType::group)
            track->setColour (VocalSession::getRoleColour (R::group));
        else if (o.type == NewType::fx)
            track->setColour (VocalSession::getRoleColour (R::fx));
        else
            track->setColour (Theme::trackColour (existing + i));

        created.add (track);
        after = track;
    }

    if (place.parent != nullptr && isCollapsed (*place.parent))
        setCollapsed (*place.parent, false);

    return created;
}

//==============================================================================
// Modifier
//==============================================================================
void rename (te::Track& t, const juce::String& name)
{
    if (name.trim().isEmpty() || name.trim() == t.getName())
        return;

    t.edit.getUndoManager().beginNewTransaction ("Renommer la piste");
    t.setName (name.trim());

    // Une piste d'effet : son bus porte son nom
    if (auto at = dynamic_cast<te::AudioTrack*> (&t))
        if (const int bus = getFxBus (*at); bus >= 0)
            t.edit.setAuxBusName (bus, name.trim());
}

void setColour (te::Track& t, juce::Colour c)
{
    t.edit.getUndoManager().beginNewTransaction ("Couleur de la piste");
    t.setColour (c);
}

juce::Colour getColour (te::Track& t)
{
    auto c = t.getColour();

    if (c.getAlpha() != 0)
        return c;

    if (auto at = dynamic_cast<te::AudioTrack*> (&t))
        return EditHelpers::getTrackColour (*at);

    return Theme::trackColour (0);
}

te::Track* duplicate (te::Track& t)
{
    auto& edit = t.edit;
    edit.getUndoManager().beginNewTransaction ("Dupliquer la piste");

    // Les pistes audio d'origine (la piste, ou tout le contenu du dossier) et leurs sorties
    juce::Array<te::AudioTrack*> originals;

    if (auto at = dynamic_cast<te::AudioTrack*> (&t))
        originals.add (at);

    for (auto sub : t.getAllAudioSubTracks (true))
        originals.add (sub);

    juce::Array<te::AudioTrack*> destinations;

    for (auto at : originals)
        destinations.add (at->getOutput().getDestinationTrack());

    auto copy = edit.copyTrack (&t, te::TrackInsertPoint (t.getParentFolderTrack(), &t));

    if (copy == nullptr)
        return nullptr;

    copy->setName (t.getName() + " (copie)");

    // Mêmes sorties que les pistes d'origine (le moteur les retrouvait par numéro, qui vient de changer)
    juce::Array<te::AudioTrack*> copies;

    if (auto at = dynamic_cast<te::AudioTrack*> (copy.get()))
        copies.add (at);

    for (auto sub : copy->getAllAudioSubTracks (true))
        copies.add (sub);

    for (int i = 0; i < copies.size() && i < destinations.size(); ++i)
        setOutput (*copies[i], destinations[i]);

    // Une piste d'effet dupliquée reçoit son propre bus (sinon elle doublerait l'effet de l'originale)
    for (auto c : copies)
    {
        if (getFxBus (*c) < 0)
            continue;

        if (const int bus = getFreeFxBus (edit); bus >= 0)
        {
            for (auto p : c->pluginList)
                if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (p))
                    ret->busNumber = bus;

            edit.setAuxBusName (bus, c->getName());
        }
    }

    return copy.get();
}

juce::String describeContent (te::Track& t)
{
    juce::StringArray parts;

    if (auto folder = dynamic_cast<te::FolderTrack*> (&t))
    {
        const int n = folder->getAllSubTracks (true).size();

        if (n > 0)
            parts.add (n > 1 ? juce::String (n) + " pistes dedans (elles seront supprimées aussi)"_fr
                             : juce::String ("1 piste dedans (elle sera supprimée aussi)"_fr));
    }

    int clips = 0;

    if (auto at = dynamic_cast<te::AudioTrack*> (&t))
        clips += at->getClips().size();

    for (auto sub : t.getAllAudioSubTracks (true))
        clips += sub->getClips().size();

    if (clips > 0)
        parts.add (clips > 1 ? juce::String (clips) + " clips" : juce::String ("1 clip"));

    if (auto at = dynamic_cast<te::AudioTrack*> (&t))
    {
        if (const int n = getSources (*at).size(); n > 0)
            parts.add (juce::String (n) + (n > 1 ? " pistes y envoient leur son (elles iront vers « "_fr : " piste y envoie son son (elle ira vers « "_fr)
                         + getOutputName (*at) + " »)"_fr);

        if (const int bus = getFxBus (*at); bus >= 0)
            if (const int n = getSendingTracks (t.edit, bus).size(); n > 0)
                parts.add (juce::String (n) + (n > 1 ? " pistes y envoient un peu de leur son (ces envois seront retirés)"_fr
                                                     : " piste y envoie un peu de son son (cet envoi sera retiré)"_fr));
    }

    return parts.joinIntoString (", ");
}

int deleteTracks (te::Edit& edit, const juce::Array<te::Track*>& requested)
{
    // Les pistes du haut seulement : un dossier part avec son contenu
    juce::Array<te::Track*> toDelete;

    for (auto t : requested)
    {
        if (t == nullptr || ! isShownTrack (*t))
            continue;

        bool insideAnother = false;

        for (auto p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
            if (requested.contains (p))
                insideAnother = true;

        if (! insideAnother)
            toDelete.addIfNotAlreadyThere (t);
    }

    if (toDelete.isEmpty())
        return 0;

    juce::Array<te::Track*> gone;

    for (auto t : toDelete)
    {
        gone.add (t);

        for (auto sub : t->getAllSubTracks (true))
            gone.add (sub);
    }

    auto isGone = [&gone] (te::Track* t) { return t != nullptr && gone.contains (t); };

    edit.getUndoManager().beginNewTransaction (toDelete.size() > 1 ? "Supprimer des pistes" : "Supprimer la piste");

    // 1. Les pistes qui envoyaient leur son dans un groupe qui part : elles vont là où allait le groupe
    for (auto at : te::getAudioTracks (edit))
    {
        if (isGone (at))
            continue;

        auto dest = at->getOutput().getDestinationTrack();

        if (dest == nullptr || ! isGone (dest))
            continue;

        while (dest != nullptr && isGone (dest))
            dest = dest->getOutput().getDestinationTrack();

        setOutput (*at, dest);
    }

    // 2. Les pistes d'effet qui partent : les envois vers leur bus sont retirés des autres pistes
    for (auto t : gone)
    {
        auto at = dynamic_cast<te::AudioTrack*> (t);
        const int bus = at != nullptr ? getFxBus (*at) : -1;

        if (bus < 0)
            continue;

        bool anotherReturn = false;

        for (auto other : getFxTracks (edit))
            if (! isGone (other) && getFxBus (*other) == bus)
                anotherReturn = true;

        if (anotherReturn)
            continue;

        for (auto other : te::getAudioTracks (edit))
            if (! isGone (other))
                if (auto send = VocalSession::getSend (*other, bus))
                    send->deleteFromParent();
    }

    // 3. On supprime (le moteur débranche aussi les entrées des pistes supprimées)
    for (auto t : toDelete)
        edit.deleteTrack (t);

    return toDelete.size();
}

//==============================================================================
// Réorganiser
//==============================================================================
bool moveTrack (te::Track& t, te::FolderTrack* newParent, te::Track* before)
{
    auto& edit = t.edit;
    auto* um = &edit.getUndoManager();

    if (newParent != nullptr && ! canGoInto (t, *newParent))
        return false;

    if (before == &t)
        return false;

    if (before != nullptr && before->getParentFolderTrack() != newParent)
        return false;

    auto state = t.state;
    auto oldParentTree = state.getParent();
    auto newParentTree = newParent != nullptr ? newParent->state : edit.state;

    if (! oldParentTree.isValid())
        return false;

    // Le dernier frère (pour « à la fin ») : la dernière piste du dossier, sans compter celle qu'on déplace
    auto lastSibling = [&]() -> te::Track*
    {
        auto siblings = getChildren (edit, newParent);
        siblings.removeFirstMatchingValue (&t);
        return siblings.isEmpty() ? nullptr : siblings.getLast();
    };

    if (oldParentTree == newParentTree)
    {
        const int current = newParentTree.indexOf (state);
        int target;

        if (before != nullptr)
        {
            target = newParentTree.indexOf (before->state);

            if (current < target)
                --target;
        }
        else if (auto last = lastSibling())
        {
            target = newParentTree.indexOf (last->state) + 1;

            if (current < target)
                --target;
        }
        else
        {
            return false;
        }

        if (target == current || target < 0)
            return false;

        newParentTree.moveChild (current, target, um);
        return true;
    }

    // Vers un autre dossier (ou hors du dossier) : la piste est retirée puis remise au bon endroit
    juce::ReferenceCountedObjectPtr<te::Track> keepAlive (&t);
    oldParentTree.removeChild (state, um);

    int target = -1;

    if (before != nullptr)
        target = newParentTree.indexOf (before->state);
    else if (auto last = lastSibling())
        target = newParentTree.indexOf (last->state) + 1;

    newParentTree.addChild (state, target, um);

    if (newParent != nullptr && isCollapsed (*newParent))
        setCollapsed (*newParent, false);

    return true;
}

static int indexAmongSiblings (te::Track& t, juce::Array<te::Track*>& siblings)
{
    siblings = getChildren (t.edit, t.getParentFolderTrack());
    return siblings.indexOf (&t);
}

bool canMoveUp (te::Track& t)
{
    juce::Array<te::Track*> siblings;
    return indexAmongSiblings (t, siblings) > 0;
}

bool canMoveDown (te::Track& t)
{
    juce::Array<te::Track*> siblings;
    const int i = indexAmongSiblings (t, siblings);
    return i >= 0 && i < siblings.size() - 1;
}

bool moveUp (te::Track& t)
{
    juce::Array<te::Track*> siblings;
    const int i = indexAmongSiblings (t, siblings);

    if (i <= 0)
        return false;

    t.edit.getUndoManager().beginNewTransaction ("Monter la piste");
    return moveTrack (t, t.getParentFolderTrack(), siblings[i - 1]);
}

bool moveDown (te::Track& t)
{
    juce::Array<te::Track*> siblings;
    const int i = indexAmongSiblings (t, siblings);

    if (i < 0 || i >= siblings.size() - 1)
        return false;

    t.edit.getUndoManager().beginNewTransaction ("Descendre la piste");
    return moveTrack (t, t.getParentFolderTrack(), i + 2 < siblings.size() ? siblings[i + 2] : nullptr);
}

} // namespace Tracks
