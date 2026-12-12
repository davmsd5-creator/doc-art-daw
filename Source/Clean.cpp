#include "Clean.h"
#include "ClipEdit.h"
#include "Tuning.h"

namespace Clean
{

static float percentile (std::vector<float> v, float p)
{
    if (v.empty())
        return -100.0f;

    const auto k = (size_t) juce::jlimit (0, (int) v.size() - 1, (int) std::floor (p * (float) (v.size() - 1)));
    std::nth_element (v.begin(), v.begin() + (long) k, v.end());
    return v[k];
}

//==============================================================================
std::vector<Breath> findBreathsInFile (const juce::File& file, double offset, double length)
{
    std::vector<Breath> result;
    const auto a = Tuning::analyseFile (file, offset, length);

    if (! a.ok || a.frames.empty())
        return result;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr)
        return result;

    const double sr = reader->sampleRate;
    const double readStart = a.offset - 0.03;
    const auto s0 = (juce::int64) std::floor (readStart * sr);
    const int num = (int) std::ceil ((a.length + 0.06) * sr);
    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader->numChannels), num);
    buffer.clear();

    const auto from = juce::jmax ((juce::int64) 0, s0), to = juce::jmin (reader->lengthInSamples, s0 + num);

    if (to > from)
        reader->read (&buffer, (int) (from - s0), (int) (to - from), from, true, true);

    std::vector<float> mono ((size_t) num, 0.0f);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < num; ++i)
            mono[(size_t) i] += buffer.getSample (ch, i) / (float) buffer.getNumChannels();

    // Toutes les 10 ms : le niveau, et la forme du son (centre de gravité, largeur, part des aigus)
    const int numFrames = (int) a.frames.size();
    const int hop = juce::jmax (1, juce::roundToInt (Tuning::frameSeconds * sr));
    const int order = sr > 60000.0 ? 11 : 10;
    const int size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), spectrum ((size_t) size * 2);

    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

    auto binOf = [size, sr] (double hz) { return juce::jlimit (1, size / 2 - 1, (int) std::round (hz * size / sr)); };
    const int b300 = binOf (300.0), b5k = binOf (5000.0), b10k = binOf (10000.0), b12k = binOf (12000.0);

    std::vector<float> levelDb ((size_t) numFrames), centroid ((size_t) numFrames), flatness ((size_t) numFrames), highShare ((size_t) numFrames);
    std::vector<float> voicedLevels, allLevels;

    for (int k = 0; k < numFrames; ++k)
    {
        const int centre = (int) std::round ((a.frames[(size_t) k].time - (double) s0 / sr) * sr);
        double sumSq = 0.0;
        int count = 0;

        for (int i = centre - hop; i < centre + hop; ++i)
        {
            if (i >= 0 && i < num)
            {
                sumSq += (double) mono[(size_t) i] * mono[(size_t) i];
                ++count;
            }
        }

        const float rms = (float) std::sqrt (sumSq / juce::jmax (1, count));
        levelDb[(size_t) k] = juce::Decibels::gainToDecibels (rms, -120.0f);
        allLevels.push_back (levelDb[(size_t) k]);

        if (a.frames[(size_t) k].midi >= 0.0f)
            voicedLevels.push_back (levelDb[(size_t) k]);

        std::fill (spectrum.begin(), spectrum.end(), 0.0f);

        for (int i = 0; i < size; ++i)
        {
            const int s = centre - size / 2 + i;

            if (s >= 0 && s < num)
                spectrum[(size_t) i] = mono[(size_t) s] * window[(size_t) i];
        }

        fft.performFrequencyOnlyForwardTransform (spectrum.data(), true);
        double total = 0.0, weighted = 0.0, high = 0.0, logSum = 0.0, flatSum = 0.0;
        int flatCount = 0;

        for (int bin = b300; bin <= b12k; ++bin)
        {
            const double p = (double) spectrum[(size_t) bin] * spectrum[(size_t) bin];
            total += p;
            weighted += p * bin * sr / size;

            if (bin >= b5k)
                high += p;

            if (bin <= b10k)
            {
                logSum += std::log (p + 1.0e-12);
                flatSum += p;
                ++flatCount;
            }
        }

        centroid[(size_t) k] = total > 0.0 ? (float) (weighted / total) : 0.0f;
        highShare[(size_t) k] = total > 0.0 ? (float) (high / total) : 0.0f;
        flatness[(size_t) k] = flatSum > 0.0 ? (float) (std::exp (logSum / flatCount) / (flatSum / flatCount + 1.0e-12)) : 0.0f;
    }

    // Sans voix chantée, pas de respiration à chercher
    if (voicedLevels.size() < 10)
        return result;

    const float voiceLevel = percentile (voicedLevels, 0.5f);
    const float floorLevel = percentile (allLevels, 0.05f);
    const float minLevel = juce::jmax (floorLevel + 8.0f, voiceLevel - 40.0f), maxLevel = voiceLevel - 4.0f;

    auto voiced = [&a] (int k) { return a.frames[(size_t) k].midi >= 0.0f; };
    auto candidate = [&] (int k)
    {
        return ! voiced (k) && levelDb[(size_t) k] > minLevel && levelDb[(size_t) k] < maxLevel
                && flatness[(size_t) k] > 0.02f && centroid[(size_t) k] >= 400.0f && centroid[(size_t) k] <= 5000.0f
                && highShare[(size_t) k] < 0.5f;
    };

    int k = 0;

    while (k < numFrames)
    {
        if (! candidate (k))
        {
            ++k;
            continue;
        }

        // Un passage : des mesures « souffle », avec au plus 3 mesures d'écart entre elles
        int last = k, voicedInside = 0, j = k + 1, gap = 0;

        while (j < numFrames)
        {
            if (candidate (j))
            {
                last = j;
                gap = 0;
            }
            else
            {
                if (++gap > 3)
                    break;

                if (voiced (j))
                    ++voicedInside;
            }

            ++j;
        }

        const int frames = last - k + 1;
        const double duration = frames * Tuning::frameSeconds;

        if (duration >= 0.12 && duration <= 1.5 && voicedInside * 10 <= frames)
        {
            Breath b;
            b.start = a.frames[(size_t) k].time - 0.005;
            b.end = a.frames[(size_t) last].time + 0.005;

            // Jamais sur une note : on garde 12 ms de marge avec la voix chantée
            for (int p = k - 1; p >= 0 && p >= k - 30; --p)
                if (voiced (p)) { b.start = juce::jmax (b.start, a.frames[(size_t) p].time + 0.012); break; }

            for (int n = last + 1; n < numFrames && n <= last + 30; ++n)
                if (voiced (n)) { b.end = juce::jmin (b.end, a.frames[(size_t) n].time - 0.012); break; }

            for (int i = k; i <= last; ++i)
                b.levelDb = juce::jmax (b.levelDb, levelDb[(size_t) i]);

            b.start = juce::jmax (b.start, a.offset);
            b.end = juce::jmin (b.end, a.offset + a.length);

            if (b.end - b.start >= 0.08)
                result.push_back (b);
        }

        k = last + 1;
    }

    return result;
}

std::vector<Breath> findBreaths (te::WaveAudioClip& clip)
{
    const auto pos = clip.getPosition();
    const double speed = juce::jmax (0.01, clip.getSpeedRatio());
    const double offset = pos.getOffset().inSeconds() * speed;
    auto breaths = findBreathsInFile (clip.getSourceFileReference().getFile(), offset, pos.getLength().inSeconds() * speed);

    for (auto& b : breaths)
    {
        b.start = pos.getStart().inSeconds() + (b.start - offset) / speed;
        b.end = pos.getStart().inSeconds() + (b.end - offset) / speed;
    }

    return breaths;
}

//==============================================================================
BreathResult reduceBreaths (te::Edit& edit, const juce::Array<te::WaveAudioClip*>& clips, float gainDb)
{
    BreathResult r;
    const bool remove = gainDb <= removeGainDb;
    edit.getUndoManager().beginNewTransaction (remove ? "Enlever les respirations" : "Baisser les respirations");
    constexpr double fade = 0.005;

    for (auto* original : clips)
    {
        if (original == nullptr || ! ClipEdit::isEditable (*original) || original->getParent() == nullptr)
            continue;

        const auto breaths = findBreaths (*original);
        r.found += (int) breaths.size();
        te::Clip::Ptr current (original);

        for (auto& b : breaths)
        {
            if (current == nullptr)
                break;

            // Le morceau qui contient la respiration : on coupe avant, puis après
            te::Clip::Ptr breathClip = current;
            te::Clip::Ptr before;

            if (b.start > current->getPosition().getStart().inSeconds() + 0.002)
            {
                auto rights = ClipEdit::split ({ current.get() }, te::TimePosition::fromSeconds (b.start));

                if (rights.isEmpty())
                    continue;

                before = current;
                breathClip = rights.getFirst();
            }

            te::Clip::Ptr after;

            if (b.end < breathClip->getPosition().getEnd().inSeconds() - 0.002)
            {
                auto rights = ClipEdit::split ({ breathClip.get() }, te::TimePosition::fromSeconds (b.end));

                if (! rights.isEmpty())
                    after = rights.getFirst();
            }

            // La respiration : baissée, avec des fondus courts (et les voisins aussi, pour éviter les clics)
            ClipEdit::setGainDb (*breathClip, remove ? removeGainDb : juce::jmax (removeGainDb, ClipEdit::getGainDb (*breathClip) + gainDb));
            breathClip->setName ("respiration");
            ClipEdit::setFadeIn (*breathClip, fade);
            ClipEdit::setFadeOut (*breathClip, fade);

            if (before != nullptr)
                ClipEdit::setFadeOut (*before, juce::jmax (fade, ClipEdit::getFadeOut (*before)));

            if (after != nullptr)
                ClipEdit::setFadeIn (*after, juce::jmax (fade, ClipEdit::getFadeIn (*after)));

            r.breathClips.add (breathClip.get());
            current = after;
        }
    }

    if (r.found == 0)
        r.message = "Aucune respiration trouvée dans "_fr + (clips.size() > 1 ? "ces clips." : "ce clip.");
    else
        r.message = juce::String (r.found) + (r.found > 1 ? " respirations " : " respiration ")
                    + (remove ? (r.found > 1 ? "enlevées"_fr : "enlevée"_fr)
                              : ((r.found > 1 ? "baissées de "_fr : "baissée de "_fr) + juce::String (juce::roundToInt (-gainDb)) + " dB"))
                    + (r.found > 1 ? ". Elles sont choisies : leur volume se règle comme celui d'un clip. Cmd+Z pour revenir."_fr
                                   : ". Elle est choisie : son volume se règle comme celui d'un clip. Cmd+Z pour revenir."_fr);

    return r;
}

} // namespace Clean
