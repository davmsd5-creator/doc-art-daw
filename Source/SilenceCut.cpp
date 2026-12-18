#include "SilenceCut.h"
#include "EngineSetup.h"

namespace SilenceCut
{
//==============================================================================
Settings loadSettings()
{
    Settings s;

    if (auto a = AppSettings::get())
    {
        s.thresholdDb  = (float) juce::jlimit (-80, -10, a->getInt ("silenceThresholdDb", (int) s.thresholdDb));
        s.marginBefore = juce::jlimit (0, 1000, a->getInt ("silenceMarginBeforeMs", (int) (s.marginBefore * 1000.0))) * 0.001;
        s.marginAfter  = juce::jlimit (0, 2000, a->getInt ("silenceMarginAfterMs", (int) (s.marginAfter * 1000.0))) * 0.001;
        s.minSilence   = juce::jlimit (50, 5000, a->getInt ("silenceMinimumMs", (int) (s.minSilence * 1000.0))) * 0.001;
        s.fadeSeconds  = juce::jlimit (0, 100, a->getInt ("silenceFadeMs", (int) (s.fadeSeconds * 1000.0))) * 0.001;
    }

    return s;
}

void saveSettings (const Settings& s)
{
    if (auto a = AppSettings::get())
    {
        a->setInt ("silenceThresholdDb", juce::roundToInt (s.thresholdDb));
        a->setInt ("silenceMarginBeforeMs", juce::roundToInt (s.marginBefore * 1000.0));
        a->setInt ("silenceMarginAfterMs", juce::roundToInt (s.marginAfter * 1000.0));
        a->setInt ("silenceMinimumMs", juce::roundToInt (s.minSilence * 1000.0));
        a->setInt ("silenceFadeMs", juce::roundToInt (s.fadeSeconds * 1000.0));
    }
}

bool isProposedAfterRecording()
{
    if (auto a = AppSettings::get())
        return a->getBool ("silenceProposeAfterRecording", true);

    return true;
}

void setProposedAfterRecording (bool shouldPropose)
{
    if (auto a = AppSettings::get())
        a->setBool ("silenceProposeAfterRecording", shouldPropose);
}

//==============================================================================
Envelope measure (const juce::File& file, double startSeconds, double lengthSeconds)
{
    Envelope env;
    env.start = juce::jmax (0.0, startSeconds);

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0 || lengthSeconds <= 0.0)
        return env;

    const double sr = reader->sampleRate;
    const int hopSamples = juce::jmax (1, juce::roundToInt (Settings::hop * sr));
    const auto first = (juce::int64) std::llround (env.start * sr);
    const auto total = juce::jmin ((juce::int64) std::llround (lengthSeconds * sr), reader->lengthInSamples - first);

    if (total <= 0)
        return env;

    const int numChannels = (int) juce::jmax (1u, reader->numChannels);
    const int hopsPerBlock = 512;
    juce::AudioBuffer<float> buffer (numChannels, hopSamples * hopsPerBlock);

    for (juce::int64 done = 0; done < total;)
    {
        const int num = (int) juce::jmin ((juce::int64) buffer.getNumSamples(), total - done);
        buffer.clear();
        reader->read (&buffer, 0, num, first + done, true, true);

        for (int h = 0; h * hopSamples < num; ++h)
        {
            const int s0 = h * hopSamples;
            const int n = juce::jmin (hopSamples, num - s0);
            double loudest = 0.0;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                double sum = 0.0;
                auto* d = buffer.getReadPointer (ch, s0);

                for (int i = 0; i < n; ++i)
                    sum += (double) d[i] * d[i];

                loudest = juce::jmax (loudest, sum / juce::jmax (1, n));
            }

            env.db.push_back ((float) (loudest > 1.0e-12 ? 10.0 * std::log10 (loudest) : -120.0));
        }

        done += num;
    }

    return env;
}

std::vector<juce::Range<double>> findVoice (const Envelope& env, const Settings& s, double length)
{
    std::vector<juce::Range<double>> voice;
    const double hop = Settings::hop;

    // 1. Chaque passage au-dessus du seuil, avec ses marges
    for (size_t i = 0; i < env.db.size();)
    {
        if (env.db[i] <= s.thresholdDb)
        {
            ++i;
            continue;
        }

        size_t j = i;

        while (j < env.db.size() && env.db[j] > s.thresholdDb)
            ++j;

        const double a = juce::jmax (0.0, (double) i * hop - s.marginBefore);
        const double b = juce::jmin (length, (double) j * hop + s.marginAfter);

        if (b > a)
            voice.push_back ({ a, b });

        i = j;
    }

    // 2. On recolle ce qui se touche, et les vides plus courts que le silence minimum
    std::vector<juce::Range<double>> merged;

    for (auto& r : voice)
    {
        if (! merged.empty() && r.getStart() - merged.back().getEnd() < s.minSilence)
            merged.back() = merged.back().getUnionWith (r);
        else
            merged.push_back (r);
    }

    // 3. Un petit bout de silence au tout début ou à la toute fin reste aussi
    if (! merged.empty())
    {
        if (merged.front().getStart() < s.minSilence)
            merged.front().setStart (0.0);

        if (length - merged.back().getEnd() < s.minSilence)
            merged.back().setEnd (length);
    }

    return merged;
}

//==============================================================================
juce::String Plan::describe() const
{
    if (clips.empty())
        return "Aucun clip audio à analyser."_fr;

    if (numCuts == 0)
        return clipsWithoutVoice == (int) clips.size()
                 ? juce::String ("Aucune voix au-dessus du seuil : rien ne sera coupé. Baisse le seuil."_fr)
                 : juce::String ("Aucun silence assez long à couper avec ces réglages."_fr);

    juce::String text;
    text << numCuts << (numCuts > 1 ? " silences à couper ("_fr : " silence à couper ("_fr)
         << juce::String (cutSeconds, 1).replaceCharacter ('.', ',') << " s au total) dans " << (int) clips.size()
         << ((int) clips.size() > 1 ? " clips" : " clip");

    if (clipsWithoutVoice > 0)
        text << ". " << clipsWithoutVoice << (clipsWithoutVoice > 1 ? " clips sans voix au-dessus du seuil ne seront pas touchés"_fr
                                                                     : " clip sans voix au-dessus du seuil ne sera pas touché"_fr);

    return text + ".";
}

juce::Array<te::Clip*> eligibleClips (const juce::Array<te::Clip*>& clips)
{
    juce::Array<te::Clip*> result;

    for (auto c : clips)
        if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
            if (! Lanes::isCrossfadeClip (*wc) && dynamic_cast<te::AudioTrack*> (wc->getTrack()) != nullptr
                 && wc->getSourceFileReference().getFile().existsAsFile())
                result.addIfNotAlreadyThere (c);

    return result;
}

Analyser::Analyser (te::Edit&, const juce::Array<te::Clip*>& clips)
{
    for (auto c : eligibleClips (clips))
    {
        auto wc = dynamic_cast<te::WaveAudioClip*> (c);
        const auto pos = wc->getPosition();

        Item item;
        item.clip = wc->itemID;
        item.track = wc->getTrack()->itemID;
        item.clipStart = pos.getStart().inSeconds();
        item.speed = juce::jmax (0.01, wc->getSpeedRatio());
        item.fileOffset = pos.getOffset().inSeconds() * item.speed;
        item.length = pos.getLength().inSeconds();
        item.envelope = measure (wc->getSourceFileReference().getFile(), item.fileOffset, item.length * item.speed);
        items.push_back (std::move (item));
    }
}

Plan Analyser::makePlan (const Settings& s) const
{
    Plan plan;

    for (auto& item : items)
    {
        ClipPlan cp;
        cp.clip = item.clip;
        cp.track = item.track;
        const double fileLength = item.length * item.speed;
        auto toEdit = [&item] (double fileTime) { return te::TimePosition::fromSeconds (item.clipStart + fileTime / item.speed); };
        const auto voice = findVoice (item.envelope, s, fileLength);

        if (voice.empty())
        {
            // Rien au-dessus du seuil : on ne touche pas au clip (il n'est jamais effacé en entier)
            cp.noVoice = true;
            cp.keep.push_back ({ toEdit (0.0), toEdit (fileLength) });
            ++plan.clipsWithoutVoice;
            plan.clips.push_back (cp);
            continue;
        }

        double cursor = 0.0;

        for (auto& v : voice)
        {
            if (v.getStart() - cursor >= s.minSilence * 0.999)
                cp.cut.push_back ({ toEdit (cursor), toEdit (v.getStart()) });

            cp.keep.push_back ({ toEdit (v.getStart()), toEdit (v.getEnd()) });
            cursor = v.getEnd();
        }

        if (fileLength - cursor >= s.minSilence * 0.999)
            cp.cut.push_back ({ toEdit (cursor), toEdit (fileLength) });

        for (auto& c : cp.cut)
            plan.cutSeconds += c.getLength().inSeconds();

        plan.numCuts += (int) cp.cut.size();
        plan.clips.push_back (cp);
    }

    return plan;
}

//==============================================================================
/** Remet tout de suite les clips de la piste dans l'ordre (même règle que le moteur), dans l'action en cours.
    Sinon le moteur le fait un peu plus tard, et sur un Mac ce rangement peut devenir une étape d'annulation
    invisible à part : Cmd+Z l'annulait au lieu d'annuler la coupe. */
static void sortTrackItems (te::Track& t)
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

juce::String apply (te::Edit& edit, const Plan& plan, const Settings& s)
{
    if (plan.numCuts == 0)
        return plan.describe();

    edit.getUndoManager().beginNewTransaction ("Couper les silences");
    constexpr double tiny = 1.0e-4;
    int cutsDone = 0;

    for (auto& cp : plan.clips)
    {
        if (cp.cut.empty())
            continue;

        te::Clip::Ptr current (te::findClipForID (edit, cp.clip));

        if (current == nullptr || current->getParent() == nullptr)
            continue;

        juce::Array<te::Clip*> toDelete;
        juce::ReferenceCountedArray<te::Clip> kept;

        for (auto& cut : cp.cut)
        {
            if (current == nullptr)
                break;

            const auto range = current->getEditTimeRange();
            const auto r = range.getIntersectionWith (cut);

            if (r.getLength().inSeconds() <= tiny)
                continue;

            te::Clip::Ptr middle = current;

            if (r.getStart().inSeconds() > range.getStart().inSeconds() + tiny)
            {
                auto rights = ClipEdit::split ({ current.get() }, r.getStart());

                if (rights.isEmpty())
                    continue;

                kept.add (current);
                middle = rights.getFirst();
            }

            te::Clip::Ptr next;

            if (r.getEnd().inSeconds() < range.getEnd().inSeconds() - tiny)
            {
                auto rights = ClipEdit::split ({ middle.get() }, r.getEnd());

                if (! rights.isEmpty())
                    next = rights.getFirst();
            }

            toDelete.add (middle.get());
            current = next;
            ++cutsDone;
        }

        if (current != nullptr)
            kept.add (current);

        Lanes::deleteClips (edit, toDelete);

        // Fondus anti-clic : chaque bord coupé descend (ou monte) en douceur
        for (auto k : kept)
        {
            if (k->getParent() == nullptr)
                continue;

            const auto r = k->getEditTimeRange();
            const double maxFade = r.getLength().inSeconds() / 3.0;

            for (auto& cut : cp.cut)
            {
                if (std::abs (cut.getEnd().inSeconds() - r.getStart().inSeconds()) < 0.001)
                    ClipEdit::setFadeIn (*k, juce::jmin (s.fadeSeconds, maxFade));

                if (std::abs (cut.getStart().inSeconds() - r.getEnd().inSeconds()) < 0.001)
                    ClipEdit::setFadeOut (*k, juce::jmin (s.fadeSeconds, maxFade));
            }
        }
    }

    for (auto& cp : plan.clips)
        if (! cp.cut.empty())
            if (auto t = te::findTrackForID (edit, cp.track))
                sortTrackItems (*t);

    juce::String text;
    text << cutsDone << (cutsDone > 1 ? " silences coupés ("_fr : " silence coupé ("_fr) << juce::String (plan.cutSeconds, 1).replaceCharacter ('.', ',')
         << " s), avec des fondus anti-clic de " << juce::roundToInt (s.fadeSeconds * 1000.0) << " ms. La voix n'est pas touchée. "_fr;
    return text;
}
}
