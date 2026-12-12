// =============================================================================
//  Test automatique de la V5, étape 2 : proposer un mix des voix
//  Des voix de test sur la doublure, deux pistes de backs, les chœurs et les
//  ad-libs (avec du bruit de fond). « Proposer un mix des voix » : chaque
//  volume tombe sur sa cible (lead 2 dB sous le beat, doublure 6 dB sous le
//  lead...), les backs sont écartés à gauche et à droite, les envois et les
//  effets suivent le rôle, le nettoyage arrive où il y a du bruit. Annuler.
// =============================================================================

#include "SelfTestKit.h"
#include "Mixer.h"

using namespace SelfTestKit;

namespace
{
    using Role = VocalSession::Role;

    struct MixTestState
    {
        juce::Array<te::EditItemID> added;
        std::vector<std::pair<te::EditItemID, float>> oldVolumes;
    };

    /** Une voix de test : 0,5 s de silence (ou de bruit), 2 s de note à ce niveau, 0,5 s de silence. */
    bool writeVoiceAt (const juce::File& f, float rmsDb, float noiseDb, double hz)
    {
        constexpr double sr = 44100.0;
        const int total = (int) (3.0 * sr), s0 = (int) (0.5 * sr), n = (int) (2.0 * sr);
        juce::AudioBuffer<float> b (1, total);
        juce::Random random (99);
        const float noiseAmp = noiseDb > -110.0f ? juce::Decibels::decibelsToGain (noiseDb) * std::sqrt (3.0f) : 0.0f;

        for (int i = 0; i < total; ++i)
            b.setSample (0, i, noiseAmp * (random.nextFloat() * 2.0f - 1.0f));

        // Une note riche : RMS de (1, 0,4, 0,2) = 0,77 fois l'amplitude
        const float amp = juce::Decibels::decibelsToGain (rmsDb) / 0.7746f;

        for (int i = 0; i < n; ++i)
        {
            const double ph = juce::MathConstants<double>::twoPi * hz * i / sr;
            const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) (0.01 * sr));
            b.addSample (0, s0 + i, amp * env * (float) (std::sin (ph) + 0.4 * std::sin (2.0 * ph) + 0.2 * std::sin (3.0 * ph)) / 1.0f);
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    const AutoMix::TrackPlan* planFor (const AutoMix::Plan& p, te::AudioTrack* t)
    {
        for (auto& tp : p.tracks)
            if (tp.track == t)
                return &tp;

        return nullptr;
    }

    template <typename PluginType>
    PluginType* insertOf (te::AudioTrack* t)
    {
        if (t != nullptr)
            for (auto p : Mixer::getInserts (t->pluginList))
                if (auto typed = dynamic_cast<PluginType*> (p))
                    return typed;

        return nullptr;
    }
}

void SelfTestKit::addMixTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<MixTestState>();

    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();

        auto put = [&] (te::AudioTrack* t, const juce::String& name, float rmsDb, float noiseDb, double hz)
        {
            if (t == nullptr)
                return;

            auto f = folder.getChildFile ("Mix " + name + ".wav");
            writeVoiceAt (f, rmsDb, noiseDb, hz);

            for (auto c : t->getClips())
                c->removeFromParent();

            if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
                Lanes::placeNewClip (*t, *c);
        };

        auto* lead = VocalSession::findTrack (edit, Role::lead);
        auto* dbl = VocalSession::findTrack (edit, Role::doubleVoice);
        auto* backs = VocalSession::findTrack (edit, Role::backs);
        auto* choirs = VocalSession::findTrack (edit, Role::choirs);
        auto* adlibs = VocalSession::findTrack (edit, Role::adlibs);
        auto* backs2 = backs != nullptr ? VocalSession::addTrackBelow (*backs, "Backs 2", Role::backs) : nullptr;

        if (backs2 != nullptr)
            st->added.add (backs2->itemID);

        for (auto* t : { lead, dbl, backs, backs2, choirs, adlibs })
            if (t != nullptr)
                st->oldVolumes.push_back ({ t->itemID, t->getVolumePlugin()->getVolumeDb() });

        put (lead, "lead", -18.0f, -120.0f, 220.0);
        put (dbl, "double", -24.0f, -120.0f, 220.0);
        put (backs, "backs", -20.0f, -120.0f, 277.0);
        put (backs2, "backs 2", -21.0f, -120.0f, 330.0);
        put (choirs, "choeurs", -26.0f, -120.0f, 440.0);
        put (adlibs, "adlibs", -16.0f, -45.0f, 523.0);

        const float beatDb = AutoMix::measureTrackLevel (*VocalSession::findTrack (edit, Role::beat));
        float floor = -120.0f;
        const float adlibLevel = AutoMix::measureTrackLevel (*adlibs, &floor);
        check (std::abs (AutoMix::measureTrackLevel (*lead) + 18.0f) < 0.6f && std::abs (adlibLevel + 16.0f) < 0.6f && std::abs (floor + 45.0f) < 2.0f,
               "V5, étape 2 : le niveau des voix est mesuré quand elles chantent (lead "_fr + juce::String (AutoMix::measureTrackLevel (*lead), 1)
                 + " dB, ad-libs " + juce::String (adlibLevel, 1) + " dB avec un bruit de fond à "_fr + juce::String (floor, 1) + " dB)");

        sp->getCommandManager().invokeDirectly (CommandIDs::proposeMix, false);
        const auto& plan = sp->getLastMixPlan();
        check (plan.ok && plan.tracks.size() >= 6 && std::abs (plan.beatDb - beatDb) < 0.01f,
               "Projet > Proposer un mix des voix : "_fr + juce::String ((int) plan.tracks.size()) + " voix réglées, le beat à "_fr
                 + juce::String (beatDb, 1) + " dB sert de référence"_fr);

        auto levelAfter = [] (te::AudioTrack* t, const AutoMix::TrackPlan* tp) { return tp != nullptr ? tp->measuredDb + t->getVolumePlugin()->getVolumeDb() : -100.0f; };
        const auto* lp = planFor (plan, lead);
        const auto* dp = planFor (plan, dbl);
        const float leadLevel = levelAfter (lead, lp), dblLevel = levelAfter (dbl, dp);

        check (lp != nullptr && std::abs (leadLevel - (beatDb - 2.0f)) < 0.3f,
               "Le lead tombe 2 dB sous le beat ("_fr + juce::String (leadLevel, 1) + " dB, volume " + juce::String (lead->getVolumePlugin()->getVolumeDb(), 1) + " dB)");
        check (dp != nullptr && std::abs (dblLevel - (leadLevel - 6.0f)) < 0.3f && std::abs (dbl->getVolumePlugin()->getPan()) < 0.01f,
               "La doublure 6 dB sous le lead, au centre (une seule doublure)"_fr);

        const auto* bp = planFor (plan, backs);
        const auto* b2 = planFor (plan, backs2);
        check (bp != nullptr && b2 != nullptr && std::abs (backs->getVolumePlugin()->getPan() + 0.45f) < 0.01f && std::abs (backs2->getVolumePlugin()->getPan() - 0.45f) < 0.01f
                 && std::abs (levelAfter (backs, bp) - (leadLevel - 8.0f)) < 0.3f,
               "Les deux pistes de backs : 8 dB sous le lead, une à gauche, l'autre à droite (45 %)"_fr);

        check (std::abs (Tracks::getSendDb (*choirs, 0) + 10.0f) < 0.1f && std::abs (choirs->getVolumePlugin()->getPan() + 0.8f) < 0.01f,
               "Les chœurs : plus de reverb (-10 dB) et très écartés"_fr);
        check (std::abs (Tracks::getSendDb (*adlibs, 1) + 14.0f) < 0.1f && insertOf<DenoisePlugin> (adlibs) != nullptr
                 && std::abs (insertOf<DenoisePlugin> (adlibs)->reduction->getCurrentValue() - 14.0f) < 0.01f,
               "Les ad-libs : plus de delay (-14 dB), et DOC ART Nettoyage « Moyen » car leur bruit de fond s'entend"_fr);
        check (insertOf<DenoisePlugin> (lead) == nullptr, "Pas de nettoyage sur le lead, qui n'a pas de bruit de fond"_fr);

        auto* voice = insertOf<VoiceChainPlugin> (lead);
        const bool slow = EditHelpers::getBpm (edit) < 95.0;
        check (voice != nullptr && std::abs (voice->lowCut->getCurrentValue() - (slow ? 85.0f : 100.0f)) < 0.5f,
               "Le lead reçoit DOC ART Voix « "_fr + (slow ? juce::String ("Lead douce") : juce::String ("Lead afro")) + " » (tempo "_fr
                 + juce::String (EditHelpers::getBpm (edit), 0) + " BPM)");
        check (plan.describe().contains (lead->getName()) && plan.describe().contains ("sous le beat"),
               "Chaque choix est expliqué dans le message du mix"_fr);

        {
            AutoMix::ProposalPanel panel (plan, {}, {});
            check (panel.getNumRows() == (int) plan.tracks.size() && saveSnapshot (panel, outDir.getChildFile ("capture-mix.png")),
                   "La fenêtre « Proposer un mix des voix » : une ligne par voix (capture-mix.png)"_fr);
        }

        // Annuler : tout revient
        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        bool back = insertOf<VoiceChainPlugin> (lead) == nullptr || voice == nullptr;

        for (auto& [id, db] : st->oldVolumes)
            if (auto t = te::findAudioTrackForID (edit, id))
                back = back && std::abs (t->getVolumePlugin()->getVolumeDb() - db) < 0.01f;

        check (back, "Annuler : les volumes et les effets d'avant reviennent (une seule action)"_fr);

        // Nettoyage : la piste de backs ajoutée, et les clips de test
        edit.getUndoManager().beginNewTransaction ("Nettoyage du test");

        for (auto* t : { dbl, backs, choirs, adlibs })
            if (t != nullptr)
                for (auto c : t->getClips())
                    c->removeFromParent();

        for (auto id : st->added)
            if (auto t = te::findAudioTrackForID (edit, id))
                Tracks::deleteTracks (edit, { t });

        next();
    });
}
