// =============================================================================
//  Test automatique de la V5, étape 1 : le tempo et la tonalité du beat
//  Trois beats fabriqués : 98 BPM en La mineur (batterie, accords, basse),
//  140 BPM en Sol majeur (caisse claire au 3e temps, façon trap), et 100 BPM
//  en percussions seules (pas de tonalité). Puis l'import d'un beat règle la
//  session (tempo et tonalité), annulable, et Projet > Trouver le tempo...
// =============================================================================

#include "SelfTestKit.h"

using namespace SelfTestKit;

namespace
{
    struct BeatTestState
    {
        juce::File beatA, beatB, beatC;
        double oldBpm = 98.0;
        int oldRoot = 9;
        bool oldMinor = true;
    };

    double midiToHz (int midi)     { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); }

    /** Un beat : grosse caisse, caisse claire, charley, et (si `chords` n'est pas vide) un accord et une basse par mesure. */
    bool writeBeat (const juce::File& f, double bpm, int bars, const std::vector<std::vector<int>>& chords,
                    const std::vector<int>& bass, bool halfTimeSnare)
    {
        constexpr double sr = 44100.0;
        const double beat = 60.0 / bpm;
        const int total = (int) ((bars * 4 * beat + 0.5) * sr);
        juce::AudioBuffer<float> b (1, total);
        b.clear();
        juce::Random random (7);

        auto addKick = [&b, sr, total] (double t)
        {
            const int s0 = (int) (t * sr);
            double phase = 0.0;

            for (int i = 0; i < (int) (0.25 * sr) && s0 + i < total; ++i)
            {
                const double x = i / sr;
                phase += juce::MathConstants<double>::twoPi * (50.0 + 70.0 * std::exp (-x * 40.0)) / sr;
                b.addSample (0, s0 + i, (float) (0.7 * std::exp (-x * 14.0) * std::sin (phase)));
            }
        };

        auto addNoise = [&b, &random, sr, total] (double t, double seconds, double decay, float amp, double highPass)
        {
            const int s0 = (int) (t * sr);
            juce::IIRFilter hp;
            hp.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, highPass, 0.707));

            for (int i = 0; i < (int) (seconds * sr) && s0 + i < total; ++i)
                b.addSample (0, s0 + i, amp * (float) std::exp (-i / sr * decay) * hp.processSingleSampleRaw (random.nextFloat() * 2.0f - 1.0f));
        };

        auto addTone = [&b, sr, total] (double t, double seconds, double hz, float amp)
        {
            const int s0 = (int) (t * sr), n = (int) (seconds * sr), fade = (int) (0.02 * sr);

            for (int i = 0; i < n && s0 + i < total; ++i)
            {
                const double ph = juce::MathConstants<double>::twoPi * hz * i / sr;
                const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
                b.addSample (0, s0 + i, amp * env * (float) (std::sin (ph) + 0.4 * std::sin (2.0 * ph) + 0.2 * std::sin (3.0 * ph)));
            }
        };

        for (int bar = 0; bar < bars; ++bar)
        {
            const double t0 = bar * 4 * beat;

            for (int q = 0; q < 4; ++q)
            {
                const double t = t0 + q * beat;

                if (q == 0 || (q == 2 && ! halfTimeSnare))
                    addKick (t);

                if (halfTimeSnare ? q == 2 : (q == 1 || q == 3))
                    addNoise (t, 0.15, 25.0, 0.35f, 200.0);

                addNoise (t, 0.05, 80.0, 0.12f, 6000.0);
                addNoise (t + beat * 0.5, 0.05, 80.0, 0.10f, 6000.0);
            }

            if (halfTimeSnare)
                addKick (t0 + 2.5 * beat);

            if (! chords.empty())
            {
                for (int note : chords[(size_t) bar % chords.size()])
                    addTone (t0, 4 * beat, midiToHz (note), 0.07f);

                addTone (t0, 4 * beat, midiToHz (bass[(size_t) bar % bass.size()]), 0.18f);
            }
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    juce::String describe (const BeatAnalysis::Result& r)
    {
        return juce::String (r.bpm, 2) + " BPM (confiance " + juce::String (r.tempoConfidence, 2) + "), "
               + (r.keyRoot >= 0 ? VocalSession::getKeyName (r.keyRoot, r.minor) : juce::String ("pas de tonalité"_fr))
               + " (" + juce::String (r.keyConfidence, 2) + ")";
    }
}

void SelfTestKit::addBeatAnalysisTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info, juce::File)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<BeatTestState>();

    // t1) Les trois beats écoutés
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto folder = sp->getSessionFile().getParentDirectory();
        st->beatA = folder.getChildFile ("Beat analyse A.wav");
        st->beatB = folder.getChildFile ("Beat analyse B.wav");
        st->beatC = folder.getChildFile ("Beat analyse C.wav");

        // La mineur : Am, Dm, Am, Mi majeur (avec Sol#) ; Sol majeur : G, C, D, G
        writeBeat (st->beatA, 98.0, 16, { { 57, 60, 64 }, { 50, 53, 57 }, { 57, 60, 64 }, { 52, 56, 59 } }, { 45, 38, 45, 40 }, false);
        writeBeat (st->beatB, 140.0, 24, { { 55, 59, 62 }, { 60, 64, 67 }, { 62, 66, 69 }, { 55, 59, 62 } }, { 43, 48, 50, 43 }, true);
        writeBeat (st->beatC, 100.0, 16, {}, {}, false);

        const auto a = BeatAnalysis::analyse (st->beatA);
        check (a.ok && std::abs (a.bpm - 98.0) < 0.3 && a.keyRoot == 9 && a.minor,
               "V5, étape 1 : un beat à 98 BPM en La mineur est reconnu : "_fr + describe (a));

        const auto b = BeatAnalysis::analyse (st->beatB);
        check (b.ok && std::abs (b.bpm - 140.0) < 0.3 && b.keyRoot == 7 && ! b.minor,
               "Un beat à 140 BPM façon trap (caisse claire au 3e temps) en Sol majeur : "_fr + describe (b));

        const auto c = BeatAnalysis::analyse (st->beatC);
        check (c.ok && std::abs (c.bpm - 100.0) < 0.3 && c.keyRoot < 0,
               "Des percussions seules à 100 BPM : le tempo, et pas de tonalité proposée : "_fr + describe (c));
        next();
    });

    // t2) Importer le beat règle la session (tempo et tonalité) ; Cmd+Z revient
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        st->oldBpm = EditHelpers::getBpm (edit);
        st->oldRoot = VocalSession::getKeyRoot (edit);
        st->oldMinor = VocalSession::isMinor (edit);

        edit.getUndoManager().beginNewTransaction ("Test");
        EditHelpers::setBpm (edit, 120.0);
        VocalSession::setKey (edit, 0, false);

        auto* beatTrack = VocalSession::findTrack (edit, VocalSession::Role::beat);
        sp->importFilesForTest ({ st->beatA.getFullPathName() }, beatTrack, 0_tp, true);

        check (std::abs (EditHelpers::getBpm (edit) - 98.0) < 0.001 && VocalSession::getKeyRoot (edit) == 9 && VocalSession::isMinor (edit),
               "Importer le beat : la session passe à "_fr + juce::String (EditHelpers::getBpm (edit), 2) + " BPM, en " + VocalSession::getKeyName (edit));

        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        check (std::abs (EditHelpers::getBpm (edit) - 120.0) < 0.001 && VocalSession::getKeyRoot (edit) == 0,
               "Annuler : le tempo et la tonalité d'avant reviennent (le beat reste importé)"_fr);

        // Projet > Trouver le tempo et la tonalité du beat
        sp->getCommandManager().invokeDirectly (CommandIDs::analyseBeat, false);
        check (std::abs (EditHelpers::getBpm (edit) - 98.0) < 0.001 && VocalSession::getKeyName (edit) == "La mineur",
               "Projet > Trouver le tempo et la tonalité du beat : 98 BPM, La mineur"_fr);

        // On remet la session comme avant le test
        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        sp->getCommandManager().invokeDirectly (CommandIDs::undo, false);
        EditHelpers::setBpm (edit, st->oldBpm);
        VocalSession::setKey (edit, st->oldRoot, st->oldMinor);
        next();
    });
}
