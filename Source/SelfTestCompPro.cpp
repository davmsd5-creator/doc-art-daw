// =============================================================================
//  Tests automatiques de la phase 6 : Comp Pro.
//  Le son mesuré hors moteur (styles, ratio, plage, lookahead, maintien, liaison stéréo, mid/side,
//  sidechain externe et écoute, mélange, buffers et fréquences, coût processeur), puis dans le vrai moteur
//  (rendu d'une piste, latence compensée, sidechain d'une autre piste), les anciens projets, les menus,
//  les réglages d'usine et la fenêtre (A/B, thèmes, épingle, raccourcis).
// =============================================================================

#include "SelfTestKit.h"
#include "Mixer.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"
#include "Fx/FxCompPro.h"

using namespace SelfTestKit;

namespace CompProTest
{
    void pump (int ms)  { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    /** Fait tourner le traitement de Comp Pro, bloc par bloc, avec un sidechain externe facultatif. */
    struct Runner
    {
        Runner()
        {
            for (auto& s : d.params)
                p.push_back (s.def);
        }

        Runner& copyFrom (const Runner& o)     { p = o.p; return *this; }

        Runner& set (const juce::String& id, float v)
        {
            const int i = d.indexOf (id);
            jassert (i >= 0);

            if (i >= 0)
                p[(size_t) i] = v;

            return *this;
        }

        juce::AudioBuffer<float> run (const juce::AudioBuffer<float>& in, double sr, int block = 480,
                                      const juce::AudioBuffer<float>* sidechain = nullptr)
        {
            auto proc = d.createProcessor();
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
                const float* sc[2] = {};

                if (sidechain != nullptr)
                {
                    sc[0] = sidechain->getReadPointer (0, pos);
                    sc[1] = sidechain->getReadPointer (juce::jmin (1, sidechain->getNumChannels() - 1), pos);
                    ctx.sidechain = sc;
                    ctx.numSidechainChannels = 2;
                }

                float* ch[2] = { out.getWritePointer (0, pos), nc > 1 ? out.getWritePointer (1, pos) : nullptr };
                proc->process (ch, nc, len, p.data(), ctx);
            }

            latency = proc->getLatencyFor (p.data());
            return out;
        }

        const Fx::Descriptor& d = Fx::compDescriptor();
        std::vector<float> p;
        Fx::Meters meters;
        Fx::SampleFifo fifo { 1 << 16 };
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

    /** Un son qui passe de `quiet` à `loud` à `t1`, puis revient à `quiet` à `t2`. */
    juce::AudioBuffer<float> burst (double sr, double seconds, double t1, double t2, float quiet, float loud, double hz = 1000.0)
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

    float rmsDb (const juce::AudioBuffer<float>& b, int channel, int start, int len)
    {
        return Fx::gainToDb (b.getRMSLevel (channel, start, juce::jmin (len, b.getNumSamples() - start)));
    }

    /** Baisse (dB) du canal entre `t` et `t + w` secondes. */
    float change (const juce::AudioBuffer<float>& out, const juce::AudioBuffer<float>& in, double sr, double t, double w, int channel = 0)
    {
        return rmsDb (out, channel, (int) (t * sr), (int) (w * sr)) - rmsDb (in, channel, (int) (t * sr), (int) (w * sr));
    }

    juce::String db (float v, int decimals = 2)    { return juce::String (v, decimals) + " dB"; }

    te::Plugin* findType (te::AudioTrack& t, const juce::String& type)
    {
        for (auto p : t.pluginList)
            if (p->getPluginType() == type)
                return p;

        return nullptr;
    }

    /** Le premier échantillon au-dessus de `threshold` (canal gauche) d'un fichier rendu. */
    juce::int64 firstAbove (te::Engine& engine, const juce::File& file, float threshold)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

        if (reader == nullptr)
            return -1;

        juce::AudioBuffer<float> b ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&b, 0, (int) reader->lengthInSamples, 0, true, true);

        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (b.getSample (0, i)) > threshold)
                return i;

        return -1;
    }

    juce::Component* editorOf (te::Plugin::EditorComponent& ec)
    {
        return ec.getNumChildComponents() > 0 ? ec.getChildComponent (0) : nullptr;
    }
}

using namespace CompProTest;

void SelfTestKit::addCompProTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        juce::File folder, lead, beat;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // c1) Le son, mesuré hors moteur
    steps.push_back ([check, info] (std::function<void()> next)
    {
        info ("--- Phase 6 : Comp Pro ---");
        constexpr double sr = 48000.0;
        const auto tone = sine (sr, 1000.0, 1.5, 0.5f);

        // Le ratio est exact dans tous les styles (détection RMS, régime établi) : -6 dBFS crête = -9,03 dB RMS,
        // seuil -20, ratio 4:1 -> 10,97 dB au-dessus, baisse attendue 8,23 dB
        {
            juce::StringArray results;
            bool allOk = true;
            const auto names = Fx::CompPro::getStyleNames();

            for (int s = 0; s < names.size(); ++s)
            {
                Runner r;
                r.set ("style", (float) s).set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 1).set ("release", 50)
                 .set ("detection", 1).set ("autoMakeup", 0);
                const float g = change (r.run (tone, sr), tone, sr, 0.8, 0.6);
                allOk = allOk && std::abs (g + 8.23f) < 0.8f;
                results.add (names[s] + " " + juce::String (g, 2));
            }

            check (allOk, "Les 9 styles gardent le ratio : seuil -20 dB, 4:1, baisse attendue -8,23 dB ; mesuré : "_fr + results.joinIntoString (", "));
        }

        // Clean = l'ancien Compresseur (mêmes nombres que son test : -10,5 dB en crête, -8,2 en RMS)
        {
            Runner peak, rms;
            peak.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 1).set ("release", 50).set ("detection", 0).set ("autoMakeup", 0);
            rms.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("attack", 1).set ("release", 50).set ("detection", 1).set ("autoMakeup", 0);
            const float gp = change (peak.run (tone, sr), tone, sr, 0.8, 0.6), gr = change (rms.run (tone, sr), tone, sr, 0.8, 0.6);
            // Les nombres que mesurait l'ancien Compresseur (rapports de la phase 5) : -10,06 dB en crête, -8,25 dB en RMS
            check (std::abs (gp + 10.06f) < 0.02f && std::abs (gr + 8.25f) < 0.02f,
                   "Style Clean = l'ancien Compresseur (anciens projets au même son) : crête "_fr + db (gp) + " (l'ancien : -10,06), RMS "
                     + db (gr) + " (l'ancien : -8,25)");
        }

        // Les styles se comportent différemment : remontée 100 ms après la fin d'un coup fort
        {
            const auto b = burst (sr, 2.0, 0.5, 1.0, 0.01f, 0.5f);
            auto residual = [&] (int style, double after)
            {
                Runner r;
                r.set ("style", (float) style).set ("threshold", -30).set ("ratio", 8).set ("knee", 0).set ("attack", 1).set ("release", 100)
                 .set ("detection", 0).set ("autoMakeup", 0);
                return change (r.run (b, sr), b, sr, 1.0 + after, 0.01);
            };

            const float clean = residual (0, 0.1), opto = residual (2, 0.1), pumping = residual (7, 0.1), smooth = residual (8, 0.1);
            const float cleanTail = residual (0, 0.7), optoTail = residual (2, 0.7);
            check (opto > clean + 1.0f && optoTail < cleanTail - 0.1f && pumping > clean + 1.0f && smooth < clean - 1.0f,
                   "Styles différents, après la fin d'un coup (relâchement 100 ms) : à 100 ms, Clean "_fr + db (clean) + ", Opto (remonte vite d'abord) "
                     + db (opto) + ", Pumping (remonte droit) " + db (pumping) + ", Smooth (plus lent) " + db (smooth)
                     + " ; à 700 ms, Opto garde une queue ("_fr + db (optoTail) + " contre " + db (cleanTail) + " en Clean)");
        }

        // Punch laisse passer l'attaque ; Vocal ignore les graves du détecteur
        {
            const auto b = burst (sr, 1.0, 0.5, 1.0, 0.0f, 0.5f);
            auto attack = [&] (int style)
            {
                Runner r;
                r.set ("style", (float) style).set ("threshold", -30).set ("ratio", 8).set ("knee", 0).set ("attack", 5).set ("release", 100)
                 .set ("detection", 0).set ("autoMakeup", 0);
                return change (r.run (b, sr), b, sr, 0.502, 0.003);
            };

            const float clean = attack (0), punch = attack (6);
            const auto low = sine (sr, 40.0, 1.5, 0.5f);
            Runner c, v;
            c.set ("style", 0).set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0);
            v.set ("style", 3).set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0);
            const float lowClean = change (c.run (low, sr), low, sr, 0.8, 0.6), lowVocal = change (v.run (low, sr), low, sr, 0.8, 0.6);
            check (punch > clean + 1.0f && lowVocal > lowClean + 3.0f,
                   "Punch : 2 à 5 ms après le coup, "_fr + db (punch) + " contre " + db (clean) + " en Clean (l'attaque passe) ; Vocal, grave à 40 Hz : "_fr
                     + db (lowVocal) + " contre " + db (lowClean) + " en Clean (le détecteur ignore les graves)"_fr);
        }

        // Plage, compensation manuelle et automatique, mélange parallèle
        {
            Runner range;
            range.set ("threshold", -50).set ("ratio", 20).set ("knee", 0).set ("range", 6).set ("detection", 1).set ("autoMakeup", 0);
            const float gRange = change (range.run (tone, sr), tone, sr, 0.8, 0.6);

            Runner manual;
            manual.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0).set ("makeup", 5);
            const float gManual = change (manual.run (tone, sr), tone, sr, 0.8, 0.6);

            Runner autoMk;
            autoMk.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 1);
            const float gAuto = change (autoMk.run (tone, sr), tone, sr, 0.8, 0.6);

            Runner half;
            half.set ("threshold", -50).set ("ratio", 100).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0).set ("mix", 50);
            const float gHalf = change (half.run (tone, sr), tone, sr, 0.8, 0.6);
            Runner full;
            full.set ("threshold", -50).set ("ratio", 100).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0);
            const float gFull = change (full.run (tone, sr), tone, sr, 0.8, 0.6);
            const float expectedHalf = Fx::gainToDb (0.5f + 0.5f * Fx::dbToGain (gFull));

            check (std::abs (gRange + 6.0f) < 0.3f && std::abs (gManual - (-8.23f + 5.0f)) < 0.4f && std::abs (gAuto - (-8.23f + 3.75f)) < 0.5f
                     && std::abs (gHalf - expectedHalf) < 0.3f,
                   "Plage 6 dB (seuil -50, 20:1) : "_fr + db (gRange) + " ; compensation manuelle +5 dB : " + db (gManual)
                     + " (-3,2 attendu) ; automatique : " + db (gAuto) + " (-4,5 attendu) ; mélange 50 % : "_fr + db (gHalf)
                     + " (" + db (expectedHalf) + " attendu, sec + compressé)"_fr);
        }

        // Lookahead : latence exacte, et la baisse arrive avant le coup ; maintien
        {
            const auto b = burst (sr, 1.0, 0.5, 1.0, 0.0f, 0.5f);
            Runner none, la;
            none.set ("threshold", -30).set ("ratio", 20).set ("knee", 0).set ("attack", 1).set ("release", 100).set ("detection", 0).set ("autoMakeup", 0);
            la.copyFrom (none);
            la.set ("lookahead", 10);
            const auto outNone = none.run (b, sr), outLa = la.run (b, sr);
            const int onset = (int) (0.5 * sr), lat = (int) (0.010 * sr);
            const float overshootNone = outNone.getMagnitude (0, onset, (int) (0.002 * sr));
            const float overshootLa = outLa.getMagnitude (0, onset + lat, (int) (0.002 * sr));
            const float silentBefore = outLa.getMagnitude (0, onset, lat - 1);

            check (la.latency == lat && silentBefore < 1.0e-6f && overshootLa < overshootNone * 0.6f,
                   "Lookahead 10 ms : latence "_fr + juce::String (la.latency) + " échantillons (480 attendus, compensée par le moteur), "_fr
                     "le son arrive 10 ms plus tard ; crête au début du coup "_fr + db (Fx::gainToDb (overshootLa)) + " contre "
                     + db (Fx::gainToDb (overshootNone)) + " sans lookahead (la baisse arrive avant le coup)"_fr);

            const auto b2 = burst (sr, 1.5, 0.5, 1.0, 0.01f, 0.5f);
            Runner noHold, hold;
            noHold.set ("threshold", -30).set ("ratio", 8).set ("knee", 0).set ("attack", 1).set ("release", 50).set ("detection", 0).set ("autoMakeup", 0);
            hold.copyFrom (noHold);
            hold.set ("hold", 150);
            const float gNo = change (noHold.run (b2, sr), b2, sr, 1.1, 0.01), gHold = change (hold.run (b2, sr), b2, sr, 1.1, 0.01);
            check (gHold < gNo - 6.0f,
                   "Maintien 150 ms : 100 ms après la fin du coup, la baisse reste "_fr + db (gHold) + " (sans maintien : " + db (gNo) + ")");
        }

        // Stéréo liée / déliée ; mid / side
        {
            juce::AudioBuffer<float> lr (2, (int) (1.5 * sr));

            for (int i = 0; i < lr.getNumSamples(); ++i)
            {
                const float s = (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr);
                lr.setSample (0, i, 0.5f * s);
                lr.setSample (1, i, 0.02f * s);
            }

            Runner linked, unlinked;
            linked.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0);
            unlinked.copyFrom (linked);
            unlinked.set ("link", 0);
            const auto oL = linked.run (lr, sr), oU = unlinked.run (lr, sr);
            const float linkedR = change (oL, lr, sr, 0.8, 0.6, 1), linkedL = change (oL, lr, sr, 0.8, 0.6, 0);
            const float unlinkedR = change (oU, lr, sr, 0.8, 0.6, 1), unlinkedL = change (oU, lr, sr, 0.8, 0.6, 0);
            check (std::abs (linkedR - linkedL) < 0.1f && linkedR < -6.0f && std::abs (unlinkedR) < 0.1f && unlinkedL < -6.0f,
                   "Liaison stéréo : liée, la droite (faible) baisse comme la gauche ("_fr + db (linkedR) + " / " + db (linkedL)
                     + ") ; déliée, la droite ne bouge pas ("_fr + db (unlinkedR) + "), la gauche baisse (" + db (unlinkedL) + ")");

            // Un side fort (L = -R) et un mid faible : en mid / side délié, seul le side baisse
            juce::AudioBuffer<float> ms (2, (int) (1.5 * sr));

            for (int i = 0; i < ms.getNumSamples(); ++i)
            {
                const float m = 0.02f * (float) std::sin (juce::MathConstants<double>::twoPi * 300.0 * i / sr);
                const float s = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr);
                ms.setSample (0, i, m + s);
                ms.setSample (1, i, m - s);
            }

            Runner msComp;
            msComp.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0).set ("stereoMode", 1).set ("link", 0);
            const auto out = msComp.run (ms, sr);
            juce::AudioBuffer<float> midIn (1, ms.getNumSamples()), midOut (1, ms.getNumSamples()), sideIn (1, ms.getNumSamples()), sideOut (1, ms.getNumSamples());

            for (int i = 0; i < ms.getNumSamples(); ++i)
            {
                midIn.setSample (0, i, 0.5f * (ms.getSample (0, i) + ms.getSample (1, i)));
                sideIn.setSample (0, i, 0.5f * (ms.getSample (0, i) - ms.getSample (1, i)));
                midOut.setSample (0, i, 0.5f * (out.getSample (0, i) + out.getSample (1, i)));
                sideOut.setSample (0, i, 0.5f * (out.getSample (0, i) - out.getSample (1, i)));
            }

            const float gMid = change (midOut, midIn, sr, 0.8, 0.6), gSide = change (sideOut, sideIn, sr, 0.8, 0.6);
            check (std::abs (gMid) < 0.1f && gSide < -5.0f,
                   "Mid / side délié : le side fort baisse ("_fr + db (gSide) + "), le mid faible reste intact (" + db (gMid) + ")");
        }

        // Sidechain externe, coupe-bas du sidechain, écoute du sidechain
        {
            const auto quietMain = sine (sr, 1000.0, 1.5, 0.03f);
            const auto loudSc = sine (sr, 100.0, 1.5, 0.5f);
            Runner internal, external;
            internal.set ("threshold", -20).set ("ratio", 8).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0);
            external.copyFrom (internal);
            const float gInternal = change (internal.run (quietMain, sr), quietMain, sr, 0.8, 0.6);
            const float gExternal = change (external.run (quietMain, sr, 480, &loudSc), quietMain, sr, 0.8, 0.6);

            Runner filtered;
            filtered.copyFrom (internal);
            filtered.set ("sidechainHpf", 400);
            const float gFiltered = change (filtered.run (quietMain, sr, 480, &loudSc), quietMain, sr, 0.8, 0.6);

            Runner listen;
            listen.copyFrom (internal);
            listen.set ("scListen", 1);
            const auto heard = listen.run (quietMain, sr, 480, &loudSc);
            float diff = 0.0f;

            for (int i = 0; i < heard.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (heard.getSample (0, i) - loudSc.getSample (0, i)));

            check (std::abs (gInternal) < 0.05f && gExternal < -8.0f && gFiltered > gExternal + 6.0f && diff < 1.0e-5f,
                   "Sidechain externe : voix faible sous le seuil, intacte en interne ("_fr + db (gInternal) + "), baissée par une piste forte ("_fr
                     + db (gExternal) + ") ; coupe-bas du sidechain à 400 Hz sur un grave à 100 Hz : "_fr + db (gFiltered)
                     + " ; écoute du sidechain : on entend exactement la piste qui commande (écart "_fr + juce::String (diff, 7) + ")");
        }

        // Stabilité : buffers, fréquences, silence, coût processeur
        {
            const auto music = burst (sr, 2.0, 0.3, 1.2, 0.05f, 0.6f, 220.0);
            Runner base;
            base.set ("style", 5).set ("threshold", -24).set ("ratio", 4).set ("attack", 5).set ("release", 120).set ("lookahead", 5)
                .set ("hold", 20).set ("stereoMode", 1).set ("link", 70).set ("sidechainHpf", 80).set ("autoRelease", 1);
            const auto ref = base.run (music, sr, 480);
            float worst = 0.0f;

            for (int block : { 1, 32, 64, 4096 })
            {
                const auto o = base.run (music, sr, block);

                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < o.getNumSamples(); ++i)
                        worst = juce::jmax (worst, std::abs (o.getSample (c, i) - ref.getSample (c, i)));
            }

            juce::StringArray rates;
            bool ratesOk = true;

            for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            {
                Runner r;
                r.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("detection", 1).set ("autoMakeup", 0);
                const auto t = sine (rate, 1000.0, 1.5, 0.5f);
                const float g = change (r.run (t, rate, juce::roundToInt (rate / 100.0)), t, rate, 0.8, 0.6);
                ratesOk = ratesOk && std::abs (g + 8.23f) < 0.5f;
                rates.add (juce::String (rate / 1000.0, 1) + " kHz " + juce::String (g, 2));
            }

            juce::AudioBuffer<float> silence (2, (int) sr);
            silence.clear();
            const auto silentOut = base.run (silence, sr);
            juce::Random rnd (7);
            juce::AudioBuffer<float> noise (2, (int) sr);

            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < noise.getNumSamples(); ++i)
                    noise.setSample (c, i, rnd.nextFloat() * 2.0f - 1.0f);

            const auto noisy = base.run (noise, sr);
            bool finite = true;

            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < noisy.getNumSamples(); ++i)
                    finite = finite && std::isfinite (noisy.getSample (c, i));

            // Coût : 20 s de stéréo à 48 kHz, tout allumé (lookahead, mid/side, sidechain filtré, maintien, relâchement auto)
            juce::AudioBuffer<float> long20 (2, (int) (20.0 * sr));

            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < long20.getNumSamples(); ++i)
                    long20.setSample (c, i, music.getSample (c, i % music.getNumSamples()));

            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            base.run (long20, sr, 512);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            const double percent = ms / 20000.0 * 100.0;

            check (worst < 1.0e-6f && ratesOk && silentOut.getMagnitude (0, silentOut.getNumSamples()) == 0.0f && finite && percent < 5.0,
                   "Stable : même son avec des blocs de 1, 32, 64, 480 et 4096 échantillons (écart "_fr + juce::String (worst, 8)
                     + ") ; ratio juste à "_fr + rates.joinIntoString (", ") + " ; silence = silence, bruit fort sans valeur folle ; coût : "_fr
                     + juce::String (ms, 1) + " ms pour 20 s de stéréo ("_fr + juce::String (percent, 2) + " % d'un cœur)"_fr);
        }

        // La courbe de l'écran = le calcul du son
        {
            Runner r;
            r.set ("threshold", -20).set ("ratio", 4).set ("knee", 0).set ("autoMakeup", 0);
            const float out = Fx::CompPro::transfer (r.p.data(), -10.0f);
            r.set ("knee", 12).set ("style", 8);    // Smooth ajoute 8 dB de genou
            const float soft = Fx::CompPro::transfer (r.p.data(), -20.0f);
            check (std::abs (out + 17.5f) < 0.01f && soft < -20.0f && soft > -26.0f,
                   "Courbe entrée / sortie de l'écran : -10 dB entrent, "_fr + db (out) + " sortent (-17,5 attendu) ; genou doux Smooth au seuil : " + db (soft));
        }

        next();
    });

    //==============================================================================
    // c2) Menus : Comp Pro proposé, anciens compresseurs, Nettoyage et effets simples du moteur retirés
    steps.push_back ([check] (std::function<void()> next)
    {
        bool compPro = false, oldOnes = false;
        int dynamics = 0;

        for (auto& fx : EditHelpers::getBuiltInEffects())
        {
            compPro = compPro || (fx.xmlType == "docartComp" && fx.displayName.startsWith ("Comp Pro") && fx.category == "Dynamique");
            oldOnes = oldOnes || fx.xmlType == "docartNettoyage" || fx.xmlType == te::CompressorPlugin::xmlTypeName
                        || fx.xmlType == te::ChorusPlugin::xmlTypeName || fx.xmlType == te::PhaserPlugin::xmlTypeName
                        || fx.xmlType == te::PitchShiftPlugin::xmlTypeName || fx.xmlType == te::LowPassPlugin::xmlTypeName
                        || fx.xmlType == te::EqualiserPlugin::xmlTypeName || fx.xmlType == te::ReverbPlugin::xmlTypeName
                        || fx.xmlType == te::DelayPlugin::xmlTypeName || fx.displayName == "Compresseur";
            dynamics += fx.category == "Dynamique" ? 1 : 0;
        }

        const auto cats = EditHelpers::getEffectCategories();
        check (compPro && ! oldOnes && ! cats.contains ("Effets simples du moteur") && ! cats.contains ("Restauration"),
               "Menu des effets : « Comp Pro » dans Dynamique ("_fr + juce::String (dynamics) + " effets), plus d'ancien Compresseur, "
               "plus de Nettoyage, plus d'effets simples du moteur (chorus, phaser, filtre, hauteur, EQ 4 bandes, reverb et delay du moteur)"_fr);
        next();
    });

    //==============================================================================
    // c3) Réglages d'usine : nombreux, en anglais, par catégorie, et ils changent la couleur
    steps.push_back ([check] (std::function<void()> next)
    {
        auto& d = Fx::compDescriptor();
        std::map<juce::String, int> perCategory;
        juce::StringArray names;
        bool idsOk = true, themed = true, ascii = true;

        for (auto& p : d.presets)
        {
            ++perCategory[p.category];
            names.addIfNotAlreadyThere (p.name);
            bool hasTheme = false;

            for (auto& [id, v] : p.values)
            {
                idsOk = idsOk && d.indexOf (id) >= 0;
                hasTheme = hasTheme || id == "theme";
            }

            themed = themed && hasTheme;

            for (auto c : p.name)
                ascii = ascii && c < 128;
        }

        juce::StringArray counts;
        bool allCats = true;

        for (auto& c : Fx::CompPro::getPresetCategories())
        {
            counts.add (c + " " + juce::String (perCategory[c]));
            allCats = allCats && perCategory[c] >= 5;
        }

        check (d.presets.size() >= 50 && names.size() == (int) d.presets.size() && idsOk && themed && ascii && allCats
                 && (int) perCategory.size() == 8,
               "Réglages d'usine Comp Pro : "_fr + juce::String ((int) d.presets.size()) + ", noms anglais tous différents, 8 catégories ("_fr
                 + counts.joinIntoString (", ") + "), chacun choisit sa couleur"_fr);
        next();
    });

    //==============================================================================
    // c4) Anciens projets : l'ancien Compresseur DOC ART, le compresseur du moteur et le Nettoyage
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        VocalSession::Settings s;
        s.name = "Phase 6";
        st->folder = outDir.getChildFile ("phase6");
        st->folder.deleteRecursively();
        st->folder.createDirectory();
        const bool created = sp->createSessionForTest (s, st->folder);
        auto& edit = *sp->getEdit();
        edit.ensureNumberOfAudioTracks (2);
        auto* a = te::getAudioTracks (edit)[0];
        a->setName ("Lead");

        // Comme l'écrivait l'ancienne version : seulement les 11 anciens réglages du Compresseur, sous leur ancien nom
        juce::ValueTree oldComp (te::IDs::PLUGIN);
        oldComp.setProperty (te::IDs::type, "docartComp", nullptr);
        oldComp.setProperty ("fx_threshold", -24.0f, nullptr);
        oldComp.setProperty ("fx_ratio", 5.0f, nullptr);
        oldComp.setProperty ("fx_mix", 60.0f, nullptr);

        // Le compresseur du moteur, et l'ancien Nettoyage
        juce::ValueTree engineComp (te::IDs::PLUGIN);
        engineComp.setProperty (te::IDs::type, "compressor", nullptr);
        engineComp.setProperty (te::IDs::threshold, juce::Decibels::decibelsToGain (-20.0f), nullptr);
        engineComp.setProperty (te::IDs::ratio, 0.25f, nullptr);
        engineComp.setProperty (te::IDs::attack, 5.0f, nullptr);
        engineComp.setProperty (te::IDs::release, 80.0f, nullptr);
        engineComp.setProperty (te::IDs::outputDb, 3.0f, nullptr);

        juce::ValueTree cleaner (te::IDs::PLUGIN);
        cleaner.setProperty (te::IDs::type, "docartNettoyage", nullptr);
        cleaner.setProperty ("reduction", 14.0f, nullptr);

        auto list = a->state.getChildWithName (te::IDs::PLUGIN).getParent();
        if (! list.isValid())
            list = a->state;

        list.addChild (oldComp, 0, nullptr);
        list.addChild (engineComp, 1, nullptr);
        list.addChild (cleaner, 2, nullptr);
        pump (100);

        te::EditFileOperations (edit).save (false, true, false);
        const bool reopened = sp->reopenSessionForTest();
        pump (300);

        bool ok = false;
        juce::String detail = "projet non rouvert";

        if (reopened && sp->getEdit() != nullptr)
        {
            auto* lead = te::getAudioTracks (*sp->getEdit())[0];
            juce::Array<NativePlugin*> comps;
            bool cleanerLoaded = false, engineCompLeft = false;

            for (auto p : lead->pluginList)
            {
                if (auto n = dynamic_cast<NativePlugin*> (p); n != nullptr && p->getPluginType() == "docartComp")
                    comps.add (n);

                cleanerLoaded = cleanerLoaded || p->getPluginType() == "docartNettoyage";
                engineCompLeft = engineCompLeft || dynamic_cast<te::CompressorPlugin*> (p) != nullptr;
            }

            if (comps.size() == 2)
            {
                auto* old = comps[0];
                auto* conv = comps[1];
                ok = old->getName() == "Comp Pro" && std::abs (old->getValue ("threshold") + 24.0f) < 0.01f && std::abs (old->getValue ("ratio") - 5.0f) < 0.01f
                       && std::abs (old->getValue ("mix") - 60.0f) < 0.01f && old->getValue ("style") == 0.0f && old->getValue ("range") == 60.0f
                       && old->getValue ("lookahead") == 0.0f && old->getValue ("link") == 100.0f && old->getValue ("detection") == 1.0f
                       && std::abs (conv->getValue ("threshold") + 20.0f) < 0.05f && std::abs (conv->getValue ("ratio") - 4.0f) < 0.01f
                       && std::abs (conv->getValue ("attack") - 5.0f) < 0.01f && std::abs (conv->getValue ("release") - 80.0f) < 0.01f
                       && std::abs (conv->getValue ("makeup") - 3.0f) < 0.01f && conv->getValue ("autoMakeup") == 0.0f
                       && ! cleanerLoaded && ! engineCompLeft;
                detail = "ancien Compresseur : seuil " + juce::String (old->getValue ("threshold"), 1) + ", ratio " + juce::String (old->getValue ("ratio"), 1)
                           + ", mélange "_fr + juce::String (old->getValue ("mix"), 0) + " %, style Clean ; compresseur du moteur converti : seuil "
                           + juce::String (conv->getValue ("threshold"), 1) + ", ratio " + juce::String (conv->getValue ("ratio"), 1) + ", attaque "
                           + juce::String (conv->getValue ("attack"), 1) + " ms, relâchement "_fr + juce::String (conv->getValue ("release"), 0)
                           + " ms, compensation " + juce::String (conv->getValue ("makeup"), 1) + " dB";
            }
            else
            {
                detail = juce::String (comps.size()) + " Comp Pro trouvés (2 attendus)"_fr;
            }
        }

        check (created && ok, "Ancien projet rouvert : "_fr + detail + " ; l'ancien Nettoyage est ignoré sans plantage, la piste reste"_fr);
        next();
    });

    //==============================================================================
    // c5) Dans le vrai moteur : rendu d'une piste avec Comp Pro, latence du lookahead compensée, sidechain d'une autre piste
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        edit.ensureNumberOfAudioTracks (2);
        auto* lead = te::getAudioTracks (edit)[0];
        auto* beat = te::getAudioTracks (edit)[1];
        beat->setName ("Beat");

        for (auto* t : { lead, beat })
        {
            for (auto p : Mixer::getInserts (t->pluginList))
                p->deleteFromParent();

            for (auto c : t->getClips())
                c->removeFromParent();
        }

        st->lead = st->folder.getChildFile ("lead.wav");
        st->beat = st->folder.getChildFile ("beat.wav");
        writeTone (st->lead, 1000.0, 3.0, 0.5f, 1);
        writeTone (st->beat, 100.0, 3.0, 0.95f, 1);
        EditHelpers::insertAudioFile (*lead, st->lead, te::TimePosition::fromSeconds (0.5));
        EditHelpers::insertAudioFile (*beat, st->beat, te::TimePosition::fromSeconds (0.5));
        beat->setMute (false);

        auto plugin = edit.getPluginCache().createNewPlugin (FxCompPlugin::xmlTypeName, {});
        Mixer::insertAt (lead->pluginList, plugin, 0);
        auto* comp = dynamic_cast<NativePlugin*> (plugin.get());

        if (comp == nullptr)
        {
            check (false, "Comp Pro créé dans la piste"_fr);
            next();
            return;
        }

        comp->setValue ("threshold", -20.0f);
        comp->setValue ("ratio", 4.0f);
        comp->setValue ("knee", 0.0f);
        comp->setValue ("detection", 1.0f);
        comp->setValue ("autoMakeup", 0.0f);
        comp->setEnabled (false);

        auto bypassFile = st->folder.getChildFile ("rendu-sans.wav");
        auto compFile = st->folder.getChildFile ("rendu-comp.wav");
        auto laFile = st->folder.getChildFile ("rendu-lookahead.wav");
        auto scFile = st->folder.getChildFile ("rendu-sidechain.wav");
        auto e = &edit;

        renderTracks (edit, { lead }, 3.0, bypassFile, [sp, st, check, next, e, lead, beat, comp, bypassFile, compFile, laFile, scFile] (bool ok1)
        {
            comp->setEnabled (true);

            renderTracks (*e, { lead }, 3.0, compFile, [sp, st, check, next, e, lead, beat, comp, ok1, bypassFile, compFile, laFile, scFile] (bool ok2)
            {
                auto& engine = e->engine;
                const double dry = toneAmplitude (engine, bypassFile, 1000.0, 1.5, 2.5);
                const double wet = toneAmplitude (engine, compFile, 1000.0, 1.5, 2.5);
                const float measured = Fx::gainToDb ((float) (wet / juce::jmax (1.0e-9, dry)));
                const float inRms = Fx::gainToDb ((float) dry / std::sqrt (2.0f));
                const float expected = inRms > -20.0f ? -(inRms + 20.0f) * 0.75f : 0.0f;

                check (ok1 && ok2 && std::abs (measured - expected) < 0.6f,
                       "Moteur réel, rendu de la piste Lead avec Comp Pro (seuil -20 dB, 4:1, RMS) : le son entre à "_fr + db (inRms) + " RMS, baisse "
                         + db (measured) + " (" + db (expected) + " attendu)");

                comp->setValue ("lookahead", 10.0f);
                pump (400);    // le minuteur de l'effet voit la nouvelle latence et relance le rendu

                renderTracks (*e, { lead }, 3.0, laFile, [sp, st, check, next, e, lead, beat, comp, bypassFile, compFile, laFile, scFile] (bool ok3)
                {
                    auto& engine = e->engine;
                    const auto onsetComp = firstAbove (engine, compFile, 0.01f);
                    const auto onsetLa = firstAbove (engine, laFile, 0.01f);

                    check (ok3 && onsetComp > 0 && std::abs ((int) (onsetLa - onsetComp)) <= 2,
                           "Lookahead 10 ms dans le moteur : la latence est compensée, le son commence au même endroit (échantillon "_fr
                             + juce::String (onsetLa) + " contre " + juce::String (onsetComp) + " sans lookahead)");

                    // Sidechain externe : la piste Beat commande la compression de la Lead (Lead seule audible à 1 kHz)
                    comp->setValue ("lookahead", 0.0f);
                    comp->setValue ("threshold", -8.0f);
                    comp->setValue ("ratio", 10.0f);
                    const auto choices = comp->getSidechainChoices();
                    juce::String beatChoice;

                    for (auto& c : choices)
                        if (c.endsWith ("Beat"))
                            beatChoice = c;

                    comp->setSidechainTrack (beatChoice);
                    pump (400);

                    renderTracks (*e, { lead, beat }, 3.0, scFile, [sp, st, check, next, e, comp, bypassFile, scFile, beatChoice] (bool ok4)
                    {
                        auto& engine = e->engine;
                        const double before = toneAmplitude (engine, bypassFile, 1000.0, 1.5, 2.5);   // la Lead sans compression
                        const double withSc = toneAmplitude (engine, scFile, 1000.0, 1.5, 2.5);
                        const juce::String name = comp->getSidechainTrackName();
                        comp->setSidechainTrack ({});
                        const bool back = comp->getSidechainTrackName().isEmpty();

                        // Seule, la Lead (-9 dB RMS) reste sous le seuil de -8 dB : rien ne bouge. La Beat, plus forte, la fait baisser.
                        const float duck = Fx::gainToDb ((float) (withSc / juce::jmax (1.0e-9, before)));
                        check (ok4 && beatChoice.isNotEmpty() && name == beatChoice && back && duck < -2.0f,
                               "Sidechain d'une autre piste dans le moteur réel (seuil -8 dB, 10:1, la Lead seule reste dessous) : source « "_fr + name
                                 + " », la Lead baisse de "_fr + db (duck) + " quand la Beat joue ; retour en interne : " + (back ? "oui" : "non"));
                        next();
                    });
                });
            });
        });
    });

    //==============================================================================
    // c6) La fenêtre : A/B, copie, réglages < >, thèmes 1 à 9 et 0, épingle, sidechain, contourner, capture
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* lead = te::getAudioTracks (edit)[0];
        auto* comp = dynamic_cast<NativePlugin*> (findType (*lead, "docartComp"));

        if (comp == nullptr)
        {
            check (false, "Comp Pro présent pour tester la fenêtre"_fr);
            next();
            return;
        }

        auto ec = comp->createEditor();
        auto* ed = ec != nullptr ? editorOf (*ec) : nullptr;

        if (ed == nullptr)
        {
            check (false, "Fenêtre de Comp Pro créée"_fr);
            next();
            return;
        }

        using namespace Fx::CompPro;
        comp->setValue ("threshold", -30.0f);
        editorAction (*ed, "ab");               // A -> B (B part du réglage A)
        const bool onB = editorState (*ed, "slot") == "B";
        comp->setValue ("threshold", -10.0f);
        editorAction (*ed, "ab");               // B -> A
        const float backA = comp->getValue ("threshold");
        editorAction (*ed, "ab");               // A -> B
        const float backB = comp->getValue ("threshold");
        editorAction (*ed, "copy");             // B copié dans A
        editorAction (*ed, "ab");
        const float copied = comp->getValue ("threshold");
        const bool abOk = onB && std::abs (backA + 30.0f) < 0.01f && std::abs (backB + 10.0f) < 0.01f && std::abs (copied + 10.0f) < 0.01f;

        // Réglages d'usine : suivant / précédent, la couleur change avec le réglage
        editorAction (*ed, "next");
        const auto first = editorState (*ed, "preset");
        const auto accentFirst = editorState (*ed, "accent");
        int nVocals = 0;

        while (nVocals < 40 && Fx::compDescriptor().presets[(size_t) nVocals].category == "Vocals")
            ++nVocals;

        for (int i = 0; i < nVocals; ++i)
            editorAction (*ed, "next");

        const auto drums = editorState (*ed, "preset");
        const auto accentDrums = editorState (*ed, "accent");
        editorAction (*ed, "prev");
        const auto back = editorState (*ed, "preset");
        const bool presetsOk = first == Fx::compDescriptor().presets[0].name && drums == Fx::compDescriptor().presets[(size_t) nVocals].name
                                 && back == Fx::compDescriptor().presets[(size_t) nVocals - 1].name && accentFirst != accentDrums;

        // Thèmes au clavier
        editorAction (*ed, "key:3");
        const float theme3 = comp->getValue ("theme");
        editorAction (*ed, "key:0");
        const float theme0 = comp->getValue ("theme");
        const bool themesOk = theme3 == 2.0f && theme0 == 9.0f;

        // Contourner (B), épingle (P), sidechain (S)
        editorAction (*ed, "key:b");
        const bool bypassed = ! comp->isEnabled();
        editorAction (*ed, "key:b");
        const bool pinnedBefore = editorState (*ed, "pinned") == "1";
        editorAction (*ed, "key:p");
        const bool unpinned = editorState (*ed, "pinned") == "0" && ! (bool) comp->getWindowProperty ("pinned");
        editorAction (*ed, "key:p");
        editorAction (*ed, "key:s");
        const bool scOpen = editorState (*ed, "sidechain") == "1";
        editorAction (*ed, "key:s");

        // Lecture réelle : l'onde qui arrive et la réduction remplissent l'écran (puis la capture, thème 1 doré)
        editorAction (*ed, "key:1");
        for (size_t i = 0; i < Fx::compDescriptor().presets.size(); ++i)
            if (Fx::compDescriptor().presets[i].name == "Nice Pumping")
                comp->applyFactoryPreset ((int) i);

        comp->setWindowProperty ("preset", "Nice Pumping");
        auto& transport = edit.getTransport();
        transport.ensureContextAllocated (true);
        pump (400);
        transport.setPosition (te::TimePosition::fromSeconds (0.5));
        transport.play (false);
        pumpAudio (edit.engine, 2.0);
        pump (200);
        transport.stop (false, false);
        const int history = editorState (*ed, "history").getIntValue();
        const bool painted = editorAction (*ed, "paint");
        const bool snap = saveSnapshot (*ed, outDir.getChildFile ("capture-comp-pro.png"));

        // Annuler revient au réglage d'avant
        comp->setValue ("ratio", 4.0f);
        edit.getUndoManager().beginNewTransaction();
        comp->getParam ("ratio")->beginGesture();
        comp->getParam ("ratio")->set (12.0f);
        comp->getParam ("ratio")->endGesture();
        edit.getUndoManager().beginNewTransaction();
        edit.getUndoManager().undo();
        const bool undone = std::abs (comp->getValue ("ratio") - 4.0f) < 0.01f;

        check (history > 50, "Lecture réelle : l'écran reçoit l'onde qui arrive et la réduction ("_fr + juce::String (history) + " trames de 10 ms)");
        check (abOk && presetsOk && themesOk && bypassed && comp->isEnabled() && pinnedBefore && unpinned && scOpen && painted && snap && undone,
               "Fenêtre Comp Pro : A/B (A "_fr + juce::String (backA, 0) + " dB, B " + juce::String (backB, 0) + " dB, copie) ; réglages < > (« "_fr
                 + first + " » puis « "_fr + drums + " », couleur "_fr + accentFirst + " puis " + accentDrums + ") ; touches 3 et 0 = thèmes 3 et 0 ; "
                 "B contourne, P épingle et désépingle, S ouvre le sidechain ; Annuler ; capture-comp-pro.png"_fr);

        next();
    });

    //==============================================================================
    // c7) La vraie fenêtre : taille lisible, agrandissable, taille gardée à la réouverture, contourner en interrupteur
    steps.push_back ([sp, check, outDir] (std::function<void()> next)
    {
        auto* lead = te::getAudioTracks (*sp->getEdit())[0];
        auto* comp = dynamic_cast<NativePlugin*> (findType (*lead, "docartComp"));

        if (comp == nullptr)
        {
            check (false, "Comp Pro présent pour ouvrir sa fenêtre"_fr);
            next();
            return;
        }

        auto findWindow = []() -> juce::ResizableWindow*
        {
            for (int i = juce::Desktop::getInstance().getNumComponents(); --i >= 0;)
                if (auto* w = dynamic_cast<juce::ResizableWindow*> (juce::Desktop::getInstance().getComponent (i)))
                    if (w->getName() == "Comp Pro" && w->isVisible())
                        return w;

            return nullptr;
        };

        comp->setWindowProperty ("width", {});
        comp->setWindowProperty ("height", {});
        comp->showWindowExplicitly();

        juce::Timer::callAfterDelay (600, [comp, check, outDir, findWindow, next]
        {
            auto* w = findWindow();
            auto* content = w != nullptr ? w->getContentComponent() : nullptr;

            if (content == nullptr)
            {
                check (false, "La fenêtre de Comp Pro s'ouvre"_fr);
                next();
                return;
            }

            const auto first = content->getLocalBounds();
            const bool resizable = w->isResizable();
            const bool onTop = w->isAlwaysOnTop();
            const bool snap = saveSnapshot (*w, outDir.getChildFile ("capture-comp-pro-fenetre.png"));

            // Le contourner : un petit interrupteur, pas un gros bouton
            juce::Rectangle<int> bypassBounds;

            for (auto* c : content->getChildren())
                for (auto* cc : c->getChildren())
                    if (cc->getName() == "Contourner")
                        bypassBounds = cc->getBounds();

            // Trop petit : refusé (la taille mini reste lisible) ; plus grand : accepté et gardé
            w->setBoundsConstrained (w->getBounds().withSize (300, 200));
            const auto tooSmall = content->getLocalBounds();
            saveSnapshot (*w, outDir.getChildFile ("capture-comp-pro-mini.png"));
            w->setBoundsConstrained (w->getBounds().withSize (1150 + w->getWidth() - content->getWidth(),
                                                               760 + w->getHeight() - content->getHeight()));
            const auto bigger = content->getLocalBounds();
            const bool saved = (int) comp->getWindowProperty ("width") == bigger.getWidth()
                                && (int) comp->getWindowProperty ("height") == bigger.getHeight();

            comp->windowState->closeWindowExplicitly();

            juce::Timer::callAfterDelay (300, [comp, check, findWindow, next, first, resizable, onTop, snap, bypassBounds, tooSmall, bigger, saved]
            {
                comp->showWindowExplicitly();

                juce::Timer::callAfterDelay (600, [comp, check, findWindow, next, first, resizable, onTop, snap, bypassBounds, tooSmall, bigger, saved]
                {
                    auto* w2 = findWindow();
                    const auto again = w2 != nullptr && w2->getContentComponent() != nullptr ? w2->getContentComponent()->getLocalBounds()
                                                                                             : juce::Rectangle<int>();

                    // Petit écran (ex. Mac de test) : la fenêtre est réduite pour tenir dans l'écran, c'est voulu
                    juce::Rectangle<int> screen;

                    if (w2 != nullptr)
                        if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (w2->getScreenBounds()))
                            screen = display->userArea;

                    const int frameW = w2 != nullptr ? w2->getWidth() - again.getWidth() + 16 : 0;
                    const int frameH = w2 != nullptr ? w2->getHeight() - again.getHeight() + 40 : 0;
                    const bool fits = screen.isEmpty() || (1150 + frameW <= screen.getWidth() && 760 + frameH <= screen.getHeight());
                    const bool kept = fits ? (again.getWidth() == 1150 && again.getHeight() == 760)
                                           : (again.getWidth() >= 900 && again.getHeight() >= 600 && again.getWidth() <= 1150 && again.getHeight() <= 760);
                    comp->windowState->closeWindowExplicitly();

                    check (first.getWidth() >= 900 && first.getHeight() >= 600 && resizable && onTop && snap,
                           "Fenêtre réelle de Comp Pro : "_fr + juce::String (first.getWidth()) + " x " + juce::String (first.getHeight())
                             + " à l'ouverture (mini 900 x 600), agrandissable à la souris, épinglée devant ; capture-comp-pro-fenetre.png"_fr);
                    check (tooSmall.getWidth() >= 900 && tooSmall.getHeight() >= 600 && bigger.getWidth() == 1150 && bigger.getHeight() == 760 && saved,
                           "Redimensionner : 300 x 200 refusé (reste "_fr + juce::String (tooSmall.getWidth()) + " x " + juce::String (tooSmall.getHeight())
                             + "), 1150 x 760 accepté ("_fr + juce::String (bigger.getWidth()) + " x " + juce::String (bigger.getHeight()) + ") et gardé dans le projet"_fr);
                    check (kept, "Rouverte : Comp Pro garde sa taille ("_fr + juce::String (again.getWidth()) + " x " + juce::String (again.getHeight())
                                   + (fits ? juce::String (")") : ", réduite pour tenir dans l'écran "_fr + juce::String (screen.getWidth()) + " x "
                                                                    + juce::String (screen.getHeight()) + ")"));
                    check (! bypassBounds.isEmpty() && bypassBounds.getWidth() <= 120 && bypassBounds.getHeight() <= 30,
                           "Contourner est un petit interrupteur ("_fr + juce::String (bypassBounds.getWidth()) + " x " + juce::String (bypassBounds.getHeight()) + ")");
                    next();
                });
            });
        });
    });
}
