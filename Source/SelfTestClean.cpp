// =============================================================================
//  Test automatique de la V4, étape 2 : les respirations
//  Une phrase : trois notes, une respiration entre les deux premières, un « s »
//  juste après la deuxième, et un léger bruit de fond. Seule la respiration est
//  trouvée ; « Baisser de 12 dB » (Alt+B) en fait un petit clip baissé de 12 dB
//  (les notes et le « s » ne bougent pas) ; « Les enlever » la coupe presque.
// =============================================================================

#include "SelfTestKit.h"
#include "Clean.h"
#include "ClipEdit.h"

using namespace SelfTestKit;

namespace
{
    struct CleanTestState
    {
        te::EditItemID trackID, clipID;
        juce::File phrase;
        int renders = 0;
    };

    /** Une phrase de test : notes, respiration (souffle large), « s » (souffle aigu), bruit de fond. */
    bool writePhrase (const juce::File& f)
    {
        constexpr double sr = 44100.0;
        const int total = (int) (3.2 * sr);
        juce::AudioBuffer<float> b (1, total);
        juce::Random random (1234);

        for (int i = 0; i < total; ++i)
            b.setSample (0, i, (random.nextFloat() * 2.0f - 1.0f) * 0.001f);

        auto addNote = [&b, sr] (double start, double seconds, double hz)
        {
            const int s0 = (int) (start * sr), n = (int) (seconds * sr), fade = (int) (0.01 * sr);
            double phase = 0.0;

            for (int i = 0; i < n; ++i)
            {
                phase += juce::MathConstants<double>::twoPi * hz / sr;
                const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
                const float v = (float) (std::sin (phase) + 0.3 * std::sin (2.0 * phase) + 0.15 * std::sin (3.0 * phase));
                b.addSample (0, s0 + i, 0.4f * env * v / 1.15f);
            }
        };

        auto addNoise = [&b, &random, sr] (double start, double seconds, double lowCut, double highCut, int order, float rmsWanted, double fadeSeconds)
        {
            const int s0 = (int) (start * sr), n = (int) (seconds * sr), fade = (int) (fadeSeconds * sr);
            std::vector<float> v ((size_t) n);
            std::vector<juce::IIRFilter> hp ((size_t) order), lp ((size_t) order);

            for (auto& h : hp) h.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, lowCut, 0.707));
            for (auto& l : lp) l.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, highCut, 0.707));

            double sumSq = 0.0;

            for (int i = 0; i < n; ++i)
            {
                float x = random.nextFloat() * 2.0f - 1.0f;

                for (auto& h : hp) x = h.processSingleSampleRaw (x);
                for (auto& l : lp) x = l.processSingleSampleRaw (x);

                v[(size_t) i] = x;
                sumSq += (double) x * x;
            }

            const float gain = rmsWanted / (float) std::sqrt (sumSq / n);

            for (int i = 0; i < n; ++i)
            {
                const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
                b.addSample (0, s0 + i, v[(size_t) i] * gain * env);
            }
        };

        addNote (0.30, 0.60, 440.0);
        addNoise (0.95, 0.40, 400.0, 5000.0, 1, 0.03f, 0.03);       // la respiration
        addNote (1.40, 0.60, 470.0);
        addNoise (2.02, 0.15, 5000.0, 18000.0, 2, 0.03f, 0.01);     // un « s »
        addNote (2.22, 0.60, 330.0);

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    float rmsBetween (te::Engine& engine, const juce::File& f, double t1, double t2)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));

        if (reader == nullptr)
            return 0.0f;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const int n = (int) ((t2 - t1) * reader->sampleRate);
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, s1, true, true);
        return b.getRMSLevel (0, 0, n);
    }
}

void SelfTestKit::addBreathTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<CleanTestState>();

    auto track = [sp, st] { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), st->trackID) : nullptr; };

    auto renderTrack = [sp, st, track, outDir] (std::function<void (juce::File)> then)
    {
        auto f = outDir.getChildFile ("rendu-respirations-" + juce::String (++st->renders) + ".wav");
        renderTracks (*sp->getEdit(), { track() }, 3.2, f, [sp, f, then] (bool) { if (sp != nullptr) then (f); });
    };

    //==============================================================================
    // c1) Trouver les respirations : une seule, au bon endroit ; aucune dans une voix sans respiration
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        st->phrase = sp->getSessionFile().getParentDirectory().getChildFile ("Respirations phrase.wav");
        writePhrase (st->phrase);

        const auto breaths = Clean::findBreathsInFile (st->phrase, 0.0, 3.2);
        juce::String where;

        for (auto& b : breaths)
            where << juce::String (b.start, 2) << " - " << juce::String (b.end, 2) << " s (" << juce::String (b.levelDb, 1) << " dB) ";

        check (breaths.size() == 1 && std::abs (breaths[0].start - 0.95) < 0.05 && std::abs (breaths[0].end - 1.35) < 0.05,
               "V4, étape 2 : une seule respiration trouvée, entre 0,95 et 1,35 s (pas le « s », pas le bruit de fond) : "_fr + where);

        auto noBreath = sp->getSessionFile().getParentDirectory().getChildFile ("Respirations sans.wav");
        {
            constexpr double sr = 44100.0;
            juce::AudioBuffer<float> b (1, (int) (2.0 * sr));
            b.clear();

            for (int i = (int) (0.3 * sr); i < (int) (1.7 * sr); ++i)
                b.setSample (0, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));

            noBreath.deleteFile();
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (noBreath);
            juce::WavAudioFormat wav;

            if (auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24)))
                writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }

        check (Clean::findBreathsInFile (noBreath, 0.0, 2.0).empty(), "Une note tenue sans souffle : aucune respiration"_fr);
        next();
    });

    // c2) Alt+B : la respiration devient un petit clip baissé de 12 dB ; les notes et le « s » ne bougent pas
    steps.push_back ([sp, st, check, track, renderTrack] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "Respirations test";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        st->trackID = created.isEmpty() ? te::EditItemID() : created[0]->itemID;

        te::Clip* clip = nullptr;

        if (auto t = track())
        {
            if (auto c = EditHelpers::insertAudioFile (*t, st->phrase, 0_tp))
            {
                Lanes::placeNewClip (*t, *c);
                clip = c.get();
            }
        }

        if (clip == nullptr)
        {
            check (false, "La piste de test a son clip"_fr);
            next();
            return;
        }

        sp->getSelectionManager().selectOnly (clip);
        sp->getCommandManager().invokeDirectly (CommandIDs::reduceBreaths, false);

        auto clips = track()->getClips();
        te::Clip* breath = nullptr;

        for (auto c : clips)
            if (c->getName() == "respiration")
                breath = c;

        check (clips.size() == 3 && breath != nullptr && std::abs (ClipEdit::getGainDb (*breath) + 12.0f) < 0.01f
                 && sp->getSelectionManager().isSelected (breath),
               "Alt+B : la phrase est coupée en 3, la respiration est un clip « respiration » à -12 dB, choisi ("_fr
                 + juce::String (clips.size()) + " clips)");

        renderTrack ([sp, st, check, next] (juce::File f)
        {
            auto& e = sp->getEngine();
            const float before = rmsBetween (e, st->phrase, 1.05, 1.25), after = rmsBetween (e, f, 1.05, 1.25);
            const float ratio = after / juce::jmax (1.0e-6f, before);
            check (std::abs (ratio - 0.251f) < 0.03f, "Rendu : la respiration est 12 dB plus bas (rapport "_fr + juce::String (ratio, 3) + ", 0,251 attendu)");

            const float noteBefore = peakBetween (e, st->phrase, 1.5, 1.9), noteAfter = peakBetween (e, f, 1.5, 1.9);
            const float sBefore = rmsBetween (e, st->phrase, 2.05, 2.14), sAfter = rmsBetween (e, f, 2.05, 2.14);
            check (std::abs (noteAfter - noteBefore) < 0.01f && std::abs (sAfter / juce::jmax (1.0e-6f, sBefore) - 1.0f) < 0.1f,
                   "Les notes et le « s » ne bougent pas (note "_fr + juce::String (noteAfter, 3) + ", « s » "_fr + juce::String (sAfter, 4) + ")");
            next();
        });
    });

    // c3) Annuler : la phrase redevient un seul clip ; « Les enlever » : la respiration est presque coupée
    steps.push_back ([sp, st, check, track, renderTrack] (std::function<void()> next)
    {
        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        auto clips = track()->getClips();
        check (clips.size() == 1 && std::abs (ClipEdit::getGainDb (*clips.getFirst())) < 0.01f, "Annuler : la phrase redevient un seul clip"_fr);

        auto* wc = dynamic_cast<te::WaveAudioClip*> (clips.getFirst());
        auto r = Clean::reduceBreaths (*sp->getEdit(), { wc }, Clean::removeGainDb);
        check (r.found == 1 && r.breathClips.size() == 1, "« Les enlever » : "_fr + r.message);

        renderTrack ([sp, st, check, next] (juce::File f)
        {
            auto& e = sp->getEngine();
            const float breath = peakBetween (e, f, 1.0, 1.3), note = peakBetween (e, f, 0.4, 0.8);
            check (breath < 0.002f && note > 0.35f, "Rendu : la respiration est presque coupée ("_fr + juce::String (breath, 5) + "), la note reste ("
                                                      + juce::String (note, 3) + ")");

            auto& edit = *sp->getEdit();
            edit.getUndoManager().beginNewTransaction ("Supprimer la piste");
            Tracks::deleteTracks (edit, { te::findAudioTrackForID (edit, st->trackID) });
            next();
        });
    });
}
