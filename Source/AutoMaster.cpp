#include "AutoMaster.h"
#include "Mixer.h"

namespace AutoMaster
{

namespace
{
    juce::String comma (float v, int decimals = 1)  { return juce::String (v, decimals).replaceCharacter ('.', ','); }
    juce::String signedDb (float v)                 { return (v > 0.04f ? "+" : "") + comma (v) + " dB"; }
    juce::String plainDb (float v)                  { return comma (v) + " dB"; }

    void styleButton (juce::TextButton& b, const juce::String& text, bool primary)
    {
        b.setButtonText (text);
        b.setColour (juce::TextButton::buttonColourId, primary ? Theme::gold : Theme::surface3);
        b.setColour (juce::TextButton::textColourOffId, primary ? juce::Colours::black : Theme::text);
    }
}

MasterPlugin* addMasterPlugin (te::Edit& edit)
{
    auto& list = edit.getMasterPluginList();

    if (Mixer::getInserts (list).size() >= Mixer::numInsertSlots)
        return nullptr;

    auto plugin = edit.getPluginCache().createNewPlugin (MasterPlugin::xmlTypeName, {});
    Mixer::insertAt (list, plugin, Mixer::getInserts (list).size());
    return dynamic_cast<MasterPlugin*> (plugin.get());
}

//==============================================================================
// Le calcul
//==============================================================================
struct Job::Shared
{
    std::atomic<bool> cancelled { false };
    std::atomic<float> progress { 0.0f };
    juce::CriticalSection lock;
    juce::String status;

    void setStatus (const juce::String& s)
    {
        const juce::ScopedLock sl (lock);
        status = s;
    }

    juce::String getStatus()
    {
        const juce::ScopedLock sl (lock);
        return status;
    }
};

struct Job::SearchOutcome
{
    bool ok = false;
    juce::String error;
    Loudness::Analysis before;
    float gainDb = 0.0f, predictedLufs = -100.0f, maxLimitingDb = 0.0f;
    int tries = 0;
};

Job::Job (te::Edit& e, const juce::File& session) : edit (e), sessionFile (session), shared (std::make_shared<Shared>())
{
}

Job::~Job()
{
    *alive = false;
    shared->cancelled = true;
    render.reset();

    if (tempFolder != juce::File())
        tempFolder.deleteRecursively();
}

float Job::getProgress() const
{
    switch (stage)
    {
        case 1:  return 0.4f * (render != nullptr ? render->getProgress() : 0.0f);
        case 2:  return 0.4f + 0.3f * shared->progress.load();
        case 3:  return 0.7f + 0.27f * (render != nullptr ? render->getProgress() : 0.0f);
        case 4:  return 0.98f;
        default: return running ? 0.0f : 1.0f;
    }
}

juce::String Job::getStatus() const
{
    return shared->getStatus();
}

Export::Options Job::renderOptions (const juce::String& name) const
{
    Export::Options o;
    o.mix = true;
    o.stems = false;
    o.range = Export::Range::wholeSong;
    o.bitDepth = 32;                        // en flottant : rien n'est coupé au-dessus de 0 dB
    o.sampleRate = renderSampleRate;
    o.normaliseMix = false;
    o.folder = tempFolder;
    o.baseName = "rendu";
    o.mixName = name;
    return o;
}

void Job::start (std::function<void (const Result&)> onDone)
{
    callback = std::move (onDone);
    running = true;
    result = {};

    // Rien n'est changé dans la session avant d'avoir le résultat : DOC ART Master sera ajouté (ou rallumé)
    // avec son Gain, d'un coup, à la fin du calcul
    if (auto* master = findMasterPlugin (edit))
    {
        masterID = master->itemID;
        result.settings = master->getSettings();
    }
    else if (Mixer::getInserts (edit.getMasterPluginList()).size() >= Mixer::numInsertSlots)
    {
        result.error = "Les 8 cases d'effets du Master sont prises : enlève un effet du Master (console, F3), puis recommence."_fr;
        finish();
        return;
    }

    result.previousGainDb = result.settings.gainDb;

    tempFolder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("DOC ART STUDIO master " + juce::Uuid().toString().substring (0, 8));
    tempFolder.createDirectory();
    renderPremaster();
}

void Job::renderPremaster()
{
    stage = 1;
    shared->setStatus ("1/3 - J'écoute ton mix : rendu du morceau, sans DOC ART Master..."_fr);

    auto o = renderOptions ("avant");
    o.prepareCopy = [id = masterID] (te::Edit& copy)
    {
        for (auto p : copy.getMasterPluginList())
            if (p->itemID == id)
                p->setEnabled (false);

        // Le fader du Master agit après DOC ART Master : il sera remis à 0 dB, comme ici
        if (auto mv = copy.getMasterVolumePlugin())
            mv->setVolumeDb (0.0f);
    };

    render = std::make_unique<Export::Job> (edit, sessionFile, o);
    std::weak_ptr<bool> weak = alive;

    render->start ([this, weak] (const Export::Result& r)
    {
        // On sort d'abord du rendu (il ne peut pas être détruit pendant qu'il appelle)
        juce::MessageManager::callAsync ([this, weak, r]
        {
            auto a = weak.lock();

            if (a == nullptr || ! *a)
                return;

            render.reset();

            if (! r.ok || r.files.isEmpty())
            {
                result.error = r.error.isNotEmpty() ? r.error : juce::String ("Le rendu du mix a échoué."_fr);
                finish();
                return;
            }

            searchFrom (r.files.getFirst());
        });
    });
}

void Job::searchFrom (const juce::File& file)
{
    stage = 2;
    shared->progress = 0.0f;
    shared->setStatus ("2/3 - Je mesure ton mix..."_fr);

    auto sh = shared;
    auto settings = result.settings;
    std::weak_ptr<bool> weak = alive;

    juce::Thread::launch ([this, weak, sh, settings, file]() mutable
    {
        SearchOutcome out;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            out.error = "Le rendu du mix est illisible."_fr;
        }
        else
        {
            const int nc = (int) juce::jlimit (1u, 2u, reader->numChannels);
            const double sr = reader->sampleRate;
            juce::AudioBuffer<float> mix (nc, (int) reader->lengthInSamples);
            reader->read (&mix, 0, mix.getNumSamples(), 0, true, nc > 1);
            reader.reset();

            out.before = Loudness::analyse (mix, sr, true);

            if (out.before.integrated < -70.0f)
            {
                out.error = "Le morceau est silencieux : il n'y a rien à masteriser."_fr;
            }
            else
            {
                // Le Gain : essais successifs (la loudness monte un peu moins vite que le Gain quand le limiteur travaille)
                struct Try { float gain, lufs, limiting; };
                std::vector<Try> tries;
                float g = juce::jlimit (-12.0f, 24.0f, targetLufs - out.before.integrated);
                constexpr int maxTries = 8;

                for (int it = 0; it < maxTries && ! sh->cancelled; ++it)
                {
                    sh->progress = (float) it / (float) maxTries;
                    settings.gainDb = g;
                    float limiting = 0.0f;
                    const auto processed = MasterDsp::renderOffline (mix, sr, settings, &limiting);
                    const float lufs = Loudness::analyse (processed, sr, false).integrated;
                    tries.push_back ({ g, lufs, limiting });
                    sh->setStatus ("2/3 - Je cherche le bon volume : essai "_fr + juce::String (it + 1) + ", Gain " + signedDb (g)
                                     + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + Loudness::lufsText (lufs));

                    if (std::abs (lufs - targetLufs) <= 0.05f)
                        break;

                    float slope = 1.0f;

                    if (tries.size() >= 2)
                    {
                        const auto& prev = tries[tries.size() - 2];

                        if (std::abs (g - prev.gain) > 0.01f)
                            slope = juce::jlimit (0.15f, 1.0f, (lufs - prev.lufs) / (g - prev.gain));
                    }

                    const float next = juce::jlimit (-12.0f, 24.0f, g + (targetLufs - lufs) / slope);

                    if (std::abs (next - g) < 0.01f)
                        break;      // au bout du réglage (-12 ou +24 dB)

                    g = next;
                }

                if (sh->cancelled)
                {
                    out.error = "Annulé"_fr;
                }
                else if (! tries.empty())
                {
                    auto best = tries.front();

                    for (auto& t : tries)
                        if (std::abs (t.lufs - targetLufs) < std::abs (best.lufs - targetLufs))
                            best = t;

                    out.ok = true;
                    out.gainDb = std::round (best.gain * 100.0f) / 100.0f;
                    out.predictedLufs = best.lufs;
                    out.maxLimitingDb = best.limiting;
                    out.tries = (int) tries.size();
                }
            }
        }

        sh->progress = 1.0f;

        juce::MessageManager::callAsync ([this, weak, out]
        {
            auto a = weak.lock();

            if (a != nullptr && *a)
                searchDone (out);
        });
    });
}

void Job::searchDone (const SearchOutcome& out)
{
    if (! out.ok)
    {
        result.error = out.error;
        finish();
        return;
    }

    result.before = out.before;
    result.gainDb = out.gainDb;
    result.maxLimitingDb = out.maxLimitingDb;
    result.tries = out.tries;

    // Une seule action à annuler : ajouter (ou rallumer) DOC ART Master, et son Gain
    edit.getUndoManager().beginNewTransaction ("Préparer le master pour le streaming"_fr);
    MasterPlugin* master = nullptr;

    if (masterID.isValid())
    {
        for (auto p : edit.getMasterPluginList())
            if (p->itemID == masterID)
                master = dynamic_cast<MasterPlugin*> (p);

        if (master == nullptr)
        {
            result.error = "DOC ART Master a été enlevé du Master pendant le calcul."_fr;
            finish();
            return;
        }
    }
    else
    {
        master = addMasterPlugin (edit);
        result.added = master != nullptr;

        if (master == nullptr)
        {
            result.error = "Les 8 cases d'effets du Master sont prises : enlève un effet du Master (console, F3), puis recommence."_fr;
            finish();
            return;
        }

        masterID = master->itemID;
    }

    if (! master->isEnabled())
        master->setEnabled (true);

    if (auto mv = edit.getMasterVolumePlugin(); mv != nullptr && std::abs (mv->getVolumeDb()) > 0.01f)
    {
        result.masterFaderReset = true;
        result.masterFaderWasDb = mv->getVolumeDb();
        mv->setVolumeDb (0.0f);
    }

    master->gain->setParameter (out.gainDb, juce::sendNotificationSync);
    result.settings = master->getSettings();
    verify();
}

void Job::verify()
{
    stage = 3;
    shared->setStatus ("3/3 - Je vérifie le master : rendu du morceau avec DOC ART Master..."_fr);

    render = std::make_unique<Export::Job> (edit, sessionFile, renderOptions ("apres"));
    std::weak_ptr<bool> weak = alive;

    render->start ([this, weak] (const Export::Result& r)
    {
        juce::MessageManager::callAsync ([this, weak, r]
        {
            auto a = weak.lock();

            if (a == nullptr || ! *a)
                return;

            render.reset();

            if (! r.ok || r.files.isEmpty())
            {
                result.error = r.error.isNotEmpty() ? r.error : juce::String ("Le rendu du master a échoué."_fr);
                finish();
                return;
            }

            stage = 4;
            const auto file = r.files.getFirst();

            juce::Thread::launch ([this, weak, file]
            {
                const auto after = Loudness::analyseFile (file);

                juce::MessageManager::callAsync ([this, weak, after]
                {
                    auto a2 = weak.lock();

                    if (a2 == nullptr || ! *a2)
                        return;

                    result.after = after;
                    result.ok = after.ok;
                    result.reached = after.ok && std::abs (after.integrated - targetLufs) <= 0.5f;

                    if (! after.ok)
                        result.error = "Le master n'a pas pu être mesuré."_fr;

                    finish();
                });
            });
        });
    });
}

void Job::finish()
{
    running = false;
    stage = 0;

    if (tempFolder != juce::File())
        tempFolder.deleteRecursively();

    if (callback)
        callback (result);
}

//==============================================================================
// L'explication
//==============================================================================
juce::String explain (const Result& r)
{
    juce::String t;
    const auto& s = r.settings;
    const float before = r.before.integrated, after = r.after.integrated;

    t << "COMPRENDRE TON MASTER\n\n";

    t << "1. La loudness, en LUFS\n";
    t << "Les plateformes ne regardent pas les crêtes : elles mesurent la loudness, le volume que l'oreille ressent, en LUFS "
         "(norme ITU-R BS.1770). Plus le chiffre est proche de 0, plus c'est fort. « Intégrée » veut dire : en moyenne sur tout "
         "le morceau, sans compter les silences.\n"_fr;

    if (before > -99.0f)
    {
        if (before < targetLufs - 0.5f)
            t << "Ton mix était à "_fr << Loudness::lufsText (before) << ", plus faible que -14 : sur YouTube, il serait resté plus bas que les "
                 "autres morceaux (YouTube ne monte jamais le son), et Spotify ne l'aurait monté que si ses crêtes le permettaient. "
                 "DOC ART Master l'a monté de "_fr << plainDb (after - before) << ".\n";
        else if (before > targetLufs + 0.5f)
            t << "Ton mix était à "_fr << Loudness::lufsText (before) << ", plus fort que -14 : les plateformes l'auraient baissé de toute "
                 "façon. DOC ART Master l'a ramené vers -14 : tu entends maintenant ce qu'elles joueront.\n"_fr;
        else
            t << "Ton mix était déjà à "_fr << Loudness::lufsText (before) << ", tout près de -14 : DOC ART Master l'a juste ajusté, "
                 "et surtout protégé des crêtes.\n"_fr;
    }

    t << "\n2. Pourquoi -14 LUFS\n";
    t << "Spotify, YouTube, Tidal et Amazon Music jouent la musique vers -14 LUFS ; Deezer vers -15 et Apple Music vers -16. "
         "Un morceau plus fort est baissé : le pousser plus fort ne le rend pas plus fort pour l'auditeur, et trop de limiteur "
         "lui enlève son punch. À -14 LUFS, ton morceau est joué tel que tu l'as fait, à côté des autres.\n"_fr;

    t << "\n3. La crête réelle, en dBTP\n"_fr;
    t << "Entre deux échantillons, l'onde peut monter plus haut que les échantillons eux-mêmes : c'est la crête réelle "
         "(« true peak »). Quand la plateforme convertit ton WAV en MP3, AAC ou Ogg, ces crêtes grandissent un peu. "
         "Avec 1 dB de marge (-1 dBTP), rien ne sature après la conversion. Spotify conseille même -2 dBTP pour un master "
         "plus fort que -14 LUFS.\n"_fr;

    if (r.before.truePeak > -1.0f)
        t << "Ton mix montait à "_fr << Loudness::dbtpText (r.before.truePeak) << " : sans le limiteur, il aurait pu saturer après la conversion.\n"_fr;

    t << "\n4. Ce que fait DOC ART Master (la dernière case d'effet du Master)\n"_fr;
    t << "- Gain (" << signedDb (r.gainDb) << ") : il monte (ou baisse) tout le morceau. C'est le réglage trouvé ici, en "_fr
      << juce::String (r.tries) << (r.tries > 1 ? " essais.\n" : " essai.\n");
    t << "- Coupe-bas (" << juce::String (juce::roundToInt (s.lowCutHz)) << " Hz) : il enlève les infra-basses qu'on n'entend pas mais qui prennent de la place.\n"_fr;
    t << "- Grave (" << signedDb (s.bassDb) << ") et Air (" << signedDb (s.airDb)
      << ") : un peu de chaleur vers 100 Hz et de brillance vers 10 kHz, en douceur.\n";
    t << "- Colle (" << juce::String (juce::roundToInt (s.glue * 100.0f)) << " %) : un compresseur lent qui soude la voix et le beat.\n";
    t << "- Limiteur (plafond " << Loudness::dbtpText (s.ceilingDb) << ") : il regarde 2 ms en avance et baisse juste les crêtes qui dépasseraient. "_fr;

    const float lim = r.maxLimitingDb;

    if (lim < 0.5f)
        t << "Ici, il ne travaille presque pas : ton mix a de la marge.\n";
    else if (lim <= 3.0f)
        t << "Ici, il baisse au plus de "_fr << plainDb (lim) << " : on ne l'entend presque pas.\n";
    else if (lim <= 6.0f)
        t << "Ici, il baisse au plus de "_fr << plainDb (lim) << " : c'est normal pour un morceau d'aujourd'hui ; écoute quand même le refrain.\n"_fr;
    else
        t << "Ici, il baisse au plus de "_fr << plainDb (lim) << " : c'est beaucoup, le son peut s'écraser. Pour l'aider : baisse un peu les "
             "crêtes dans le mix (le kick, la caisse claire, les « t » et les « k » de la voix), ou choisis le réglage "
             "« Doux (garde les nuances) » de DOC ART Master.\n"_fr;

    if (r.masterFaderReset)
        t << "- Le fader du Master était à "_fr << signedDb (r.masterFaderWasDb) << " : il agit après DOC ART Master (il aurait changé le volume "
             "final et pu faire saturer), donc il est remis à 0 dB.\n"_fr;

    if (! r.reached && after > -99.0f)
        t << "Attention : le master est à "_fr << Loudness::lufsText (after) << ", pas à -14. "_fr
          << (r.gainDb >= 23.9f ? juce::String ("Il faudrait plus de +24 dB : monte d'abord les pistes dans la console (F3), puis recommence."_fr)
                                : juce::String ("Le limiteur ne peut pas monter plus sans écraser le son : baisse un peu les crêtes du mix, puis recommence."_fr))
          << "\n";

    t << "\n5. La plage de loudness, en LU\n";
    t << "C'est l'écart entre les passages calmes et les passages forts du morceau ("_fr << Loudness::luText (r.after.range)
      << " ici). Plus elle est petite, plus le morceau est « à fond » tout le temps ; plus elle est grande, plus il respire. "
         "Le master ne doit pas l'écraser : compare-la avec celle de ton mix ("_fr << Loudness::luText (r.before.range) << ").\n";

    t << "\n6. Et maintenant\n";
    t << "- Écoute le passage le plus fort (le refrain) : la voix doit rester devant, le kick ne doit pas « pomper ».\n"_fr;
    t << "- Compare avec un morceau que tu aimes, lui aussi joué vers -14 LUFS sur Spotify : au même volume, tu compares enfin le son.\n"_fr;
    t << "- Laisse le fader du Master à 0 dB : il agit après DOC ART Master. Pour changer le volume final, c'est le Gain de DOC ART Master.\n"_fr;
    t << "- Si tu changes le mix, refais Projet > Préparer le master pour le streaming.\n"_fr;
    t << "- Exporte le master : WAV 24 bits, 44,1 kHz, un format accepté par les distributeurs. Ne le normalise pas et ne le "
         "convertis pas toi-même en MP3 : la plateforme s'en charge.\n"_fr;
    return t;
}

//==============================================================================
// La fenêtre
//==============================================================================
Panel::Panel (te::Edit& e, const juce::File& session) : edit (e), sessionFile (session)
{
    progressBar.setColour (juce::ProgressBar::foregroundColourId, Theme::gold);
    progressBar.setColour (juce::ProgressBar::backgroundColourId, Theme::surface3);
    progressBar.setPercentageDisplay (true);
    addAndMakeVisible (progressBar);

    lesson.setMultiLine (true, true);
    lesson.setReadOnly (true);
    lesson.setScrollbarsShown (true);
    lesson.setCaretVisible (false);
    lesson.setFont (Theme::font (13.5f));
    lesson.setColour (juce::TextEditor::backgroundColourId, Theme::surface2);
    lesson.setColour (juce::TextEditor::textColourId, Theme::text);
    lesson.setColour (juce::TextEditor::outlineColourId, Theme::border);
    lesson.setColour (juce::TextEditor::focusedOutlineColourId, Theme::border);
    addChildComponent (lesson);

    styleButton (exportButton, "Exporter le master (WAV 24 bits)", true);
    styleButton (openButton, "Ouvrir DOC ART Master", false);
    styleButton (revealButton, "Afficher le fichier", false);
    styleButton (closeButton, "Fermer", false);

    exportButton.onClick = [this] { exportMaster (Export::getDefaultFolder (sessionFile)); };
    openButton.onClick = [this] { if (onOpenMaster) onOpenMaster(); };
    revealButton.onClick = [this] { if (exportedFile.existsAsFile()) exportedFile.revealToUser(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };

    addChildComponent (exportButton);
    addChildComponent (openButton);
    addChildComponent (revealButton);
    addAndMakeVisible (closeButton);

    setSize (900, 720);
}

Panel::~Panel()
{
    stopTimer();
    exportJob.reset();
    job.reset();
}

void Panel::start()
{
    done = false;
    job = std::make_unique<Job> (edit, sessionFile);
    startTimerHz (10);

    job->start ([this] (const Result& r)
    {
        result = r;
        done = true;
        showResult();
    });
}

void Panel::timerCallback()
{
    if (job != nullptr && ! done)
        progress = job->getProgress();
    else if (exportJob != nullptr)
        progress = exportJob->getProgress();

    if (done && exportJob == nullptr)
        stopTimer();

    repaint();
}

void Panel::showResult()
{
    progress = 1.0;
    progressBar.setVisible (false);
    lesson.setText (result.ok ? explain (result) : juce::String(), false);
    lesson.setVisible (result.ok);
    exportButton.setVisible (result.ok);
    openButton.setVisible (findMasterPlugin (edit) != nullptr);
    resized();
    repaint();
}

void Panel::exportMaster (const juce::File& folder, std::function<void (const juce::File&)> onDone)
{
    if (exportJob != nullptr)
        return;

    Export::Options o;
    o.mix = true;
    o.stems = false;
    o.range = Export::Range::wholeSong;
    o.bitDepth = 24;
    o.sampleRate = renderSampleRate;
    o.normaliseMix = false;
    o.folder = folder;
    o.baseName = sessionFile.getFileNameWithoutExtension();
    o.mixName = "master";

    exportJob = std::make_unique<Export::Job> (edit, sessionFile, o);
    exportStatus = "Export du master en cours..."_fr;
    exportButton.setEnabled (false);
    progress = 0.0;
    progressBar.setVisible (true);
    resized();
    startTimerHz (10);

    auto safe = juce::Component::SafePointer<Panel> (this);

    exportJob->start ([safe, onDone, folder] (const Export::Result& r)
    {
        juce::MessageManager::callAsync ([safe, onDone, folder, r]
        {
            if (safe == nullptr)
                return;

            safe->exportJob.reset();
            safe->exportButton.setEnabled (true);
            safe->progressBar.setVisible (false);

            if (r.ok && ! r.files.isEmpty())
            {
                juce::MouseCursor::showWaitCursor();
                safe->exportedFile = r.files.getFirst();
                safe->exportedAnalysis = Loudness::analyseFile (safe->exportedFile);
                juce::MouseCursor::hideWaitCursor();
                safe->exportStatus = "Master exporté : « "_fr + safe->exportedFile.getFileName() + " » ("_fr
                                       + Loudness::lufsText (safe->exportedAnalysis.integrated) + ", "
                                       + Loudness::dbtpText (safe->exportedAnalysis.truePeak) + "), dans le dossier « "_fr
                                       + folder.getFileName() + " »."_fr;
                safe->revealButton.setVisible (true);
            }
            else
            {
                safe->exportedFile = juce::File();
                safe->exportStatus = "L'export a échoué : "_fr + r.error;
            }

            safe->resized();
            safe->repaint();

            if (onDone)
                onDone (safe->exportedFile);
        });
    });
}

void Panel::resized()
{
    auto r = getLocalBounds().reduced (20, 0);
    auto bottom = r.removeFromBottom (60).withTrimmedTop (14).withTrimmedBottom (14);
    closeButton.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (10);
    openButton.setBounds (bottom.removeFromRight (190));
    bottom.removeFromRight (10);
    exportButton.setBounds (bottom.removeFromRight (250));
    revealButton.setBounds (bottom.removeFromLeft (150));

    if (! done)
        progressBar.setBounds (20, 128, getWidth() - 40, 22);
    else
        progressBar.setBounds (20, getHeight() - 100, getWidth() - 40, 16);

    lesson.setBounds (20, 300, getWidth() - 40, getHeight() - 300 - 100);
}

void Panel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);

    g.setColour (Theme::text);
    g.setFont (Theme::font (19.0f, true));
    g.drawText ("Le master pour le streaming", 20, 16, getWidth() - 40, 26, juce::Justification::centredLeft, false);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (13.0f));
    g.drawText ("Objectif : -14 LUFS intégré et une crête réelle sous -1 dBTP, comme le conseille Spotify (YouTube, Deezer, Apple Music suivent)."_fr,
                20, 44, getWidth() - 40, 18, juce::Justification::centredLeft, true);

    if (! done)
    {
        g.setColour (Theme::text);
        g.setFont (Theme::font (14.0f, true));
        g.drawText (job != nullptr ? job->getStatus() : juce::String(), 20, 92, getWidth() - 40, 22, juce::Justification::centredLeft, true);
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (12.5f));
        g.drawFittedText ("Le morceau est rendu deux fois (avant et après DOC ART Master) : ça prend quelques secondes à une minute selon "
                          "sa longueur et tes effets. Rien ne change dans ta session pendant le calcul : DOC ART Master et son Gain arrivent à la fin."_fr,
                          20, 160, getWidth() - 40, 40, juce::Justification::topLeft, 2, 1.0f);
        return;
    }

    if (! result.ok)
    {
        g.setColour (Theme::mute);
        g.setFont (Theme::font (14.0f, true));
        g.drawFittedText (result.error, 20, 92, getWidth() - 40, 60, juce::Justification::topLeft, 3, 1.0f);
        return;
    }

    // Le tableau : avant, après, objectif
    const int cols[] = { 20, 280, 460, 640 };
    const int widths[] = { 250, 170, 170, getWidth() - 660 };
    int y = 84;

    g.setFont (Theme::captionFont());
    g.setColour (Theme::textFaint);
    const juce::String heads[] = { "", "TON MIX (AVANT)", "LE MASTER (APRÈS)"_fr, "OBJECTIF" };

    for (int c = 0; c < 4; ++c)
        g.drawText (heads[c], cols[c], y, widths[c], 16, juce::Justification::centredLeft, false);

    y += 22;
    const bool lufsOk = std::abs (result.after.integrated - targetLufs) <= 0.5f;
    const bool peakOk = result.after.truePeak <= result.settings.ceilingDb + 0.1f;

    auto row = [&] (const juce::String& label, const juce::String& a, const juce::String& b, const juce::String& goal, int state)
    {
        g.setColour (Theme::surface2);
        g.fillRoundedRectangle (16.0f, (float) y - 2.0f, (float) getWidth() - 32.0f, 28.0f, 4.0f);
        g.setFont (Theme::font (13.5f, true));
        g.setColour (Theme::text);
        g.drawText (label, cols[0] + 6, y, widths[0], 24, juce::Justification::centredLeft, false);
        g.setFont (Theme::font (14.0f, true));
        g.setColour (Theme::textDim);
        g.drawText (a, cols[1], y, widths[1], 24, juce::Justification::centredLeft, false);
        g.setColour (state > 0 ? Theme::play : (state < 0 ? Theme::mute : Theme::text));
        g.drawText (b, cols[2], y, widths[2], 24, juce::Justification::centredLeft, false);
        g.setFont (Theme::font (12.5f));
        g.setColour (Theme::textDim);
        g.drawText (goal, cols[3], y, widths[3], 24, juce::Justification::centredLeft, true);
        y += 32;
    };

    row ("Loudness intégrée"_fr, Loudness::lufsText (result.before.integrated), Loudness::lufsText (result.after.integrated),
         "-14 LUFS (0,5 près)"_fr, lufsOk ? 1 : -1);
    row ("Crête réelle"_fr, Loudness::dbtpText (result.before.truePeak), Loudness::dbtpText (result.after.truePeak),
         "sous " + Loudness::dbtpText (result.settings.ceilingDb), peakOk ? 1 : -1);
    row ("Passage le plus fort (3 s)", Loudness::lufsText (result.before.shortTermMax), Loudness::lufsText (result.after.shortTermMax),
         "pour info", 0);
    row ("Plage de loudness", Loudness::luText (result.before.range), Loudness::luText (result.after.range),
         "garder la musique vivante", 0);

    y += 4;
    g.setFont (Theme::font (13.0f));
    g.setColour (Theme::text);
    g.drawText ("DOC ART Master : Gain "_fr + signedDb (result.gainDb) + ", plafond " + Loudness::dbtpText (result.settings.ceilingDb)
                  + (result.maxLimitingDb < 0.1f ? juce::String (". Le limiteur n'a presque rien à faire."_fr)
                                                 : ". Le limiteur baisse les crêtes de "_fr + plainDb (result.maxLimitingDb) + " au plus fort."_fr),
                20, y, getWidth() - 40, 20, juce::Justification::centredLeft, true);
    y += 22;

    const bool ready = lufsOk && peakOk;
    g.setFont (Theme::font (13.5f, true));
    g.setColour (ready ? Theme::play : Theme::mute);
    g.drawText (ready ? juce::String ("Prêt pour le streaming : les plateformes le joueront au bon volume, sans saturer. Cmd+Z pour revenir."_fr)
                      : juce::String ("Pas tout à fait prêt : lis le point 4 ci-dessous."_fr),
                20, y, getWidth() - 40, 20, juce::Justification::centredLeft, true);

    if (exportStatus.isNotEmpty())
    {
        g.setFont (Theme::font (12.5f));
        g.setColour (exportedFile.existsAsFile() ? Theme::text : Theme::textDim);
        g.drawFittedText (exportStatus, 20, getHeight() - 92, getWidth() - 40, 32, juce::Justification::centredLeft, 2, 1.0f);
    }
}

} // namespace AutoMaster
