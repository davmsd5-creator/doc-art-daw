#include "ProjectSafety.h"

namespace ProjectSafety
{

//==============================================================================
// Sauvegardes automatiques
juce::File getAutosaveFolder (const juce::File& projectFile)
{
    return projectFile.getParentDirectory().getChildFile ("Sauvegardes automatiques");
}

static juce::Array<juce::File> listByDate (const juce::File& folder, const juce::String& wildcard)
{
    auto files = folder.findChildFiles (juce::File::findFiles, false, wildcard);

    // La plus récente d'abord ; à la même seconde, le nom départage (il contient l'heure à la milliseconde)
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        const auto ta = a.getLastModificationTime().toMilliseconds() / 1000, tb = b.getLastModificationTime().toMilliseconds() / 1000;

        if (ta != tb)
            return ta > tb;

        // Sans l'extension : « ...-123)(2) » (écrite après, dans la même milliseconde) passe bien avant « ...-123) »
        return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) > 0;
    });

    return files;
}

juce::Array<juce::File> getAutosaves (const juce::File& projectFile)
{
    return listByDate (getAutosaveFolder (projectFile), "*.docart");
}

static std::map<juce::String, juce::int64>& lastWritten()
{
    static std::map<juce::String, juce::int64> m;
    return m;
}

juce::File writeAutosave (te::Edit& edit, const juce::File& projectFile)
{
    if (projectFile == juce::File())
        return {};

    edit.flushState();
    auto xml = edit.state.createXml();

    if (xml == nullptr)
        return {};

    const auto text = xml->toString();
    const auto hash = text.hashCode64();
    auto& last = lastWritten()[projectFile.getFullPathName()];

    // Rien n'a changé depuis la dernière sauvegarde automatique
    if (last == hash)
        return {};

    auto folder = getAutosaveFolder (projectFile);

    if (! folder.createDirectory())
        return {};

    const auto now = juce::Time::getCurrentTime();
    const auto stamp = now.formatted ("%Y-%m-%d %H-%M-%S") + "-" + juce::String (now.getMilliseconds()).paddedLeft ('0', 3);
    auto file = folder.getNonexistentChildFile (projectFile.getFileNameWithoutExtension() + " (auto " + stamp + ")", ".docart", false);

    // Écrit à côté puis remplace : une sauvegarde n'est jamais à moitié écrite
    juce::TemporaryFile temp (file);

    if (! temp.getFile().replaceWithText (text) || ! temp.overwriteTargetFileWithTemporary())
        return {};

    last = hash;

    // On garde les dernières
    auto all = getAutosaves (projectFile);

    for (int i = maxAutosaves; i < all.size(); ++i)
        all[i].deleteFile();

    auto ignored = listByDate (folder, "*.docart-ignoree");

    for (int i = maxAutosaves; i < ignored.size(); ++i)
        ignored[i].deleteFile();

    return file;
}

juce::File findNewerAutosave (const juce::File& projectFile)
{
    auto all = getAutosaves (projectFile);

    if (all.isEmpty())
        return {};

    const auto newest = all.getFirst();

    if (! projectFile.existsAsFile()
         || newest.getLastModificationTime() > projectFile.getLastModificationTime() + juce::RelativeTime::seconds (2.0))
        return newest;

    return {};
}

void discardNewerAutosaves (const juce::File& projectFile)
{
    const auto saved = projectFile.getLastModificationTime();

    for (auto& f : getAutosaves (projectFile))
        if (f.getLastModificationTime() > saved)
            f.moveFileTo (f.withFileExtension (".docart-ignoree"));
}

std::unique_ptr<te::Edit> loadAutosave (te::Engine& engine, const juce::File& autosave, const juce::File& projectFile)
{
    auto state = te::loadEditFromFile (engine, autosave, te::ProjectItemID {});

    if (! state.isValid())
        return {};

    Fx::CompPro::upgradeLegacyCompressors (state);

    auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);

    if (! id.isValid())
        id = te::ProjectItemID::createNewID (te::ProjectID {});

    te::Edit::Options options { engine, state, id };
    options.role = te::Edit::forEditing;
    options.editFileRetriever = [projectFile] { return projectFile; };
    options.filePathResolver = [projectFile] (const juce::String& p) { return EditHelpers::resolveProjectPath (projectFile, p); };
    options.numAudioTracks = 0;
    options.defaultMasterVolumedB = 0.0f;
    return te::Edit::createEdit (std::move (options));
}

juce::String describeTime (const juce::File& f)
{
    const auto t = f.getLastModificationTime();
    const auto now = juce::Time::getCurrentTime();

    if (t.getYear() == now.getYear() && t.getDayOfYear() == now.getDayOfYear())
        return t.formatted ("%H:%M");

    return t.formatted ("%d/%m %H:%M");
}

//==============================================================================
// Le témoin « session ouverte »
static juce::File& markerFolderForTests()
{
    static juce::File f;
    return f;
}

void setMarkerFolderForTests (const juce::File& f)
{
    markerFolderForTests() = f;
}

static juce::File getMarkerFile()
{
    auto folder = markerFolderForTests() != juce::File() ? markerFolderForTests()
                                                        : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("DOC ART STUDIO");
    return folder.getChildFile ("session-ouverte.txt");
}

void markOpen (const juce::File& projectFile)
{
    if (projectFile == juce::File())
        return;

    auto marker = getMarkerFile();
    marker.getParentDirectory().createDirectory();
    marker.replaceWithText (projectFile.getFullPathName());
}

void markClosed()
{
    getMarkerFile().deleteFile();
}

juce::File getUnclosedProject()
{
    auto marker = getMarkerFile();

    if (! marker.existsAsFile())
        return {};

    const juce::File f (marker.loadFileAsString().trim());
    return juce::File::isAbsolutePath (f.getFullPathName()) && f.existsAsFile() ? f : juce::File();
}

//==============================================================================
// Les fichiers audio de la session
namespace
{
    /** Toutes les références à des fichiers audio : les clips, et les prises supprimées (gardées pour les récupérer). */
    struct SourceUse
    {
        te::WaveAudioClip* clip = nullptr;   // un clip...
        juce::ValueTree deletedState;        // ...ou une prise supprimée
        juce::String name;
        juce::File file;
    };

    std::vector<SourceUse> findSourceUses (te::Edit& edit)
    {
        std::vector<SourceUse> uses;

        for (auto* t : te::getAudioTracks (edit))
        {
            for (auto* c : t->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c))
                    uses.push_back ({ w, {}, t->getName() + " : " + w->getName(), w->getSourceFileReference().getFile() });

            for (auto item : t->state.getChildWithName ("DOCART_TRASH"))
                for (auto clipState : item)
                    if (clipState.hasProperty (te::IDs::source))
                        uses.push_back ({ nullptr, clipState, t->getName() + " : " + item.getProperty ("takeName").toString() + " (supprimée)",
                                          te::SourceFileReference::findFileFromString (edit, clipState.getProperty (te::IDs::source).toString()) });
        }

        return uses;
    }

    void pointTo (te::Edit& edit, SourceUse& use, const juce::File& file)
    {
        if (use.clip != nullptr)
            use.clip->getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::chooseBest, false);
        else if (use.deletedState.isValid())
            use.deletedState.setProperty (te::IDs::source, te::SourceFileReference::findPathFromFile (edit, file, edit.alwaysUseRelativePaths),
                                          &edit.getUndoManager());
    }

    juce::File copyIntoProject (const juce::File& source, const juce::File& projectFolder)
    {
        if (source.isAChildOf (projectFolder))
            return source;

        auto audio = projectFolder.getChildFile ("Audio");
        audio.createDirectory();
        auto dest = audio.getChildFile (source.getFileName());

        // Le même fichier est déjà là (même taille) : on s'en sert
        if (dest.existsAsFile() && dest.getSize() == source.getSize())
            return dest;

        if (dest.exists())
            dest = audio.getNonexistentChildFile (source.getFileNameWithoutExtension(), source.getFileExtension(), false);

        return source.copyFileTo (dest) ? dest : juce::File();
    }
}

juce::Array<MissingFile> findMissingFiles (te::Edit& edit)
{
    juce::Array<MissingFile> list;

    for (auto& use : findSourceUses (edit))
    {
        if (use.file == juce::File() || use.file.existsAsFile())
            continue;

        bool merged = false;

        for (auto& m : list)
        {
            if (m.file == use.file)
            {
                m.clips.addIfNotAlreadyThere (use.name);
                merged = true;
            }
        }

        if (! merged)
            list.add ({ use.file, juce::StringArray (use.name) });
    }

    return list;
}

juce::String describeMissingFiles (const juce::Array<MissingFile>& missing)
{
    juce::StringArray parts;

    for (auto& m : missing)
        parts.add (m.file.getFileName() + " (" + m.clips.joinIntoString (", ") + ")");

    return parts.joinIntoString (", ");
}

int relinkMissingFiles (te::Edit& edit, const juce::File& searchFolder, const juce::File& projectFolder)
{
    const auto missing = findMissingFiles (edit);

    if (missing.isEmpty() || ! searchFolder.isDirectory())
        return 0;

    // Les noms cherchés, puis un seul passage dans le dossier (au plus 200 000 fichiers)
    std::map<juce::String, juce::File> wanted;

    for (auto& m : missing)
        wanted[m.file.getFileName().toLowerCase()] = juce::File();

    size_t found = 0;
    int visited = 0;

    for (const auto& entry : juce::RangedDirectoryIterator (searchFolder, true, "*", juce::File::findFiles))
    {
        if (++visited > 200000 || found == wanted.size())
            break;

        auto it = wanted.find (entry.getFile().getFileName().toLowerCase());

        if (it != wanted.end() && it->second == juce::File())
        {
            it->second = entry.getFile();
            ++found;
        }
    }

    // Chaque fichier retrouvé revient dans le dossier Audio de la session, et les clips s'y raccrochent
    int relinked = 0;
    auto uses = findSourceUses (edit);

    for (auto& m : missing)
    {
        const auto source = wanted[m.file.getFileName().toLowerCase()];

        if (source == juce::File())
            continue;

        const auto dest = copyIntoProject (source, projectFolder);

        if (dest == juce::File())
            continue;

        for (auto& use : uses)
            if (use.file == m.file)
                pointTo (edit, use, dest);

        ++relinked;
    }

    if (relinked > 0)
        edit.sendSourceFileUpdate();

    return relinked;
}

juce::Array<juce::File> findExternalFiles (te::Edit& edit, const juce::File& projectFolder)
{
    juce::Array<juce::File> list;

    for (auto& use : findSourceUses (edit))
        if (use.file.existsAsFile() && ! use.file.isAChildOf (projectFolder))
            list.addIfNotAlreadyThere (use.file);

    return list;
}

int gatherFiles (te::Edit& edit, const juce::File& projectFolder)
{
    const auto external = findExternalFiles (edit, projectFolder);
    auto uses = findSourceUses (edit);
    int copied = 0;

    for (auto& f : external)
    {
        const auto dest = copyIntoProject (f, projectFolder);

        if (dest == juce::File())
            continue;

        for (auto& use : uses)
            if (use.file == f)
                pointTo (edit, use, dest);

        ++copied;
    }

    if (copied > 0)
        edit.sendSourceFileUpdate();

    return copied;
}

} // namespace ProjectSafety
