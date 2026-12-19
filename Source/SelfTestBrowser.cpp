// =============================================================================
//  Tests automatiques de la phase 5 : règle du temps (formats, choix gardé dans le projet),
//  presets jamais écrasés sans confirmation, chaînes d'usine par style, Browser et Média, préécoute réelle.
// =============================================================================

#include "SelfTestKit.h"
#include "Browser.h"
#include "Mixer.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace BrowserTest
{
    void pump (int ms)  { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    juce::AlertWindow* findAlert()
    {
        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto aw = dynamic_cast<juce::AlertWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)))
                return aw;

        return nullptr;
    }

    void closeAlerts()
    {
        for (int n = 0; n < 4; ++n)
            if (auto* a = findAlert())
            {
                a->exitModalState (0);
                pump (80);
            }
    }

    /** Fait tourner la carte son simulée et renvoie le niveau crête réellement sorti. */
    float pumpPeak (te::Engine& engine, double seconds)
    {
        auto& hosted = engine.getDeviceManager().getHostedAudioDeviceInterface();
        juce::MidiBuffer mb;
        float peak = 0.0f;
        const auto total = (juce::int64) std::llround (seconds * 44100.0);

        for (juce::int64 done = 0; done < total;)
        {
            const int n = (int) std::min ((juce::int64) 512, total - done);
            juce::AudioBuffer<float> b (2, n);
            b.clear();
            hosted.processBlock (b, mb);
            mb.clear();
            peak = juce::jmax (peak, b.getMagnitude (0, n));
            done += n;
        }

        return peak;
    }

    juce::StringArray menuTexts (const juce::PopupMenu& m)
    {
        juce::StringArray texts;

        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.isNotEmpty() && ! it.getItem().isSectionHeader)
                texts.add (it.getItem().text + (it.getItem().isTicked ? " [x]" : ""));

        return texts;
    }

    int indexOf (MediaBrowserPanel& panel, const juce::String& name)
    {
        for (int i = 0; i < panel.getNumItems(); ++i)
            if (panel.getItem (i)->name == name)
                return i;

        return -1;
    }
}

using namespace BrowserTest;

void SelfTestKit::addBrowserTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        juce::File folder, sounds, voice, beat;
        std::unique_ptr<MediaBrowserPanel> panel;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // p1) Règle : mesures et temps, secondes, échantillons, timecode ; choix gardé dans le projet
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        info ("--- Phase 5 : règle, bibliothèque, Browser et Média ---"_fr);
        VocalSession::Settings s;
        s.name = "Phase 5";
        st->folder = outDir.getChildFile ("phase5");
        st->folder.deleteRecursively();
        st->folder.createDirectory();
        const bool created = sp->createSessionForTest (s, st->folder);
        auto& edit = *sp->getEdit();

        int plugins = 0;
        for (auto* t : te::getAudioTracks (edit))
            plugins += Mixer::getInserts (t->pluginList).size();

        check (created && te::getAudioTracks (edit).isEmpty() && plugins == 0 && TimeRuler::getFormat (edit) == TimeRuler::Format::bars,
               "Projet vide : aucune piste, aucune chaîne ni effet ajouté ; règle en mesures et temps par défaut (anciens projets aussi)"_fr);

        using F = TimeRuler::Format;
        const auto t = te::TimePosition::fromSeconds (62.5);
        const auto bars = TimeRuler::formatTime (edit, te::TimePosition(), F::bars);
        const auto secs = TimeRuler::formatTime (edit, t, F::seconds);
        const auto samples = TimeRuler::formatTime (edit, te::TimePosition::fromSeconds (1.0), F::samples);
        const auto tc = TimeRuler::formatTime (edit, t, F::timecode);
        const double rate = edit.engine.getDeviceManager().getSampleRate();
        const auto expectedSamples = rate == 48000.0 ? juce::String ("48 000") : juce::String ("44 100");
        check (bars == "1" && secs == "1:02,5" && samples == expectedSamples && tc == "00:01:02:12",
               "Règle : temps écrit en mesures (« "_fr + bars + " »), secondes (62,5 s = « "_fr + secs + " »), échantillons (1 s = « "_fr
                 + samples + " »), timecode 25 i/s (« "_fr + tc + " »)"_fr);

        // Le menu de la règle (clic droit), puis le choix enregistré et rouvert
        bool changed = false;
        auto texts = menuTexts (TimeRuler::createFormatMenu (edit, [&changed] { changed = true; }));
        TimeRuler::setFormat (edit, F::timecode);
        auto after = menuTexts (TimeRuler::createFormatMenu (edit, {}));
        te::EditFileOperations (edit).save (false, true, false);
        const bool reopened = sp->reopenSessionForTest();
        pump (300);
        const bool kept = reopened && sp->getEdit() != nullptr && TimeRuler::getFormat (*sp->getEdit()) == F::timecode;

        if (sp->getEdit() != nullptr)
        {
            TimeRuler::setFormat (*sp->getEdit(), F::bars);
            te::EditFileOperations (*sp->getEdit()).save (false, true, false);
        }

        check (texts.size() == 4 && texts[0].endsWith ("[x]") && after[3].endsWith ("[x]") && kept,
               "Clic droit sur la règle, « Règle : afficher en » : "_fr + after.joinIntoString (" | ")
                 + " ; timecode gardé après enregistrement et réouverture du projet"_fr);

        // La règle se dessine dans chaque format (aucun plantage), dans la vraie fenêtre
        if (auto* av = sp->getArrangeView())
        {
            for (auto f : { F::seconds, F::samples, F::timecode, F::bars })
            {
                TimeRuler::setFormat (*sp->getEdit(), f);
                av->getRuler().repaint();
                pump (60);
            }
        }

        next();
    });

    //==============================================================================
    // p2) Un preset personnel n'est jamais écrasé sans confirmation
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        Presets::setRootFolderForTests (outDir.getChildFile ("phase5-reglages"));
        EffectChains::setRootFolderForTests (outDir.getChildFile ("phase5-chaines"));
        outDir.getChildFile ("phase5-reglages").deleteRecursively();
        outDir.getChildFile ("phase5-chaines").deleteRecursively();

        edit.ensureNumberOfAudioTracks (1);
        auto* t = te::getAudioTracks (edit).getFirst();
        t->setName ("Lead");
        auto comp = edit.getPluginCache().createNewPlugin (FxCompPlugin::xmlTypeName, {});
        Mixer::insertAt (t->pluginList, comp, 0);
        auto* nat = dynamic_cast<NativePlugin*> (comp.get());

        if (nat == nullptr)
        {
            check (false, "Phase 5 : le compresseur DOC ART se crée"_fr);
            next();
            return;
        }

        nat->setValue ("threshold", -22.0f);
        const bool first = ! PresetLibrary::presetExists (*comp, "Lead perso") && PresetLibrary::savePreset (*comp, "Lead perso", "Lead");
        nat->setValue ("threshold", -30.0f);

        // Annuler : rien n'est écrit
        bool replaced = false;
        PresetLibrary::confirmReplace (PresetLibrary::presetExists (*comp, "Lead perso"), "Lead perso", [&replaced, comp]
        {
            replaced = PresetLibrary::savePreset (*comp, "Lead perso", {});
        });
        pump (150);
        auto* box = findAlert();
        const bool asked = box != nullptr && box->getButton ("Remplacer") != nullptr && box->getButton ("Annuler") != nullptr;
        if (box != nullptr) box->exitModalState (0);
        pump (150);
        const bool untouched = ! replaced && PresetLibrary::listPresets ("Lead perso")[0].version == 1;

        // Remplacer : nouvelle version, l'ancienne reste récupérable
        PresetLibrary::confirmReplace (true, "Lead perso", [&replaced, comp]
        {
            replaced = PresetLibrary::savePreset (*comp, "Lead perso", {});
        });
        pump (150);
        if (auto* b2 = findAlert()) b2->exitModalState (1);
        pump (150);
        const auto versions = PresetLibrary::listPresetVersions ("docartComp", "Lead perso");
        const bool restored = PresetLibrary::restorePresetVersion ("docartComp", "Lead perso", 1) && Presets::load (*comp, "Lead perso")
                                && std::abs (nat->getValue ("threshold") + 22.0f) < 0.01f;

        // Un nom nouveau s'enregistre sans question
        bool direct = false;
        PresetLibrary::confirmReplace (PresetLibrary::presetExists (*comp, "Autre nom"), "Autre nom", [&direct] { direct = true; });

        check (first && asked && untouched && replaced && versions.contains (1) && restored && direct && findAlert() == nullptr,
               "Preset personnel « Lead perso » déjà là : confirmation (« Remplacer » / « Annuler »), Annuler n'écrit rien, "_fr
               "Remplacer crée la version 2 et la version 1 se récupère (seuil -22 dB revenu) ; un nom nouveau s'enregistre sans question"_fr);
        next();
    });

    //==============================================================================
    // p3) Browser et Média : chaque catégorie liste du vrai contenu, recherche
    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        MediaBrowser::setSettingsFileForTests (outDir.getChildFile ("phase5-browser.settings"));
        outDir.getChildFile ("phase5-browser.settings").deleteFile();
        MediaBrowser::setSettingsFileForTests (outDir.getChildFile ("phase5-browser.settings"));
        st->sounds = outDir.getChildFile ("phase5-sons");
        st->sounds.deleteRecursively();
        st->sounds.createDirectory();
        st->voice = st->sounds.getChildFile ("voix lead.wav");
        st->beat = st->sounds.getChildFile ("beat afro 102 bpm.wav");
        writeTone (st->voice, 660.0, 2.0, 0.5f, 1);
        writeTone (st->beat, 110.0, 2.0, 0.5f, 2);
        MediaBrowser::setAudioFolder (st->sounds);

        const int tracksBefore = te::getAudioTracks (*sp->getEdit()).size();
        st->panel = std::make_unique<MediaBrowserPanel> (sp->getEngine(), sp->makeBrowserActionsForTest());
        st->panel->setSize (760, 560);
        auto& panel = *st->panel;
        using K = MediaBrowser::Kind;

        panel.setKind (K::audio);
        const bool audio = indexOf (panel, "voix lead.wav") >= 0 && indexOf (panel, "beat afro 102 bpm.wav") >= 0;
        panel.setSearch ("lead");
        const int found = panel.getNumItems();
        panel.setSearch ({});
        panel.setKind (K::beats);
        const bool beats = panel.getNumItems() == 1 && panel.getItem (0)->detail.contains ("102 BPM");
        const auto beatDetail = panel.getNumItems() > 0 ? panel.getItem (0)->detail : juce::String();

        panel.setKind (K::plugins);
        const int plugins = panel.getNumItems();
        panel.setSearch ("Reverb");
        const bool family = panel.getNumItems() > 0 && panel.getItem (0)->detail.contains ("famille");
        const auto pluginDetail = panel.getNumItems() > 0 ? panel.getItem (0)->name + " (" + panel.getItem (0)->detail + ")" : juce::String();
        panel.setSearch ({});

        panel.setKind (K::presets);
        const bool presets = indexOf (panel, "Lead perso") >= 0 && panel.getNumItems() > 1;
        panel.setKind (K::chains);
        panel.setSearch ("Afrobeat");
        const int afro = panel.getNumItems();
        const auto chainDetail = afro > 0 ? panel.getItem (0)->detail : juce::String();
        panel.setSearch ({});

        const bool added = MediaBrowser::addReference (st->voice) && ! MediaBrowser::addReference (st->voice);
        panel.setKind (K::references);
        const bool refs = panel.getNumItems() == 1;
        panel.setKind (K::recent);
        const int recent = panel.getNumItems();
        const int expectedRecent = AppSettings::get() != nullptr ? AppSettings::get()->getRecentProjects().size() : 0;
        const bool untouched = te::getAudioTracks (*sp->getEdit()).size() == tracksBefore;

        check (audio && found == 1 && beats && plugins >= 14 && family && presets && afro == 3 && chainDetail.contains ("Afrobeat")
                 && added && refs && recent == expectedRecent && untouched,
               "Browser et Média : Audio (2 sons, recherche « lead » : "_fr + juce::String (found) + "), Beats (1 : " + beatDetail + "), Plugins ("
                 + juce::String (plugins) + ", ex. " + pluginDetail + "), Presets (« Lead perso » et usine), Chaînes Afrobeat ("_fr + juce::String (afro)
                 + " : " + chainDetail + "), Références (1, sans doublon), Projets récents ("_fr + juce::String (recent)
                 + ") ; ouvrir le Browser n'ajoute rien au projet");
        next();
    });

    //==============================================================================
    // p4) Préécoute réelle : le son sort de la carte son, puis s'arrête ; le projet n'est pas modifié
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        if (st->panel == nullptr) { next(); return; }

        auto& panel = *st->panel;
        auto& engine = sp->getEngine();
        sp->getEdit()->getTransport().stop (false, false);
        panel.setKind (MediaBrowser::Kind::audio);
        const float silence = pumpPeak (engine, 0.2);
        panel.selectRow (indexOf (panel, "voix lead.wav"));
        panel.togglePreview();
        const bool playing = panel.getPreview().isPlaying() && panel.getPreview().getFile() == st->voice;
        // Laisser le moteur préparer la petite session de préécoute (comme le temps réel le fait)
        float heard = 0.0f;
        for (int i = 0; i < 6; ++i)
        {
            pump (120);
            heard = juce::jmax (heard, pumpPeak (engine, 0.1));
        }
        panel.togglePreview();
        const bool stopped = ! panel.getPreview().isPlaying();
        pumpPeak (engine, 0.1);
        const float after = pumpPeak (engine, 0.3);
        const int tracks = te::getAudioTracks (*sp->getEdit()).size();

        check (playing && silence < 0.001f && heard > 0.1f && stopped && after < 0.001f && tracks == 1,
               "Préécoute réelle de « voix lead.wav » : niveau sorti par la carte son "_fr
                 + juce::String (juce::Decibels::gainToDecibels (heard), 1) + " dB (avant : silence), arrêt : silence ("_fr
                 + juce::String (juce::Decibels::gainToDecibels (after, -100.0f), 0) + " dB) ; aucune piste ajoutée au projet"_fr);
        next();
    });

    //==============================================================================
    // p5) Ajouter depuis le Browser : son sur une nouvelle piste, beat, référence coupée, effet ; Cmd+Z
    steps.push_back ([sp, st, check] (std::function<void()> next)
    {
        if (st->panel == nullptr) { next(); return; }

        auto& panel = *st->panel;
        auto& edit = *sp->getEdit();
        using K = MediaBrowser::Kind;
        auto findTrack = [&edit] (const juce::String& name) -> te::AudioTrack*
        {
            for (auto* t : te::getAudioTracks (edit))
                if (t->getName() == name)
                    return t;
            return nullptr;
        };

        const int before = te::getAudioTracks (edit).size();
        panel.setKind (K::audio);
        panel.selectRow (indexOf (panel, "voix lead.wav"));
        panel.useSelected();
        pump (300);
        closeAlerts();
        auto* voice = findTrack ("voix lead");
        const bool voiceAdded = voice != nullptr && voice->getClips().size() == 1 && te::getAudioTracks (edit).size() == before + 1;
        edit.undo();
        pump (150);
        const bool voiceUndone = findTrack ("voix lead") == nullptr && te::getAudioTracks (edit).size() == before;

        panel.setKind (K::beats);
        panel.selectRow (0);
        panel.useSelected();
        pump (300);
        closeAlerts();
        auto beat = VocalSession::findTrack (edit, VocalSession::Role::beat);
        const bool beatAdded = beat != nullptr && beat->getClips().size() == 1;

        panel.setKind (K::references);
        panel.selectRow (0);
        panel.useSelected();
        pump (300);
        closeAlerts();
        auto* ref = findTrack ("Référence - voix lead"_fr);
        const bool refAdded = ref != nullptr && ref->getClips().size() == 1 && ref->isMuted (false);

        auto* lead = findTrack ("Lead");
        if (lead != nullptr && sp->getArrangeView() != nullptr)
            sp->getArrangeView()->getViewState().setSelectedTrack (lead);

        const int effectsBefore = lead != nullptr ? Mixer::getInserts (lead->pluginList).size() : 0;
        panel.setKind (K::plugins);
        panel.setSearch ("Reverb");
        int row = -1;
        for (int i = 0; i < panel.getNumItems(); ++i)
            if (panel.getItem (i)->key == "docartReverb")
                row = i;
        panel.selectRow (row);
        panel.useSelected();
        const int effectsAfter = lead != nullptr ? Mixer::getInserts (lead->pluginList).size() : 0;
        const auto pluginMessage = panel.getLastMessage();
        edit.undo();
        const bool pluginUndone = lead != nullptr && Mixer::getInserts (lead->pluginList).size() == effectsBefore;
        panel.setSearch ({});

        // La référence retirée de la liste : le fichier reste sur le disque
        const bool refRemoved = MediaBrowser::removeReference (st->voice) && MediaBrowser::getReferences().isEmpty() && st->voice.existsAsFile();

        check (voiceAdded && voiceUndone && beatAdded && refAdded && effectsAfter == effectsBefore + 1 && pluginUndone && refRemoved,
               "Ajouter depuis le Browser : « voix lead.wav » sur une nouvelle piste (un seul Cmd+Z l'enlève), le beat sur la piste Beat, "_fr
               "la référence sur « Référence - voix lead » coupée (M), un effet sur la piste choisie ("_fr + pluginMessage
                 + ") ; référence retirée de la liste, fichier gardé"_fr);

        st->panel.reset();
        MediaBrowser::setSettingsFileForTests ({});
        next();
    });
}
