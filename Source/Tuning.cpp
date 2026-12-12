#include "Tuning.h"
#include "PitchCorrect.h"

namespace Tuning
{

static const juce::Identifier originalSourceID ("docartOriginalSource"), tuningNotesID ("docartTuningNotes");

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

    // Une mesure isolée qui saute de plus d'une demi-octave par rapport à ses deux voisines est une erreur
    for (size_t i = 1; i + 1 < a.frames.size(); ++i)
    {
        auto& f = a.frames[i];
        const auto& p = a.frames[i - 1];
        const auto& n = a.frames[i + 1];

        if (f.midi >= 0.0f && p.midi >= 0.0f && n.midi >= 0.0f
             && std::abs (f.midi - p.midi) > 6.0f && std::abs (f.midi - n.midi) > 6.0f)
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
juce::String notesToString (const std::vector<Note>& notes)
{
    juce::StringArray parts;

    for (auto& n : notes)
        parts.add (juce::String (n.start, 4) + " " + juce::String (n.end, 4) + " " + juce::String (n.detected, 4)
                   + " " + juce::String (n.target, 4) + " " + juce::String (n.straighten, 3));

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

        if (n.end > n.start)
            notes.push_back (n);
    }

    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    return notes;
}

std::vector<Note> getSavedNotes (const te::Clip& c)
{
    return notesFromString (c.state.getProperty (tuningNotesID).toString());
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

    std::sort (result.begin(), result.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    return result;
}

//==============================================================================
bool render (const Analysis& a, const std::vector<Note>& notesIn, const juce::File& dest)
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
    std::sort (notes.begin(), notes.end(), [] (const Note& x, const Note& y) { return x.start < y.start; });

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

    const auto segStart = juce::jlimit ((juce::int64) 0, total, (juce::int64) ((a.offset - 0.1) * sr));
    const auto segEnd = juce::jlimit (segStart, total, (juce::int64) ((a.offset + a.length + 0.6) * sr));
    const int segLen = (int) (segEnd - segStart);

    if (! copyRange (0, segStart))
        return false;

    if (segLen > 0)
    {
        juce::AudioBuffer<float> in (numChannels, segLen), out (numChannels, segLen);
        reader->read (&in, 0, segLen, segStart, true, true);

        // Le décalage voulu (en demi-tons) et la période de la voix, mesure par mesure...
        const int numFrames = (int) a.frames.size();
        std::vector<float> frameShift ((size_t) numFrames, 0.0f), framePeriod ((size_t) numFrames, 0.0f);
        size_t ni = 0;

        for (int k = 0; k < numFrames; ++k)
        {
            const auto& f = a.frames[(size_t) k];

            while (ni < notes.size() && notes[ni].end <= f.time)
                ++ni;

            if (ni < notes.size() && f.time >= notes[ni].start)
            {
                const auto& n = notes[ni];
                const float d = f.midi >= 0.0f ? f.midi : n.detected;
                frameShift[(size_t) k] = correctedMidi (n, d) - d;
            }

            if (f.midi >= 0.0f)
                framePeriod[(size_t) k] = (float) (sr / (440.0 * std::pow (2.0, (f.midi - 69.0) / 12.0)));
        }

        // ... puis échantillon par échantillon (le décalage glisse en 5 ms d'une note à l'autre)
        std::vector<float> shift ((size_t) segLen, 0.0f), period ((size_t) segLen, 0.0f);
        float smooth = 0.0f;
        const float smoothCoeff = std::exp (-1.0f / (0.005f * (float) sr));

        for (int i = 0; i < segLen; ++i)
        {
            const double t = (double) (segStart + i) / sr;
            const int k = (int) std::floor ((t - a.offset) / frameSeconds + 0.5);
            float target = 0.0f;

            if (k >= 0 && k < numFrames)
            {
                target = frameShift[(size_t) k];
                period[(size_t) i] = framePeriod[(size_t) k];
            }

            smooth = smoothCoeff * smooth + (1.0f - smoothCoeff) * target;

            if (target == 0.0f && std::abs (smooth) < 1.0e-4f)
                smooth = 0.0f;

            shift[(size_t) i] = smooth;
        }

        // Changement de hauteur par recollage au rythme de la voix : on lit plus vite (plus aigu) ou plus
        // lentement (plus grave), et quand la lecture prend trop d'avance ou de retard, on saute d'un nombre
        // entier de périodes (fondu d'une période). Sans correction, le son est recopié à l'identique.
        const double maxDrift = 0.020 * sr, jumpMin = 0.015 * sr;
        const int realignLength = juce::roundToInt (0.005 * sr);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* x = in.getReadPointer (ch);
            float* y = out.getWritePointer (ch);

            auto readAt = [x, segLen] (double pos)
            {
                const auto i0 = (int) std::floor (pos);
                const float f = (float) (pos - (double) i0);
                auto at = [x, segLen] (int k) { return k < 0 || k >= segLen ? 0.0f : x[k]; };

                if (f == 0.0f)
                    return at (i0);

                const float y0 = at (i0 - 1), y1 = at (i0), y2 = at (i0 + 1), y3 = at (i0 + 2);
                const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                return ((c3 * f + c2) * f + c1) * f + y1;
            };

            double r = 0.0, rB = 0.0;
            bool fading = false;
            float fade = 0.0f, fadeStep = 0.0f;

            for (int i = 0; i < segLen; ++i)
            {
                const double ratio = std::exp2 ((double) shift[(size_t) i] / 12.0);
                float v = readAt (r);

                if (fading)
                {
                    v = (1.0f - fade) * v + fade * readAt (rB);
                    rB += ratio;
                }

                y[i] = v;
                r += ratio;

                if (fading)
                {
                    fade += fadeStep;

                    if (fade >= 1.0f)
                    {
                        fading = false;
                        r = rB;
                    }

                    continue;
                }

                const double drift = (double) (i + 1) - r;      // > 0 : la lecture est en retard ; < 0 : en avance
                const double p = (double) period[(size_t) i];

                if (std::abs (drift) > maxDrift)
                {
                    const double jump = p > 0.0 ? std::ceil (jumpMin / p) * p : jumpMin;
                    rB = drift > 0.0 ? r + jump : r - jump;
                    fadeStep = 1.0f / (float) (p > 0.0 ? juce::jlimit (64, 2048, juce::roundToInt (p)) : 256);
                    fade = 0.0f;
                    fading = true;
                }
                else if (p == 0.0 && shift[(size_t) i] == 0.0f && std::abs (drift) >= 0.001)
                {
                    // Hors des notes corrigées, sur un passage sans voix : on se recale exactement
                    rB = (double) (i + 1);
                    fadeStep = 1.0f / (float) realignLength;
                    fade = 0.0f;
                    fading = true;
                }
            }
        }

        if (! writer->writeFromAudioSampleBuffer (out, 0, segLen))
            return false;
    }

    if (! copyRange (segEnd, total))
        return false;

    writer.reset();
    return dest.existsAsFile();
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

bool applyToClip (te::WaveAudioClip& clip, const Analysis& a, const std::vector<Note>& notes)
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

    if (! render (a, notes, dest))
    {
        dest.deleteFile();
        return false;
    }

    auto* um = &clip.edit.getUndoManager();

    if (! isTuned (clip))
        clip.state.setProperty (originalSourceID, clip.getSourceFileReference().source.get(), um);

    clip.state.setProperty (tuningNotesID, notesToString (notes), um);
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

    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        Lanes::tidyTrack (*t);

    return true;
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
    style (resetButton, "Comme chanté"_fr, "Remet les notes choisies (ou toutes) comme elles ont été chantées"_fr);
    style (revertButton, "Prise d'origine", "Le clip rejoue la prise d'origine (les corrections sont enlevées)"_fr);
    style (listenButton, "Écouter"_fr, "Applique les corrections et écoute à partir de la note choisie (barre d'espace : lecture / stop)"_fr);
    style (applyButton, "Appliquer à la prise"_fr, "Le clip joue la version accordée (le fichier d'origine est gardé ; Cmd+Z pour revenir)"_fr, true);

    quantiseButton.onClick = [this] { quantiseSelection(); };
    resetButton.onClick = [this] { resetSelection(); };
    revertButton.onClick = [this] { revert(); };
    listenButton.onClick = [this] { listen(); };
    applyButton.onClick = [this] { apply(); };

    amountSlider.setRange (0.0, 100.0, 1.0);
    amountSlider.setValue (100.0, juce::dontSendNotification);
    amountSlider.setTextValueSuffix (" %");
    amountSlider.setTooltip ("De combien « Caler sur la gamme » rapproche les notes de la bonne hauteur (100 % = juste sur la note)"_fr);
    straightenSlider.setRange (0.0, 100.0, 1.0);
    straightenSlider.setValue (0.0, juce::dontSendNotification);
    straightenSlider.setTextValueSuffix (" %");
    straightenSlider.setTooltip ("Lisse le vibrato et les petites variations des notes choisies (ou de toutes) : 100 % = note toute droite");
    straightenSlider.onValueChange = [this] { straightenSelection ((float) straightenSlider.getValue() * 0.01f); };

    amountLabel.setText ("Intensité du calage"_fr, juce::dontSendNotification);
    straightenLabel.setText ("Lisser le vibrato", juce::dontSendNotification);

    for (auto* l : { &amountLabel, &straightenLabel, &statusLabel })
    {
        l->setColour (juce::Label::textColourId, Theme::textDim);
        l->setFont (Theme::font (12.0f));
        addAndMakeVisible (*l);
    }

    statusLabel.setJustificationType (juce::Justification::centredRight);

    for (auto* s : { &amountSlider, &straightenSlider })
    {
        s->setColour (juce::Slider::thumbColourId, Theme::gold);
        s->setColour (juce::Slider::trackColourId, Theme::goldDim);
        s->setColour (juce::Slider::textBoxTextColourId, Theme::text);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 20);
        s->setWantsKeyboardFocus (false);
        addAndMakeVisible (*s);
    }

    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
    scrollBar.setColour (juce::ScrollBar::thumbColourId, Theme::surface4);
    addAndMakeVisible (scrollBar);

    setWantsKeyboardFocus (true);
    updateButtons();
    setSize (1040, 640);
    startTimerHz (25);
}

NoteEditor::~NoteEditor()
{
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
    quantiseButton.setEnabled (hasNotes);
    resetButton.setEnabled (hasNotes);
    straightenSlider.setEnabled (hasNotes);
    amountSlider.setEnabled (hasNotes);
    listenButton.setEnabled (ready && analysis.ok);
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
                         + (changed ? juce::String ("  -  pas encore appliqué"_fr) : juce::String()),
                         juce::dontSendNotification);
}

//==============================================================================
juce::Rectangle<int> NoteEditor::getRulerArea() const
{
    return { 64, 124, juce::jmax (10, getWidth() - 64 - 10), 18 };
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
    if (! getNotesArea().toFloat().contains (p))
        return -1;

    for (int i = (int) notes.size(); --i >= 0;)
        if (getNoteBounds (i).expanded (1.0f, 3.0f).contains (p))
            return i;

    return -1;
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
    g.drawText ("Accorder : "_fr + clip->getName(), 14, 6, getWidth() - 28, 22, juce::Justification::centredLeft, true);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (12.0f));
    g.drawText ("Gamme de la session : "_fr + VocalSession::getKeyName (edit)
                + ".  Glisse une note vers le haut ou le bas (Alt : au cent près), double-clic : sur la gamme, "
                  "flèches : un demi-ton. Molette : avancer, Cmd + molette : zoom."_fr,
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
            if (s / viewLength * area.getWidth() >= 70.0) { step = s; break; }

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

        g.setColour ((selected ? Theme::goldBright : Theme::gold).withAlpha (n.isCorrected() ? 0.95f : 0.62f));
        g.fillRoundedRectangle (r, 4.0f);

        if (selected)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r, 4.0f, 1.4f);
        }

        if (r.getWidth() > 34.0f)
        {
            const int cents = juce::roundToInt ((n.target - (float) juce::roundToInt (n.target)) * 100.0f);
            g.setColour (juce::Colours::black);
            g.setFont (Theme::font (10.5f, true));
            g.drawText (Tuning::noteName (n.target) + (cents != 0 ? juce::String (" ") + (cents > 0 ? "+" : "") + juce::String (cents) : juce::String()),
                        r.reduced (4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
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
    auto row1 = getLocalBounds().withTrimmedTop (52).removeFromTop (32).reduced (14, 2);
    quantiseButton.setBounds (row1.removeFromLeft (150));
    row1.removeFromLeft (8);
    resetButton.setBounds (row1.removeFromLeft (120));
    applyButton.setBounds (row1.removeFromRight (170));
    row1.removeFromRight (8);
    listenButton.setBounds (row1.removeFromRight (90));
    row1.removeFromRight (8);
    revertButton.setBounds (row1.removeFromRight (130));

    auto row2 = getLocalBounds().withTrimmedTop (88).removeFromTop (30).reduced (14, 3);
    amountLabel.setBounds (row2.removeFromLeft (120));
    amountSlider.setBounds (row2.removeFromLeft (190));
    row2.removeFromLeft (20);
    straightenLabel.setBounds (row2.removeFromLeft (110));
    straightenSlider.setBounds (row2.removeFromLeft (190));
    row2.removeFromLeft (10);
    statusLabel.setBounds (row2);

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

    if (! selection.isEmpty())
        straightenSlider.setValue (notes[(size_t) selection.getFirst()].straighten * 100.0f, juce::dontSendNotification);

    repaint();
}

void NoteEditor::selectAll()
{
    selection.clear();

    for (int i = 0; i < (int) notes.size(); ++i)
        selection.add (i);

    repaint();
}

void NoteEditor::clearSelection()
{
    selection.clear();
    repaint();
}

void NoteEditor::quantiseSelection()
{
    auto& edit = clip->edit;
    const float amount = (float) amountSlider.getValue() * 0.01f;

    for (int i : getTargets())
    {
        auto& n = notes[(size_t) i];
        n.target = Tuning::quantisedTarget (n.detected, VocalSession::getKeyRoot (edit), VocalSession::isMinor (edit), amount);
    }

    markChanged();
    message (juce::String (getTargets().size()) + (getTargets().size() > 1 ? " notes calées"_fr : " note calée"_fr)
             + " sur la gamme " + VocalSession::getKeyName (edit) + ".");
}

void NoteEditor::straightenSelection (float amount01)
{
    for (int i : getTargets())
        notes[(size_t) i].straighten = juce::jlimit (0.0f, 1.0f, amount01);

    straightenSlider.setValue (amount01 * 100.0f, juce::dontSendNotification);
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
        notes[(size_t) i].target = notes[(size_t) i].detected;
        notes[(size_t) i].straighten = 0.0f;
    }

    straightenSlider.setValue (0.0, juce::dontSendNotification);
    markChanged();
}

bool NoteEditor::apply()
{
    auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get());

    if (wc == nullptr || ! ready || ! analysis.ok || clip->getParent() == nullptr)
        return false;

    wc->edit.getUndoManager().beginNewTransaction ("Accorder la prise");
    const bool ok = Tuning::applyToClip (*wc, analysis, notes);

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

    for (auto& n : notes)
    {
        n.target = n.detected;
        n.straighten = 0.0f;
    }

    if (ready && analysis.ok)
        notes = analysis.notes;

    changed = false;
    straightenSlider.setValue (0.0, juce::dontSendNotification);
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

    if (! selection.isEmpty())
        from = notes[(size_t) selection.getFirst()].start;

    transport.setPosition (te::TimePosition::fromSeconds (juce::jmax (0.0, fileTimeToEditTime (from) - 0.5)));
    transport.play (false);
}

//==============================================================================
void NoteEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragging = false;

    if (! ready)
        return;

    // Clic dans la règle : le curseur de lecture va là
    if (getRulerArea().toFloat().contains (e.position))
    {
        clip->edit.getTransport().setPosition (te::TimePosition::fromSeconds (juce::jmax (0.0, fileTimeToEditTime (xToTime (e.position.x)))));
        repaint();
        return;
    }

    const int i = noteAt (e.position);

    if (i < 0)
    {
        if (! e.mods.isShiftDown())
            clearSelection();

        return;
    }

    if (e.mods.isShiftDown() || e.mods.isCommandDown())
        selectNote (i, true);
    else if (! selection.contains (i))
        selectNote (i, false);

    dragStartY = e.position.y;
    dragStartTargets.clear();

    for (auto& n : notes)
        dragStartTargets.push_back (n.target);
}

void NoteEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! ready || selection.isEmpty() || dragStartTargets.size() != notes.size())
        return;

    if (! dragging && e.getDistanceFromDragStart() < 4)
        return;

    dragging = true;
    const float semis = yToMidi (e.position.y) - yToMidi (dragStartY);

    for (int i : selection)
    {
        const float t = dragStartTargets[(size_t) i] + semis;
        notes[(size_t) i].target = e.mods.isAltDown() ? t : std::round (t);    // au demi-ton, ou au cent avec Alt
    }

    markChanged();
}

void NoteEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging && ! selection.isEmpty())
    {
        auto& n = notes[(size_t) selection.getFirst()];
        message ((selection.size() > 1 ? juce::String (selection.size()) + " notes déplacées. "_fr : juce::String())
                 + Tuning::noteName (n.detected) + " chanté devient "_fr + Tuning::noteName (n.target)
                 + ". « Appliquer à la prise » ou « Écouter » pour l'entendre."_fr);
    }

    dragging = false;
}

void NoteEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = noteAt (e.position);

    if (i < 0)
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
        const bool alt = key.getModifiers().isAltDown();

        if (key.isKeyCode (juce::KeyPress::upKey) && ! key.getModifiers().isCommandDown())
        {
            transposeSelection (alt ? 0.1f : 1.0f, ! alt);
            return true;
        }

        if (key.isKeyCode (juce::KeyPress::downKey) && ! key.getModifiers().isCommandDown())
        {
            transposeSelection (alt ? -0.1f : -1.0f, ! alt);
            return true;
        }

        if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            selectAll();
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
