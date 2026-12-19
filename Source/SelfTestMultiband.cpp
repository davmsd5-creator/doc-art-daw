// =============================================================================
//  Tests automatiques de la phase 7 : la famille Multibande.
//  Le son de chaque effet mesuré hors moteur (somme des bandes à plat, compression et expansion par bande,
//  solo et bypass, sidechain par bande, ratio, avance, égaliseur dynamique, graves propres, Maxim multibande),
//  la stabilité, les réglages d'usine, les noms dans les inserts, et la vraie fenêtre de chacun
//  (bandes, courbe de l'écran comparée au son mesuré, échelle 150 % gardée, aucun texte coupé).
// =============================================================================

#include "SelfTestKit.h"
#include "Mixer.h"
#include "EditHelpers.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"
#include "Fx/FxRack.h"

using namespace SelfTestKit;

namespace MbTest
{
    constexpr double sr = 48000.0;

    /** Fait tourner le traitement d'un effet, bloc par bloc (avec un sidechain facultatif). */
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

        juce::AudioBuffer<float> run (const juce::AudioBuffer<float>& in, int block = 480, const juce::AudioBuffer<float>* side = nullptr)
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
                const float* sc[2] {};

                if (side != nullptr)
                {
                    sc[0] = side->getReadPointer (0, pos);
                    sc[1] = side->getReadPointer (juce::jmin (1, side->getNumChannels() - 1), pos);
                    ctx.sidechain = sc;
                    ctx.numSidechainChannels = 2;
                }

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

    /** Une somme de sinus (fréquence, amplitude), stéréo. */
    juce::AudioBuffer<float> tones (std::vector<std::pair<double, float>> list, double seconds)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));
        b.clear();

        for (auto& [hz, amp] : list)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr);
                b.addSample (0, i, v);
                b.addSample (1, i, v);
            }

        return b;
    }

    /** Un sinus fort entre t1 et t2, silence ailleurs. */
    juce::AudioBuffer<float> burst (double hz, double seconds, double t1, double t2, float amp)
    {
        juce::AudioBuffer<float> b (2, (int) (seconds * sr));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const float v = (t >= t1 && t < t2) ? amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr) : 0.0f;
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        return b;
    }

    /** Amplitude (dB) d'une fréquence entre t et t + w (Goertzel, fenêtre de Hann pour séparer les sons proches). */
    float toneDb (const juce::AudioBuffer<float>& b, double hz, double t, double w)
    {
        const int start = (int) (t * sr), len = juce::jmin ((int) (w * sr), b.getNumSamples() - start);
        const double k = juce::MathConstants<double>::twoPi * hz / sr, coeff = 2.0 * std::cos (k);
        double s1 = 0.0, s2 = 0.0;

        for (int i = 0; i < len; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (len - 1));
            const double s = b.getSample (0, start + i) * win + coeff * s1 - s2;
            s2 = s1;
            s1 = s;
        }

        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return Fx::gainToDb ((float) (4.0 * std::sqrt (juce::jmax (0.0, power)) / len));
    }

    juce::String n2 (float v)       { return juce::String (v, 2); }

    juce::Component* editorOf (te::Plugin::EditorComponent& ec)
    {
        return ec.getNumChildComponents() > 0 ? ec.getChildComponent (0) : nullptr;
    }

    /** Les 5 nouveaux effets de la famille Multibande. */
    std::vector<const Fx::Descriptor*> family()
    {
        return { &Fx::docC4Descriptor(), &Fx::docC6Descriptor(), &Fx::mbProDescriptor(), &Fx::dynEqDescriptor(), &Fx::mbSatDescriptor() };
    }

    /** Toutes les bandes au neutre (rien ne bouge) : Doc C4 / C6. */
    void neutralC (Runner& r, int bands)
    {
        for (int b = 0; b < bands; ++b)
            r.set ("b" + juce::String (b + 1) + "range", 0.0f);
    }
}

using namespace MbTest;

void SelfTestKit::addMultibandTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    //==============================================================================
    // m1) Le partage en bandes : sans traitement, la somme rend le son au même niveau à toutes les fréquences
    steps.push_back ([check, info] (std::function<void()> next)
    {
        info ("--- Phase 7 : famille Multibande ---");
        const double freqs[] = { 40.0, 100.0, 150.0, 300.0, 1000.0, 1200.0, 3000.0, 6000.0, 9000.0, 15000.0 };
        float worst = 0.0f;
        juce::StringArray tested;

        auto flatness = [&] (const Fx::Descriptor& d, std::function<void (Runner&)> setup)
        {
            for (double f : freqs)
            {
                Runner r (d);
                setup (r);
                const auto in = tones ({ { f, 0.25f } }, 0.6);
                const auto out = r.run (in);
                worst = juce::jmax (worst, std::abs (toneDb (out, f, 0.3, 0.25) - toneDb (in, f, 0.3, 0.25)));
            }

            tested.add (d.name);
        };

        flatness (Fx::docC4Descriptor(), [] (Runner& r) { neutralC (r, 4); });
        flatness (Fx::docC6Descriptor(), [] (Runner& r) { neutralC (r, 6); });

        for (int bands = 0; bands < 5; ++bands)
            flatness (Fx::mbProDescriptor(), [bands] (Runner& r)
            {
                r.set ("bands", (float) bands);

                for (int b = 1; b <= 6; ++b)
                    r.set ("b" + juce::String (b) + "range", 0.0f);
            });

        flatness (Fx::mbSatDescriptor(), [] (Runner& r)
        {
            for (int b = 1; b <= 4; ++b)
                r.set ("b" + juce::String (b) + "drive", 0.0f);
        });

        check (worst < 0.1f, "Partage en bandes (Linkwitz-Riley 4e ordre + passe-tout) : sans traitement, le niveau ne change pas, "
                             "écart le plus grand "_fr + n2 (worst) + " dB sur 10 fréquences de 40 Hz à 15 kHz (Doc C4, Doc C6, MB Pro 2 à 6 bandes, "
                             "Saturation multibande à 0)"_fr);
        next();
    });

    //==============================================================================
    // m2) Doc C4 : compression et expansion par bande, le reste intact ; solo et bypass
    steps.push_back ([check] (std::function<void()> next)
    {
        // Des sons au milieu des bandes (loin des séparations) : 50 Hz fort (bande 1), 3 kHz moyen (bande 3), 14 kHz faible (bande 4)
        const auto in = tones ({ { 50.0, 0.5f }, { 3000.0, 0.1f }, { 14000.0, 0.03f } }, 1.5);
        auto level = [&] (const juce::AudioBuffer<float>& b, double f) { return toneDb (b, f, 1.0, 0.4); };

        {
            Runner r (Fx::docC4Descriptor());
            neutralC (r, 4);
            r.set ("b1thr", -30).set ("b1range", -10).set ("b3thr", -40).set ("b3range", 6).set ("knee", 0);
            const auto out = r.run (in);
            const float low = level (out, 50.0) - level (in, 50.0), mid = level (out, 3000.0) - level (in, 3000.0), high = level (out, 14000.0) - level (in, 14000.0);
            check (low < -9.4f && low > -10.6f && mid > 5.4f && mid < 6.4f && std::abs (high) < 0.3f,
                   "Doc C4 : graves au-dessus du seuil baissés de "_fr + n2 (-low) + " dB (plage -10), bande 3 remontée de "_fr + n2 (mid)
                     + " dB (plage +6, expansion vers le haut), aigus intacts ("_fr + n2 (high) + " dB)");
        }

        {
            Runner r (Fx::docC4Descriptor());
            neutralC (r, 4);
            r.set ("b2solo", 1);
            const auto out = r.run (tones ({ { 60.0, 0.2f }, { 500.0, 0.2f }, { 3000.0, 0.2f }, { 12000.0, 0.2f } }, 1.0));
            const float kept = toneDb (out, 500.0, 0.5, 0.4) - Fx::gainToDb (0.2f);
            const float others = juce::jmax (toneDb (out, 60.0, 0.5, 0.4), toneDb (out, 3000.0, 0.5, 0.4), toneDb (out, 12000.0, 0.5, 0.4)) - Fx::gainToDb (0.2f);

            Runner byp (Fx::docC4Descriptor());
            neutralC (byp, 4);
            byp.set ("b1thr", -60).set ("b1range", -24).set ("b1gain", -12).set ("b1byp", 1);
            const auto outB = byp.run (in);
            const float bypassed = level (outB, 50.0) - level (in, 50.0);
            check (std::abs (kept) < 0.5f && others < -24.0f && std::abs (bypassed) < 0.2f,
                   "Doc C4 : solo de la bande 2 = 500 Hz entendu ("_fr + n2 (kept) + " dB), les autres à "_fr + n2 (others)
                     + " dB ; bande 1 en bypass = graves intacts malgré seuil, plage et gain ("_fr + n2 (bypassed) + " dB)");
        }

        next();
    });

    //==============================================================================
    // m3) Doc C6 : sidechain par bande (le sub d'une autre piste fait baisser le sub ; les autres bandes ne bougent pas)
    steps.push_back ([check] (std::function<void()> next)
    {
        const auto in = tones ({ { 50.0, 0.03f }, { 1500.0, 0.03f } }, 1.6);
        const auto side = burst (50.0, 1.6, 0.6, 1.2, 0.5f);
        Runner r (Fx::docC6Descriptor());
        neutralC (r, 6);
        r.set ("b1thr", -20).set ("b1range", -12).set ("b1sc", 1).set ("b1att", 2).set ("b1rel", 80).set ("b4thr", -20).set ("b4range", -12).set ("knee", 0);
        const auto out = r.run (in, 480, &side);
        const float before = toneDb (out, 50.0, 0.2, 0.3) - toneDb (in, 50.0, 0.2, 0.3);
        const float during = toneDb (out, 50.0, 0.8, 0.3) - toneDb (in, 50.0, 0.8, 0.3);
        const float mid = toneDb (out, 1500.0, 0.8, 0.3) - toneDb (in, 1500.0, 0.8, 0.3);

        Runner internal (Fx::docC6Descriptor());
        neutralC (internal, 6);
        internal.set ("b1thr", -20).set ("b1range", -12).set ("b1sc", 0).set ("knee", 0);
        const float internalDuring = toneDb (internal.run (in, 480, &side), 50.0, 0.8, 0.3) - toneDb (in, 50.0, 0.8, 0.3);

        check (std::abs (before) < 0.3f && during < -5.0f && std::abs (mid) < 0.3f && std::abs (internalDuring) < 0.3f && Fx::docC6Descriptor().sidechain,
               "Doc C6 : bande Sub en Sidechain, baissée de "_fr + n2 (-during) + " dB pendant le sub de l'autre piste (avant : " + n2 (before)
                 + " dB) ; bande Médium intacte ("_fr + n2 (mid) + " dB) ; en Interne la même bande ne bouge pas ("_fr + n2 (internalDuring) + " dB)");
        next();
    });

    //==============================================================================
    // m4) MB Pro : ratio par bande, expandeur, nombre de bandes, avance (lookahead) = latence annoncée
    steps.push_back ([check] (std::function<void()> next)
    {
        auto setFlat = [] (Runner& r)
        {
            for (int b = 1; b <= 6; ++b)
                r.set ("b" + juce::String (b) + "range", 0.0f);
        };

        // Pente au-dessus du seuil : ratio 4 sur la bande 2 (2 bandes, 1 kHz loin de la séparation à 120 Hz)
        auto outAt = [&] (float amp)
        {
            Runner r (Fx::mbProDescriptor());
            setFlat (r);
            r.set ("bands", 0).set ("b2thr", -40).set ("b2ratio", 4).set ("b2range", 36).set ("knee", 0);
            return toneDb (r.run (tones ({ { 1000.0, amp } }, 1.0)), 1000.0, 0.6, 0.3);
        };

        const float slope = (outAt (0.316f) - outAt (0.1f)) / 10.0f;

        // Expandeur sur la bande 2 (1 kHz) : un son faible est baissé, un son fort passe
        auto expanded = [&] (float amp)
        {
            Runner r (Fx::mbProDescriptor());
            setFlat (r);
            r.set ("bands", 0).set ("b2mode", 1).set ("b2thr", -30).set ("b2ratio", 2).set ("b2range", 20).set ("knee", 0);
            const auto in = tones ({ { 1000.0, amp } }, 1.0);
            return toneDb (r.run (in), 1000.0, 0.6, 0.3) - toneDb (in, 1000.0, 0.6, 0.3);
        };

        const float quiet = expanded (0.00316f), loud = expanded (0.316f);

        // Avance : 0, 2 et 5 ms annoncés comme latence
        int lat[3] {};

        for (int k = 0; k < 3; ++k)
        {
            Runner r (Fx::mbProDescriptor());
            r.set ("lookahead", (float) k);
            r.run (tones ({ { 1000.0, 0.1f } }, 0.1));
            lat[k] = r.latency;
        }

        check (std::abs (slope - 0.25f) < 0.05f && quiet < -17.0f && quiet > -21.0f && std::abs (loud) < 0.3f
                 && lat[0] == 0 && lat[1] == 96 && lat[2] == 240,
               "MB Pro : ratio 4 sur une bande, la sortie monte de "_fr + n2 (slope * 10.0f) + " dB pour +10 dB ; expandeur : son faible baissé de "_fr
                 + n2 (-quiet) + " dB (plage 20), son fort intact ("_fr + n2 (loud) + " dB) ; avance 0 / 2 / 5 ms = latence "
                 + juce::String (lat[0]) + " / " + juce::String (lat[1]) + " / " + juce::String (lat[2]) + " échantillons à 48 kHz"_fr);
        next();
    });

    //==============================================================================
    // m5) Égaliseur dynamique : ne travaille que quand sa fréquence dépasse
    steps.push_back ([check] (std::function<void()> next)
    {
        auto measure = [] (double hz, float amp, float range)
        {
            Runner r (Fx::dynEqDescriptor());

            for (int b = 1; b <= 4; ++b)
                r.set ("b" + juce::String (b) + "byp", b == 2 ? 0.0f : 1.0f);

            r.set ("b2type", 0).set ("b2freq", 1000).set ("b2q", 2).set ("b2thr", -30).set ("b2range", range);
            const auto in = tones ({ { hz, amp } }, 1.0);
            return toneDb (r.run (in), hz, 0.6, 0.3) - toneDb (in, hz, 0.6, 0.3);
        };

        const float loudCut = measure (1000.0, 0.316f, -9.0f), quietCut = measure (1000.0, 0.003f, -9.0f), other = measure (6000.0, 0.316f, -9.0f);
        const float boost = measure (1000.0, 0.316f, 6.0f);
        check (loudCut < -7.5f && loudCut > -9.5f && std::abs (quietCut) < 0.3f && std::abs (other) < 0.5f && boost > 5.0f && boost < 6.5f,
               "Égaliseur dynamique : 1 kHz fort baissé de "_fr + n2 (-loudCut) + " dB (plage -9), 1 kHz faible intact (" + n2 (quietCut)
                 + " dB), 6 kHz fort intact (" + n2 (other) + " dB) ; plage +6 : 1 kHz fort monté de "_fr + n2 (boost) + " dB");
        next();
    });

    //==============================================================================
    // m6) Saturation multibande : graves propres, chaleur dans les médiums
    steps.push_back ([check] (std::function<void()> next)
    {
        auto harmonic = [] (double hz, int band, float clean)
        {
            Runner r (Fx::mbSatDescriptor());

            for (int b = 1; b <= 4; ++b)
                r.set ("b" + juce::String (b) + "drive", b == band ? 24.0f : 0.0f);

            r.set ("type", 2).set ("clean", clean);
            const auto out = r.run (tones ({ { hz, 0.5f } }, 1.0));
            return toneDb (out, hz * 3.0, 0.5, 0.4) - toneDb (out, hz, 0.5, 0.4);
        };

        const float bassClean = harmonic (50.0, 1, 120.0f), bassDirty = harmonic (50.0, 1, 20.0f), mids = harmonic (1000.0, 2, 120.0f);
        check (bassClean < -45.0f && bassDirty > -30.0f && mids > -30.0f,
               "Saturation multibande : 50 Hz sous GRAVES PROPRES (120 Hz), 3e harmonique à "_fr + n2 (bassClean) + " dB ; sans (20 Hz) : "
                 + n2 (bassDirty) + " dB ; 1 kHz dans la bande 2 : chaleur à "_fr + n2 (mids) + " dB");
        next();
    });

    //==============================================================================
    // m7) Maxim : le mode multibande ajouté ; Large = comme avant
    steps.push_back ([check] (std::function<void()> next)
    {
        // Un son aigu continu + des coups de grave forts : en Large, le grave fait baisser l'aigu (pompage)
        juce::AudioBuffer<float> in (2, (int) (2.0 * sr));

        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const bool kick = std::fmod (t, 0.5) < 0.25;
            const float v = 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 8000.0 * t)
                          + (kick ? 0.6f * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * t) : 0.0f);
            in.setSample (0, i, v);
            in.setSample (1, i, v);
        }

        auto pumping = [&] (float bands)
        {
            Runner r (Fx::maximDescriptor());
            r.set ("gain", 12).set ("ceiling", -1).set ("bands", bands);
            const auto out = r.run (in);
            const int lat = r.latency;
            auto at = [&] (double t) { return toneDb (out, 8000.0, t + lat / sr, 0.1); };
            return at (1.6) - at (1.85);     // aigu pendant le coup - aigu entre les coups
        };

        const float large = pumping (0), multi = pumping (3);
        const auto& spec = Fx::maximDescriptor().params[(size_t) Fx::maximDescriptor().indexOf ("bands")];
        check (multi > large + 3.0f && spec.def == 0.0f && Fx::maximDescriptor().indexOf ("transients") == 4,
               "Maxim multibande : l'aigu baisse de "_fr + n2 (-large) + " dB sous les coups de grave en Large, de " + n2 (-multi)
                 + " dB en 4 bandes ; BANDES vaut Large par défaut (anciens projets = même son, anciens réglages à leur place)"_fr);
        next();
    });

    //==============================================================================
    // m8) Stabilité : 30 réglages au hasard par effet, sur bruit plein niveau, clic, silence
    steps.push_back ([check] (std::function<void()> next)
    {
        juce::Random random (77);
        juce::AudioBuffer<float> torture (2, (int) (0.6 * sr));
        juce::AudioBuffer<float> side (2, (int) (0.6 * sr));

        for (int i = 0; i < torture.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
            {
                torture.setSample (c, i, i < (int) (0.2 * sr) ? random.nextFloat() * 2.0f - 1.0f : (i == (int) (0.3 * sr) ? 1.0f : 0.0f));
                side.setSample (c, i, random.nextFloat() * 2.0f - 1.0f);
            }

        juce::StringArray problems;
        int sets = 0;
        auto list = family();
        list.push_back (&Fx::maximDescriptor());

        for (auto* d : list)
            for (int k = 0; k < 30; ++k)
            {
                Runner r (*d);

                for (size_t i = 0; i < d->params.size(); ++i)
                    r.p[i] = d->params[i].getRange().convertFrom0to1 (random.nextFloat());

                // Les gains au neutre (un gain de +18 dB sur bruit plein niveau dépasse, c'est voulu)
                for (size_t i = 0; i < d->params.size(); ++i)
                    if (d->params[i].id.endsWith ("gain") && d != &Fx::maximDescriptor())
                        r.p[i] = 0.0f;

                if (d == &Fx::dynEqDescriptor())
                    r.set ("mix", 100);

                const auto out = r.run (torture, 128 + 64 * (k % 4), d->sidechain ? &side : nullptr);
                ++sets;
                const float m = juce::jmax (out.getMagnitude (0, 0, out.getNumSamples()), out.getMagnitude (1, 0, out.getNumSamples()));

                if (! std::isfinite (m) || m > 16.0f)
                    problems.addIfNotAlreadyThere (d->name + " (" + juce::String (Fx::gainToDb (m), 1) + " dB)");
            }

        check (problems.isEmpty(), "Stabilité : "_fr + juce::String (sets) + " réglages au hasard (5 effets + Maxim multibande) sur bruit plein niveau, "
                                     "clic et silence : sortie toujours finie et sous +24 dBFS"_fr
                                     + (problems.isEmpty() ? juce::String() : " ; instables : " + problems.joinIntoString (", ")));
        next();
    });

    //==============================================================================
    // m9) Réglages d'usine, menu des effets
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

            if (d->indexOf ("theme") < 0 || ! d->scalable || d->createEditor == nullptr || d->category != "Multibande")
                problems.add (d->name + " : fenêtre commune ou catégorie absente"_fr);

            total += count;
        }

        check (problems.isEmpty(), "Réglages d'usine : "_fr + juce::String (total) + " pour les 5 effets, en anglais, rangés par catégories, "
                                     "fenêtre commune pour tous"_fr + (problems.isEmpty() ? juce::String() : " ; problèmes : "_fr + problems.joinIntoString (" ; ")));

        juce::StringArray inMenu;
        bool maximDyn = false;

        for (auto& fx : EditHelpers::getBuiltInEffects())
        {
            for (auto* d : family())
                if (fx.xmlType == d->xmlType && fx.category == "Multibande")
                    inMenu.add (d->name);

            maximDyn = maximDyn || (fx.xmlType == "docartMaxim" && fx.category == "Dynamique");
        }

        check (inMenu.size() == 5 && maximDyn && EditHelpers::getEffectCategories().contains ("Multibande"),
               "Menu des effets, catégorie Multibande : "_fr + juce::String (inMenu.size()) + " effets (" + inMenu.joinIntoString (", ")
                 + ") ; Maxim reste dans Dynamique");
        next();
    });

    //==============================================================================
    // m10) Chaque effet dans une vraie piste : nom seul, fenêtre commune (bandes, solo, bypass, A/B, thème), courbe de
    //      l'écran = son mesuré, aucun texte coupé sur aucune bande, la vraie fenêtre à 150 % gardée
    struct WinState
    {
        size_t index = 0;
        juce::StringArray names, sizes, problems, curves;
    };

    auto ws = std::make_shared<WinState>();
    auto testOnePtr = std::make_shared<std::function<void (std::function<void()>)>>();

    *testOnePtr = [sp, check, outDir, ws, testOnePtr] (std::function<void()> next)
    {
        const auto list = family();

        if (ws->index >= list.size() || sp == nullptr || sp->getEdit() == nullptr)
        {
            check (ws->problems.isEmpty() && ws->names.size() == 5,
                   "Inserts : le nom seul, sans parenthèses ("_fr + ws->names.joinIntoString (", ") + ")"
                     + (ws->problems.isEmpty() ? juce::String() : " ; problèmes : "_fr + ws->problems.joinIntoString (" ; ")));
            check (ws->problems.isEmpty() && ws->curves.size() == 5,
                   "Courbe de l'écran = son mesuré (écart le plus grand par effet) : "_fr + ws->curves.joinIntoString (", "));
            check (ws->problems.isEmpty() && ws->sizes.size() == 5,
                   "Vraies fenêtres des 5 effets : chaque bande choisie tour à tour sans texte coupé ni superposé, solo et bypass "
                   "de bande, A/B, réglages < >, thème 3, contourner rond, 150 % gardé à la réouverture : "_fr + ws->sizes.joinIntoString (", "));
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

        // Des réglages qui changent la courbe au repos (gains des bandes, ou plages de l'égaliseur)
        std::vector<std::pair<juce::String, float>> curveSettings;

        if (d == &Fx::dynEqDescriptor())
            curveSettings = { { "b1range", -6 }, { "b2range", 4 }, { "b3range", -8 }, { "b4range", 5 }, { "b1thr", -60 }, { "b2thr", -60 }, { "b3thr", -60 }, { "b4thr", -60 } };
        else if (d == &Fx::mbSatDescriptor())
            curveSettings = { { "b1gain", 5 }, { "b2gain", -6 }, { "b3gain", 3 }, { "b4gain", -4 }, { "b1drive", 0 }, { "b2drive", 0 }, { "b3drive", 0 }, { "b4drive", 0 } };
        else
            for (int b = 0; b < 6; ++b)
                if (d->indexOf ("b" + juce::String (b + 1) + "gain") >= 0)
                {
                    curveSettings.push_back ({ "b" + juce::String (b + 1) + "gain", (b % 2 == 0 ? 6.0f : -5.0f) });
                    curveSettings.push_back ({ "b" + juce::String (b + 1) + "range", 0.0f });
                }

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
                const bool painted = editorAction (*ed, "paint");

                // MB Pro : 6 bandes pour tout voir
                if (d == &Fx::mbProDescriptor())
                    native->setValue ("bands", 4.0f);

                // Chaque bande choisie tour à tour : aucun texte coupé ni superposé
                const int active = juce::jmax (1, editorState (*ed, "activeBands").getIntValue());
                int overlaps = 0;
                juce::String detail;

                for (int b = 0; b < active; ++b)
                {
                    editorAction (*ed, "band:" + juce::String (b));
                    const int o = editorState (*ed, "overlaps").getIntValue();

                    if (o > 0)
                        detail << "bande " << (b + 1) << " [" << editorState (*ed, "overlapsDetail") << "] ";

                    overlaps += o;
                }

                // Solo et bypass de la bande 2 (geste direct ou touche), puis retour
                editorAction (*ed, "band:1");
                const bool bandOk = editorState (*ed, "band") == "1";
                editorAction (*ed, "solo");
                const bool soloOn = native->getValue ("b2solo") > 0.5f;
                ed->keyPressed (juce::KeyPress ('s', {}, 's'));
                editorAction (*ed, "bypassBand");
                const bool bypOn = native->getValue ("b2byp") > 0.5f;
                ed->keyPressed (juce::KeyPress ('x', {}, 'x'));
                const bool restored = native->getValue ("b2solo") < 0.5f && native->getValue ("b2byp") < 0.5f;
                ed->keyPressed (juce::KeyPress (']', {}, ']'));
                const bool nextBand = editorState (*ed, "band") == "2";

                const bool bypassBefore = native->isEnabled();
                ed->keyPressed (juce::KeyPress ('b', {}, 'b'));
                const bool bypassAfter = native->isEnabled();
                ed->keyPressed (juce::KeyPress ('b', {}, 'b'));

                if (slotA == slotB || preset1.isEmpty() || ! theme.startsWith ("3") || overlaps != 0 || ! painted || bypassBefore == bypassAfter
                     || ! bandOk || ! soloOn || ! bypOn || ! restored || ! nextBand)
                    ws->problems.add (d->name + " : A/B " + slotA + "/" + slotB + ", réglage « "_fr + preset1 + " », thème « "_fr + theme
                                      + " », "_fr + juce::String (overlaps) + " texte(s) coupé(s) "_fr + detail + ", bande " + (bandOk ? "ok" : "non")
                                      + ", solo " + (soloOn ? "oui" : "non") + ", bypass " + (bypOn ? "oui" : "non") + ", retour " + (restored ? "oui" : "non")
                                      + ", ] " + (nextBand ? "oui" : "non") + ", contourner " + (bypassBefore != bypassAfter ? "oui" : "non"));

                // La courbe de l'écran (au repos) comparée au son mesuré
                for (auto& [id, v] : curveSettings)
                    native->setValue (id, v);

                Runner r (*d);

                for (size_t i = 0; i < d->params.size(); ++i)
                    r.p[i] = native->getValue (d->params[i].id);

                float worst = 0.0f;

                for (double f : { 60.0, 250.0, 700.0, 2000.0, 4000.0, 10000.0 })
                {
                    const auto in = tones ({ { f, 0.316f } }, 0.6);
                    const float measured = toneDb (r.run (in), f, 0.3, 0.25) - toneDb (in, f, 0.3, 0.25);
                    const float drawn = editorState (*ed, "response:" + juce::String (f)).getFloatValue();
                    worst = juce::jmax (worst, std::abs (measured - drawn));
                }

                ws->curves.add (d->name + " " + n2 (worst) + " dB");

                if (worst > 0.5f)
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

            if (ed != nullptr)
                Fx::Rack::editorAction (*ed, "zoom:150");

            const auto zoomed = content->getLocalBounds();
            const double savedScale = (double) native->getWindowProperty ("scale");
            saveSnapshot (*w, outDir.getChildFile ("capture-mb-" + type.fromFirstOccurrenceOf ("docart", false, false).toLowerCase() + ".png"));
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
