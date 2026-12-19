#include "Presets.h"
#include "PresetLibrary.h"
#include "Dialogs.h"

namespace Presets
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

juce::File getFolder (const juce::String& pluginType)
{
    auto root = testRoot() != juce::File() ? testRoot()
                                          : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                                .getChildFile ("DOC ART STUDIO").getChildFile ("Réglages"_fr);
    return root.getChildFile (juce::File::createLegalFileName (pluginType));
}

static juce::File fileFor (const juce::String& pluginType, const juce::String& name)
{
    return getFolder (pluginType).getChildFile (juce::File::createLegalFileName (name.trim()) + ".xml");
}

juce::StringArray getNames (const juce::String& pluginType)
{
    juce::StringArray names;

    for (auto& f : getFolder (pluginType).findChildFiles (juce::File::findFiles, false, "*.xml"))
        if (auto xml = juce::XmlDocument::parse (f))
            names.add (xml->getStringAttribute ("name", f.getFileNameWithoutExtension()));

    names.sortNatural();
    return names;
}

juce::String getKey (te::Plugin& plugin)
{
    if (auto* e = dynamic_cast<te::ExternalPlugin*> (&plugin))
        return (e->getVendor().isNotEmpty() ? e->getVendor() + " - " : juce::String()) + e->getName();

    return plugin.getPluginType();
}

//==============================================================================
// L'état complet d'un plugin VST3 / AU, changé avec « Annuler »
namespace
{
    juce::AudioPluginInstance* instanceOf (te::Plugin& p)
    {
        auto* e = dynamic_cast<te::ExternalPlugin*> (&p);
        return e != nullptr ? e->getAudioPluginInstance() : nullptr;
    }

    juce::MemoryBlock getState (te::Plugin& p)
    {
        juce::MemoryBlock mb;

        if (auto* i = instanceOf (p))
            i->getStateInformation (mb);

        return mb;
    }

    struct ExternalStateAction  : public juce::UndoableAction
    {
        ExternalStateAction (te::Plugin& p, juce::MemoryBlock b, juce::MemoryBlock a)
            : plugin (&p), before (std::move (b)), after (std::move (a)) {}

        bool perform() override     { return apply (after); }
        bool undo() override        { return apply (before); }
        int getSizeInUnits() override { return (int) (before.getSize() + after.getSize()) / 64 + 1; }

        bool apply (const juce::MemoryBlock& mb)
        {
            auto* i = instanceOf (*plugin);

            if (i == nullptr || mb.isEmpty())
                return false;

            i->setStateInformation (mb.getData(), (int) mb.getSize());
            plugin->flushPluginStateToValueTree();   // le projet garde le nouvel état
            return true;
        }

        te::Plugin::Ptr plugin;
        juce::MemoryBlock before, after;
    };

    /** Change l'état du plugin (une action à annuler). `change` le modifie ; on garde avant / après. */
    bool changeState (te::Plugin& p, const juce::String& undoName, std::function<bool (juce::AudioPluginInstance&)> change)
    {
        auto* i = instanceOf (p);

        if (i == nullptr)
            return false;

        auto before = getState (p);

        if (! change (*i))
            return false;

        auto after = getState (p);
        auto& um = p.edit.getUndoManager();
        um.beginNewTransaction (undoName);
        um.perform (new ExternalStateAction (p, std::move (before), std::move (after)));
        return true;
    }
}

bool save (te::Plugin& plugin, const juce::String& name)
{
    if (name.trim().isEmpty())
        return false;

    juce::XmlElement xml ("DOCART_REGLAGE");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("type", getKey (plugin));

    if (dynamic_cast<te::ExternalPlugin*> (&plugin) != nullptr)
    {
        // Un plugin VST3 / AU : tout son état (certains réglages ne sont pas des paramètres)
        auto state = getState (plugin);

        if (state.isEmpty())
            return false;

        xml.setAttribute ("state", state.toBase64Encoding());
    }
    else
    {
        for (auto* p : plugin.getAutomatableParameters())
        {
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", p->paramID);
            e->setAttribute ("value", (double) p->getCurrentValue());
        }
    }

    auto f = fileFor (getKey (plugin), name);
    return f.getParentDirectory().createDirectory() && xml.writeTo (f);
}

bool load (te::Plugin& plugin, const juce::String& name)
{
    auto xml = juce::XmlDocument::parse (fileFor (getKey (plugin), name));

    if (xml == nullptr || xml->getStringAttribute ("type") != getKey (plugin))
        return false;

    if (xml->hasAttribute ("state"))
    {
        juce::MemoryBlock mb;

        if (! mb.fromBase64Encoding (xml->getStringAttribute ("state")))
            return false;

        return changeState (plugin, "Mes réglages : "_fr + name, [&mb] (juce::AudioPluginInstance& i)
        {
            i.setStateInformation (mb.getData(), (int) mb.getSize());
            return true;
        });
    }

    plugin.edit.getUndoManager().beginNewTransaction ("Mes réglages : "_fr + name);

    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        for (auto* p : plugin.getAutomatableParameters())
            if (p->paramID == e->getStringAttribute ("id"))
                p->setParameter ((float) e->getDoubleAttribute ("value"), juce::sendNotification);

    return true;
}

juce::StringArray getProgramNames (te::Plugin& plugin)
{
    juce::StringArray names;

    if (auto* i = instanceOf (plugin); i != nullptr && i->getNumPrograms() > 1)
        for (int n = 0; n < i->getNumPrograms(); ++n)
            names.add (i->getProgramName (n).trim().isNotEmpty() ? i->getProgramName (n).trim() : "Réglage "_fr + juce::String (n + 1));

    return names;
}

int getCurrentProgram (te::Plugin& plugin)
{
    auto* i = instanceOf (plugin);
    return i != nullptr ? i->getCurrentProgram() : -1;
}

bool setProgram (te::Plugin& plugin, int index)
{
    return changeState (plugin, "Réglage d'usine"_fr, [index] (juce::AudioPluginInstance& i)
    {
        if (! juce::isPositiveAndBelow (index, i.getNumPrograms()))
            return false;

        i.setCurrentProgram (index);
        return true;
    });
}

bool loadVstPresetFile (te::Plugin& plugin, const juce::File& file)
{
   #if JUCE_PLUGINHOST_VST3
    auto* e = dynamic_cast<te::ExternalPlugin*> (&plugin);

    if (e == nullptr || ! e->isVST3())
        return false;

    juce::MemoryBlock data;

    if (! file.loadFileAsData (data) || data.isEmpty())
        return false;

    return changeState (plugin, "Réglage : "_fr + file.getFileNameWithoutExtension(), [&data] (juce::AudioPluginInstance& i) -> bool
    {
        auto* vst3 = i.getVST3Client();
        return vst3 != nullptr && vst3->setPreset (data);
    });
   #else
    juce::ignoreUnused (plugin, file);
    return false;
   #endif
}

bool remove (const juce::String& pluginType, const juce::String& name)
{
    return fileFor (pluginType, name).deleteFile();
}

} // namespace Presets

//==============================================================================
PresetBar::PresetBar (te::Plugin& p, juce::StringArray factoryNames, std::function<void (int)> applyFactoryFn)
    : plugin (p), factory (std::move (factoryNames)), applyFactory (std::move (applyFactoryFn))
{
    box.setColour (juce::ComboBox::backgroundColourId, Theme::surface3);
    box.setColour (juce::ComboBox::textColourId, Theme::text);
    box.setTextWhenNothingSelected (factory.isEmpty() ? "Mes réglages..."_fr : "Réglages..."_fr);
    box.onChange = [this] { choose (box.getSelectedId()); };
    addAndMakeVisible (box);
    rebuildMenu();
}

void PresetBar::resized()
{
    box.setBounds (getLocalBounds());
}

void PresetBar::rebuildMenu()
{
    box.clear (juce::dontSendNotification);
    auto* menu = box.getRootMenu();
    const auto key = Presets::getKey (plugin);

    if (! factory.isEmpty())
    {
        menu->addSectionHeader ("Tout prêts"_fr);

        for (int i = 0; i < factory.size(); ++i)
            box.addItem (factory[i], 1 + i);
    }

    mine = Presets::getNames (key);
    auto infos = PresetLibrary::listPresets ({}, {}, false, key);

    // Favoris d'abord, puis par catégorie de rôle vocal
    bool anyFav = false;

    for (auto& i : infos)
        anyFav = anyFav || i.favourite;

    if (anyFav)
    {
        menu->addSectionHeader ("★ Favoris");

        for (auto& i : infos)
            if (i.favourite)
                box.addItem ("★ " + i.name, 1000 + mine.indexOf (i.name));
    }

    menu->addSectionHeader ("Mes réglages"_fr);

    if (mine.isEmpty())
        box.addItem ("(aucun pour l'instant)", 999);

    for (auto& i : infos)
        box.addItem ((i.favourite ? "★ " : "") + i.name
                         + (i.category.isNotEmpty() ? "  ·  " + i.category : ""),
                     1000 + mine.indexOf (i.name));

    box.setItemEnabled (999, false);
    menu->addSeparator();
    box.addItem ("Enregistrer mes réglages..."_fr, 2000);
    box.addItem ("Gérer mes réglages (favori, catégorie, renommer, dupliquer)..."_fr, 2002);
    box.addItem ("Supprimer un de mes réglages..."_fr, 2001);
    box.setItemEnabled (2001, ! mine.isEmpty());
    box.setItemEnabled (2002, ! mine.isEmpty());
}

void PresetBar::choose (int id)
{
    if (id <= 0)
        return;

    if (id < 999 && applyFactory)
    {
        plugin.edit.getUndoManager().beginNewTransaction ("Réglage tout prêt"_fr);
        applyFactory (id - 1);
    }
    else if (id >= 1000 && id < 2000)
    {
        loadMine (mine[id - 1000]);
    }
    else if (id == 2000)
    {
        askName();
    }
    else if (id == 2001)
    {
        askDelete();
    }
    else if (id == 2002)
    {
        askManage();
    }

    box.setSelectedId (0, juce::dontSendNotification);
}

void PresetBar::saveAs (const juce::String& name)
{
    if (Presets::save (plugin, name))
        rebuildMenu();
}

void PresetBar::loadMine (const juce::String& name)
{
    Presets::load (plugin, name);
}

void PresetBar::askName()
{
    juce::Component::SafePointer<PresetBar> sp (this);
    askForText ("Enregistrer mes réglages"_fr, "Nom du réglage (tu le retrouveras dans toutes tes sessions) :"_fr, "Ma voix", "Enregistrer",
                [sp] (juce::String name)
    {
        if (sp == nullptr || name.trim().isEmpty())
            return;

        auto saveWith = [sp, name] (const juce::String& category)
        {
            if (sp == nullptr)
                return;

            PresetLibrary::confirmReplace (PresetLibrary::presetExists (sp->plugin, name), name.trim(), [sp, name, category]
            {
                if (sp != nullptr && PresetLibrary::savePreset (sp->plugin, name.trim(), category))
                    sp->rebuildMenu();
            });
        };

        juce::PopupMenu cats;
        cats.addSectionHeader ("Catégorie (rôle vocal) :"_fr);
        cats.addItem ("Sans catégorie"_fr, [saveWith] { saveWith ({}); });

        for (auto& c : PresetLibrary::getCategories())
            cats.addItem (c, [saveWith, c] { saveWith (c); });

        cats.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sp.getComponent()));
    });
}

void PresetBar::askManage()
{
    juce::Component::SafePointer<PresetBar> sp (this);
    const auto key = Presets::getKey (plugin);
    juce::PopupMenu m;

    for (auto& info : PresetLibrary::listPresets ({}, {}, false, key))
    {
        juce::PopupMenu one;
        const auto name = info.name;
        one.addItem (info.favourite ? "Retirer des favoris" : "Mettre en favori", [sp, key, name, fav = info.favourite]
        {
            PresetLibrary::setPresetFavourite (key, name, ! fav);
            if (sp != nullptr) sp->rebuildMenu();
        });

        juce::PopupMenu cats;

        for (auto& c : PresetLibrary::getCategories())
            cats.addItem (c, c == info.category, false, [sp, key, name, c]
            {
                PresetLibrary::setPresetCategory (key, name, c);
                if (sp != nullptr) sp->rebuildMenu();
            });

        one.addSubMenu ("Catégorie"_fr, cats);
        one.addItem ("Renommer...", [sp, key, name]
        {
            askForText ("Renommer le réglage"_fr, "Nouveau nom :"_fr, name, "Renommer",
                        [sp, key, name] (juce::String n)
            {
                if (n.trim().isNotEmpty())
                    PresetLibrary::renamePreset (key, name, n.trim());
                if (sp != nullptr) sp->rebuildMenu();
            });
        });
        one.addItem ("Dupliquer...", [sp, key, name]
        {
            askForText ("Dupliquer le réglage"_fr, "Nom de la copie :"_fr, name + " copie", "Dupliquer",
                        [sp, key, name] (juce::String n)
            {
                if (n.trim().isNotEmpty())
                    PresetLibrary::duplicatePreset (key, name, n.trim());
                if (sp != nullptr) sp->rebuildMenu();
            });
        });
        m.addSubMenu ((info.favourite ? "★ " : "") + name, one);
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

void PresetBar::askDelete()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Supprimer :");
    juce::Component::SafePointer<PresetBar> sp (this);
    const auto type = Presets::getKey (plugin);

    for (auto& n : mine)
        m.addItem (n, [sp, type, n]
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Confirmer")
                                              .withMessage ("Supprimer définitivement le réglage « "_fr + n + " » ?"_fr)
                                              .withButton ("Supprimer", 1)
                                              .withButton ("Annuler", 0),
                                          [sp, type, n] (int result)
            {
                if (result == 1)
                    Presets::remove (type, n);

                if (sp != nullptr)
                    sp->rebuildMenu();
            });
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}
