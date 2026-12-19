#include <map>
#include "PresetLibrary.h"
#include "Dialogs.h"

namespace PresetLibrary
{

juce::StringArray getCategories()
{
    return { "Lead", "Chœurs"_fr, "Backs", "Ad-libs", "Bus vocal", "Mastering", "Voix parlée"_fr, "Créatif"_fr };
}

void confirmReplace (bool exists, const juce::String& what, std::function<void()> then)
{
    if (! exists)
    {
        if (then) then();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                    .withTitle ("Remplacer « "_fr + what + " » ?"_fr)
                                    .withMessage ("« "_fr + what + " » existe déjà dans tes réglages. Le remplacer par les réglages actuels ? "_fr
                                                  "L'ancienne version reste récupérable (Bibliothèque > Versions)."_fr)
                                    .withButton ("Remplacer", 1)
                                    .withButton ("Annuler", 0),
                                  [then] (int result)
    {
        if (result == 1 && then)
            then();
    });
}

bool presetExists (te::Plugin& plugin, const juce::String& name)
{
    return Presets::getNames (Presets::getKey (plugin)).contains (name.trim());
}

namespace
{
    juce::File presetsRoot()
    {
        return Presets::getFolder ("x").getParentDirectory();
    }

    juce::File presetFile (const juce::String& pluginKey, const juce::String& name)
    {
        return Presets::getFolder (pluginKey).getChildFile (juce::File::createLegalFileName (name.trim()) + ".xml");
    }

    bool matches (const juce::String& haystack, const juce::String& search)
    {
        return search.trim().isEmpty() || haystack.containsIgnoreCase (search.trim());
    }

    /** Archive la version actuelle d'un fichier XML (Versions/<nom>.v<N>.xml), renvoie son numéro (0 si aucun). */
    int archiveVersion (const juce::File& file)
    {
        auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr)
            return 0;

        const int v = juce::jmax (1, xml->getIntAttribute ("version", 1));
        auto dir = file.getParentDirectory().getChildFile ("Versions");
        dir.createDirectory();
        file.copyFileTo (dir.getChildFile (file.getFileNameWithoutExtension() + ".v" + juce::String (v) + ".xml"));
        return v;
    }

    juce::Array<int> versionsOf (const juce::File& file)
    {
        juce::Array<int> out;
        auto dir = file.getParentDirectory().getChildFile ("Versions");
        const auto prefix = file.getFileNameWithoutExtension() + ".v";

        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, prefix + "*.xml"))
        {
            const int v = f.getFileNameWithoutExtension().fromFirstOccurrenceOf (prefix, false, false).getIntValue();

            if (v > 0)
                out.addIfNotAlreadyThere (v);
        }

        out.sort();
        return out;
    }

    bool restoreVersion (const juce::File& file, int version)
    {
        auto src = file.getParentDirectory().getChildFile ("Versions")
                       .getChildFile (file.getFileNameWithoutExtension() + ".v" + juce::String (version) + ".xml");

        if (! src.existsAsFile())
            return false;

        const int current = archiveVersion (file);
        auto xml = juce::XmlDocument::parse (src);

        if (xml == nullptr)
            return false;

        xml->setAttribute ("version", juce::jmax (current, version) + 1);
        xml->setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));
        return xml->writeTo (file);
    }

    /** Met à jour des attributs d'un fichier XML en place (sans toucher aux paramètres). */
    bool annotate (const juce::File& file, std::function<void (juce::XmlElement&)> fn)
    {
        auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr)
            return false;

        fn (*xml);
        xml->setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));
        return xml->writeTo (file);
    }

    PresetInfo infoFromFile (const juce::File& f, const juce::XmlElement& xml)
    {
        PresetInfo i;
        i.name = xml.getStringAttribute ("name", f.getFileNameWithoutExtension());
        i.pluginKey = xml.getStringAttribute ("type");
        i.category = xml.getStringAttribute ("category");
        i.favourite = xml.getBoolAttribute ("favourite", false);
        i.version = juce::jmax (1, xml.getIntAttribute ("version", 1));
        i.file = f;
        return i;
    }
}

//==============================================================================
juce::Array<PresetInfo> listPresets (const juce::String& search, const juce::String& category,
                                     bool favouritesOnly, const juce::String& pluginKey)
{
    juce::Array<PresetInfo> out;
    auto root = presetsRoot();

    for (auto& dir : root.findChildFiles (juce::File::findDirectories, false))
    {
        if (dir.getFileName() == "Collections" || dir.getFileName() == "Versions")
            continue;

        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.xml"))
        {
            auto xml = juce::XmlDocument::parse (f);

            if (xml == nullptr || ! xml->hasTagName ("DOCART_REGLAGE"))
                continue;

            auto i = infoFromFile (f, *xml);

            if (pluginKey.isNotEmpty() && i.pluginKey != pluginKey)
                continue;

            if (category.isNotEmpty() && i.category != category)
                continue;

            if (favouritesOnly && ! i.favourite)
                continue;

            if (! matches (i.name + " " + i.pluginKey + " " + i.category, search))
                continue;

            out.add (i);
        }
    }

    std::sort (out.begin(), out.end(), [] (const PresetInfo& a, const PresetInfo& b)
    {
        if (a.favourite != b.favourite) return a.favourite;
        return a.name.compareNatural (b.name) < 0;
    });
    return out;
}

bool savePreset (te::Plugin& plugin, const juce::String& name, const juce::String& category)
{
    const auto key = Presets::getKey (plugin);
    auto file = presetFile (key, name);
    const int oldVersion = file.existsAsFile() ? archiveVersion (file) : 0;
    bool wasFavourite = false;
    juce::String oldCategory;

    if (auto xml = juce::XmlDocument::parse (file))
    {
        wasFavourite = xml->getBoolAttribute ("favourite", false);
        oldCategory = xml->getStringAttribute ("category");
    }

    if (! Presets::save (plugin, name))
        return false;

    return annotate (file, [&] (juce::XmlElement& xml)
    {
        xml.setAttribute ("category", category.isNotEmpty() ? category : oldCategory);
        xml.setAttribute ("favourite", wasFavourite ? 1 : 0);
        xml.setAttribute ("version", oldVersion + 1);
        if (! xml.hasAttribute ("created"))
            xml.setAttribute ("created", juce::Time::getCurrentTime().toISO8601 (true));
    });
}

bool renamePreset (const juce::String& pluginKey, const juce::String& oldName, const juce::String& newName)
{
    if (newName.trim().isEmpty() || oldName == newName.trim())
        return false;

    auto from = presetFile (pluginKey, oldName), to = presetFile (pluginKey, newName);

    if (! from.existsAsFile() || to.existsAsFile())
        return false;

    if (! annotate (from, [&] (juce::XmlElement& xml) { xml.setAttribute ("name", newName.trim()); }))
        return false;

    return from.moveFileTo (to);
}

bool duplicatePreset (const juce::String& pluginKey, const juce::String& name, const juce::String& newName)
{
    auto from = presetFile (pluginKey, name), to = presetFile (pluginKey, newName);

    if (! from.existsAsFile() || to.existsAsFile() || newName.trim().isEmpty())
        return false;

    if (! from.copyFileTo (to))
        return false;

    return annotate (to, [&] (juce::XmlElement& xml)
    {
        xml.setAttribute ("name", newName.trim());
        xml.setAttribute ("favourite", 0);   // la copie n'hérite pas du favori
        xml.setAttribute ("version", 1);
    });
}

bool setPresetFavourite (const juce::String& pluginKey, const juce::String& name, bool favourite)
{
    return annotate (presetFile (pluginKey, name),
                     [favourite] (juce::XmlElement& xml) { xml.setAttribute ("favourite", favourite ? 1 : 0); });
}

bool setPresetCategory (const juce::String& pluginKey, const juce::String& name, const juce::String& category)
{
    return annotate (presetFile (pluginKey, name),
                     [&] (juce::XmlElement& xml) { xml.setAttribute ("category", category); });
}

bool removePreset (const juce::String& pluginKey, const juce::String& name)
{
    return Presets::remove (pluginKey, name);
}

juce::Array<int> listPresetVersions (const juce::String& pluginKey, const juce::String& name)
{
    return versionsOf (presetFile (pluginKey, name));
}

bool restorePresetVersion (const juce::String& pluginKey, const juce::String& name, int version)
{
    return restoreVersion (presetFile (pluginKey, name), version);
}

bool exportPreset (const juce::String& pluginKey, const juce::String& name, const juce::File& destination)
{
    auto src = presetFile (pluginKey, name);
    return src.existsAsFile() && destination.getParentDirectory().createDirectory() && src.copyFileTo (destination);
}

juce::String importPreset (const juce::File& source)
{
    auto xml = juce::XmlDocument::parse (source);

    if (xml == nullptr || ! xml->hasTagName ("DOCART_REGLAGE"))
        return {};

    const auto key = xml->getStringAttribute ("type");
    const auto name = xml->getStringAttribute ("name", source.getFileNameWithoutExtension());

    if (key.isEmpty() || name.isEmpty())
        return {};

    auto dest = presetFile (key, name);

    if (dest.existsAsFile())
        archiveVersion (dest);

    dest.getParentDirectory().createDirectory();
    return source.copyFileTo (dest) ? name : juce::String();
}

//==============================================================================
const std::vector<FactoryPreset>& getFactoryPresets()
{
    static const std::vector<FactoryPreset> presets = {
        // Compresseur (docartComp) : rôles vocaux du cahier des charges §9.3
        { "Modern Lead", "docartComp", "Lead", { { "threshold", -20 }, { "ratio", 3 }, { "attack", 12 }, { "release", 140 }, { "knee", 6 } } },
        { "Afrobeat Lead", "docartComp", "Lead", { { "threshold", -24 }, { "ratio", 4 }, { "attack", 5 }, { "release", 80 }, { "knee", 3 }, { "sidechainHpf", 90 } } },
        { "Smooth Lead", "docartComp", "Lead", { { "threshold", -18 }, { "ratio", 2 }, { "attack", 25 }, { "release", 250 }, { "knee", 9 } } },
        { "Choir Compression", "docartComp", "Chœurs"_fr, { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 30 }, { "release", 300 }, { "knee", 9 } } },
        { "Harmony Control", "docartComp", "Chœurs"_fr, { { "threshold", -22 }, { "ratio", 3.5f }, { "attack", 15 }, { "release", 180 }, { "knee", 6 } } },
        { "Soft Backings", "docartComp", "Backs", { { "threshold", -18 }, { "ratio", 2 }, { "attack", 30 }, { "release", 280 }, { "knee", 9 } } },
        { "Present Backings", "docartComp", "Backs", { { "threshold", -23 }, { "ratio", 3.5f }, { "attack", 10 }, { "release", 120 }, { "knee", 4 } } },
        { "Aggressive Ad-libs", "docartComp", "Ad-libs", { { "threshold", -26 }, { "ratio", 6 }, { "attack", 3 }, { "release", 70 }, { "knee", 2 } } },
        { "Smooth Ad-libs", "docartComp", "Ad-libs", { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 18 }, { "release", 200 }, { "knee", 8 } } },
        { "Vocal Glue", "docartComp", "Bus vocal", { { "threshold", -16 }, { "ratio", 1.8f }, { "attack", 30 }, { "release", 300 }, { "autoRelease", 1 }, { "knee", 6 } } },
        { "Vocal Density", "docartComp", "Bus vocal", { { "threshold", -28 }, { "ratio", 5 }, { "attack", 8 }, { "release", 110 }, { "mix", 55 }, { "knee", 4 } } },
        { "Clean Speech", "docartComp", "Voix parlée"_fr, { { "threshold", -19 }, { "ratio", 2.5f }, { "attack", 8 }, { "release", 160 }, { "knee", 8 }, { "sidechainHpf", 100 } } },
        { "Podcast Voice", "docartComp", "Voix parlée"_fr, { { "threshold", -21 }, { "ratio", 3 }, { "attack", 6 }, { "release", 130 }, { "knee", 6 }, { "sidechainHpf", 80 } } },
        { "Parallel Vocal Punch", "docartComp", "Lead", { { "threshold", -35 }, { "ratio", 8 }, { "attack", 2 }, { "release", 100 }, { "mix", 40 } } },
        { "Afrobeat Vocal Density", "docartComp", "Bus vocal", { { "threshold", -32 }, { "ratio", 6 }, { "attack", 4 }, { "release", 90 }, { "mix", 45 }, { "sidechainHpf", 90 } } },
        // Voix (docartVoix) : chaîne voix complète par rôle
        { "Afrobeat Lead", "docartVoix", "Lead", { { "lowcut", 100 }, { "mud", -2.5f }, { "presence", 3 }, { "air", 3.5f }, { "deessfreq", 6500 }, { "deess", 6 }, { "threshold", -20 }, { "ratio", 3.5f }, { "attack", 8 }, { "release", 110 }, { "saturation", 15 }, { "output", 0 } } },
        { "Modern Lead", "docartVoix", "Lead", { { "lowcut", 90 }, { "mud", -2 }, { "presence", 2.5f }, { "air", 3 }, { "deessfreq", 6800 }, { "deess", 5 }, { "threshold", -19 }, { "ratio", 3 }, { "attack", 10 }, { "release", 130 }, { "saturation", 10 }, { "output", 0 } } },
        { "Smooth Lead", "docartVoix", "Lead", { { "lowcut", 85 }, { "mud", -1.5f }, { "presence", 1.5f }, { "air", 2 }, { "deessfreq", 6000 }, { "deess", 4 }, { "threshold", -16 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 180 }, { "saturation", 8 }, { "output", 0 } } },
        { "Choir Compression", "docartVoix", "Chœurs"_fr, { { "lowcut", 150 }, { "mud", -3 }, { "presence", -1 }, { "air", 3 }, { "deessfreq", 6500 }, { "deess", 7 }, { "threshold", -20 }, { "ratio", 3 }, { "attack", 12 }, { "release", 150 }, { "saturation", 5 }, { "output", -2 } } },
        { "Soft Backings", "docartVoix", "Backs", { { "lowcut", 140 }, { "mud", -2.5f }, { "presence", 0 }, { "air", 2.5f }, { "deessfreq", 6200 }, { "deess", 6 }, { "threshold", -18 }, { "ratio", 2.5f }, { "attack", 18 }, { "release", 200 }, { "saturation", 5 }, { "output", -3 } } },
        { "Aggressive Ad-libs", "docartVoix", "Ad-libs", { { "lowcut", 130 }, { "mud", -2 }, { "presence", 4.5f }, { "air", 2.5f }, { "deessfreq", 7000 }, { "deess", 5 }, { "threshold", -24 }, { "ratio", 5 }, { "attack", 4 }, { "release", 80 }, { "saturation", 30 }, { "output", -1 } } },
        { "Clean Speech", "docartVoix", "Voix parlée"_fr, { { "lowcut", 90 }, { "mud", -2 }, { "presence", 2 }, { "air", 1.5f }, { "deessfreq", 6500 }, { "deess", 5 }, { "threshold", -18 }, { "ratio", 2.5f }, { "attack", 8 }, { "release", 150 }, { "saturation", 5 }, { "output", 0 } } },
    };
    return presets;
}

juce::Array<PresetInfo> listFactoryPresets (const juce::String& search, const juce::String& category,
                                            const juce::String& pluginKey)
{
    juce::Array<PresetInfo> out;

    for (auto& p : getFactoryPresets())
    {
        if (pluginKey.isNotEmpty() && p.pluginKey != pluginKey)
            continue;

        if (category.isNotEmpty() && p.category != category)
            continue;

        if (! matches (p.name + " " + p.pluginKey + " " + p.category, search))
            continue;

        PresetInfo i;
        i.name = p.name; i.pluginKey = p.pluginKey; i.category = p.category; i.factory = true;
        out.add (i);
    }

    return out;
}

bool applyFactoryPreset (te::Plugin& plugin, const juce::String& name)
{
    for (auto& p : getFactoryPresets())
    {
        if (p.name != name || p.pluginKey != Presets::getKey (plugin))
            continue;

        plugin.edit.getUndoManager().beginNewTransaction ("Réglage d'usine : "_fr + name);

        for (auto& [id, value] : p.values)
            for (auto* param : plugin.getAutomatableParameters())
                if (param->paramID == id)
                    param->setParameter (value, juce::sendNotification);

        return true;
    }

    return false;
}

//==============================================================================
juce::File getCollectionsFolder()
{
    return presetsRoot().getChildFile ("Collections");
}

namespace
{
    juce::File collectionFile (const juce::String& name)
    {
        return getCollectionsFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".xml");
    }

    CollectionInfo collectionFromXml (const juce::File& f, const juce::XmlElement& xml)
    {
        CollectionInfo c;
        c.name = xml.getStringAttribute ("name", f.getFileNameWithoutExtension());
        c.category = xml.getStringAttribute ("category");
        c.project = xml.getStringAttribute ("project");
        c.favourite = xml.getBoolAttribute ("favourite", false);
        c.version = juce::jmax (1, xml.getIntAttribute ("version", 1));
        c.file = f;

        for (auto* e : xml.getChildWithTagNameIterator ("ITEM"))
            c.items.add ({ e->getStringAttribute ("type"), e->getStringAttribute ("preset"),
                           e->getBoolAttribute ("factory", false) });

        return c;
    }

    bool writeCollection (CollectionInfo& c, bool archive)
    {
        auto file = collectionFile (c.name);
        const int old = (archive && file.existsAsFile()) ? archiveVersion (file) : 0;
        juce::XmlElement xml ("DOCART_COLLECTION");
        xml.setAttribute ("name", c.name);
        xml.setAttribute ("category", c.category);
        xml.setAttribute ("project", c.project);
        xml.setAttribute ("favourite", c.favourite ? 1 : 0);
        xml.setAttribute ("version", archive ? old + 1 : juce::jmax (1, c.version));
        xml.setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));

        for (auto& item : c.items)
        {
            auto* e = xml.createNewChildElement ("ITEM");
            e->setAttribute ("type", item.pluginKey);
            e->setAttribute ("preset", item.presetName);
            e->setAttribute ("factory", item.factory ? 1 : 0);
        }

        file.getParentDirectory().createDirectory();
        c.file = file;
        return xml.writeTo (file);
    }

    bool readCollection (const juce::String& name, CollectionInfo& out)
    {
        auto f = collectionFile (name);
        auto xml = juce::XmlDocument::parse (f);

        if (xml == nullptr || ! xml->hasTagName ("DOCART_COLLECTION"))
            return false;

        out = collectionFromXml (f, *xml);
        return true;
    }
}

juce::Array<CollectionInfo> listCollections (const juce::String& search, const juce::String& category,
                                             bool favouritesOnly, const juce::String& project)
{
    juce::Array<CollectionInfo> out;

    for (auto& f : getCollectionsFolder().findChildFiles (juce::File::findFiles, false, "*.xml"))
    {
        auto xml = juce::XmlDocument::parse (f);

        if (xml == nullptr || ! xml->hasTagName ("DOCART_COLLECTION"))
            continue;

        auto c = collectionFromXml (f, *xml);

        if (c.project.isNotEmpty() && project.isNotEmpty() && c.project != project)
            continue;

        if (category.isNotEmpty() && c.category != category)
            continue;

        if (favouritesOnly && ! c.favourite)
            continue;

        juce::String hay = c.name + " " + c.category + " " + c.project;

        for (auto& item : c.items)
            hay << " " << item.presetName;

        if (! matches (hay, search))
            continue;

        out.add (c);
    }

    std::sort (out.begin(), out.end(), [] (const CollectionInfo& a, const CollectionInfo& b)
    {
        if (a.favourite != b.favourite) return a.favourite;
        return a.name.compareNatural (b.name) < 0;
    });
    return out;
}

bool createCollection (const juce::String& name, const juce::String& category, const juce::String& project)
{
    if (name.trim().isEmpty() || collectionFile (name).existsAsFile())
        return false;

    CollectionInfo c;
    c.name = name.trim(); c.category = category; c.project = project;
    return writeCollection (c, false);
}

bool renameCollection (const juce::String& oldName, const juce::String& newName)
{
    CollectionInfo c;

    if (! readCollection (oldName, c) || newName.trim().isEmpty() || collectionFile (newName).existsAsFile())
        return false;

    auto from = collectionFile (oldName);
    c.name = newName.trim();
    return writeCollection (c, false) && from.deleteFile();
}

bool duplicateCollection (const juce::String& name, const juce::String& newName)
{
    CollectionInfo c;

    if (! readCollection (name, c) || newName.trim().isEmpty() || collectionFile (newName).existsAsFile())
        return false;

    c.name = newName.trim();
    c.version = 1;
    c.favourite = false;   // la copie n'hérite pas du favori
    return writeCollection (c, false);
}

bool removeCollection (const juce::String& name)
{
    return collectionFile (name).deleteFile();
}

bool setCollectionFavourite (const juce::String& name, bool favourite)
{
    CollectionInfo c;
    if (! readCollection (name, c)) return false;
    c.favourite = favourite;
    return writeCollection (c, false);
}

bool setCollectionCategory (const juce::String& name, const juce::String& category)
{
    CollectionInfo c;
    if (! readCollection (name, c)) return false;
    c.category = category;
    return writeCollection (c, false);
}

bool addToCollection (const juce::String& collection, const CollectionItem& item)
{
    CollectionInfo c;

    if (! readCollection (collection, c))
        return false;

    for (auto& i : c.items)
        if (i.pluginKey == item.pluginKey && i.presetName == item.presetName && i.factory == item.factory)
            return true;   // déjà dedans

    c.items.add (item);
    return writeCollection (c, true);
}

bool removeFromCollection (const juce::String& collection, const CollectionItem& item)
{
    CollectionInfo c;

    if (! readCollection (collection, c))
        return false;

    for (int i = c.items.size(); --i >= 0;)
        if (c.items[i].pluginKey == item.pluginKey && c.items[i].presetName == item.presetName
            && c.items[i].factory == item.factory)
            c.items.remove (i);

    return writeCollection (c, true);
}

juce::Array<int> listCollectionVersions (const juce::String& name)
{
    return versionsOf (collectionFile (name));
}

bool restoreCollectionVersion (const juce::String& name, int version)
{
    return restoreVersion (collectionFile (name), version);
}

bool exportCollection (const juce::String& name, const juce::File& destination)
{
    CollectionInfo c;

    if (! readCollection (name, c))
        return false;

    juce::XmlElement xml ("DOCART_COLLECTION");
    xml.setAttribute ("name", c.name);
    xml.setAttribute ("category", c.category);
    xml.setAttribute ("project", c.project);
    xml.setAttribute ("favourite", c.favourite ? 1 : 0);
    xml.setAttribute ("version", c.version);

    for (auto& item : c.items)
    {
        auto* e = xml.createNewChildElement ("ITEM");
        e->setAttribute ("type", item.pluginKey);
        e->setAttribute ("preset", item.presetName);
        e->setAttribute ("factory", item.factory ? 1 : 0);

        // Les données réelles du preset voyagent avec la collection
        if (! item.factory)
            if (auto data = juce::XmlDocument::parse (presetFile (item.pluginKey, item.presetName)))
                e->addChildElement (data.release());
    }

    destination.getParentDirectory().createDirectory();
    return xml.writeTo (destination);
}

juce::String importCollection (const juce::File& source)
{
    auto xml = juce::XmlDocument::parse (source);

    if (xml == nullptr || ! xml->hasTagName ("DOCART_COLLECTION"))
        return {};

    auto c = collectionFromXml (source, *xml);

    if (c.name.isEmpty())
        return {};

    // Restaurer les presets embarqués (l'ancienne version est archivée, rien n'est perdu)
    for (auto* e : xml->getChildWithTagNameIterator ("ITEM"))
        if (auto* data = e->getChildByName ("DOCART_REGLAGE"))
        {
            auto dest = presetFile (e->getStringAttribute ("type"), e->getStringAttribute ("preset"));
            dest.getParentDirectory().createDirectory();

            if (dest.existsAsFile())
                archiveVersion (dest);

            data->writeTo (dest);
        }

    if (collectionFile (c.name).existsAsFile())
        archiveVersion (collectionFile (c.name));

    return writeCollection (c, false) ? c.name : juce::String();
}

} // namespace PresetLibrary

//==============================================================================
PresetLibraryPanel::PresetLibraryPanel (Actions a) : actions (std::move (a))
{
    search.setTextToShowWhenEmpty ("Rechercher un preset, une collection, une chaîne..."_fr, Theme::textDim);
    search.onTextChange = [this] { refresh(); };
    addAndMakeVisible (search);

    kindBox.addItemList ({ "Tout", "Presets", "Collections", "Chaînes"_fr }, 1);
    kindBox.setSelectedId (1, juce::dontSendNotification);
    kindBox.onChange = [this] { refresh(); };
    addAndMakeVisible (kindBox);

    categoryBox.addItem ("Toutes catégories"_fr, 1);
    categoryBox.addItemList (PresetLibrary::getCategories(), 2);
    categoryBox.setSelectedId (1, juce::dontSendNotification);
    categoryBox.onChange = [this] { refresh(); };
    addAndMakeVisible (categoryBox);

    favouritesOnly.onClick = [this] { refresh(); };
    addAndMakeVisible (favouritesOnly);

    list.setModel (this);
    list.setRowHeight (24);
    addAndMakeVisible (list);

    detail.setFont (Theme::font (12.5f));
    detail.setColour (juce::Label::textColourId, Theme::textDim);
    detail.setText ("Double-clic : charger sur la piste sélectionnée (chaîne) ou sur l'effet correspondant de la piste."_fr,
                    juce::dontSendNotification);
    addAndMakeVisible (detail);

    for (auto text : { juce::String ("Charger"), juce::String ("Favori"), juce::String ("Renommer"),
                        juce::String ("Dupliquer"), juce::String ("Supprimer"), juce::String ("Exporter..."),
                        juce::String ("Importer..."), juce::String ("Nouvelle collection"),
                        "Ajouter à une collection"_fr })
    {
        auto* b = buttons.add (new juce::TextButton (text));
        b->onClick = [this, text] { act (text); };
        addAndMakeVisible (b);
    }

    setSize (860, 560);
    refresh();
}

void PresetLibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);
}

void PresetLibraryPanel::resized()
{
    auto r = getLocalBounds().reduced (14);
    auto top = r.removeFromTop (30);
    search.setBounds (top.removeFromLeft (330));
    top.removeFromLeft (8);
    kindBox.setBounds (top.removeFromLeft (130));
    top.removeFromLeft (8);
    categoryBox.setBounds (top.removeFromLeft (170));
    top.removeFromLeft (8);
    favouritesOnly.setBounds (top);
    r.removeFromTop (8);
    detail.setBounds (r.removeFromBottom (34));
    auto row = r.removeFromBottom (32);
    const int w = row.getWidth() / juce::jmax (1, buttons.size());

    for (auto* b : buttons)
        b->setBounds (row.removeFromLeft (w).reduced (2, 2));

    r.removeFromBottom (6);
    list.setBounds (r);
}

int PresetLibraryPanel::getNumRows()
{
    return items.size();
}

void PresetLibraryPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, items.size()))
        return;

    auto& i = items.getReference (row);

    if (selected)
    {
        g.setColour (Theme::surface3);
        g.fillRect (0, 0, width, height);
    }

    g.setColour (Theme::text);
    g.setFont (Theme::font (13.0f));
    const auto kind = i.kind == Item::preset ? "Preset" : i.kind == Item::collection ? "Collection" : "Chaîne"_fr;
    juce::String text = (i.favourite ? "★ "_fr : "   ") + i.name + "   ·   "_fr + kind
                      + (i.factory ? " d'usine" : "")
                      + (i.category.isNotEmpty() ? "   ·   "_fr + i.category : "")
                      + (i.detail.isNotEmpty() ? "   ·   "_fr + i.detail : "");
    g.drawText (text, 8, 0, width - 16, height, juce::Justification::centredLeft, true);
}

namespace
{
    /** Nom simple de l'effet pour l'affichage (identifiant interne inchangé). */
    juce::String effectName (const juce::String& key)
    {
        static const std::map<juce::String, juce::String> names {
            { "docartVoix", "Voix" }, { "docartJustesse", "Justesse" },
            { "docartMaster", "Master" }, { "docartEq", "EQ Pro D 4" }, { "docartComp", "Comp Pro" },
            { "docartGate", "Gate" }, { "docartDeEsser", "De-Esser" }, { "docartTransient", "Transient" },
            { "docartLimiter", "Limiter" }, { "docartReverb", "Reverb" }, { "docartDelay", "Delay" },
            { "docartSaturation", "Saturation" }, { "docartImager", "Stéréo"_fr },
            { "docartBusComp", "SSL Bus" }, { "docartFet", "1176" }, { "docartOpto", "Opto" }, { "docartLa2a", "LA-2A" },
            { "docartAsa6a", "ASA-6A" }, { "docartVariMu", "Vari-Mu" }, { "docartDComp", "D-Comp" }, { "docartSoothe", "Soothe1" },
            { "docartLPro", "L-Pro" }, { "docartLimit2", "Limit 2" }, { "docartMaxim", "Maxim" }, { "docartSoftLimit", "SoftLimit" },
            { "docartMv2", "MV2" }, { "docartParallel", "Parallèle Comp"_fr }, { "docartDevilDoc", "Devil Doc" },
            { "docartC4", "Doc C4" }, { "docartC6", "Doc C6" }, { "docartMbPro", "MB Pro" },
            { "docartDynEq", "Égaliseur dynamique"_fr }, { "docartMbSat", "Saturation multibande" },
            { "docartEq31", "EQ 31 bandes" }, { "docartPultec", "Pultec" }, { "docartApiEq", "API" },
            { "docartNeveEq", "Neve" }, { "docartSslEq", "SSL" }
        };
        auto it = names.find (key);
        return it != names.end() ? it->second : key;
    }
}

void PresetLibraryPanel::refresh()
{
    items.clear();
    const auto q = search.getText();
    const auto cat = categoryBox.getSelectedId() <= 1 ? juce::String() : categoryBox.getText();
    const bool fav = favouritesOnly.getToggleState();
    const int kind = kindBox.getSelectedId();

    if (kind == 1 || kind == 2)
    {
        for (auto& p : PresetLibrary::listPresets (q, cat, fav))
            items.add ({ Item::preset, p.name, p.pluginKey, p.category,
                         effectName (p.pluginKey) + " · v"_fr + juce::String (p.version), p.favourite, false });

        if (! fav)
            for (auto& p : PresetLibrary::listFactoryPresets (q, cat))
                items.add ({ Item::preset, p.name, p.pluginKey, p.category, effectName (p.pluginKey), false, true });
    }

    if (kind == 1 || kind == 3)
        for (auto& c : PresetLibrary::listCollections (q, cat, fav,
                                                       actions.currentProject ? actions.currentProject() : juce::String()))
            items.add ({ Item::collection, c.name, {}, c.category,
                         juce::String (c.items.size()) + " preset(s)" + (c.project.isNotEmpty() ? " · projet "_fr + c.project : ""),
                         c.favourite, false });

    if (kind == 1 || kind == 4)
    {
        for (auto& c : EffectChains::listChains (q, cat, fav))
            items.add ({ Item::chain, c.name, {}, c.category,
                         c.describe + " · v"_fr + juce::String (c.version), c.favourite, false });

        if (! fav)
            for (auto& c : EffectChains::listFactoryChains (q, cat))
                items.add ({ Item::chain, c.name, {}, c.category, "Style "_fr + c.style + " · "_fr + c.describe, false, true });
    }

    list.updateContent();
    list.repaint();
}

PresetLibraryPanel::Item* PresetLibraryPanel::selected()
{
    const int row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, items.size()) ? &items.getReference (row) : nullptr;
}

void PresetLibraryPanel::message (const juce::String& m)
{
    detail.setText (m, juce::dontSendNotification);

    if (actions.showMessage)
        actions.showMessage (m);
}

void PresetLibraryPanel::askNameThen (const juce::String& title, const juce::String& initial,
                                      std::function<void (juce::String)> then)
{
    askForText (title, "Nom :"_fr, initial, "OK", [then] (juce::String name)
    {
        if (name.trim().isNotEmpty())
            then (name.trim());
    });
}

void PresetLibraryPanel::confirmThen (const juce::String& text, std::function<void()> then)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Confirmer")
                                      .withMessage (text)
                                      .withButton ("Supprimer", 1)
                                      .withButton ("Annuler", 0),
                                  [then] (int result) { if (result == 1) then(); });
}

void PresetLibraryPanel::listBoxItemDoubleClicked (int, const juce::MouseEvent&)
{
    act ("Charger");
}

void PresetLibraryPanel::act (const juce::String& action)
{
    using namespace PresetLibrary;
    juce::Component::SafePointer<PresetLibraryPanel> sp (this);

    if (action == "Nouvelle collection")
    {
        askNameThen ("Nouvelle collection", "Ma collection", [sp] (juce::String name)
        {
            if (sp == nullptr)
                return;

            juce::PopupMenu cats;
            cats.addItem ("Sans catégorie"_fr, [sp, name]
            {
                if (sp != nullptr && createCollection (name, {}, sp->actions.currentProject ? sp->actions.currentProject() : juce::String()))
                    sp->refresh();
            });

            for (auto& c : getCategories())
                cats.addItem (c, [sp, name, c]
                {
                    if (sp != nullptr && createCollection (name, c, sp->actions.currentProject ? sp->actions.currentProject() : juce::String()))
                        sp->refresh();
                });

            cats.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sp.getComponent()));
        });
        return;
    }

    if (action == "Importer...")
    {
        chooser = std::make_unique<juce::FileChooser> ("Importer un preset, une collection ou une chaîne"_fr,
                                                       juce::File(), "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [sp] (const juce::FileChooser& fc)
        {
            if (sp == nullptr || fc.getResult() == juce::File())
                return;

            auto f = fc.getResult();
            auto xml = juce::XmlDocument::parse (f);
            juce::String done;

            if (xml != nullptr && xml->hasTagName ("DOCART_REGLAGE"))         done = importPreset (f);
            else if (xml != nullptr && xml->hasTagName ("DOCART_COLLECTION")) done = importCollection (f);
            else if (xml != nullptr && xml->hasTagName ("DOCART_CHAINE"))     done = EffectChains::importChain (f);

            sp->message (done.isNotEmpty() ? "« "_fr + done + " » importé."_fr
                                           : "Ce fichier n'est pas un preset, une collection ou une chaîne DOC ART."_fr);
            sp->refresh();
        });
        return;
    }

    auto* i = selected();

    if (i == nullptr)
    {
        message ("Choisis d'abord un élément dans la liste."_fr);
        return;
    }

    const auto item = *i;

    if (action == "Charger")
    {
        if (item.kind == Item::preset && actions.loadPreset)
            message (actions.loadPreset (item.pluginKey, item.name, item.factory));
        else if (item.kind == Item::chain && actions.loadChain)
            message (actions.loadChain (item.name, item.factory));
        else if (item.kind == Item::collection)
            message ("Une collection regroupe des presets : double-clique un preset pour le charger, "
                     "ou filtre la liste sur « Presets »."_fr);
    }
    else if (action == "Favori")
    {
        if (item.factory)
            message ("Les éléments d'usine ne se modifient pas : duplique-les dans tes réglages pour les personnaliser."_fr);
        else if (item.kind == Item::preset)
            setPresetFavourite (item.pluginKey, item.name, ! item.favourite);
        else if (item.kind == Item::collection)
            setCollectionFavourite (item.name, ! item.favourite);
        else
            EffectChains::setChainFavourite (item.name, ! item.favourite);

        refresh();
    }
    else if (action == "Renommer" || action == "Dupliquer")
    {
        if (item.factory)
        {
            message ("Élément d'usine : charge-le, puis enregistre-le sous ton nom."_fr);
            return;
        }

        askNameThen (action, action == "Dupliquer" ? item.name + " copie" : item.name,
                     [sp, item, action] (juce::String name)
        {
            if (sp == nullptr)
                return;

            bool ok = false;

            if (item.kind == Item::preset)
                ok = action == "Renommer" ? renamePreset (item.pluginKey, item.name, name)
                                          : duplicatePreset (item.pluginKey, item.name, name);
            else if (item.kind == Item::collection)
                ok = action == "Renommer" ? renameCollection (item.name, name)
                                          : duplicateCollection (item.name, name);
            else
                ok = action == "Renommer" ? EffectChains::renameChain (item.name, name)
                                          : EffectChains::duplicateChain (item.name, name);

            sp->message (ok ? "C'est fait : « "_fr + name + " »." : "Impossible (nom déjà pris ?)."_fr);
            sp->refresh();
        });
    }
    else if (action == "Supprimer")
    {
        if (item.factory)
        {
            message ("Les éléments d'usine ne se suppriment pas."_fr);
            return;
        }

        confirmThen ("Supprimer définitivement « "_fr + item.name + " » ?"_fr, [sp, item]
        {
            if (sp == nullptr)
                return;

            if (item.kind == Item::preset)          removePreset (item.pluginKey, item.name);
            else if (item.kind == Item::collection) removeCollection (item.name);
            else                                    EffectChains::remove (item.name);

            sp->message ("« "_fr + item.name + " » supprimé."_fr);
            sp->refresh();
        });
    }
    else if (action == "Exporter...")
    {
        chooser = std::make_unique<juce::FileChooser> ("Exporter « "_fr + item.name + " »",
                                                       juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                                                           .getChildFile (juce::File::createLegalFileName (item.name) + ".xml"),
                                                       "*.xml");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [sp, item] (const juce::FileChooser& fc)
        {
            if (sp == nullptr || fc.getResult() == juce::File())
                return;

            bool ok = false;

            if (item.kind == Item::preset && ! item.factory)
                ok = exportPreset (item.pluginKey, item.name, fc.getResult());
            else if (item.kind == Item::collection)
                ok = exportCollection (item.name, fc.getResult());
            else if (item.kind == Item::chain && ! item.factory)
                ok = EffectChains::exportChain (item.name, fc.getResult());

            sp->message (ok ? "Exporté : "_fr + fc.getResult().getFullPathName()
                            : "Export impossible pour cet élément."_fr);
        });
    }
    else if (action == "Ajouter à une collection"_fr)
    {
        if (item.kind != Item::preset)
        {
            message ("Seuls les presets s'ajoutent à une collection."_fr);
            return;
        }

        juce::PopupMenu m;
        auto cols = listCollections ({}, {}, false,
                                     actions.currentProject ? actions.currentProject() : juce::String());

        if (cols.isEmpty())
            m.addItem ("(aucune collection : crée-en une d'abord)"_fr, false, false, [] {});

        for (auto& c : cols)
            m.addItem (c.name, [sp, item, name = c.name]
            {
                if (sp != nullptr && addToCollection (name, { item.pluginKey, item.name, item.factory }))
                    sp->message ("« "_fr + item.name + " » ajouté à la collection « "_fr + name + " »."_fr);
            });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }
}
