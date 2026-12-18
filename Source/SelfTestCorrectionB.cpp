// =============================================================================
//  Test automatique de la correction B (après le test Mac de la correction A)
//  1. Les menus : Fichier, Édition, Projet, Audio, Média, Transport, Studio, Espaces de travail, Fenêtre, Aide ;
//     chaque article lance une vraie commande ; le menu Audio fait vraiment les fondus et le volume.
//  2. Les formes d'onde : centrées, à leur amplitude réelle, vraies valeurs au zoom très fort, zoom vertical
//     indépendant du zoom horizontal, bleues par défaut, couleur au choix ; noms des effets sans « DOC ART ».
//  3. L'export : MP3 (lisible, à la bonne hauteur et à la bonne durée), départ des pistes séparées (début du
//     morceau, début de chaque piste, sélection de temps), mix entier ou seulement la boucle, fenêtre « Exporter ».
//  4. Accorder : la note s'entend bouger pendant qu'on la glisse (avant d'appliquer), comparaison à l'origine,
//     transport dans la fenêtre.
// =============================================================================

#include "SelfTestKit.h"
#include "Export.h"
#include "Tuning.h"
#include "Waveform.h"
#include "Tracks.h"
#include "Mixer.h"
#include "ClipEdit.h"
#include "Master.h"
#include "VoiceChain.h"
#include "PitchCorrect.h"
#include "Denoise.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace
{
    struct BState
    {
        te::EditItemID a, b, voiceTrack, voiceClip;
        std::unique_ptr<Export::Job> job;
        Export::Result result;
        bool done = false;
        juce::File ramp;
    };

    struct FileInfo
    {
        bool ok = false;
        double sampleRate = 0.0, seconds = 0.0;
        int channels = 0;
        juce::String format;
    };

    FileInfo readInfo (const juce::File& f)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        FileInfo w;

        if (std::unique_ptr<juce::AudioFormatReader> r { fm.createReaderFor (f) })
        {
            w.ok = r->lengthInSamples > 0;
            w.sampleRate = r->sampleRate;
            w.seconds = (double) r->lengthInSamples / r->sampleRate;
            w.channels = (int) r->numChannels;
            w.format = r->getFormatName();
        }

        return w;
    }

    /** L'amplitude crête d'un fichier entre deux instants (tous formats, MP3 compris). */
    float peakOf (const juce::File& f, double t1, double t2)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));

        if (r == nullptr)
            return -1.0f;

        const auto s1 = (juce::int64) (t1 * r->sampleRate);
        const int n = (int) juce::jmin ((juce::int64) ((t2 - t1) * r->sampleRate), r->lengthInSamples - s1);

        if (n <= 0)
            return 0.0f;

        juce::AudioBuffer<float> b ((int) r->numChannels, n);
        r->read (&b, 0, n, s1, true, true);
        return b.getMagnitude (0, n);
    }

    double bufferFrequency (const juce::AudioBuffer<float>& b, double sr, double t1, double t2);

    /** La fréquence d'un son dans un fichier (tous formats, MP3 compris). */
    double fileFrequency (const juce::File& f, double t1, double t2)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));

        if (r == nullptr)
            return 0.0;

        juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        return bufferFrequency (b, r->sampleRate, t1, t2);
    }

    /** La fréquence d'un son dans un tampon (passages par zéro), entre deux instants. */
    double bufferFrequency (const juce::AudioBuffer<float>& b, double sr, double t1, double t2)
    {
        const int s1 = juce::jlimit (0, b.getNumSamples(), (int) (t1 * sr));
        const int s2 = juce::jlimit (s1, b.getNumSamples(), (int) (t2 * sr));
        auto* d = b.getReadPointer (0);
        int crossings = 0;
        double first = -1.0, last = -1.0;

        for (int i = s1 + 1; i < s2; ++i)
        {
            if (d[i - 1] < 0.0f && d[i] >= 0.0f)
            {
                const double at = (double) (i - 1) + (double) (-d[i - 1]) / (double) (d[i] - d[i - 1]);

                if (first < 0.0)
                    first = at;

                last = at;
                ++crossings;
            }
        }

        return crossings >= 2 && last > first ? (double) (crossings - 1) / ((last - first) / sr) : 0.0;
    }

    /** Une « voix » : un son riche (3 harmoniques) par note, avec des fondus de 10 ms. */
    bool writeVoice (const juce::File& f, const std::vector<std::pair<double, double>>& notes)
    {
        constexpr double sr = 44100.0;
        int total = 0;

        for (auto& n : notes)
            total += (int) (n.second * sr);

        juce::AudioBuffer<float> b (1, total);
        b.clear();
        int pos = 0;

        for (auto& [freq, seconds] : notes)
        {
            const int n = (int) (seconds * sr);
            const int fade = (int) (0.01 * sr);
            double phase = 0.0;

            if (freq > 0.0)
                for (int i = 0; i < n; ++i)
                {
                    phase += juce::MathConstants<double>::twoPi * freq / sr;
                    const float env = juce::jmin (1.0f, (float) juce::jmin (i, n - 1 - i) / (float) fade);
                    b.setSample (0, pos + i, 0.5f * env * (float) (std::sin (phase) + 0.3 * std::sin (2.0 * phase) + 0.15 * std::sin (3.0 * phase)) / 1.15f);
                }

            pos += n;
        }

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, total);
    }

    /** Un son de 100 Hz dont le volume monte de 0 à 1 en 2 s (pour voir la vraie forme d'une onde). */
    bool writeRamp (const juce::File& f)
    {
        constexpr double sr = 44100.0;
        const int n = (int) (2.0 * sr);
        juce::AudioBuffer<float> b (1, n);

        for (int i = 0; i < n; ++i)
            b.setSample (0, i, (float) ((double) i / n * std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / sr)));

        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24));
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, n);
    }

    juce::String num (double v, int digits = 3)     { return juce::String (v, digits); }
}

void SelfTestKit::addCorrectionBTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<BState>();
    auto exportDir = outDir.getChildFile ("exports-correction-b");
    exportDir.deleteRecursively();

    auto find = [sp] (te::EditItemID id) { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), id) : nullptr; };

    //==============================================================================
    // B1) Les menus
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        auto names = sp->getMenuBarNames();
        check (names.joinIntoString ("|") == "Fichier|Édition|Projet|Audio|Média|Transport|Studio|Espaces de travail|Fenêtre|Aide"_fr,
               "Menus : "_fr + names.joinIntoString (", "));

        // Chaque article lance une vraie commande (ou une vraie action) : aucun article fictif
        auto& cm = sp->getCommandManager();
        int items = 0, unknown = 0, empty = 0;

        for (int i = 0; i < names.size(); ++i)
        {
            auto menu = sp->getMenuForIndex (i, names[i]);
            int inMenu = 0;

            for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
            {
                auto& item = it.getItem();

                if (item.isSeparator || item.isSectionHeader || item.subMenu != nullptr)
                    continue;

                ++items;
                ++inMenu;

                if (item.commandManager != nullptr ? cm.getCommandForID (item.itemID) == nullptr : (item.action == nullptr && item.itemID == 0))
                    ++unknown;
            }

            empty += inMenu == 0 ? 1 : 0;
        }

        check (items > 60 && unknown == 0 && empty == 0,
               "Menus : "_fr + juce::String (items) + " articles, tous reliés à une vraie commande ("_fr + juce::String (unknown)
                 + " sans commande, " + juce::String (empty) + " menu vide)");

        // Le menu Audio : les vraies fonctions sur les clips
        auto audio = sp->getMenuForIndex (3, "Audio");
        juce::Array<int> ids;
        juce::StringArray subs;

        for (juce::PopupMenu::MenuItemIterator it (audio, false); it.next();)
        {
            if (it.getItem().subMenu != nullptr)
                subs.add (it.getItem().text);
            else if (it.getItem().commandManager != nullptr)
                ids.add (it.getItem().itemID);
        }

        check (ids.contains (CommandIDs::cutSilences) && ids.contains (CommandIDs::splitAtPlayhead) && ids.contains (CommandIDs::tuneClip)
                 && ids.contains (CommandIDs::alignClips) && ids.contains (CommandIDs::reduceBreaths) && ids.contains (CommandIDs::normaliseClips)
                 && subs.contains ("Fondu d'entrée"_fr) && subs.contains ("Fondu de sortie") && subs.contains ("Volume du clip"),
               "Menu Audio : silences, scinder, accorder, aligner, respirations, normaliser, et les sous-menus "_fr + subs.joinIntoString (", "));
        next();
    });

    // B1b) Le menu Audio fait vraiment le fondu et le volume du clip choisi, en une action à annuler
    steps.push_back ([sp, st, check, find] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto tone = folder.getChildFile ("Correction B 440.wav");
        writeTone (tone, 440.0, 3.0, 0.5f);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "B Menus";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        auto t = created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created[0]);
        te::Clip* c = nullptr;

        if (t != nullptr)
            if (auto wc = EditHelpers::insertAudioFile (*t, tone, 0_tp))
            {
                Lanes::placeNewClip (*t, *wc);
                c = wc.get();
            }

        if (c == nullptr)
        {
            check (false, "Menu Audio : le clip du test se pose"_fr);
            next();
            return;
        }

        st->a = t->itemID;
        const auto clipID = c->itemID;
        edit.getUndoManager().beginNewTransaction();
        sp->getSelectionManager().selectOnly (c);

        auto runSub = [sp] (const juce::String& subName, const juce::String& itemText)
        {
            auto audio = sp->getMenuForIndex (3, "Audio");

            for (juce::PopupMenu::MenuItemIterator it (audio, false); it.next();)
                if (it.getItem().text == subName && it.getItem().subMenu != nullptr)
                    for (juce::PopupMenu::MenuItemIterator sub (*it.getItem().subMenu, false); sub.next();)
                        if (sub.getItem().text.startsWith (itemText) && sub.getItem().action != nullptr && sub.getItem().isEnabled)
                        {
                            sub.getItem().action();
                            return true;
                        }

            return false;
        };

        auto* wc = dynamic_cast<te::WaveAudioClip*> (c);
        const bool fadeRan = runSub ("Fondu d'entrée"_fr, "50 ms");
        const double fadeIn = wc != nullptr ? wc->getFadeIn().inSeconds() : 0.0;
        const bool gainRan = runSub ("Volume du clip", ClipEdit::formatGain (-6.0f));
        const double gain = wc != nullptr ? wc->getGainDB() : 0.0;

        check (fadeRan && std::abs (fadeIn - 0.05) < 0.002 && gainRan && std::abs (gain + 6.0) < 0.01,
               "Menu Audio > Fondu d'entrée > 50 ms : fondu de "_fr + num (fadeIn * 1000.0, 0) + " ms ; Volume du clip > -6 dB : "_fr + num (gain, 1) + " dB");

        edit.getUndoManager().undo();
        wc = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, clipID));
        const double gainAfterUndo = wc != nullptr ? wc->getGainDB() : 99.0;
        const double fadeAfterFirstUndo = wc != nullptr ? wc->getFadeIn().inSeconds() : 0.0;
        edit.getUndoManager().undo();
        wc = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, clipID));
        check (std::abs (gainAfterUndo) < 0.01 && std::abs (fadeAfterFirstUndo - 0.05) < 0.002 && wc != nullptr && wc->getFadeIn().inSeconds() < 0.001,
               "Cmd+Z : le volume puis le fondu reviennent, une action chacun"_fr);

        // Sans clip choisi, les sous-menus du menu Audio sont grisés (pas de bouton qui ne fait rien)
        sp->getSelectionManager().deselectAll();
        auto audio = sp->getMenuForIndex (3, "Audio");
        bool disabled = true;

        for (juce::PopupMenu::MenuItemIterator it (audio, false); it.next();)
            if (it.getItem().subMenu != nullptr)
                disabled = disabled && ! it.getItem().isEnabled;

        check (disabled, "Menu Audio sans clip choisi : fondus et volume grisés"_fr);
        juce::ignoreUnused (find);
        next();
    });

    // B1c) Espaces de travail : Montage (pistes en grand) et Mixage (avec la console)
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        auto runItem = [sp] (const juce::String& start)
        {
            auto menu = sp->getMenuForIndex (7, "Espaces de travail");

            for (juce::PopupMenu::MenuItemIterator it (menu, false); it.next();)
                if (it.getItem().text.startsWith (start) && it.getItem().action != nullptr)
                {
                    it.getItem().action();
                    return true;
                }

            return false;
        };

        const bool before = sp->isMixerShown();
        const bool mix = runItem ("Mixage") && sp->isMixerShown();
        const bool montage = runItem ("Montage") && ! sp->isMixerShown();
        if (sp->isMixerShown() != before)
            sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

        check (mix && montage, "Espaces de travail : « Mixage » montre la console, « Montage » la cache"_fr);
        next();
    });

    //==============================================================================
    // B2) Les formes d'onde : centrées, amplitude réelle, vraies valeurs au zoom très fort
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        st->ramp = sp->getSessionFile().getParentDirectory().getChildFile ("Correction B rampe.wav");
        writeRamp (st->ramp);
        auto& cache = Waveform::Cache::get();
        const bool ready = cache.waitUntilReady (st->ramp, 10000);

        Waveform::Request r;
        r.file = st->ramp;
        r.sourceStart = 0.0;
        r.sourceEnd = 2.0;
        r.colour = Waveform::defaultColour();
        auto cols = Waveform::columns (r, 200);

        auto at = [&cols] (int i) { return i < (int) cols.size() ? cols[(size_t) i] : Waveform::Peaks::MinMax(); };
        const auto q1 = at (50), q3 = at (150), last = at (198);
        check (ready && cols.size() == 200 && std::abs (q1.max - 0.25f) < 0.03f && std::abs (q3.max - 0.75f) < 0.03f
                 && std::abs (q1.min + q1.max) < 0.02f && std::abs (q3.min + q3.max) < 0.02f && last.max > 0.95f,
               "Forme d'onde : centrée et à son amplitude réelle (son qui monte de 0 à 1) : à 0,5 s "_fr + num (q1.min) + " / " + num (q1.max)
                 + ", à 1,5 s "_fr + num (q3.min) + " / " + num (q3.max) + ", à la fin "_fr + num (last.max));

        // Le volume du clip et le zoom vertical
        r.gain = 0.5f;
        const auto half = Waveform::columns (r, 200);
        r.gain = 1.0f;
        r.verticalZoom = 2.0f;
        const auto zoomed = Waveform::columns (r, 200);
        r.verticalZoom = 1.0f;
        check (half.size() == 200 && zoomed.size() == 200 && std::abs (half[50].max - 0.125f) < 0.02f && std::abs (zoomed[50].max - 0.5f) < 0.04f,
               "Volume du clip -6 dB : "_fr + num (half.empty() ? 0.0 : half[50].max) + " (0,125 attendu) ; zoom vertical x2 : "
                 + num (zoomed.empty() ? 0.0 : zoomed[50].max) + " (0,5 attendu)");

        // Zoom très fort : 10 ms sur 400 pixels, les vrais échantillons (une vraie sinusoïde, pas des blocs)
        r.sourceStart = 1.5;
        r.sourceEnd = 1.51;
        const auto deep = Waveform::columns (r, 441);
        double worst = 0.0;

        for (int i = 0; i < (int) deep.size(); ++i)
        {
            const double t = 1.5 + (double) i / 44100.0;
            const double expected = t / 2.0 * std::sin (juce::MathConstants<double>::twoPi * 100.0 * t);
            worst = juce::jmax (worst, std::abs ((double) deep[(size_t) i].max - expected));
        }

        check (deep.size() == 441 && worst < 0.01,
               "Zoom très fort (1 pixel par échantillon) : la vraie courbe, écart maximal "_fr + num (worst, 4));

        // Le dessin : bleu par défaut, centré, la hauteur suit le son (pas de bloc rectangulaire)
        juce::Image img (juce::Image::ARGB, 400, 100, true);
        {
            juce::Graphics g (img);
            r.sourceStart = 0.0;
            r.sourceEnd = 2.0;
            Waveform::draw (g, { 0.0f, 0.0f, 400.0f, 100.0f }, r);
        }

        // Sur 10 pixels (une période de 100 Hz en couvre 2) : le haut et le bas de la forme
        auto columnHeight = [&img] (int x, int& top, int& bottom)
        {
            top = -1;
            bottom = -1;

            for (int px = x - 5; px < x + 5; ++px)
                for (int y = 0; y < img.getHeight(); ++y)
                    if (img.getPixelAt (px, y).getAlpha() > 128)
                    {
                        top = top < 0 ? y : juce::jmin (top, y);
                        bottom = juce::jmax (bottom, y);
                    }

            return top < 0 ? 0 : bottom - top + 1;
        };

        {
            auto png = sp->getSessionFile().getParentDirectory().getChildFile ("correction-b-dessin.png");
            png.deleteFile();
            juce::FileOutputStream fos (png);
            juce::PNGImageFormat().writeImageToStream (img, fos);
        }

        int t1 = 0, b1 = 0, t2 = 0, b2 = 0;
        const int h1 = columnHeight (100, t1, b1), h2 = columnHeight (300, t2, b2);
        const auto mid = img.getPixelAt (300, 50);
        check (h1 > 15 && h1 < 35 && h2 > 65 && h2 < 85 && std::abs ((t2 + b2) / 2 - 50) <= 2
                 && mid.getBlue() > mid.getRed() + 60 && Waveform::defaultColour() == juce::Colour (0xff4f9dff),
               "Dessin : bleu, centré, hauteur réelle : "_fr + juce::String (h1) + " px au quart, " + juce::String (h2)
                 + " px aux trois quarts (sur 100)");
        saveSnapshot (*sp, sp->getSessionFile().getParentDirectory().getChildFile ("correction-b-formes.png"));
        next();
    });

    // B2b) Zoom vertical indépendant du zoom horizontal, couleur au choix (et Cmd+Z), noms des effets
    steps.push_back ([sp, st, check, find] (std::function<void()> next)
    {
        auto* av = sp->getArrangeView();
        auto t = find (st->a);

        if (av == nullptr || t == nullptr)
        {
            check (false, "Zoom vertical : la vue des pistes est là"_fr);
            next();
            return;
        }

        auto& vs = av->getViewState();
        const double pps = vs.pixelsPerSecond;
        const float oldWave = vs.waveZoom;
        sp->getCommandManager().invokeDirectly (CommandIDs::waveZoomIn, false);
        sp->getCommandManager().invokeDirectly (CommandIDs::waveZoomIn, false);
        const float zoomedIn = vs.waveZoom;
        const double ppsAfter = vs.pixelsPerSecond;
        vs.zoom (2.0, 0.0f);
        const float waveAfterHorizontal = vs.waveZoom;
        sp->getCommandManager().invokeDirectly (CommandIDs::waveZoomReset, false);
        check (std::abs (zoomedIn - 2.0f) < 0.01f && std::abs (ppsAfter - pps) < 1e-9 && std::abs (waveAfterHorizontal - zoomedIn) < 1e-6
                 && std::abs (vs.waveZoom - 1.0f) < 1e-6,
               "Zoom vertical (Maj+Alt+flèche haut, deux fois) : x"_fr + num (zoomedIn, 2) + " sans changer le zoom horizontal ; "
                 "le zoom horizontal ne change pas le zoom vertical ; remis à x1"_fr);
        vs.zoom (0.5, 0.0f);
        vs.setWaveZoom (oldWave);

        // La couleur des formes d'onde : bleu par défaut, puis au choix, annulable
        auto& edit = *sp->getEdit();
        const bool blue = EditHelpers::getWaveColour (*t) == Waveform::defaultColour();
        edit.getUndoManager().beginNewTransaction();
        EditHelpers::setWaveColour (*t, juce::Colours::orange.toString());
        const bool orange = EditHelpers::getWaveColour (*t) == juce::Colours::orange;
        edit.getUndoManager().undo();
        check (blue && orange && EditHelpers::getWaveColour (*t) == Waveform::defaultColour(),
               "Couleur des formes d'onde : bleue par défaut, orange au choix, Cmd+Z la remet en bleu"_fr);

        // Les noms des effets, sans « DOC ART »
        juce::StringArray names, withDocArt;

        for (auto type : { MasterPlugin::xmlTypeName, VoiceChainPlugin::xmlTypeName, PitchCorrectPlugin::xmlTypeName, DenoisePlugin::xmlTypeName,
                           FxEqPlugin::xmlTypeName, FxCompPlugin::xmlTypeName, FxGatePlugin::xmlTypeName, FxDeEsserPlugin::xmlTypeName,
                           FxTransientPlugin::xmlTypeName, FxLimiterPlugin::xmlTypeName, FxReverbPlugin::xmlTypeName, FxDelayPlugin::xmlTypeName,
                           FxSaturationPlugin::xmlTypeName, FxImagerPlugin::xmlTypeName })
        {
            if (auto p = edit.getPluginCache().createNewPlugin (type, {}))
            {
                names.add (p->getName());

                if (p->getName().containsIgnoreCase ("DOC ART"))
                    withDocArt.add (p->getName());
            }
        }

        check (names.size() == 14 && withDocArt.isEmpty() && names.contains ("Voix") && names.contains ("Master") && names.contains ("EQ"),
               "Noms des effets sans « DOC ART » : "_fr + names.joinIntoString (", "));
        next();
    });

    //==============================================================================
    // B3) L'export : deux pistes (440 Hz de 0 à 3 s, 660 Hz de 2 à 3 s), seules à jouer dans la copie exportée
    auto onlyB = [st] (te::Edit& copy)
    {
        for (auto t : te::getAudioTracks (copy))
            if (t->itemID != st->a && t->itemID != st->b)
                t->setMute (true);

        for (auto p : Mixer::getInserts (copy.getMasterPluginList()))
            p->setEnabled (false);
    };

    auto runExport = [sp, st] (Export::Options o, std::function<void()> then)
    {
        st->done = false;
        st->result = {};
        st->job = std::make_unique<Export::Job> (*sp->getEdit(), sp->getSessionFile(), o);
        st->job->start ([st] (const Export::Result& r) { st->result = r; st->done = true; });
        waitFor ([st] { return st->done; }, 120.0, [st, then] (bool) { st->job.reset(); then(); });
    };

    steps.push_back ([sp, st, check, find, runExport, onlyB, exportDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto folder = sp->getSessionFile().getParentDirectory();
        auto tone = folder.getChildFile ("Correction B 660.wav");
        writeTone (tone, 660.0, 1.0, 0.5f);

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "B Tard";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        auto b = created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created[0]);

        if (b != nullptr)
            if (auto c = EditHelpers::insertAudioFile (*b, tone, te::TimePosition::fromSeconds (2.0)))
                Lanes::placeNewClip (*b, *c);

        st->b = b != nullptr ? b->itemID : te::EditItemID();
        edit.getTransport().setLoopRange ({ te::TimePosition::fromSeconds (0.5), te::TimePosition::fromSeconds (1.5) });

        // Le mix en MP3 320 kbps, toute la chanson
        Export::Options e;
        e.mix = true;
        e.fileType = Export::FileType::mp3;
        e.mp3Bitrate = 320;
        e.sampleRate = 44100.0;
        e.folder = exportDir;
        e.baseName = "MP3";
        e.prepareCopy = onlyB;

        runExport (e, [sp, st, check, next]
        {
            auto f = st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst();
            auto info = readInfo (f);
            const double freq = fileFrequency (f, 0.5, 1.5);
            const double kbps = info.seconds > 0.0 ? (double) f.getSize() * 8.0 / info.seconds / 1000.0 : 0.0;
            const auto song = Export::getRange (*sp->getEdit(), Export::Options()).getLength().inSeconds();
            check (st->result.ok && f.hasFileExtension (".mp3") && info.ok && info.format.containsIgnoreCase ("MP3")
                     && std::abs (freq - 440.0) < 2.0 && std::abs (info.seconds - song) < 0.06 && kbps > 290.0 && kbps < 335.0
                     && info.sampleRate == 44100.0,
                   "Export MP3 320 kbps : « "_fr + f.getFileName() + " » se relit ("_fr + info.format + "), 440 Hz : " + num (freq, 1)
                     + " Hz, durée "_fr + num (info.seconds, 2) + " s (" + num (song, 2) + " s attendues), débit "_fr + num (kbps, 0) + " kbps");

            const auto tmp = f.getParentDirectory().findChildFiles (juce::File::findFiles, false, "*(rendu).wav");
            check (tmp.isEmpty() && st->result.mixLevel.ok && st->result.report.existsAsFile()
                     && st->result.report.loadFileAsString().contains ("MP3 320 kbps"),
               "MP3 : pas de fichier temporaire laissé, niveau mesuré ("_fr + Loudness::lufsText (st->result.mixLevel.integrated)
                 + "), rapport « MP3 320 kbps »"_fr);
            next();
        });
        juce::ignoreUnused (find);
    });

    // B3b) MP3 128 kbps : plus léger, même son ; WAV toujours là
    steps.push_back ([sp, st, check, runExport, onlyB, exportDir] (std::function<void()> next)
    {
        Export::Options e;
        e.mix = true;
        e.fileType = Export::FileType::mp3;
        e.mp3Bitrate = 128;
        e.sampleRate = 96000.0;     // pas possible en MP3 : 48 kHz
        e.range = Export::Range::loop;
        e.folder = exportDir;
        e.baseName = "MP3 leger";
        e.prepareCopy = onlyB;

        runExport (e, [sp, st, check, next]
        {
            auto f = st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst();
            auto info = readInfo (f);
            const double kbps = info.seconds > 0.0 ? (double) f.getSize() * 8.0 / info.seconds / 1000.0 : 0.0;
            const double freq = fileFrequency (f, 0.2, 0.8);
            check (st->result.ok && info.ok && kbps > 110.0 && kbps < 150.0 && info.sampleRate == 48000.0
                     && std::abs (info.seconds - 1.0) < 0.06 && std::abs (freq - 440.0) < 2.0,
                   "MP3 128 kbps, seulement la boucle (1 s) : "_fr + num (kbps, 0) + " kbps, " + num (info.sampleRate, 0) + " Hz (96 kHz ramené à 48), "_fr
                     + num (info.seconds, 2) + " s, 440 Hz : " + num (freq, 1));
            next();
        });
    });

    // B3c) Pistes séparées : départ au début du morceau, au début de chaque piste, ou sur la sélection de temps
    steps.push_back ([sp, st, check, runExport, onlyB, exportDir] (std::function<void()> next)
    {
        Export::Options e;
        e.mix = false;
        e.stems = true;
        e.stemTracks = { st->a, st->b };
        e.stemStart = Export::StemStart::songStart;
        e.folder = exportDir;
        e.baseName = "Morceau";
        e.writeReport = false;
        e.prepareCopy = onlyB;

        runExport (e, [sp, st, check, runExport, onlyB, exportDir, next]
        {
            auto byName = [st] (const juce::String& ending)
            {
                for (auto& f : st->result.files)
                    if (f.getFileName().endsWith (ending))
                        return f;

                return juce::File();
            };

            auto fa = byName ("B Menus.wav"), fb = byName ("B Tard.wav");
            const auto ia = readInfo (fa), ib = readInfo (fb);
            const float bEarly = peakOf (fb, 0.2, 1.8), bLate = peakOf (fb, 2.2, 2.8);
            check (st->result.ok && ia.ok && ib.ok && std::abs (ia.seconds - ib.seconds) < 0.001 && bEarly < 0.001f && std::abs (bLate - 0.5f) < 0.03f,
                   "Départ au début du morceau : les deux fichiers font "_fr + num (ia.seconds, 2) + " et " + num (ib.seconds, 2)
                     + " s, « B Tard » se tait jusqu'à 2 s (crête "_fr + num (bEarly) + ") puis joue (" + num (bLate) + ")");

            auto e2 = Export::Options();
            e2.mix = false;
            e2.stems = true;
            e2.stemTracks = { st->a, st->b };
            e2.stemStart = Export::StemStart::trackStart;
            e2.folder = exportDir;
            e2.baseName = "Chaque piste";
            e2.prepareCopy = onlyB;

            runExport (e2, [sp, st, check, runExport, onlyB, exportDir, byName, next]
            {
                auto fb2 = byName ("B Tard.wav");
                const auto ib2 = readInfo (fb2);
                const float start = peakOf (fb2, 0.1, 0.9);
                const auto report = st->result.report.loadFileAsString();
                check (st->result.ok && ib2.ok && std::abs (ib2.seconds - 3.0) < 0.01 && std::abs (start - 0.5f) < 0.03f
                         && report.contains ("commence à "_fr + EditHelpers::formatTime (2.0, false)),
                       "Départ au début de chaque piste : « B Tard » commence à son premier son (fichier de "_fr + num (ib2.seconds, 2)
                         + " s avec 2 s de queue, son dès le début : "_fr + num (start) + "), l'instant est écrit dans le rapport"_fr);

                auto e3 = Export::Options();
                e3.mix = false;
                e3.stems = true;
                e3.stemTracks = { st->a };
                e3.stemStart = Export::StemStart::selection;
                e3.folder = exportDir;
                e3.baseName = "Selection";
                e3.writeReport = false;
                e3.prepareCopy = onlyB;

                runExport (e3, [sp, st, check, next]
                {
                    auto f = st->result.files.isEmpty() ? juce::File() : st->result.files.getFirst();
                    const auto i = readInfo (f);
                    check (st->result.ok && i.ok && std::abs (i.seconds - 1.0) < 0.01,
                           "Départ sur la sélection de temps (la boucle de 0:00,5 à 0:01,5) : "_fr + num (i.seconds, 2) + " s");
                    next();
                });
            });
        });
    });

    // B3d) La fenêtre « Exporter » : MP3 ou WAV, débits, départs, mix entier ou boucle
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto panel = std::make_unique<ExportPanel> (*sp->getEdit(), sp->getSessionFile());
        auto& type = panel->getTypeBox();
        juce::StringArray types;

        for (int i = 0; i < type.getNumItems(); ++i)
            types.add (type.getItemText (i));

        type.setSelectedId ((int) Export::FileType::mp3 + 1, juce::sendNotificationSync);
        juce::StringArray rates;

        for (int i = 0; i < panel->getFormatBox().getNumItems(); ++i)
            rates.add (panel->getFormatBox().getItemText (i));

        const bool hiRatesOff = ! panel->getRateBox().isItemEnabled (96000) && ! panel->getRateBox().isItemEnabled (88200)
                                  && panel->getRateBox().isItemEnabled (48000);
        panel->getFormatBox().setSelectedId (192, juce::sendNotificationSync);
        auto o = panel->getOptions();

        check (types.joinIntoString (",") == "WAV,MP3,AIFF,FLAC" && rates.size() == 4 && rates[0].startsWith ("320 kbps")
                 && hiRatesOff && o.fileType == Export::FileType::mp3 && o.mp3Bitrate == 192,
               "Fenêtre Exporter : formats "_fr + types.joinIntoString (", ") + " ; en MP3 : " + rates.joinIntoString (", ")
                 + " ; 88,2 et 96 kHz grisés"_fr);

        type.setSelectedId ((int) Export::FileType::wav + 1, juce::sendNotificationSync);
        o = panel->getOptions();
        const bool wavBack = o.fileType == Export::FileType::wav && (o.bitDepth == 16 || o.bitDepth == 24 || o.bitDepth == 32)
                               && panel->getRateBox().isItemEnabled (96000);

        auto& start = panel->getStemStartBox();
        juce::StringArray starts;

        for (int i = 0; i < start.getNumItems(); ++i)
            starts.add (start.getItemText (i));

        start.setSelectedId (2, juce::sendNotificationSync);
        const bool trackStart = panel->getOptions().stemStart == Export::StemStart::trackStart;
        start.setSelectedId (3, juce::sendNotificationSync);
        const bool selection = panel->getOptions().stemStart == Export::StemStart::selection;
        start.setSelectedId (1, juce::sendNotificationSync);

        panel->getRangeBox().setSelectedId (2, juce::sendNotificationSync);
        const bool loop = panel->getOptions().range == Export::Range::loop;

        check (wavBack && starts.size() == 3 && starts[0].contains ("début du morceau"_fr) && starts[1].contains ("début de chaque piste"_fr)
                 && starts[2].contains ("sélection de temps"_fr) && trackStart && selection && loop
                 && panel->getRangeBox().getItemText (1).startsWith ("Seulement la boucle"),
               "Fenêtre Exporter : retour au WAV (24 bits, 96 kHz possible) ; départs des pistes : "_fr + starts.joinIntoString (" / ")
                 + " ; mix : « "_fr + panel->getRangeBox().getItemText (0).upToFirstOccurrenceOf (":", false, false) + " » ou « "_fr
                 + panel->getRangeBox().getItemText (1).upToFirstOccurrenceOf (":", false, false) + " »"_fr);

        panel->setBounds (0, 0, 680, 752);
        saveSnapshot (*panel, sp->getSessionFile().getParentDirectory().getChildFile ("correction-b-export.png"));
        juce::ignoreUnused (st);
        next();
    });

    //==============================================================================
    // B4) Accorder : une voix de deux notes (La 440 Hz puis Mi 330 Hz), dans la fenêtre « Accorder »
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        edit.getTransport().stop (false, false);
        auto voice = sp->getSessionFile().getParentDirectory().getChildFile ("Correction B voix.wav");
        writeVoice (voice, { { 440.0, 1.0 }, { 0.0, 0.2 }, { 329.63, 1.0 } });

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = "B Voix";
        o.inputName = "-";
        o.outputToMaster = true;
        auto created = Tracks::addTracks (edit, o, nullptr);
        auto t = created.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (created[0]);
        te::WaveAudioClip::Ptr c;

        if (t != nullptr)
            if ((c = EditHelpers::insertAudioFile (*t, voice, te::TimePosition::fromSeconds (10.0))))
                Lanes::placeNewClip (*t, *c);

        if (c == nullptr)
        {
            check (false, "Accorder : la voix du test se pose"_fr);
            next();
            return;
        }

        st->voiceTrack = t->itemID;
        st->voiceClip = c->itemID;
        sp->showNoteEditor (*c);

        waitFor ([sp] { return sp->getNoteEditor() != nullptr && sp->getNoteEditor()->isReady(); }, 30.0, [sp, check, next] (bool ok)
        {
            auto* ed = sp->getNoteEditor();
            check (ok && ed != nullptr && ed->getNotes().size() == 2 && ed->getAudition() != nullptr,
                   "Accorder : la voix est analysée ("_fr + juce::String (ed != nullptr ? (int) ed->getNotes().size() : 0) + " notes), le lecteur d'écoute est prêt"_fr);

            if (ed != nullptr && ed->getNotes().size() == 2)
            {
                // Le passage rendu sans rien appliquer : la note montée de 2 demi-tons sonne à 493,9 Hz
                auto notes = ed->getNotes();
                notes[0].target = notes[0].detected + 2.0f;
                juce::AudioBuffer<float> b;
                double sr = 0.0;
                const bool rendered = Tuning::renderPassage (ed->getAnalysis(), notes, notes[0].start, notes[0].end, ed->getGlideMs(), b, sr);
                const double f = rendered ? bufferFrequency (b, sr, 0.2, 0.7) : 0.0;
                juce::AudioBuffer<float> orig;
                const bool read = Tuning::readPassage (ed->getAnalysis(), notes[0].start, notes[0].end, orig, sr);
                const double f0 = read ? bufferFrequency (orig, sr, 0.2, 0.7) : 0.0;
                check (rendered && read && std::abs (f - 493.88) < 3.0 && std::abs (f0 - 440.0) < 2.0,
                       "Passage rendu sans appliquer : La monté de 2 demi-tons à "_fr + num (f, 1) + " Hz (493,9 attendus), l'original à "_fr
                         + num (f0, 1) + " Hz");
            }

            next();
        });
    });

    // B4b) Glisser la note à la souris : on l'entend bouger en direct, avant d'appliquer
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto* ed = sp->getNoteEditor();

        if (ed == nullptr || ed->getNotes().size() != 2)
        {
            check (false, "Glisser en écoutant : la fenêtre « Accorder » est ouverte"_fr);
            next();
            return;
        }

        ed->setSize (1100, 694);
        ed->resized();
        const auto r0 = ed->getNoteBounds (0), r1 = ed->getNoteBounds (1);
        const float pxPerSemitone = (r1.getCentreY() - r0.getCentreY()) / (69.0f - 64.0f);
        const auto from = r0.getCentre();
        const int playsBefore = ed->getAudition()->getNumPlays();
        sendMouse (*ed, MouseAction::down, from, from);
        sendMouse (*ed, MouseAction::drag, from.translated (0.0f, -pxPerSemitone * 1.0f), from);
        sendMouse (*ed, MouseAction::drag, from.translated (0.0f, -pxPerSemitone * 2.0f), from);

        waitFor ([ed, playsBefore] { return ed->getAudition()->getNumPlays() > playsBefore && ed->getAudition()->isPlaying(); }, 10.0,
                 [sp, st, check, next, from, pxPerSemitone] (bool ok)
        {
            auto* ed = sp->getNoteEditor();

            if (ed == nullptr)
            {
                check (false, "Glisser en écoutant : la fenêtre est restée ouverte"_fr);
                next();
                return;
            }

            // La dernière demande peut encore se rendre : on attend qu'elle soit jouée
            waitFor ([ed] { auto b = ed->getAudition()->getCurrent(); return b != nullptr && std::abs (bufferFrequency (*b, 44100.0, 0.2, 0.6) - 493.88) < 3.0; }, 5.0,
                     [sp, st, check, next, from, pxPerSemitone, ok] (bool)
            {
                auto* ed = sp->getNoteEditor();
                auto b = ed->getAudition()->getCurrent();
                const double f = b != nullptr ? bufferFrequency (*b, 44100.0, 0.2, 0.6) : 0.0;
                auto* clip = dynamic_cast<te::WaveAudioClip*> (ed->getClip());
                check (ok && ed->getAudition()->isPlaying() && std::abs (f - 493.88) < 3.0 && clip != nullptr && ! Tuning::isTuned (*clip)
                         && ed->hasUnappliedChanges() && ! sp->getEdit()->getTransport().isPlaying(),
                       "Glisser la note de 2 demi-tons (souris tenue) : on l'entend à "_fr + num (f, 1) + " Hz, en boucle, sans avoir rien appliqué"_fr);

                // Encore un demi-ton plus haut, sans lâcher : le son change en direct
                const int plays = ed->getAudition()->getNumPlays();
                sendMouse (*ed, MouseAction::drag, from.translated (0.0f, -pxPerSemitone * 3.0f), from);

                waitFor ([ed] { auto b = ed->getAudition()->getCurrent(); return b != nullptr && std::abs (bufferFrequency (*b, 44100.0, 0.2, 0.6) - 523.25) < 3.0; }, 5.0,
                         [sp, check, next, from, plays] (bool ok2)
                {
                    auto* ed = sp->getNoteEditor();
                    auto b = ed->getAudition()->getCurrent();
                    const double f = b != nullptr ? bufferFrequency (*b, 44100.0, 0.2, 0.6) : 0.0;
                    check (ok2 && ed->getAudition()->getNumPlays() > plays && ed->getAudition()->isPlaying(),
                           "Un demi-ton de plus sans lâcher : le son change aussitôt, "_fr + num (f, 1) + " Hz (523,3 attendus)");

                    sendMouse (*ed, MouseAction::up, from.translated (0.0f, -40.0f), from);
                    check (! ed->getAudition()->isPlaying() && std::abs (ed->getNotes()[0].target - ed->getNotes()[0].detected - 3.0f) < 0.01f,
                           "On lâche : l'écoute s'arrête, la note reste 3 demi-tons plus haut (pas encore appliquée)"_fr);
                    next();
                });
            });
        });
    });

    // B4c) Comparer à l'origine (O) pendant l'écoute, puis N pour écouter la note
    steps.push_back ([sp, check] (std::function<void()> next)
    {
        auto* ed = sp->getNoteEditor();

        if (ed == nullptr)
        {
            check (false, "Comparer : la fenêtre « Accorder » est ouverte"_fr);
            next();
            return;
        }

        ed->selectNote (0);
        ed->keyPressed (juce::KeyPress ('n', juce::ModifierKeys::noModifiers, 0));

        auto freqNow = [ed]
        {
            auto b = ed->getAudition()->getCurrent();
            return b != nullptr ? bufferFrequency (*b, 44100.0, 0.2, 0.6) : 0.0;
        };

        waitFor ([ed, freqNow] { return ed->getAudition()->isPlaying() && std::abs (freqNow() - 523.25) < 3.0; }, 5.0, [sp, check, next, freqNow] (bool ok)
        {
            auto* ed = sp->getNoteEditor();
            const double corrected = freqNow();
            ed->keyPressed (juce::KeyPress ('o', juce::ModifierKeys::noModifiers, 0));

            waitFor ([freqNow] { return std::abs (freqNow() - 440.0) < 2.0; }, 5.0, [sp, check, next, freqNow, ok, corrected] (bool ok2)
            {
                auto* ed = sp->getNoteEditor();
                const double original = freqNow();
                const bool comparing = ed->isComparingOriginal() && ed->getCompareButton().getToggleState();
                ed->keyPressed (juce::KeyPress ('o', juce::ModifierKeys::noModifiers, 0));

                waitFor ([freqNow] { return std::abs (freqNow() - 523.25) < 3.0; }, 5.0, [sp, check, next, freqNow, ok, ok2, corrected, original, comparing] (bool ok3)
                {
                    auto* ed = sp->getNoteEditor();
                    check (ok && ok2 && ok3 && comparing && ! ed->isComparingOriginal(),
                           "N : la note corrigée ("_fr + num (corrected, 1) + " Hz) ; O : la prise d'origine (" + num (original, 1)
                             + " Hz) ; O encore : retour aux notes corrigées ("_fr + num (freqNow(), 1) + " Hz)");

                    // La barre d'espace arrête d'abord l'écoute de la note
                    ed->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
                    check (! ed->getAudition()->isPlaying() && ! sp->getEdit()->getTransport().isPlaying(),
                           "Barre d'espace pendant l'écoute de la note : l'écoute s'arrête"_fr);
                    next();
                });
            });
        });
    });

    // B4d) Le transport dans la fenêtre : début de la note, lecture (les corrections s'appliquent), boucle, stop
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        auto* ed = sp->getNoteEditor();

        if (ed == nullptr)
        {
            check (false, "Transport : la fenêtre « Accorder » est ouverte"_fr);
            next();
            return;
        }

        auto& transport = sp->getEdit()->getTransport();
        ed->selectNote (0);
        ed->goToStart();
        const double noteStart = Tuning::fileTimeToEditTime (*ed->getClip(), ed->getNotes()[0].start);
        const double pos = transport.getPosition().inSeconds();

        ed->setLoopOnSelection (true);
        const auto loop = transport.getLoopRange();
        const bool looping = transport.looping.get() && loop.getStart().inSeconds() < noteStart && loop.getEnd().inSeconds() > noteStart + 0.9
                               && ed->getLoopButton().getToggleState();

        ed->togglePlay();
        auto* clip = dynamic_cast<te::WaveAudioClip*> (ed->getClip());
        const bool playing = transport.isPlaying() && clip != nullptr && Tuning::isTuned (*clip) && ! ed->hasUnappliedChanges();

        waitFor ([ed] { return ed->getPlayButton().getButtonText() == "Stop"; }, 2.0, [sp, st, check, next, pos, noteStart, looping, playing] (bool shown)
        {
            auto* ed = sp->getNoteEditor();
            auto& transport = sp->getEdit()->getTransport();
            ed->togglePlay();
            ed->setLoopOnSelection (false);
            check (std::abs (pos - noteStart) < 0.01 && looping && playing && shown && ! transport.isPlaying() && ! transport.looping.get(),
                   "Transport dans « Accorder » : début de la note ("_fr + num (pos, 2) + " s), boucle sur la note, lecture (corrections appliquées, bouton « Stop »), puis stop"_fr);

            saveSnapshot (*ed, sp->getSessionFile().getParentDirectory().getChildFile ("correction-b-accorder.png"));
            sp->closeNoteEditor (false);
            sp->getEdit()->getUndoManager().undo();
            auto* c = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*sp->getEdit(), st->voiceClip));
            check (c != nullptr && ! Tuning::isTuned (*c), "Cmd+Z : la prise d'origine revient"_fr);
            next();
        });
    });

    juce::ignoreUnused (info);
}
