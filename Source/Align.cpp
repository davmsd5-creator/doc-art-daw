#include "Align.h"
#include "Psola.h"
#include "Tuning.h"

namespace Align
{

static const juce::Identifier alignSourceID ("docartAlignSource"), alignRefID ("docartAlignRef"), alignStrengthID ("docartAlignStrength");

//==============================================================================
juce::String canAlign (te::Clip& c)
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (&c);

    if (wc == nullptr)
        return "Seuls les clips audio peuvent être alignés."_fr;

    if (wc->getAutoTempo() || wc->getWarpTime() || std::abs (wc->getSpeedRatio() - 1.0) > 1.0e-6)
        return "Ce clip suit le tempo du projet ou change de vitesse : il ne peut pas être aligné."_fr;

    if (wc->isLooping())
        return "Ce clip joue en boucle : enlève la boucle (clic droit sur le clip) pour l'aligner."_fr;

    if (wc->getIsReversed())
        return "Ce clip est joué à l'envers : il ne peut pas être aligné."_fr;

    if (Tuning::isTuned (c))
        return "Ce clip est accordé : aligne d'abord, puis accorde. Clic droit > Revenir à la prise d'origine pour enlever l'accordage."_fr;

    if (! c.getSourceFileReference().getFile().existsAsFile())
        return "Le fichier audio de ce clip est introuvable."_fr;

    if (c.getPosition().getLength().inSeconds() < 0.2)
        return "Ce clip est trop court pour être aligné."_fr;

    return {};
}

bool isAligned (const te::Clip& c)
{
    return c.state.hasProperty (alignSourceID);
}

juce::String getReferenceName (const te::Clip& c)
{
    return c.state.getProperty (alignRefID).toString();
}

static bool hasSoundDuring (te::AudioTrack& t, te::TimeRange range)
{
    for (auto c : t.getClips())
        if (auto wc = dynamic_cast<te::WaveAudioClip*> (c))
            if (! wc->isMuted() && wc->getPosition().time.overlaps (range))
                return true;

    return false;
}

juce::Array<te::AudioTrack*> getReferenceTracks (te::Clip& clip)
{
    juce::Array<te::AudioTrack*> result;
    const auto range = clip.getPosition().time;
    auto* lead = VocalSession::findTrack (clip.edit, VocalSession::Role::lead);

    for (auto t : te::getAudioTracks (clip.edit))
        if (t != clip.getTrack() && hasSoundDuring (*t, range))
            result.add (t);

    if (lead != nullptr && result.contains (lead))
        result.move (result.indexOf (lead), 0);

    return result;
}

float getStrength()
{
    if (auto s = AppSettings::get())
        return juce::jlimit (10, 100, s->getInt ("alignStrength", 100)) * 0.01f;

    return 1.0f;
}

void setStrength (float strength)
{
    if (auto s = AppSettings::get())
        s->setInt ("alignStrength", juce::jlimit (10, 100, juce::roundToInt (strength * 100.0f)));
}

//==============================================================================
// Le son, en mono, au rythme voulu
//==============================================================================
static std::vector<float> readMono (const juce::File& file, double startSeconds, double lengthSeconds, double rate)
{
    std::vector<float> out ((size_t) juce::jmax (0, juce::roundToInt (lengthSeconds * rate)), 0.0f);
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr || out.empty())
        return out;

    const double srcRate = reader->sampleRate;
    const auto srcStart = (juce::int64) std::floor (startSeconds * srcRate);
    const int srcLength = juce::roundToInt (lengthSeconds * srcRate) + 2;
    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader->numChannels), srcLength);
    buffer.clear();

    // Ce qui tombe avant le début ou après la fin du fichier reste du silence
    const auto readFrom = juce::jmax ((juce::int64) 0, srcStart);
    const auto readTo = juce::jmin (reader->lengthInSamples, srcStart + srcLength);

    if (readTo > readFrom)
        reader->read (&buffer, (int) (readFrom - srcStart), (int) (readTo - readFrom), readFrom, true, true);

    std::vector<float> mono ((size_t) srcLength, 0.0f);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int i = 0; i < srcLength; ++i)
            mono[(size_t) i] += buffer.getSample (ch, i) / (float) buffer.getNumChannels();

    if (std::abs (srcRate - rate) < 0.5)
    {
        for (size_t i = 0; i < out.size(); ++i)
            out[i] = mono[juce::jmin (i, mono.size() - 1)];

        return out;
    }

    const double step = srcRate / rate;

    for (size_t i = 0; i < out.size(); ++i)
    {
        const double p = (double) i * step;
        const auto k = (size_t) p;
        const float fr = (float) (p - (double) k);
        const float a = mono[juce::jmin (k, mono.size() - 1)], b = mono[juce::jmin (k + 1, mono.size() - 1)];
        out[i] = a + (b - a) * fr;
    }

    return out;
}

/** Ce que joue la piste de référence entre `editStart` et `editStart + length` (ses clips actifs, mélangés). */
static std::vector<float> readReference (te::AudioTrack& track, double editStart, double length, double rate)
{
    std::vector<float> out ((size_t) juce::jmax (0, juce::roundToInt (length * rate)), 0.0f);

    for (auto c : track.getClips())
    {
        auto wc = dynamic_cast<te::WaveAudioClip*> (c);

        if (wc == nullptr || wc->isMuted())
            continue;

        const auto p = wc->getPosition();
        const double cs = p.getStart().inSeconds(), ce = p.getEnd().inSeconds();
        const double o0 = juce::jmax (cs, editStart), o1 = juce::jmin (ce, editStart + length);

        if (o1 <= o0)
            continue;

        const double speed = juce::jmax (0.01, wc->getSpeedRatio());
        const double fileStart = p.getOffset().inSeconds() * speed + (o0 - cs) * speed;
        const auto part = readMono (wc->getSourceFileReference().getFile(), fileStart, o1 - o0, rate);
        const int at = juce::roundToInt ((o0 - editStart) * rate);

        for (size_t i = 0; i < part.size(); ++i)
        {
            const auto k = (size_t) at + i;

            if (k < out.size())
                out[k] += part[i];
        }
    }

    return out;
}

//==============================================================================
// La comparaison : 20 bandes de fréquences toutes les 10 ms, puis le meilleur chemin
//==============================================================================
namespace
{
    constexpr int numBands = 20;

    struct Features
    {
        std::vector<float> shape, energy;
        int numFrames = 0;
        float maxEnergy = -10.0f;
    };

    Features computeFeatures (const std::vector<float>& x, double sr)
    {
        Features f;
        const int hop = juce::jmax (1, juce::roundToInt (frameSeconds * sr));
        const int order = sr > 60000.0 ? 11 : 10;
        const int size = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);

        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

        // Les limites des bandes : de 100 Hz à 8 kHz, espacées comme l'oreille
        std::array<int, numBands + 1> edges {};

        for (int b = 0; b <= numBands; ++b)
        {
            const double hz = 100.0 * std::pow (80.0, (double) b / numBands);
            edges[(size_t) b] = juce::jlimit (1, size / 2, (int) std::round (hz * size / sr));
        }

        f.numFrames = (int) ((x.size() + (size_t) hop - 1) / (size_t) hop);
        f.shape.assign ((size_t) f.numFrames * numBands, 0.0f);
        f.energy.assign ((size_t) f.numFrames, -10.0f);

        for (int k = 0; k < f.numFrames; ++k)
        {
            const int start = k * hop - size / 2;
            std::fill (buffer.begin(), buffer.end(), 0.0f);

            for (int i = 0; i < size; ++i)
            {
                const int s = start + i;

                if (s >= 0 && s < (int) x.size())
                    buffer[(size_t) i] = x[(size_t) s] * window[(size_t) i];
            }

            fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
            std::array<float, numBands> logs {};
            double total = 0.0;
            float mean = 0.0f;

            for (int b = 0; b < numBands; ++b)
            {
                double e = 0.0;

                for (int bin = edges[(size_t) b]; bin < juce::jmax (edges[(size_t) b] + 1, edges[(size_t) b + 1]); ++bin)
                    e += (double) buffer[(size_t) bin] * buffer[(size_t) bin];

                total += e;
                logs[(size_t) b] = (float) std::log10 (e + 1.0e-10);
                mean += logs[(size_t) b] / numBands;
            }

            for (int b = 0; b < numBands; ++b)
                f.shape[(size_t) k * numBands + (size_t) b] = logs[(size_t) b] - mean;

            f.energy[(size_t) k] = (float) std::log10 (total + 1.0e-10);
            f.maxEnergy = juce::jmax (f.maxEnergy, f.energy[(size_t) k]);
        }

        return f;
    }
}

std::vector<float> computeWarp (const std::vector<float>& reference, const std::vector<float>& target, double sr)
{
    const auto fr = computeFeatures (reference, sr), ft = computeFeatures (target, sr);
    const int n = juce::jmin (fr.numFrames, ft.numFrames);
    std::vector<float> jmap ((size_t) juce::jmax (0, n), 0.0f);

    if (n <= 1)
        return jmap;

    const int w = juce::roundToInt (maxShiftSeconds / frameSeconds);
    const int width = 2 * w + 1;

    // Silence : plus de 45 dB sous le plus fort de chaque son
    auto silentR = [&fr] (int i) { return fr.energy[(size_t) i] < fr.maxEnergy - 4.5f; };
    auto silentT = [&ft] (int j) { return ft.energy[(size_t) j] < ft.maxEnergy - 4.5f; };

    auto dist = [&] (int i, int j)
    {
        if (silentR (i) && silentT (j))
            return 0.0f;

        float d = 0.0f;

        for (int b = 0; b < numBands; ++b)
            d += std::abs (fr.shape[(size_t) i * numBands + (size_t) b] - ft.shape[(size_t) j * numBands + (size_t) b]);

        d /= (float) numBands;
        d += 0.5f * std::abs ((fr.energy[(size_t) i] - fr.maxEnergy) - (ft.energy[(size_t) j] - ft.maxEnergy));
        return d;
    };

    constexpr float infinity = std::numeric_limits<float>::max() * 0.25f;
    constexpr float penalty = 0.05f;      // un léger avantage pour avancer ensemble (rien à corriger dans le silence)
    std::vector<float> cost ((size_t) n * (size_t) width, infinity);
    auto inBand = [w] (int i, int j) { return std::abs (i - j) <= w; };
    auto at = [&cost, width, w] (int i, int j) -> float& { return cost[(size_t) i * (size_t) width + (size_t) (j - i + w)]; };

    for (int i = 0; i < n; ++i)
    {
        for (int j = juce::jmax (0, i - w); j <= juce::jmin (n - 1, i + w); ++j)
        {
            const float d = dist (i, j);

            if (i == 0 && j == 0)
            {
                at (i, j) = d;
                continue;
            }

            float best = infinity;

            if (i > 0 && j > 0)
                best = juce::jmin (best, at (i - 1, j - 1));

            if (i > 0 && inBand (i - 1, j))
                best = juce::jmin (best, at (i - 1, j) + penalty);

            if (j > 0 && inBand (i, j - 1))
                best = juce::jmin (best, at (i, j - 1) + penalty);

            at (i, j) = d + best;
        }
    }

    // Le chemin, de la fin au début
    std::vector<double> sum ((size_t) n, 0.0);
    std::vector<int> count ((size_t) n, 0);
    int i = n - 1, j = n - 1;

    for (;;)
    {
        sum[(size_t) i] += j;
        ++count[(size_t) i];

        if (i == 0 && j == 0)
            break;

        float best = infinity;
        int bi = i, bj = j;

        if (i > 0 && j > 0 && at (i - 1, j - 1) <= best)
        {
            best = at (i - 1, j - 1);
            bi = i - 1;
            bj = j - 1;
        }

        if (i > 0 && inBand (i - 1, j) && at (i - 1, j) + penalty < best)
        {
            best = at (i - 1, j) + penalty;
            bi = i - 1;
            bj = j;
        }

        if (j > 0 && inBand (i, j - 1) && at (i, j - 1) + penalty < best)
        {
            bi = i;
            bj = j - 1;
        }

        if (bi == i && bj == j)
            break;

        i = bi;
        j = bj;
    }

    for (int k = 0; k < n; ++k)
        jmap[(size_t) k] = count[(size_t) k] > 0 ? (float) (sum[(size_t) k] / count[(size_t) k]) : (float) k;

    return jmap;
}

//==============================================================================
// Le rendu : la prise, chaque passage avancé ou reculé (même hauteur, même timbre)
//==============================================================================
static bool renderAligned (const juce::File& raw, double segStartSeconds, double segLengthSeconds,
                           const std::vector<float>& offsetFrames, const juce::File& dest)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (raw));

    if (reader == nullptr)
        return false;

    const double sr = reader->sampleRate;
    const auto total = reader->lengthInSamples;
    const int numChannels = (int) juce::jmax (1u, reader->numChannels);
    const auto s0 = juce::jlimit ((juce::int64) 0, total, (juce::int64) std::round (segStartSeconds * sr));
    const auto s1 = juce::jlimit (s0, total, s0 + (juce::int64) std::round (segLengthSeconds * sr));
    const int len = (int) (s1 - s0);

    dest.deleteFile();
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (dest);

    if (! static_cast<juce::FileOutputStream*> (os.get())->openedOk())
        return false;

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr)
                                              .withNumChannels (numChannels).withBitsPerSample (24));

    if (writer == nullptr)
        return false;

    auto copyRange = [&] (juce::int64 from, juce::int64 to)
    {
        juce::AudioBuffer<float> block (numChannels, 65536);

        for (auto pos = from; pos < to;)
        {
            const int n = (int) juce::jmin ((juce::int64) 65536, to - pos);
            reader->read (&block, 0, n, pos, true, true);

            if (! writer->writeFromAudioSampleBuffer (block, 0, n))
                return false;

            pos += n;
        }

        return true;
    };

    if (! copyRange (0, s0))
        return false;

    if (len > 0)
    {
        juce::AudioBuffer<float> in (numChannels, len), out (numChannels, len);
        reader->read (&in, 0, len, s0, true, true);
        out.makeCopyOf (in);

        // La hauteur de la voix (pour les repères période par période)
        const auto analysis = Tuning::analyseFile (raw, (double) s0 / sr, (double) len / sr);
        std::vector<float> midi;

        for (auto& f : analysis.frames)
            midi.push_back (f.midi);

        const auto period = Psola::periodTrack (midi, Tuning::frameSeconds, (double) s0 / sr - analysis.offset, len, sr);
        const auto lowpassed = Psola::lowpassForMarks (in, sr);
        const int unvoicedStep = juce::roundToInt (0.010 * sr);
        const auto marks = Psola::findMarks (lowpassed, period, 0, len, unvoicedStep);
        const int hop = juce::jmax (1, juce::roundToInt (frameSeconds * sr));
        const int numOffsets = (int) offsetFrames.size();

        auto sourceOf = [&] (double n)
        {
            if (numOffsets == 0)
                return n;

            const double f = n / hop;
            const int k = (int) std::floor (f);
            const double fr = f - k;
            auto off = [&] (int i) { return (double) offsetFrames[(size_t) juce::jlimit (0, numOffsets - 1, i)]; };
            return n + (off (k) + (off (k + 1) - off (k)) * fr) * hop;
        };

        std::vector<Psola::Grain> plan;

        if (! marks.empty())
        {
            double at = marks.front().pos;
            size_t j = 0;

            while (at < (double) len)
            {
                const double src = sourceOf (at);

                while (j + 1 < marks.size() && std::abs ((double) marks[j + 1].pos - src) <= std::abs ((double) marks[j].pos - src))
                    ++j;

                const int spacing = j + 1 < marks.size() ? marks[j + 1].pos - marks[j].pos
                                                         : (j > 0 ? marks[j].pos - marks[j - 1].pos : unvoicedStep);
                const int p = juce::jmax (1, spacing);

                // Là où rien ne bouge (hors de la voix), le grain reprend exactement sa place
                if (! marks[j].voiced && std::abs (src - at) < 0.5)
                    at = (double) marks[j].pos;

                plan.push_back ({ at, marks[j].pos, juce::jlimit (16, 4096, p) });
                at += (double) p;
            }
        }

        Psola::overlapAdd (in, out, plan, 0, len, juce::roundToInt (0.010 * sr));

        if (! writer->writeFromAudioSampleBuffer (out, 0, len))
            return false;
    }

    if (! copyRange (s1, total))
        return false;

    writer.reset();
    return dest.existsAsFile();
}

static juce::File getAudioFolder (te::Edit& edit, const juce::File& fallback)
{
    if (edit.editFileRetriever)
    {
        auto sessionFile = edit.editFileRetriever();

        if (sessionFile != juce::File())
        {
            auto audio = sessionFile.getParentDirectory().getChildFile ("Audio");

            if (audio.isDirectory() || audio.createDirectory())
                return audio;
        }
    }

    return fallback.getParentDirectory();
}

//==============================================================================
Result alignClip (te::WaveAudioClip& clip, te::AudioTrack& reference, float strength)
{
    Result r;

    if (auto reason = canAlign (clip); reason.isNotEmpty())
    {
        r.error = reason;
        return r;
    }

    if (clip.getTrack() == &reference)
    {
        r.error = "Ce clip est sur la piste de référence elle-même."_fr;
        return r;
    }

    auto& edit = clip.edit;
    const auto raw = isAligned (clip) ? te::SourceFileReference::findFileFromString (edit, clip.state.getProperty (alignSourceID).toString())
                                      : clip.getSourceFileReference().getFile();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    double sr = 44100.0, fileLength = 0.0;

    if (std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (raw)); reader != nullptr)
    {
        sr = reader->sampleRate;
        fileLength = (double) reader->lengthInSamples / sr;
    }

    if (fileLength <= 0.0)
    {
        r.error = "Le fichier audio de ce clip est illisible."_fr;
        return r;
    }

    // La partie jouée par le clip, avec de la marge de chaque côté
    const auto pos = clip.getPosition();
    const double clipStart = pos.getStart().inSeconds(), clipLength = pos.getLength().inSeconds(), offset = pos.getOffset().inSeconds();
    const double margin = maxShiftSeconds + 0.05;
    const double s0 = juce::jmax (0.0, offset - margin), s1 = juce::jmin (fileLength, offset + clipLength + margin);
    const double editStart = clipStart + (s0 - offset), length = s1 - s0;

    const auto target = readMono (raw, s0, length, sr);
    const auto ref = readReference (reference, editStart, length, sr);
    double refEnergy = 0.0;

    for (auto v : ref)
        refEnergy += (double) v * v;

    if (refEnergy / juce::jmax ((size_t) 1, ref.size()) < 1.0e-8)
    {
        r.error = "La piste « "_fr + reference.getName() + " » n'a pas de son pendant ce clip."_fr;
        return r;
    }

    // Le chemin trouvé, rendu régulier (jamais en arrière, lissé sur ±40 ms), puis la force choisie
    auto jmap = computeWarp (ref, target, sr);
    const int n = (int) jmap.size();

    for (int i = 1; i < n; ++i)
        jmap[(size_t) i] = juce::jmax (jmap[(size_t) i], jmap[(size_t) i - 1]);

    std::vector<float> offsets ((size_t) n, 0.0f);

    for (int i = 0; i < n; ++i)
        offsets[(size_t) i] = jmap[(size_t) i] - (float) i;

    {
        std::vector<float> smoothed (offsets);

        for (int i = 0; i < n; ++i)
        {
            float s = 0.0f;
            int c = 0;

            for (int k = juce::jmax (0, i - 4); k <= juce::jmin (n - 1, i + 4); ++k)
            {
                s += offsets[(size_t) k];
                ++c;
            }

            smoothed[(size_t) i] = s / (float) c;
        }

        offsets = smoothed;
    }

    strength = juce::jlimit (0.0f, 1.0f, strength);
    const int hop = juce::jmax (1, juce::roundToInt (frameSeconds * sr));
    double sumShift = 0.0;
    int counted = 0;

    for (int i = 0; i < n; ++i)
    {
        offsets[(size_t) i] *= strength;

        // Les décalages corrigés, là où le clip a du son (pour le message)
        const auto at = (size_t) i * (size_t) hop;

        if (at < target.size())
        {
            float level = 0.0f;

            for (size_t k = at; k < juce::jmin (target.size(), at + (size_t) hop); ++k)
                level = juce::jmax (level, std::abs (target[k]));

            if (level > 0.01f)
            {
                const double ms = std::abs (offsets[(size_t) i]) * frameSeconds * 1000.0;
                sumShift += ms;
                r.maxShiftMs = juce::jmax (r.maxShiftMs, ms);
                ++counted;
            }
        }
    }

    r.averageShiftMs = counted > 0 ? sumShift / counted : 0.0;

    // La version alignée, à côté de la prise
    auto folder = getAudioFolder (edit, raw);
    const auto base = raw.getFileNameWithoutExtension() + " - alignée"_fr;
    auto dest = folder.getChildFile (base + ".wav");

    for (int i = 2; dest.exists() && i < 10000; ++i)
        dest = folder.getChildFile (base + " " + juce::String (i) + ".wav");

    if (! renderAligned (raw, s0, length, offsets, dest))
    {
        dest.deleteFile();
        r.error = "Le clip n'a pas pu être aligné (disque plein ou dossier protégé ?)."_fr;
        return r;
    }

    auto* um = &edit.getUndoManager();

    if (! isAligned (clip))
        clip.state.setProperty (alignSourceID, clip.getSourceFileReference().source.get(), um);

    clip.state.setProperty (alignRefID, reference.getName(), um);
    clip.state.setProperty (alignStrengthID, (double) strength, um);
    clip.getSourceFileReference().setToFile (dest, te::SourceFileReference::PathStyle::alwaysRelative, false);

    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        Lanes::tidyTrack (*t);

    r.ok = true;
    return r;
}

juce::String alignClips (const juce::Array<te::WaveAudioClip*>& clips, te::AudioTrack& reference, float strength)
{
    if (clips.isEmpty())
        return "Choisis d'abord les clips à aligner (doublures, chœurs...), sur une autre piste que « "_fr + reference.getName() + " »."_fr;

    reference.edit.getUndoManager().beginNewTransaction ("Aligner sur « "_fr + reference.getName() + " »"_fr);
    int done = 0;
    double maxShift = 0.0;
    juce::String firstError;

    for (auto* c : clips)
    {
        auto r = alignClip (*c, reference, strength);

        if (r.ok)
        {
            ++done;
            maxShift = juce::jmax (maxShift, r.maxShiftMs);
        }
        else if (firstError.isEmpty())
        {
            firstError = r.error;
        }
    }

    if (done == 0)
        return firstError;

    auto text = juce::String (done) + (done > 1 ? " clips alignés"_fr : " clip aligné"_fr) + " sur « "_fr + reference.getName()
                + " » (décalages corrigés jusqu'à "_fr + juce::String (juce::roundToInt (maxShift)) + " ms, force "
                + juce::String (juce::roundToInt (strength * 100.0f)) + " %). Cmd+Z pour revenir.";

    if (firstError.isNotEmpty())
        text << "  " << firstError;

    return text;
}

bool removeAlignment (te::WaveAudioClip& clip)
{
    if (! isAligned (clip) || Tuning::isTuned (clip))
        return false;

    auto* um = &clip.edit.getUndoManager();
    clip.getSourceFileReference().source = clip.state.getProperty (alignSourceID).toString();
    clip.state.removeProperty (alignSourceID, um);
    clip.state.removeProperty (alignRefID, um);
    clip.state.removeProperty (alignStrengthID, um);

    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        Lanes::tidyTrack (*t);

    return true;
}

} // namespace Align
