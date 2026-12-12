#include "Presets.h"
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

bool save (te::Plugin& plugin, const juce::String& name)
{
    if (name.trim().isEmpty())
        return false;

    juce::XmlElement xml ("DOCART_REGLAGE");
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("type", plugin.getPluginType());

    for (auto* p : plugin.getAutomatableParameters())
    {
        auto* e = xml.createNewChildElement ("PARAM");
        e->setAttribute ("id", p->paramID);
        e->setAttribute ("value", (double) p->getCurrentValue());
    }

    auto f = fileFor (plugin.getPluginType(), name);
    return f.getParentDirectory().createDirectory() && xml.writeTo (f);
}

bool load (te::Plugin& plugin, const juce::String& name)
{
    auto xml = juce::XmlDocument::parse (fileFor (plugin.getPluginType(), name));

    if (xml == nullptr || xml->getStringAttribute ("type") != plugin.getPluginType())
        return false;

    plugin.edit.getUndoManager().beginNewTransaction ("Mes réglages : "_fr + name);

    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        for (auto* p : plugin.getAutomatableParameters())
            if (p->paramID == e->getStringAttribute ("id"))
                p->setParameter ((float) e->getDoubleAttribute ("value"), juce::sendNotification);

    return true;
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

    if (! factory.isEmpty())
    {
        menu->addSectionHeader ("Tout prêts"_fr);

        for (int i = 0; i < factory.size(); ++i)
            box.addItem (factory[i], 1 + i);
    }

    mine = Presets::getNames (plugin.getPluginType());
    menu->addSectionHeader ("Mes réglages"_fr);

    if (mine.isEmpty())
        box.addItem ("(aucun pour l'instant)", 999);

    for (int i = 0; i < mine.size(); ++i)
        box.addItem (mine[i], 1000 + i);

    box.setItemEnabled (999, false);
    menu->addSeparator();
    box.addItem ("Enregistrer mes réglages..."_fr, 2000);
    box.addItem ("Supprimer un de mes réglages..."_fr, 2001);
    box.setItemEnabled (2001, ! mine.isEmpty());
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
        if (sp != nullptr && name.trim().isNotEmpty())
            sp->saveAs (name.trim());
    });
}

void PresetBar::askDelete()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Supprimer :");
    juce::Component::SafePointer<PresetBar> sp (this);
    const auto type = plugin.getPluginType();

    for (auto& n : mine)
        m.addItem (n, [sp, type, n]
        {
            Presets::remove (type, n);

            if (sp != nullptr)
                sp->rebuildMenu();
        });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}
