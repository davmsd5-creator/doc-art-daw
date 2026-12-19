#pragma once

#include "EngineSetup.h"
#include "VoiceChain.h"
#include "PitchCorrect.h"
#include "Master.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxCompPro.h"
#include "Waveform.h"

//==============================================================================
// Petites fonctions utiles pour travailler sur le projet (pistes, entrées, clips, plugins...)
//==============================================================================
namespace EditHelpers
{
    //==============================================================================
    // Pistes
    inline juce::Array<te::AudioTrack*> getTracks (te::Edit& edit)
    {
        return te::getAudioTracks (edit);
    }

    inline juce::Colour getTrackColour (te::Track& t)
    {
        auto c = t.getColour();

        if (c.getAlpha() == 0)
            c = Theme::trackColour (juce::jmax (0, getTracks (t.edit).indexOf (dynamic_cast<te::AudioTrack*> (&t))));

        return c;
    }

    //==============================================================================
    // La couleur des formes d'onde d'une piste (correction B) : bleu par défaut, ou celle qu'on a choisie
    inline const juce::Identifier waveColourID ("docartWaveColour");

    inline juce::Colour getWaveColour (te::Track& t)
    {
        const auto v = t.state.getProperty (waveColourID).toString();

        if (v.isEmpty())
            return Waveform::defaultColour();

        if (v == "track")
            return getTrackColour (t).brighter (0.35f);

        return juce::Colour::fromString (v);
    }

    /** "" : bleu (par défaut) ; "track" : la couleur de la piste ; sinon une couleur (texte ARGB). Annulable. */
    inline void setWaveColour (te::Track& t, const juce::String& value)
    {
        t.edit.getUndoManager().beginNewTransaction ("Couleur des formes d'onde");
        t.state.setProperty (waveColourID, value, &t.edit.getUndoManager());
    }

    inline te::AudioTrack* addAudioTrack (te::Edit& edit, te::SelectionManager* sm, const juce::String& name = {})
    {
        auto tracks = getTracks (edit);
        te::Track* preceding = tracks.isEmpty() ? nullptr : tracks.getLast();

        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint (nullptr, preceding), sm, true);

        if (track == nullptr)
            return nullptr;

        track->setName (name.isNotEmpty() ? name : ("Audio " + juce::String (tracks.size() + 1)));
        track->setColour (Theme::trackColour (tracks.size()));
        return track.get();
    }

    //==============================================================================
    // Création et ouverture des projets
    /** Tracktion écrit les chemins des sons relativement au fichier du projet ("../Audio/x.wav").
        On les retrouve de la même façon (et on accepte aussi les chemins "Audio/x.wav"). */
    inline juce::File resolveProjectPath (const juce::File& editFile, const juce::String& path)
    {
        if (path.isEmpty())
            return {};

        if (juce::File::isAbsolutePath (path))
            return juce::File (path);

        auto relativeToFile = editFile.getChildFile (path);

        if (relativeToFile.exists())
            return relativeToFile;

        auto besideFile = editFile.getSiblingFile (path);

        if (besideFile.exists())
            return besideFile;

        return relativeToFile;
    }

    /** Crée (ou charge) le projet lié à un fichier .docart. */
    inline std::unique_ptr<te::Edit> createEditForFile (te::Engine& engine, const juce::File& editFile, bool loadExisting)
    {
        juce::ValueTree state;
        te::ProjectItemID id;

        if (loadExisting)
        {
            state = te::loadEditFromFile (engine, editFile, te::ProjectItemID {});

            if (! state.isValid())
                return {};

            Fx::CompPro::upgradeLegacyCompressors (state);     // phase 6 : l'ancien compresseur devient Comp Pro

            id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);

            if (! id.isValid())
                id = te::ProjectItemID::createNewID (te::ProjectID {});
        }
        else
        {
            id = te::ProjectItemID::createNewID (te::ProjectID {});
            state = te::loadEditFromFile (engine, {}, id);
        }

        te::Edit::Options options { engine, state, id };
        options.role = te::Edit::forEditing;
        options.editFileRetriever = [editFile] { return editFile; };
        options.filePathResolver = [editFile] (const juce::String& p) { return resolveProjectPath (editFile, p); };
        options.numAudioTracks = loadExisting ? 0u : 1u;
        options.defaultMasterVolumedB = 0.0f;

        return te::Edit::createEdit (std::move (options));
    }

    //==============================================================================
    // Entrées audio, armement pour l'enregistrement, écoute de l'entrée
    inline juce::Array<te::InputDeviceInstance*> getWaveInputs (te::Edit& edit)
    {
        juce::Array<te::InputDeviceInstance*> list;

        for (auto in : edit.getAllInputDevices())
            if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice
                 && in->getInputDevice().isEnabled())
                list.add (in);

        return list;
    }

    inline te::InputDeviceInstance* getTrackInput (te::AudioTrack& t)
    {
        for (auto in : t.edit.getAllInputDevices())
            if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice
                 && in->getTargets().contains (t.itemID))
                return in;

        return nullptr;
    }

    inline juce::String getInputName (te::InputDeviceInstance* in)
    {
        if (in == nullptr)
            return "Aucune entrée"_fr;

        return in->getInputDevice().getAliasOrName();
    }

    /** Nombre de canaux d'une entrée de la carte son (1 = mono, 2 = paire stéréo). */
    inline int getInputNumChannels (te::InputDeviceInstance* in)
    {
        int n = 0;

        if (in != nullptr)
            if (auto wip = dynamic_cast<te::WaveInputDevice*> (&in->getInputDevice()))
                for (auto& ch : wip->getChannels())
                    if (ch.indexInDevice >= 0)
                        ++n;

        return juce::jmax (1, n);
    }

    /** Piste mono ou stéréo (comme la configuration des pistes audio de Cubase), rangée dans le projet. */
    inline const juce::Identifier stereoTrackProperty { "docartStereo" };

    inline bool isStereoTrack (te::AudioTrack& t)
    {
        if (t.state.hasProperty (stereoTrackProperty))
            return (bool) t.state.getProperty (stereoTrackProperty);

        // Pistes des sessions d'avant : stéréo si leur entrée est une paire stéréo, ou pour le beat
        if (auto in = getTrackInput (t))
            return getInputNumChannels (in) >= 2;

        return t.state.getProperty ("docartRole").toString() == "beat";
    }

    inline void setStereoTrack (te::AudioTrack& t, bool stereo)
    {
        if (! t.state.hasProperty (stereoTrackProperty) || isStereoTrack (t) != stereo)
            t.state.setProperty (stereoTrackProperty, stereo, &t.edit.getUndoManager());
    }

    /** Les entrées qui conviennent : mono pour une piste mono, paires stéréo pour une piste stéréo. */
    inline juce::Array<te::InputDeviceInstance*> getWaveInputsFor (te::Edit& edit, bool stereo)
    {
        juce::Array<te::InputDeviceInstance*> list;

        for (auto in : getWaveInputs (edit))
            if ((getInputNumChannels (in) >= 2) == stereo)
                list.add (in);

        return list;
    }

    /** L'entrée prise quand on arme une piste qui n'en a pas encore : la première qui lui convient. */
    inline te::InputDeviceInstance* getDefaultInputFor (te::AudioTrack& t)
    {
        auto list = getWaveInputsFor (t.edit, isStereoTrack (t));

        if (list.isEmpty())
            list = getWaveInputs (t.edit);

        return list.isEmpty() ? nullptr : list.getFirst();
    }

    inline void setTrackInput (te::AudioTrack& t, te::InputDeviceInstance* newInput)
    {
        auto* um = &t.edit.getUndoManager();
        bool wasArmed = false;

        for (auto in : t.edit.getAllInputDevices())
        {
            if (in->getTargets().contains (t.itemID) && in != newInput)
            {
                wasArmed = wasArmed || in->isRecordingEnabled (t.itemID);
                in->setRecordingEnabled (t.itemID, false);
                [[maybe_unused]] auto res = in->removeTarget (t.itemID, um);
            }
        }

        if (newInput != nullptr && ! newInput->getTargets().contains (t.itemID))
        {
            [[maybe_unused]] auto res = newInput->setTarget (t.itemID, false, um, 0);

            if (wasArmed)
                newInput->setRecordingEnabled (t.itemID, true);
        }

        // Une entrée stéréo rend la piste stéréo, une entrée mono la rend mono
        if (newInput != nullptr)
            setStereoTrack (t, getInputNumChannels (newInput) >= 2);
    }

    inline bool isArmed (te::AudioTrack& t)
    {
        if (auto in = getTrackInput (t))
            return in->isRecordingEnabled (t.itemID);

        return false;
    }

    inline void setArmed (te::AudioTrack& t, bool shouldBeArmed)
    {
        auto in = getTrackInput (t);

        // Pas encore d'entrée choisie : on prend la première entrée de la carte son qui convient (mono ou stéréo)
        if (in == nullptr && shouldBeArmed)
        {
            if (auto first = getDefaultInputFor (t))
            {
                setTrackInput (t, first);
                in = getTrackInput (t);
            }
        }

        if (in != nullptr)
            in->setRecordingEnabled (t.itemID, shouldBeArmed);
    }

    inline bool isMonitoring (te::AudioTrack& t)
    {
        if (auto in = getTrackInput (t))
            return in->getInputDevice().getMonitorMode() == te::InputDevice::MonitorMode::on;

        return false;
    }

    inline void setMonitoring (te::AudioTrack& t, bool shouldMonitor)
    {
        auto in = getTrackInput (t);

        if (in == nullptr && shouldMonitor)
        {
            if (auto first = getDefaultInputFor (t))
            {
                setTrackInput (t, first);
                in = getTrackInput (t);
            }
        }

        // Écoute allumée : on s'entend toujours. Éteinte : jamais (pas de surprise quand on arme la piste).
        if (in != nullptr)
            in->getInputDevice().setMonitorMode (shouldMonitor ? te::InputDevice::MonitorMode::on
                                                               : te::InputDevice::MonitorMode::off);
    }

    /** Au démarrage : les entrées ne s'écoutent pas toutes seules quand on arme une piste
        (évite le larsen avec des enceintes et le son en double avec le « direct monitor » de la carte son).
        Les nouvelles prises se posent par-dessus les anciennes, chacune dans son couloir (rien n'est effacé). */
    inline void prepareWaveInputs (te::Engine& engine)
    {
        for (auto* wip : engine.getDeviceManager().getWaveInputDevices())
        {
            if (wip->getMonitorMode() == te::InputDevice::MonitorMode::automatic)
                wip->setMonitorMode (te::InputDevice::MonitorMode::off);

            // Les nouvelles prises se superposent aux anciennes (couloirs de prises) : rien n'est jamais effacé
            const auto overlayMode = te::WaveInputDevice::getMergeModes()[0];

            if (wip->getMergeMode() != overlayMode)
                wip->setMergeMode (overlayMode);

            if (wip->getBitDepth() != 24)
                wip->setBitDepth (24);
        }
    }

    /** Les canaux de la carte son utilisés par l'entrée de la piste (pour le vumètre d'entrée). */
    inline std::vector<int> getInputDeviceChannels (te::AudioTrack& t)
    {
        std::vector<int> channels;

        if (auto in = getTrackInput (t))
            if (auto wip = dynamic_cast<te::WaveInputDevice*> (&in->getInputDevice()))
                for (auto& ch : wip->getChannels())
                    if (ch.indexInDevice >= 0)
                        channels.push_back (ch.indexInDevice);

        return channels;
    }

    /** Les pistes armées (prêtes à enregistrer). */
    inline juce::Array<te::AudioTrack*> getArmedTracks (te::Edit& edit)
    {
        juce::Array<te::AudioTrack*> list;

        for (auto t : getTracks (edit))
            if (isArmed (*t))
                list.add (t);

        return list;
    }

    //==============================================================================
    // Affichage du temps
    inline juce::String formatBarsBeats (te::Edit& edit, te::TimePosition t)
    {
        if (t < 0s)
            t = 0s;

        auto bb = edit.tempoSequence.toBarsAndBeats (t);
        const int bar   = bb.bars + 1;
        const int beat  = bb.getWholeBeats() + 1;
        const double frac = juce::jlimit (0.0, 0.999999, bb.getFractionalBeats().inBeats());
        const int sixteenth = (int) (frac * 4.0) + 1;
        const int ticks = (int) (std::fmod (frac * 4.0, 1.0) * 120.0);

        return juce::String (bar) + " . " + juce::String (beat) + " . " + juce::String (sixteenth)
                 + " . " + juce::String (ticks).paddedLeft ('0', 3);
    }

    inline juce::String formatTime (double seconds, bool withMillis = true)
    {
        seconds = juce::jmax (0.0, seconds);
        const auto totalMs = (juce::int64) std::llround (seconds * 1000.0);
        const auto h  = (int) (totalMs / 3600000);
        const auto m  = (int) ((totalMs / 60000) % 60);
        const auto s  = (int) ((totalMs / 1000) % 60);
        const auto ms = (int) (totalMs % 1000);

        juce::String out;

        if (h > 0)
            out << h << ":";

        out << juce::String (m).paddedLeft ('0', 2) << ":" << juce::String (s).paddedLeft ('0', 2);

        if (withMillis)
            out << "." << juce::String (ms).paddedLeft ('0', 3);

        return out;
    }

    inline double getBpm (te::Edit& edit)
    {
        if (auto t = edit.tempoSequence.getTempo (0))
            return t->getBpm();

        return 120.0;
    }

    inline void setBpm (te::Edit& edit, double bpm)
    {
        if (auto t = edit.tempoSequence.getTempo (0))
            t->setBpm (juce::jlimit (20.0, 300.0, bpm));
    }

    inline int getTimeSigNumerator (te::Edit& edit)
    {
        if (auto ts = edit.tempoSequence.getTimeSig (0))
            return juce::jmax (1, ts->numerator.get());

        return 4;
    }

    inline juce::String getTimeSigText (te::Edit& edit)
    {
        if (auto ts = edit.tempoSequence.getTimeSig (0))
            return ts->getStringTimeSig();

        return "4/4";
    }

    /** Fin du projet = fin du dernier clip. */
    inline te::TimePosition getProjectEnd (te::Edit& edit)
    {
        te::TimePosition end;

        for (auto t : getTracks (edit))
            for (auto c : t->getClips())
                end = juce::jmax (end, c->getPosition().getEnd());

        return end;
    }

    //==============================================================================
    // Import de fichiers audio
    inline bool isPcmFile (const juce::File& f)
    {
        auto ext = f.getFileExtension().toLowerCase();
        return ext == ".wav" || ext == ".aif" || ext == ".aiff";
    }

    inline juce::String getImportWildcard()
    {
        return "*.wav;*.aif;*.aiff;*.mp3;*.m4a;*.aac;*.flac;*.ogg;*.caf";
    }

    inline bool isAudioFile (const juce::File& f)
    {
        return f.existsAsFile() && f.hasFileExtension (getImportWildcard().removeCharacters ("*").replace (";", ";"));
    }

    /** Convertit un fichier (MP3, M4A, FLAC...) en WAV 24 bits, comme le fait Cubase à l'import. */
    class ConvertToWavJob  : public juce::ThreadWithProgressWindow
    {
    public:
        ConvertToWavJob (te::Engine& e, juce::File src, juce::File dst)
            : juce::ThreadWithProgressWindow ("Importation de " + src.getFileName() + "...", true, true),
              engine (e), source (std::move (src)), dest (std::move (dst))
        {
        }

        void run() override
        {
            auto& fm = engine.getAudioFileFormatManager().readFormatManager;
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (source));

            if (reader == nullptr || reader->lengthInSamples <= 0)
                return;

            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (dest);

            if (static_cast<juce::FileOutputStream*> (out.get())->failedToOpen())
                return;

            auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions()
                                                      .withSampleRate (reader->sampleRate)
                                                      .withNumChannels ((int) juce::jlimit (1u, 2u, reader->numChannels))
                                                      .withBitsPerSample (24));

            if (writer == nullptr)
                return;

            const int numChans = (int) juce::jlimit (1u, 2u, reader->numChannels);
            const int blockSize = 65536;
            juce::AudioBuffer<float> buffer (numChans, blockSize);
            juce::int64 pos = 0;
            const auto total = reader->lengthInSamples;

            while (pos < total)
            {
                if (threadShouldExit())
                    return;

                const int num = (int) juce::jmin ((juce::int64) blockSize, total - pos);
                reader->read (&buffer, 0, num, pos, true, numChans > 1);

                if (! writer->writeFromAudioSampleBuffer (buffer, 0, num))
                    return;

                pos += num;
                setProgress ((double) pos / (double) total);
            }

            writer.reset();
            ok = true;
        }

        bool ok = false;

    private:
        te::Engine& engine;
        juce::File source, dest;
    };

    /** Prépare un fichier pour le projet : copie (ou conversion en WAV) dans le dossier Audio du projet.
        Renvoie le fichier à utiliser, ou un fichier vide si l'import a échoué. */
    inline juce::File prepareAudioFileForProject (te::Engine& engine, const juce::File& source, const juce::File& projectFolder)
    {
        auto audioFolder = projectFolder.getChildFile ("Audio");
        const bool copyIntoProject = AppSettings::get() == nullptr || AppSettings::get()->getBool ("copyImportedFiles", true);

        if (isPcmFile (source))
        {
            if (! copyIntoProject || source.isAChildOf (projectFolder))
                return source;

            audioFolder.createDirectory();
            auto dest = audioFolder.getNonexistentChildFile (source.getFileNameWithoutExtension(), source.getFileExtension(), false);
            return source.copyFileTo (dest) ? dest : source;
        }

        audioFolder.createDirectory();
        auto dest = audioFolder.getNonexistentChildFile (source.getFileNameWithoutExtension(), ".wav", false);

        ConvertToWavJob job (engine, source, dest);

        if (job.runThread() && job.ok && dest.existsAsFile())
            return dest;

        dest.deleteFile();
        return {};
    }

    /** Place un fichier audio sur une piste, à une position donnée. */
    inline te::WaveAudioClip::Ptr insertAudioFile (te::AudioTrack& track, const juce::File& file, te::TimePosition start)
    {
        te::AudioFile audioFile (track.edit.engine, file);

        if (! audioFile.isValid())
            return {};

        const auto length = te::TimeDuration::fromSeconds (audioFile.getLength());
        return track.insertWaveClip (file.getFileNameWithoutExtension(), file,
                                     { { start, start + length }, {} }, false);
    }

    //==============================================================================
    // Clips
    inline juce::Array<te::Clip*> getSelectedClips (te::SelectionManager& sm)
    {
        juce::Array<te::Clip*> clips;

        for (auto s : sm.getSelectedObjects())
            if (auto c = dynamic_cast<te::Clip*> (s))
                clips.add (c);

        return clips;
    }

    inline void deleteSelectedClips (te::Edit& edit, te::SelectionManager& sm)
    {
        auto clips = getSelectedClips (sm);

        if (clips.isEmpty())
            return;

        edit.getUndoManager().beginNewTransaction ("Supprimer");
        sm.deselectAll();

        for (auto c : clips)
            c->removeFromParent();
    }

    /** Coupe les clips sélectionnés (ou ceux de la piste sélectionnée) à la tête de lecture. */
    inline int splitAtPlayhead (te::Edit& edit, te::SelectionManager& sm, te::AudioTrack* selectedTrack)
    {
        const auto t = edit.getTransport().getPosition();
        juce::Array<te::Clip*> candidates = getSelectedClips (sm);

        if (candidates.isEmpty())
        {
            juce::Array<te::AudioTrack*> tracks;
            if (selectedTrack != nullptr) tracks.add (selectedTrack); else tracks = getTracks (edit);

            for (auto tr : tracks)
                for (auto c : tr->getClips())
                    candidates.add (c);
        }

        edit.getUndoManager().beginNewTransaction ("Couper");
        int numSplit = 0;

        for (auto c : candidates)
        {
            auto pos = c->getPosition();

            if (t > pos.getStart() && t < pos.getEnd())
                if (auto ct = c->getClipTrack())
                    if (ct->splitClip (*c, t) != nullptr)
                        ++numSplit;
        }

        return numSplit;
    }

    /** Duplique les clips sélectionnés juste après eux-mêmes. */
    inline void duplicateSelectedClips (te::Edit& edit, te::SelectionManager& sm)
    {
        auto clips = getSelectedClips (sm);

        if (clips.isEmpty())
            return;

        edit.getUndoManager().beginNewTransaction ("Dupliquer");
        juce::Array<te::Clip*> newClips;

        for (auto c : clips)
        {
            if (auto copy = te::duplicateClip (*c))
            {
                auto pos = c->getPosition();
                copy->setStart (pos.getEnd(), false, true);
                newClips.add (copy.get());
            }
        }

        sm.deselectAll();

        for (auto c : newClips)
            sm.addToSelection (c);
    }

    //==============================================================================
    // Plugins
    /** Les effets propres au moteur, avec leur nom en français. */
    struct BuiltInEffect
    {
        juce::String xmlType, displayName, category;
    };

    /** Les catégories du menu des effets intégrés, dans l'ordre. */
    inline juce::StringArray getEffectCategories()
    {
        return { "EQ", "Dynamique", "Multibande", "Espace", "Couleur", "Stéréo"_fr, "Voix", "Master" };
    }

    /** Les effets proposés dans les menus : les effets DOC ART, la chaîne Voix, la Justesse, le Master.
        Phase 6 : l'ancien Compresseur est devenu Comp Pro ; le Nettoyage (bruit de fond) et les effets simples
        du moteur ne sont plus proposés (une réduction de bruit DOC ART viendra plus tard). */
    inline std::vector<BuiltInEffect> getBuiltInEffects()
    {
        std::vector<BuiltInEffect> list;

        // Les effets DOC ART de la V6 (architecture commune)
        for (auto& fx : Fx::getNativeEffects())
            list.push_back ({ fx.xmlType, fx.displayName, fx.category });

        const std::vector<BuiltInEffect> others {
            { VoiceChainPlugin::xmlTypeName,     "Voix (la chaîne voix)"_fr, "Voix" },
            { PitchCorrectPlugin::xmlTypeName,   "Justesse (correction en direct)", "Voix" },
            { MasterPlugin::xmlTypeName,         "Master (pour le Master : -14 LUFS)", "Master" },
        };

        list.insert (list.end(), others.begin(), others.end());
        return list;
    }

    /** Les effets simples du moteur, plus proposés : seulement leur nom, pour les anciens projets qui en ont
        (ils s'ouvrent et sonnent comme avant). Reverb et Delay servent encore aux retours de la session voix. */
    inline std::vector<BuiltInEffect> getLegacyEffects()
    {
        return {
            { te::EqualiserPlugin::xmlTypeName,  "Égaliseur 4 bandes"_fr, {} },
            { te::ReverbPlugin::xmlTypeName,     "Réverbération"_fr, {} },
            { te::DelayPlugin::xmlTypeName,      "Delay (écho)"_fr, {} },
            { te::ChorusPlugin::xmlTypeName,     "Chorus", {} },
            { te::PhaserPlugin::xmlTypeName,     "Phaser", {} },
            { te::LowPassPlugin::xmlTypeName,    "Filtre passe-bas / passe-haut", {} },
            { te::PitchShiftPlugin::xmlTypeName, "Changement de hauteur", {} },
        };
    }

    /** Nom affiché d'un plugin (inserts, console, inspecteur) : le nom seul, sans l'explication entre
        parenthèses du menu des effets (« L-Pro », pas « L-Pro (limiteur de mastering...) »). */
    inline juce::String getPluginDisplayName (te::Plugin& p)
    {
        const auto type = p.getPluginType();
        auto nameOnly = [] (const juce::String& s) { return s.upToFirstOccurrenceOf (" (", false, false); };

        for (auto& fx : getBuiltInEffects())
            if (fx.xmlType == type)
                return nameOnly (fx.displayName);

        for (auto& fx : getLegacyEffects())
            if (fx.xmlType == type)
                return nameOnly (fx.displayName);

        return p.getName();
    }

    inline bool isUserPlugin (te::Plugin& p)
    {
        return dynamic_cast<te::VolumeAndPanPlugin*> (&p) == nullptr
            && dynamic_cast<te::LevelMeterPlugin*> (&p) == nullptr;
    }

    /** Les effets "insert" d'une liste (sans le volume/pan et le vumètre du moteur). */
    inline juce::Array<te::Plugin*> getInsertPlugins (te::PluginList& list)
    {
        juce::Array<te::Plugin*> out;

        for (auto p : list)
            if (isUserPlugin (*p))
                out.add (p);

        return out;
    }

    /** Ajoute un plugin dans la liste, avant le volume (les inserts sont "pré-fader"_fr). */
    inline void insertPlugin (te::PluginList& list, te::Plugin::Ptr plugin, int slotIndex)
    {
        auto inserts = getInsertPlugins (list);
        int index = 0;

        if (slotIndex < inserts.size())
        {
            index = list.indexOf (inserts[slotIndex]);
        }
        else
        {
            // après le dernier insert, ou avant le volume s'il n'y en a pas
            if (! inserts.isEmpty())
                index = list.indexOf (inserts.getLast()) + 1;
            else
                for (int i = 0; i < list.size(); ++i)
                    if (! isUserPlugin (*list[i])) { index = i; break; }
        }

        list.insertPlugin (plugin, juce::jmax (0, index), nullptr);
    }

    inline juce::String getPluginFormatLabel (const juce::PluginDescription& d)
    {
        if (d.pluginFormatName.containsIgnoreCase ("VST3"))       return "VST3";
        if (d.pluginFormatName.containsIgnoreCase ("AudioUnit"))  return "AU";
        if (d.pluginFormatName.containsIgnoreCase ("LADSPA"))     return "LADSPA";
        return d.pluginFormatName;
    }

}

// Les catégories des plugins externes (EffectChains.cpp)
namespace EffectChains
{
    juce::String getCategory (const juce::PluginDescription&);
    juce::StringArray getCategoryOrder();
}

namespace EditHelpers
{
    /** Construit le menu des effets : effets intégrés puis tes plugins, rangés par catégorie et par fabricant. */
    inline void addPluginItemsToMenu (juce::PopupMenu& menu, te::Engine& engine,
                                      std::function<void (std::function<te::Plugin::Ptr (te::Edit&)>)> onChosen,
                                      std::function<void()> onScanRequested)
    {
        juce::PopupMenu builtIn;
        const auto effects = getBuiltInEffects();

        // Rangés par catégorie (EQ, Dynamique, Espace...)
        for (auto& category : getEffectCategories())
        {
            bool header = false;

            for (auto& fx : effects)
            {
                if (fx.category != category)
                    continue;

                if (! header)
                {
                    builtIn.addSectionHeader (category);
                    header = true;
                }

                auto type = fx.xmlType;
                builtIn.addItem (fx.displayName, [onChosen, type]
                {
                    onChosen ([type] (te::Edit& edit) -> te::Plugin::Ptr
                    {
                        return edit.getPluginCache().createNewPlugin (type, {});
                    });
                });
            }
        }

        menu.addSubMenu ("Effets intégrés"_fr, builtIn);
        menu.addSeparator();

        auto& known = engine.getPluginManager().knownPluginList;
        auto types = known.getTypes();

        juce::Array<juce::PluginDescription> externals;

        for (auto& d : types)
            if (! d.isInstrument)
                externals.add (d);

        std::sort (externals.begin(), externals.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
                   { return a.name.compareNatural (b.name) < 0; });

        auto addItem = [onChosen] (juce::PopupMenu& target, const juce::PluginDescription& d, const juce::String& text)
        {
            target.addItem (text, [onChosen, d]
            {
                onChosen ([d] (te::Edit& edit) -> te::Plugin::Ptr
                {
                    return edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, d);
                });
            });
        };

        menu.addSectionHeader ("Tes plugins");

        if (externals.isEmpty())
        {
            menu.addItem ("Aucun plugin trouvé pour l'instant"_fr, false, false, [] {});
        }
        else
        {
            // Par catégorie (EQ, Dynamique, Espace...), comme les effets DOC ART
            for (auto& category : EffectChains::getCategoryOrder())
            {
                juce::PopupMenu sub;
                int n = 0;

                for (auto& d : externals)
                {
                    if (EffectChains::getCategory (d) != category)
                        continue;

                    addItem (sub, d, d.name + (d.manufacturerName.isNotEmpty() ? "  -  " + d.manufacturerName : juce::String())
                                       + "  (" + getPluginFormatLabel (d) + ")");
                    ++n;
                }

                if (n > 0)
                    menu.addSubMenu (category + "  (" + juce::String (n) + ")", sub);
            }

            // Par marque
            juce::StringArray manufacturers;

            for (auto& d : externals)
                manufacturers.addIfNotAlreadyThere (d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres"));

            manufacturers.sortNatural();
            juce::PopupMenu byMaker;

            for (auto& m : manufacturers)
            {
                juce::PopupMenu sub;

                for (auto& d : externals)
                    if ((d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres")) == m)
                        addItem (sub, d, d.name + "  (" + getPluginFormatLabel (d) + ")");

                byMaker.addSubMenu (m, sub);
            }

            menu.addSubMenu ("Par marque", byMaker);
        }

        menu.addSeparator();
        menu.addItem ("Rechercher mes plugins (VST3 / AU)...", [onScanRequested] { if (onScanRequested) onScanRequested(); });
    }
}
