#pragma once

#include "Tracks.h"

//==============================================================================
/** La console (V1, étape 6), côté projet : effets en insert, envois, volume, panoramique, entrées.

    Ordre des effets d'une piste (comme dans Cubase) :
      [retour d'effet (pistes d'effet)]  inserts 1 à 8  [volume / panoramique]  [envois post-fader]  [vumètre]
    Un envoi pré-fader est placé avant le volume. */
namespace Mixer
{
    inline constexpr int numInsertSlots = 8;

    /** Un effet ajouté par l'utilisateur (pas le volume, le vumètre, un envoi ou un retour d'effet). */
    inline bool isInsert (te::Plugin& p)
    {
        return dynamic_cast<te::VolumeAndPanPlugin*> (&p) == nullptr
            && dynamic_cast<te::LevelMeterPlugin*> (&p) == nullptr
            && dynamic_cast<te::AuxSendPlugin*> (&p) == nullptr
            && dynamic_cast<te::AuxReturnPlugin*> (&p) == nullptr;
    }

    inline juce::Array<te::Plugin*> getInserts (te::PluginList& list)
    {
        juce::Array<te::Plugin*> out;

        for (auto p : list)
            if (isInsert (*p))
                out.add (p);

        return out;
    }

    /** Place un effet dans la case `slot` (0 = la première) : après le retour d'effet, avant le volume. */
    inline void insertAt (te::PluginList& list, te::Plugin::Ptr plugin, int slot)
    {
        if (plugin == nullptr)
            return;

        auto inserts = getInserts (list);
        int index = 0;

        if (slot < inserts.size())
        {
            index = list.indexOf (inserts[juce::jmax (0, slot)]);
        }
        else if (! inserts.isEmpty())
        {
            index = list.indexOf (inserts.getLast()) + 1;
        }
        else
        {
            bool afterReturn = false;

            for (int i = 0; i < list.size(); ++i)
            {
                if (dynamic_cast<te::AuxReturnPlugin*> (list[i]) != nullptr)
                {
                    index = i + 1;
                    afterReturn = true;
                }
            }

            if (! afterReturn)
            {
                index = list.size();

                for (int i = 0; i < list.size(); ++i)
                {
                    if (dynamic_cast<te::VolumeAndPanPlugin*> (list[i]) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr
                         || dynamic_cast<te::AuxSendPlugin*> (list[i]) != nullptr)
                    {
                        index = i;
                        break;
                    }
                }
            }
        }

        list.insertPlugin (plugin, juce::jmax (0, index), nullptr);
    }

    /** Monte (-1) ou descend (+1) un effet parmi les inserts. */
    inline bool moveInsert (te::Plugin& p, int delta)
    {
        auto list = p.getOwnerList();

        if (list == nullptr)
            return false;

        auto inserts = getInserts (*list);
        const int i = inserts.indexOf (&p), j = i + delta;

        if (i < 0 || ! juce::isPositiveAndBelow (j, inserts.size()))
            return false;

        auto parent = p.state.getParent();
        parent.moveChild (parent.indexOf (p.state), parent.indexOf (inserts[j]->state), &p.edit.getUndoManager());
        return true;
    }

    inline void removeInsert (te::Plugin& p)
    {
        p.deleteFromParent();
    }

    /** Remplace un effet par un autre, à la même place. */
    inline void replaceInsert (te::Plugin& old, te::Plugin::Ptr replacement)
    {
        auto list = old.getOwnerList();

        if (list == nullptr || replacement == nullptr)
            return;

        const int slot = getInserts (*list).indexOf (&old);
        old.deleteFromParent();
        insertAt (*list, replacement, slot);
    }

    //==============================================================================
    // Envois
    /** Envoi pré-fader (avant le volume de la piste) ou post-fader (après). */
    inline bool isSendPreFader (te::AudioTrack& t, te::AuxSendPlugin& s)
    {
        return t.pluginList.indexOf (&s) < t.pluginList.indexOf (t.getVolumePlugin());
    }

    inline void setSendPreFader (te::AudioTrack& t, te::AuxSendPlugin& s, bool pre)
    {
        auto vol = t.getVolumePlugin();

        if (vol == nullptr || isSendPreFader (t, s) == pre)
            return;

        // moveChild enlève l'envoi puis le remet à l'indice du volume : juste avant lui s'il était après,
        // juste après lui s'il était avant (le volume recule alors d'un cran)
        auto parent = s.state.getParent();
        parent.moveChild (parent.indexOf (s.state), parent.indexOf (vol->state), &t.edit.getUndoManager());
    }

    //==============================================================================
    // Volume et panoramique
    inline te::VolumeAndPanPlugin* getVolumePlugin (te::Track& t)
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (&t))
            return at->getVolumePlugin();

        return nullptr;
    }

    inline float faderPositionToDb (float pos)      { return pos <= 0.0f ? -100.0f : te::volumeFaderPositionToDB (pos); }
    inline float dbToFaderPosition (float db)       { return db <= -99.0f ? 0.0f : te::decibelsToVolumeFaderPosition (db); }

    inline juce::String formatDb (float db)
    {
        if (db <= -99.0f)
            return "-inf";

        if (std::abs (db) < 0.05f)
            return "0.0";

        return (db > 0.0f ? "+" : "") + juce::String (db, 1);
    }

    inline juce::String formatPan (float pan)
    {
        const int v = juce::roundToInt (pan * 100.0f);
        return v == 0 ? juce::String ("C") : (v < 0 ? "G " + juce::String (-v) : "D " + juce::String (v));
    }

    //==============================================================================
    // Entrées de la carte son
    inline std::vector<int> getDeviceChannels (te::InputDeviceInstance* in)
    {
        std::vector<int> channels;

        if (in != nullptr)
            if (auto wip = dynamic_cast<te::WaveInputDevice*> (&in->getInputDevice()))
                for (auto& ch : wip->getChannels())
                    if (ch.indexInDevice >= 0)
                        channels.push_back (ch.indexInDevice);

        return channels;
    }

    /** Les pistes qui enregistrent depuis cette entrée. */
    inline juce::Array<te::AudioTrack*> getTracksOnInput (te::Edit& edit, te::InputDeviceInstance* in)
    {
        juce::Array<te::AudioTrack*> list;

        for (auto t : te::getAudioTracks (edit))
            if (EditHelpers::getTrackInput (*t) == in)
                list.add (t);

        return list;
    }

    /** Les pistes de la console, dans l'ordre de la fenêtre projet (sans les dossiers). */
    inline juce::Array<te::AudioTrack*> getStripTracks (te::Edit& edit)
    {
        juce::Array<te::AudioTrack*> list;

        for (auto& item : Tracks::getTracksInOrder (edit, false))
            if (auto at = dynamic_cast<te::AudioTrack*> (item.track))
                list.add (at);

        return list;
    }

    /** Le nom de la sortie de la carte son (ex. « Sortie 1 + 2 »). */
    inline juce::String getOutputDeviceName (te::Edit& edit)
    {
        if (auto out = edit.engine.getDeviceManager().getDefaultWaveOutDevice())
            return out->getAliasOrName();

        return "Aucune sortie";
    }
}
