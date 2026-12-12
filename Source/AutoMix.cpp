#include "AutoMix.h"
#include "ClipEdit.h"
#include "Mixer.h"

namespace AutoMix
{

using Role = VocalSession::Role;

static float percentile (std::vector<float> v, float p)
{
    if (v.empty())
        return -120.0f;

    const auto k = (size_t) juce::jlimit (0, (int) v.size() - 1, (int) std::floor (p * (float) (v.size() - 1)));
    std::nth_element (v.begin(), v.begin() + (long) k, v.end());
    return v[k];
}

juce::String dbText (float db)
{
    return (db > 0.05f ? "+" : "") + juce::String (db, 1).replaceCharacter ('.', ',') + " dB";
}

//==============================================================================
float measureTrackLevel (te::AudioTrack& track, float* noiseFloorDb)
{
    std::vector<float> blocks;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    for (auto c : track.getClips())
    {
        auto wc = dynamic_cast<te::WaveAudioClip*> (c);

        if (wc == nullptr || wc->isMuted())
            continue;

        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wc->getSourceFileReference().getFile()));

        if (reader == nullptr)
            continue;

        const double sr = reader->sampleRate;
        const auto pos = wc->getPosition();
        const auto s0 = (juce::int64) (pos.getOffset().inSeconds() * sr);
        const auto s1 = juce::jmin (reader->lengthInSamples, s0 + (juce::int64) (pos.getLength().inSeconds() * sr));
        const int blockSize = juce::jmax (64, (int) (0.05 * sr));
        const float clipGainDb = ClipEdit::getGainDb (*wc);
        juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader->numChannels), blockSize);

        for (auto p = s0; p + blockSize <= s1; p += blockSize)
        {
            reader->read (&buffer, 0, blockSize, p, true, true);
            double sum = 0.0;

            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                const float* d = buffer.getReadPointer (ch);

                for (int i = 0; i < blockSize; ++i)
                    sum += (double) d[i] * d[i];
            }

            const double rms = std::sqrt (sum / (blockSize * buffer.getNumChannels()));
            blocks.push_back ((float) (20.0 * std::log10 (rms + 1.0e-9)) + clipGainDb);
        }
    }

    if (noiseFloorDb != nullptr)
        *noiseFloorDb = -120.0f;

    if (blocks.empty())
        return -100.0f;

    // Le niveau quand ça joue : la moyenne (en puissance) des passages à moins de 25 dB du plus fort
    const float loud = percentile (blocks, 0.95f);
    double power = 0.0;
    int count = 0;

    for (auto b : blocks)
    {
        if (b > loud - 25.0f)
        {
            power += std::pow (10.0, b / 10.0);
            ++count;
        }
    }

    const float active = count > 0 ? (float) (10.0 * std::log10 (power / count)) : -100.0f;

    // Le bruit de fond : ce qu'on entend dans les silences (10 % des passages les plus calmes).
    // Seulement s'il y a de vrais silences (15 dB sous la voix), et pas du silence numérique.
    if (noiseFloorDb != nullptr && count > 0)
    {
        const float floor = percentile (blocks, 0.10f);

        if (floor < active - 15.0f && floor > -110.0f)
            *noiseFloorDb = floor;
    }

    return active;
}

//==============================================================================
namespace
{
    struct RoleRule
    {
        float offsetDb, pan, reverbDb, delayDb;
        juce::String why;
    };

    RoleRule ruleFor (Role role)
    {
        switch (role)
        {
            case Role::lead:         return { 0.0f, 0.0f, -18.0f, -22.0f, "devant, au centre" };
            case Role::doubleVoice:  return { -6.0f, 0.6f, -16.0f, -30.0f, "6 dB sous le lead : elle épaissit sans se faire remarquer"_fr };
            case Role::backs:        return { -8.0f, 0.45f, -12.0f, -26.0f, "8 dB sous le lead, écartés : ils remplissent derrière"_fr };
            case Role::choirs:       return { -9.0f, 0.8f, -10.0f, -28.0f, "9 dB sous le lead, très écartés, avec plus de reverb : le chœur en fond"_fr };
            case Role::adlibs:       return { -4.0f, 0.35f, -14.0f, -14.0f, "4 dB sous le lead, avec du delay : les ad-libs répondent au lead"_fr };
            default:                 return { -6.0f, 0.0f, -16.0f, -24.0f, "6 dB sous le lead" };
        }
    }

}

juce::String panText (float pan)
{
    if (std::abs (pan) < 0.01f)
        return "au centre";

    return (pan < 0.0f ? "à gauche ("_fr : "à droite ("_fr) + juce::String (juce::roundToInt (std::abs (pan) * 100.0f)) + " %)";
}

Plan makePlan (te::Edit& edit)
{
    Plan p;
    p.bpm = EditHelpers::getBpm (edit);

    if (auto beat = VocalSession::findTrack (edit, Role::beat))
        p.beatDb = measureTrackLevel (*beat);

    const float leadTarget = p.beatDb > -90.0f ? p.beatDb - 2.0f : -18.0f;

    // Les voix qui ont du son, et combien de chaque rôle (pour écarter à gauche et à droite)
    std::map<int, int> perRole, seen;
    std::vector<std::pair<te::AudioTrack*, float>> voices;
    std::vector<float> floors;

    for (auto t : VocalSession::getVocalTracks (edit))
    {
        float floorDb = -120.0f;
        const float level = measureTrackLevel (*t, &floorDb);

        if (level > -90.0f)
        {
            voices.push_back ({ t, level });
            floors.push_back (floorDb);
            ++perRole[(int) VocalSession::getRole (*t)];
        }
    }

    if (voices.empty())
    {
        p.error = "Aucune voix enregistrée pour l'instant : enregistre ou importe tes voix, puis Projet > Proposer un mix des voix."_fr;
        return p;
    }

    for (size_t i = 0; i < voices.size(); ++i)
    {
        TrackPlan tp;
        tp.track = voices[i].first;
        tp.role = VocalSession::getRole (*tp.track);
        tp.measuredDb = voices[i].second;
        tp.noiseFloorDb = floors[i];

        const auto rule = ruleFor (tp.role);
        tp.targetDb = leadTarget + rule.offsetDb;
        tp.faderDb = juce::jlimit (-24.0f, 12.0f, std::round ((tp.targetDb - tp.measuredDb) * 2.0f) * 0.5f);

        // Un sur deux à gauche, l'autre à droite ; une doublure seule reste au centre, sous le lead
        const int index = seen[(int) tp.role]++;
        const int total = perRole[(int) tp.role];
        tp.pan = (tp.role == Role::doubleVoice && total == 1) ? 0.0f : rule.pan * (index % 2 == 0 ? -1.0f : 1.0f);
        tp.reverbDb = rule.reverbDb;
        tp.delayDb = rule.delayDb;

        switch (tp.role)
        {
            case Role::lead:    tp.voicePreset = p.bpm < 95.0 ? "Lead douce (kizomba, zouk)" : "Lead afro (brillante)"; break;
            case Role::adlibs:  tp.voicePreset = "Ad-libs (présents)"_fr; break;
            case Role::voice:   tp.voicePreset = "Lead douce (kizomba, zouk)"; break;
            default:            tp.voicePreset = "Chœurs (en retrait)"_fr; break;
        }

        // Le bruit compte par rapport à la voix : une fois la voix à son volume, le bruit monte avec elle
        const float noiseBelowVoice = tp.measuredDb - tp.noiseFloorDb;

        if (tp.noiseFloorDb > -110.0f)
        {
            if (noiseBelowVoice < 20.0f)
                tp.cleanerPreset = "Fort (bruit de fond fort)";
            else if (noiseBelowVoice < 35.0f)
                tp.cleanerPreset = "Moyen";
            else if (noiseBelowVoice < 48.0f)
                tp.cleanerPreset = "Léger (garde l'air)"_fr;
        }

        tp.why = rule.why;

        if (tp.role == Role::lead)
            tp.why << (p.beatDb > -90.0f ? ", 2 dB sous le beat : on entend bien les paroles sans écraser le beat"_fr
                                         : ", à -18 dB : il n'y a pas encore de beat"_fr);

        if (tp.role == Role::lead)
            tp.voiceWhy = p.bpm < 95.0 ? "beat lent : une voix douce" : "une voix brillante, devant";

        if (tp.cleanerPreset.isNotEmpty())
            tp.cleanerWhy = "bruit de fond à "_fr + dbText (tp.noiseFloorDb) + " dans les silences, seulement "_fr
                              + juce::String (juce::roundToInt (noiseBelowVoice)) + " dB sous la voix"_fr;

        auto& e = tp.explanation;
        e << "chante à "_fr << dbText (tp.measuredDb) << " ; volume " << dbText (tp.faderDb) << " (" << tp.why << ")";
        e << " ; " << panText (tp.pan) << " ; DOC ART Voix « "_fr << tp.voicePreset << " »"_fr;

        if (tp.voiceWhy.isNotEmpty())
            e << " (" << tp.voiceWhy << ")";

        if (tp.cleanerPreset.isNotEmpty())
            e << " ; DOC ART Nettoyage « "_fr << tp.cleanerPreset << " » ("_fr << tp.cleanerWhy << ")";

        e << " ; Reverb " << dbText (tp.reverbDb) << ", Delay " << dbText (tp.delayDb) << ".";
        p.tracks.push_back (tp);
    }

    p.ok = true;
    return p;
}

juce::String Plan::describe() const
{
    juce::String text;
    text << "Le mix proposé (Cmd+Z pour tout remettre) :\n\n"_fr;
    text << "Beat : " << (beatDb > -90.0f ? dbText (beatDb) + " (la référence)"_fr : juce::String ("pas de beat : les voix sont réglées sur -18 dB"_fr))
         << ", tempo " << juce::String (bpm, 0) << " BPM.\n\n";

    for (auto& tp : tracks)
        text << "- " << tp.track->getName() << " : " << tp.explanation << "\n";

    text << "\nÀ toi d'ajuster ensuite à l'oreille : c'est un point de départ."_fr;
    return text;
}

//==============================================================================
template <typename PluginType>
static PluginType* findInsert (te::AudioTrack& t)
{
    for (auto p : Mixer::getInserts (t.pluginList))
        if (auto typed = dynamic_cast<PluginType*> (p))
            return typed;

    return nullptr;
}

void apply (te::Edit& edit, const Plan& plan)
{
    if (! plan.ok)
        return;

    edit.getUndoManager().beginNewTransaction ("Proposer un mix des voix");

    for (auto& tp : plan.tracks)
    {
        auto& t = *tp.track;

        if (auto vol = t.getVolumePlugin())
        {
            vol->setVolumeDb (tp.faderDb);
            vol->setPan (tp.pan);
        }

        Tracks::setSendDb (t, 0, tp.reverbDb);
        Tracks::setSendDb (t, 1, tp.delayDb);

        // Le nettoyage, en premier
        if (tp.cleanerPreset.isNotEmpty())
        {
            auto* cleaner = findInsert<DenoisePlugin> (t);

            if (cleaner == nullptr && Mixer::getInserts (t.pluginList).size() < Mixer::numInsertSlots)
            {
                auto plugin = edit.getPluginCache().createNewPlugin (DenoisePlugin::xmlTypeName, {});
                Mixer::insertAt (t.pluginList, plugin, 0);
                cleaner = dynamic_cast<DenoisePlugin*> (plugin.get());
            }

            if (cleaner != nullptr)
                for (auto& pr : DenoisePlugin::getPresets())
                    if (pr.name == tp.cleanerPreset)
                        cleaner->applyPreset (pr);
        }

        // La chaîne voix, après les autres effets
        auto* voice = findInsert<VoiceChainPlugin> (t);

        if (voice == nullptr && Mixer::getInserts (t.pluginList).size() < Mixer::numInsertSlots)
        {
            auto plugin = edit.getPluginCache().createNewPlugin (VoiceChainPlugin::xmlTypeName, {});
            Mixer::insertAt (t.pluginList, plugin, Mixer::getInserts (t.pluginList).size());
            voice = dynamic_cast<VoiceChainPlugin*> (plugin.get());
        }

        if (voice != nullptr)
            for (auto& pr : VoiceChainPlugin::getPresets())
                if (pr.name == tp.voicePreset)
                    voice->applyPreset (pr);
    }
}

//==============================================================================
// La fenêtre « Proposer un mix des voix »
//==============================================================================
namespace
{
    constexpr int cardGap = 6;

    int heightOf (const TrackPlan& tp)
    {
        return (tp.cleanerPreset.isNotEmpty() ? 128 : 108) + cardGap;
    }

    int chip (juce::Graphics& g, const juce::String& text, int x, int y, juce::Colour fill, juce::Colour ink)
    {
        const auto font = Theme::font (12.5f, true);
        const int w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, text)) + 16;
        g.setColour (fill);
        g.fillRoundedRectangle ((float) x, (float) y, (float) w, 20.0f, 4.0f);
        g.setColour (ink);
        g.setFont (font);
        g.drawText (text, x, y, w, 20, juce::Justification::centred, false);
        return x + w + 6;
    }
}

ProposalPanel::ProposalPanel (const Plan& p, std::function<void()> apply, std::function<void()> cancel)
    : plan (p), onApply (std::move (apply)), onCancel (std::move (cancel))
{
    int total = 0;

    for (auto& tp : plan.tracks)
        total += heightOf (tp);

    rows.setSize (800, juce::jmax (1, total));
    viewport.setViewedComponent (&rows, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (10);
    addAndMakeVisible (viewport);

    auto style = [this] (juce::TextButton& b, const juce::String& text, bool primary)
    {
        b.setButtonText (text);
        b.setColour (juce::TextButton::buttonColourId, primary ? Theme::gold : Theme::surface3);
        b.setColour (juce::TextButton::textColourOffId, primary ? juce::Colours::black : Theme::text);
        addAndMakeVisible (b);
    };

    style (applyButton, "Appliquer ce mix", true);
    style (cancelButton, "Annuler", false);
    applyButton.onClick = [this] { if (onApply) onApply(); };
    cancelButton.onClick = [this] { if (onCancel) onCancel(); };
    applyButton.addShortcut (juce::KeyPress (juce::KeyPress::returnKey));

    setSize (880, juce::jlimit (360, 720, 150 + total));
}

void ProposalPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);

    g.setColour (Theme::text);
    g.setFont (Theme::font (18.0f, true));
    g.drawText ("Le mix proposé pour tes voix"_fr, 20, 14, getWidth() - 40, 24, juce::Justification::centredLeft, false);

    juce::String line1 = plan.beatDb > -90.0f ? "Le beat joue à "_fr + dbText (plan.beatDb) + " : c'est la référence, chaque voix est réglée par rapport à lui."_fr
                                              : juce::String ("Pas encore de beat : les voix sont réglées pour chanter vers -18 dB."_fr);
    line1 << "  Tempo " << juce::String (plan.bpm, 0) << " BPM.";

    g.setColour (Theme::textDim);
    g.setFont (Theme::font (13.0f));
    g.drawText (line1, 20, 42, getWidth() - 40, 18, juce::Justification::centredLeft, true);
    g.drawText ("Rien ne change avant « Appliquer ce mix ». Ensuite, Cmd+Z remet tout comme avant (une seule action)."_fr,
                20, 60, getWidth() - 40, 18, juce::Justification::centredLeft, true);

    g.setColour (Theme::textFaint);
    g.setFont (Theme::font (12.5f));
    g.drawText ("C'est un point de départ : ajuste ensuite à l'oreille, piste par piste."_fr,
                20, getHeight() - 44, getWidth() - 360, 28, juce::Justification::centredLeft, true);
}

void ProposalPanel::resized()
{
    viewport.setBounds (12, 88, getWidth() - 24, getHeight() - 88 - 60);
    rows.setSize (viewport.getMaximumVisibleWidth(), rows.getHeight());
    cancelButton.setBounds (getWidth() - 320, getHeight() - 46, 120, 32);
    applyButton.setBounds (getWidth() - 190, getHeight() - 46, 170, 32);
}

void ProposalPanel::Rows::paint (juce::Graphics& g)
{
    int y = 0;

    for (auto& tp : plan.tracks)
    {
        const int h = heightOf (tp) - cardGap;
        const auto card = juce::Rectangle<int> (0, y, getWidth(), h);
        const auto roleColour = VocalSession::getRoleColour (tp.role);

        g.setColour (Theme::surface2);
        g.fillRoundedRectangle (card.toFloat(), 6.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 6.0f, 1.0f);
        g.setColour (tp.track != nullptr && tp.track->getColour().getAlpha() > 0 ? tp.track->getColour() : roleColour);
        g.fillRoundedRectangle ((float) card.getX() + 6.0f, (float) y + 10.0f, 4.0f, (float) h - 20.0f, 2.0f);

        const int x0 = 22;
        const int right = getWidth() - 14;

        // Ligne 1 : le nom, le rôle, et le volume
        const auto name = tp.track != nullptr ? tp.track->getName() : juce::String();
        const auto nameFont = Theme::font (15.0f, true);
        const int nameW = juce::jmin (300, juce::roundToInt (juce::GlyphArrangement::getStringWidth (nameFont, name)) + 2);
        g.setColour (Theme::text);
        g.setFont (nameFont);
        g.drawText (name, x0, y + 10, nameW, 20, juce::Justification::centredLeft, true);
        chip (g, VocalSession::getRoleLabel (tp.role), x0 + nameW + 10, y + 10, roleColour.withAlpha (0.18f), roleColour.brighter (0.3f));

        const auto volume = "volume " + dbText (tp.faderDb);
        const auto volumeFont = Theme::font (13.0f, true);
        const int volumeW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (volumeFont, volume)) + 18;
        g.setColour (Theme::goldDim.withAlpha (0.35f));
        g.fillRoundedRectangle ((float) (right - volumeW), (float) y + 9.0f, (float) volumeW, 22.0f, 4.0f);
        g.setColour (Theme::goldBright);
        g.setFont (volumeFont);
        g.drawText (volume, right - volumeW, y + 9, volumeW, 22, juce::Justification::centred, false);

        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.5f));
        g.drawText ("chante à "_fr + dbText (tp.measuredDb) + juce::String (juce::CharPointer_UTF8 ("  \xe2\x86\x92")),
                    right - volumeW - 190, y + 9, 182, 22, juce::Justification::centredRight, false);

        // Ligne 2 : pourquoi
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (12.5f));
        g.drawFittedText (juce::String (juce::CharPointer_UTF8 ("Pourquoi : ")) + tp.why + ".", x0, y + 34, right - x0, 18,
                          juce::Justification::centredLeft, 1, 0.9f);

        // Ligne 3 : la place et les envois
        int cx = chip (g, "Place : "_fr + panText (tp.pan), x0, y + 56, Theme::surface3, Theme::text);
        cx = chip (g, "Reverb " + dbText (tp.reverbDb), cx, y + 56, Theme::surface3, Theme::text);
        chip (g, "Delay " + dbText (tp.delayDb), cx, y + 56, Theme::surface3, Theme::text);

        // Lignes 4 et 5 : les effets
        g.setFont (Theme::font (12.5f));
        g.setColour (Theme::text);
        g.drawFittedText ("Effet : DOC ART Voix « "_fr + tp.voicePreset + " »"_fr + (tp.voiceWhy.isNotEmpty() ? " (" + tp.voiceWhy + ")" : juce::String()),
                          x0, y + 82, right - x0, 18, juce::Justification::centredLeft, 1, 0.9f);

        if (tp.cleanerPreset.isNotEmpty())
        {
            g.setColour (Theme::gold);
            g.drawFittedText ("+ DOC ART Nettoyage « "_fr + tp.cleanerPreset + " » : "_fr + tp.cleanerWhy + ".",
                              x0, y + 102, right - x0, 18, juce::Justification::centredLeft, 1, 0.9f);
        }

        y += h + cardGap;
    }
}

} // namespace AutoMix
