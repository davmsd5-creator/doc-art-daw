// =============================================================================
//  Test automatique de la V4, étape 1 : aligner une doublure sur le lead
//  Un « lead » de 3 notes et une « doublure » des mêmes notes, mais en retard
//  ou en avance (+80 ms, -50 ms, +60 ms). Après l'alignement, chaque note de la
//  doublure commence en même temps que celle du lead, à la même hauteur ; à
//  50 %, à mi-chemin. Le fichier d'origine n'est pas touché ; annuler, rétablir,
//  annuler l'alignement, sauvegarde.
// =============================================================================

#include "SelfTestKit.h"
#include "Align.h"
#include "Tuning.h"

using namespace SelfTestKit;

namespace
{
    struct AlignTestState
    {
        te::EditItemID leadID, doubleID, clipID;
        juce::File lead, dbl;
        juce::String originalSource;
        juce::int64 originalSize = 0;
        double leadOnsets[3] {};
        int renders = 0;
    };

    struct Part
    {
        double frequency, seconds;
        float amplitude;
    };

    /** Des notes riches (3 harmoniques) avec des fondus de 10 ms, séparées par du silence (amplitude 0). */
    bool writeParts (const juce::File& f, const std::vector<Part>& parts)
    {
        constexpr double sr = 44100.0;
        int total = 0;

        for (auto& p : parts)
            total += (int) (p.seconds * sr);

        juce::AudioBuffer<float> b (1, total);
        b.clear();
        int pos = 0;

        for (auto& p : parts)
        {
            const int n = (int) (p.seconds * sr);

            if (p.amplitude > 0.0f)
            {
                double phase = 0.0;
                const int fade = (int) (0.01 * sr);

                for (int i = 0; i < n; ++i)
                {
                    phase += juce::MathConstants<double>::twoPi * p.frequency / sr;
                    const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
                    const float v = (float) (std::sin (phase) + 0.3 * std::sin (2.0 * phase) + 0.15 * std::sin (3.0 * phase));
                    b.setSample (0, pos + i, p.amplitude * env * v / 1.15f);
                }
            }

            pos += n;
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    /** Le premier instant entre t1 et t2 où le son dépasse `threshold` (-1 : jamais). */
    double onsetBetween (te::Engine& engine, const juce::File& f, double t1, double t2, float threshold = 0.05f)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

        if (reader == nullptr)
            return -1.0;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const int n = (int) ((t2 - t1) * reader->sampleRate);
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, s1, true, true);

        for (int i = 0; i < n; ++i)
            if (std::abs (b.getSample (0, i)) > threshold)
                return t1 + i / reader->sampleRate;

        return -1.0;
    }

    juce::String ms (double seconds)     { return juce::String (juce::roundToInt (seconds * 1000.0)) + " ms"; }
}

void SelfTestKit::addAlignTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<AlignTestState>();

    auto clip = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*sp->getEdit(), st->clipID)) : nullptr; };
    auto leadTrack = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->leadID) : nullptr; };
    auto hz = [] (double v) { return juce::String (v, 1) + " Hz"; };

    /** Les débuts des 3 notes dans un fichier. */
    auto onsets = [sp] (const juce::File& f, double out[3])
    {
        auto& e = sp->getEngine();
        out[0] = onsetBetween (e, f, 0.15, 0.55);
        out[1] = onsetBetween (e, f, 0.95, 1.25);
        out[2] = onsetBetween (e, f, 1.68, 1.98);
    };

    //==============================================================================
    // l1) Le lead et la doublure, chacun sur sa piste
    steps.push_back ([sp, st, check, clip, onsets] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        st->lead = folder.getChildFile ("Aligner lead.wav");
        st->dbl = folder.getChildFile ("Aligner double.wav");

        writeParts (st->lead, { { 0, 0.30, 0 }, { 440, 0.60, 0.4f }, { 0, 0.15, 0 }, { 470, 0.60, 0.4f }, { 0, 0.15, 0 }, { 330, 0.60, 0.4f }, { 0, 0.40, 0 } });
        writeParts (st->dbl, { { 0, 0.38, 0 }, { 440, 0.55, 0.35f }, { 0, 0.07, 0 }, { 470, 0.62, 0.35f }, { 0, 0.24, 0 }, { 330, 0.58, 0.35f }, { 0, 0.36, 0 } });

        auto addTrack = [&edit] (const juce::String& name, const juce::File& f, te::EditItemID& trackID) -> te::WaveAudioClip*
        {
            Tracks::NewTracks o;
            o.type = Tracks::NewType::audioMono;
            o.name = name;
            o.inputName = "-";
            o.outputToMaster = true;
            auto created = Tracks::addTracks (edit, o, nullptr);
            trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

            if (auto t = te::findAudioTrackForID (edit, trackID))
            {
                if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
                {
                    Lanes::placeNewClip (*t, *c);
                    return c.get();
                }
            }

            return nullptr;
        };

        addTrack ("Aligner lead", st->lead, st->leadID);
        auto* c = addTrack ("Aligner double", st->dbl, st->doubleID);
        st->clipID = c != nullptr ? c->itemID : te::EditItemID();

        check (c != nullptr && Align::canAlign (*c).isEmpty() && ! Align::isAligned (*c),
               "V4, étape 1 : une piste lead et une piste doublure (la doublure est en retard ou en avance)"_fr);

        if (c == nullptr)
        {
            next();
            return;
        }

        st->originalSource = c->getSourceFileReference().source.get();
        st->originalSize = st->dbl.getSize();
        const auto refs = Align::getReferenceTracks (*c);
        check (refs.contains (te::findAudioTrackForID (edit, st->leadID)) && ! refs.contains (te::findAudioTrackForID (edit, st->doubleID)),
               "« Aligner sur une autre piste » propose la piste lead (pas la piste du clip lui-même)"_fr);

        onsets (st->lead, st->leadOnsets);
        double d[3];
        onsets (st->dbl, d);
        check (std::abs (d[0] - st->leadOnsets[0] - 0.08) < 0.005 && std::abs (d[1] - st->leadOnsets[1] + 0.05) < 0.005
                 && std::abs (d[2] - st->leadOnsets[2] - 0.06) < 0.005,
               "Avant : la doublure commence "_fr + ms (d[0] - st->leadOnsets[0]) + ", " + ms (d[1] - st->leadOnsets[1]) + " et "
                 + ms (d[2] - st->leadOnsets[2]) + " après le lead"_fr);
        next();
    });

    // l2) Aligner sur le lead (force 100 %) : les notes commencent en même temps, à la même hauteur
    steps.push_back ([sp, st, check, clip, leadTrack, onsets, hz, outDir] (std::function<void()> next)
    {
        auto c = clip();
        auto* lead = leadTrack();

        if (c == nullptr || lead == nullptr)
        {
            check (false, "Les pistes de test existent"_fr);
            next();
            return;
        }

        const auto text = Align::alignClips ({ c }, *lead, 1.0f);
        c = clip();
        const auto aligned = c != nullptr ? c->getSourceFileReference().getFile() : juce::File();
        const auto audioFolder = sp->getSessionFile().getParentDirectory().getChildFile ("Audio");

        check (c != nullptr && Align::isAligned (*c) && aligned.getFileName().contains ("align") && aligned.getParentDirectory() == audioFolder
                 && Align::getReferenceName (*c) == "Aligner lead",
               "Aligner sur « Aligner lead » : le clip joue « "_fr + aligned.getFileName() + " ». Message : "_fr + text);
        check (st->dbl.getSize() == st->originalSize, "Le fichier d'origine de la doublure n'est pas touché"_fr);

        double d[3];
        onsets (aligned, d);
        const double e0 = d[0] - st->leadOnsets[0], e1 = d[1] - st->leadOnsets[1], e2 = d[2] - st->leadOnsets[2];
        check (std::abs (e0) < 0.015 && std::abs (e1) < 0.015 && std::abs (e2) < 0.015,
               "Après : chaque note de la doublure commence avec celle du lead (écarts "_fr + ms (e0) + ", " + ms (e1) + ", " + ms (e2) + ")");

        auto& e = sp->getEngine();
        const double f1 = frequencyBetween (e, aligned, 0.45, 0.75), f2 = frequencyBetween (e, aligned, 1.2, 1.5), f3 = frequencyBetween (e, aligned, 1.95, 2.25);
        check (std::abs (f1 - 440.0) < 2.0 && std::abs (f2 - 470.0) < 2.0 && std::abs (f3 - 330.0) < 2.0,
               "La hauteur ne change pas : "_fr + hz (f1) + ", " + hz (f2) + ", " + hz (f3));

        const float level = peakBetween (e, aligned, 1.2, 1.5);
        check (std::abs (level - 0.35f) < 0.04f, "Le volume de la doublure est gardé ("_fr + juce::String (level, 3) + ")");

        // Le rendu de la piste joue bien la version alignée
        auto f = outDir.getChildFile ("rendu-aligner.wav");
        renderTracks (*sp->getEdit(), { c->getTrack() }, 2.8, f, [sp, st, check, onsets, next, f] (bool)
        {
            if (sp == nullptr)
                return;

            double r[3];
            onsets (f, r);
            check (std::abs (r[1] - st->leadOnsets[1]) < 0.015, "Le rendu de la piste doublure joue la version alignée"_fr);
            next();
        });
    });

    // l3) Annuler / rétablir ; force 50 % : à mi-chemin ; annuler l'alignement ; un clip accordé est refusé
    steps.push_back ([sp, st, check, clip, leadTrack, onsets] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        auto c = clip();
        check (c != nullptr && ! Align::isAligned (*c) && c->getSourceFileReference().source.get() == st->originalSource,
               "Annuler : la doublure rejoue la prise d'origine"_fr);

        sp->getCommandManager().invokeDirectly (CommandIDs::redo, false);
        c = clip();
        check (c != nullptr && Align::isAligned (*c), "Rétablir : la version alignée revient"_fr);

        // À 50 % (depuis la prise d'origine, pas depuis la version déjà alignée)
        Align::alignClips ({ c }, *leadTrack(), 0.5f);
        c = clip();
        double d[3];
        onsets (c->getSourceFileReference().getFile(), d);
        const double e0 = d[0] - st->leadOnsets[0], e1 = d[1] - st->leadOnsets[1], e2 = d[2] - st->leadOnsets[2];
        check (std::abs (e0 - 0.04) < 0.02 && std::abs (e1 + 0.025) < 0.02 && std::abs (e2 - 0.03) < 0.02,
               "Force 50 % : les décalages sont divisés par deux ("_fr + ms (e0) + ", " + ms (e1) + ", " + ms (e2) + " ; 40, -25 et 30 attendus)");

        edit.getUndoManager().beginNewTransaction ("Annuler l'alignement");
        check (Align::removeAlignment (*c) && ! Align::isAligned (*c) && c->getSourceFileReference().source.get() == st->originalSource,
               "« Annuler l'alignement » : la doublure rejoue la prise telle qu'elle était"_fr);

        c->state.setProperty ("docartOriginalSource", st->originalSource, nullptr);
        check (Align::canAlign (*c).isNotEmpty(), "Un clip accordé n'est pas aligné (message : "_fr + Align::canAlign (*c) + ")");
        c->state.removeProperty ("docartOriginalSource", nullptr);

        auto* leadClip = dynamic_cast<te::WaveAudioClip*> (leadTrack()->getClips().getFirst());
        const auto r = leadClip != nullptr ? Align::alignClip (*leadClip, *leadTrack(), 1.0f) : Align::Result();
        check (! r.ok && r.error.isNotEmpty(), "Un clip de la piste de référence elle-même n'est pas aligné sur elle"_fr);
        next();
    });

    // l4) La session garde l'alignement ; nettoyage
    steps.push_back ([sp, st, check, clip, leadTrack] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();

        if (auto c = clip())
            Align::alignClips ({ c }, *leadTrack(), 1.0f);

        sp->getCommandManager().invokeDirectly (CommandIDs::saveSession, false);
        const auto text = sp->getSessionFile().loadFileAsString();
        check (text.contains ("docartAlignSource") && text.contains ("docartAlignRef"),
               "Sauvegarde : la session garde la version alignée et la prise d'origine"_fr);

        edit.getUndoManager().beginNewTransaction ("Supprimer les pistes");
        Tracks::deleteTracks (edit, { te::findAudioTrackForID (edit, st->doubleID), te::findAudioTrackForID (edit, st->leadID) });
        next();
    });
}
