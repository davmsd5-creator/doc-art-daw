// =============================================================================
//  Tests automatiques de la V6 : les effets DOC ART (architecture commune)
//  x1) L'architecture : paramètres, textes, réglages d'usine, menu par catégorie.
//  e1) EQ Pro D 4 hors ligne : transparent à plat, cloche, coupe-bas, coupe-haut,
//      plateau, réglages qui glissent sans clic, charge processeur.
//  e2) EQ Pro D 4 dans le studio : sur une piste, automatisable, réglage d'usine,
//      enregistré dans le projet, contournement, rendu, fenêtre.
// =============================================================================

#include "SelfTestKit.h"
#include "Fx/FxEffects.h"
#include "Fx/FxDsp.h"

using namespace SelfTestKit;

namespace FxTest
{
    /** Fait passer un son dans le traitement d'un effet, hors du studio. */
    struct Runner
    {
        explicit Runner (const Fx::Descriptor& desc) : d (desc)
        {
            for (auto& s : d.params)
                p.push_back (s.def);
        }

        Runner& set (const juce::String& id, float v)
        {
            const int i = d.indexOf (id);
            jassert (i >= 0);

            if (i >= 0)
                p[(size_t) i] = v;

            return *this;
        }

        juce::AudioBuffer<float> run (const juce::AudioBuffer<float>& in, double sr, int block = 480,
                                      std::function<void (int)> beforeBlock = {}, double bpm = 120.0)
        {
            auto proc = d.createProcessor();
            proc->meters = &meters;
            proc->prepare (sr, block);
            proc->reset();
            auto out = in;
            Fx::ProcessContext ctx;
            ctx.sampleRate = sr;
            ctx.bpm = bpm;
            ctx.playing = true;
            const int nc = juce::jmin (2, out.getNumChannels());

            for (int pos = 0; pos < out.getNumSamples(); pos += block)
            {
                if (beforeBlock)
                    beforeBlock (pos);

                const int len = juce::jmin (block, out.getNumSamples() - pos);
                float* ch[2] = { out.getWritePointer (0, pos), nc > 1 ? out.getWritePointer (1, pos) : nullptr };
                proc->process (ch, nc, len, p.data(), ctx);
            }

            latency = proc->getLatencySamples();
            return out;
        }

        const Fx::Descriptor& d;
        std::vector<float> p;
        Fx::Meters meters;
        int latency = 0;
    };

    juce::AudioBuffer<float> sine (double sr, double hz, double seconds, float amp, int channels = 2)
    {
        juce::AudioBuffer<float> b (channels, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < channels; ++c)
                b.setSample (c, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr));

        return b;
    }

    float rmsDb (const juce::AudioBuffer<float>& b, int ch, int start, int num)
    {
        return Fx::gainToDb (b.getRMSLevel (ch, start, num));
    }

    /** Le gain (dB) de l'effet pour une sinusoïde à cette fréquence, une fois stabilisé. */
    float gainAt (Runner& r, double sr, double hz)
    {
        const auto in = sine (sr, hz, 1.5, 0.25f);
        const auto out = r.run (in, sr);
        const int start = (int) (0.7 * sr), num = (int) (0.6 * sr);
        return rmsDb (out, 0, start, num) - rmsDb (in, 0, start, num);
    }

    float maxStep (const juce::AudioBuffer<float>& b, int start, int end)
    {
        float m = 0.0f;

        for (int i = juce::jmax (1, start); i < end; ++i)
            m = juce::jmax (m, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));

        return m;
    }

    juce::Component* findWindowNamed (const juce::String& name)
    {
        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                if (w->getName() == name && w->isShowing())
                    return w;

        return nullptr;
    }

    /** Un filtre de mesure (passe-haut ou passe-bas 4e ordre) pour isoler une partie du spectre. */
    juce::AudioBuffer<float> bandOf (const juce::AudioBuffer<float>& in, double sr, double freq, bool high)
    {
        auto out = in;

        for (int c = 0; c < out.getNumChannels(); ++c)
        {
            Fx::Dsp::Biquad a, b;
            a.c = high ? Fx::Dsp::highPass (sr, freq, 0.5412) : Fx::Dsp::lowPass (sr, freq, 0.5412);
            b.c = high ? Fx::Dsp::highPass (sr, freq, 1.3066) : Fx::Dsp::lowPass (sr, freq, 1.3066);

            for (int i = 0; i < out.getNumSamples(); ++i)
                out.setSample (c, i, b.process (a.process (out.getSample (c, i), 0), 0));
        }

        return out;
    }

    /** Des « coups » (kick) toutes les 250 ms : attaque franche, queue qui descend. */
    juce::AudioBuffer<float> hits (double sr, double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = std::fmod (i / sr, 0.25);
            const float v = (float) (0.5 * std::exp (-t * 14.0) * std::sin (juce::MathConstants<double>::twoPi * 70.0 * t));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        return b;
    }

    /** L'amplitude d'une fréquence dans un morceau de son (Goertzel, fenêtre de Hann). */
    float bufferTone (const juce::AudioBuffer<float>& b, int ch, int start, int num, double sr, double hz)
    {
        const double w = juce::MathConstants<double>::twoPi * hz / sr, coeff = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0, windowSum = 0.0;

        for (int i = 0; i < num; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (num - 1));
            const double s0 = b.getSample (ch, start + i) * win + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
            windowSum += win;
        }

        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return (float) (2.0 * std::sqrt (juce::jmax (0.0, power)) / windowSum);
    }

    /** Une piste de test avec une sinusoïde (fichier dans la session), pour les rendus. */
    te::AudioTrack* makeToneTrack (te::Edit& edit, const juce::File& folder, const juce::String& name, double hz, float amp, double seconds)
    {
        auto f = folder.getChildFile (name + ".wav");
        f.deleteFile();
        {
            auto b = sine (44100.0, hz, seconds, amp, 1);
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
            juce::WavAudioFormat wav;
            auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24));

            if (writer == nullptr)
                return nullptr;

            writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }

        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        auto t = te::getAudioTracks (edit).getLast();
        t->setName (name);

        if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
            Lanes::placeNewClip (*t, *c);

        return t;
    }
}

using namespace FxTest;

void SelfTestKit::addFxTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    // x1) L'architecture commune
    steps.push_back ([check] (std::function<void()> next)
    {
        auto& eq = Fx::eqDescriptor();
        bool idsUnique = true, defaultsInRange = true, textsOk = true;
        juce::StringArray ids;

        for (auto* d : Fx::getAllDescriptors())
        {
            ids.clear();

            for (auto& s : d->params)
            {
                idsUnique = idsUnique && ! ids.contains (s.id) && s.id != "in" && s.id != "out";
                ids.add (s.id);
                defaultsInRange = defaultsInRange && s.def >= s.min && s.def <= s.max;
                textsOk = textsOk && std::abs (s.fromText (s.toText (s.def)) - s.def) <= (s.max - s.min) * 0.01f + 0.05f;
            }

            for (auto& pr : d->presets)
                for (auto& [id, v] : pr.values)
                    idsUnique = idsUnique && (d->indexOf (id) >= 0 || id == "in" || id == "out");
        }

        check (idsUnique && defaultsInRange && textsOk && eq.params.size() == 84,
               "V6, étape 1 : l'architecture commune des effets : identifiants uniques, valeurs par défaut dans les plages, "_fr
               "textes relus à l'identique, réglages d'usine valides ("_fr + juce::String ((int) Fx::getAllDescriptors().size()) + " effet(s))");

        const auto& freq = eq.params[(size_t) eq.indexOf ("mFreq")];
        check (freq.toText (1250.0f) == "1,25 kHz" && freq.toText (80.0f) == "80 Hz"
                 && std::abs (freq.fromText ("2,5 kHz") - 2500.0f) < 0.01f
                 && eq.params[(size_t) eq.indexOf ("mGain")].toText (3.0f) == "+3,0 dB"
                 && eq.params[(size_t) eq.indexOf ("hpSlope")].toText (3.0f) == "24 dB/oct",
               "Les valeurs s'écrivent en français : « 1,25 kHz », « 80 Hz », « +3,0 dB », « 24 dB/oct »"_fr);

        bool inMenu = false;

        for (auto& fx : EditHelpers::getBuiltInEffects())
            inMenu = inMenu || (fx.xmlType == FxEqPlugin::xmlTypeName && fx.category == "EQ");

        check (inMenu, "Console > case d'effet > Effets intégrés : rangés par catégorie, EQ Pro D 4 dans « EQ »"_fr);
        next();
    });

    // e1) EQ Pro D 4, hors ligne
    steps.push_back ([check, info] (std::function<void()> next)
    {
        auto& eq = Fx::eqDescriptor();
        constexpr double sr = 48000.0;

        {
            Runner flat (eq);
            const auto in = sine (sr, 440.0, 0.5, 0.5f);
            const auto out = flat.run (in, sr);
            float diff = 0.0f;

            for (int i = 0; i < in.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (out.getSample (0, i) - in.getSample (0, i)));

            check (diff < 1.0e-5f, "V6, EQ Pro D 4 : à plat, il laisse passer le son à l'identique (écart "_fr + juce::String (diff, 7) + ")");
        }

        Runner bell (eq);
        bell.set ("mFreq", 1000.0f).set ("mGain", 6.0f).set ("mQ", 1.0f);
        const float b1k = gainAt (bell, sr, 1000.0), b100 = gainAt (bell, sr, 100.0), b10k = gainAt (bell, sr, 10000.0);
        check (std::abs (b1k - 6.0f) < 0.15f && std::abs (b100) < 0.3f && std::abs (b10k) < 0.5f,
               "Cloche +6 dB à 1 kHz : "_fr + juce::String (b1k, 2) + " dB à 1 kHz, "_fr + juce::String (b100, 2) + " dB à 100 Hz, "_fr
                 + juce::String (b10k, 2) + " dB à 10 kHz"_fr);

        Runner hp (eq);
        hp.set ("hpOn", 1.0f).set ("hpFreq", 100.0f).set ("hpSlope", 3.0f);
        const float h100 = gainAt (hp, sr, 100.0), h50 = gainAt (hp, sr, 50.0), h1k = gainAt (hp, sr, 1000.0);
        check (std::abs (h100 + 3.0f) < 0.3f && std::abs (h50 + 24.1f) < 1.0f && h1k > -0.05f,
               "Coupe-bas 100 Hz, 24 dB/oct : "_fr + juce::String (h100, 1) + " dB à 100 Hz, "_fr + juce::String (h50, 1)
                 + " dB à 50 Hz (une octave dessous), "_fr + juce::String (h1k, 2) + " dB à 1 kHz"_fr);

        Runner lp (eq);
        lp.set ("lpOn", 1.0f).set ("lpFreq", 5000.0f).set ("lpSlope", 5.0f);
        const float l5k = gainAt (lp, sr, 5000.0), l10k = gainAt (lp, sr, 10000.0), l1k = gainAt (lp, sr, 1000.0);
        check (std::abs (l5k + 3.0f) < 0.3f && l10k < -48.0f && l1k > -0.05f,
               "Coupe-haut 5 kHz, 48 dB/oct : "_fr + juce::String (l5k, 1) + " dB à 5 kHz, "_fr + juce::String (l10k, 1) + " dB à 10 kHz, "_fr
                 + juce::String (l1k, 2) + " dB à 1 kHz"_fr);

        Runner shelf (eq);
        shelf.set ("lowFreq", 100.0f).set ("lowGain", 4.0f);
        const float s25 = gainAt (shelf, sr, 25.0), s2k = gainAt (shelf, sr, 2000.0);
        check (std::abs (s25 - 4.0f) < 0.6f && std::abs (s2k) < 0.2f,
               "Plateau grave +4 dB à 100 Hz : "_fr + juce::String (s25, 1) + " dB à 25 Hz, "_fr + juce::String (s2k, 2) + " dB à 2 kHz"_fr);

        // Les réglages glissent : un gain qui passe d'un coup de 0 à +12 dB ne fait pas de clic
        {
            Runner jump (eq);
            const auto in = sine (sr, 1000.0, 1.0, 0.2f);
            const auto out = jump.run (in, sr, 480, [&jump, sr] (int pos)
            {
                if (pos >= (int) (0.3 * sr))
                    jump.set ("mGain", 12.0f);
            });

            const int change = (int) (0.3 * sr);
            const float during = maxStep (out, change - 10, change + (int) (0.05 * sr));
            const float after = maxStep (out, (int) (0.7 * sr), (int) (0.95 * sr));
            const float reached = rmsDb (out, 0, (int) (0.7 * sr), (int) (0.2 * sr)) - rmsDb (in, 0, (int) (0.7 * sr), (int) (0.2 * sr));
            check (during <= after * 1.02f && std::abs (reached - 12.0f) < 0.2f,
                   "Un réglage qui change d'un coup glisse en 20 ms : pas de clic (pas de "_fr + juce::String (during, 4)
                     + " contre " + juce::String (after, 4) + " une fois stable), +12 dB atteints");
        }

        // Charge processeur : 8 bandes allumées, 10 s stéréo
        {
            Runner all (eq);
            all.set ("hpOn", 1).set ("hpSlope", 5).set ("lpOn", 1).set ("lpSlope", 5).set ("lowGain", 2).set ("lmGain", -2)
               .set ("mGain", 3).set ("hmGain", -1).set ("prGain", 2).set ("highGain", 1);
            juce::Random random (1);
            juce::AudioBuffer<float> noise (2, (int) (10.0 * sr));

            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < noise.getNumSamples(); ++i)
                    noise.setSample (c, i, random.nextFloat() * 0.5f - 0.25f);

            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            all.run (noise, sr, 256);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            info ("EQ Pro D 4, toutes les bandes (coupe-bas et coupe-haut à 48 dB/oct) : 10 s stéréo traitées en "_fr
                    + juce::String (ms, 1) + " ms (" + juce::String (10000.0 / juce::jmax (0.1, ms), 0) + " fois plus vite que le temps réel)"_fr);
            check (ms < 2000.0, "EQ Pro D 4 reste léger pour le processeur (plus de 5 fois le temps réel avec tout allumé)"_fr);
        }

        next();
    });

    // e2) EQ Pro D 4 dans le studio
    steps.push_back ([sp, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto* track = makeToneTrack (edit, folder, "Test EQ", 1000.0, 0.25f, 2.0);
        auto plugin = edit.getPluginCache().createNewPlugin (FxEqPlugin::xmlTypeName, {});
        auto* eq = dynamic_cast<NativePlugin*> (plugin.get());

        if (track == nullptr || eq == nullptr)
        {
            check (false, "EQ Pro D 4 se crée sur une piste"_fr);
            next();
            return;
        }

        track->pluginList.insertPlugin (plugin, 0, nullptr);
        const auto params = eq->getAutomatableParameters();
        bool allAutomatable = params.size() == (int) Fx::eqDescriptor().params.size() + 2;

        for (auto* p : params)
            allAutomatable = allAutomatable && p->isAutomationActive() == false && p->getParameterName().isNotEmpty();

        check (allAutomatable, "EQ Pro D 4 sur une piste : "_fr + juce::String (params.size()) + " paramètres automatisables (dont Entrée et Sortie)"_fr);

        // Réglage d'usine
        int phone = -1;

        for (size_t i = 0; i < Fx::eqDescriptor().presets.size(); ++i)
            if (Fx::eqDescriptor().presets[i].name == "Vocal Telephone")
                phone = (int) i;

        eq->applyFactoryPreset (phone);
        check (eq->getValue ("lpOn") > 0.5f && std::abs (eq->getValue ("lpFreq") - 3500.0f) < 0.5f && eq->getValue ("hpOn") > 0.5f,
               "Réglage d'usine « Vocal Telephone » : coupe-bas et coupe-haut allumés, 3,5 kHz"_fr);

        // Enregistré dans le projet : une copie de la session retrouve les mêmes valeurs
        for (auto& s : Fx::eqDescriptor().params)      // tout au neutre (EQ Pro D 4 n'a plus de réglage « Neutre »)
            eq->setValue (s.id, s.def);

        eq->setValue ("mFreq", 1000.0f);
        eq->setValue ("mGain", 6.0f);
        eq->setValue ("out", -2.0f);
        edit.flushState();
        te::Edit::Options eo { edit.engine, edit.state.createCopy(), te::ProjectItemID::createNewID (te::ProjectID {}) };
        eo.role = te::Edit::forRendering;
        eo.numUndoLevelsToStore = 0;
        auto copy = te::Edit::createEdit (std::move (eo));
        NativePlugin* copied = nullptr;

        if (copy != nullptr)
            for (auto* t : te::getAudioTracks (*copy))
                for (auto* p : t->pluginList)
                    if (p->itemID == eq->itemID)
                        copied = dynamic_cast<NativePlugin*> (p);

        check (copied != nullptr && std::abs (copied->getValue ("mGain") - 6.0f) < 0.001f && std::abs (copied->getValue ("out") + 2.0f) < 0.001f,
               "Enregistré dans le projet : la session rouverte retrouve EQ Pro D 4 et ses réglages (+6 dB à 1 kHz, sortie -2 dB)"_fr);
        copy.reset();

        // Le rendu : +6 dB - 2 dB = +4 dB ; contourné : 0 dB
        auto in = outDir.getChildFile ("fx-eq-on.wav");
        renderTracks (edit, { track }, 2.0, in, [sp, check, info, outDir, track, eq, in, next] (bool ok)
        {
            const auto on = Loudness::analyseFile (in);
            eq->setBypassed (true);
            auto off = outDir.getChildFile ("fx-eq-off.wav");

            renderTracks (*sp->getEdit(), { track }, 2.0, off, [sp, check, info, outDir, track, eq, on, off, ok, next] (bool ok2)
            {
                const auto offA = Loudness::analyseFile (off);
                const float diff = on.integrated - offA.integrated;
                check (ok && ok2 && std::abs (diff - 4.0f) < 0.2f,
                       "Dans le rendu : +6 dB à 1 kHz et sortie à -2 dB = "_fr + juce::String (diff, 2)
                         + " dB de plus qu'avec l'effet contourné (ACTIF / CONTOURNÉ)"_fr);
                eq->setBypassed (false);

                // La fenêtre
                eq->showWindowExplicitly();

                juce::Timer::callAfterDelay (600, [sp, check, outDir, track, eq, next]
                {
                    auto* window = findWindowNamed (eq->getName());

                    if (window == nullptr)
                        window = findWindowNamed (EditHelpers::getPluginDisplayName (*eq));

                    check (window != nullptr && saveSnapshot (*window, outDir.getChildFile ("capture-fx-eq.png")),
                           "La fenêtre de EQ Pro D 4 s'ouvre : courbe, analyseur, poignées des 8 bandes (capture-fx-eq.png)"_fr);
                    eq->hideWindowForShutdown();

                    // Ménage : la piste de test s'en va
                    if (sp != nullptr)
                        Tracks::deleteTracks (*sp->getEdit(), { track });

                    next();
                });
            });
        });
    });
    // d1) La dynamique, hors ligne
    steps.push_back ([check, info] (std::function<void()> next)
    {
        constexpr double sr = 48000.0;
        const auto tone = sine (sr, 1000.0, 1.5, 0.5f);
        const int a = (int) (0.8 * sr), len = (int) (0.6 * sr);
        auto levelChange = [&] (const juce::AudioBuffer<float>& out, const juce::AudioBuffer<float>& in)
        {
            return rmsDb (out, 0, a, len) - rmsDb (in, 0, a, len);
        };

        Runner peak (Fx::compDescriptor());
        peak.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 1).set ("release", 50).set ("detection", 0).set ("autoMakeup", 0);
        const float gPeak = levelChange (peak.run (tone, sr), tone);
        Runner rms (Fx::compDescriptor());
        rms.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 1).set ("release", 50).set ("detection", 1).set ("autoMakeup", 0);
        const float gRms = levelChange (rms.run (tone, sr), tone);
        check (std::abs (gPeak + 10.49f) < 0.6f && std::abs (gRms + 8.23f) < 0.6f,
               "V6, étape 2 : DOC ART Compresseur, seuil -20 dB, ratio 4:1, sinus à -6 dBFS : "_fr + juce::String (gPeak, 2)
                 + " dB en détection crête (-10,5 attendu), "_fr + juce::String (gRms, 2) + " dB en RMS (-8,2 attendu)");

        Runner makeup (Fx::compDescriptor());
        makeup.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 1).set ("release", 50).set ("detection", 0);
        const float gMakeup = levelChange (makeup.run (tone, sr), tone);
        Runner dry (Fx::compDescriptor());
        dry.set ("threshold", -40).set ("ratio", 10).set ("mix", 0).set ("autoMakeup", 0);
        const auto dryOut = dry.run (tone, sr);
        float diff = 0.0f;

        for (int i = 0; i < tone.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (dryOut.getSample (0, i) - tone.getSample (0, i)));

        check (std::abs (gMakeup - (-10.49f + 3.75f)) < 0.6f && diff < 1.0e-5f,
               "Compensation automatique : "_fr + juce::String (gMakeup, 2) + " dB (la moitié de la baisse à -10 dB est rendue) ; "_fr
                 "mélange à 0 % : le son sec, intact"_fr);

        // Attaque : 30 ms après un coup, la baisse est presque entière (attaque 10 ms)
        {
            juce::AudioBuffer<float> step (2, (int) (1.0 * sr));

            for (int i = 0; i < step.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    step.setSample (c, i, (i < (int) (0.5 * sr) ? 0.01f : 0.5f) * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr));

            Runner attack (Fx::compDescriptor());
            attack.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 10).set ("release", 100).set ("detection", 0).set ("autoMakeup", 0);
            const auto out = attack.run (step, sr);
            const int at30 = (int) (0.53 * sr), win = (int) (0.004 * sr);
            const float early = rmsDb (out, 0, at30, win) - rmsDb (step, 0, at30, win);
            const float late = rmsDb (out, 0, (int) (0.8 * sr), win) - rmsDb (step, 0, (int) (0.8 * sr), win);
            check (early < late * 0.85f && early > late * 1.1f - 0.01f,
                   "Attaque de 10 ms : 30 ms après le coup, "_fr + juce::String (early, 1) + " dB sur " + juce::String (late, 1) + " dB de baisse");
        }

        // Gate : passe au-dessus du seuil, baisse de la profondeur en dessous, maintien
        {
            Runner gate (Fx::gateDescriptor());
            gate.set ("threshold", -45).set ("range", 40).set ("attack", 1).set ("hold", 50).set ("release", 150);
            const auto loud = sine (sr, 500.0, 1.0, 0.1f), quiet = sine (sr, 500.0, 1.0, 0.001f);
            const float gLoud = rmsDb (gate.run (loud, sr), 0, (int) (0.5 * sr), (int) (0.4 * sr)) - rmsDb (loud, 0, (int) (0.5 * sr), (int) (0.4 * sr));
            const float gQuiet = rmsDb (gate.run (quiet, sr), 0, (int) (0.5 * sr), (int) (0.4 * sr)) - rmsDb (quiet, 0, (int) (0.5 * sr), (int) (0.4 * sr));

            juce::AudioBuffer<float> drop (2, (int) (2.0 * sr));

            for (int i = 0; i < drop.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    drop.setSample (c, i, (i < (int) (0.5 * sr) ? 0.1f : 0.001f) * (float) std::sin (juce::MathConstants<double>::twoPi * 500.0 * i / sr));

            const auto held = gate.run (drop, sr);
            const int w = (int) (0.01 * sr);
            const float during = rmsDb (held, 0, (int) (0.52 * sr), w) - rmsDb (drop, 0, (int) (0.52 * sr), w);
            const float after = rmsDb (held, 0, (int) (1.6 * sr), w) - rmsDb (drop, 0, (int) (1.6 * sr), w);
            check (std::abs (gLoud) < 0.3f && std::abs (gQuiet + 40.0f) < 1.0f && during > -1.0f && after < -30.0f,
                   "DOC ART Gate : au-dessus du seuil "_fr + juce::String (gLoud, 2) + " dB, en dessous " + juce::String (gQuiet, 1)
                     + " dB (profondeur 40), maintien : " + juce::String (during, 1) + " dB 20 ms après, "_fr + juce::String (after, 1) + " dB 1,1 s après"_fr);
        }

        // De-esser : les « s » baissent, le reste ne bouge pas
        {
            juce::AudioBuffer<float> voice (2, (int) (2.0 * sr));

            for (int i = 0; i < voice.getNumSamples(); ++i)
            {
                const double t = i / sr;
                const bool burst = std::fmod (t, 0.3) < 0.1;
                const float v = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 300.0 * t)
                              + (burst ? 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 7000.0 * t) : 0.0f);
                voice.setSample (0, i, v);
                voice.setSample (1, i, v);
            }

            Runner ds (Fx::deEsserDescriptor());
            ds.set ("frequency", 6000).set ("threshold", -30).set ("range", 10);
            const auto out = ds.run (voice, sr);
            const auto hiIn = bandOf (voice, sr, 3000.0, true), hiOut = bandOf (out, sr, 3000.0, true);
            const auto loIn = bandOf (voice, sr, 1000.0, false), loOut = bandOf (out, sr, 1000.0, false);
            const int burstStart = (int) (0.92 * sr), burstLen = (int) (0.06 * sr), calmStart = (int) (1.05 * sr), calmLen = (int) (0.12 * sr);
            const float sCut = rmsDb (hiOut, 0, burstStart, burstLen) - rmsDb (hiIn, 0, burstStart, burstLen);
            const float body = rmsDb (loOut, 0, calmStart, calmLen) - rmsDb (loIn, 0, calmStart, calmLen);

            Runner clean (Fx::deEsserDescriptor());
            const auto plain = sine (sr, 300.0, 1.0, 0.25f);
            const float untouched = rmsDb (clean.run (plain, sr), 0, (int) (0.3 * sr), (int) (0.6 * sr)) - rmsDb (plain, 0, (int) (0.3 * sr), (int) (0.6 * sr));
            check (sCut < -4.0f && std::abs (body) < 0.3f && std::abs (untouched) < 0.05f,
                   "DOC ART De-Esser : les « s » (7 kHz) baissent de "_fr + juce::String (-sCut, 1) + " dB, la voix (300 Hz) entre eux : "
                     + juce::String (body, 2) + " dB, une voix sans « s » : "_fr + juce::String (untouched, 3) + " dB");
        }

        // Transient : plus d'attaque, moins de queue
        {
            const auto kick = hits (sr, 2.0);
            Runner more (Fx::transientDescriptor());
            more.set ("attack", 100).set ("speed", 0);
            Runner less (Fx::transientDescriptor());
            less.set ("sustain", -100).set ("speed", 0);
            auto crest = [] (const juce::AudioBuffer<float>& b) { return Fx::gainToDb (b.getMagnitude (0, 0, b.getNumSamples()) / b.getRMSLevel (0, 0, b.getNumSamples())); };
            auto tailDb = [sr] (const juce::AudioBuffer<float>& b)
            {
                double e = 0.0;

                for (int k = 1; k < 7; ++k)
                {
                    const int start = (int) ((k * 0.25 + 0.10) * sr), n = (int) (0.12 * sr);
                    e += std::pow (b.getRMSLevel (0, start, n), 2.0);
                }

                return (float) (10.0 * std::log10 (e + 1.0e-20));
            };

            const float crestGain = crest (more.run (kick, sr)) - crest (kick);
            const float tailGain = tailDb (less.run (kick, sr)) - tailDb (kick);
            check (crestGain > 2.0f && tailGain < -4.0f,
                   "DOC ART Transient : attaque +100 % : "_fr + juce::String (crestGain, 1) + " dB de crête en plus ; maintien -100 % : la queue baisse de "_fr
                     + juce::String (-tailGain, 1) + " dB");
        }

        // Limiteur : rien au-dessus du plafond
        {
            juce::AudioBuffer<float> song (2, (int) (6.0 * sr));
            juce::Random random (5);

            for (int i = 0; i < song.getNumSamples(); ++i)
            {
                const double t = std::fmod (i / sr, 0.5);
                const float v = (float) (0.6 * std::exp (-t * 10.0) * std::sin (juce::MathConstants<double>::twoPi * 60.0 * t))
                              + 0.08f * (random.nextFloat() * 2.0f - 1.0f);
                song.setSample (0, i, v);
                song.setSample (1, i, v * 0.9f);
            }

            Runner lim (Fx::limiterDescriptor());
            lim.set ("gain", 12).set ("ceiling", -1);
            const auto out = lim.run (song, sr);
            const auto before = Loudness::analyse (song, sr), after = Loudness::analyse (out, sr);
            check (after.truePeak <= -0.95f && after.integrated > before.integrated + 6.0f && lim.latency == Fx::Dsp::TruePeakLimiter::latencyFor (sr),
                   "DOC ART Limiteur, Gain +12 dB, plafond -1 : crête réelle "_fr + Loudness::dbtpText (after.truePeak) + ", "
                     + Loudness::lufsText (before.integrated) + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + Loudness::lufsText (after.integrated)
                     + ", retard de " + juce::String (lim.latency) + " échantillons annoncé au studio"_fr);
        }

        next();
    });

    // s1) L'espace et la couleur, hors ligne
    steps.push_back ([check, info] (std::function<void()> next)
    {
        constexpr double sr = 48000.0;
        juce::AudioBuffer<float> impulse (2, (int) (5.0 * sr));
        impulse.clear();
        impulse.setSample (0, 0, 1.0f);
        impulse.setSample (1, 0, 1.0f);

        // Reverb : la durée annoncée (-60 dB) se retrouve dans la mesure (intégration de Schroeder)
        {
            Runner rev (Fx::reverbDescriptor());
            rev.set ("space", 1).set ("decay", 2.0f).set ("predelay", 20).set ("damping", 20000).set ("lowCut", 20).set ("highCut", 20000)
               .set ("mix", 100).set ("early", 0);
            const auto out = rev.run (impulse, sr);
            std::vector<double> edc ((size_t) out.getNumSamples(), 0.0);
            double acc = 0.0;

            for (int i = out.getNumSamples(); --i >= 0;)
            {
                const double l = out.getSample (0, i), r = out.getSample (1, i);
                acc += l * l + r * r;
                edc[(size_t) i] = acc;
            }

            auto timeAt = [&] (double db)
            {
                for (size_t i = 0; i < edc.size(); ++i)
                    if (10.0 * std::log10 (edc[i] / edc[0] + 1.0e-30) <= db)
                        return i / sr;

                return 99.0;
            };

            const double rt60 = 3.0 * (timeAt (-25.0) - timeAt (-5.0));
            float before = 0.0f;

            for (int i = 0; i < (int) (0.019 * sr); ++i)
                before = juce::jmax (before, std::abs (out.getSample (0, i)));

            double lr = 0.0, ll = 0.0, rr = 0.0;

            for (int i = (int) (0.1 * sr); i < (int) (1.0 * sr); ++i)
            {
                const double l = out.getSample (0, i), r = out.getSample (1, i);
                lr += l * r; ll += l * l; rr += r * r;
            }

            const double corr = lr / std::sqrt (ll * rr + 1.0e-30);
            check (std::abs (rt60 - 2.0) < 0.5 && before < 1.0e-6f && std::abs (corr) < 0.5,
                   "V6, étape 3 : DOC ART Reverb, durée 2 s : "_fr + juce::String (rt60, 2) + " s mesurées (-60 dB), rien avant le pré-délai, "_fr
                     "gauche et droite différentes (corrélation "_fr + juce::String (corr, 2) + ")");

            Runner longer (Fx::reverbDescriptor());
            longer.set ("space", 2).set ("decay", 5.0f).set ("damping", 20000).set ("mix", 100).set ("early", 0).set ("lowCut", 20);
            const auto out2 = longer.run (impulse, sr);
            const float tail1 = rmsDb (out2, 0, (int) (2.0 * sr), (int) (0.5 * sr)), tail2 = rmsDb (out, 0, (int) (2.0 * sr), (int) (0.5 * sr));
            check (tail1 > tail2 + 10.0f, "Durée 5 s : à 2 secondes, la queue est encore "_fr + juce::String (tail1 - tail2, 1) + " dB plus forte qu'avec 2 s");
        }

        // Delay : l'écho tombe pile sur la note
        {
            Runner del (Fx::delayDescriptor());
            del.set ("sync", 1).set ("note", 8).set ("feedback", 50).set ("lowCut", 20).set ("highCut", 20000).set ("mix", 100);
            const auto out = del.run (impulse, sr, 480, {}, 120.0);
            int first = 0;
            float best = 0.0f;

            for (int i = 100; i < (int) (0.75 * sr); ++i)
                if (std::abs (out.getSample (0, i)) > best)
                {
                    best = std::abs (out.getSample (0, i));
                    first = i;
                }

            // Les répétitions, mesurées sur une note de 1 kHz (hors des filtres des échos)
            juce::AudioBuffer<float> burst (2, (int) (2.0 * sr));
            burst.clear();

            for (int i = 0; i < (int) (0.02 * sr); ++i)
                for (int c = 0; c < 2; ++c)
                    burst.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr));

            Runner repeats (Fx::delayDescriptor());
            repeats.set ("sync", 1).set ("note", 8).set ("feedback", 50).set ("lowCut", 20).set ("highCut", 20000).set ("mix", 100);
            const auto echoes = repeats.run (burst, sr, 480, {}, 120.0);
            const float echo1 = echoes.getRMSLevel (0, (int) (0.5 * sr), (int) (0.02 * sr)), echo2 = echoes.getRMSLevel (0, (int) (1.0 * sr), (int) (0.02 * sr));
            check (std::abs (first - 24000) <= 1 && std::abs (echo2 / echo1 - 0.5f) < 0.03f,
                   "DOC ART Delay, 1/4 à 120 BPM : premier écho à "_fr + juce::String (first) + " échantillons (24 000 = 500 ms), le suivant à "_fr
                     + juce::String (100.0f * echo2 / echo1, 0) + " % (répétitions 50 %)"_fr);

            Runner dotted (Fx::delayDescriptor());
            dotted.set ("note", 6).set ("mode", 1).set ("feedback", 50).set ("lowCut", 20).set ("highCut", 20000).set ("mix", 100);
            const auto pp = dotted.run (impulse, sr, 480, {}, 100.0);
            const int e1 = (int) (0.45 * sr), e2 = (int) (0.90 * sr);   // 1/8 pointée à 100 BPM = 450 ms
            const float l1 = pp.getMagnitude (0, e1 - 4, 8), r1 = pp.getMagnitude (1, e1 - 4, 8);
            const float l2 = pp.getMagnitude (0, e2 - 4, 8), r2 = pp.getMagnitude (1, e2 - 4, 8);
            check (l1 > 0.3f && r1 < 0.01f && r2 > 0.15f && l2 < 0.01f,
                   "Ping-pong, 1/8 pointée à 100 BPM (450 ms) : le 1er écho à gauche, le 2e à droite"_fr);
        }

        // Saturation : des harmoniques qui montent avec le gain, pas de repliement, volume constant, mélange en phase
        {
            const auto tone = sine (sr, 1000.0, 1.0, 0.25f);
            auto h3 = [&] (float drive)
            {
                Runner sat (Fx::saturationDescriptor());
                sat.set ("drive", drive).set ("type", 0);
                const auto out = sat.run (tone, sr);
                const int a = (int) (0.4 * sr), n = 8192;
                return Fx::gainToDb (bufferTone (out, 0, a, n, sr, 3000.0) / bufferTone (out, 0, a, n, sr, 1000.0));
            };

            const float clean = h3 (0.0f), hot = h3 (18.0f);

            // Sans suréchantillonnage, la 3e harmonique d'un 9 kHz (27 kHz) reviendrait à 21 kHz
            Runner alias (Fx::saturationDescriptor());
            alias.set ("drive", 12).set ("type", 3);
            const auto high = sine (sr, 9000.0, 1.0, 0.5f);
            const auto aOut = alias.run (high, sr);
            const float folded = Fx::gainToDb (bufferTone (aOut, 0, (int) (0.4 * sr), 8192, sr, 21000.0)
                                               / bufferTone (aOut, 0, (int) (0.4 * sr), 8192, sr, 9000.0));

            Runner level (Fx::saturationDescriptor());
            level.set ("drive", 12).set ("type", 1);
            const auto quiet = sine (sr, 500.0, 1.0, juce::Decibels::decibelsToGain (-18.0f) * 1.414f);
            const float kept = rmsDb (level.run (quiet, sr), 0, (int) (0.3 * sr), (int) (0.5 * sr)) - rmsDb (quiet, 0, (int) (0.3 * sr), (int) (0.5 * sr));

            Runner half (Fx::saturationDescriptor());
            half.set ("drive", 0).set ("type", 3).set ("mix", 50).set ("autoGain", 0);
            const auto t5k = sine (sr, 5000.0, 1.0, 0.05f);
            const float combed = rmsDb (half.run (t5k, sr), 0, (int) (0.3 * sr), (int) (0.5 * sr)) - rmsDb (t5k, 0, (int) (0.3 * sr), (int) (0.5 * sr));

            check (clean < -40.0f && hot > clean + 25.0f && folded < -50.0f && std::abs (kept) < 1.5f && std::abs (combed) < 1.0f,
                   "DOC ART Saturation : 3e harmonique "_fr + juce::String (clean, 0) + " dB sans gain, " + juce::String (hot, 0)
                     + " dB à +18 dB ; repliement de la 3e harmonique d'un 9 kHz : "_fr + juce::String (folded, 0) + " dB (suréchantillonné 4 fois) ; "_fr
                     "volume constant : " + juce::String (kept, 1) + " dB ; mélange à 50 % sans filtrage en peigne : "_fr + juce::String (combed, 2) + " dB");
        }

        // Stéréo : mono à 0 %, côté doublé à 200 %, graves en mono, phase
        {
            juce::AudioBuffer<float> noise (2, (int) (2.0 * sr));
            juce::Random random (3);

            for (int i = 0; i < noise.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    noise.setSample (c, i, 0.2f * (random.nextFloat() * 2.0f - 1.0f));

            auto sideDb = [] (const juce::AudioBuffer<float>& b)
            {
                double e = 0.0;

                for (int i = b.getNumSamples() / 4; i < b.getNumSamples(); ++i)
                {
                    const double side = 0.5 * (b.getSample (0, i) - b.getSample (1, i));
                    e += side * side;
                }

                return (float) (10.0 * std::log10 (e / (0.75 * b.getNumSamples()) + 1.0e-30));
            };

            Runner zero (Fx::imagerDescriptor());
            zero.set ("lowWidth", 0).set ("midWidth", 0).set ("highWidth", 0);
            const auto mono = zero.run (noise, sr);
            float diff = 0.0f;

            for (int i = 0; i < mono.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (mono.getSample (0, i) - mono.getSample (1, i)));

            Runner normal (Fx::imagerDescriptor()), wide (Fx::imagerDescriptor());
            wide.set ("lowWidth", 200).set ("midWidth", 200).set ("highWidth", 200);
            const float widened = sideDb (wide.run (noise, sr)) - sideDb (normal.run (noise, sr));

            auto opposite = [sr] (double hz)
            {
                juce::AudioBuffer<float> b (2, (int) (1.0 * sr));

                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr);
                    b.setSample (0, i, v);
                    b.setSample (1, i, -v);
                }

                return b;
            };

            Runner bass (Fx::imagerDescriptor());
            bass.set ("monoBass", 1).set ("lowFreq", 120);
            const auto low = opposite (40.0), mid = opposite (2000.0);
            const float lowSide = sideDb (bass.run (low, sr)) - sideDb (low);
            const float midSide = sideDb (bass.run (mid, sr)) - sideDb (mid);
            const float corrOpposite = bass.meters.values[0].load();

            Runner flat (Fx::imagerDescriptor());
            float worst = 0.0f;

            for (const double hz : { 80.0, 200.0, 1000.0, 4000.0, 9000.0 })
            {
                const auto t = sine (sr, hz, 0.6, 0.25f);
                worst = juce::jmax (worst, std::abs (rmsDb (flat.run (t, sr), 0, (int) (0.3 * sr), (int) (0.25 * sr))
                                                     - rmsDb (t, 0, (int) (0.3 * sr), (int) (0.25 * sr))));
            }

            const float corrMono = flat.meters.values[0].load();
            check (diff < 1.0e-5f && std::abs (widened - 6.02f) < 0.5f && lowSide < -30.0f && std::abs (midSide) < 0.5f && worst < 0.1f
                     && corrMono > 0.99f && corrOpposite < -0.99f,
                   "DOC ART Stéréo : largeur 0 % = mono parfait ; 200 % = côté "_fr + juce::String (widened, 1) + " dB ; graves en mono : un 40 Hz "
                     "en opposition de phase baisse de " + juce::String (-lowSide, 0) + " dB, un 2 kHz garde sa largeur (" + juce::String (midSide, 2)
                     + " dB) ; à 100 % le niveau ne bouge pas ("_fr + juce::String (worst, 2) + " dB au pire) ; phase : +1 en mono, -1 en opposition");
        }

        next();
    });

    // d2) Tous les effets DOC ART : stables avec n'importe quels réglages, et légers
    steps.push_back ([check, info] (std::function<void()> next)
    {
        constexpr double sr = 48000.0;
        juce::AudioBuffer<float> torture (2, (int) (0.6 * sr));
        juce::Random random (11);

        for (int i = 0; i < torture.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                torture.setSample (c, i, i < (int) (0.2 * sr) ? random.nextFloat() * 2.0f - 1.0f
                                                               : (i == (int) (0.3 * sr) ? 1.0f : 0.0f));

        juce::StringArray unstable, slow;
        int sets = 0;

        for (auto* d : Fx::getAllDescriptors())
        {
            for (int k = 0; k < 10 + (int) d->presets.size(); ++k)
            {
                Runner r (*d);

                if (k < (int) d->presets.size())
                {
                    for (auto& [id, v] : d->presets[(size_t) k].values)
                        if (d->indexOf (id) >= 0)
                            r.set (id, v);
                }
                else if (k > (int) d->presets.size())
                {
                    for (size_t i = 0; i < d->params.size(); ++i)
                        r.p[i] = d->params[i].getRange().convertFrom0to1 (random.nextFloat());
                }

                const auto out = r.run (torture, sr, 128 + 64 * (k % 4));
                ++sets;

                for (int c = 0; c < 2; ++c)
                {
                    const float m = out.getMagnitude (c, 0, out.getNumSamples());

                    if (! std::isfinite (m) || m > 16.0f)
                        unstable.addIfNotAlreadyThere (d->name);
                }
            }

            Runner normal (*d);
            juce::AudioBuffer<float> noise (2, (int) (5.0 * sr));

            for (int i = 0; i < noise.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    noise.setSample (c, i, 0.2f * (random.nextFloat() * 2.0f - 1.0f));

            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            normal.run (noise, sr, 256);
            const double factor = 5000.0 / juce::jmax (0.1, juce::Time::getMillisecondCounterHiRes() - t0);
            info (d->name + " : " + juce::String (factor, 0) + " fois plus vite que le temps réel (stéréo, 48 kHz)"_fr);

            if (factor < 20.0)
                slow.add (d->name);
        }

        check (unstable.isEmpty(), "Les "_fr + juce::String ((int) Fx::getAllDescriptors().size()) + " effets DOC ART restent stables : "
                                     + juce::String (sets) + " réglages (d'usine et au hasard) sur du bruit, un clic et du silence"_fr
                                     + (unstable.isEmpty() ? juce::String() : " - instables : " + unstable.joinIntoString (", ")));
        check (slow.isEmpty(), "Chaque effet DOC ART tourne au moins 20 fois plus vite que le temps réel"_fr
                                 + (slow.isEmpty() ? juce::String() : " - trop lents : " + slow.joinIntoString (", ")));
        next();
    });

    // d3) Tous les effets DOC ART dans le studio : réglages d'usine, projet, fenêtre
    steps.push_back ([sp, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* track = makeToneTrack (edit, sp->getSessionFile().getParentDirectory(), "Test effets", 440.0, 0.2f, 1.0);
        auto plugins = std::make_shared<juce::Array<NativePlugin*>>();
        bool presetsOk = true;

        for (auto* d : Fx::getAllDescriptors())
        {
            auto p = edit.getPluginCache().createNewPlugin (d->xmlType, {});

            if (auto* n = dynamic_cast<NativePlugin*> (p.get()); n != nullptr && track != nullptr)
            {
                track->pluginList.insertPlugin (p, 0, nullptr);
                plugins->add (n);

                for (int k = 0; k < (int) d->presets.size(); ++k)
                {
                    n->applyFactoryPreset (k);

                    for (auto& [id, v] : d->presets[(size_t) k].values)
                        presetsOk = presetsOk && std::abs (n->getValue (id) - v) < 0.001f + std::abs (v) * 1.0e-4f;
                }

                n->applyFactoryPreset (0);
            }
        }

        check (plugins->size() == (int) Fx::getAllDescriptors().size() && presetsOk,
               "Les effets DOC ART se placent sur une piste ; chaque réglage d'usine donne bien ses valeurs"_fr);

        // Enregistrés dans le projet
        for (auto* n : *plugins)
            n->setValue ("out", -3.5f);

        edit.flushState();
        te::Edit::Options eo { edit.engine, edit.state.createCopy(), te::ProjectItemID::createNewID (te::ProjectID {}) };
        eo.role = te::Edit::forRendering;
        eo.numUndoLevelsToStore = 0;
        auto copy = te::Edit::createEdit (std::move (eo));
        juce::StringArray kept;


        if (copy != nullptr)
            for (auto* t : te::getAudioTracks (*copy))
                for (auto* p : t->pluginList)
                    if (auto* n = dynamic_cast<NativePlugin*> (p); n != nullptr && std::abs (n->getValue ("out") + 3.5f) < 0.001f)
                        kept.addIfNotAlreadyThere (n->getPluginType());

        juce::StringArray missing;

        for (auto* n : *plugins)
            if (! kept.contains (n->getPluginType()))
                missing.add (n->getName());

        bool typesIntact = true;

        for (auto* n : *plugins)
            typesIntact = typesIntact && n->state[te::IDs::type].toString() == n->getDescriptor().xmlType;

        check (typesIntact, "Les réglages des effets sont rangés à part (fx_...) : le type de chaque effet reste intact dans le projet"_fr);
        check (missing.isEmpty(), "Rouverts depuis le projet : les "_fr + juce::String (plugins->size()) + " effets gardent leurs réglages"_fr
                                    + (missing.isEmpty() ? juce::String() : " - perdus : " + missing.joinIntoString (", ")));
        copy.reset();

        // Les fenêtres, une par une
        auto index = std::make_shared<int> (0);
        auto opened = std::make_shared<int> (0);
        auto loop = std::make_shared<std::function<void()>>();

        *loop = [sp, check, outDir, track, plugins, index, opened, loop, next]
        {
            if (*index >= plugins->size())
            {
                check (*opened == plugins->size(), "Les fenêtres des "_fr + juce::String (plugins->size())
                                                     + " effets s'ouvrent (capture-fx-*.png) : même en-tête, réglages, ACTIF, Entrée / Sortie"_fr);

                if (sp != nullptr && track != nullptr)
                    Tracks::deleteTracks (*sp->getEdit(), { track });

                // On casse la boucle plus tard : cette fonction est en train de s'exécuter
                juce::MessageManager::callAsync ([loop] { *loop = nullptr; });
                next();
                return;
            }

            auto* n = (*plugins)[*index];
            n->showWindowExplicitly();

            juce::Timer::callAfterDelay (450, [n, outDir, index, opened, loop]
            {
                auto* window = findWindowNamed (n->getName());

                if (window == nullptr)
                    window = findWindowNamed (EditHelpers::getPluginDisplayName (*n));

                const auto id = n->getDescriptor().shortName.toLowerCase().replaceCharacter (' ', '-');

                if (window != nullptr && saveSnapshot (*window, outDir.getChildFile ("capture-fx-" + id + ".png")))
                    ++*opened;

                n->hideWindowForShutdown();
                ++*index;

                if (*loop)
                    (*loop)();
            });
        };

        (*loop)();
    });
}
