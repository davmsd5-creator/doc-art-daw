// =============================================================================
//  Tests automatiques de la phase 6, suite : la famille Dynamique.
//  Le son de chaque effet mesuré hors moteur (ratio, temps, plafond en crête réelle, gate, de-esser,
//  résonances, parallèles, compatibilité des anciens réglages), puis les réglages d'usine, les noms dans
//  les inserts, et la vraie fenêtre de chacun (échelle 50 à 200 %, taille gardée, A/B, thèmes, aucun texte coupé).
// =============================================================================

#include "SelfTestKit.h"
#include "Mixer.h"
#include "EditHelpers.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"
#include "Fx/FxLimiter.h"
#include "Fx/FxRack.h"
#include "Loudness.h"

using namespace SelfTestKit;

namespace Fx::Dyn
{
    float sootheReductionAt (Processor&, float hz);
}

namespace DynTest
{
    constexpr double sr = 48000.0;

    /** Fait tourner le traitement d'un effet, bloc par bloc ; garde le processeur pour l'interroger. */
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

            latency = proc->getLatencyFor (p.data());
            return out;
        }

        const Fx::Descriptor& d;
        std::vector<float> p;
        std::unique_ptr<Fx::Processor> proc;
        Fx::Meters meters;
        Fx::SampleFifo fifo { 1 << 16 };
        int latency = 0;
    };

    juce::AudioBuffer<float> sine (double hz, double seconds, float amp, int channels = 2)
    {
        juce::AudioBuffer<float> b (channels, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
            for (int c = 0; c < channels; ++c)
                b.setSample (c, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr));

        return b;
    }

    /** `quiet` puis `loud` entre t1 et t2, puis `quiet`. */
    juce::AudioBuffer<float> burst (double seconds, double t1, double t2, float quiet, float loud, double hz = 1000.0)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const float a = (t >= t1 && t < t2) ? loud : quiet;

            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, a * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr));
        }

        return b;
    }

    juce::AudioBuffer<float> noise (double seconds, float amp, int seed)
    {
        juce::Random rnd (seed);
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float v = amp * (rnd.nextFloat() * 2.0f - 1.0f);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        return b;
    }

    float rmsDb (const juce::AudioBuffer<float>& b, double t, double w)
    {
        const int start = (int) (t * sr);
        return Fx::gainToDb (b.getRMSLevel (0, start, juce::jmin ((int) (w * sr), b.getNumSamples() - start)));
    }

    /** Amplitude (dB) d'une fréquence entre t et t + w (Goertzel). */
    float toneDb (const juce::AudioBuffer<float>& b, double hz, double t, double w, int offset = 0)
    {
        const int start = (int) (t * sr) + offset, len = juce::jmin ((int) (w * sr), b.getNumSamples() - start);
        const double k = juce::MathConstants<double>::twoPi * hz / sr, coeff = 2.0 * std::cos (k);
        double s1 = 0.0, s2 = 0.0;

        for (int i = 0; i < len; ++i)
        {
            const double s = b.getSample (0, start + i) + coeff * s1 - s2;
            s2 = s1;
            s1 = s;
        }

        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return Fx::gainToDb ((float) (2.0 * std::sqrt (juce::jmax (0.0, power)) / len));
    }

    /** La crête réelle (dBTP) à partir de `from` secondes ; le détecteur lit tout depuis le début (sans faux départ). */
    float truePeakDb (const juce::AudioBuffer<float>& b, double from)
    {
        float peak = 0.0f;
        const int start = (int) (from * sr);

        for (int c = 0; c < b.getNumChannels(); ++c)
        {
            Loudness::TruePeakDetector det;
            det.reset();

            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = det.push (b.getSample (c, i));

                if (i >= start)
                    peak = juce::jmax (peak, v, std::abs (b.getSample (c, i)));
            }
        }

        return Fx::gainToDb (peak);
    }

    /** Pente statique : de combien la sortie monte quand l'entrée monte de 10 dB (1 / ratio au-dessus du seuil). */
    float slope (Runner& r, float lowAmp, float highAmp)
    {
        const auto a = sine (1000.0, 1.2, lowAmp), b = sine (1000.0, 1.2, highAmp);
        const float outA = rmsDb (r.run (a), 0.8, 0.35), outB = rmsDb (r.run (b), 0.8, 0.35);
        return (outB - outA) / Fx::gainToDb (highAmp / lowAmp);
    }

    juce::String n2 (float v)       { return juce::String (v, 2); }

    te::Plugin* findType (te::AudioTrack& t, const juce::String& type)
    {
        for (auto p : t.pluginList)
            if (p->getPluginType() == type)
                return p;

        return nullptr;
    }

    juce::Component* editorOf (te::Plugin::EditorComponent& ec)
    {
        return ec.getNumChildComponents() > 0 ? ec.getChildComponent (0) : nullptr;
    }

    /** Les 18 effets de la famille Dynamique (le Comp Pro a ses propres tests). */
    std::vector<const Fx::Descriptor*> family()
    {
        return { &Fx::busCompDescriptor(), &Fx::fetDescriptor(), &Fx::optoDescriptor(), &Fx::la2aDescriptor(), &Fx::asaDescriptor(),
                 &Fx::variMuDescriptor(), &Fx::dCompDescriptor(), &Fx::gateDescriptor(), &Fx::deEsserDescriptor(), &Fx::sootheDescriptor(),
                 &Fx::lproDescriptor(), &Fx::limit2Descriptor(), &Fx::maximDescriptor(), &Fx::limiterDescriptor(), &Fx::softLimitDescriptor(),
                 &Fx::mv2Descriptor(), &Fx::parallelDescriptor(), &Fx::devilDocDescriptor() };
    }
}

using namespace DynTest;

void SelfTestKit::addDynamicsTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    //==============================================================================
    // d1) Les compresseurs à caractère : le ratio (pente statique), les temps, la couleur
    steps.push_back ([check, info] (std::function<void()> next)
    {
        info ("--- Phase 6 suite : famille Dynamique ---");

        // Pente attendue 1/R, mesurée entre deux niveaux bien au-dessus du seuil (sinus 1 kHz, régime établi)
        auto slopeCheck = [&] (const Fx::Descriptor& d, std::function<void (Runner&)> setup, float ratio, const juce::String& what)
        {
            Runner r (d);
            setup (r);
            const float s = slope (r, 0.25f, 0.79f);    // -12 et -2 dBFS crête
            const float expected = 1.0f / ratio;
            check (std::abs (s - expected) < 0.06f + 0.15f * expected,
                   d.name + " : " + what + ", la sortie monte de " + n2 (s * 10.0f) + " dB pour +10 dB (attendu "_fr + n2 (expected * 10.0f) + ")");
        };

        slopeCheck (Fx::busCompDescriptor(), [] (Runner& r) { r.set ("threshold", -30).set ("ratio", 1).set ("attack", 2).set ("release", 0); }, 4.0f, "4:1");
        slopeCheck (Fx::busCompDescriptor(), [] (Runner& r) { r.set ("threshold", -30).set ("ratio", 2).set ("attack", 2).set ("release", 0); }, 10.0f, "10:1");
        slopeCheck (Fx::optoDescriptor(), [] (Runner& r) { r.set ("threshold", -35).set ("ratio", 4); }, 4.0f, "4:1");
        slopeCheck (Fx::asaDescriptor(), [] (Runner& r) { r.set ("threshold", -35).set ("ratio", 4).set ("tube", 0); }, 4.0f, "4:1, lampe à 0"_fr);
        slopeCheck (Fx::dCompDescriptor(), [] (Runner& r) { r.set ("threshold", -35).set ("ratio", 4).set ("autoRelease", 0); }, 4.0f, "4:1");

        // 1176 : 20 baisse plus que 4, et « Tous » encore plus ; attaque très rapide (moins d'une milliseconde)
        {
            const auto b = burst (1.2, 0.5, 1.0, 0.01f, 0.5f);
            auto grFor = [&b] (float ratioChoice, float* fastDrop = nullptr)
            {
                Runner r (Fx::fetDescriptor());
                r.set ("input", 24).set ("output", 0).set ("ratio", ratioChoice).set ("attack", 0.02f);
                auto out = r.run (b);
                const float steady = rmsDb (out, 0.9, 0.08) - rmsDb (b, 0.9, 0.08);

                if (fastDrop != nullptr)
                    *fastDrop = rmsDb (out, 0.5015, 0.002) - rmsDb (b, 0.5015, 0.002);

                return steady;
            };
            float early = 0.0f;
            const float g4 = grFor (0, &early), g20 = grFor (3), gAll = grFor (4);
            check (g20 < g4 - 2.0f && gAll < g20 - 0.5f && early < 0.5f * g4,
                   "1176 : poussée +24 dB, gain relatif 4 : "_fr + n2 (g4) + " dB, 20 : " + n2 (g20) + " dB, Tous : " + n2 (gAll)
                     + " dB ; après 1,5 à 3,5 ms déjà "_fr + n2 (early) + " dB (attaque rapide)");
        }

        // LA-2A : RÉDUCTION à 0 ne baisse presque rien, à 80 beaucoup ; Limiter plus serré que Compresser
        {
            const auto tone = sine (1000.0, 1.2, 0.5f);
            auto gr = [&tone] (float amount, float mode)
            {
                Runner r (Fx::la2aDescriptor());
                r.set ("peakReduction", amount).set ("mode", mode);
                return rmsDb (r.run (tone), 0.8, 0.35) - rmsDb (tone, 0.8, 0.35);
            };
            Runner rc (Fx::la2aDescriptor()), rl (Fx::la2aDescriptor());
            rc.set ("peakReduction", 90).set ("mode", 0);
            rl.set ("peakReduction", 90).set ("mode", 1);
            const float g0 = gr (0, 0), g80 = gr (80, 0), sc = slope (rc, 0.25f, 0.79f), sl = slope (rl, 0.25f, 0.79f);
            check (g0 > -1.0f && g80 < -6.0f && sl < sc,
                   "LA-2A : RÉDUCTION 0 = "_fr + n2 (g0) + " dB, 80 = " + n2 (g80) + " dB ; pente Compresser "_fr + n2 (sc * 10.0f)
                     + " dB / 10 dB, Limiter " + n2 (sl * 10.0f));
        }

        // Vari-Mu : le ratio grandit avec le niveau (pente plus faible en haut)
        {
            Runner r (Fx::variMuDescriptor());
            r.set ("input", 0).set ("threshold", -30).set ("output", 0);
            const float low = slope (r, 0.05f, 0.112f), high = slope (r, 0.35f, 0.79f);
            check (high < low - 0.05f && high > 0.0f,
                   "Vari-Mu : ratio qui grandit avec le niveau, pente "_fr + n2 (low * 10.0f) + " dB / 10 dB près du seuil, "_fr
                     + n2 (high * 10.0f) + " dB / 10 dB bien au-dessus");
        }

        // SSL Bus « Auto » : le relâchement suit la musique (plus long après une baisse tenue qu'après un pic)
        {
            juce::AudioBuffer<float> peakThenQuiet = burst (1.2, 0.5, 0.52, 0.05f, 0.9f), longThenQuiet = burst (1.2, 0.0, 0.52, 0.05f, 0.9f);
            auto recovery = [] (const juce::AudioBuffer<float>& in)
            {
                Runner r (Fx::busCompDescriptor());
                r.set ("threshold", -30).set ("ratio", 2).set ("attack", 0).set ("release", 4);
                auto out = r.run (in);
                return rmsDb (out, 0.62, 0.05) - rmsDb (in, 0.62, 0.05);
            };
            const float afterPeak = recovery (peakThenQuiet), afterLong = recovery (longThenQuiet);
            check (afterLong < afterPeak - 1.0f,
                   "SSL Bus, relâchement Auto : 100 ms après un pic court "_fr + n2 (afterPeak) + " dB, après une baisse tenue "_fr
                     + n2 (afterLong) + " dB (relâche plus lentement)"_fr);
        }

        next();
    });

    //==============================================================================
    // d2) Les parallèles : MV2 monte les faibles et baisse les forts, Parallèle Comp et Devil Doc mélangent
    steps.push_back ([check] (std::function<void()> next)
    {
        {
            const auto quiet = sine (1000.0, 1.2, 0.0056f), loud = sine (1000.0, 1.2, 0.5f);   // -45 et -6 dBFS
            auto change = [] (const juce::AudioBuffer<float>& in, float low, float high)
            {
                Runner r (Fx::mv2Descriptor());
                r.set ("low", low).set ("high", high);
                return rmsDb (r.run (in), 0.8, 0.35) - rmsDb (in, 0.8, 0.35);
            };
            const float qUp = change (quiet, 100, 0), lUp = change (loud, 100, 0), lDown = change (loud, 0, 100);
            check (qUp > 10.0f && std::abs (lUp) < 1.5f && lDown < -3.0f,
                   "MV2 : BAS NIVEAU 100 monte un son à -45 dBFS de "_fr + n2 (qUp) + " dB et laisse -6 dBFS ("_fr + n2 (lUp)
                     + " dB) ; HAUT NIVEAU 100 baisse -6 dBFS de "_fr + n2 (lDown) + " dB");
        }

        {
            const auto in = burst (1.2, 0.5, 1.0, 0.02f, 0.6f);
            Runner dry (Fx::parallelDescriptor());
            dry.set ("mix", 0).set ("tone", 0);
            auto outDry = dry.run (in);
            float diff = 0.0f;

            for (int i = 0; i < in.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (outDry.getSample (0, i) - in.getSample (0, i)));

            Runner wet (Fx::parallelDescriptor());
            wet.set ("amount", 100).set ("mix", 50);
            auto outWet = wet.run (in);
            const float quietUp = rmsDb (outWet, 0.3, 0.15) - rmsDb (in, 0.3, 0.15);
            const float loudUp = rmsDb (outWet, 0.85, 0.1) - rmsDb (in, 0.85, 0.1);
            check (diff < 1.0e-4f && quietUp > loudUp + 2.0f,
                   "Parallèle Comp : MIX 0 = son d'origine (écart "_fr + juce::String (Fx::gainToDb (diff + 1.0e-12f), 1) + " dB) ; MIX 50 : les "
                     "passages faibles montent de "_fr + n2 (quietUp) + " dB, les forts de " + n2 (loudUp) + " dB (le parallèle remplit)");
        }

        {
            const auto tone = sine (200.0, 1.0, 0.3f);
            auto harmonic = [&tone] (float distortion, float crush)
            {
                Runner r (Fx::devilDocDescriptor());
                r.set ("distortion", distortion).set ("crush", crush).set ("darkness", 0).set ("mix", 100);
                auto out = r.run (tone);
                // Les harmoniques 2 et 3 ensemble, par rapport au fondamental
                const float h2 = Fx::dbToGain (toneDb (out, 400.0, 0.5, 0.4)), h3 = Fx::dbToGain (toneDb (out, 600.0, 0.5, 0.4));
                return Fx::gainToDb (std::sqrt (h2 * h2 + h3 * h3)) - toneDb (out, 200.0, 0.5, 0.4);
            };
            const float clean = harmonic (0, 0), dirty = harmonic (100, 100);
            Runner off (Fx::devilDocDescriptor());
            off.set ("mix", 0);
            auto outOff = off.run (tone);
            float diff = 0.0f;

            for (int i = 0; i < tone.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (outOff.getSample (0, i) - tone.getSample (0, i)));

            check (dirty > clean + 10.0f && dirty > -30.0f && diff < 1.0e-4f,
                   "Devil Doc : harmoniques 2 et 3 à "_fr + n2 (dirty) + " dB du fondamental avec ÉCRASEMENT et DISTORSION à 100 (" + n2 (clean)
                     + " dB à 0) ; MIX 0 = son d'origine"_fr);
        }

        next();
    });

    //==============================================================================
    // d3) Gate, De-Esser, Soothe1
    steps.push_back ([check] (std::function<void()> next)
    {
        {
            // Bruit à -60 dBFS, une phrase à -20 dBFS entre 0,5 et 1 s
            auto in = noise (1.6, 0.001f, 7);
            const auto phrase = burst (1.6, 0.5, 1.0, 0.0f, 0.1f);

            for (int c = 0; c < 2; ++c)
                in.addFrom (c, 0, phrase, c, 0, in.getNumSamples());

            Runner g (Fx::gateDescriptor());
            g.set ("threshold", -40).set ("range", 40);
            auto out = g.run (in);
            const float noiseDrop = rmsDb (out, 1.3, 0.25) - rmsDb (in, 1.3, 0.25);
            const float phraseKept = rmsDb (out, 0.7, 0.2) - rmsDb (in, 0.7, 0.2);

            Runner manual (Fx::gateDescriptor()), automatic (Fx::gateDescriptor());
            manual.set ("threshold", -80).set ("range", 40);
            automatic.set ("threshold", -80).set ("range", 40).set ("autoThreshold", 1);
            const float manualDrop = rmsDb (manual.run (in), 0.3, 0.15) - rmsDb (in, 0.3, 0.15);
            const float autoDrop = rmsDb (automatic.run (in), 0.3, 0.15) - rmsDb (in, 0.3, 0.15);
            check (noiseDrop < -35.0f && std::abs (phraseKept) < 0.5f && std::abs (manualDrop) < 1.0f && autoDrop < -20.0f,
                   "Gate : bruit à -60 dBFS baissé de "_fr + n2 (noiseDrop) + " dB (profondeur 40), phrase gardée ("_fr + n2 (phraseKept)
                     + " dB) ; seuil -80 : bruit "_fr + n2 (manualDrop) + " dB, avec SEUIL AUTO "_fr + n2 (autoDrop) + " dB");
        }

        {
            auto drop = [] (double hz, float precision)
            {
                const auto tone = sine (hz, 1.0, 0.3f);
                Runner r (Fx::deEsserDescriptor());
                r.set ("frequency", 6500).set ("threshold", -30).set ("range", 12).set ("precision", precision);
                return rmsDb (r.run (tone), 0.6, 0.3) - rmsDb (tone, 0.6, 0.3);
            };
            const float s7k = drop (7000.0, 0), v1k = drop (1000.0, 0), c14Large = drop (14000.0, 0), c14Precise = drop (14000.0, 1);
            check (s7k < -4.0f && v1k > -0.5f && c14Precise > c14Large + 2.0f,
                   "De-Esser : un « s » à 7 kHz baissé de "_fr + n2 (s7k) + " dB, la voix à 1 kHz " + n2 (v1k)
                     + " dB ; cymbale à 14 kHz : Large "_fr + n2 (c14Large) + " dB, Précis "_fr + n2 (c14Precise) + " dB");
        }

        {
            // Bruit blanc à -30 dBFS + une résonance à 3 kHz 20 dB au-dessus de sa bande
            auto in = noise (2.0, 0.03f, 11);
            const auto res = sine (3000.0, 2.0, 0.08f);

            for (int c = 0; c < 2; ++c)
                in.addFrom (c, 0, res, c, 0, in.getNumSamples());

            Runner r (Fx::sootheDescriptor());
            r.set ("depth", 80).set ("lowFreq", 1000).set ("highFreq", 12000);
            auto out = r.run (in);
            const float atRes = Fx::Dyn::sootheReductionAt (*r.proc, 3000.0f), beside = Fx::Dyn::sootheReductionAt (*r.proc, 6000.0f);
            const float toneDrop = toneDb (out, 3000.0, 1.2, 0.5, r.latency) - toneDb (in, 3000.0, 1.2, 0.5);

            // Reconstruction : MIX 0 = le son d'origine retardé de 1024 échantillons ; DELTA + traité = origine
            Runner dry (Fx::sootheDescriptor()), wet (Fx::sootheDescriptor()), delta (Fx::sootheDescriptor());
            dry.set ("mix", 0);
            wet.set ("depth", 80);
            delta.set ("depth", 80).set ("delta", 1);
            auto outDry = dry.run (in), outWet = wet.run (in), outDelta = delta.run (in);
            float dryErr = 0.0f, sumErr = 0.0f;

            for (int i = 4096; i < in.getNumSamples(); ++i)
            {
                dryErr = juce::jmax (dryErr, std::abs (outDry.getSample (0, i) - in.getSample (0, i - dry.latency)));
                sumErr = juce::jmax (sumErr, std::abs (outWet.getSample (0, i) + outDelta.getSample (0, i) - in.getSample (0, i - dry.latency)));
            }

            check (atRes > 6.0f && beside < 2.0f && toneDrop < -5.0f && dryErr < 1.0e-4f && sumErr < 1.0e-4f && dry.latency == 1024,
                   "Soothe1 : résonance à 3 kHz baissée de "_fr + n2 (atRes) + " dB (mesurée en sortie " + n2 (toneDrop) + " dB), bruit à 6 kHz "
                     + n2 (beside) + " dB ; MIX 0 = origine (écart "_fr + juce::String (Fx::gainToDb (dryErr + 1.0e-12f), 0)
                     + " dB), DELTA + traité = origine ("_fr + juce::String (Fx::gainToDb (sumErr + 1.0e-12f), 0) + " dB), retard "
                     + juce::String (dry.latency) + " échantillons"_fr);
        }

        next();
    });

    //==============================================================================
    // d4) Les limiteurs : rien au-dessus du plafond (crête réelle), dans tous les styles et modes
    steps.push_back ([check] (std::function<void()> next)
    {
        // Batterie simulée : sinus 100 Hz + clics forts, poussés de 12 dB
        juce::AudioBuffer<float> in (2, (int) (2.0 * sr));

        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            float v = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / sr);

            if (i % 12000 < 200)
                v += 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 3000.0 * i / sr) * (1.0f - (float) (i % 12000) / 200.0f);

            in.setSample (0, i, v);
            in.setSample (1, i, v * 0.9f);
        }

        auto ceilingCheck = [&] (const Fx::Descriptor& d, const juce::String& param, float push, const juce::String& choiceId, int numChoices)
        {
            juce::StringArray results;
            bool ok = true;

            for (int c = 0; c < juce::jmax (1, numChoices); ++c)
            {
                Runner r (d);
                r.set (param, push).set ("ceiling", -1.0f);

                if (numChoices > 0)
                    r.set (choiceId, (float) c);

                auto out = r.run (in);
                const float tp = truePeakDb (out, 0.2);
                const float loudness = rmsDb (out, 0.5, 1.0) - rmsDb (in, 0.5, 1.0);
                ok = ok && tp <= -0.9f && loudness > 2.0f;
                results.add ((numChoices > 0 ? d.params[(size_t) d.indexOf (choiceId)].choices[c] + " " : juce::String()) + n2 (tp) + " dBTP");
            }

            check (ok, d.name + " : poussé de "_fr + juce::String (std::abs (push), 0) + " dB, plafond -1 : crête réelle "_fr
                         + results.joinIntoString (", ") + " (rien au-dessus, plus fort)");
        };

        ceilingCheck (Fx::lproDescriptor(), "gain", 12.0f, "style", 7);
        ceilingCheck (Fx::limit2Descriptor(), "threshold", -12.0f, {}, 0);
        ceilingCheck (Fx::maximDescriptor(), "gain", 12.0f, "mode", 4);
        ceilingCheck (Fx::softLimitDescriptor(), "gain", 12.0f, "style", 2);
        ceilingCheck (Fx::limiterDescriptor(), "gain", 12.0f, {}, 0);

        // L-Pro : le retard suit l'avance choisie ; Maxim : les transitoires restent plus marqués
        {
            juce::StringArray lat;

            for (int l = 0; l < 3; ++l)
            {
                Runner r (Fx::lproDescriptor());
                r.set ("lookahead", (float) l);
                r.run (sine (1000.0, 0.1, 0.1f));
                lat.add (juce::String (r.latency));
            }

            auto punch = [&in] (float transients)
            {
                Runner r (Fx::maximDescriptor());
                r.set ("gain", 4).set ("transients", transients);
                auto out = r.run (in);
                // Le clic (3 kHz) par rapport au fond (100 Hz)
                return toneDb (out, 3000.0, 0.75, 0.004, r.latency) - toneDb (out, 100.0, 0.60, 0.1, r.latency);
            };
            const float flat = punch (0), punchy = punch (100);
            check (lat[0].getIntValue() < lat[1].getIntValue() && lat[1].getIntValue() < lat[2].getIntValue() && punchy > flat + 1.0f,
                   "L-Pro : retard "_fr + lat.joinIntoString (" / ") + " échantillons pour 1 / 2 / 5 ms ; Maxim TRANSITOIRES 100 : clic "_fr
                     + n2 (punchy) + " dB par rapport au fond (contre "_fr + n2 (flat) + " dB à 0)");
        }

        // Limiter : les anciens projets sonnent pareil (réglages par défaut = l'ancien limiteur, échantillon par échantillon)
        {
            Runner r (Fx::limiterDescriptor());
            r.set ("gain", 6).set ("ceiling", -1).set ("release", 120);
            auto out = r.run (in);

            Fx::Dsp::TruePeakLimiter ref;
            ref.prepare (sr);
            ref.setCeilingDb (-1.0f);
            ref.setReleaseSeconds (0.120);
            ref.reset();
            const float g = Fx::dbToGain (6.0f);
            float diff = 0.0f;

            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                float s[2] = { in.getSample (0, i) * g, in.getSample (1, i) * g };
                ref.processFrame (s, 2);
                diff = juce::jmax (diff, std::abs (s[0] - out.getSample (0, i)));
            }

            Runner lev (Fx::limiterDescriptor());
            lev.set ("gain", 6).set ("leveler", 100);
            const float leveled = rmsDb (lev.run (in), 1.0, 0.8) - rmsDb (out, 1.0, 0.8);
            check (diff < 1.0e-4f && leveled < -1.0f,
                   "Limiter : réglages d'un ancien projet = même son qu'avant (écart "_fr + juce::String (Fx::gainToDb (diff + 1.0e-12f), 0)
                     + " dB) ; NIVELEUR 100 : "_fr + n2 (leveled) + " dB de plus en régime tenu");
        }

        next();
    });

    //==============================================================================
    // d4b) Stabilité : 30 réglages au hasard par effet (gains de sortie au neutre), sur bruit plein niveau, clic, silence
    steps.push_back ([check] (std::function<void()> next)
    {
        juce::Random random (31);
        juce::AudioBuffer<float> torture (2, (int) (0.6 * sr));

        for (int i = 0; i < torture.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                torture.setSample (c, i, i < (int) (0.2 * sr) ? random.nextFloat() * 2.0f - 1.0f : (i == (int) (0.3 * sr) ? 1.0f : 0.0f));

        juce::StringArray problems;
        int sets = 0;

        for (auto* d : family())
            for (int k = 0; k < 30; ++k)
            {
                Runner r (*d);

                for (size_t i = 0; i < d->params.size(); ++i)
                    r.p[i] = d->params[i].getRange().convertFrom0to1 (random.nextFloat());

                for (auto id : { "makeup", "gain", "output", "level" })
                    if (d->indexOf (id) >= 0 && d != &Fx::limiterDescriptor() && d != &Fx::lproDescriptor() && d != &Fx::maximDescriptor()
                         && d != &Fx::softLimitDescriptor())
                        r.set (id, juce::jlimit (d->params[(size_t) d->indexOf (id)].min, d->params[(size_t) d->indexOf (id)].max, 0.0f));

                const auto out = r.run (torture, 128 + 64 * (k % 4));
                ++sets;
                const float m = juce::jmax (out.getMagnitude (0, 0, out.getNumSamples()), out.getMagnitude (1, 0, out.getNumSamples()));

                if (! std::isfinite (m) || m > 16.0f)
                    problems.addIfNotAlreadyThere (d->name + " (" + juce::String (Fx::gainToDb (m), 1) + " dB)");
            }

        check (problems.isEmpty(), "Stabilité : "_fr + juce::String (sets) + " réglages au hasard (gains au neutre) sur bruit plein niveau, clic et silence : "
                                     "sortie toujours finie et sous +24 dBFS"_fr + (problems.isEmpty() ? juce::String() : " ; instables : " + problems.joinIntoString (", ")));
        next();
    });

    //==============================================================================
    // d5) Réglages d'usine, anciens identifiants, noms dans les inserts
    steps.push_back ([check] (std::function<void()> next)
    {
        const auto categories = Fx::Rack::getPresetCategories();
        juce::StringArray problems;
        int total = 0;

        for (auto* d : family())
        {
            int count = 0;

            for (auto& pr : d->presets)
            {
                ++count;

                if (! categories.contains (pr.category))
                    problems.add (d->name + " / " + pr.name + " : catégorie "_fr + pr.category);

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

            if (d->indexOf ("theme") < 0 || ! d->scalable || d->createEditor == nullptr || d->createDisplay != nullptr)
                problems.add (d->name + " : fenêtre commune absente"_fr);

            total += count;
        }

        check (problems.isEmpty(), "Réglages d'usine : "_fr + juce::String (total) + " pour les 18 effets, en anglais, rangés par catégories ("
                                     + categories.joinIntoString (", ") + "), fenêtre commune pour tous"_fr + (problems.isEmpty() ? juce::String()
                                     : " ; problèmes : "_fr + problems.joinIntoString (" ; ")));

        // Anciens projets : les identifiants de Gate, De-Esser et Limiter n'ont pas changé
        bool idsKept = true;

        for (auto id : { "mode", "threshold", "ratio", "range", "hysteresis", "attack", "hold", "release", "keyHpf", "keyLpf" })
            idsKept = idsKept && Fx::gateDescriptor().indexOf (id) >= 0;

        for (auto id : { "frequency", "threshold", "detection", "range", "release", "mode", "listen" })
            idsKept = idsKept && Fx::deEsserDescriptor().indexOf (id) >= 0;

        for (auto id : { "gain", "ceiling", "release" })
            idsKept = idsKept && Fx::limiterDescriptor().indexOf (id) >= 0;

        check (idsKept && Fx::gateDescriptor().xmlType == "docartGate" && Fx::deEsserDescriptor().xmlType == "docartDeEsser"
                 && Fx::limiterDescriptor().xmlType == "docartLimiter",
               "Anciens projets : Gate, De-Esser et Limiter gardent leur type et tous leurs anciens réglages"_fr);

        // Le menu des effets : les 18 dans Dynamique ; dans les inserts, le nom seul
        juce::StringArray inMenu;

        for (auto& fx : EditHelpers::getBuiltInEffects())
            for (auto* d : family())
                if (fx.xmlType == d->xmlType && fx.category == "Dynamique")
                    inMenu.add (d->name);

        check (inMenu.size() == 18, "Menu des effets, Dynamique : "_fr + juce::String (inMenu.size()) + " effets de la famille ("
                                       + inMenu.joinIntoString (", ") + ")");
        next();
    });

    //==============================================================================
    // d6) Chaque effet dans une vraie piste : nom seul dans les inserts, fenêtre commune (A/B, réglages, thèmes,
    //     échelle 50 à 200 % gardée), aucun texte coupé ni superposé, la vraie fenêtre rouverte à la même échelle
    struct WinState
    {
        size_t index = 0;
        juce::StringArray names, sizes, problems;
    };

    auto ws = std::make_shared<WinState>();

    std::function<void (std::function<void()>)> testOne;
    auto testOnePtr = std::make_shared<std::function<void (std::function<void()>)>>();

    *testOnePtr = [sp, check, outDir, ws, testOnePtr] (std::function<void()> next)
    {
        const auto list = family();

        if (ws->index >= list.size() || sp == nullptr || sp->getEdit() == nullptr)
        {
            check (ws->problems.isEmpty() && ws->names.size() == 18,
                   "Inserts : le nom seul, sans parenthèses ("_fr + ws->names.joinIntoString (", ") + ")"
                     + (ws->problems.isEmpty() ? juce::String() : " ; problèmes : "_fr + ws->problems.joinIntoString (" ; ")));
            check (ws->problems.isEmpty() && ws->sizes.size() == 18,
                   "Vraies fenêtres des 18 effets : ouvertes à 100 %, Afficher 150 % gardé à la réouverture, A/B, réglages < >, "
                   "thème 3, contourner rond, aucun texte coupé ni superposé : "_fr + ws->sizes.joinIntoString (", "));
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
            ws->problems.add (d->name + " : nom « "_fr + shown + " »");

        // La fenêtre commune hors écran : A/B, réglages, thèmes, contourner, texte
        {
            auto ec = native->createEditor();
            auto* ed = ec != nullptr ? editorOf (*ec) : nullptr;

            if (ed == nullptr)
                ws->problems.add (d->name + " : pas de fenêtre"_fr);
            else
            {
                using namespace Fx::Rack;
                const auto slotA = editorState (*ed, "slot");
                editorAction (*ed, "next");
                const auto preset1 = editorState (*ed, "preset");
                editorAction (*ed, "ab");
                const auto slotB = editorState (*ed, "slot");
                editorAction (*ed, "ab");
                editorAction (*ed, "key:3");
                const auto theme = editorState (*ed, "theme");
                const int overlaps = editorState (*ed, "overlaps").getIntValue();
                const bool painted = editorAction (*ed, "paint");
                const bool bypassBefore = native->isEnabled();
                ed->keyPressed (juce::KeyPress ('b', {}, 'b'));
                const bool bypassAfter = native->isEnabled();
                ed->keyPressed (juce::KeyPress ('b', {}, 'b'));

                if (slotA == slotB || preset1.isEmpty() || ! theme.startsWith ("3") || overlaps != 0 || ! painted || bypassBefore == bypassAfter)
                    ws->problems.add (d->name + " : A/B " + slotA + "/" + slotB + ", réglage « "_fr + preset1 + " », thème « "_fr + theme
                                      + " », "_fr + juce::String (overlaps) + " texte(s) coupé(s) ["_fr + editorState (*ed, "overlapsDetail") + "], contourner " + (bypassBefore != bypassAfter ? "oui" : "non"));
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

            // Afficher 150 % (comme le menu), puis capture
            juce::Component* ed = nullptr;

            for (auto* c : content->getChildren())
                if (Fx::Rack::editorState (*c, "kind").isNotEmpty())
                    ed = c;

            if (ed != nullptr)
                Fx::Rack::editorAction (*ed, "zoom:150");

            const auto zoomed = content->getLocalBounds();
            const double savedScale = (double) native->getWindowProperty ("scale");
            saveSnapshot (*w, outDir.getChildFile ("capture-dyn-" + type.fromFirstOccurrenceOf ("docart", false, false).toLowerCase() + ".png"));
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

                    // Petit écran : la fenêtre peut être réduite pour tenir dans l'écran (voulu)
                    const bool fits = screen.isEmpty() || (juce::roundToInt (baseW * 1.5) + 40 <= screen.getWidth()
                                                            && juce::roundToInt (baseH * 1.5) + 60 <= screen.getHeight());
                    auto near = [] (int a, int b) { return std::abs (a - b) <= 2; };
                    const bool openOk = near (first.getWidth(), baseW) && near (first.getHeight(), baseH);
                    const bool zoomOk = ! fits || (near (zoomed.getWidth(), juce::roundToInt (baseW * 1.5)) && std::abs (savedScale - 1.5) < 0.01);
                    const bool keptOk = fits ? (near (again.getWidth(), zoomed.getWidth()) && near (again.getHeight(), zoomed.getHeight()))
                                             : (again.getWidth() >= baseW / 2 && again.getWidth() <= juce::roundToInt (baseW * 1.5));

                    if (! (openOk && zoomOk && keptOk && scalable))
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
