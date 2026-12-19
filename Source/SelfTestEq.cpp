// =============================================================================
//  Tests automatiques de la phase 8 : la famille Égaliseurs.
//  Le son de chaque égaliseur mesuré hors moteur (EQ Pro D 4 : Mid / Side, encoche, inclinaison, bande dynamique,
//  suivi de la voix, solo, niveau compensé, analyseur avant / après, fréquences repérées, Match ; EQ 31 bandes ;
//  Pultec, API, Neve, SSL : courbes et caractère sonore), la stabilité, les réglages d'usine, le menu, les anciens
//  projets, et la vraie fenêtre de chacun (courbe de l'écran comparée au son mesuré, gestes, 150 % gardé).
// =============================================================================

#include "SelfTestKit.h"
#include "Mixer.h"
#include "EditHelpers.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"
#include "Fx/FxRack.h"
#include "Fx/FxEqCommon.h"

using namespace SelfTestKit;

namespace EqTest
{
    constexpr double sr = 48000.0;

    /** Fait tourner le traitement d'un effet, bloc par bloc. */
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

        juce::AudioBuffer<float> run (const juce::AudioBuffer<float>& in, int block = 480)
        {
            proc = d.createProcessor();
            proc->meters = &meters;
            proc->analyzer = &fifo;
            proc->prepare (sr, block);
            proc->reset();
            auto out = in;
            const int nc = juce::jmin (2, out.getNumChannels());

            for (int pos = 0; pos < out.getNumSamples(); pos += block)
            {
                const int len = juce::jmin (block, out.getNumSamples() - pos);
                Fx::ProcessContext ctx;
                ctx.sampleRate = sr;
                ctx.playing = true;
                float* ch[2] = { out.getWritePointer (0, pos), nc > 1 ? out.getWritePointer (1, pos) : nullptr };
                proc->process (ch, nc, len, p.data(), ctx);
            }

            return out;
        }

        const Fx::Descriptor& d;
        std::vector<float> p;
        std::unique_ptr<Fx::Processor> proc;
        Fx::Meters meters;
        Fx::SampleFifo fifo { 1 << 16 };
    };

    /** Une somme de sinus (fréquence, amplitude) ; side = gauche et droite opposées. */
    juce::AudioBuffer<float> tones (std::vector<std::pair<double, float>> list, double seconds, bool side = false)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));
        b.clear();

        for (auto& [hz, amp] : list)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr);
                b.addSample (0, i, v);
                b.addSample (1, i, side ? -v : v);
            }

        return b;
    }

    juce::AudioBuffer<float> noise (double seconds, float amp, int seed)
    {
        juce::Random random (seed);
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float v = amp * (random.nextFloat() * 2.0f - 1.0f);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        return b;
    }

    /** Amplitude (dB) d'une fréquence entre t et t + w (Goertzel, fenêtre de Hann). */
    float toneDb (const juce::AudioBuffer<float>& b, double hz, double t, double w, int channel = 0)
    {
        const int start = (int) (t * sr), len = juce::jmin ((int) (w * sr), b.getNumSamples() - start);
        const double k = juce::MathConstants<double>::twoPi * hz / sr, coeff = 2.0 * std::cos (k);
        double s1 = 0.0, s2 = 0.0;

        for (int i = 0; i < len; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (len - 1));
            const double s = b.getSample (channel, start + i) * win + coeff * s1 - s2;
            s2 = s1;
            s1 = s;
        }

        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return Fx::gainToDb ((float) (4.0 * std::sqrt (juce::jmax (0.0, power)) / len));
    }

    float rmsDb (const juce::AudioBuffer<float>& b, double t, double w)
    {
        return Fx::gainToDb (b.getRMSLevel (0, (int) (t * sr), (int) (w * sr)));
    }

    /** Gain mesuré (dB) d'un effet à une fréquence, sinus à -20 dBFS. */
    float gainAt (Runner& r, double hz, float amp = 0.1f)
    {
        const auto in = tones ({ { hz, amp } }, 0.6);
        return toneDb (r.run (in), hz, 0.3, 0.25) - toneDb (in, hz, 0.3, 0.25);
    }

    /** Spectre moyen (grille de l'analyseur) d'un son. */
    std::vector<float> spectrum (const juce::AudioBuffer<float>& b)
    {
        Fx::Eq::SpectrumAverage avg;
        avg.add (b.getReadPointer (0), b.getNumSamples());
        return avg.gridDb (sr);
    }

    /** Écart moyen (dB) entre deux spectres de 60 Hz à 12 kHz, le niveau moyen retiré. */
    float spectrumDistance (const std::vector<float>& a, const std::vector<float>& b)
    {
        double mean = 0.0, sum = 0.0;
        int n = 0;

        for (int i = 0; i < Fx::Eq::gridSize; ++i)
            if (Fx::Eq::gridFreq (i) >= 150.0 && Fx::Eq::gridFreq (i) <= 6000.0)
            {
                mean += a[(size_t) i] - b[(size_t) i];
                ++n;
            }

        mean /= juce::jmax (1, n);
        n = 0;

        for (int i = 0; i < Fx::Eq::gridSize; ++i)
            if (Fx::Eq::gridFreq (i) >= 60.0 && Fx::Eq::gridFreq (i) <= 12000.0)
            {
                sum += std::abs (a[(size_t) i] - b[(size_t) i] - mean);
                ++n;
            }

        return (float) (sum / juce::jmax (1, n));
    }

    juce::String n2 (float v)       { return juce::String (v, 2); }
    juce::String n1 (float v)       { return juce::String (v, 1); }

    juce::Component* editorOf (te::Plugin::EditorComponent& ec)
    {
        return ec.getNumChildComponents() > 0 ? ec.getChildComponent (0) : nullptr;
    }

    /** Les 6 égaliseurs de la famille. */
    std::vector<const Fx::Descriptor*> family()
    {
        return { &Fx::eqDescriptor(), &Fx::eq31Descriptor(), &Fx::pultecDescriptor(), &Fx::apiEqDescriptor(), &Fx::neveEqDescriptor(),
                 &Fx::sslEqDescriptor() };
    }

    /** Harmoniques 2 et 3 (dB sous le fondamental) d'un sinus traité. */
    std::pair<float, float> harmonics (const Fx::Descriptor& d, std::vector<std::pair<juce::String, float>> settings, double hz, float amp)
    {
        Runner r (d);

        for (auto& [id, v] : settings)
            r.set (id, v);

        const auto out = r.run (tones ({ { hz, amp } }, 1.0));
        const float f = toneDb (out, hz, 0.4, 0.5);
        return { toneDb (out, hz * 2.0, 0.4, 0.5) - f, toneDb (out, hz * 3.0, 0.4, 0.5) - f };
    }

    /** Un son à « voix » : un fondamental et ses 12 harmoniques. */
    juce::AudioBuffer<float> harmonicTone (double f0, double seconds)
    {
        std::vector<std::pair<double, float>> list;

        for (int h = 1; h <= 12; ++h)
            list.push_back ({ f0 * h, 0.05f });

        return tones (list, seconds);
    }
}

using namespace EqTest;

void SelfTestKit::addEqTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto& eq = Fx::eqDescriptor();

    //==============================================================================
    // q1) EQ Pro D 4 : Mid / Side, encoche, inclinaison
    steps.push_back ([check, info, &eq] (std::function<void()> next)
    {
        info ("--- Phase 8 : famille Égaliseurs ---"_fr);

        auto mono = [&] (int mode, bool side)
        {
            Runner r (eq);
            r.set ("mFreq", 1000).set ("mGain", -12).set ("mQ", 1).set ("mMode", (float) mode);
            const auto in = tones ({ { 1000.0, 0.2f } }, 0.6, side);
            return toneDb (r.run (in), 1000.0, 0.3, 0.25) - toneDb (in, 1000.0, 0.3, 0.25);
        };

        const float sideOnMono = mono (2, false), sideOnSide = mono (2, true), midOnMono = mono (1, false), midOnSide = mono (1, true);
        const float stereoMono = mono (0, false);
        check (std::abs (sideOnMono) < 0.1f && std::abs (sideOnSide + 12.0f) < 0.3f && std::abs (midOnMono + 12.0f) < 0.3f
                 && std::abs (midOnSide) < 0.1f && std::abs (stereoMono + 12.0f) < 0.3f,
               "EQ Pro D 4, Mid / Side : bande -12 dB en Side : "_fr + n2 (sideOnMono) + " dB sur un son au centre, " + n2 (sideOnSide)
                 + " dB sur les côtés ; en Mid : "_fr + n2 (midOnMono) + " / " + n2 (midOnSide) + " dB ; en Stéréo : "_fr + n2 (stereoMono) + " dB");

        Runner notch (eq);
        notch.set ("mType", 1).set ("mFreq", 1000).set ("mQ", 4);
        const float nC = gainAt (notch, 1000.0), nO = gainAt (notch, 500.0);
        Runner tilt (eq);
        tilt.set ("mType", 2).set ("mFreq", 1000).set ("mGain", 6);
        const float tLow = gainAt (tilt, 30.0), tHigh = gainAt (tilt, 18000.0), tMid = gainAt (tilt, 1000.0);
        check (nC < -30.0f && nO > -0.6f && std::abs (tLow + 3.0f) < 0.4f && std::abs (tHigh - 3.0f) < 0.4f && std::abs (tMid) < 0.3f,
               "Encoche à 1 kHz : "_fr + n1 (nC) + " dB au centre, " + n2 (nO) + " dB à 500 Hz ; inclinaison +6 dB pivot 1 kHz : "_fr
                 + n2 (tLow) + " dB à 30 Hz, "_fr + n2 (tMid) + " dB à 1 kHz, "_fr + n2 (tHigh) + " dB à 18 kHz"_fr);
        next();
    });

    //==============================================================================
    // q2) Bande dynamique (moteur de l'Égaliseur dynamique de la famille Multibande)
    steps.push_back ([check, &eq] (std::function<void()> next)
    {
        auto measure = [&] (float amp, float range)
        {
            Runner r (eq);
            r.set ("mFreq", 1000).set ("mGain", 0).set ("mQ", 1).set ("mDyn", 1).set ("mThr", -30).set ("mRange", range);
            const auto in = tones ({ { 1000.0, amp } }, 1.0);
            const auto out = r.run (in);
            return std::pair<float, float> { toneDb (out, 1000.0, 0.6, 0.3) - toneDb (in, 1000.0, 0.6, 0.3), r.meters.values[2].load() };
        };

        const auto loud = measure (0.5f, -9), quiet = measure (0.01f, -9), lift = measure (0.5f, 6);
        Runner other (eq);
        other.set ("mFreq", 1000).set ("mQ", 2).set ("mDyn", 1).set ("mThr", -30).set ("mRange", -9);
        const auto mix = tones ({ { 1000.0, 0.5f }, { 100.0, 0.2f } }, 1.0);
        const auto mixOut = other.run (mix);
        const float far = toneDb (mixOut, 100.0, 0.6, 0.3) - toneDb (mix, 100.0, 0.6, 0.3);
        check (loud.first < -7.5f && loud.first > -10.0f && std::abs (quiet.first) < 0.3f && lift.first > 5.0f && lift.first < 6.6f
                 && std::abs (far) < 0.5f && loud.second < -7.0f,
               "EQ Pro D 4, bande dynamique (seuil -30 dB, plage -9 dB) : son fort à 1 kHz baissé de "_fr + n2 (-loud.first)
                 + " dB, son faible " + n2 (quiet.first) + " dB ; plage +6 dB : monte de " + n2 (lift.first)
                 + " dB ; 100 Hz à côté : "_fr + n2 (far) + " dB ; l'écran reçoit "_fr + n1 (loud.second) + " dB");
        next();
    });

    //==============================================================================
    // q3) Suivi de la hauteur de la voix : une coupe réglée pour 220 Hz suit la note chantée
    steps.push_back ([check, &eq] (std::function<void()> next)
    {
        auto cutOf10th = [&] (bool track, double f0, float& heard)
        {
            Runner r (eq);
            r.set ("hmFreq", 2200).set ("hmGain", -12).set ("hmQ", 8).set ("hmTrack", track ? 1.0f : 0.0f).set ("trackRef", 220);
            const auto in = harmonicTone (f0, 1.2);
            const auto out = r.run (in);
            heard = r.meters.values[6].load();
            return toneDb (out, f0 * 10.0, 0.7, 0.4) - toneDb (in, f0 * 10.0, 0.7, 0.4);
        };

        float f330 = 0.0f, f220 = 0.0f, fOff = 0.0f;
        const float followed = cutOf10th (true, 330.0, f330), still = cutOf10th (false, 330.0, fOff), at220 = cutOf10th (true, 220.0, f220);
        check (followed < -9.0f && still > -2.0f && at220 < -9.0f && std::abs (f330 - 330.0f) < 330.0f * 0.02f && std::abs (f220 - 220.0f) < 220.0f * 0.02f,
               "EQ Pro D 4, suivi de la voix (coupe -12 dB réglée sur 2,2 kHz pour une note à 220 Hz) : note chantée 330 Hz "_fr
                 "repérée à "_fr + n1 (f330) + " Hz, sa 10e harmonique (3,3 kHz) baissée de "_fr + n2 (-followed) + " dB (sans suivi : "
                 + n2 (-still) + " dB) ; note à 220 Hz repérée à "_fr + n1 (f220) + " Hz, 2,2 kHz baissés de "_fr + n2 (-at220) + " dB");
        next();
    });

    //==============================================================================
    // q4) Solo d'une bande, niveau compensé (A/B au même volume), analyseur avant / après
    steps.push_back ([check, &eq] (std::function<void()> next)
    {
        Runner solo (eq);
        solo.set ("mFreq", 1000).set ("mGain", 6).set ("mQ", 2).set ("mSolo", 1);
        const auto in = tones ({ { 1000.0, 0.1f }, { 100.0, 0.1f }, { 8000.0, 0.1f } }, 0.6);
        const auto out = solo.run (in);
        const float sC = toneDb (out, 1000.0, 0.3, 0.25) + 20.0f, sLow = toneDb (out, 100.0, 0.3, 0.25) + 20.0f,
                    sHigh = toneDb (out, 8000.0, 0.3, 0.25) + 20.0f;

        auto level = [&] (bool autoGain)
        {
            Runner r (eq);
            r.set ("highFreq", 2000).set ("highGain", 12).set ("autoGain", autoGain ? 1.0f : 0.0f);
            const auto src = tones ({ { 200.0, 0.1f }, { 5000.0, 0.1f } }, 3.0);
            return rmsDb (r.run (src), 2.4, 0.5) - rmsDb (src, 2.4, 0.5);
        };

        const float raw = level (false), compensated = level (true);

        Runner an (eq);
        an.set ("mFreq", 1000).set ("mGain", -6).set ("mQ", 1);
        const auto src = tones ({ { 1000.0, 0.2f } }, 0.3);
        const auto processed = an.run (src);
        const int ready = an.fifo.getNumReady();
        std::vector<float> pairs ((size_t) ready);
        an.fifo.pull (pairs.data(), ready);
        float preErr = 0.0f, postErr = 0.0f;

        for (int i = 0; i + 1 < ready && i / 2 < src.getNumSamples(); i += 2)
        {
            preErr = juce::jmax (preErr, std::abs (pairs[(size_t) i] - src.getSample (0, i / 2)));
            postErr = juce::jmax (postErr, std::abs (pairs[(size_t) i + 1] - processed.getSample (0, i / 2)));
        }

        Runner off (eq);
        off.set ("analyzer", 0);
        off.run (src);

        check (std::abs (sC) < 0.5f && sLow < -25.0f && sHigh < -15.0f,
               "EQ Pro D 4, écouter une bande seule (touche S) : la bande à 1 kHz s'entend ("_fr + n2 (sC) + " dB), 100 Hz "
                 + n1 (sLow) + " dB, 8 kHz " + n1 (sHigh) + " dB");
        check (raw > 6.0f && std::abs (compensated) < 1.0f,
               "EQ Pro D 4, niveau compensé : plateau aigu +12 dB = "_fr + n2 (raw) + " dB plus fort ; compensé : "_fr + n2 (compensated)
                 + " dB (A/B au même volume)"_fr);
        check (ready == 2 * src.getNumSamples() && preErr < 1.0e-6f && postErr < 1.0e-6f && off.fifo.getNumReady() == 0,
               "EQ Pro D 4, analyseur avant / après : "_fr + juce::String (ready / 2) + " paires reçues pour "_fr + juce::String (src.getNumSamples())
                 + " échantillons, avant = son d'entrée, après = son traité (écarts "_fr + juce::String (preErr, 7) + " / "
                 + juce::String (postErr, 7) + ") ; analyseur à l'arrêt : rien envoyé"_fr);
        next();
    });

    //==============================================================================
    // q5) Spectre mesuré, fréquences dominantes et résonances repérées, Match vers une référence
    steps.push_back ([check, &eq] (std::function<void()> next)
    {
        // Un son connu : 1 kHz à -6 dBFS, 3 kHz à -20 dBFS, un léger bruit
        auto src = tones ({ { 1000.0, 0.5f }, { 3000.0, 0.1f } }, 2.0);
        const auto hiss = noise (2.0, 0.001f, 3);

        for (int i = 0; i < src.getNumSamples(); ++i)
            src.addSample (0, i, hiss.getSample (0, i));

        const auto grid = spectrum (src);
        int at1k = 0;

        for (int i = 0; i < Fx::Eq::gridSize; ++i)
            if (std::abs (std::log2 (Fx::Eq::gridFreq (i) / 1000.0)) < std::abs (std::log2 (Fx::Eq::gridFreq (at1k) / 1000.0)))
                at1k = i;

        const auto peaks = Fx::Eq::findPeaks (grid);
        const bool firstIs1k = ! peaks.empty() && std::abs (std::log2 (peaks[0].freq / 1000.0f)) < 1.0f / 24.0f;
        bool has3k = false;

        for (auto& p : peaks)
            has3k = has3k || (std::abs (std::log2 (p.freq / 3000.0f)) < 1.0f / 24.0f && p.resonance);

        const float level1k = grid[(size_t) at1k];

        // Match : la référence = le même bruit passé dans un égaliseur connu ; la proposition doit s'en rapprocher
        const auto white = noise (6.0, 0.25f, 11);
        Runner known (eq);
        known.set ("lowFreq", 120).set ("lowGain", -4).set ("mFreq", 1500).set ("mGain", 5).set ("mQ", 1).set ("highFreq", 9000).set ("highGain", 4);
        const auto current = spectrum (white), reference = spectrum (known.run (white));
        const auto proposal = Fx::Eq::proposeMatch (current, reference);
        Runner matched (eq);

        for (auto& [id, v] : proposal)
            matched.set (id, v);

        const float before = spectrumDistance (current, reference), after = spectrumDistance (spectrum (matched.run (white)), reference);
        check (firstIs1k && has3k && std::abs (level1k + 6.02f) < 0.5f,
               "EQ Pro D 4, analyseur : un sinus à -6,02 dBFS se lit "_fr + n2 (level1k) + " dB ; fréquence dominante repérée à "_fr
                 + (peaks.empty() ? juce::String ("aucune") : n1 (peaks[0].freq)) + " Hz, 3 kHz marquée qui ressort : "_fr + (has3k ? "oui" : "non"));
        check (! proposal.empty() && after < 0.6f && after < before * 0.35f,
               "EQ Pro D 4, Match : écart avec la référence "_fr + n2 (before) + " dB avant, " + n2 (after) + " dB avec la proposition ("
                 + juce::String ((int) proposal.size()) + " réglages, à valider)"_fr);
        next();
    });

    //==============================================================================
    // q6) EQ 31 bandes : curseur, plage, largeur proportionnelle
    steps.push_back ([check] (std::function<void()> next)
    {
        auto& d = Fx::eq31Descriptor();
        Runner flat (d);
        const auto in = tones ({ { 440.0, 0.3f } }, 0.3);
        const auto out = flat.run (in);
        float diff = 0.0f;

        for (int i = 0; i < in.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (out.getSample (0, i) - in.getSample (0, i)));

        Runner one (d);
        one.set ("g18", 12);
        const float c = gainAt (one, 1000.0), octave = gainAt (one, 2000.0);
        Runner half (d);
        half.set ("g18", 12).set ("range", 0);
        const float c6 = gainAt (half, 1000.0);

        Runner cq (d), pq (d);
        cq.set ("g18", 3);
        pq.set ("g18", 3).set ("qMode", 1);
        const float cqSide = gainAt (cq, 1260.0), pqSide = gainAt (pq, 1260.0), pqC = gainAt (pq, 1000.0);
        check (diff < 1.0e-6f && std::abs (c - 12.0f) < 0.3f && octave < 2.0f && std::abs (c6 - 6.0f) < 0.2f && pqSide > cqSide + 0.5f
                 && std::abs (pqC - 3.0f) < 0.2f && d.params.size() == 34,
               "EQ 31 bandes : à plat identique (écart "_fr + juce::String (diff, 7) + ") ; curseur 1 kHz à +12 : "_fr + n2 (c)
                 + " dB à 1 kHz, "_fr + n2 (octave) + " dB une octave au-dessus ; plage ± 6 dB : "_fr + n2 (c6)
                 + " dB ; +3 dB à 1,26 kHz : Q constant "_fr + n2 (cqSide) + " dB, Q proportionnel " + n2 (pqSide) + " dB (plus large)");
        next();
    });

    //==============================================================================
    // q7) Pultec, API, Neve, SSL : les courbes propres à chacun
    steps.push_back ([check] (std::function<void()> next)
    {
        auto at = [] (const Fx::Descriptor& d, std::vector<std::pair<juce::String, float>> s, double hz)
        {
            Runner r (d);

            for (auto& [id, v] : s)
                r.set (id, v);

            return gainAt (r, hz, 0.03f);
        };

        auto& pu = Fx::pultecDescriptor();
        const std::vector<std::pair<juce::String, float>> trick { { "lowFreq", 2 }, { "lowBoost", 10 }, { "lowAtten", 10 }, { "tube", 0 } };
        const float t30 = at (pu, trick, 30.0), t150 = at (pu, trick, 150.0), t1k = at (pu, trick, 1000.0);
        const float narrow = at (pu, { { "highFreq", 4 }, { "highBoost", 5 }, { "bandwidth", 0 }, { "tube", 0 } }, 5000.0);
        const float wide = at (pu, { { "highFreq", 4 }, { "highBoost", 5 }, { "bandwidth", 10 }, { "tube", 0 } }, 5000.0);
        check (t30 > 5.0f && t150 < -2.5f && std::abs (t1k) < 0.8f && wide > narrow + 2.0f,
               "Pultec : graves montés ET baissés à 60 Hz : "_fr + n2 (t30) + " dB à 30 Hz et un creux de "_fr + n2 (t150)
                 + " dB à 150 Hz (1 kHz : "_fr + n2 (t1k) + " dB) ; aigus 10 kHz, à 5 kHz : serrés "_fr + n2 (narrow) + " dB, larges " + n2 (wide) + " dB");

        auto& api = Fx::apiEqDescriptor();
        auto ratio = [&] (float g)
        {
            const std::vector<std::pair<juce::String, float>> s { { "midFreq", 2 }, { "midGain", g }, { "drive", 0 } };
            return at (api, s, 3000.0) / at (api, s, 1500.0);
        };
        const float r3 = ratio (3), r12 = ratio (12), apiC = at (api, { { "midFreq", 2 }, { "midGain", 12 }, { "drive", 0 } }, 1500.0);
        check (r3 > r12 + 0.1f && std::abs (apiC - 12.0f) < 0.5f,
               "API : largeur liée au gain (Q proportionnel) : à une octave du centre, "_fr + juce::String (r3 * 100.0f, 0) + " % du gain à +3 dB, "_fr
                 + juce::String (r12 * 100.0f, 0) + " % à +12 dB (plus serré quand on pousse) ; centre "_fr + n2 (apiC) + " dB");

        auto& ne = Fx::neveEqDescriptor();
        const std::vector<std::pair<juce::String, float>> lowLift { { "lowFreq", 2 }, { "lowGain", 10 }, { "drive", 0 } };
        float dip = 0.0f, dipF = 0.0f;

        for (double f : { 180.0, 220.0, 260.0, 300.0, 360.0, 440.0 })
            if (const float g = at (ne, lowLift, f); g < dip)
            {
                dip = g;
                dipF = (float) f;
            }

        const float n40 = at (ne, lowLift, 40.0), hpf = at (ne, { { "hpf", 2 }, { "drive", 0 } }, 40.0);
        check (n40 > 8.5f && dip < -0.5f && hpf < -12.0f,
               "Neve : plateau grave +10 dB à 110 Hz : "_fr + n2 (n40) + " dB à 40 Hz et un petit creux de "_fr + n2 (dip) + " dB vers "
                 + juce::String ((int) dipF) + " Hz ; coupe-bas 80 Hz : " + n1 (hpf) + " dB à 40 Hz"_fr);

        auto& ssl = Fx::sslEqDescriptor();
        const float s1k = at (ssl, { { "lmfFreq", 1000 }, { "lmfGain", 6 } }, 1000.0), sNeg = at (ssl, { { "hmfFreq", 3000 }, { "hmfGain", -9 } }, 3000.0);
        const float classic = at (ssl, { { "lmfFreq", 1000 }, { "lmfGain", 3 } }, 2000.0);
        const float prop = at (ssl, { { "lmfFreq", 1000 }, { "lmfGain", 3 }, { "curve", 1 } }, 2000.0);
        const float shelf = at (ssl, { { "hfFreq", 8000 }, { "hfGain", 6 } }, 18000.0);
        check (std::abs (s1k - 6.0f) < 0.1f && std::abs (sNeg + 9.0f) < 0.1f && prop > classic + 0.2f && shelf > 5.0f,
               "SSL (égaliseur de console, pas le SSL Bus) : gains exacts "_fr + n2 (s1k) + " dB (+6 demandé) et "_fr + n2 (sNeg)
                 + " dB (-9 demandé) ; courbe proportionnelle plus large à faible gain ("_fr + n2 (prop) + " dB contre " + n2 (classic)
                 + " dB à une octave) ; plateau aigu "_fr + n2 (shelf) + " dB à 18 kHz"_fr);
        next();
    });

    //==============================================================================
    // q8) Le caractère sonore de chacun (mesuré, pas seulement une courbe) : même son, même poussée
    steps.push_back ([check] (std::function<void()> next)
    {
        const auto pu = harmonics (Fx::pultecDescriptor(), { { "tube", 60 } }, 1000.0, 0.5f);
        const auto api = harmonics (Fx::apiEqDescriptor(), { { "drive", 60 } }, 1000.0, 0.5f);
        const auto ne1k = harmonics (Fx::neveEqDescriptor(), { { "drive", 60 } }, 1000.0, 0.5f);
        const auto ne50 = harmonics (Fx::neveEqDescriptor(), { { "drive", 60 } }, 50.0, 0.5f);
        const auto ssl = harmonics (Fx::sslEqDescriptor(), { { "drive", 60 } }, 1000.0, 0.5f);
        const auto sslClean = harmonics (Fx::sslEqDescriptor(), {}, 1000.0, 0.5f);

        auto thd = [] (std::pair<float, float> h) { return Fx::gainToDb (std::sqrt (Fx::dbToGain (h.first) * Fx::dbToGain (h.first) + Fx::dbToGain (h.second) * Fx::dbToGain (h.second))); };
        const float sslThd = thd (ssl);
        const bool sslCleanest = sslThd < thd (pu) - 3.0f && sslThd < thd (api) - 3.0f && sslThd < thd (ne1k) - 3.0f;

        check (pu.first > pu.second + 6.0f && api.second > api.first + 20.0f && ne50.second > ne1k.second + 6.0f && sslCleanest
                 && thd (sslClean) < -100.0f,
               "Caractère (sinus à -6 dBFS, poussée 60 %) : Pultec lampe H2 "_fr + n1 (pu.first) + " dB / H3 " + n1 (pu.second)
                 + " dB (paires = chaleur) ; API H2 " + n1 (api.first) + " / H3 " + n1 (api.second) + " dB (impaires = punch) ; Neve H3 "
                 + n1 (ne50.second) + " dB à 50 Hz contre "_fr + n1 (ne1k.second) + " dB à 1 kHz (graves plus denses) ; SSL "_fr
                 + n1 (sslThd) + " dB (le plus propre), " + n1 (thd (sslClean)) + " dB sans CONSOLE");
        next();
    });

    //==============================================================================
    // q9) Stabilité : 30 réglages au hasard par égaliseur, sur bruit, clic, silence
    steps.push_back ([check] (std::function<void()> next)
    {
        juce::Random random (88);
        juce::AudioBuffer<float> torture (2, (int) (0.6 * sr));

        for (int i = 0; i < torture.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                torture.setSample (c, i, i < (int) (0.2 * sr) ? 0.25f * (random.nextFloat() * 2.0f - 1.0f) : (i == (int) (0.3 * sr) ? 1.0f : 0.0f));

        juce::StringArray problems;
        int sets = 0;

        for (auto* d : family())
            for (int k = 0; k < 30; ++k)
            {
                Runner r (*d);

                for (size_t i = 0; i < d->params.size(); ++i)
                {
                    const auto& s = d->params[i];
                    r.p[i] = s.getRange().convertFrom0to1 (random.nextFloat());

                    // Les gains montés au plus à +6 dB (le reste est voulu : +18 dB sur du bruit dépasse)
                    const bool lift = s.id.contains ("Gain") || s.id.contains ("Boost") || s.id.contains ("Range")
                                   || (d == &Fx::eq31Descriptor() && s.id.startsWith ("g"));

                    if (lift && r.p[i] > 6.0f)
                        r.p[i] = 6.0f;
                }

                const auto out = r.run (torture, 128 + 64 * (k % 4));
                ++sets;
                const float m = juce::jmax (out.getMagnitude (0, 0, out.getNumSamples()), out.getMagnitude (1, 0, out.getNumSamples()));

                if (! std::isfinite (m) || m > 16.0f)
                    problems.addIfNotAlreadyThere (d->name + " (" + juce::String (Fx::gainToDb (m), 1) + " dB)");
            }

        check (problems.isEmpty(), "Stabilité : "_fr + juce::String (sets) + " réglages au hasard (6 égaliseurs) sur bruit, clic et silence : "
                                     "sortie toujours finie et sous +24 dBFS"_fr
                                     + (problems.isEmpty() ? juce::String() : " ; instables : " + problems.joinIntoString (", ")));
        next();
    });

    //==============================================================================
    // q10) Réglages d'usine, menu des effets, ancien égaliseur retiré du parcours
    steps.push_back ([check] (std::function<void()> next)
    {
        const auto categories = Fx::Rack::getPresetCategories();
        juce::StringArray problems;
        int total = 0;

        for (auto* d : family())
        {
            int count = 0;
            juce::StringArray names;

            for (auto& pr : d->presets)
            {
                ++count;

                if (! categories.contains (pr.category))
                    problems.add (d->name + " / " + pr.name + " : catégorie "_fr + pr.category);

                if (names.contains (pr.name))
                    problems.add (d->name + " / " + pr.name + " : en double");

                names.add (pr.name);

                for (auto c : pr.name)
                    if (c > 127)
                        problems.add (d->name + " / " + pr.name + " : pas en anglais");

                for (auto& v : pr.values)
                {
                    const int pi = d->indexOf (v.first);

                    if (pi < 0)
                        problems.add (d->name + " / " + pr.name + " : " + v.first + " inconnu");
                    else if (v.second < d->params[(size_t) pi].min || v.second > d->params[(size_t) pi].max)
                        problems.add (d->name + " / " + pr.name + " : " + v.first + " hors limites"_fr);
                }
            }

            if (count < 8)
                problems.add (d->name + " : " + juce::String (count) + " réglages"_fr);

            if (d->indexOf ("theme") < 0 || ! d->scalable || d->createEditor == nullptr || d->category != "EQ" || d->name.contains ("("))
                problems.add (d->name + " : fenêtre commune ou catégorie absente"_fr);

            total += count;
        }

        check (problems.isEmpty(), "Réglages d'usine : "_fr + juce::String (total) + " pour les 6 égaliseurs, en anglais, rangés par catégories, "
                                     "fenêtre commune pour tous"_fr + (problems.isEmpty() ? juce::String() : " ; problèmes : "_fr + problems.joinIntoString (" ; ")));

        juce::StringArray inMenu, others;

        for (auto& fx : EditHelpers::getBuiltInEffects())
        {
            bool mine = false;

            for (auto* d : family())
                if (fx.xmlType == d->xmlType && fx.category == "EQ")
                {
                    inMenu.add (d->name);
                    mine = true;
                }

            if (! mine && fx.category == "EQ")
                others.add (fx.displayName);

            if (fx.xmlType == te::EqualiserPlugin::xmlTypeName)
                others.add (fx.displayName);
        }

        check (inMenu.size() == 6 && others.isEmpty() && EditHelpers::getEffectCategories().contains ("EQ"),
               "Menu des effets, catégorie EQ : "_fr + juce::String (inMenu.size()) + " égaliseurs ("_fr + inMenu.joinIntoString (", ")
                 + ") ; ancien égaliseur générique retiré du parcours"_fr + (others.isEmpty() ? juce::String() : " ; en trop : " + others.joinIntoString (", ")));
        next();
    });

    //==============================================================================
    // q11) Anciens projets : l'ancien « EQ » s'ouvre en EQ Pro D 4, mêmes réglages, même son
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        if (sp == nullptr || sp->getEdit() == nullptr)
        {
            check (false, "Anciens projets : pas de session"_fr);
            next();
            return;
        }

        auto& edit = *sp->getEdit();
        juce::ValueTree old (te::IDs::PLUGIN);
        old.setProperty (te::IDs::type, "docartEq", nullptr);
        old.setProperty ("fx_lmOn", 1.0, nullptr);
        old.setProperty ("fx_lmFreq", 300.0, nullptr);
        old.setProperty ("fx_lmGain", -4.0, nullptr);
        old.setProperty ("fx_lmQ", 1.0, nullptr);
        old.setProperty ("fx_hpOn", 1.0, nullptr);
        old.setProperty ("fx_hpFreq", 60.0, nullptr);
        old.setProperty ("fx_analyzer", 2.0, nullptr);
        auto plugin = edit.getPluginCache().createNewPlugin (old);
        auto* native = dynamic_cast<NativePlugin*> (plugin.get());
        bool same = false;
        float measured = 0.0f;
        juce::String shown;

        if (native != nullptr)
        {
            shown = EditHelpers::getPluginDisplayName (*plugin);
            same = std::abs (native->getValue ("lmGain") + 4.0f) < 0.001f && std::abs (native->getValue ("lmFreq") - 300.0f) < 0.01f
                && native->getValue ("hpOn") > 0.5f && std::abs (native->getValue ("analyzer") - 2.0f) < 0.01f
                && native->getValue ("lmType") < 0.5f && native->getValue ("lmMode") < 0.5f && native->getValue ("lmDyn") < 0.5f
                && native->getValue ("lmTrack") < 0.5f && native->getValue ("autoGain") < 0.5f;

            Runner r (Fx::eqDescriptor());

            for (size_t i = 0; i < r.p.size(); ++i)
                r.p[i] = native->getValue (Fx::eqDescriptor().params[i].id);

            measured = gainAt (r, 300.0);
        }

        check (same && shown == "EQ Pro D 4" && std::abs (measured + 4.0f) < 0.2f,
               "Anciens projets : l'ancien égaliseur « EQ » s'ouvre en « "_fr + shown + " », réglages retrouvés (bas-médium -4 dB à 300 Hz, "
                 "coupe-bas 60 Hz, analyseur avant), nouveautés éteintes ; son mesuré "_fr + n2 (measured) + " dB à 300 Hz"_fr);
        next();
    });

    //==============================================================================
    // q12) Chaque égaliseur dans une vraie piste : nom seul, fenêtre commune, gestes sur l'écran, courbe = son mesuré,
    //      aucun texte coupé, la vraie fenêtre à 150 % gardée
    struct WinState
    {
        size_t index = 0;
        juce::StringArray names, sizes, problems, curves, gestures;
    };

    auto ws = std::make_shared<WinState>();
    auto testOnePtr = std::make_shared<std::function<void (std::function<void()>)>>();

    *testOnePtr = [sp, check, outDir, ws, testOnePtr] (std::function<void()> next)
    {
        const auto list = family();

        if (ws->index >= list.size() || sp == nullptr || sp->getEdit() == nullptr)
        {
            check (ws->problems.isEmpty() && ws->names.size() == 6,
                   "Inserts : le nom seul, sans parenthèses ("_fr + ws->names.joinIntoString (", ") + ")"
                     + (ws->problems.isEmpty() ? juce::String() : " ; problèmes : "_fr + ws->problems.joinIntoString (" ; ")));
            check (ws->problems.isEmpty() && ws->curves.size() == 6,
                   "Courbe de l'écran = son mesuré (écart le plus grand par égaliseur, 6 fréquences) : "_fr + ws->curves.joinIntoString (", "));
            check (ws->problems.isEmpty() && ws->gestures.size() == 6, "Gestes directs sur l'écran : "_fr + ws->gestures.joinIntoString (" ; "));
            check (ws->problems.isEmpty() && ws->sizes.size() == 6,
                   "Vraies fenêtres des 6 égaliseurs : sans texte coupé ni superposé (chaque bande d'EQ Pro D 4 choisie tour à tour), A/B, "
                   "réglages < >, thème 3, contourner rond, 150 % gardé à la réouverture : "_fr + ws->sizes.joinIntoString (", "));
            next();
            return;
        }

        const auto* d = list[ws->index];
        auto& edit = *sp->getEdit();
        edit.ensureNumberOfAudioTracks (1);
        auto* track = te::getAudioTracks (edit)[0];
        auto plugin = edit.getPluginCache().createNewPlugin (d->xmlType, {});
        Mixer::insertAt (track->pluginList, plugin, -1);
        auto* native = dynamic_cast<NativePlugin*> (plugin.get());

        if (native == nullptr)
        {
            ws->problems.add (d->name + " : non créé"_fr);
            ++ws->index;
            (*testOnePtr) (next);
            return;
        }

        const auto shown = EditHelpers::getPluginDisplayName (*plugin);
        ws->names.add (shown);

        if (shown != d->name || shown.contains ("("))
            ws->problems.add (d->name + " : nom « "_fr + shown + " »"_fr);

        // Des réglages qui dessinent une vraie courbe
        std::vector<std::pair<juce::String, float>> curveSettings;

        if (d == &Fx::eqDescriptor())
            curveSettings = { { "hpOn", 1 }, { "hpFreq", 40 }, { "lowGain", 4 }, { "lmGain", -5 }, { "mGain", 3 }, { "hmGain", -4 }, { "prGain", 2 },
                              { "highGain", 3 }, { "mType", 0 } };
        else if (d == &Fx::eq31Descriptor())
            curveSettings = { { "g06", 4 }, { "g10", 6 }, { "g14", -3 }, { "g18", -6 }, { "g24", 4 }, { "g27", 5 } };
        else if (d == &Fx::pultecDescriptor())
            curveSettings = { { "lowBoost", 6 }, { "lowAtten", 3 }, { "highBoost", 5 }, { "highAtten", 3 }, { "tube", 0 } };
        else if (d == &Fx::apiEqDescriptor())
            curveSettings = { { "lowGain", 6 }, { "midGain", -4 }, { "highGain", 5 }, { "drive", 0 } };
        else if (d == &Fx::neveEqDescriptor())
            curveSettings = { { "lowGain", 6 }, { "midGain", -5 }, { "highGain", 4 }, { "drive", 0 } };
        else
            curveSettings = { { "lfGain", 5 }, { "lmfGain", -6 }, { "hmfGain", 4 }, { "hfGain", 3 }, { "drive", 0 } };

        {
            auto ec = native->createEditor();
            auto* ed = ec != nullptr ? editorOf (*ec) : nullptr;

            if (ed == nullptr)
                ws->problems.add (d->name + " : pas de fenêtre"_fr);
            else
            {
                using namespace Fx::Rack;
                const bool isPro = d == &Fx::eqDescriptor();
                const auto slotA = editorState (*ed, "slot");
                editorAction (*ed, "next");
                const auto preset1 = editorState (*ed, "preset");
                editorAction (*ed, "ab");
                const auto slotB = editorState (*ed, "slot");
                editorAction (*ed, "ab");
                editorAction (*ed, "key:3");
                const auto theme = editorState (*ed, "theme");
                const bool painted = editorAction (*ed, "paint");
                for (auto& s : d->params)
                    native->setValue (s.id, s.def);

                // Chaque page de bande choisie tour à tour : aucun texte coupé ni superposé
                const int pages = isPro ? juce::jmax (1, editorState (*ed, "activeBands").getIntValue()) : 1;
                int overlaps = 0;
                juce::String detail;

                for (int b = 0; b < pages; ++b)
                {
                    if (isPro)
                        editorAction (*ed, "band:" + juce::String (b));

                    const int o = editorState (*ed, "overlaps").getIntValue();

                    if (o > 0)
                        detail << "page " << (b + 1) << " [" << editorState (*ed, "overlapsDetail") << "] ";

                    overlaps += o;
                }

                bool bandGestures = true;

                if (isPro)
                {
                    editorAction (*ed, "band:3");
                    editorAction (*ed, "solo");
                    const bool soloOn = native->getValue ("mSolo") > 0.5f;
                    ed->keyPressed (juce::KeyPress ('s', {}, 's'));
                    editorAction (*ed, "bypassBand");
                    const bool bandOff = native->getValue ("mOn") < 0.5f;
                    ed->keyPressed (juce::KeyPress ('x', {}, 'x'));
                    ed->keyPressed (juce::KeyPress ('d', {}, 'd'));
                    const bool dynOn = native->getValue ("mDyn") > 0.5f;
                    ed->keyPressed (juce::KeyPress ('d', {}, 'd'));
                    ed->keyPressed (juce::KeyPress (']', {}, ']'));
                    bandGestures = soloOn && bandOff && dynOn && native->getValue ("mSolo") < 0.5f && native->getValue ("mOn") > 0.5f
                                && native->getValue ("mDyn") < 0.5f && editorState (*ed, "band") == "4";

                    if (! bandGestures)
                        ws->problems.add (d->name + " : solo / bypass / dynamique de bande au clavier"_fr);
                }

                const bool bypassBefore = native->isEnabled();
                ed->keyPressed (juce::KeyPress ('b', {}, 'b'));
                const bool bypassAfter = native->isEnabled();
                ed->keyPressed (juce::KeyPress ('b', {}, 'b'));

                if (slotA == slotB || preset1.isEmpty() || ! theme.startsWith ("3") || overlaps != 0 || ! painted || bypassBefore == bypassAfter)
                    ws->problems.add (d->name + " : A/B " + slotA + "/" + slotB + ", réglage « "_fr + preset1 + " », thème « "_fr + theme
                                      + " », "_fr + juce::String (overlaps) + " texte(s) coupé(s) "_fr + detail
                                      + ", contourner " + (bypassBefore != bypassAfter ? "oui" : "non"));

                // Gestes directs sur l'écran
                juce::String gesture;

                if (isPro)
                {
                    // Glisser la poignée du médium (n° 3) à 1,5 kHz / +6 dB, molette = largeur, double-clic = éteindre
                    editorAction (*ed, "node:3:1500:6");
                    const float f = native->getValue ("mFreq"), g = native->getValue ("mGain"), q0 = native->getValue ("mQ");
                    editorAction (*ed, "wheel:3:0.5");
                    const float q1 = native->getValue ("mQ");
                    editorAction (*ed, "dblnode:3");
                    const bool off = native->getValue ("mOn") < 0.5f;
                    editorAction (*ed, "dblnode:3");
                    const bool on = native->getValue ("mOn") > 0.5f;
                    editorAction (*ed, "resonance:2500");
                    bool resonance = false;

                    for (auto band : { "lm", "m", "hm", "pr" })
                        resonance = resonance || (std::abs (native->getValue (juce::String (band) + "Freq") - 2500.0f) < 5.0f
                                                  && std::abs (native->getValue (juce::String (band) + "Gain") + 4.0f) < 0.01f);

                    const bool ok = std::abs (f - 1500.0f) < 30.0f && std::abs (g - 6.0f) < 0.3f && q1 != q0 && off && on && resonance;
                    gesture = d->name + " : poignée glissée à "_fr + juce::String (f, 0) + " Hz / " + n1 (g) + " dB, molette Q " + n2 (q0) + " → "_fr
                              + n2 (q1) + ", double-clic éteint / rallume, clic sur une fréquence qui ressort = baissée de 4 dB : "_fr + (resonance ? "oui" : "non");

                    if (! ok)
                        ws->problems.add (gesture);

                    // Le spectre et Match dans la vraie fenêtre : le son de la piste arrive par l'analyseur (avant, après)
                    for (auto& s : d->params)
                        native->setValue (s.id, s.def);

                    const auto white = noise (5.0, 0.25f, 21);
                    Runner known (*d);
                    known.set ("lowFreq", 120).set ("lowGain", -4).set ("mFreq", 1500).set ("mGain", 5).set ("mQ", 1).set ("highFreq", 9000).set ("highGain", 4);
                    const auto refAudio = known.run (white);
                    auto refFile = outDir.getChildFile ("eq-match-reference.wav");
                    refFile.deleteFile();

                    if (auto stream = refFile.createOutputStream())
                    {
                        juce::WavAudioFormat wav;

                        if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (stream.release(), sr, 2, 24, {}, 0)))
                            writer->writeFromAudioSampleBuffer (refAudio, 0, refAudio.getNumSamples());
                    }

                    const bool refOk = editorAction (*ed, "matchReference:" + refFile.getFullPathName());
                    auto* fifo = native->getAnalyzer();

                    for (int pos = 0; fifo != nullptr && pos < white.getNumSamples(); pos += 12000)
                    {
                        const int len = juce::jmin (12000, white.getNumSamples() - pos);
                        const float* pair[2] = { white.getReadPointer (0, pos), white.getReadPointer (0, pos) };
                        fifo->pushStereo (pair, 2, len);
                        editorAction (*ed, "tick");
                    }

                    const auto match = editorState (*ed, "match");
                    const bool spectrumShown = editorState (*ed, "spectrum") == "1";
                    float worstProposal = 0.0f;

                    for (double fr : { 80.0, 400.0, 1500.0, 4000.0, 12000.0 })
                    {
                        const float want = gainAt (known, fr);
                        const float drawn = editorState (*ed, "proposalResponse:" + juce::String (fr)).getFloatValue();
                        worstProposal = juce::jmax (worstProposal, std::abs (want - drawn));
                    }

                    const float gainBefore = native->getValue ("mGain");
                    editorAction (*ed, "matchApply");
                    std::vector<float> applied;

                    for (auto& s : d->params)
                        applied.push_back (native->getValue (s.id));

                    Runner verify (*d);
                    verify.p = applied;
                    const float dist = spectrumDistance (spectrum (verify.run (white)), spectrum (refAudio));
                    const bool changed = native->getValue ("mGain") != gainBefore || native->getValue ("lowGain") != 0.0f;
                    edit.getUndoManager().undo();
                    const bool undone = std::abs (native->getValue ("lowGain")) < 0.001f && std::abs (native->getValue ("highGain")) < 0.001f;

                    const bool matchOk = refOk && match == "proposition" && spectrumShown && dist < 0.8f && changed && undone;
                    gesture << " ; Match : proposition affichée en pointillés ("_fr << n2 (worstProposal) << " dB d'écart avec l'égaliseur caché), "_fr
                            << "validée : "_fr << n2 (dist) << " dB du spectre de la référence, annulée en un seul Ctrl+Z : "_fr << (undone ? "oui" : "non");

                    if (! matchOk)
                        ws->problems.add (d->name + " : Match " + match + ", spectre " + (spectrumShown ? "oui" : "non") + ", écart "_fr + n2 (dist)
                                          + " dB, appliqué "_fr + (changed ? "oui" : "non") + ", annulé "_fr + (undone ? "oui" : "non"));

                    for (auto& s : d->params)
                        native->setValue (s.id, s.def);
                }
                else if (d == &Fx::eq31Descriptor())
                {
                    // Un glissé sur les curseurs peint les gains ; double-clic = 0 dB ; clic droit « Tout à 0 dB »
                    editorAction (*ed, "paint:0.02:0.25:0.98:0.25");
                    int lifted = 0;

                    for (int k = 1; k <= 31; ++k)
                        lifted += native->getValue ("g" + juce::String (k).paddedLeft ('0', 2)) > 4.0f ? 1 : 0;

                    editorAction (*ed, "dbl:0.5");
                    const float centre = native->getValue ("g16");
                    editorAction (*ed, "flat");
                    float maxAbs = 0.0f;

                    for (int k = 1; k <= 31; ++k)
                        maxAbs = juce::jmax (maxAbs, std::abs (native->getValue ("g" + juce::String (k).paddedLeft ('0', 2))));

                    gesture = d->name + " : un glissé lève "_fr + juce::String (lifted) + " curseurs sur 31, double-clic au centre = "
                              + n1 (centre) + " dB, « Tout à 0 dB » : "_fr + n1 (maxAbs) + " dB au plus";

                    if (lifted < 29 || std::abs (centre) > 0.01f || maxAbs > 0.01f)
                        ws->problems.add (gesture);
                }
                else
                {
                    // Glisser la poignée des graves vers le haut monte les graves
                    const auto gainId = d == &Fx::pultecDescriptor() ? juce::String ("lowBoost") : (d == &Fx::sslEqDescriptor() ? juce::String ("lfGain") : juce::String ("lowGain"));
                    const float before = native->getValue (gainId);
                    const bool filterFirst = d == &Fx::neveEqDescriptor() || d == &Fx::sslEqDescriptor();   // poignée 0 = coupe-bas
                    editorAction (*ed, filterFirst ? "node:1:80:6" : "node:0:80:6");
                    const float after = native->getValue (gainId);
                    gesture = d->name + " : poignée des graves glissée vers le haut : "_fr + n1 (before) + " → "_fr + n1 (after);

                    if (! (after > before + 1.0f))
                        ws->problems.add (gesture);
                }

                ws->gestures.add (gesture);

                // La courbe de l'écran (au repos) comparée au son mesuré
                for (auto& [id, v] : curveSettings)
                    native->setValue (id, v);

                Runner r (*d);

                for (size_t i = 0; i < d->params.size(); ++i)
                    r.p[i] = native->getValue (d->params[i].id);

                float worst = 0.0f;

                for (double f : { 60.0, 250.0, 700.0, 2000.0, 4000.0, 10000.0 })
                {
                    const float measured = gainAt (r, f);
                    const float drawn = editorState (*ed, "response:" + juce::String (f)).getFloatValue();
                    worst = juce::jmax (worst, std::abs (measured - drawn));
                }

                ws->curves.add (d->name + " " + n2 (worst) + " dB");

                // Chaque réglage d'usine : les étiquettes des poignées ne se chevauchent pas et restent dans l'écran
                for (int i = 0; i < (int) d->presets.size(); ++i)
                {
                    native->applyFactoryPreset (i);

                    if (const int o = editorState (*ed, "overlaps").getIntValue(); o > 0)
                        ws->problems.add (d->name + " / " + d->presets[(size_t) i].name + " : " + editorState (*ed, "overlapsDetail"));
                }

                if (worst > 0.3f)
                    ws->problems.add (d->name + " : courbe de l'écran à "_fr + n2 (worst) + " dB du son");
            }
        }

        // La vraie fenêtre
        auto findWindow = [name = d->name]() -> juce::ResizableWindow*
        {
            for (int i = juce::Desktop::getInstance().getNumComponents(); --i >= 0;)
                if (auto* w = dynamic_cast<juce::ResizableWindow*> (juce::Desktop::getInstance().getComponent (i)))
                    if (w->getName() == name && w->isVisible())
                        return w;

            return nullptr;
        };

        native->setWindowProperty ("scale", {});
        native->showWindowExplicitly();
        const int baseW = d->width, baseH = d->height;

        juce::Timer::callAfterDelay (500, [native, plugin, ws, outDir, findWindow, baseW, baseH, next, testOnePtr, name = d->name, type = d->xmlType]
        {
            auto* w = findWindow();
            auto* content = w != nullptr ? w->getContentComponent() : nullptr;

            if (content == nullptr)
            {
                ws->problems.add (name + " : la vraie fenêtre ne s'ouvre pas"_fr);
                plugin->deleteFromParent();
                ++ws->index;
                (*testOnePtr) (next);
                return;
            }

            const auto first = content->getLocalBounds();
            const bool scalable = w->isResizable() && w->isAlwaysOnTop();
            juce::Component* ed = nullptr;

            for (auto* c : content->getChildren())
                if (Fx::Rack::editorState (*c, "kind").isNotEmpty())
                    ed = c;

            saveSnapshot (*w, outDir.getChildFile ("capture-eq-" + type.fromFirstOccurrenceOf ("docart", false, false).toLowerCase() + ".png"));

            if (ed != nullptr)
                Fx::Rack::editorAction (*ed, "zoom:150");

            const auto zoomed = content->getLocalBounds();
            const double savedScale = (double) native->getWindowProperty ("scale");
            native->windowState->closeWindowExplicitly();

            juce::Timer::callAfterDelay (250, [native, plugin, ws, findWindow, baseW, baseH, next, testOnePtr, name, first, scalable, zoomed, savedScale]
            {
                native->showWindowExplicitly();

                juce::Timer::callAfterDelay (500, [native, plugin, ws, findWindow, baseW, baseH, next, testOnePtr, name, first, scalable, zoomed, savedScale]
                {
                    auto* w2 = findWindow();
                    const auto again = w2 != nullptr && w2->getContentComponent() != nullptr ? w2->getContentComponent()->getLocalBounds()
                                                                                             : juce::Rectangle<int>();
                    juce::Rectangle<int> screen;

                    if (w2 != nullptr)
                        if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (w2->getScreenBounds()))
                            screen = display->userArea;

                    const bool fits = screen.isEmpty() || (juce::roundToInt (baseW * 1.5) + 40 <= screen.getWidth()
                                                            && juce::roundToInt (baseH * 1.5) + 60 <= screen.getHeight());
                    auto near = [] (int a, int b) { return std::abs (a - b) <= 2; };
                    const bool openOk = near (first.getWidth(), baseW) && near (first.getHeight(), baseH);
                    const bool zoomOk = ! fits || (near (zoomed.getWidth(), juce::roundToInt (baseW * 1.5)) && std::abs (savedScale - 1.5) < 0.01);
                    const bool keptOk = fits ? (near (again.getWidth(), zoomed.getWidth()) && near (again.getHeight(), zoomed.getHeight()))
                                             : (again.getWidth() >= baseW / 2 && again.getWidth() <= juce::roundToInt (baseW * 1.5) && std::abs (savedScale - 1.5) < 0.01);

                    if (! (openOk && keptOk && zoomOk && scalable))
                        ws->problems.add (name + " : fenêtre "_fr + juce::String (first.getWidth()) + " x " + juce::String (first.getHeight())
                                          + ", 150 % " + juce::String (zoomed.getWidth()) + " x " + juce::String (zoomed.getHeight())
                                          + ", rouverte " + juce::String (again.getWidth()) + " x " + juce::String (again.getHeight()));

                    ws->sizes.add (name + " " + juce::String (first.getWidth()) + "x" + juce::String (first.getHeight()) + "→"_fr
                                   + juce::String (again.getWidth()) + "x" + juce::String (again.getHeight()));

                    if (native->windowState != nullptr)
                        native->windowState->closeWindowExplicitly();

                    plugin->deleteFromParent();
                    ++ws->index;
                    juce::Timer::callAfterDelay (50, [next, testOnePtr] { (*testOnePtr) (next); });
                });
            });
        });
    };

    steps.push_back ([testOnePtr] (std::function<void()> next) { (*testOnePtr) (next); });
}
