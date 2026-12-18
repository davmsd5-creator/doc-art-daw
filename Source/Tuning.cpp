#include "Tuning.h"
#include "PitchCorrect.h"
#include "Psola.h"

namespace Tuning
{

static const juce::Identifier originalSourceID ("docartOriginalSource"), tuningNotesID ("docartTuningNotes"),
                              tuningGlideID ("docartTuningGlide");

juce::String noteName (float midi)
{
    const int n = juce::roundToInt (midi);
    return VocalSession::getNoteNames()[((n % 12) + 12) % 12] + " " + juce::String (n / 12 - 1);
}

static float median (std::vector<float> v)
{
    if (v.empty())
        return 0.0f;

    std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}

static void sortNotes (std::vector<Note>& notes)
{
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
}

//==============================================================================
juce::String canTune (te::Clip& c)
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (&c);

    if (wc == nullptr)
        return "Seuls les clips audio peuvent être accordés."_fr;

    if (wc->getAutoTempo() || wc->getWarpTime())
        return "Ce clip suit le tempo du projet (calage automatique) : il ne peut pas être accordé."_fr;

    if (wc->isLooping())
        return "Ce clip joue en boucle : enlève la boucle (clic droit sur le clip) pour l'accorder."_fr;

    if (wc->getIsReversed())
        return "Ce clip est joué à l'envers : il ne peut pas être accordé."_fr;

    if (! getOriginalFile (c).existsAsFile())
        return "Le fichier audio de ce clip est introuvable."_fr;

    if (c.getPosition().getLength().inSeconds() < 0.1)
        return "Ce clip est trop court pour être accordé."_fr;

    return {};
}

bool isTuned (const te::Clip& c)
{
    return c.state.hasProperty (originalSourceID);
}

juce::File getOriginalFile (te::Clip& c)
{
    if (isTuned (c))
        return te::SourceFileReference::findFileFromString (c.edit, c.state.getProperty (originalSourceID).toString());

    return c.getSourceFileReference().getFile();
}

Region getRegion (te::WaveAudioClip& clip)
{
    Region r;
    r.file = getOriginalFile (clip);
    const auto pos = clip.getPosition();
    const double speed = juce::jmax (0.01, clip.getSpeedRatio());
    r.offset = pos.getOffset().inSeconds() * speed;
    r.length = pos.getLength().inSeconds() * speed;
    return r;
}

//==============================================================================
Analysis analyseFile (const juce::File& file, double offset, double length, const std::atomic<bool>* shouldStop, std::atomic<float>* progress)
{
    Analysis a;
    a.source = file;
    a.offset = juce::jmax (0.0, offset);
    a.length = length;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr || length <= 0.0)
        return a;

    a.sampleRate = reader->sampleRate;
    const double fileLength = (double) reader->lengthInSamples / a.sampleRate;
    a.length = juce::jmin (length, fileLength - a.offset);

    if (a.length <= 0.0)
        return a;

    // On lit un peu avant et après, pour avoir aussi la hauteur tout au bord du clip
    const auto readStart = (juce::int64) (juce::jmax (0.0, a.offset - 0.03) * a.sampleRate);
    const auto readEnd = juce::jmin (reader->lengthInSamples, (juce::int64) ((a.offset + a.length + 0.03) * a.sampleRate));
    const int num = (int) (readEnd - readStart);

    if (num <= 0)
        return a;

    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader->numChannels), num);
    reader->read (&buffer, 0, num, readStart, true, true);

    // Mono, filtré, un échantillon sur deux (comme l'effet de justesse)
    juce::IIRFilter lp;
    lp.setCoefficients (juce::IIRCoefficients::makeLowPass (a.sampleRate, a.sampleRate * 0.2, 0.707));
    std::vector<float> dec;
    dec.reserve ((size_t) num / 2 + 1);
    const float channelGain = 1.0f / (float) buffer.getNumChannels();

    for (int i = 0; i < num; ++i)
    {
        float v = 0.0f;

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            v += buffer.getSample (ch, i);

        v = lp.processSingleSampleRaw (v * channelGain);

        if ((i & 1) == 0)
            dec.push_back (v);
    }

    const double rateD = a.sampleRate * 0.5;
    const double decStartTime = (double) readStart / a.sampleRate;
    constexpr int integration = 512;
    const int tauMin = juce::jmax (2, (int) (rateD / 1100.0)), tauMax = juce::jmin (integration, (int) (rateD / 65.0));
    std::vector<float> cmnd ((size_t) tauMax + 1, 1.0f);
    const int numFrames = (int) std::ceil (a.length / frameSeconds);
    a.frames.reserve ((size_t) numFrames);

    for (int k = 0; k < numFrames; ++k)
    {
        if (shouldStop != nullptr && shouldStop->load())
            return a;

        if (progress != nullptr && (k & 63) == 0)
            progress->store ((float) k / (float) numFrames);

        Frame f;
        f.time = a.offset + k * frameSeconds;
        const int s = (int) ((f.time - decStartTime) * rateD) - integration / 2;

        if (s >= 0 && s + integration + tauMax < (int) dec.size())
        {
            const float* x = dec.data() + s;
            float energy = 0.0f;

            for (int j = 0; j < integration; ++j)
                energy += x[j] * x[j];

            if (energy / integration > 1.0e-5f)
            {
                double running = 0.0;

                for (int tau = 1; tau <= tauMax; ++tau)
                {
                    const float* y = x + tau;
                    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;

                    for (int j = 0; j < integration; j += 4)
                    {
                        const float d0 = x[j] - y[j], d1 = x[j + 1] - y[j + 1], d2 = x[j + 2] - y[j + 2], d3 = x[j + 3] - y[j + 3];
                        s0 += d0 * d0;
                        s1 += d1 * d1;
                        s2 += d2 * d2;
                        s3 += d3 * d3;
                    }

                    const double d = (double) (s0 + s1 + s2 + s3);
                    running += d;
                    cmnd[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
                }

                int best = -1;

                for (int tau = tauMin; tau < tauMax; ++tau)
                {
                    if (cmnd[(size_t) tau] < 0.15f)
                    {
                        while (tau + 1 < tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                            ++tau;

                        best = tau;
                        break;
                    }
                }

                if (best > tauMin && best < tauMax - 1)
                {
                    const float x0 = cmnd[(size_t) best - 1], x1 = cmnd[(size_t) best], x2 = cmnd[(size_t) best + 1];
                    const float den = x0 - 2.0f * x1 + x2;
                    const float tau = (float) best + (std::abs (den) > 1.0e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (x0 - x2) / den) : 0.0f);
                    f.midi = 69.0f + 12.0f * std::log2 ((float) (rateD / tau) / 440.0f);
                }
            }
        }

        a.frames.push_back (f);
    }

    // Une mesure isolée qui saute de plus d'une demi-octave par rapport à ses deux voisines est une erreur ;
    // une seule mesure manquante au milieu d'une note est bouchée
    for (size_t i = 1; i + 1 < a.frames.size(); ++i)
    {
        auto& f = a.frames[i];
        const auto& p = a.frames[i - 1];
        const auto& n = a.frames[i + 1];

        if (p.midi >= 0.0f && n.midi >= 0.0f && std::abs (p.midi - n.midi) < 1.0f
             && (f.midi < 0.0f || (std::abs (f.midi - p.midi) > 6.0f && std::abs (f.midi - n.midi) > 6.0f)))
            f.midi = 0.5f * (p.midi + n.midi);
    }

    a.notes = segment (a.frames);
    a.ok = true;

    if (progress != nullptr)
        progress->store (1.0f);

    return a;
}

Analysis analyse (te::WaveAudioClip& clip)
{
    auto r = getRegion (clip);
    auto a = analyseFile (r.file, r.offset, r.length);

    if (a.ok)
        a.notes = mergeWithSaved (a.notes, getSavedNotes (clip), a.offset, a.length);

    return a;
}

std::vector<Note> segment (const std::vector<Frame>& frames)
{
    std::vector<Note> notes;
    const size_t n = frames.size();
    size_t i = 0;

    while (i < n)
    {
        if (frames[i].midi < 0.0f)
        {
            ++i;
            continue;
        }

        std::vector<float> values;
        size_t j = i, last = i;

        while (j < n)
        {
            if (frames[j].midi < 0.0f)
            {
                // Plus de 10 ms sans hauteur : la note est finie
                if (j + 1 >= n || frames[j + 1].midi < 0.0f)
                    break;

                ++j;
                continue;
            }

            // Un saut qui dure (3 mesures de suite à plus de 0,8 demi-ton de la note) : une nouvelle note commence
            if (! values.empty() && j + 2 < n)
            {
                const float ref = median (values);
                auto away = [&] (size_t k) { return frames[k].midi >= 0.0f && std::abs (frames[k].midi - ref) > 0.8f; };

                if (away (j) && away (j + 1) && away (j + 2))
                    break;
            }

            values.push_back (frames[j].midi);
            last = j;
            ++j;
        }

        if ((double) values.size() * frameSeconds >= 0.06)
        {
            Note note;
            note.start = frames[i].time - frameSeconds * 0.5;
            note.end = frames[last].time + frameSeconds * 0.5;
            note.detected = note.target = median (values);
            notes.push_back (note);
        }

        i = juce::jmax (j, i + 1);
    }

    return notes;
}

float detectedBetween (const Analysis& a, double start, double end)
{
    std::vector<float> values;
    const int k0 = juce::jmax (0, (int) std::ceil ((start - a.offset) / frameSeconds - 0.5));
    const int k1 = juce::jmin ((int) a.frames.size(), (int) std::ceil ((end - a.offset) / frameSeconds - 0.5));

    for (int k = k0; k < k1; ++k)
        if (a.frames[(size_t) k].midi >= 0.0f)
            values.push_back (a.frames[(size_t) k].midi);

    return values.empty() ? -1.0f : median (values);
}

float quantisedTarget (float detected, int root, bool minor, float amount)
{
    const int target = PitchCorrectPlugin::nearestNoteInScale (detected, root, minor ? PitchCorrectPlugin::minor : PitchCorrectPlugin::major);
    return detected + ((float) target - detected) * juce::jlimit (0.0f, 1.0f, amount);
}

void quantise (std::vector<Note>& notes, int root, bool minor, bool chromatic, float amount)
{
    const int scale = chromatic ? PitchCorrectPlugin::chromatic : (minor ? PitchCorrectPlugin::minor : PitchCorrectPlugin::major);

    for (auto& n : notes)
    {
        const int target = PitchCorrectPlugin::nearestNoteInScale (n.detected, root, scale);
        n.target = n.detected + ((float) target - n.detected) * juce::jlimit (0.0f, 1.0f, amount);
    }
}

float correctedMidi (const Note& n, float detectedMidi)
{
    if (detectedMidi < 0.0f)
        return n.target;

    return n.target + (1.0f - n.straighten) * (detectedMidi - n.detected);
}

//==============================================================================
// Retoucher les notes
//==============================================================================
bool splitNote (const Analysis& a, std::vector<Note>& notes, int index, double time)
{
    if (! juce::isPositiveAndBelow (index, (int) notes.size()))
        return false;

    const auto n = notes[(size_t) index];

    if (time < n.start + minNoteSeconds || time > n.end - minNoteSeconds)
        return false;

    const float offset = n.target - n.detected;
    Note left = n, right = n;
    left.end = time;
    right.start = time;

    for (auto* part : { &left, &right })
    {
        const float d = detectedBetween (a, part->start, part->end);

        if (d >= 0.0f)
            part->detected = d;

        part->target = part->detected + offset;
    }

    notes[(size_t) index] = left;
    notes.insert (notes.begin() + index + 1, right);
    return true;
}

int glueNotes (const Analysis& a, std::vector<Note>& notes, const juce::Array<int>& indices)
{
    auto sorted = indices;
    sorted.sort();

    for (int i = sorted.size(); --i >= 0;)
        if (! juce::isPositiveAndBelow (sorted[i], (int) notes.size()) || (i > 0 && sorted[i] == sorted[i - 1]))
            sorted.remove (i);

    if (sorted.size() < 2)
        return -1;

    // Seules les notes choisies qui se suivent dans la liste sont recollées (par groupes)
    int firstGlued = -1;

    for (int g = sorted.size() - 1; g > 0;)
    {
        int lo = g;

        while (lo > 0 && sorted[lo - 1] == sorted[lo] - 1)
            --lo;

        if (lo < g)
        {
            const int first = sorted[lo], last = sorted[g];
            auto merged = notes[(size_t) first];
            merged.end = notes[(size_t) last].end;
            const float offset = merged.target - merged.detected;
            const float d = detectedBetween (a, merged.start, merged.end);

            if (d >= 0.0f)
                merged.detected = d;

            merged.target = merged.detected + offset;
            notes.erase (notes.begin() + first + 1, notes.begin() + last + 1);
            notes[(size_t) first] = merged;
            firstGlued = first;
        }

        g = lo - 1;
    }

    return firstGlued;
}

bool setNoteBounds (const Analysis& a, std::vector<Note>& notes, int index, double start, double end)
{
    if (! juce::isPositiveAndBelow (index, (int) notes.size()))
        return false;

    const double lo = index > 0 ? notes[(size_t) index - 1].end : a.offset;
    const double hi = index + 1 < (int) notes.size() ? notes[(size_t) index + 1].start : a.offset + a.length;

    if (hi - lo < minNoteSeconds)
        return false;

    auto& n = notes[(size_t) index];
    start = juce::jlimit (lo, hi - minNoteSeconds, start);
    end = juce::jlimit (start + minNoteSeconds, hi, end);

    n.start = start;
    n.end = end;
    const float d = detectedBetween (a, start, end);

    if (d >= 0.0f)
        n.detected = d;

    return true;
}

//==============================================================================
juce::String notesToString (const std::vector<Note>& notes)
{
    juce::StringArray parts;

    for (auto& n : notes)
        parts.add (juce::String (n.start, 4) + " " + juce::String (n.end, 4) + " " + juce::String (n.detected, 4)
                   + " " + juce::String (n.target, 4) + " " + juce::String (n.straighten, 3) + " " + juce::String (n.gainDb, 2));

    return parts.joinIntoString (";");
}

std::vector<Note> notesFromString (const juce::String& text)
{
    std::vector<Note> notes;

    for (auto& part : juce::StringArray::fromTokens (text, ";", {}))
    {
        auto v = juce::StringArray::fromTokens (part, " ", {});

        if (v.size() < 5)
            continue;

        Note n;
        n.start = v[0].getDoubleValue();
        n.end = v[1].getDoubleValue();
        n.detected = v[2].getFloatValue();
        n.target = v[3].getFloatValue();
        n.straighten = juce::jlimit (0.0f, 1.0f, v[4].getFloatValue());
        n.gainDb = v.size() > 5 ? juce::jlimit (-60.0f, 24.0f, v[5].getFloatValue()) : 0.0f;

        if (n.end > n.start)
            notes.push_back (n);
    }

    sortNotes (notes);

    // Jamais de chevauchement
    for (size_t i = 1; i < notes.size(); ++i)
        notes[i].start = juce::jmax (notes[i].start, notes[i - 1].end);

    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const Note& n) { return n.end - n.start < 0.001; }), notes.end());
    return notes;
}

std::vector<Note> getSavedNotes (const te::Clip& c)
{
    return notesFromString (c.state.getProperty (tuningNotesID).toString());
}

float getSavedGlide (const te::Clip& c)
{
    return juce::jlimit (minGlideMs, maxGlideMs, (float) (double) c.state.getProperty (tuningGlideID, (double) defaultGlideMs));
}

std::vector<Note> mergeWithSaved (const std::vector<Note>& found, const std::vector<Note>& saved, double offset, double length)
{
    std::vector<Note> result;

    for (auto& s : saved)
        if (s.end > offset && s.start < offset + length)
            result.push_back (s);

    const auto numSaved = result.size();

    for (auto& f : found)
    {
        bool overlaps = false;

        for (size_t i = 0; i < numSaved && ! overlaps; ++i)
            overlaps = f.start < result[i].end && f.end > result[i].start;

        if (! overlaps)
            result.push_back (f);
    }

    sortNotes (result);
    return result;
}

//==============================================================================
// Le rendu
//==============================================================================
namespace
{
    using Psola::boxSmooth;
    using Psola::Mark;
    using Psola::Grain;
    using Psola::findMarks;

    /** Où poser les grains : avec la nouvelle période (hauteur changée), au même rythme (durée gardée).
        Dans les transitions, la période voulue est donnée directement (`glidePitch`, pondérée par `zone`). */
    std::vector<Grain> planGrains (const std::vector<Mark>& marks, const std::vector<float>& shift,
                                   const std::vector<float>& zone, const std::vector<float>& glidePitch,
                                   double sr, int a1, int unvoicedStep)
    {
        std::vector<Grain> plan;

        if (marks.empty())
            return plan;

        double at = marks.front().pos;
        size_t j = 0;

        while (at < (double) a1)
        {
            while (j + 1 < marks.size() && std::abs ((double) marks[j + 1].pos - at) <= std::abs ((double) marks[j].pos - at))
                ++j;

            const int spacing = j + 1 < marks.size() ? marks[j + 1].pos - marks[j].pos
                                                     : (j > 0 ? marks[j].pos - marks[j - 1].pos : unvoicedStep);
            const int p = juce::jmax (1, spacing);
            const auto i = (size_t) juce::jlimit (0, (int) shift.size() - 1, (int) at);

            // Hors de la voix et sans décalage, le grain reprend exactement sa place : le son redevient identique
            if (shift[i] == 0.0f && ! marks[j].voiced)
                at = (double) marks[j].pos;

            plan.push_back ({ at, marks[j].pos, juce::jlimit (16, 4096, p) });

            double step = (double) p;

            if (marks[j].voiced)
            {
                step = (double) p / std::exp2 ((double) shift[i] / 12.0);

                if (zone[i] > 0.0f)
                {
                    const double wanted = sr / (440.0 * std::exp2 (((double) glidePitch[i] - 69.0) / 12.0));
                    step += ((double) zone[i]) * (wanted - step);
                }
            }

            at += juce::jmax (1.0, step);
        }

        return plan;
    }
}

//==============================================================================
/** Le cœur du rendu : `in` est le son du fichier à partir de l'échantillon `segStart` ; `out` reçoit le son corrigé. */
static void processPassage (const Analysis& a, const std::vector<Note>& notes, double sr, double glide,
                            juce::int64 segStart, const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out)
{
        const int segLen = in.getNumSamples();
        const int numChannels = in.getNumChannels();
        out.makeCopyOf (in);

        // 1) Échantillon par échantillon : le décalage de la note, le lissage du vibrato, le volume, la hauteur chantée
        std::vector<float> noteShift ((size_t) segLen, 0.0f), fineShift ((size_t) segLen, 0.0f),
                           gainDb ((size_t) segLen, 0.0f), period ((size_t) segLen, 0.0f), sung ((size_t) segLen, -1.0f);
        const int numFrames = (int) a.frames.size();
        size_t ni = 0;

        for (int i = 0; i < segLen; ++i)
        {
            const double t = (double) (segStart + i) / sr;
            const int k = (int) std::floor ((t - a.offset) / frameSeconds + 0.5);
            const float midi = (k >= 0 && k < numFrames) ? a.frames[(size_t) k].midi : -1.0f;

            while (ni < notes.size() && notes[ni].end <= t)
                ++ni;

            if (ni < notes.size() && t >= notes[ni].start)
            {
                const auto& n = notes[ni];
                noteShift[(size_t) i] = n.target - n.detected;
                gainDb[(size_t) i] = n.gainDb;

                if (midi >= 0.0f)
                    fineShift[(size_t) i] = -n.straighten * (midi - n.detected);
            }

            sung[(size_t) i] = midi;

            if (midi >= 0.0f)
                period[(size_t) i] = (float) (sr / (440.0 * std::pow (2.0, (midi - 69.0) / 12.0)));
        }

        // Sans à-coup : 5 ms pour le passage d'une correction à l'autre, 10 ms pour le lissage du vibrato
        boxSmooth (noteShift, juce::roundToInt (0.005 * sr * 0.25));
        boxSmooth (fineShift, juce::roundToInt (0.010 * sr * 0.25));
        boxSmooth (gainDb, juce::roundToInt (0.006 * sr * 0.25));

        std::vector<float> shift ((size_t) segLen, 0.0f);

        for (int i = 0; i < segLen; ++i)
            shift[(size_t) i] = noteShift[(size_t) i] + fineShift[(size_t) i];

        // 2) Transitions : entre deux notes qui se suivent (dont au moins une est corrigée), la hauteur corrigée
        //    passe de l'une à l'autre en douceur, sur la durée choisie, centrée sur la limite entre les notes
        std::vector<float> zone ((size_t) segLen, 0.0f), glidePitch ((size_t) segLen, 0.0f);
        {
            bool anyZone = false;

            for (size_t n = 0; n + 1 < notes.size(); ++n)
            {
                const auto& x = notes[n];
                const auto& y = notes[n + 1];

                if (y.start - x.end > 0.030 || ! (x.isPitchCorrected() || y.isPitchCorrected()))
                    continue;

                const double join = 0.5 * (x.end + y.start);
                const double half = juce::jmin (glide * 0.5, 0.5 * (x.end - x.start), 0.5 * (y.end - y.start));
                const int z0 = juce::jmax (0, (int) ((join - half - (double) segStart / sr) * sr));
                const int z1 = juce::jmin (segLen, (int) ((join + half - (double) segStart / sr) * sr));

                for (int i = z0; i < z1; ++i)
                    zone[(size_t) i] = 1.0f;

                anyZone = anyZone || z1 > z0;
            }

            if (anyZone)
            {
                boxSmooth (zone, juce::roundToInt (0.003 * sr * 0.25));

                // La hauteur corrigée (la hauteur chantée est tenue là où elle manque), puis lissée
                std::vector<float> corrected ((size_t) segLen, 0.0f);
                float held = -1.0f;

                for (int i = 0; i < segLen; ++i)
                {
                    if (sung[(size_t) i] >= 0.0f)
                    {
                        held = sung[(size_t) i];
                        break;
                    }
                }

                for (int i = 0; i < segLen; ++i)
                {
                    if (sung[(size_t) i] >= 0.0f)
                        held = sung[(size_t) i];

                    corrected[(size_t) i] = (held >= 0.0f ? held : 0.0f) + shift[(size_t) i];
                }

                glidePitch = corrected;
                boxSmooth (glidePitch, juce::jmax (1, juce::roundToInt (glide * sr * 0.25)));

                for (int i = 0; i < segLen; ++i)
                    if (zone[(size_t) i] > 0.0f)
                        shift[(size_t) i] += zone[(size_t) i] * (glidePitch[(size_t) i] - corrected[(size_t) i]);
            }
        }

        // 3) Les passages à changer de hauteur (avec 10 ms de marge ; deux passages proches n'en font qu'un)
        const int margin = juce::roundToInt (0.010 * sr), mergeGap = juce::roundToInt (0.030 * sr);
        std::vector<std::pair<int, int>> regions;

        for (int i = 0; i < segLen;)
        {
            if (shift[(size_t) i] == 0.0f)
            {
                ++i;
                continue;
            }

            int j = i;

            while (j < segLen && shift[(size_t) j] != 0.0f)
                ++j;

            // On continue jusqu'à la fin de la phrase chantée : le retour au son d'origine se fait hors de la voix
            while (j < segLen && period[(size_t) j] > 0.0f)
                ++j;

            const int r0 = juce::jmax (0, i - margin), r1 = juce::jmin (segLen, j + margin);

            if (! regions.empty() && r0 - regions.back().second < mergeGap)
                regions.back().second = r1;
            else
                regions.push_back ({ r0, r1 });

            i = j;
        }

        if (! regions.empty())
        {
            // La fondamentale, pour poser les repères toujours au même endroit de chaque période
            const auto lowpassed = Psola::lowpassForMarks (in, sr);
            const int unvoicedStep = juce::roundToInt (0.010 * sr);
            const int context = juce::roundToInt (0.050 * sr);
            const int crossfade = juce::roundToInt (0.010 * sr);

            for (auto [r0, r1] : regions)
            {
                const int a0 = juce::jmax (0, r0 - context), a1 = juce::jmin (segLen, r1 + context);
                const auto marks = findMarks (lowpassed, period, a0, a1, unvoicedStep);
                const auto plan = planGrains (marks, shift, zone, glidePitch, sr, a1, unvoicedStep);
                Psola::overlapAdd (in, out, plan, r0, r1, crossfade);
            }
        }

        // 4) Le volume de chaque note
        for (int i = 0; i < segLen; ++i)
        {
            if (gainDb[(size_t) i] != 0.0f)
            {
                const float g = juce::Decibels::decibelsToGain (gainDb[(size_t) i], -100.0f);

                for (int ch = 0; ch < numChannels; ++ch)
                    out.setSample (ch, i, out.getSample (ch, i) * g);
            }
        }

}

bool render (const Analysis& a, const std::vector<Note>& notesIn, const juce::File& dest, float glideMs)
{
    if (! a.ok)
        return false;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (a.source));

    if (reader == nullptr)
        return false;

    const double sr = reader->sampleRate;
    const auto total = reader->lengthInSamples;
    const int numChannels = (int) juce::jmax (1u, reader->numChannels);

    auto notes = notesIn;
    sortNotes (notes);

    dest.deleteFile();
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (dest);

    if (! static_cast<juce::FileOutputStream*> (os.get())->openedOk())
        return false;

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr)
                                              .withNumChannels (numChannels).withBitsPerSample (24));

    if (writer == nullptr)
        return false;

    // Ce qui n'est pas dans la partie analysée est recopié tel quel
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

    const double glide = juce::jlimit ((double) minGlideMs, (double) maxGlideMs, (double) glideMs) * 0.001;
    const auto segStart = juce::jlimit ((juce::int64) 0, total, (juce::int64) ((a.offset - glide - 0.15) * sr));
    const auto segEnd = juce::jlimit (segStart, total, (juce::int64) ((a.offset + a.length + glide + 0.15) * sr));
    const int segLen = (int) (segEnd - segStart);

    if (! copyRange (0, segStart))
        return false;

    if (segLen > 0)
    {
        juce::AudioBuffer<float> in (numChannels, segLen), out (numChannels, segLen);
        reader->read (&in, 0, segLen, segStart, true, true);
        processPassage (a, notes, sr, glide, segStart, in, out);

        if (! writer->writeFromAudioSampleBuffer (out, 0, segLen))
            return false;
    }

    if (! copyRange (segEnd, total))
        return false;

    writer.reset();
    return dest.existsAsFile();
}

//==============================================================================
static bool readFilePassage (const juce::File& file, double from, double to, juce::AudioBuffer<float>& out, double& sampleRate,
                             juce::int64& firstSample)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

    if (reader == nullptr || to <= from)
        return false;

    sampleRate = reader->sampleRate;
    firstSample = juce::jlimit ((juce::int64) 0, reader->lengthInSamples, (juce::int64) (from * sampleRate));
    const auto last = juce::jlimit (firstSample, reader->lengthInSamples, (juce::int64) (to * sampleRate));

    if (last <= firstSample)
        return false;

    out.setSize ((int) juce::jmax (1u, reader->numChannels), (int) (last - firstSample));
    reader->read (&out, 0, out.getNumSamples(), firstSample, true, true);
    return true;
}

bool readPassage (const Analysis& a, double from, double to, juce::AudioBuffer<float>& out, double& sampleRate)
{
    juce::int64 first = 0;
    return readFilePassage (a.source, from, to, out, sampleRate, first);
}

bool renderPassage (const Analysis& a, const std::vector<Note>& notesIn, double from, double to, float glideMs,
                    juce::AudioBuffer<float>& out, double& sampleRate)
{
    if (! a.ok || to <= from)
        return false;

    // Le passage avec de la marge (les repères de période et les transitions en ont besoin), puis seulement [from, to]
    constexpr double margin = 0.25;
    juce::AudioBuffer<float> in;
    juce::int64 first = 0;

    if (! readFilePassage (a.source, juce::jmax (0.0, from - margin), to + margin, in, sampleRate, first))
        return false;

    auto notes = notesIn;
    sortNotes (notes);
    const double glide = juce::jlimit ((double) minGlideMs, (double) maxGlideMs, (double) glideMs) * 0.001;
    juce::AudioBuffer<float> corrected (in.getNumChannels(), in.getNumSamples());
    processPassage (a, notes, sampleRate, glide, first, in, corrected);

    const int skip = (int) juce::jlimit ((juce::int64) 0, (juce::int64) corrected.getNumSamples(),
                                         (juce::int64) (from * sampleRate) - first);
    const int length = juce::jlimit (0, corrected.getNumSamples() - skip, (int) ((to - from) * sampleRate));

    if (length <= 0)
        return false;

    out.setSize (corrected.getNumChannels(), length);

    for (int ch = 0; ch < corrected.getNumChannels(); ++ch)
        out.copyFrom (ch, 0, corrected, ch, skip, length);

    return true;
}

//==============================================================================
Audition::Audition (juce::AudioDeviceManager& dm) : deviceManager (dm)
{
    deviceManager.addAudioCallback (this);
}

Audition::~Audition()
{
    deviceManager.removeAudioCallback (this);
}

void Audition::play (juce::AudioBuffer<float> buffer, double rate, bool shouldLoop, bool keepPosition, float gain)
{
    // Des fondus de 5 ms aux bords : pas de clic au départ, à la fin, ni à chaque tour de boucle
    const int fade = juce::jmin (buffer.getNumSamples() / 2, juce::roundToInt (0.005 * rate));

    if (fade > 0)
    {
        buffer.applyGainRamp (0, fade, 0.0f, 1.0f);
        buffer.applyGainRamp (buffer.getNumSamples() - fade, fade, 1.0f, 0.0f);
    }

    buffer.applyGain (gain);
    auto next = std::make_shared<const juce::AudioBuffer<float>> (std::move (buffer));

    const juce::SpinLock::ScopedLockType sl (lock);
    const bool continueFrom = keepPosition && playing && current != nullptr;
    current = next;
    sourceRate = rate;
    loop = shouldLoop;

    if (! continueFrom || position >= (double) current->getNumSamples())
        position = 0.0;

    playing = current->getNumSamples() > 0;
    ++plays;
}

void Audition::stop()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    playing = false;
}

bool Audition::isPlaying() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return playing;
}

std::shared_ptr<const juce::AudioBuffer<float>> Audition::getCurrent() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return current;
}

void Audition::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    deviceRate = device != nullptr && device->getCurrentSampleRate() > 0.0 ? device->getCurrentSampleRate() : 48000.0;
}

void Audition::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                                 int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    const juce::SpinLock::ScopedTryLockType sl (lock);

    if (! sl.isLocked() || ! playing || current == nullptr)
        return;

    const auto& b = *current;
    const int length = b.getNumSamples();
    const int channels = b.getNumChannels();
    const double step = sourceRate / deviceRate;

    for (int i = 0; i < numSamples; ++i)
    {
        if (position >= (double) length)
        {
            if (! loop)
            {
                playing = false;
                return;
            }

            position -= (double) length;
        }

        const int i0 = (int) position;
        const int i1 = juce::jmin (length - 1, i0 + 1);
        const float frac = (float) (position - (double) i0);

        for (int ch = 0; ch < numOutputs; ++ch)
        {
            if (outputs[ch] == nullptr)
                continue;

            const int src = juce::jmin (ch, channels - 1);    // une prise mono sur les deux côtés
            outputs[ch][i] = b.getSample (src, i0) + frac * (b.getSample (src, i1) - b.getSample (src, i0));
        }

        position += step;
    }
}

static juce::File getTunedFolder (te::Edit& edit, const juce::File& original)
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

    return original.getParentDirectory();
}

bool applyToClip (te::WaveAudioClip& clip, const Analysis& a, const std::vector<Note>& notes, float glideMs)
{
    if (! a.ok)
        return false;

    bool anyCorrection = false;

    for (auto& n : notes)
        anyCorrection = anyCorrection || n.isCorrected();

    // Aucune correction : le clip rejoue simplement la prise d'origine
    if (! anyCorrection)
    {
        if (isTuned (clip))
            revertToOriginal (clip);

        return true;
    }

    auto folder = getTunedFolder (clip.edit, a.source);
    const auto base = a.source.getFileNameWithoutExtension() + " - accordée"_fr;
    auto dest = folder.getChildFile (base + ".wav");

    for (int i = 2; dest.exists() && i < 10000; ++i)
        dest = folder.getChildFile (base + " " + juce::String (i) + ".wav");

    if (! render (a, notes, dest, glideMs))
    {
        dest.deleteFile();
        return false;
    }

    auto* um = &clip.edit.getUndoManager();

    if (! isTuned (clip))
        clip.state.setProperty (originalSourceID, clip.getSourceFileReference().source.get(), um);

    clip.state.setProperty (tuningNotesID, notesToString (notes), um);
    clip.state.setProperty (tuningGlideID, (double) glideMs, um);
    clip.getSourceFileReference().setToFile (dest, te::SourceFileReference::PathStyle::alwaysRelative, false);

    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        Lanes::tidyTrack (*t);

    return true;
}

bool revertToOriginal (te::WaveAudioClip& clip)
{
    if (! isTuned (clip))
        return false;

    auto* um = &clip.edit.getUndoManager();
    clip.getSourceFileReference().source = clip.state.getProperty (originalSourceID).toString();
    clip.state.removeProperty (originalSourceID, um);
    clip.state.removeProperty (tuningNotesID, um);
    clip.state.removeProperty (tuningGlideID, um);

    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        Lanes::tidyTrack (*t);

    return true;
}

double fileTimeToEditTime (const te::Clip& clip, double fileTime)
{
    const auto pos = clip.getPosition();
    const double speed = juce::jmax (0.01, clip.getSpeedRatio());
    return pos.getStart().inSeconds() + (fileTime - pos.getOffset().inSeconds() * speed) / speed;
}

//==============================================================================
// Harmonies et MIDI
//==============================================================================
juce::String getIntervalName (Interval i)
{
    switch (i)
    {
        case Interval::thirdAbove:   return "tierce au-dessus";
        case Interval::thirdBelow:   return "tierce en dessous";
        case Interval::fifthAbove:   return "quinte au-dessus";
        case Interval::fifthBelow:   return "quinte en dessous";
        case Interval::octaveAbove:  return "octave au-dessus";
        case Interval::octaveBelow:  return "octave en dessous";
    }

    return {};
}

int getIntervalDegrees (Interval i)
{
    switch (i)
    {
        case Interval::thirdAbove:   return 2;
        case Interval::thirdBelow:   return -2;
        case Interval::fifthAbove:   return 4;
        case Interval::fifthBelow:   return -4;
        case Interval::octaveAbove:  return 7;
        case Interval::octaveBelow:  return -7;
    }

    return 0;
}

int moveInScale (int midiNote, int root, bool minor, int degrees)
{
    static const int majorSteps[] = { 0, 2, 4, 5, 7, 9, 11 }, minorSteps[] = { 0, 2, 3, 5, 7, 8, 10 };
    const int* steps = minor ? minorSteps : majorSteps;
    const int fromRoot = midiNote - root;
    const int octave = (int) std::floor ((double) fromRoot / 12.0);
    const int pc = fromRoot - octave * 12;
    int degree = 0;

    for (int d = 0; d < 7; ++d)
        if (steps[d] == pc)
            degree = d;

    const int moved = degree + degrees;
    const int movedOctave = octave + (int) std::floor ((double) moved / 7.0);
    const int movedDegree = moved - (int) std::floor ((double) moved / 7.0) * 7;
    return root + movedOctave * 12 + steps[movedDegree];
}

std::vector<Note> makeHarmony (const std::vector<Note>& notes, int root, bool minor, Interval interval)
{
    std::vector<Note> harmony;

    for (auto n : notes)
    {
        const int inScale = PitchCorrectPlugin::nearestNoteInScale (n.target, root, minor ? PitchCorrectPlugin::minor : PitchCorrectPlugin::major);
        n.target += (float) (moveInScale (inScale, root, minor, getIntervalDegrees (interval)) - inScale);
        harmony.push_back (n);
    }

    return harmony;
}

te::AudioTrack* createHarmonyTrack (te::WaveAudioClip& clip, const Analysis& a, const std::vector<Note>& notes, float glideMs,
                                    Interval interval, juce::String& error)
{
    auto& edit = clip.edit;
    auto* source = dynamic_cast<te::AudioTrack*> (clip.getTrack());

    if (source == nullptr || ! a.ok)
    {
        error = "Le clip n'est pas sur une piste audio."_fr;
        return nullptr;
    }

    if (notes.empty())
    {
        error = "Aucune note dans ce clip : pas d'harmonie possible."_fr;
        return nullptr;
    }

    const auto harmony = makeHarmony (notes, VocalSession::getKeyRoot (edit), VocalSession::isMinor (edit), interval);

    // La voix d'harmonie, fabriquée depuis la prise d'origine
    auto folder = getTunedFolder (edit, a.source);
    const auto base = a.source.getFileNameWithoutExtension() + " - harmonie " + getIntervalName (interval);
    auto dest = folder.getChildFile (base + ".wav");

    for (int i = 2; dest.exists() && i < 10000; ++i)
        dest = folder.getChildFile (base + " " + juce::String (i) + ".wav");

    if (! render (a, harmony, dest, glideMs))
    {
        dest.deleteFile();
        error = "L'harmonie n'a pas pu être fabriquée (disque plein ou dossier protégé ?)."_fr;
        return nullptr;
    }

    int numChannels = 1;
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();

        if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (dest)); r != nullptr)
            numChannels = (int) r->numChannels;
    }

    // La piste, juste sous celle du clip, vers la même sortie
    Tracks::NewTracks o;
    o.type = numChannels > 1 ? Tracks::NewType::audioStereo : Tracks::NewType::audioMono;
    o.name = source->getName() + " - " + getIntervalName (interval);
    o.inputName = "-";

    if (auto out = source->getOutput().getDestinationTrack())
        o.outputTrack = out->itemID;
    else
        o.outputToMaster = true;

    auto created = Tracks::addTracks (edit, o, source);
    edit.getUndoManager().setCurrentTransactionName ("Créer une harmonie ("_fr + getIntervalName (interval) + ")");
    auto* track = created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created.getFirst());

    if (track == nullptr)
    {
        error = "La piste de l'harmonie n'a pas pu être créée."_fr;
        return nullptr;
    }

    if (auto newClip = EditHelpers::insertAudioFile (*track, dest, clip.getPosition().getStart()))
    {
        newClip->setPosition (clip.getPosition());
        newClip->setFadeIn (clip.getFadeIn());
        newClip->setFadeOut (clip.getFadeOut());
        newClip->setFadeInType (clip.getFadeInType());
        newClip->setFadeOutType (clip.getFadeOutType());
        newClip->setGainDB (clip.getGainDB());
        newClip->setName (clip.getName() + " (" + getIntervalName (interval) + ")");

        // L'harmonie est une version « accordée » de la prise : elle se retouche dans « Accorder »
        auto* um = &edit.getUndoManager();
        const auto originalSource = isTuned (clip) ? clip.state.getProperty (originalSourceID).toString()
                                                   : clip.getSourceFileReference().source.get();
        newClip->state.setProperty (originalSourceID, originalSource, um);
        newClip->state.setProperty (tuningNotesID, notesToString (harmony), um);
        newClip->state.setProperty (tuningGlideID, (double) glideMs, um);
        Lanes::placeNewClip (*track, *newClip);
    }

    if (auto vol = track->getVolumePlugin())
        vol->setVolumeDb (-4.0f);

    return track;
}

juce::File getDefaultMidiFile (te::Clip& clip)
{
    juce::File folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    if (clip.edit.editFileRetriever)
    {
        auto sessionFile = clip.edit.editFileRetriever();

        if (sessionFile != juce::File())
            folder = sessionFile.getParentDirectory().getChildFile ("Exports");
    }

    const auto base = juce::File::createLegalFileName (clip.getName() + " - notes");
    auto f = folder.getChildFile (base + ".mid");

    for (int i = 2; f.exists() && i < 10000; ++i)
        f = folder.getChildFile (base + " " + juce::String (i) + ".mid");

    return f;
}

bool exportMidi (te::Clip& clip, const std::vector<Note>& notes, const juce::File& file)
{
    auto& edit = clip.edit;
    constexpr int ppq = 960;
    const double bpm = EditHelpers::getBpm (edit);
    juce::MidiMessageSequence seq;

    seq.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / bpm)), 0.0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (EditHelpers::getTimeSigNumerator (edit), 4), 0.0);
    seq.addEvent (juce::MidiMessage::textMetaEvent (3, clip.getName()), 0.0);

    const auto clipRange = clip.getPosition().time;
    auto ticksAt = [&edit] (double editSeconds)
    {
        return edit.tempoSequence.toBeats (te::TimePosition::fromSeconds (juce::jmax (0.0, editSeconds))).inBeats() * ppq;
    };

    int count = 0;

    for (auto& n : notes)
    {
        const double s = juce::jmax (fileTimeToEditTime (clip, n.start), clipRange.getStart().inSeconds());
        const double e = juce::jmin (fileTimeToEditTime (clip, n.end), clipRange.getEnd().inSeconds());

        if (e - s < 0.01)
            continue;

        const int pitch = juce::jlimit (0, 127, juce::roundToInt (n.target));
        const auto velocity = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (100.0f + n.gainDb * 2.0f));
        const double t0 = ticksAt (s), t1 = juce::jmax (t0 + 1.0, ticksAt (e) - 1.0);
        seq.addEvent (juce::MidiMessage::noteOn (1, pitch, velocity), t0);
        seq.addEvent (juce::MidiMessage::noteOff (1, pitch), t1);
        ++count;
    }

    seq.updateMatchedPairs();

    if (count == 0)
        return false;

    file.getParentDirectory().createDirectory();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (ppq);
    midi.addTrack (seq);

    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && midi.writeTo (out, 1);
}

} // namespace Tuning

//==============================================================================
// La fenêtre « Accorder »
//==============================================================================
NoteEditor::NoteEditor (te::WaveAudioClip& c) : clip (&c)
{
    region = Tuning::getRegion (c);
    analysis.source = region.file;
    analysis.offset = region.offset;
    analysis.length = juce::jmax (0.1, region.length);
    viewStart = analysis.offset;
    viewLength = juce::jmin (analysis.length, 20.0);
    glideMs = Tuning::getSavedGlide (c);

    // L'analyse tourne à côté : la fenêtre reste utilisable pendant ce temps
    worker = std::thread ([this, file = region.file, offset = region.offset, length = region.length]
    {
        pending = Tuning::analyseFile (file, offset, length, &stopWorker, &progress);
        workerDone = true;
    });

    auto style = [this] (juce::TextButton& b, const juce::String& text, const juce::String& tip, bool primary = false)
    {
        b.setButtonText (text);
        b.setTooltip (tip);
        b.setColour (juce::TextButton::buttonColourId, primary ? Theme::gold : Theme::surface3);
        b.setColour (juce::TextButton::textColourOffId, primary ? juce::Colours::black : Theme::text);
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    };

    style (quantiseButton, "Caler sur la gamme", "Ramène les notes choisies (ou toutes) sur la gamme de la session"_fr);
    style (resetButton, "Comme chanté"_fr, "Remet les notes choisies (ou toutes) comme elles ont été chantées (Suppr)"_fr);
    style (splitButton, "Couper", "Coupe les notes choisies au curseur de lecture (ou en leur milieu). Alt + clic sur une note : la couper là"_fr);
    style (glueButton, "Recoller", "Recolle les notes choisies qui se suivent en une seule (G)");
    style (harmonyButton, "Harmonie...", "Crée une voix d'harmonie (tierce, quinte, octave) dans la gamme, sur une nouvelle piste"_fr);
    style (midiButton, "MIDI...", "Enregistre les notes dans un fichier MIDI (pour FL Studio, Cubase...)");
    style (revertButton, "Prise d'origine", "Le clip rejoue la prise d'origine (les corrections sont enlevées)"_fr);
    style (listenButton, "Écouter"_fr, "Applique les corrections et écoute à partir de la note choisie (barre d'espace : lecture / stop)"_fr);
    style (applyButton, "Appliquer à la prise"_fr, "Le clip joue la version accordée (le fichier d'origine est gardé ; Cmd+Z pour revenir)"_fr, true);

    quantiseButton.onClick = [this] { quantiseSelection(); };
    resetButton.onClick = [this] { resetSelection(); };
    splitButton.onClick = [this] { splitSelection(); };
    glueButton.onClick = [this] { glueSelection(); };
    harmonyButton.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Une voix d'harmonie dans la gamme ("_fr + VocalSession::getKeyName (clip->edit) + ")");

        for (auto i : { Tuning::Interval::thirdAbove, Tuning::Interval::thirdBelow, Tuning::Interval::fifthAbove,
                        Tuning::Interval::fifthBelow, Tuning::Interval::octaveAbove, Tuning::Interval::octaveBelow })
            m.addItem ("Harmonie à la "_fr + Tuning::getIntervalName (i), [sp = juce::Component::SafePointer<NoteEditor> (this), i]
            {
                if (sp != nullptr)
                    sp->createHarmony (i);
            });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&harmonyButton));
    };
    midiButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Enregistrer les notes en MIDI", Tuning::getDefaultMidiFile (*clip), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                              [sp = juce::Component::SafePointer<NoteEditor> (this)] (const juce::FileChooser& fc)
        {
            if (sp == nullptr || fc.getResult() == juce::File())
                return;

            sp->exportMidiTo (fc.getResult().withFileExtension (".mid"));
        });
    };
    revertButton.onClick = [this] { revert(); };
    listenButton.onClick = [this] { listen(); };
    applyButton.onClick = [this] { apply(); };

    // Le transport et l'écoute, sans quitter la fenêtre
    audition = std::make_unique<Tuning::Audition> (c.edit.engine.getDeviceManager().deviceManager);

    style (startButton, juce::String::fromUTF8 ("\xe2\x8f\xae"), "Le curseur au début de la note choisie (ou de la vue)");
    style (playButton, "Lecture", "Lecture / stop du morceau à partir du curseur (barre d'espace). Les corrections sont appliquées avant de jouer."_fr);
    style (loopButton, "Boucle", "Lit en boucle les notes choisies (ou la vue) dans le morceau"_fr);
    style (noteListenButton, "Écouter la note (N)"_fr, "Joue les notes choisies telles que tu les as réglées, sans rien appliquer"_fr);
    style (compareButton, "Origine (O)", "Comparer : l'écoute joue la prise telle qu'elle a été chantée. Appuie encore pour revenir aux notes corrigées."_fr);
    style (liveButton, "Entendre en glissant", "La note s'entend pendant que tu la montes ou la descends (avant d'appliquer)"_fr);

    for (auto* b : { &loopButton, &compareButton, &liveButton })
    {
        b->setClickingTogglesState (true);
        b->setColour (juce::TextButton::buttonOnColourId, Theme::goldDim);
        b->setColour (juce::TextButton::textColourOnId, Theme::text);
    }

    liveButton.setToggleState (true, juce::dontSendNotification);
    startButton.onClick = [this] { goToStart(); };
    playButton.onClick = [this] { togglePlay(); };
    loopButton.onClick = [this] { setLoopOnSelection (loopButton.getToggleState()); };
    noteListenButton.onClick = [this] { auditionNotes (selection); };
    compareButton.onClick = [this] { setCompareOriginal (compareButton.getToggleState()); };
    liveButton.onClick = [this] { setLiveAudition (liveButton.getToggleState()); };

    timeLabel.setJustificationType (juce::Justification::centredLeft);

    amountSlider.setRange (0.0, 100.0, 1.0);
    amountSlider.setValue (100.0, juce::dontSendNotification);
    amountSlider.setTextValueSuffix (" %");
    amountSlider.setTooltip ("De combien « Caler sur la gamme » rapproche les notes de la bonne hauteur (100 % = juste sur la note)"_fr);

    straightenSlider.setRange (0.0, 100.0, 1.0);
    straightenSlider.setValue (0.0, juce::dontSendNotification);
    straightenSlider.setTextValueSuffix (" %");
    straightenSlider.setTooltip ("Lisse le vibrato et les petites variations des notes choisies (ou de toutes) : 100 % = note toute droite");
    straightenSlider.onValueChange = [this] { straightenSelection ((float) straightenSlider.getValue() * 0.01f); };

    gainSlider.setRange (-24.0, 12.0, 0.5);
    gainSlider.setValue (0.0, juce::dontSendNotification);
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.setTooltip ("Le volume des notes choisies (ou de toutes). Double-clic : 0 dB");
    gainSlider.onValueChange = [this] { setSelectionGain ((float) gainSlider.getValue()); };

    glideSlider.setRange (Tuning::minGlideMs, Tuning::maxGlideMs, 1.0);
    glideSlider.setSkewFactorFromMidPoint (40.0);
    glideSlider.setValue (glideMs, juce::dontSendNotification);
    glideSlider.setTextValueSuffix (" ms");
    glideSlider.setDoubleClickReturnValue (true, Tuning::defaultGlideMs);
    glideSlider.setTooltip ("Le passage d'une note à l'autre : court = net, long = doux et glissé (pour toute la prise). Double-clic : 20 ms"_fr);
    glideSlider.onValueChange = [this] { setGlide ((float) glideSlider.getValue()); };

    amountLabel.setText ("Intensité du calage"_fr, juce::dontSendNotification);
    straightenLabel.setText ("Lisser le vibrato", juce::dontSendNotification);
    gainLabel.setText ("Volume", juce::dontSendNotification);
    glideLabel.setText ("Transitions", juce::dontSendNotification);

    for (auto* l : { &amountLabel, &straightenLabel, &gainLabel, &glideLabel, &statusLabel, &timeLabel })
    {
        l->setColour (juce::Label::textColourId, Theme::textDim);
        l->setFont (Theme::font (12.0f));
        addAndMakeVisible (*l);
    }

    statusLabel.setJustificationType (juce::Justification::centredRight);

    for (auto* s : { &amountSlider, &straightenSlider, &gainSlider, &glideSlider })
    {
        s->setColour (juce::Slider::thumbColourId, Theme::gold);
        s->setColour (juce::Slider::trackColourId, Theme::goldDim);
        s->setColour (juce::Slider::textBoxTextColourId, Theme::text);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
        s->setWantsKeyboardFocus (false);
        addAndMakeVisible (*s);
    }

    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    scrollBar.setColour (juce::ScrollBar::thumbColourId, Theme::surface4);
    addAndMakeVisible (scrollBar);

    setWantsKeyboardFocus (true);
    updateButtons();
    setSize (1100, 694);
    startTimerHz (25);
}

NoteEditor::~NoteEditor()
{
    ++auditionGeneration;
    auditionPool.removeAllJobs (true, 4000);
    audition.reset();
    stopWorker = true;

    if (worker.joinable())
        worker.join();

    if (applyOnClose && ready && changed && clip != nullptr && clip->getParent() != nullptr)
        apply();
}

//==============================================================================
void NoteEditor::timerCallback()
{
    if (! ready && workerDone)
    {
        analysisFinished();
        return;
    }

    if (! ready)
    {
        repaint();
        return;
    }

    // Le transport : lecture ou stop, et l'heure du curseur
    auto& transport = clip->edit.getTransport();
    const juce::String playText = transport.isPlaying() ? "Stop" : "Lecture";

    if (playButton.getButtonText() != playText)
        playButton.setButtonText (playText);

    if (loopButton.getToggleState() != transport.looping.get())
        loopButton.setToggleState (transport.looping.get(), juce::dontSendNotification);

    timeLabel.setText (EditHelpers::formatTime (transport.getPosition().inSeconds(), true), juce::dontSendNotification);

    // Le morceau repart (barre d'espace...) : l'écoute de la note s'arrête
    if (transport.isPlaying() && audition != nullptr && audition->isPlaying() && ! dragAuditioning)
        audition->stop();

    // Le curseur de lecture
    const auto pos = editTimeToFileTime (clip->edit.getTransport().getPosition().inSeconds());
    const float x = (pos >= viewStart && pos <= viewStart + viewLength) ? timeToX (pos) : -1.0f;

    if (std::abs (x - lastPlayheadX) > 0.5f)
    {
        auto area = getNotesArea().getUnion (getRulerArea());

        if (lastPlayheadX >= 0.0f)
            repaint ((int) lastPlayheadX - 2, area.getY(), 5, area.getHeight());

        if (x >= 0.0f)
            repaint ((int) x - 2, area.getY(), 5, area.getHeight());

        lastPlayheadX = x;
    }
}

void NoteEditor::analysisFinished()
{
    if (worker.joinable())
        worker.join();

    analysis = std::move (pending);
    ready = true;

    if (! analysis.ok)
    {
        message ("La prise n'a pas pu être analysée (fichier illisible ?)."_fr);
        updateButtons();
        repaint();
        return;
    }

    notes = Tuning::mergeWithSaved (analysis.notes, Tuning::getSavedNotes (*clip), analysis.offset, analysis.length);

    // La hauteur affichée : de la note la plus grave à la plus aiguë chantées, avec de la marge
    std::vector<float> pitches;

    for (auto& f : analysis.frames)
        if (f.midi >= 0.0f)
            pitches.push_back (f.midi);

    for (auto& n : notes)
    {
        pitches.push_back (n.detected);
        pitches.push_back (n.target);
    }

    if (! pitches.empty())
    {
        std::sort (pitches.begin(), pitches.end());
        const float lo = pitches[pitches.size() / 50], hi = pitches[pitches.size() - 1 - pitches.size() / 50];
        lowMidi = std::floor (lo) - 3.0f;
        highMidi = std::ceil (hi) + 3.0f;

        if (highMidi - lowMidi < 15.0f)
        {
            const float mid = 0.5f * (lowMidi + highMidi);
            lowMidi = std::floor (mid - 7.5f);
            highMidi = lowMidi + 15.0f;
        }
    }

    setView (analysis.offset, juce::jmin (analysis.length, 20.0));
    updateButtons();
    repaint();
}

void NoteEditor::message (const juce::String& text)
{
    if (onMessage)
        onMessage (text);
}

void NoteEditor::markChanged()
{
    changed = true;
    updateButtons();
    repaint();
}

void NoteEditor::updateButtons()
{
    const bool hasNotes = ready && ! notes.empty();

    for (auto* c : std::initializer_list<juce::Component*> { &quantiseButton, &resetButton, &splitButton, &harmonyButton, &midiButton,
                                                             &straightenSlider, &amountSlider, &gainSlider })
        c->setEnabled (hasNotes);

    glueButton.setEnabled (hasNotes && selection.size() >= 2);
    glideSlider.setEnabled (ready && analysis.ok);
    listenButton.setEnabled (ready && analysis.ok);
    noteListenButton.setEnabled (hasNotes && ! selection.isEmpty());
    compareButton.setEnabled (ready && analysis.ok);
    compareButton.setToggleState (compareOriginal, juce::dontSendNotification);
    liveButton.setToggleState (liveAudition, juce::dontSendNotification);
    applyButton.setEnabled (ready && analysis.ok && changed);
    revertButton.setEnabled (clip != nullptr && Tuning::isTuned (*clip));

    if (! ready)
    {
        statusLabel.setText ("Analyse de la prise...", juce::dontSendNotification);
        return;
    }

    int corrected = 0;

    for (auto& n : notes)
        corrected += n.isCorrected() ? 1 : 0;

    statusLabel.setText (juce::String ((int) notes.size()) + ((int) notes.size() > 1 ? " notes" : " note")
                         + (corrected > 0 ? ", " + juce::String (corrected) + (corrected > 1 ? " corrigées"_fr : " corrigée"_fr) : juce::String())
                         + (selection.isEmpty() ? juce::String() : ", " + juce::String (selection.size()) + (selection.size() > 1 ? " choisies" : " choisie"))
                         + (changed ? juce::String ("  -  pas encore appliqué"_fr) : juce::String()),
                         juce::dontSendNotification);
}

void NoteEditor::updateSlidersFromSelection()
{
    if (selection.isEmpty() || ! juce::isPositiveAndBelow (selection.getFirst(), (int) notes.size()))
        return;

    auto& n = notes[(size_t) selection.getFirst()];
    straightenSlider.setValue (n.straighten * 100.0f, juce::dontSendNotification);
    gainSlider.setValue (n.gainDb, juce::dontSendNotification);
}

//==============================================================================
juce::Rectangle<int> NoteEditor::getRulerArea() const
{
    return { 64, 158, juce::jmax (10, getWidth() - 64 - 10), 18 };
}

juce::Rectangle<int> NoteEditor::getNotesArea() const
{
    const int top = getRulerArea().getBottom();
    return { 64, top, juce::jmax (10, getWidth() - 64 - 10), juce::jmax (10, getHeight() - 24 - top) };
}

float NoteEditor::midiToY (float midi) const
{
    auto g = getNotesArea().toFloat();
    return g.getBottom() - (midi - lowMidi) / (highMidi - lowMidi) * g.getHeight();
}

float NoteEditor::yToMidi (float y) const
{
    auto g = getNotesArea().toFloat();
    return lowMidi + (g.getBottom() - y) / g.getHeight() * (highMidi - lowMidi);
}

float NoteEditor::timeToX (double t) const
{
    auto g = getNotesArea().toFloat();
    return g.getX() + (float) ((t - viewStart) / juce::jmax (0.01, viewLength)) * g.getWidth();
}

double NoteEditor::xToTime (float x) const
{
    auto g = getNotesArea().toFloat();
    return viewStart + (double) ((x - g.getX()) / g.getWidth()) * viewLength;
}

double NoteEditor::fileTimeToEditTime (double fileTime) const
{
    const auto pos = clip->getPosition();
    const double speed = juce::jmax (0.01, clip->getSpeedRatio());
    return pos.getStart().inSeconds() + (fileTime - pos.getOffset().inSeconds() * speed) / speed;
}

double NoteEditor::editTimeToFileTime (double editTime) const
{
    const auto pos = clip->getPosition();
    const double speed = juce::jmax (0.01, clip->getSpeedRatio());
    return (editTime - pos.getStart().inSeconds()) * speed + pos.getOffset().inSeconds() * speed;
}

void NoteEditor::setView (double start, double length)
{
    const double total = juce::jmax (0.1, analysis.length);
    viewLength = juce::jlimit (juce::jmin (0.25, total), total, length);
    viewStart = juce::jlimit (analysis.offset, analysis.offset + total - viewLength, start);
    scrollBar.setRangeLimits (analysis.offset, analysis.offset + total, juce::dontSendNotification);
    scrollBar.setCurrentRange (viewStart, viewLength, juce::dontSendNotification);
    lastPlayheadX = -1.0f;
    repaint();
}

void NoteEditor::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    setView (newRangeStart, viewLength);
}

juce::Rectangle<float> NoteEditor::getNoteBounds (int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) notes.size()))
        return {};

    auto& n = notes[(size_t) index];
    const float h = juce::jmax (8.0f, (float) getNotesArea().getHeight() / (highMidi - lowMidi) * 0.8f);
    const float x1 = timeToX (n.start), x2 = timeToX (n.end);
    return { x1, midiToY (n.target) - h * 0.5f, juce::jmax (3.0f, x2 - x1), h };
}

int NoteEditor::noteAt (juce::Point<float> p) const
{
    int index = -1;
    zoneAt (p, index);
    return index;
}

NoteEditor::Zone NoteEditor::zoneAt (juce::Point<float> p, int& index) const
{
    index = -1;

    if (! getNotesArea().toFloat().contains (p))
        return Zone::none;

    for (int i = (int) notes.size(); --i >= 0;)
    {
        auto r = getNoteBounds (i).expanded (0.0f, 3.0f);

        if (! r.expanded (3.0f, 0.0f).contains (p))
            continue;

        index = i;
        const float edge = juce::jmin (6.0f, r.getWidth() * 0.25f);

        if (p.x <= r.getX() + edge)
            return Zone::start;

        if (p.x >= r.getRight() - edge)
            return Zone::end;

        return Zone::body;
    }

    return Zone::none;
}

juce::Array<int> NoteEditor::getTargets() const
{
    if (! selection.isEmpty())
        return selection;

    juce::Array<int> all;

    for (int i = 0; i < (int) notes.size(); ++i)
        all.add (i);

    return all;
}

//==============================================================================
void NoteEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);
    auto& edit = clip->edit;
    const int root = VocalSession::getKeyRoot (edit);
    const bool minor = VocalSession::isMinor (edit);

    g.setColour (Theme::gold);
    g.setFont (Theme::font (16.0f, true));
    g.drawText ("Accorder : "_fr + clip->getName(), 14, 6, getWidth() - 28 - 420, 22, juce::Justification::centredLeft, true);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (12.0f));
    g.drawText ("Gamme : "_fr + VocalSession::getKeyName (edit)
                + ".  Glisse une note (Alt : au cent), ses bords : début et fin. Alt + clic : couper, G : recoller, "
                  "double-clic : sur la gamme, flèches : un demi-ton, N : écouter, O : comparer à l'origine, espace : lecture. "
                  "Molette : avancer, Cmd + molette : zoom."_fr,
                14, 28, getWidth() - 28, 18, juce::Justification::centredLeft, true);

    auto ruler = getRulerArea();
    auto area = getNotesArea();
    g.setColour (Theme::surface2);
    g.fillRect (ruler);
    g.setColour (Theme::lane);
    g.fillRect (area);

    // Lignes des demi-tons : celles de la gamme plus claires, avec leur nom à gauche
    for (int m = (int) std::ceil (lowMidi); m <= (int) std::floor (highMidi); ++m)
    {
        const int pc = ((m % 12) + 12) % 12;
        const bool inScale = PitchCorrectPlugin::nearestNoteInScale ((float) m, root, minor ? PitchCorrectPlugin::minor : PitchCorrectPlugin::major) == m;
        const float y = midiToY ((float) m);
        g.setColour (inScale ? juce::Colour (0xff25272c) : juce::Colour (0xff18191c));
        g.fillRect ((float) area.getX(), y - 0.5f, (float) area.getWidth(), 1.0f);

        if (inScale || pc == 0)
        {
            g.setColour (pc == root ? Theme::gold : (inScale ? Theme::textDim : Theme::textFaint));
            g.setFont (Theme::font (11.0f, pc == root));
            g.drawText (Tuning::noteName ((float) m), 2, (int) y - 7, 56, 14, juce::Justification::centredRight, false);
        }
    }

    // La règle : le temps du morceau
    {
        static const double steps[] = { 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0 };
        double step = 60.0;

        for (auto s : steps)
        {
            if (s / viewLength * area.getWidth() >= 70.0)
            {
                step = s;
                break;
            }
        }

        g.setFont (Theme::font (10.5f));
        const double editStart = fileTimeToEditTime (viewStart);
        const double editEnd = fileTimeToEditTime (viewStart + viewLength);

        for (double t = std::ceil (editStart / step) * step; t <= editEnd; t += step)
        {
            const float x = timeToX (editTimeToFileTime (t));
            g.setColour (Theme::textFaint);
            g.fillRect (x, (float) ruler.getBottom() - 5.0f, 1.0f, 5.0f);
            g.setColour (juce::Colour (0xff1c1d21));
            g.fillRect (x, (float) area.getY(), 1.0f, (float) area.getHeight());

            const int minutes = (int) (t / 60.0);
            const double seconds = t - minutes * 60.0;
            const auto text = juce::String (minutes) + ":" + (seconds < 10.0 ? "0" : "") + juce::String (seconds, step < 1.0 ? 1 : 0);
            g.setColour (Theme::textDim);
            g.drawText (text, (int) x + 3, ruler.getY(), 60, ruler.getHeight() - 2, juce::Justification::centredLeft, false);
        }
    }

    if (! ready)
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (15.0f));
        g.drawText ("Analyse de la prise... " + juce::String (juce::roundToInt (progress.load() * 100.0f)) + " %",
                    area, juce::Justification::centred, false);
        return;
    }

    g.saveState();
    g.reduceClipRegion (area);

    // La hauteur chantée (gris) et corrigée (or), seulement dans la partie visible
    const int k0 = juce::jmax (0, (int) ((viewStart - analysis.offset) / Tuning::frameSeconds) - 1);
    const int k1 = juce::jmin ((int) analysis.frames.size(), (int) ((viewStart + viewLength - analysis.offset) / Tuning::frameSeconds) + 2);
    juce::Path sung, corrected;
    bool open = false;
    size_t ni = 0;

    for (int k = k0; k < k1; ++k)
    {
        const auto& f = analysis.frames[(size_t) k];

        if (f.midi < 0.0f)
        {
            open = false;
            continue;
        }

        while (ni < notes.size() && notes[ni].end <= f.time)
            ++ni;

        const bool inNote = ni < notes.size() && f.time >= notes[ni].start;
        const float c = inNote ? Tuning::correctedMidi (notes[ni], f.midi) : f.midi;
        const float x = timeToX (f.time);

        if (open)
        {
            sung.lineTo (x, midiToY (f.midi));
            corrected.lineTo (x, midiToY (c));
        }
        else
        {
            sung.startNewSubPath (x, midiToY (f.midi));
            corrected.startNewSubPath (x, midiToY (c));
        }

        open = true;
    }

    g.setColour (Theme::textFaint);
    g.strokePath (sung, juce::PathStrokeType (1.0f));

    // Les notes
    for (int i = 0; i < (int) notes.size(); ++i)
    {
        auto& n = notes[(size_t) i];

        if (n.end < viewStart || n.start > viewStart + viewLength)
            continue;

        auto r = getNoteBounds (i);
        const bool selected = selection.contains (i);

        if (std::abs (n.target - n.detected) > 0.005f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.28f));
            g.drawRoundedRectangle (r.withY (midiToY (n.detected) - r.getHeight() * 0.5f), 4.0f, 1.0f);
        }

        // Le volume se voit à l'intensité de la couleur
        const float level = juce::jlimit (0.35f, 1.0f, 0.95f + n.gainDb / 40.0f);
        g.setColour ((selected ? Theme::goldBright : Theme::gold).withAlpha ((n.isCorrected() ? 0.95f : 0.62f) * level));
        g.fillRoundedRectangle (r, 4.0f);

        if (selected)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r, 4.0f, 1.4f);
        }

        if (r.getWidth() > 34.0f)
        {
            const int cents = juce::roundToInt ((n.target - (float) juce::roundToInt (n.target)) * 100.0f);
            auto text = Tuning::noteName (n.target) + (cents != 0 ? juce::String (" ") + (cents > 0 ? "+" : "") + juce::String (cents) : juce::String());

            if (std::abs (n.gainDb) > 0.01f && r.getWidth() > 90.0f)
                text << "  " << (n.gainDb > 0.0f ? "+" : "") << juce::String (n.gainDb, 1) << " dB";

            g.setColour (juce::Colours::black);
            g.setFont (Theme::font (10.5f, true));
            g.drawText (text, r.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
        }
    }

    g.setColour (Theme::goldBright.withAlpha (0.9f));
    g.strokePath (corrected, juce::PathStrokeType (1.4f));

    if (notes.empty())
    {
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (14.0f));
        g.drawText ("Aucune note trouvée dans ce clip (pas de voix chantée ?)"_fr, area, juce::Justification::centred, false);
    }

    g.restoreState();

    // Le curseur de lecture
    const auto pos = editTimeToFileTime (clip->edit.getTransport().getPosition().inSeconds());

    if (pos >= viewStart && pos <= viewStart + viewLength)
    {
        const float x = timeToX (pos);
        g.setColour (Theme::text.withAlpha (0.85f));
        g.fillRect (x - 0.5f, (float) ruler.getY(), 1.5f, (float) (area.getBottom() - ruler.getY()));
    }
}

void NoteEditor::resized()
{
    statusLabel.setBounds (getWidth() - 14 - 420, 6, 420, 22);

    auto row1 = getLocalBounds().withTrimmedTop (52).removeFromTop (32).reduced (14, 2);
    quantiseButton.setBounds (row1.removeFromLeft (140));
    row1.removeFromLeft (6);
    resetButton.setBounds (row1.removeFromLeft (110));
    row1.removeFromLeft (14);
    splitButton.setBounds (row1.removeFromLeft (72));
    row1.removeFromLeft (6);
    glueButton.setBounds (row1.removeFromLeft (80));
    row1.removeFromLeft (14);
    harmonyButton.setBounds (row1.removeFromLeft (100));
    row1.removeFromLeft (6);
    midiButton.setBounds (row1.removeFromLeft (70));
    applyButton.setBounds (row1.removeFromRight (160));
    row1.removeFromRight (6);
    listenButton.setBounds (row1.removeFromRight (80));
    row1.removeFromRight (6);
    revertButton.setBounds (row1.removeFromRight (120));

    auto row2 = getLocalBounds().withTrimmedTop (88).removeFromTop (30).reduced (14, 3);
    const int block = row2.getWidth() / 4;

    auto place = [&row2, block] (juce::Label& label, juce::Slider& slider, int labelWidth)
    {
        auto b = row2.removeFromLeft (block);
        label.setBounds (b.removeFromLeft (labelWidth));
        slider.setBounds (b.withTrimmedRight (14));
    };

    place (amountLabel, amountSlider, 118);
    place (straightenLabel, straightenSlider, 108);
    place (gainLabel, gainSlider, 56);
    place (glideLabel, glideSlider, 76);

    auto row3 = getLocalBounds().withTrimmedTop (122).removeFromTop (30).reduced (14, 2);
    startButton.setBounds (row3.removeFromLeft (36));
    row3.removeFromLeft (6);
    playButton.setBounds (row3.removeFromLeft (80));
    row3.removeFromLeft (6);
    loopButton.setBounds (row3.removeFromLeft (70));
    row3.removeFromLeft (10);
    timeLabel.setBounds (row3.removeFromLeft (110));
    liveButton.setBounds (row3.removeFromRight (160));
    row3.removeFromRight (6);
    compareButton.setBounds (row3.removeFromRight (110));
    row3.removeFromRight (6);
    noteListenButton.setBounds (row3.removeFromRight (150));

    auto area = getNotesArea();
    scrollBar.setBounds (area.getX(), area.getBottom() + 6, area.getWidth(), 12);
    setView (viewStart, viewLength);
}

//==============================================================================
void NoteEditor::selectNote (int index, bool add)
{
    if (! add)
        selection.clear();

    if (juce::isPositiveAndBelow (index, (int) notes.size()))
    {
        if (add && selection.contains (index))
            selection.removeFirstMatchingValue (index);
        else
            selection.addIfNotAlreadyThere (index);
    }

    selection.sort();
    updateSlidersFromSelection();
    updateButtons();
    repaint();
}

void NoteEditor::selectAll()
{
    selection.clear();

    for (int i = 0; i < (int) notes.size(); ++i)
        selection.add (i);

    updateSlidersFromSelection();
    updateButtons();
    repaint();
}

void NoteEditor::clearSelection()
{
    selection.clear();
    updateButtons();
    repaint();
}

void NoteEditor::quantiseSelection()
{
    auto& edit = clip->edit;
    const float amount = (float) amountSlider.getValue() * 0.01f;
    const auto targets = getTargets();

    for (int i : targets)
    {
        auto& n = notes[(size_t) i];
        n.target = Tuning::quantisedTarget (n.detected, VocalSession::getKeyRoot (edit), VocalSession::isMinor (edit), amount);
    }

    markChanged();
    message (juce::String (targets.size()) + (targets.size() > 1 ? " notes calées"_fr : " note calée"_fr)
             + " sur la gamme " + VocalSession::getKeyName (edit) + ".");
}

void NoteEditor::straightenSelection (float amount01)
{
    for (int i : getTargets())
        notes[(size_t) i].straighten = juce::jlimit (0.0f, 1.0f, amount01);

    straightenSlider.setValue (amount01 * 100.0f, juce::dontSendNotification);
    markChanged();
}

void NoteEditor::setSelectionGain (float db)
{
    for (int i : getTargets())
        notes[(size_t) i].gainDb = juce::jlimit (-24.0f, 12.0f, db);

    gainSlider.setValue (db, juce::dontSendNotification);
    markChanged();
}

void NoteEditor::setGlide (float ms)
{
    glideMs = juce::jlimit (Tuning::minGlideMs, Tuning::maxGlideMs, ms);
    glideSlider.setValue (glideMs, juce::dontSendNotification);
    markChanged();
}

void NoteEditor::transposeSelection (float semitones, bool toWholeSemitone)
{
    for (int i : getTargets())
    {
        auto& n = notes[(size_t) i];
        n.target = toWholeSemitone ? std::round (n.target + semitones) : n.target + semitones;
    }

    markChanged();
}

void NoteEditor::resetSelection()
{
    for (int i : getTargets())
    {
        auto& n = notes[(size_t) i];
        n.target = n.detected;
        n.straighten = 0.0f;
        n.gainDb = 0.0f;
    }

    straightenSlider.setValue (0.0, juce::dontSendNotification);
    gainSlider.setValue (0.0, juce::dontSendNotification);
    markChanged();
}

bool NoteEditor::splitAt (int index, double fileTime)
{
    if (! Tuning::splitNote (analysis, notes, index, fileTime))
        return false;

    // Les index après la note coupée avancent d'un cran ; les deux moitiés sont choisies
    juce::Array<int> moved;

    for (int i : selection)
        moved.add (i > index ? i + 1 : i);

    selection = moved;
    selection.addIfNotAlreadyThere (index);
    selection.addIfNotAlreadyThere (index + 1);
    selection.sort();
    markChanged();
    return true;
}

void NoteEditor::splitSelection()
{
    if (selection.isEmpty())
    {
        message ("Choisis d'abord la note à couper (clic dessus), ou Alt + clic sur la note à l'endroit voulu."_fr);
        return;
    }

    const double playhead = editTimeToFileTime (clip->edit.getTransport().getPosition().inSeconds());
    auto targets = selection;
    targets.sort();
    int done = 0;

    // De la dernière à la première : les index des notes pas encore coupées ne bougent pas
    for (int k = targets.size(); --k >= 0;)
    {
        const int i = targets[k];
        const auto n = notes[(size_t) i];
        const double at = (playhead > n.start + Tuning::minNoteSeconds && playhead < n.end - Tuning::minNoteSeconds)
                            ? playhead : 0.5 * (n.start + n.end);

        if (splitAt (i, at))
            ++done;
    }

    message (done > 0 ? juce::String (done) + (done > 1 ? " notes coupées en deux."_fr : " note coupée en deux."_fr)
                      : "Cette note est trop courte pour être coupée."_fr);
}

bool NoteEditor::glueSelection()
{
    const int first = Tuning::glueNotes (analysis, notes, selection);

    if (first < 0)
    {
        message ("Choisis au moins deux notes qui se suivent (Maj + clic), puis « Recoller » (G)."_fr);
        return false;
    }

    selection.clear();
    selection.add (first);
    updateSlidersFromSelection();
    markChanged();
    message ("Notes recollées en une seule."_fr);
    return true;
}

bool NoteEditor::apply()
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get());

    if (wc == nullptr || ! ready || ! analysis.ok || clip->getParent() == nullptr)
        return false;

    wc->edit.getUndoManager().beginNewTransaction ("Accorder la prise");
    const bool ok = Tuning::applyToClip (*wc, analysis, notes, glideMs);

    if (ok)
        changed = false;

    updateButtons();
    repaint();

    message (! ok ? "La prise n'a pas pu être accordée (disque plein ou dossier protégé ?)."_fr
                  : (Tuning::isTuned (*wc) ? "Prise accordée : le clip joue la version corrigée (le fichier d'origine est gardé). Cmd+Z pour revenir."_fr
                                           : "Aucune correction : le clip joue la prise d'origine."_fr));
    return ok;
}

bool NoteEditor::revert()
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get());

    if (wc == nullptr || clip->getParent() == nullptr || ! Tuning::isTuned (*wc))
        return false;

    wc->edit.getUndoManager().beginNewTransaction ("Revenir à la prise d'origine"_fr);
    Tuning::revertToOriginal (*wc);

    if (ready && analysis.ok)
        notes = analysis.notes;

    selection.clear();
    changed = false;
    glideMs = Tuning::defaultGlideMs;
    glideSlider.setValue (glideMs, juce::dontSendNotification);
    straightenSlider.setValue (0.0, juce::dontSendNotification);
    gainSlider.setValue (0.0, juce::dontSendNotification);
    updateButtons();
    repaint();
    message ("Le clip rejoue la prise d'origine."_fr);
    return true;
}

void NoteEditor::listen()
{
    auto& transport = clip->edit.getTransport();

    if (transport.isPlaying())
    {
        transport.stop (false, false);
        return;
    }

    if (changed)
        apply();

    double from = viewStart;

    if (! selection.isEmpty() && juce::isPositiveAndBelow (selection.getFirst(), (int) notes.size()))
        from = notes[(size_t) selection.getFirst()].start;

    transport.setPosition (te::TimePosition::fromSeconds (juce::jmax (0.0, fileTimeToEditTime (from) - 0.5)));
    transport.play (false);
}

//==============================================================================
// L'écoute sans appliquer
std::pair<double, double> NoteEditor::getPassage (const juce::Array<int>& indices) const
{
    double from = std::numeric_limits<double>::max(), to = 0.0;

    for (int i : indices)
        if (juce::isPositiveAndBelow (i, (int) notes.size()))
        {
            from = juce::jmin (from, notes[(size_t) i].start);
            to = juce::jmax (to, notes[(size_t) i].end);
        }

    if (to <= from)
        return { 0.0, 0.0 };

    // Un peu d'air autour, et 10 s au plus
    from = juce::jmax (analysis.offset, from - 0.04);
    to = juce::jmin (juce::jmin (to + 0.04, from + 10.0), analysis.offset + analysis.length);
    return { from, to };
}

void NoteEditor::requestAudition (double from, double to, bool loop, bool keepPosition)
{
    if (audition == nullptr || ! ready || ! analysis.ok || to <= from)
        return;

    lastFrom = from;
    lastTo = to;
    lastLoop = loop;
    ++auditionRequests;

    const int generation = ++auditionGeneration;
    const auto notesNow = notes;
    const float glide = glideMs;
    const bool original = compareOriginal;
    float gain = 1.0f;

    if (auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        gain = juce::Decibels::decibelsToGain (wc->getGainDB());

    // Le passage est rendu à côté (quelques millisecondes) : la souris reste fluide pendant qu'on glisse
    auditionPool.addJob ([this, generation, notesNow, glide, original, from, to, loop, keepPosition, gain]
    {
        if (auditionGeneration != generation)
            return;     // une demande plus récente arrive

        juce::AudioBuffer<float> buffer;
        double rate = 0.0;
        const bool ok = original ? Tuning::readPassage (analysis, from, to, buffer, rate)
                                 : Tuning::renderPassage (analysis, notesNow, from, to, glide, buffer, rate);

        if (ok && auditionGeneration == generation && audition != nullptr)
            audition->play (std::move (buffer), rate, loop, keepPosition, gain);
    });
}

bool NoteEditor::auditionNotes (const juce::Array<int>& indices, bool loop)
{
    const auto [from, to] = getPassage (indices);

    if (to <= from)
    {
        message ("Choisis d'abord une note (clic dessus), puis N pour l'écouter."_fr);
        return false;
    }

    // Le morceau s'arrête : on n'entend que la note
    if (clip->edit.getTransport().isPlaying())
        clip->edit.getTransport().stop (false, false);

    requestAudition (from, to, loop, false);
    return true;
}

void NoteEditor::stopAudition()
{
    ++auditionGeneration;
    dragAuditioning = false;

    if (audition != nullptr)
        audition->stop();
}

void NoteEditor::setCompareOriginal (bool shouldCompare)
{
    compareOriginal = shouldCompare;
    updateButtons();

    // Ce qu'on écoute change tout de suite, au même endroit : on entend la différence
    if (audition != nullptr && audition->isPlaying())
        requestAudition (lastFrom, lastTo, lastLoop, true);

    message (compareOriginal ? "Comparaison : tu entends la prise telle qu'elle a été chantée (O pour revenir aux notes corrigées)."_fr
                             : "Tu entends les notes corrigées."_fr);
}

//==============================================================================
// Le transport
void NoteEditor::togglePlay()
{
    auto& transport = clip->edit.getTransport();

    if (transport.isPlaying())
    {
        transport.stop (false, false);
        return;
    }

    stopAudition();

    if (changed)
        apply();

    transport.play (false);
}

void NoteEditor::goToStart()
{
    double from = viewStart;

    if (! selection.isEmpty() && juce::isPositiveAndBelow (selection.getFirst(), (int) notes.size()))
        from = notes[(size_t) selection.getFirst()].start;

    clip->edit.getTransport().setPosition (te::TimePosition::fromSeconds (juce::jmax (0.0, fileTimeToEditTime (from))));
    repaint();
}

void NoteEditor::setLoopOnSelection (bool shouldLoop)
{
    auto& transport = clip->edit.getTransport();

    if (shouldLoop)
    {
        auto [from, to] = getPassage (selection);

        if (to <= from)
        {
            from = viewStart;
            to = viewStart + viewLength;
        }

        const double a = juce::jmax (0.0, fileTimeToEditTime (from) - 0.2), b = fileTimeToEditTime (to) + 0.2;
        transport.setLoopRange ({ te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) });
        transport.setPosition (te::TimePosition::fromSeconds (a));
    }

    transport.looping = shouldLoop;
    loopButton.setToggleState (shouldLoop, juce::dontSendNotification);
}

te::AudioTrack* NoteEditor::createHarmony (Tuning::Interval interval)
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get());

    if (wc == nullptr || ! ready || ! analysis.ok || clip->getParent() == nullptr)
        return nullptr;

    juce::String error;
    auto* track = Tuning::createHarmonyTrack (*wc, analysis, notes, glideMs, interval, error);

    message (track != nullptr ? "Piste « "_fr + track->getName() + " » créée sous la piste, à -4 dB. Double-clic sur son clip pour retoucher "
                                  "l'harmonie note par note. Cmd+Z pour l'enlever."_fr
                              : error);
    return track;
}

bool NoteEditor::exportMidiTo (const juce::File& file)
{
    if (! ready || ! analysis.ok)
        return false;

    const bool ok = Tuning::exportMidi (*clip, notes, file);
    message (ok ? "Notes enregistrées en MIDI : "_fr + file.getFullPathName()
                : "Le fichier MIDI n'a pas pu être enregistré."_fr);
    return ok;
}

//==============================================================================
void NoteEditor::updateCursor (juce::Point<float> p, juce::ModifierKeys mods)
{
    int index = -1;
    const auto zone = ready ? zoneAt (p, index) : Zone::none;

    if (zone == Zone::start || zone == Zone::end)
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    else if (zone == Zone::body)
        setMouseCursor (mods.isAltDown() ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::UpDownResizeCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void NoteEditor::mouseMove (const juce::MouseEvent& e)
{
    updateCursor (e.position, e.mods);
}

void NoteEditor::modifierKeysChanged (const juce::ModifierKeys& mods)
{
    if (isMouseOver())
        updateCursor (getMouseXYRelative().toFloat(), mods);
}

void NoteEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragging = false;
    dragMode = DragMode::none;
    dragNote = -1;

    if (! ready)
        return;

    // Clic dans la règle : le curseur de lecture va là
    if (getRulerArea().toFloat().contains (e.position))
    {
        clip->edit.getTransport().setPosition (te::TimePosition::fromSeconds (juce::jmax (0.0, fileTimeToEditTime (xToTime (e.position.x)))));
        repaint();
        return;
    }

    int i = -1;
    const auto zone = zoneAt (e.position, i);

    if (zone == Zone::none)
    {
        if (! e.mods.isShiftDown())
            clearSelection();

        return;
    }

    dragNote = i;
    dragStartY = e.position.y;
    dragStartTime = xToTime (e.position.x);

    if (zone == Zone::start || zone == Zone::end)
    {
        selectNote (i, false);
        dragMode = zone == Zone::start ? DragMode::start : DragMode::end;
        return;
    }

    if (e.mods.isShiftDown() || e.mods.isCommandDown())
        selectNote (i, true);
    else if (! selection.contains (i))
        selectNote (i, false);

    dragMode = DragMode::pitch;
    dragStartTargets.clear();

    for (auto& n : notes)
        dragStartTargets.push_back (n.target);
}

void NoteEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! ready || dragMode == DragMode::none || ! juce::isPositiveAndBelow (dragNote, (int) notes.size()))
        return;

    if (! dragging && e.getDistanceFromDragStart() < 4)
        return;

    dragging = true;

    if (dragMode == DragMode::start || dragMode == DragMode::end)
    {
        const auto n = notes[(size_t) dragNote];
        const double t = xToTime (e.position.x);

        if (dragMode == DragMode::start)
            Tuning::setNoteBounds (analysis, notes, dragNote, t, n.end);
        else
            Tuning::setNoteBounds (analysis, notes, dragNote, n.start, t);

        markChanged();
        return;
    }

    if (selection.isEmpty() || dragStartTargets.size() != notes.size())
        return;

    const float semis = yToMidi (e.position.y) - yToMidi (dragStartY);

    for (int i : selection)
    {
        const float t = dragStartTargets[(size_t) i] + semis;
        notes[(size_t) i].target = e.mods.isAltDown() ? t : std::round (t);    // au demi-ton, ou au cent avec Alt
    }

    markChanged();

    // On entend la note bouger : elle tourne en boucle pendant qu'on la tient, et change de hauteur en direct
    if (liveAudition && ! clip->edit.getTransport().isPlaying())
    {
        const float target = notes[(size_t) dragNote].target;

        if (! dragAuditioning)
        {
            dragAuditioning = true;
            lastAuditionTarget = target;
            const auto [from, to] = getPassage ({ dragNote });
            requestAudition (from, to, true, false);
        }
        else if (std::abs (target - lastAuditionTarget) > 0.009f)
        {
            lastAuditionTarget = target;
            requestAudition (lastFrom, lastTo, true, true);
        }
    }
}

void NoteEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragAuditioning)
        stopAudition();

    // Alt + clic (sans glisser) sur une note : la couper là
    if (! dragging && dragMode == DragMode::pitch && e.mods.isAltDown() && juce::isPositiveAndBelow (dragNote, (int) notes.size()))
    {
        if (splitAt (dragNote, dragStartTime))
            message ("Note coupée en deux. « Recoller » (G) pour la remettre d'un seul morceau."_fr);
        else
            message ("Trop près du bord de la note pour la couper."_fr);
    }
    else if (dragging && dragMode == DragMode::pitch && ! selection.isEmpty())
    {
        auto& n = notes[(size_t) selection.getFirst()];
        message ((selection.size() > 1 ? juce::String (selection.size()) + " notes déplacées. "_fr : juce::String())
                 + Tuning::noteName (n.detected) + " chanté devient "_fr + Tuning::noteName (n.target)
                 + ". « Appliquer à la prise » ou « Écouter » pour l'entendre."_fr);
    }
    else if (dragging && (dragMode == DragMode::start || dragMode == DragMode::end))
    {
        message ("Début et fin de la note changés : la correction s'applique sur cette nouvelle durée."_fr);
    }

    dragging = false;
    dragMode = DragMode::none;
}

void NoteEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    int i = -1;

    if (zoneAt (e.position, i) != Zone::body || e.mods.isAltDown())
        return;

    auto& edit = clip->edit;
    auto& n = notes[(size_t) i];
    n.target = Tuning::quantisedTarget (n.detected, VocalSession::getKeyRoot (edit), VocalSession::isMinor (edit), 1.0f);
    selectNote (i, false);
    markChanged();
}

void NoteEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! ready)
        return;

    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const double factor = std::pow (2.0, -(double) w.deltaY * 2.0);
        const double anchor = xToTime (e.position.x);
        setView (anchor - (anchor - viewStart) * factor, viewLength * factor);
        return;
    }

    const float delta = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : -w.deltaY;
    setView (viewStart + delta * viewLength * 0.5, viewLength);
}

void NoteEditor::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    if (! ready || scale <= 0.0f)
        return;

    const double factor = 1.0 / scale;
    const double anchor = xToTime (e.position.x);
    setView (anchor - (anchor - viewStart) * factor, viewLength * factor);
}

bool NoteEditor::keyPressed (const juce::KeyPress& key)
{
    if (ready)
    {
        const auto mods = key.getModifiers();
        const bool alt = mods.isAltDown();

        if ((key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)) && ! mods.isCommandDown())
        {
            const float sign = key.isKeyCode (juce::KeyPress::upKey) ? 1.0f : -1.0f;
            transposeSelection (sign * (alt ? 0.1f : 1.0f), ! alt);

            // La note s'entend à sa nouvelle hauteur
            if (liveAudition && ! clip->edit.getTransport().isPlaying() && ! selection.isEmpty())
                requestAudition (getPassage (selection).first, getPassage (selection).second, false, false);

            return true;
        }

        if (key == juce::KeyPress ('n', juce::ModifierKeys::noModifiers, 0))
        {
            auditionNotes (selection);
            return true;
        }

        if (key == juce::KeyPress ('o', juce::ModifierKeys::noModifiers, 0))
        {
            setCompareOriginal (! compareOriginal);
            return true;
        }

        if (key == juce::KeyPress::spaceKey && audition != nullptr && audition->isPlaying())
        {
            stopAudition();     // la barre d'espace arrête d'abord l'écoute de la note
            return true;
        }

        if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            selectAll();
            return true;
        }

        if (key == juce::KeyPress ('g', juce::ModifierKeys::noModifiers, 0))
        {
            glueSelection();
            return true;
        }

        if (key == juce::KeyPress::escapeKey && ! selection.isEmpty())
        {
            clearSelection();
            return true;
        }

        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            resetSelection();
            return true;
        }

        if (key == juce::KeyPress::returnKey)
        {
            apply();
            return true;
        }
    }

    // Les autres raccourcis du studio marchent aussi ici (barre d'espace, Cmd+Z...)
    if (AppCommands::manager != nullptr)
        return AppCommands::manager->getKeyMappings()->keyPressed (key, this);

    return false;
}
