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

bool save (te::PluginList& list, const juce::String& name)
{
    const auto inserts = Mixer::getInserts (list);

    if (name.trim().isEmpty() || inserts.isEmpty())
        return false;

    juce::XmlElement xml ("DOCART_CHAINE");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("version", 1);

    for (auto* p : inserts)
        if (auto e = stripForChain (*p).createXml())
            xml.addChildElement (e.release());

    auto f = fileFor (name);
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
        names.add (EditHelpers::getPluginDisplayName (*p).upToFirstOccurrenceOf (" (", false, false));

    return names.joinIntoString (" > ");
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
    return { "EQ", "Dynamique", "Espace", "Couleur", "Stéréo"_fr, "Voix", "Restauration", "Master", "Modulation", "Outils", "Autres" };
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
