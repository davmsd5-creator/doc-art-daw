#include "Shortcuts.h"

namespace Shortcuts
{

static const char* settingsKey = "keyMappings";

void load (juce::ApplicationCommandManager& cm)
{
    auto* settings = AppSettings::get();

    if (settings == nullptr)
        return;

    if (auto xml = juce::parseXML (settings->getProps().getValue (settingsKey)))
        cm.getKeyMappings()->restoreFromXml (*xml);
}

void save (juce::ApplicationCommandManager& cm)
{
    auto* settings = AppSettings::get();

    if (settings == nullptr)
        return;

    if (auto xml = cm.getKeyMappings()->createXml (true))
        settings->getProps().setValue (settingsKey, xml->toString (juce::XmlElement::TextFormat().singleLine()));
    else
        settings->getProps().removeValue (settingsKey);

    settings->getProps().saveIfNeeded();
}

void resetToDefaults (juce::ApplicationCommandManager& cm)
{
    cm.getKeyMappings()->resetToDefaultMappings();
    save (cm);
}

juce::String describe (const juce::KeyPress& key)
{
   #if JUCE_MAC
    auto text = key.getTextDescriptionWithIcons();
   #else
    auto text = key.getTextDescription();
   #endif

    // Les noms des touches en français
    const std::pair<const char*, const char*> words[] =
    {
        { "spacebar", "Espace" }, { "return", "Entrée" }, { "escape", "Échap" }, { "backspace", "Effacement arrière" },
        { "cursor left", "Flèche gauche" }, { "cursor right", "Flèche droite" }, { "cursor up", "Flèche haut" },
        { "cursor down", "Flèche bas" }, { "page up", "Page haut" }, { "page down", "Page bas" }, { "home", "Début" },
        { "end", "Fin" }, { "delete", "Suppr" }, { "insert", "Inser" }, { "tab", "Tab" }, { "numpad ", "pavé num. " },
        { "ctrl + ", "Ctrl + " }, { "shift + ", "Maj + " }, { "alt + ", "Alt + " }, { "option + ", "Option + " },
        { "command + ", "Cmd + " }
    };

    for (auto& [en, fr] : words)
        text = text.replace (en, juce::String::fromUTF8 (fr), true);

    // Une lettre seule : en majuscule
    if (text.length() == 1)
        text = text.toUpperCase();
    else if (text.length() >= 2 && text.substring (text.length() - 2, text.length() - 1) == " ")
        text = text.dropLastCharacters (1) + text.getLastCharacter();

    return text;
}

//==============================================================================
namespace
{
    class FrenchKeyMappingEditor  : public juce::KeyMappingEditorComponent
    {
    public:
        FrenchKeyMappingEditor (juce::KeyPressMappingSet& set)
            : juce::KeyMappingEditorComponent (set, true)
        {
        }

        juce::String getDescriptionForKeyPress (const juce::KeyPress& key) override
        {
            return describe (key);
        }
    };

    class ShortcutsPanel  : public juce::Component,
                            private juce::ChangeListener
    {
    public:
        explicit ShortcutsPanel (juce::ApplicationCommandManager& c)
            : cm (c), editor (*c.getKeyMappings())
        {
            intro.setText ("Clique sur une touche pour la changer ou l'enlever, sur « + » pour ajouter une touche à une commande. "
                           "« Revenir aux touches d'origine » remet tout comme au départ. Tes choix sont gardés pour la prochaine fois."_fr,
                           juce::dontSendNotification);
            intro.setFont (Theme::font (13.0f));
            intro.setColour (juce::Label::textColourId, Theme::textDim);
            addAndMakeVisible (intro);
            addAndMakeVisible (editor);
            cm.getKeyMappings()->addChangeListener (this);
            setSize (640, 620);
        }

        ~ShortcutsPanel() override
        {
            cm.getKeyMappings()->removeChangeListener (this);
            save (cm);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bg);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14);
            intro.setBounds (r.removeFromTop (44));
            r.removeFromTop (6);
            editor.setBounds (r);
        }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            save (cm);
        }

        juce::ApplicationCommandManager& cm;
        juce::Label intro;
        FrenchKeyMappingEditor editor;
    };
}

void showEditor (juce::ApplicationCommandManager& cm, juce::Component* parent)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new ShortcutsPanel (cm));
    o.dialogTitle = "Raccourcis clavier";
    o.dialogBackgroundColour = Theme::bg;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.componentToCentreAround = parent;
    o.launchAsync();
}

} // namespace Shortcuts
