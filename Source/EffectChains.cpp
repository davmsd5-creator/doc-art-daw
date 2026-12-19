#include "EffectChains.h"
#include "Mixer.h"

namespace EffectChains
{

static juce::File& testRoot()
{
    static juce::File f;
    return f;
}

void setRootFolderForTests (const juce::File& f)
{
    testRoot() = f;
}

juce::File getFolder()
{
    if (testRoot() != juce::File())
        return testRoot();

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("DOC ART STUDIO").getChildFile ("Chaînes d'effets"_fr);
}

static juce::File fileFor (const juce::String& name)
{
    return getFolder().getChildFile (juce::File::createLegalFileName (name.trim()) + ".xml");
}

juce::StringArray getNames()
{
    juce::StringArray names;

    for (auto& f : getFolder().findChildFiles (juce::File::findFiles, false, "*.xml"))
        if (auto xml = juce::XmlDocument::parse (f); xml != nullptr && xml->hasTagName ("DOCART_CHAINE"))
            names.add (xml->getStringAttribute ("name", f.getFileNameWithoutExtension()));

    names.sortNatural();
    return names;
}

/** Les réglages d'un effet, sans son automation ni son identifiant (un nouveau sera donné au chargement). */
static juce::ValueTree stripForChain (te::Plugin& p)
{
    p.flushPluginStateToValueTree();
    auto s = p.state.createCopy();
    s.removeProperty (te::IDs::id, nullptr);

    for (int i = s.getNumChildren(); --i >= 0;)
        if (s.getChild (i).hasType (te::IDs::AUTOMATIONCURVE))
            s.removeChild (i, nullptr);

    return s;
}

namespace
{
    int archiveChainVersion (const juce::File& file)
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

    bool annotateChain (const juce::File& file, std::function<void (juce::XmlElement&)> fn)
    {
        auto xml = juce::XmlDocument::parse (file);

        if (xml == nullptr || ! xml->hasTagName ("DOCART_CHAINE"))
            return false;

        fn (*xml);
        xml->setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));
        return xml->writeTo (file);
    }

    juce::String displayNameForType (const juce::String& type)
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
        auto it = names.find (type);
        return it != names.end() ? it->second : type;
    }

    ChainInfo chainInfoFromXml (const juce::XmlElement& xml, const juce::String& fallbackName)
    {
        ChainInfo c;
        c.name = xml.getStringAttribute ("name", fallbackName);
        c.category = xml.getStringAttribute ("category");
        c.favourite = xml.getBoolAttribute ("favourite", false);
        c.version = juce::jmax (1, xml.getIntAttribute ("version", 1));

        for (auto* e : xml.getChildIterator())
        {
            auto s = juce::ValueTree::fromXml (*e);
            c.pluginNames.add (displayNameForType (s.getType().toString()));
        }

        c.describe = c.pluginNames.joinIntoString (" > ");
        return c;
    }
}

bool save (te::PluginList& list, const juce::String& name)
{
    return save (list, name, {});
}

bool save (te::PluginList& list, const juce::String& name, const juce::String& category)
{
    const auto inserts = Mixer::getInserts (list);

    if (name.trim().isEmpty() || inserts.isEmpty())
        return false;

    auto f = fileFor (name);
    const int oldVersion = f.existsAsFile() ? archiveChainVersion (f) : 0;
    bool wasFavourite = false;
    juce::String oldCategory;

    if (auto old = juce::XmlDocument::parse (f))
    {
        wasFavourite = old->getBoolAttribute ("favourite", false);
        oldCategory = old->getStringAttribute ("category");
    }

    juce::XmlElement xml ("DOCART_CHAINE");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("version", oldVersion + 1);
    xml.setAttribute ("category", category.isNotEmpty() ? category : oldCategory);
    xml.setAttribute ("favourite", wasFavourite ? 1 : 0);
    xml.setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));

    for (auto* p : inserts)
        if (auto e = stripForChain (*p).createXml())
            xml.addChildElement (e.release());

    return f.getParentDirectory().createDirectory() && xml.writeTo (f);
}

int load (te::PluginList& list, const juce::String& name, bool replace)
{
    auto xml = juce::XmlDocument::parse (fileFor (name));

    if (xml == nullptr || ! xml->hasTagName ("DOCART_CHAINE"))
        return 0;

    auto& edit = list.getEdit();

    if (replace)
    {
        for (auto* p : Mixer::getInserts (list))
        {
            p->hideWindowForShutdown();
            Mixer::removeInsert (*p);
        }
    }

    int added = 0;

    for (auto* e : xml->getChildIterator())
    {
        const int slot = Mixer::getInserts (list).size();

        if (slot >= Mixer::numInsertSlots)
            break;

        auto s = juce::ValueTree::fromXml (*e);

        if (! s.isValid())
            continue;

        edit.createNewItemID().writeID (s, nullptr);

        if (auto p = edit.getPluginCache().createNewPlugin (s))
        {
            Mixer::insertAt (list, p, slot);
            ++added;
        }
    }

    return added;
}

bool remove (const juce::String& name)
{
    return fileFor (name).deleteFile();
}

juce::String describe (te::PluginList& list)
{
    juce::StringArray names;

    for (auto* p : Mixer::getInserts (list))
    {
        // Noms simples à l'affichage pour les effets natifs (identifiants internes inchangés)
        const auto type = p->getPluginType();
        names.add (type.startsWith ("docart") ? displayNameForType (type)
                                              : EditHelpers::getPluginDisplayName (*p).upToFirstOccurrenceOf (" (", false, false));
    }

    return names.joinIntoString (" > ");
}

//==============================================================================
// Gestionnaire de chaînes vocales (§21)
juce::Array<ChainInfo> listChains (const juce::String& search, const juce::String& category, bool favouritesOnly)
{
    juce::Array<ChainInfo> out;

    for (auto& f : getFolder().findChildFiles (juce::File::findFiles, false, "*.xml"))
    {
        auto xml = juce::XmlDocument::parse (f);

        if (xml == nullptr || ! xml->hasTagName ("DOCART_CHAINE"))
            continue;

        auto c = chainInfoFromXml (*xml, f.getFileNameWithoutExtension());

        if (category.isNotEmpty() && c.category != category)
            continue;

        if (favouritesOnly && ! c.favourite)
            continue;

        if (search.trim().isNotEmpty()
            && ! (c.name + " " + c.category + " " + c.describe).containsIgnoreCase (search.trim()))
            continue;

        out.add (c);
    }

    std::sort (out.begin(), out.end(), [] (const ChainInfo& a, const ChainInfo& b)
    {
        if (a.favourite != b.favourite) return a.favourite;
        return a.name.compareNatural (b.name) < 0;
    });
    return out;
}

bool renameChain (const juce::String& oldName, const juce::String& newName)
{
    auto from = fileFor (oldName), to = fileFor (newName);

    if (! from.existsAsFile() || to.existsAsFile() || newName.trim().isEmpty())
        return false;

    if (! annotateChain (from, [&] (juce::XmlElement& xml) { xml.setAttribute ("name", newName.trim()); }))
        return false;

    return from.moveFileTo (to);
}

bool duplicateChain (const juce::String& name, const juce::String& newName)
{
    auto from = fileFor (name), to = fileFor (newName);

    if (! from.existsAsFile() || to.existsAsFile() || newName.trim().isEmpty() || ! from.copyFileTo (to))
        return false;

    return annotateChain (to, [&] (juce::XmlElement& xml)
    {
        xml.setAttribute ("name", newName.trim());
        xml.setAttribute ("version", 1);
        xml.setAttribute ("favourite", 0);   // la copie n'hérite pas du favori
    });
}

bool setChainFavourite (const juce::String& name, bool favourite)
{
    return annotateChain (fileFor (name),
                          [favourite] (juce::XmlElement& xml) { xml.setAttribute ("favourite", favourite ? 1 : 0); });
}

bool setChainCategory (const juce::String& name, const juce::String& category)
{
    return annotateChain (fileFor (name),
                          [&] (juce::XmlElement& xml) { xml.setAttribute ("category", category); });
}

bool exportChain (const juce::String& name, const juce::File& destination)
{
    auto src = fileFor (name);
    return src.existsAsFile() && destination.getParentDirectory().createDirectory() && src.copyFileTo (destination);
}

juce::String importChain (const juce::File& source)
{
    auto xml = juce::XmlDocument::parse (source);

    if (xml == nullptr || ! xml->hasTagName ("DOCART_CHAINE"))
        return {};

    const auto name = xml->getStringAttribute ("name", source.getFileNameWithoutExtension());

    if (name.isEmpty())
        return {};

    auto dest = fileFor (name);
    dest.getParentDirectory().createDirectory();

    if (dest.existsAsFile())
        archiveChainVersion (dest);

    return source.copyFileTo (dest) ? name : juce::String();
}

juce::Array<int> listChainVersions (const juce::String& name)
{
    juce::Array<int> out;
    auto file = fileFor (name);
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

bool restoreChainVersion (const juce::String& name, int version)
{
    auto file = fileFor (name);
    auto src = file.getParentDirectory().getChildFile ("Versions")
                   .getChildFile (file.getFileNameWithoutExtension() + ".v" + juce::String (version) + ".xml");
    auto xml = juce::XmlDocument::parse (src);

    if (xml == nullptr)
        return false;

    const int current = archiveChainVersion (file);
    xml->setAttribute ("version", juce::jmax (current, version) + 1);
    xml->setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));
    return xml->writeTo (file);
}

juce::StringArray chainPluginNames (const juce::String& name)
{
    auto xml = juce::XmlDocument::parse (fileFor (name));
    return xml != nullptr ? chainInfoFromXml (*xml, name).pluginNames : juce::StringArray();
}

bool movePluginInChain (const juce::String& name, int from, int to)
{
    auto file = fileFor (name);
    auto xml = juce::XmlDocument::parse (file);

    if (xml == nullptr || ! xml->hasTagName ("DOCART_CHAINE"))
        return false;

    const int n = xml->getNumChildElements();

    if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to)
        return false;

    archiveChainVersion (file);
    std::unique_ptr<juce::XmlElement> moved (xml->getChildElement (from));
    xml->removeChildElement (moved.get(), false);
    xml->insertChildElement (moved.release(), to);
    xml->setAttribute ("version", xml->getIntAttribute ("version", 1) + 1);
    xml->setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));
    return xml->writeTo (file);
}

bool setPluginEnabledInChain (const juce::String& name, int index, bool enabled)
{
    auto file = fileFor (name);
    auto xml = juce::XmlDocument::parse (file);

    if (xml == nullptr || ! xml->hasTagName ("DOCART_CHAINE")
        || ! juce::isPositiveAndBelow (index, xml->getNumChildElements()))
        return false;

    archiveChainVersion (file);
    auto* child = xml->getChildElement (index);
    child->setAttribute (te::IDs::enabled.toString(), enabled ? 1 : 0);
    xml->setAttribute ("version", xml->getIntAttribute ("version", 1) + 1);
    xml->setAttribute ("modified", juce::Time::getCurrentTime().toISO8601 (true));
    return xml->writeTo (file);
}

juce::String compareChains (const juce::String& a, const juce::String& b)
{
    auto loadXml = [] (const juce::String& name)
    {
        return juce::XmlDocument::parse (fileFor (name));
    };

    auto xa = loadXml (a), xb = loadXml (b);

    if (xa == nullptr || xb == nullptr)
        return "Comparaison impossible : une des chaînes est introuvable."_fr;

    auto infoA = chainInfoFromXml (*xa, a), infoB = chainInfoFromXml (*xb, b);
    juce::String out;
    out << "« "_fr << a << " » : " << infoA.describe << "\n"
        << "« "_fr << b << " » : " << infoB.describe << "\n";

    if (infoA.pluginNames == infoB.pluginNames)
        out << "Mêmes effets, dans le même ordre."_fr;
    else
        out << "Effets ou ordre différents."_fr;

    // Réglages différents, effet par effet (même position, même type)
    int diffs = 0;
    const int n = juce::jmin (xa->getNumChildElements(), xb->getNumChildElements());

    for (int i = 0; i < n; ++i)
    {
        auto* ca = xa->getChildElement (i);
        auto* cb = xb->getChildElement (i);

        if (ca->getTagName() != cb->getTagName())
            continue;

        for (int at = 0; at < ca->getNumAttributes(); ++at)
        {
            const auto attr = ca->getAttributeName (at);

            if (attr == "id")
                continue;

            if (ca->getAttributeValue (at) != cb->getStringAttribute (attr))
                ++diffs;
        }
    }

    out << "\n" << diffs << " réglage(s) différent(s) à position égale."_fr;
    return out;
}

namespace
{
    struct FactoryStep
    {
        const char* type;
        bool enabled = true;
        std::vector<std::pair<const char*, float>> values;
    };

    struct FactoryChain
    {
        const char* name;
        juce::String category;
        std::vector<FactoryStep> steps;
    };

    const std::vector<FactoryChain>& factoryChains()
    {
        static const std::vector<FactoryChain> chains = {
            { "Afrobeat Lead Chain", "Lead", {
                { "docartVoix", true, { { "lowcut", 100 }, { "mud", -2.5f }, { "presence", 3 }, { "air", 3.5f },
                                        { "deess", 6 }, { "threshold", -20 }, { "ratio", 3.5f }, { "attack", 8 },
                                        { "release", 110 }, { "saturation", 15 } } },
                { "docartComp", true, { { "threshold", -24 }, { "ratio", 4 }, { "attack", 5 }, { "release", 80 },
                                        { "knee", 3 }, { "sidechainHpf", 90 } } },
                { "docartDeEsser", true, { { "frequency", 6800 }, { "threshold", -30 }, { "range", 6 } } },
                { "docartSaturation", true, { { "drive", 7 }, { "type", 1 }, { "exciter", 20 }, { "mix", 70 } } },
                { "docartDelay", true, { { "note", 6 }, { "feedback", 30 }, { "ducking", 45 }, { "mix", 18 } } },
                { "docartReverb", true, { { "space", 3 }, { "decay", 1.8f }, { "predelay", 40 }, { "mix", 16 } } } } },
            { "Modern Lead Vocal", "Lead", {
                { "docartVoix", true, { { "lowcut", 90 }, { "mud", -2 }, { "presence", 2.5f }, { "air", 3 },
                                        { "threshold", -19 }, { "ratio", 3 }, { "saturation", 10 } } },
                { "docartEq", true, { { "hpOn", 1 }, { "hpFreq", 90 }, { "hmFreq", 3000 }, { "hmGain", 2 },
                                      { "highFreq", 12000 }, { "highGain", 1.5f } } },
                { "docartComp", true, { { "threshold", -20 }, { "ratio", 3 }, { "attack", 12 }, { "release", 140 } } },
                { "docartReverb", true, { { "space", 1 }, { "decay", 2.0f }, { "predelay", 30 }, { "mix", 14 } } } } },
            { "Smooth Vocal Chain", "Lead", {
                { "docartVoix", true, { { "lowcut", 85 }, { "mud", -1.5f }, { "presence", 1.5f }, { "air", 2 },
                                        { "threshold", -16 }, { "ratio", 2.5f }, { "attack", 15 }, { "release", 180 },
                                        { "saturation", 8 } } },
                { "docartComp", true, { { "threshold", -18 }, { "ratio", 2 }, { "attack", 25 }, { "release", 250 }, { "knee", 9 } } },
                { "docartReverb", true, { { "space", 2 }, { "decay", 2.6f }, { "predelay", 30 }, { "mix", 18 } } } } },
            { "Wide Backing Vocals", "Backs", {
                { "docartVoix", true, { { "lowcut", 140 }, { "mud", -2.5f }, { "presence", 0 }, { "air", 2.5f },
                                        { "threshold", -18 }, { "ratio", 2.5f }, { "output", -3 } } },
                { "docartImager", true, { { "midWidth", 150 }, { "highWidth", 160 }, { "monoBass", 1 } } },
                { "docartDelay", true, { { "note", 5 }, { "mode", 1 }, { "feedback", 35 }, { "mix", 20 } } },
                { "docartReverb", true, { { "space", 2 }, { "decay", 2.8f }, { "width", 130 }, { "mix", 22 } } } } },
            { "Choir Bus", "Chœurs"_fr, {
                { "docartEq", true, { { "hpOn", 1 }, { "hpFreq", 120 }, { "lmGain", -2 }, { "lmFreq", 300 },
                                      { "highFreq", 12000 }, { "highGain", 2 } } },
                { "docartComp", true, { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 30 }, { "release", 300 }, { "knee", 9 } } },
                { "docartImager", true, { { "midWidth", 140 }, { "highWidth", 150 } } },
                { "docartReverb", true, { { "space", 2 }, { "size", 140 }, { "decay", 3.5f }, { "width", 130 }, { "mix", 24 } } } } },
            { "Aggressive Ad-libs", "Ad-libs", {
                { "docartVoix", true, { { "lowcut", 130 }, { "presence", 4.5f }, { "air", 2.5f },
                                        { "threshold", -24 }, { "ratio", 5 }, { "attack", 4 }, { "release", 80 },
                                        { "saturation", 30 }, { "output", -1 } } },
                { "docartComp", true, { { "threshold", -26 }, { "ratio", 6 }, { "attack", 3 }, { "release", 70 } } },
                { "docartSaturation", true, { { "drive", 14 }, { "type", 2 }, { "mix", 60 } } },
                { "docartDelay", true, { { "note", 5 }, { "mode", 1 }, { "feedback", 45 }, { "ducking", 35 }, { "mix", 24 } } } } },
            { "Clean Speech", "Voix parlée"_fr, {
                { "docartVoix", true, { { "lowcut", 90 }, { "mud", -2 }, { "presence", 2 }, { "air", 1.5f },
                                        { "threshold", -18 }, { "ratio", 2.5f }, { "saturation", 5 } } },
                { "docartComp", true, { { "threshold", -19 }, { "ratio", 2.5f }, { "attack", 8 }, { "release", 160 },
                                        { "sidechainHpf", 100 } } },
                { "docartLimiter", true, { { "gain", 2 }, { "ceiling", -1 } } } } },
            { "Afrobeat Backs", "Backs", {
                { "docartVoix", true, { { "lowcut", 150 }, { "mud", -3 }, { "presence", 1 }, { "air", 3 },
                                        { "deess", 5 }, { "threshold", -20 }, { "ratio", 3 }, { "output", -4 } } },
                { "docartImager", true, { { "midWidth", 145 }, { "highWidth", 160 }, { "monoBass", 1 } } },
                { "docartDelay", true, { { "note", 6 }, { "feedback", 25 }, { "ducking", 40 }, { "mix", 14 } } },
                { "docartReverb", true, { { "space", 3 }, { "decay", 2.2f }, { "predelay", 30 }, { "mix", 20 } } } } },
            { "Afrobeat Ad-libs", "Ad-libs", {
                { "docartVoix", true, { { "lowcut", 160 }, { "presence", 3.5f }, { "air", 3 },
                                        { "threshold", -22 }, { "ratio", 4 }, { "attack", 6 }, { "release", 90 },
                                        { "saturation", 20 }, { "output", -3 } } },
                { "docartSaturation", true, { { "drive", 9 }, { "type", 1 }, { "mix", 50 } } },
                { "docartDelay", true, { { "note", 5 }, { "mode", 1 }, { "feedback", 40 }, { "ducking", 45 }, { "mix", 22 } } },
                { "docartReverb", true, { { "space", 3 }, { "decay", 1.6f }, { "predelay", 20 }, { "mix", 15 } } } } },
        };
        return chains;
    }

    /** Le style musical d'une chaîne d'usine (en plus de son rôle vocal). */
    juce::String styleFor (const juce::String& name)
    {
        if (name.startsWith ("Afrobeat"))   return "Afrobeat";
        if (name == "Modern Lead Vocal" || name == "Wide Backing Vocals")  return "Pop / urbain";
        if (name == "Smooth Vocal Chain")   return "R&B / soul";
        if (name == "Choir Bus")            return "Gospel / chorale";
        if (name == "Aggressive Ad-libs")   return "Rap / trap";
        if (name == "Clean Speech")         return "Parole (podcast, voix off)";
        return {};
    }
}

juce::StringArray getFactoryStyles()
{
    juce::StringArray out;

    for (auto& fc : factoryChains())
        out.addIfNotAlreadyThere (styleFor (fc.name));

    out.removeEmptyStrings();
    return out;
}

juce::Array<ChainInfo> listFactoryChains (const juce::String& search, const juce::String& category)
{
    juce::Array<ChainInfo> out;

    for (auto& fc : factoryChains())
    {
        ChainInfo c;
        c.name = fc.name;
        c.category = fc.category;
        c.style = styleFor (fc.name);
        c.factory = true;

        for (auto& s : fc.steps)
            c.pluginNames.add (displayNameForType (s.type));

        c.describe = c.pluginNames.joinIntoString (" > ");

        if (category.isNotEmpty() && c.category != category)
            continue;

        if (search.trim().isNotEmpty()
            && ! (c.name + " " + c.category + " " + c.style + " " + c.describe).containsIgnoreCase (search.trim()))
            continue;

        out.add (c);
    }

    return out;
}

int loadFactoryChain (te::PluginList& list, const juce::String& name, bool replace)
{
    for (auto& fc : factoryChains())
    {
        if (name != fc.name)
            continue;

        auto& edit = list.getEdit();

        if (replace)
            for (auto* p : Mixer::getInserts (list))
            {
                p->hideWindowForShutdown();
                Mixer::removeInsert (*p);
            }

        int added = 0;

        for (auto& step : fc.steps)
        {
            const int slot = Mixer::getInserts (list).size();

            if (slot >= Mixer::numInsertSlots)
                break;

            if (auto p = edit.getPluginCache().createNewPlugin (step.type, {}))
            {
                for (auto& [id, value] : step.values)
                    for (auto* param : p->getAutomatableParameters())
                        if (param->paramID == id)
                            param->setParameter (value, juce::sendNotification);

                p->setEnabled (step.enabled);
                Mixer::insertAt (list, p, slot);
                ++added;
            }
        }

        return added;
    }

    return 0;
}


//==============================================================================
juce::Array<Missing> findMissing (te::Edit& edit)
{
    juce::Array<Missing> list;

    auto check = [&list] (te::PluginList& plugins, const juce::String& where)
    {
        for (auto* p : plugins)
        {
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p); ext != nullptr && ext->isMissing())
                list.add ({ where, ext->getName(), ext->getVendor(),
                            ext->isVST3() ? juce::String ("VST3") : ext->isAU() ? juce::String ("AU") : juce::String ("VST") });
        }
    };

    for (auto* t : te::getAudioTracks (edit))
        check (t->pluginList, t->getName());

    check (edit.getMasterPluginList(), "Master");
    return list;
}

juce::String describeMissing (const juce::Array<Missing>& missing)
{
    juce::StringArray parts;

    for (auto& m : missing)
        parts.add (m.plugin + (m.vendor.isNotEmpty() ? " (" + m.vendor + ")" : juce::String()) + " sur " + m.track);

    return parts.joinIntoString (", ");
}

int reloadMissing (te::Edit& edit)
{
    int back = 0;

    auto retry = [&back] (te::PluginList& plugins)
    {
        for (auto* p : plugins)
        {
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p); ext != nullptr && ext->isMissing())
            {
                ext->forceFullReinitialise();

                if (! ext->isMissing())
                    ++back;
            }
        }
    };

    for (auto* t : te::getAudioTracks (edit))
        retry (t->pluginList);

    retry (edit.getMasterPluginList());
    return back;
}

//==============================================================================
juce::StringArray getCategoryOrder()
{
    return { "EQ", "Dynamique", "Multibande", "Espace", "Couleur", "Stéréo"_fr, "Voix", "Restauration", "Master", "Modulation", "Outils", "Autres" };
}

juce::String getCategory (const juce::PluginDescription& d)
{
    // 1) La catégorie VST3 (« Fx|EQ », « Fx|Dynamics »...)
    const auto tokens = juce::StringArray::fromTokens (d.category.toLowerCase(), "|", {});

    auto hasToken = [&tokens] (std::initializer_list<const char*> words)
    {
        for (auto& t : tokens)
            for (auto w : words)
                if (t.trim() == w)
                    return true;

        return false;
    };

    if (hasToken ({ "eq", "filter" }))                     return "EQ";
    if (hasToken ({ "dynamics" }))                         return "Dynamique";
    if (hasToken ({ "reverb", "delay" }))                  return "Espace";
    if (hasToken ({ "distortion" }))                       return "Couleur";
    if (hasToken ({ "spatial", "surround" }))              return "Stéréo"_fr;
    if (hasToken ({ "pitch shift", "vocals" }))            return "Voix";
    if (hasToken ({ "restoration" }))                      return "Restauration";
    if (hasToken ({ "mastering" }))                        return "Master";
    if (hasToken ({ "modulation" }))                       return "Modulation";
    if (hasToken ({ "analyzer", "tools", "generator" }))   return "Outils";

    // 2) Sinon, d'après les mots du nom (les AU n'ont souvent pas de catégorie précise).
    //    Les mots collés sont séparés : « AUGraphicEQ » -> « AU Graphic EQ », « ValhallaRoom » -> « Valhalla Room »
    auto splitWords = [] (const juce::String& text)
    {
        juce::String out;
        const auto chars = text.toUTF32();
        const int n = text.length();

        for (int i = 0; i < n; ++i)
        {
            const auto c = chars[i];
            const bool upper = juce::CharacterFunctions::isUpperCase (c);

            if (i > 0 && upper)
            {
                const auto prev = chars[i - 1];
                const bool nextLower = i + 1 < n && juce::CharacterFunctions::isLowerCase (chars[i + 1]);

                if (juce::CharacterFunctions::isLowerCase (prev) || (juce::CharacterFunctions::isUpperCase (prev) && nextLower))
                    out << ' ';
            }

            out << juce::String::charToString (c);
        }

        return out;
    };

    juce::StringArray words;
    words.addTokens (splitWords (d.name + " " + d.descriptiveName).toLowerCase(), " -_.()[]/+", {});
    words.removeEmptyStrings();

    auto hasWord = [&words] (std::initializer_list<const char*> starts)
    {
        for (auto& w : words)
            for (auto s : starts)
                if (w.startsWith (s))
                    return true;

        return false;
    };

    if (hasWord ({ "multiband", "multibande" }))                                                      return "Multibande";
    if (hasWord ({ "eq", "equali", "filter" }))                                                       return "EQ";
    if (hasWord ({ "comp", "limit", "gate", "expander", "deess", "de-ess", "transient", "dynamic", "maxim" })) return "Dynamique";
    if (hasWord ({ "reverb", "verb", "delay", "echo", "room", "hall", "plate", "space" }))               return "Espace";
    if (hasWord ({ "saturat", "distort", "tape", "tube", "drive", "exciter", "crush", "warm" }))         return "Couleur";
    if (hasWord ({ "stereo", "imager", "width", "wider", "spread", "pan" }))                            return "Stéréo"_fr;
    if (hasWord ({ "tune", "pitch", "vocal", "voice", "harmon", "doubler" }))                           return "Voix";
    if (hasWord ({ "denoise", "noise", "declick", "declip", "repair", "restor", "hum" }))               return "Restauration";
    if (hasWord ({ "master", "loudness" }))                                                            return "Master";
    if (hasWord ({ "chorus", "flang", "phase", "tremolo", "vibrato", "modul", "rotary" }))              return "Modulation";
    if (hasWord ({ "meter", "analy", "scope", "tuner", "utility", "gain", "tool", "spectrum" }))        return "Outils";

    return "Autres";
}

} // namespace EffectChains
