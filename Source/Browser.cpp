#include "Browser.h"
#include "EngineSetup.h"
#include "EditHelpers.h"
#include "VocalSession.h"

namespace MediaBrowser
{
namespace
{
    std::unique_ptr<juce::PropertiesFile> testSettings;

    juce::PropertiesFile* settings()
    {
        if (testSettings != nullptr)
            return testSettings.get();

        return AppSettings::get() != nullptr ? &AppSettings::get()->getProps() : nullptr;
    }

    juce::StringArray readList (const juce::String& key)
    {
        juce::StringArray l;

        if (auto* s = settings())
            l.addTokens (s->getValue (key), "\n", {});

        l.removeEmptyStrings();
        return l;
    }

    void writeList (const juce::String& key, const juce::StringArray& l)
    {
        if (auto* s = settings())
        {
            s->setValue (key, l.joinIntoString ("\n"));
            s->saveIfNeeded();
        }
    }

    bool matches (const juce::String& search, const juce::String& text)
    {
        auto words = juce::StringArray::fromTokens (search.trim(), " ", {});
        words.removeEmptyStrings();

        for (auto& w : words)
            if (! text.containsIgnoreCase (w))
                return false;

        return true;
    }

    juce::String sizeText (const juce::File& f)
    {
        const double mb = (double) f.getSize() / (1024.0 * 1024.0);
        return juce::String (mb, mb < 10.0 ? 1 : 0).replaceCharacter ('.', ',') + " Mo";
    }

    void addAudioFrom (const juce::File& folder, const juce::String& where, juce::Array<juce::File>& seen,
                       juce::Array<Entry>& out, bool beatsOnly, const juce::String& search)
    {
        if (! folder.isDirectory())
            return;

        int scanned = 0;

        for (const auto& it : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
        {
            if (++scanned > 4000)
                break;

            const auto f = it.getFile();

            if (! isAudioFile (f) || seen.contains (f) || (beatsOnly && ! looksLikeBeat (f)))
                continue;

            const double bpm = VocalSession::findBpmInFileName (f.getFileNameWithoutExtension());
            Entry e;
            e.kind = beatsOnly ? Kind::beats : Kind::audio;
            e.name = f.getFileName();
            e.file = f;
            e.detail = where + " · "_fr + f.getParentDirectory().getFileName() + " · "_fr + sizeText (f)
                         + (bpm > 0.0 ? " · "_fr + juce::String (bpm, bpm == std::floor (bpm) ? 0 : 1) + " BPM" : juce::String());

            if (! matches (search, e.name + " " + e.detail))
                continue;

            seen.add (f);
            out.add (e);
        }
    }
}

juce::StringArray getKindNames()
{
    return { "Audio", "Beats", "Plugins", "Presets", "Chaînes"_fr, "Références"_fr, "Projets récents"_fr };
}

bool isAudioFile (const juce::File& f)
{
    return EditHelpers::isAudioFile (f);
}

bool looksLikeBeat (const juce::File& f)
{
    const auto n = f.getFileNameWithoutExtension();
    return VocalSession::findBpmInFileName (n) > 0.0
        || n.containsIgnoreCase ("beat") || n.containsIgnoreCase ("instru") || n.containsIgnoreCase ("riddim");
}

juce::File getAudioFolder()
{
    if (auto* s = settings())
    {
        const juce::File f (s->getValue ("browserAudioFolder"));

        if (f.isDirectory())
            return f;
    }

    return juce::File::getSpecialLocation (juce::File::userMusicDirectory);
}

void setAudioFolder (const juce::File& folder)
{
    if (auto* s = settings())
    {
        s->setValue ("browserAudioFolder", folder.getFullPathName());
        s->saveIfNeeded();
    }
}

juce::StringArray getReferences()
{
    return readList ("browserReferences");
}

bool addReference (const juce::File& f)
{
    if (! isAudioFile (f))
        return false;

    auto l = getReferences();

    if (l.contains (f.getFullPathName()))
        return false;

    l.add (f.getFullPathName());
    writeList ("browserReferences", l);
    return true;
}

bool removeReference (const juce::File& f)
{
    auto l = getReferences();
    const int before = l.size();
    l.removeString (f.getFullPathName());
    writeList ("browserReferences", l);
    return l.size() < before;
}

void setSettingsFileForTests (const juce::File& f)
{
    if (f == juce::File())
    {
        testSettings.reset();
        return;
    }

    juce::PropertiesFile::Options o;
    o.millisecondsBeforeSaving = -1;
    testSettings = std::make_unique<juce::PropertiesFile> (f, o);
}

juce::Array<Entry> list (te::Engine& engine, Kind kind, const juce::String& search, const juce::File& projectFolder)
{
    juce::Array<Entry> out;

    switch (kind)
    {
        case Kind::audio:
        case Kind::beats:
        {
            juce::Array<juce::File> seen;
            addAudioFrom (projectFolder, "Projet", seen, out, kind == Kind::beats, search);
            addAudioFrom (getAudioFolder(), "Mes sons", seen, out, kind == Kind::beats, search);
            break;
        }

        case Kind::plugins:
        {
            for (auto& fx : EditHelpers::getBuiltInEffects())
            {
                Entry e { Kind::plugins, fx.displayName, "Intégré · famille "_fr + fx.category, fx.xmlType, {}, true };

                if (matches (search, e.name + " " + e.detail))
                    out.add (e);
            }

            for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
            {
                Entry e { Kind::plugins, d.name,
                          d.manufacturerName + " · famille "_fr + (d.isInstrument ? juce::String ("Instrument") : EffectChains::getCategory (d))
                            + " · "_fr + d.pluginFormatName,
                          d.createIdentifierString(), {}, false };

                if (matches (search, e.name + " " + e.detail))
                    out.add (e);
            }

            break;
        }

        case Kind::presets:
        {
            for (auto& p : PresetLibrary::listPresets (search))
                out.add ({ Kind::presets, p.name,
                           (p.favourite ? "★ favori · "_fr : juce::String()) + "Mes presets · "_fr + p.pluginKey + (p.category.isNotEmpty() ? " · "_fr + p.category : juce::String())
                             + " · v"_fr + juce::String (p.version),
                           p.pluginKey, {}, false });

            for (auto& p : PresetLibrary::listFactoryPresets (search))
                out.add ({ Kind::presets, p.name, "Usine · "_fr + p.pluginKey + " · "_fr + p.category, p.pluginKey, {}, true });

            break;
        }

        case Kind::chains:
        {
            for (auto& c : EffectChains::listChains (search))
                out.add ({ Kind::chains, c.name,
                           (c.favourite ? "★ favori · "_fr : juce::String()) + "Mes chaînes · "_fr + (c.category.isNotEmpty() ? c.category + " · "_fr : juce::String()) + c.describe,
                           c.name, {}, false });

            for (auto& c : EffectChains::listFactoryChains (search))
                out.add ({ Kind::chains, c.name, "Usine · "_fr + c.category + " · "_fr + c.style + " · "_fr + c.describe, c.name, {}, true });

            break;
        }

        case Kind::references:
        {
            for (auto& path : getReferences())
            {
                const juce::File f (path);
                Entry e { Kind::references, f.getFileName(),
                          f.existsAsFile() ? f.getParentDirectory().getFullPathName() + " · "_fr + sizeText (f)
                                           : "Fichier introuvable : "_fr + f.getFullPathName(),
                          {}, f, false };

                if (matches (search, e.name + " " + e.detail))
                    out.add (e);
            }

            break;
        }

        case Kind::recent:
        {
            if (AppSettings::get() != nullptr)
                for (auto& path : AppSettings::get()->getRecentProjects())
                {
                    const juce::File f (path);
                    Entry e { Kind::recent, f.getFileNameWithoutExtension(),
                              f.existsAsFile() ? "Modifié le "_fr + f.getLastModificationTime().formatted ("%d/%m/%Y %H:%M")
                                                   + " · "_fr + f.getParentDirectory().getFullPathName()
                                               : "Introuvable : "_fr + f.getFullPathName(),
                              {}, f, false };

                    if (matches (search, e.name + " " + e.detail))
                        out.add (e);
                }

            break;
        }
    }

    return out;
}

//==============================================================================
bool Preview::play (const juce::File& f)
{
    stop();

    if (! isAudioFile (f))
        return false;

    edit = te::Edit::createEditForPreviewingFile (engine, f, nullptr, false, false, nullptr, {});

    if (edit == nullptr)
        return false;

    auto& tc = edit->getTransport();
    tc.ensureContextAllocated();
    tc.setPosition (0_tp);
    tc.play (false);
    file = f;
    return true;
}

void Preview::stop()
{
    if (edit != nullptr)
    {
        edit->getTransport().stop (false, true);
        edit.reset();
    }

    file = juce::File();
}

bool Preview::isPlaying() const
{
    if (edit == nullptr || ! edit->getTransport().isPlaying())
        return false;

    return edit->getTransport().getPosition() < EditHelpers::getProjectEnd (*edit);
}
}

//==============================================================================
MediaBrowserPanel::MediaBrowserPanel (te::Engine& e, Actions a)
    : engine (e), actions (std::move (a)), preview (e)
{
    kindBox.addItemList (MediaBrowser::getKindNames(), 1);
    kindBox.setSelectedId (1, juce::dontSendNotification);
    kindBox.onChange = [this] { preview.stop(); refresh(); };
    addAndMakeVisible (kindBox);

    search.setTextToShowWhenEmpty ("Rechercher (nom, famille, rôle, style, tempo...)"_fr, Theme::textFaint);
    search.onTextChange = [this] { refresh(); };
    addAndMakeVisible (search);

    list.setModel (this);
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, Theme::surface1);
    addAndMakeVisible (list);

    previewButton.onClick = [this] { togglePreview(); };
    useButton.onClick = [this] { useSelected(); };
    addAndMakeVisible (previewButton);
    addAndMakeVisible (useButton);

    folderButton.onClick = [this]
    {
        const auto kind = (MediaBrowser::Kind) (kindBox.getSelectedId() - 1);
        const bool reference = kind == MediaBrowser::Kind::references;
        chooser = std::make_unique<juce::FileChooser> (reference ? "Ajouter un morceau de référence"_fr : "Choisir mon dossier de sons",
                                                       MediaBrowser::getAudioFolder(),
                                                       reference ? EditHelpers::getImportWildcard() : juce::String());
        juce::Component::SafePointer<MediaBrowserPanel> sp (this);
        const int flags = juce::FileBrowserComponent::openMode
                            | (reference ? juce::FileBrowserComponent::canSelectFiles : juce::FileBrowserComponent::canSelectDirectories);

        chooser->launchAsync (flags, [sp, reference] (const juce::FileChooser& fc)
        {
            if (sp == nullptr || fc.getResult() == juce::File())
                return;

            if (reference)
                sp->message (MediaBrowser::addReference (fc.getResult()) ? "Référence ajoutée : « "_fr + fc.getResult().getFileName() + " »."_fr
                                                                          : "Cette référence est déjà dans la liste (ou ce n'est pas un son)."_fr);
            else
            {
                MediaBrowser::setAudioFolder (fc.getResult());
                sp->message ("Dossier de sons : "_fr + fc.getResult().getFullPathName());
            }

            sp->refresh();
        });
    };
    addAndMakeVisible (folderButton);

    removeButton.setButtonText ("Retirer de la liste");
    removeButton.onClick = [this]
    {
        if (auto* item = selected(); item != nullptr && item->kind == MediaBrowser::Kind::references)
        {
            preview.stop();
            MediaBrowser::removeReference (item->file);
            message ("Référence retirée de la liste (le fichier reste sur le disque)."_fr);
            refresh();
        }
    };
    addAndMakeVisible (removeButton);

    detail.setColour (juce::Label::textColourId, Theme::textDim);
    detail.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (detail);

    setSize (760, 560);
    refresh();
    startTimer (400);
}

MediaBrowserPanel::~MediaBrowserPanel()
{
    stopTimer();
    preview.stop();
}

void MediaBrowserPanel::setKind (MediaBrowser::Kind k)
{
    kindBox.setSelectedId ((int) k + 1, juce::sendNotificationSync);
}

void MediaBrowserPanel::setSearch (const juce::String& s)
{
    search.setText (s, true);
    refresh();
}

void MediaBrowserPanel::selectRow (int r)
{
    list.selectRow (r);
    updateButtons();
}

const MediaBrowser::Entry* MediaBrowserPanel::selected() const
{
    return getItem (list.getSelectedRow());
}

void MediaBrowserPanel::refresh()
{
    const auto folder = actions.projectFolder ? actions.projectFolder() : juce::File();
    items = MediaBrowser::list (engine, (MediaBrowser::Kind) (kindBox.getSelectedId() - 1), search.getText(), folder);
    list.updateContent();
    list.deselectAllRows();
    list.repaint();
    updateButtons();
}

void MediaBrowserPanel::updateButtons()
{
    using K = MediaBrowser::Kind;
    const auto kind = (K) (kindBox.getSelectedId() - 1);
    const auto* item = selected();
    const bool sound = kind == K::audio || kind == K::beats || kind == K::references;
    const bool playingThis = item != nullptr && preview.isPlaying() && preview.getFile() == item->file;

    previewButton.setVisible (sound);
    previewButton.setEnabled (item != nullptr && item->file.existsAsFile());
    previewButton.setButtonText (playingThis ? "Arrêter la préécoute"_fr : "Préécouter (espace)"_fr);

    juce::String use;
    switch (kind)
    {
        case K::audio:       use = "Ajouter au projet (nouvelle piste)"; break;
        case K::beats:       use = "Ajouter comme beat"; break;
        case K::plugins:     use = "Ajouter sur la piste choisie"; break;
        case K::presets:     use = "Charger sur la piste choisie"; break;
        case K::chains:      use = "Charger sur la piste choisie"; break;
        case K::references:  use = "Ajouter au projet (piste Référence)"_fr; break;
        case K::recent:      use = "Ouvrir le projet"; break;
    }

    useButton.setButtonText (use);
    useButton.setEnabled (item != nullptr);
    folderButton.setVisible (kind == K::audio || kind == K::beats || kind == K::references);
    folderButton.setButtonText (kind == K::references ? "Ajouter une référence..."_fr : "Mon dossier de sons...");
    removeButton.setVisible (kind == K::references);
    removeButton.setEnabled (item != nullptr);

    juce::String text;

    if (item != nullptr)
        text << item->name << "\n" << item->detail;
    else if (items.isEmpty())
        text << (kind == K::audio || kind == K::beats
                   ? "Aucun son trouvé dans le dossier du projet ni dans « "_fr + MediaBrowser::getAudioFolder().getFileName() + " ». Choisis ton dossier de sons."_fr
                   : kind == K::references ? "Aucune référence pour l'instant : ajoute un morceau pour comparer ton mix."_fr
                                           : "Rien ne correspond à la recherche."_fr);
    else
        text << items.size() << " élément(s). Double-clic : "_fr << use.toLowerCase() << ".";

    if (lastMessage.isNotEmpty())
        text << "\n\n" << lastMessage;

    detail.setText (text, juce::dontSendNotification);
}

void MediaBrowserPanel::message (const juce::String& m)
{
    lastMessage = m;

    if (actions.showMessage)
        actions.showMessage (m);

    updateButtons();
}

void MediaBrowserPanel::togglePreview()
{
    const auto* item = selected();

    if (item == nullptr || ! item->file.existsAsFile())
        return;

    if (preview.isPlaying() && preview.getFile() == item->file)
    {
        preview.stop();
        message ("Préécoute arrêtée."_fr);
        return;
    }

    message (preview.play (item->file) ? "Préécoute : « "_fr + item->name + " » (le projet n'est pas modifié)."_fr
                                       : "Ce son ne peut pas être lu."_fr);
}

void MediaBrowserPanel::useSelected()
{
    const auto* chosen = selected();

    if (chosen == nullptr)
        return;

    const auto item = *chosen;
    using K = MediaBrowser::Kind;
    juce::String result;

    switch (item.kind)
    {
        case K::audio:
        case K::beats:
        case K::references:
            preview.stop();
            if (actions.addAudio) result = actions.addAudio (item.file, item.kind == K::beats, item.kind == K::references);
            break;

        case K::plugins:
            if (actions.addPlugin) result = actions.addPlugin (item);
            break;

        case K::presets:
            if (actions.loadPreset) result = actions.loadPreset (item.key, item.name, item.factory);
            break;

        case K::chains:
            if (actions.loadChain) result = actions.loadChain (item.key, item.factory);
            break;

        case K::recent:
            if (actions.openProject) actions.openProject (item.file);
            return;
    }

    if (result.isNotEmpty())
        message (result);
}

bool MediaBrowserPanel::keyPressed (const juce::KeyPress& k)
{
    using K = MediaBrowser::Kind;
    const auto kind = (K) (kindBox.getSelectedId() - 1);

    if (k == juce::KeyPress::spaceKey && ! search.hasKeyboardFocus (false)
        && (kind == K::audio || kind == K::beats || kind == K::references))
    {
        togglePreview();
        return true;
    }

    if (k == juce::KeyPress::returnKey && ! search.hasKeyboardFocus (false))
    {
        useSelected();
        return true;
    }

    return false;
}

void MediaBrowserPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    list.selectRow (row);
    useSelected();
}

void MediaBrowserPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool isSelected)
{
    const auto* item = getItem (row);

    if (item == nullptr)
        return;

    if (isSelected)
        g.fillAll (Theme::gold.withAlpha (0.18f));

    const bool playing = preview.isPlaying() && item->file != juce::File() && preview.getFile() == item->file;
    g.setColour (playing ? Theme::gold : Theme::text);
    g.setFont (Theme::font (13.0f, true));
    g.drawText ((playing ? "▶ "_fr : juce::String()) + item->name, 10, 2, width - 20, height / 2, juce::Justification::centredLeft, true);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (11.0f));
    g.drawText (item->detail, 10, height / 2, width - 20, height / 2 - 2, juce::Justification::centredLeft, true);
}

void MediaBrowserPanel::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface2);
}

void MediaBrowserPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto top = r.removeFromTop (28);
    kindBox.setBounds (top.removeFromLeft (170));
    top.removeFromLeft (8);
    search.setBounds (top);
    r.removeFromTop (8);

    auto bottom = r.removeFromBottom (30);
    previewButton.setBounds (bottom.removeFromLeft (170));
    bottom.removeFromLeft (8);
    useButton.setBounds (bottom.removeFromLeft (250));
    bottom.removeFromLeft (8);
    folderButton.setBounds (bottom.removeFromLeft (170));
    bottom.removeFromLeft (8);
    removeButton.setBounds (bottom.removeFromLeft (140));
    r.removeFromBottom (8);

    detail.setBounds (r.removeFromBottom (70));
    r.removeFromBottom (6);
    list.setBounds (r);
}
