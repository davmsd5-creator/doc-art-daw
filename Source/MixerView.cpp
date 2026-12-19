#include "MixerView.h"
#include "EffectChains.h"
#include "Presets.h"
#include "PresetLibrary.h"
#include "Dialogs.h"
#include "Commands.h"

namespace
{
    void runCommand (int id)
    {
        if (AppCommands::manager != nullptr)
            AppCommands::manager->invokeDirectly (id, true);
    }

    float dbToY (float db, float height)
    {
        const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
        return height * (1.0f - norm);
    }

    void styleSmallButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId, Theme::surface3);
        b.setColour (juce::TextButton::textColourOffId, Theme::text);
        b.setWantsKeyboardFocus (false);
        b.setMouseClickGrabsKeyboardFocus (false);
    }
}

//==============================================================================
// Vumètre
//==============================================================================
void MeterBar::setLevels (float leftDb, float rightDb, bool stereo)
{
    isStereo = stereo;
    const float in[2] = { leftDb, stereo ? rightDb : leftDb };
    const auto now = juce::Time::getMillisecondCounter();
    bool changed = false;

    for (int ch = 0; ch < 2; ++ch)
    {
        const float target = juce::jmax (-100.0f, in[ch]);
        const float next = target >= levelDb[ch] ? target : juce::jmax (target, levelDb[ch] - 1.2f);   // retombée douce

        if (std::abs (next - levelDb[ch]) > 0.05f)
            changed = true;

        levelDb[ch] = next;

        if (target >= peakDb[ch] || now - peakTime[ch] > 1500)
        {
            if (std::abs (peakDb[ch] - target) > 0.05f)
                changed = true;

            peakDb[ch] = target;
            peakTime[ch] = now;
        }

        if (target > 0.0f && ! clipped)
        {
            clipped = true;
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void MeterBar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto clipArea = r.removeFromTop (5.0f);
    g.setColour (clipped ? Theme::meterRed : Theme::surface3);
    g.fillRect (clipArea.reduced (0.0f, 0.5f));
    r.removeFromTop (1.0f);

    g.setColour (juce::Colour (0xff0b0c0d));
    g.fillRect (r);

    const int numBars = isStereo ? 2 : 1;
    const float w = (r.getWidth() - (float) (numBars - 1)) / (float) numBars;

    juce::ColourGradient grad (Theme::meterRed, 0.0f, r.getY(), Theme::meterGreen, 0.0f, r.getBottom(), false);
    grad.addColour (6.0 / 66.0, Theme::meterYellow);    // 0 dB
    grad.addColour (18.0 / 66.0, Theme::meterGreen);    // -12 dB

    for (int ch = 0; ch < numBars; ++ch)
    {
        auto bar = juce::Rectangle<float> (r.getX() + (float) ch * (w + 1.0f), r.getY(), w, r.getHeight());
        const float top = r.getY() + dbToY (levelDb[ch], r.getHeight());

        g.setGradientFill (grad);
        g.fillRect (bar.withTop (top));

        if (peakDb[ch] > -60.0f)
        {
            const float py = r.getY() + dbToY (peakDb[ch], r.getHeight());
            g.setColour (peakDb[ch] > 0.0f ? Theme::meterRed : Theme::text.withAlpha (0.8f));
            g.fillRect (bar.withY (py).withHeight (1.5f));
        }
    }

    // Repères 0, -6, -12, -24 dB
    g.setColour (juce::Colours::white.withAlpha (0.18f));

    for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
        g.fillRect (r.getX(), r.getY() + dbToY (db, r.getHeight()), r.getWidth(), 1.0f);
}

//==============================================================================
// Inserts
//==============================================================================
static constexpr int slotHeight = 18;

InsertList::InsertList (te::Edit& e, std::function<te::PluginList*()> listGetter, std::function<void (const juce::String&)> message)
    : edit (e), getList (std::move (listGetter)), showMessage (std::move (message))
{
    setTooltip ("Effets en insert : clic sur une case vide pour ajouter un effet (intégré, VST3 ou AU), clic sur un effet pour "
                "ouvrir sa fenêtre, glisser pour changer l'ordre, clic sur le petit rond pour le contourner (bypass), "
                "clic droit pour le reste (supprimer, monter, descendre, réglages)."_fr);
}

int InsertList::slotAt (int y) const
{
    return juce::jlimit (0, Mixer::numInsertSlots - 1, y / slotHeight);
}

void InsertList::paint (juce::Graphics& g)
{
    auto list = getList();
    const auto inserts = list != nullptr ? Mixer::getInserts (*list) : juce::Array<te::Plugin*>();

    for (int i = 0; i < Mixer::numInsertSlots; ++i)
    {
        auto r = juce::Rectangle<int> (0, i * slotHeight, getWidth(), slotHeight).reduced (0, 1).toFloat();

        if (i < inserts.size())
        {
            auto* p = inserts[i];
            const bool on = p->isEnabled();
            auto* ext = dynamic_cast<te::ExternalPlugin*> (p);

            // Un plugin introuvable sur cet ordinateur : en rouge, ses réglages restent dans le projet
            if (ext != nullptr && ext->isMissing())
            {
                g.setColour (Theme::record.withAlpha (0.22f));
                g.fillRoundedRectangle (r, 3.0f);
                g.setColour (Theme::record.withAlpha (0.8f));
                g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
                g.setColour (Theme::text);
                g.setFont (Theme::font (11.0f));
                g.drawText (ext->getName() + " (introuvable)", r.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
                continue;
            }

            g.setColour (on ? Theme::surface4 : Theme::surface2);
            g.fillRoundedRectangle (r, 3.0f);

            auto power = r.removeFromLeft (16.0f).reduced (4.0f);
            g.setColour (on ? Theme::play : Theme::textFaint);
            g.drawEllipse (power, 1.4f);
            g.fillRect (power.getCentreX() - 0.7f, power.getY() - 1.5f, 1.4f, power.getHeight() * 0.5f);

            g.setColour (on ? Theme::text : Theme::textFaint);
            g.setFont (Theme::font (11.0f, on));
            g.drawText (EditHelpers::getPluginDisplayName (*p), r.reduced (2.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (Theme::surface2.withAlpha (0.7f));
            g.fillRoundedRectangle (r, 3.0f);

            if (i == inserts.size())
            {
                g.setColour (Theme::textFaint);
                g.setFont (Theme::font (11.0f));
                g.drawText ("+", r.toNearestInt(), juce::Justification::centred, false);
            }
        }
    }

    // L'effet glissé : où il va arriver
    if (dropSlot >= 0 && dropSlot != pressedSlot)
    {
        g.setColour (Theme::gold);
        const int y = dropSlot > pressedSlot ? (dropSlot + 1) * slotHeight - 1 : dropSlot * slotHeight;
        g.fillRect (0, y - 1, getWidth(), 2);
    }
}

void InsertList::mouseDown (const juce::MouseEvent& e)
{
    auto list = getList();

    if (list == nullptr)
        return;

    const int slot = slotAt (e.y);
    const auto inserts = Mixer::getInserts (*list);

    if (slot < inserts.size())
    {
        auto* p = inserts[slot];

        if (e.mods.isPopupMenu())
        {
            showPluginMenu (*p, slot);
        }
        else if (e.x < 16)
        {
            edit.getUndoManager().beginNewTransaction ("Contourner l'effet");
            p->setEnabled (! p->isEnabled());

            if (showMessage)
                showMessage (EditHelpers::getPluginDisplayName (*p) + (p->isEnabled() ? " : allumé"_fr : " : contourné (bypass), le son passe sans lui"_fr));
        }
        else if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p); ext != nullptr && ext->isMissing())
        {
            if (showMessage)
                showMessage ("« "_fr + ext->getName() + " »" + (ext->getVendor().isNotEmpty() ? " (" + ext->getVendor() + ")" : juce::String())
                               + " est introuvable sur cet ordinateur. Ses réglages restent dans le projet : installe-le puis lance "
                                 "Studio > Rechercher mes plugins, il reviendra tout seul."_fr);
        }
        else
        {
            // Clic : sa fenêtre s'ouvre au lâcher ; glisser : l'effet change de place
            pressedSlot = slot;
            dropSlot = -1;
        }

        repaint();
        return;
    }

    chooseEffectForSlot (juce::jmin (slot, inserts.size()));
}

void InsertList::mouseDrag (const juce::MouseEvent& e)
{
    auto list = getList();

    if (pressedSlot < 0 || list == nullptr || e.getDistanceFromDragStart() < 5)
        return;

    const int target = juce::jlimit (0, juce::jmax (0, Mixer::getInserts (*list).size() - 1), slotAt (e.y));

    if (target != dropSlot)
    {
        dropSlot = target;
        repaint();
    }
}

void InsertList::mouseUp (const juce::MouseEvent&)
{
    const int from = pressedSlot, to = dropSlot;
    pressedSlot = dropSlot = -1;
    auto list = getList();

    if (from < 0 || list == nullptr)
        return;

    if (to >= 0)
    {
        if (to != from && moveEffect (from, to) && showMessage)
            showMessage ("Effet déplacé en case "_fr + juce::String (to + 1) + " (Cmd+Z pour annuler)");
    }
    else if (auto* p = Mixer::getInserts (*list)[from])
    {
        p->showWindowExplicitly();
    }

    repaint();
}

bool InsertList::moveEffect (int from, int to)
{
    auto list = getList();

    if (list == nullptr)
        return false;

    auto* p = Mixer::getInserts (*list)[from];

    if (p == nullptr || from == to)
        return false;

    edit.getUndoManager().beginNewTransaction ("Déplacer l'effet"_fr);
    const bool moved = Mixer::moveInsert (*p, to - from);
    repaint();
    return moved;
}

void InsertList::addChainItems (juce::PopupMenu& m)
{
    juce::Component::SafePointer<InsertList> sp (this);
    auto list = getList();

    if (list == nullptr)
        return;

    juce::PopupMenu chains;
    const bool hasInserts = ! Mixer::getInserts (*list).isEmpty();

    auto loadItems = [sp, hasInserts] (juce::PopupMenu& menu, const juce::String& n, bool factory)
    {
        menu.addItem ("Remplacer les effets de la piste", [sp, n, factory]
        {
            if (sp != nullptr)
                sp->loadChainNamed (n, true, factory);
        });
        menu.addItem ("Ajouter à la suite"_fr, hasInserts, false, [sp, n, factory]
        {
            if (sp != nullptr)
                sp->loadChainNamed (n, false, factory);
        });
    };

    // Chaînes d'usine par rôle vocal
    chains.addSectionHeader ("Chaînes d'usine (rôles vocaux)"_fr);

    for (auto& c : EffectChains::listFactoryChains())
    {
        juce::PopupMenu one;
        one.addSectionHeader (c.describe);
        loadItems (one, c.name, true);
        chains.addSubMenu (c.name + "  ·  " + c.category, one);
    }

    // Mes chaînes, favoris d'abord puis par catégorie
    auto mine = EffectChains::listChains();
    chains.addSectionHeader ("Mes chaînes"_fr);

    if (mine.isEmpty())
        chains.addItem ("(aucune pour l'instant)", false, false, [] {});

    for (auto& c : mine)
    {
        juce::PopupMenu one;
        const auto n = c.name;
        one.addSectionHeader (c.describe);
        loadItems (one, n, false);
        one.addSeparator();
        one.addItem (c.favourite ? "Retirer des favoris" : "Mettre en favori", [sp, n, fav = c.favourite]
        {
            EffectChains::setChainFavourite (n, ! fav);
        });

        juce::PopupMenu cats;

        for (auto& cat : PresetLibrary::getCategories())
            cats.addItem (cat, cat == c.category, false, [n, cat] { EffectChains::setChainCategory (n, cat); });

        one.addSubMenu ("Catégorie"_fr, cats);
        one.addItem ("Renommer...", [sp, n]
        {
            askForText ("Renommer la chaîne"_fr, "Nouveau nom :"_fr, n, "Renommer",
                        [n] (juce::String name)
            {
                if (name.trim().isNotEmpty())
                    EffectChains::renameChain (n, name.trim());
            });
        });
        one.addItem ("Dupliquer...", [sp, n]
        {
            askForText ("Dupliquer la chaîne"_fr, "Nom de la copie :"_fr, n + " copie", "Dupliquer",
                        [n] (juce::String name)
            {
                if (name.trim().isNotEmpty())
                    EffectChains::duplicateChain (n, name.trim());
            });
        });
        one.addItem ("Comparer avec une autre chaîne..."_fr, [sp, n]
        {
            juce::PopupMenu others;

            for (auto& o : EffectChains::listChains())
                if (o.name != n)
                    others.addItem (o.name, [sp, n, other = o.name]
                    {
                        if (sp != nullptr && sp->showMessage)
                            sp->showMessage (EffectChains::compareChains (n, other));
                    });

            if (sp != nullptr)
                others.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sp.getComponent()));
        });
        one.addSeparator();
        one.addItem ("Supprimer cette chaîne"_fr, [sp, n]
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("Confirmer")
                                              .withMessage ("Supprimer définitivement la chaîne « "_fr + n + " » ?"_fr)
                                              .withButton ("Supprimer", 1)
                                              .withButton ("Annuler", 0),
                                          [sp, n] (int result)
            {
                if (result == 1)
                {
                    EffectChains::remove (n);

                    if (sp != nullptr && sp->showMessage)
                        sp->showMessage ("Chaîne « "_fr + n + " » supprimée."_fr);
                }
            });
        });

        chains.addSubMenu ((c.favourite ? "★ " : "") + n
                               + (c.category.isNotEmpty() ? "  ·  " + c.category : ""), one);
    }

    chains.addSeparator();
    chains.addItem ("Enregistrer les effets de cette piste comme chaîne..."_fr, hasInserts, false, [sp]
    {
        if (sp == nullptr)
            return;

        askForText ("Enregistrer la chaîne d'effets"_fr, "Nom de la chaîne (elle se retrouve dans tous tes projets) :"_fr,
                    "Ma chaîne voix"_fr, "Enregistrer", [sp] (juce::String name)
        {
            if (sp == nullptr || name.trim().isEmpty())
                return;

            juce::PopupMenu cats;
            cats.addSectionHeader ("Catégorie (rôle vocal) :"_fr);

            auto saveWith = [sp, name] (const juce::String& category)
            {
                if (sp == nullptr)
                    return;

                PresetLibrary::confirmReplace (EffectChains::getNames().contains (name.trim()), name.trim(), [sp, name, category]
                {
                    if (sp == nullptr)
                        return;

                    if (auto l = sp->getList(); l != nullptr && EffectChains::save (*l, name, category))
                    {
                        if (sp->showMessage)
                            sp->showMessage ("Chaîne « "_fr + name.trim() + " » enregistrée : "_fr + EffectChains::describe (*l)
                                               + ". Clic sur une case vide d'une autre piste > Chaînes d'effets pour la recharger."_fr);
                    }
                });
            };

            cats.addItem ("Sans catégorie"_fr, [saveWith] { saveWith ({}); });

            for (auto& c : PresetLibrary::getCategories())
                cats.addItem (c, [saveWith, c] { saveWith (c); });

            cats.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sp.getComponent()));
        });
    });
    chains.addItem ("Ouvrir la bibliothèque (presets, collections, chaînes)..."_fr, []
    {
        runCommand (CommandIDs::showPresetLibrary);
    });

    m.addSubMenu ("Chaînes d'effets"_fr, chains);
}

void InsertList::loadChain (const juce::String& name, bool replace)
{
    loadChainNamed (name, replace, false);
}

void InsertList::loadChainNamed (const juce::String& name, bool replace, bool factory)
{
    auto list = getList();

    if (list == nullptr)
        return;

    edit.getUndoManager().beginNewTransaction ("Chaîne d'effets : "_fr + name);
    const int added = factory ? EffectChains::loadFactoryChain (*list, name, replace)
                              : EffectChains::load (*list, name, replace);
    repaint();

    if (showMessage)
        showMessage (added > 0 ? "Chaîne « "_fr + name + " » chargée : "_fr + EffectChains::describe (*list) + ". "
                                   #if JUCE_MAC
                                     + juce::String ("Cmd+Z")
                                   #else
                                     + juce::String ("Ctrl+Z")
                                   #endif
                                     + " pour annuler."
                               : "La chaîne « "_fr + name + " » n'a pas pu être chargée (cases pleines ?)."_fr);
}

void InsertList::chooseEffectForSlot (int slot)
{
    juce::PopupMenu m;
    addChainItems (m);
    m.addSeparator();
    m.addSectionHeader ("Ajouter un effet (case " + juce::String (slot + 1) + ")");
    juce::Component::SafePointer<InsertList> sp (this);

    EditHelpers::addPluginItemsToMenu (m, edit.engine, [sp, slot] (std::function<te::Plugin::Ptr (te::Edit&)> create)
    {
        if (sp != nullptr)
            sp->addEffect (create, slot);
    },
    [sp] { if (sp != nullptr && sp->onScanRequested) sp->onScanRequested(); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

te::Plugin::Ptr InsertList::addEffect (std::function<te::Plugin::Ptr (te::Edit&)> create, int slot)
{
    auto list = getList();

    if (list == nullptr || create == nullptr)
        return {};

    edit.getUndoManager().beginNewTransaction ("Ajouter un effet");
    auto plugin = create (edit);

    if (plugin == nullptr)
    {
        if (showMessage)
            showMessage ("Ce plugin n'a pas pu s'ouvrir."_fr);

        return {};
    }

    Mixer::insertAt (*list, plugin, slot);

    // La fenêtre d'un plugin VST3 / AU s'ouvre une fois le plugin prêt dans le moteur audio
    // (certaines interfaces, comme celles d'Apple, plantent si on les ouvre avant)
    if (dynamic_cast<te::ExternalPlugin*> (plugin.get()) != nullptr)
    {
        te::Plugin::Ptr p (plugin);

        juce::Timer::callAfterDelay (600, [p]
        {
            if (p->getOwnerList() != nullptr && p->isEnabled())
                p->showWindowExplicitly();
        });
    }
    else
    {
        plugin->showWindowExplicitly();
    }

    repaint();

    if (showMessage)
        showMessage (EditHelpers::getPluginDisplayName (*plugin) + " ajouté. Clic sur son nom pour rouvrir sa fenêtre."_fr);

    return plugin;
}

void InsertList::showPluginMenu (te::Plugin& plugin, int slot)
{
    te::Plugin::Ptr p (&plugin);
    juce::Component::SafePointer<InsertList> sp (this);
    auto inserts = Mixer::getInserts (*plugin.getOwnerList());

    juce::PopupMenu m;
    m.addSectionHeader (EditHelpers::getPluginDisplayName (plugin));
    m.addItem ("Ouvrir la fenêtre"_fr, [p] { p->showWindowExplicitly(); });
    m.addItem (juce::PopupMenu::Item ("Contourner (bypass)").setTicked (! plugin.isEnabled()).setAction ([p, sp]
    {
        p->edit.getUndoManager().beginNewTransaction ("Contourner l'effet");
        p->setEnabled (! p->isEnabled());
        if (sp != nullptr) sp->repaint();
    }));

    juce::PopupMenu replace;
    EditHelpers::addPluginItemsToMenu (replace, edit.engine, [p, sp] (std::function<te::Plugin::Ptr (te::Edit&)> create)
    {
        p->edit.getUndoManager().beginNewTransaction ("Remplacer l'effet");

        if (auto np = create (p->edit))
        {
            p->hideWindowForShutdown();
            Mixer::replaceInsert (*p, np);

            juce::Timer::callAfterDelay (dynamic_cast<te::ExternalPlugin*> (np.get()) != nullptr ? 600 : 0, [np]
            {
                if (np->getOwnerList() != nullptr)
                    np->showWindowExplicitly();
            });
        }

        if (sp != nullptr) sp->repaint();
    },
    [sp] { if (sp != nullptr && sp->onScanRequested) sp->onScanRequested(); });

    m.addSubMenu ("Remplacer par", replace);

    // Ses réglages : les miens, ceux d'usine du plugin, un fichier .vstpreset
    {
        juce::PopupMenu presets;
        const auto mine = Presets::getNames (Presets::getKey (plugin));
        auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin);
        const bool canSave = ext == nullptr || ! ext->isMissing();

        presets.addSectionHeader ("Mes réglages"_fr);

        for (auto& n : mine)
            presets.addItem (n, [p, sp, n]
            {
                if (Presets::load (*p, n) && sp != nullptr && sp->showMessage)
                    sp->showMessage ("Réglage « "_fr + n + " » chargé sur "_fr + EditHelpers::getPluginDisplayName (*p) + ".");
            });

        if (mine.isEmpty())
            presets.addItem ("(aucun pour l'instant)", false, false, [] {});

        presets.addItem ("Enregistrer le réglage actuel..."_fr, canSave, false, [p, sp]
        {
            askForText ("Enregistrer le réglage"_fr, "Nom du réglage (il se retrouve dans tous tes projets) :"_fr, "Mon réglage"_fr, "Enregistrer",
                        [p, sp] (juce::String name)
            {
                if (name.trim().isEmpty())
                    return;

                PresetLibrary::confirmReplace (PresetLibrary::presetExists (*p, name), name.trim(), [p, sp, name]
                {
                    if (PresetLibrary::savePreset (*p, name.trim(), {}) && sp != nullptr && sp->showMessage)
                        sp->showMessage ("Réglage « "_fr + name.trim() + " » enregistré pour "_fr + EditHelpers::getPluginDisplayName (*p) + ".");
                });
            });
        });

        if (const auto programs = Presets::getProgramNames (plugin); ! programs.isEmpty())
        {
            juce::PopupMenu factory;
            const int current = Presets::getCurrentProgram (plugin);

            for (int i = 0; i < programs.size(); ++i)
                factory.addItem (programs[i], true, i == current, [p, sp, i, name = programs[i]]
                {
                    if (Presets::setProgram (*p, i) && sp != nullptr && sp->showMessage)
                        sp->showMessage ("Réglage d'usine « "_fr + name + " ».");
                });

            presets.addSubMenu ("Réglages d'usine du plugin"_fr, factory);
        }

        if (ext != nullptr && ext->isVST3() && ! ext->isMissing())
        {
            presets.addItem ("Charger un fichier de réglage VST3 (.vstpreset)..."_fr, [p, sp]
            {
                auto chooser = std::make_shared<juce::FileChooser> ("Choisir un réglage VST3"_fr,
                                                                    juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.vstpreset");

                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [p, sp, chooser] (const juce::FileChooser& fc)
                {
                    const auto f = fc.getResult();

                    if (f == juce::File())
                        return;

                    const bool ok = Presets::loadVstPresetFile (*p, f);

                    if (sp != nullptr && sp->showMessage)
                        sp->showMessage (ok ? "Réglage « "_fr + f.getFileNameWithoutExtension() + " » chargé."_fr
                                            : "Ce fichier de réglage n'a pas pu être chargé sur ce plugin."_fr);
                });
            });
        }

        m.addSubMenu ("Réglages"_fr, presets);
    }

    addChainItems (m);
    m.addSeparator();
    m.addItem (juce::PopupMenu::Item ("Monter").setEnabled (slot > 0).setAction ([p, sp]
    {
        p->edit.getUndoManager().beginNewTransaction ("Monter l'effet");
        Mixer::moveInsert (*p, -1);
        if (sp != nullptr) sp->repaint();
    }));
    m.addItem (juce::PopupMenu::Item ("Descendre").setEnabled (slot < inserts.size() - 1).setAction ([p, sp]
    {
        p->edit.getUndoManager().beginNewTransaction ("Descendre l'effet");
        Mixer::moveInsert (*p, 1);
        if (sp != nullptr) sp->repaint();
    }));
    m.addSeparator();
    m.addItem ("Supprimer l'effet", [p, sp]
    {
        p->edit.getUndoManager().beginNewTransaction ("Supprimer l'effet");
        p->hideWindowForShutdown();
        Mixer::removeInsert (*p);
        if (sp != nullptr) sp->repaint();
    });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

//==============================================================================
// Envois
//==============================================================================
SendList::SendList (te::AudioTrack& t, std::function<void (const juce::String&)> message) : track (t), showMessage (std::move (message))
{
    setTooltip ("Envois vers les groupes d'effets : glisse sur la barre pour régler le niveau, clic sur le nom pour éteindre ou rallumer "
                "(le niveau est gardé), double-clic : 0 dB, clic droit : pré ou post-fader, valeurs, copier."_fr);
}

void SendList::refuseLoop (te::AudioTrack& fx)
{
    if (showMessage)
        showMessage (Tracks::describeLoop (track, fx));
}

juce::Array<te::AudioTrack*> SendList::getFxTracks() const
{
    juce::Array<te::AudioTrack*> list;

    for (auto fx : Tracks::getFxTracks (track.edit))
        if (fx != &track && Tracks::getFxBus (*fx) >= 0)
            list.add (fx);

    return list;
}

int SendList::getNumRows() const
{
    return getFxTracks().size();
}

int SendList::getNameWidth() const
{
    // Dans la tranche : 46 px ; dans les réglages de la voie (plus large) : le nom en entier
    return juce::jlimit (46, 130, getWidth() / 3);
}

juce::Rectangle<int> SendList::getBarArea (int row) const
{
    const int nameWidth = getNameWidth();
    return { nameWidth, row * rowHeight + 2, getWidth() - nameWidth, rowHeight - 4 };
}

void SendList::paint (juce::Graphics& g)
{
    const auto fxTracks = getFxTracks();

    if (fxTracks.isEmpty())
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (10.5f));
        g.drawText ("Pas de piste d'effet", getLocalBounds(), juce::Justification::centredLeft, true);
        return;
    }

    for (int row = 0; row < fxTracks.size(); ++row)
    {
        auto* fx = fxTracks[row];
        const int bus = Tracks::getFxBus (*fx);
        const float db = Tracks::getSendLevelDb (track, bus);      // le niveau réglé, même éteint
        const bool on = Tracks::isSendOn (track, bus);
        auto send = VocalSession::getSend (track, bus);
        const bool pre = send != nullptr && Mixer::isSendPreFader (track, *send);
        const bool loop = send == nullptr && Tracks::wouldLoopSend (track, bus);

        g.setColour (on ? Theme::text : Theme::textFaint.withAlpha (loop ? 0.45f : 1.0f));
        g.setFont (Theme::font (10.5f, on));
        g.drawText (fx->getName(), juce::Rectangle<int> (0, row * rowHeight, getNameWidth() - 2, rowHeight), juce::Justification::centredLeft, true);

        auto bar = getBarArea (row).toFloat();
        g.setColour (Theme::surface2);
        g.fillRoundedRectangle (bar, 2.0f);

        if (send != nullptr && db > -99.0f)
        {
            // Éteint : la barre reste, en pâle, au niveau qui reviendra
            g.setColour (EditHelpers::getTrackColour (*fx).withAlpha (on ? 0.85f : 0.25f));
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * Mixer::dbToFaderPosition (db)), 2.0f);
        }

        g.setColour (Theme::text.withAlpha (on ? 0.95f : 0.5f));
        g.setFont (Theme::font (9.5f, true));
        const auto value = loop ? juce::String ("boucle") : on ? Mixer::formatDb (db)
                                 : send != nullptr && db > -99.0f ? "off " + Mixer::formatDb (db) : juce::String ("off");
        g.drawText ((pre ? "pré  "_fr : juce::String()) + value, bar.reduced (3.0f, 0.0f).toNearestInt(),
                    juce::Justification::centredRight, false);
    }
}

void SendList::setFromX (int row, int x)
{
    const auto fxTracks = getFxTracks();

    if (! juce::isPositiveAndBelow (row, fxTracks.size()))
        return;

    auto bar = getBarArea (row);
    const float pos = juce::jlimit (0.0f, 1.0f, (float) (x - bar.getX()) / (float) juce::jmax (1, bar.getWidth()));

    if (! Tracks::setSendDb (track, Tracks::getFxBus (*fxTracks[row]), Mixer::faderPositionToDb (pos)))
    {
        draggingRow = -1;
        refuseLoop (*fxTracks[row]);
    }

    repaint();
}

void SendList::mouseDown (const juce::MouseEvent& e)
{
    const auto fxTracks = getFxTracks();
    const int row = e.y / rowHeight;
    draggingRow = -1;

    if (! juce::isPositiveAndBelow (row, fxTracks.size()))
        return;

    const int bus = Tracks::getFxBus (*fxTracks[row]);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    juce::Component::SafePointer<SendList> sp (this);

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Envoi vers " + fxTracks[row]->getName());
        auto send = VocalSession::getSend (track, bus);
        const bool pre = send != nullptr && Mixer::isSendPreFader (track, *send);

        for (float db : { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f })
            m.addItem (Mixer::formatDb (db) + " dB", [t, bus, db, sp, fx = juce::ReferenceCountedObjectPtr<te::AudioTrack> (fxTracks[row])]
            {
                t->edit.getUndoManager().beginNewTransaction ("Envoi");

                if (! Tracks::setSendDb (*t, bus, db) && sp != nullptr)
                    sp->refuseLoop (*fx);

                if (sp != nullptr) sp->repaint();
            });

        const bool on = Tracks::isSendOn (track, bus);
        m.addItem (juce::PopupMenu::Item (on ? "Éteindre (le niveau est gardé)"_fr : "Rallumer (au niveau d'avant)"_fr)
                     .setEnabled (send != nullptr).setAction ([t, bus, sp, on]
        {
            t->edit.getUndoManager().beginNewTransaction ("Envoi");
            Tracks::setSendOn (*t, bus, ! on);
            if (sp != nullptr) sp->repaint();
        }));

        m.addSeparator();
        m.addItem (juce::PopupMenu::Item ("Pré-fader (avant le volume de la piste)"_fr).setTicked (pre).setEnabled (send != nullptr).setAction ([t, bus, sp]
        {
            if (auto s = VocalSession::getSend (*t, bus))
            {
                t->edit.getUndoManager().beginNewTransaction ("Envoi pré-fader"_fr);
                Mixer::setSendPreFader (*t, *s, true);
            }

            if (sp != nullptr) sp->repaint();
        }));
        m.addItem (juce::PopupMenu::Item ("Post-fader (après le volume, comme d'habitude)"_fr).setTicked (send != nullptr && ! pre).setEnabled (send != nullptr).setAction ([t, bus, sp]
        {
            if (auto s = VocalSession::getSend (*t, bus))
            {
                t->edit.getUndoManager().beginNewTransaction ("Envoi post-fader");
                Mixer::setSendPreFader (*t, *s, false);
            }

            if (sp != nullptr) sp->repaint();
        }));

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        return;
    }

    track.edit.getUndoManager().beginNewTransaction ("Envoi");

    if (e.x < getNameWidth())
    {
        // Clic sur le nom : éteindre ou rallumer l'envoi (rallumé, il revient au niveau d'avant)
        if (! Tracks::setSendOn (track, bus, ! Tracks::isSendOn (track, bus)))
            refuseLoop (*fxTracks[row]);

        repaint();
        return;
    }

    draggingRow = row;
    setFromX (row, e.x);

    // Prendre le niveau : comme le fader, ce geste écrit l'automation de l'envoi pendant la lecture (Touch, Latch, Écriture)
    endGesture();

    if (auto send = VocalSession::getSend (track, bus); send != nullptr && draggingRow >= 0)
    {
        gestureParam = send->gain;
        gestureParam->parameterChangeGestureBegin();
        setFromX (row, e.x);
    }
}

void SendList::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingRow >= 0)
        setFromX (draggingRow, e.x);
}

void SendList::mouseUp (const juce::MouseEvent&)
{
    endGesture();
    draggingRow = -1;
}

void SendList::endGesture()
{
    if (gestureParam != nullptr)
        gestureParam->parameterChangeGestureEnd();

    gestureParam = nullptr;
}

void SendList::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto fxTracks = getFxTracks();
    const int row = e.y / rowHeight;

    if (e.x >= getNameWidth() && juce::isPositiveAndBelow (row, fxTracks.size()))
    {
        track.edit.getUndoManager().beginNewTransaction ("Envoi");
        if (! Tracks::setSendDb (track, Tracks::getFxBus (*fxTracks[row]), 0.0f))
            refuseLoop (*fxTracks[row]);

        repaint();
    }
}

//==============================================================================
// Base des tranches
//==============================================================================
StripBase::StripBase (EditViewState& vs) : viewState (vs), edit (vs.edit)
{
    addAndMakeVisible (meter);
    styleSmallButton (valueButton);
}

void StripBase::setupFader (te::VolumeAndPanPlugin* vol)
{
    volume = vol;

    if (volume == nullptr)
        return;

    fader.setRange (0.0, 1.0);
    fader.setDoubleClickReturnValue (true, (double) Mixer::dbToFaderPosition (0.0f));
    fader.setWantsKeyboardFocus (false);
    fader.setTooltip ("Volume (double-clic : 0 dB)");
    // Le geste (prendre / lâcher le fader) : c'est lui qui déclenche l'écriture de l'automation en Touch, Latch, Écriture
    fader.onDragStart = [this]
    {
        edit.getUndoManager().beginNewTransaction ("Volume");

        if (volume != nullptr && ! volumeGesture)
        {
            volumeGesture = true;
            volume->volParam->parameterChangeGestureBegin();
        }
    };
    fader.onDragEnd = [this]
    {
        if (volume != nullptr && volumeGesture)
            volume->volParam->parameterChangeGestureEnd();

        volumeGesture = false;
    };
    fader.onValueChange = [this]
    {
        if (volume != nullptr)
            volume->setVolumeDb (Mixer::faderPositionToDb ((float) fader.getValue()));

        valueButton.setButtonText (Mixer::formatDb (volume != nullptr ? volume->getVolumeDb() : 0.0f));
    };
    addAndMakeVisible (fader);

    pan.setRange (-1.0, 1.0);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.setWantsKeyboardFocus (false);
    pan.setTooltip ("Panoramique : gauche / droite (double-clic : au centre)");
    pan.onDragStart = [this]
    {
        edit.getUndoManager().beginNewTransaction ("Panoramique");

        if (volume != nullptr && ! panGesture)
        {
            panGesture = true;
            volume->panParam->parameterChangeGestureBegin();
        }
    };
    pan.onDragEnd = [this]
    {
        if (volume != nullptr && panGesture)
            volume->panParam->parameterChangeGestureEnd();

        panGesture = false;
    };
    pan.onValueChange = [this]
    {
        if (volume != nullptr)
            volume->setPan ((float) pan.getValue());
    };
    addAndMakeVisible (pan);

    valueButton.setTooltip ("Clique pour taper le volume en dB");
    valueButton.onClick = [this]
    {
        juce::Component::SafePointer<StripBase> sp (this);
        askForText ("Volume", "Volume en dB (de -100 à +6) :"_fr, Mixer::formatDb (volume != nullptr ? volume->getVolumeDb() : 0.0f), "OK", [sp] (juce::String v)
        {
            if (sp == nullptr || sp->volume == nullptr)
                return;

            const float db = juce::jlimit (-100.0f, 6.0f, v.replaceCharacter (',', '.').retainCharacters ("+-.0123456789").getFloatValue());
            sp->edit.getUndoManager().beginNewTransaction ("Volume");
            sp->volume->setVolumeDb (db);
            sp->syncFader();
        });
    };
    addAndMakeVisible (valueButton);
    syncFader();
}

void StripBase::syncFader()
{
    if (volume == nullptr)
        return;

    if (! fader.isMouseButtonDown())
        fader.setValue (Mixer::dbToFaderPosition (volume->getVolumeDb()), juce::dontSendNotification);

    if (! pan.isMouseButtonDown())
        pan.setValue (volume->getPan(), juce::dontSendNotification);

    valueButton.setButtonText (Mixer::formatDb (volume->getVolumeDb()));
    pan.setTooltip ("Panoramique : "_fr + Mixer::formatPan (volume->getPan()) + " (double-clic : au centre)");
}

void StripBase::paintBackground (juce::Graphics& g, juce::Colour colour, bool selected)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f, 0.0f);
    g.setColour (selected ? Theme::laneSelected.brighter (0.08f) : Theme::surface1);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (selected ? Theme::gold.withAlpha (0.7f) : Theme::border);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
    g.setColour (colour);
    g.fillRoundedRectangle (r.removeFromTop (4.0f), 2.0f);
}

//==============================================================================
// Tranche d'une piste
//==============================================================================
ChannelStrip::ChannelStrip (EditViewState& vs, te::AudioTrack& t)
    : StripBase (vs), trackPtr (&t), track (t),
      inserts (vs.edit, [this] { return &track.pluginList; }, vs.showMessage)
{
    setupFader (track.getVolumePlugin());

    meterPlugin = track.getLevelMeterPlugin();

    if (auto lm = dynamic_cast<te::LevelMeterPlugin*> (meterPlugin.get()))
    {
        measurer = &lm->measurer;
        measurer->addClient (*this);
    }

    inserts.onScanRequested = [this] { if (onScanRequested) onScanRequested(); };
    addAndMakeVisible (inserts);

    if (Tracks::canSend (track))
    {
        sends = std::make_unique<SendList> (track, vs.showMessage);
        addAndMakeVisible (*sends);
    }

    styleSmallButton (inputButton);
    styleSmallButton (outputButton);
    inputButton.onClick = [this] { showInputMenu(); };
    outputButton.onClick = [this] { showOutputMenu(); };
    inputButton.setTooltip ("Entrée de la carte son de la piste"_fr);
    outputButton.setTooltip ("Sortie de la piste : le Master ou un groupe (Bus Voix...)");
    addChildComponent (inputButton);
    addAndMakeVisible (outputButton);
    inputButton.setVisible (holdsClips());

    muteButton.onClick = [this] { track.setMute (! track.isMuted (false)); };
    soloButton.onClick = [this] { track.setSolo (! track.isSolo (false)); };
    armButton.onClick = [this]
    {
        if (EditHelpers::getWaveInputs (edit).isEmpty())
        {
            if (viewState.showMessage)
                viewState.showMessage ("Aucune entrée de carte son : branche ta carte son, puis Studio > Configuration du studio."_fr);
            return;
        }

        EditHelpers::setArmed (track, ! EditHelpers::isArmed (track));
    };
    monitorButton.onClick = [this] { EditHelpers::setMonitoring (track, ! EditHelpers::isMonitoring (track)); };
    muteButton.setTooltip ("Couper la piste (M)");
    soloButton.setTooltip ("Écouter la piste seule (S)"_fr);
    armButton.setTooltip ("Armer pour enregistrer (R)");
    monitorButton.setTooltip ("Écoute de l'entrée au casque"_fr);

    addAndMakeVisible (muteButton);
    addAndMakeVisible (soloButton);
    addChildComponent (armButton);
    addChildComponent (monitorButton);
    armButton.setVisible (holdsClips());
    monitorButton.setVisible (holdsClips());

    refreshState();
    startTimerHz (25);
}

ChannelStrip::~ChannelStrip()
{
    stopTimer();

    if (measurer != nullptr)
        measurer->removeClient (*this);
}

bool ChannelStrip::holdsClips() const
{
    return Tracks::canHoldClips (track);
}

void ChannelStrip::timerCallback()
{
    if (measurer != nullptr)
        meter.setLevels (getAndClearAudioLevel (0).dB, getAndClearAudioLevel (1).dB, true);

    if (++tick % 5 != 0)
        return;

    refreshState();

    // Pendant la lecture, une courbe d'envoi bouge la barre toute seule
    if (sends != nullptr && edit.getTransport().isPlaying())
        sends->repaint();
}

void ChannelStrip::refreshState()
{
    syncFader();
    muteButton.setToggleState (track.isMuted (false), juce::dontSendNotification);
    soloButton.setToggleState (track.isSolo (false), juce::dontSendNotification);
    armButton.setToggleState (EditHelpers::isArmed (track), juce::dontSendNotification);
    monitorButton.setToggleState (EditHelpers::isMonitoring (track), juce::dontSendNotification);

    const auto in = juce::String::fromUTF8 ("\xe2\x86\x90 ") + EditHelpers::getInputName (EditHelpers::getTrackInput (track));
    const auto out = juce::String::fromUTF8 ("\xe2\x86\x92 ") + Tracks::getOutputName (track);

    if (inputButton.getButtonText() != in)    inputButton.setButtonText (in);
    if (outputButton.getButtonText() != out)  outputButton.setButtonText (out);

    inserts.repaint();

    if (sends != nullptr)
        sends->repaint();

    repaint (nameArea);
}

void ChannelStrip::paint (juce::Graphics& g)
{
    const bool selected = viewState.selectedTrackID == track.itemID;
    paintBackground (g, EditHelpers::getTrackColour (track), selected);

    if (showsName)
    {
        auto r = nameArea;
        g.setColour (Theme::text);
        g.setFont (Theme::font (12.5f, true));
        g.drawText (track.getName(), r.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (EditHelpers::getTrackColour (track));
        g.setFont (Theme::captionFont());
        g.drawText (VocalSession::getRoleLabel (VocalSession::getRole (track)), r, juce::Justification::centredLeft, true);
    }

    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText ("INSERTS", inserts.getBounds().translated (0, -14).withHeight (13), juce::Justification::centredLeft, false);

    if (sends != nullptr)
        g.drawText ("ENVOIS", sends->getBounds().translated (0, -14).withHeight (13), juce::Justification::centredLeft, false);

    // Graduation du fader
    g.setColour (Theme::textFaint.withAlpha (0.8f));
    g.setFont (Theme::font (9.0f));

    for (float db : { 6.0f, 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
    {
        const auto fb = fader.getBounds();
        const float pos = Mixer::dbToFaderPosition (db);
        const int y = fb.getY() + 6 + juce::roundToInt ((1.0f - pos) * (float) (fb.getHeight() - 12));
        g.drawText (juce::String ((int) db), juce::Rectangle<int> (faderArea.getX(), y - 6, 18, 12), juce::Justification::centredLeft, false);
    }
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().reduced (7, 6);
    r.removeFromTop (3);
    nameArea = r.removeFromTop (showsName ? 34 : 0);

    if (holdsClips())
        inputButton.setBounds (r.removeFromTop (20));

    r.removeFromTop (18);
    inserts.setBounds (r.removeFromTop (Mixer::numInsertSlots * slotHeight));

    if (sends != nullptr)
    {
        r.removeFromTop (18);
        sends->setBounds (r.removeFromTop (juce::jmax (1, sends->getNumRows()) * SendList::rowHeight));
    }

    r.removeFromTop (4);
    outputButton.setBounds (r.removeFromBottom (20));
    r.removeFromBottom (4);

    auto buttons = r.removeFromBottom (22);
    const int bw = buttons.getWidth() / 4;
    muteButton.setBounds (buttons.removeFromLeft (bw).reduced (1));
    soloButton.setBounds (buttons.removeFromLeft (bw).reduced (1));
    armButton.setBounds (buttons.removeFromLeft (bw).reduced (1));
    monitorButton.setBounds (buttons.reduced (1));
    r.removeFromBottom (4);
    valueButton.setBounds (r.removeFromBottom (18).reduced (14, 0));
    r.removeFromBottom (2);

    pan.setBounds (r.removeFromTop (40).withSizeKeepingCentre (40, 40));
    faderArea = r;
    auto f = r;
    meter.setBounds (f.removeFromRight (12));
    f.removeFromLeft (18);
    fader.setBounds (f);
}

int ChannelStrip::getMinimumHeight() const
{
    // Les mêmes hauteurs que resized(), plus la hauteur minimum du fader
    int h = 12 + 3 + (showsName ? 34 : 0) + (holdsClips() ? 20 : 0) + 18 + Mixer::numInsertSlots * slotHeight;

    if (sends != nullptr)
        h += 18 + juce::jmax (1, sends->getNumRows()) * SendList::rowHeight;

    return h + 4 + 20 + 4 + 22 + 4 + 18 + 2 + 40 + faderMinHeight;
}

void ChannelStrip::mouseDown (const juce::MouseEvent& e)
{
    viewState.setSelectedTrack (&track);
    repaint();

    if (e.mods.isPopupMenu())
        createStripMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

juce::PopupMenu ChannelStrip::createStripMenu()
{
    juce::PopupMenu m;
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    juce::Component::SafePointer<ChannelStrip> sp (this);
    m.addSectionHeader (track.getName());

    m.addItem ("Renommer...", [t]
    {
        askForText ("Renommer la piste", "Nouveau nom :", t->getName(), "Renommer", [t] (juce::String name)
        {
            if (name.trim().isNotEmpty())
            {
                t->edit.getUndoManager().beginNewTransaction ("Renommer la piste");
                Tracks::rename (*t, name.trim());
            }
        });
    });

    juce::PopupMenu colours;
    const auto names = Theme::trackColourNames();
    const auto current = Tracks::getColour (track);

    for (int i = 0; i < names.size(); ++i)
    {
        const auto c = Theme::trackColour (i);
        colours.addItem (juce::PopupMenu::Item (names[i]).setColour (c).setTicked (current == c).setAction ([t, c, sp]
        {
            t->edit.getUndoManager().beginNewTransaction ("Couleur de la piste");
            Tracks::setColour (*t, c);
            if (sp != nullptr) sp->repaint();
        }));
    }

    m.addSubMenu ("Couleur", colours);
    m.addSeparator();
    m.addItem (juce::PopupMenu::Item ("Couper (M)").setTicked (track.isMuted (false)).setAction ([t] { t->setMute (! t->isMuted (false)); }));
    m.addItem (juce::PopupMenu::Item ("Solo (S)").setTicked (track.isSolo (false)).setAction ([t] { t->setSolo (! t->isSolo (false)); }));

    if (holdsClips())
    {
        m.addItem (juce::PopupMenu::Item ("Armer pour enregistrer (R)").setTicked (EditHelpers::isArmed (track))
                     .setAction ([sp] { if (sp != nullptr) sp->armButton.triggerClick(); }));
        m.addItem (juce::PopupMenu::Item ("Écoute de l'entrée"_fr).setTicked (EditHelpers::isMonitoring (track))
                     .setAction ([t] { EditHelpers::setMonitoring (*t, ! EditHelpers::isMonitoring (*t)); }));
    }

    m.addSeparator();

    if (auto vol = track.getVolumePlugin())
    {
        te::Plugin::Ptr v (vol);
        m.addItem ("Volume à 0 dB (double-clic sur le fader)"_fr, [v]
        {
            if (auto vp = dynamic_cast<te::VolumeAndPanPlugin*> (v.get()))
            {
                vp->edit.getUndoManager().beginNewTransaction ("Volume");
                vp->setVolumeDb (0.0f);
            }
        });
        m.addItem ("Panoramique au centre"_fr, [v]
        {
            if (auto vp = dynamic_cast<te::VolumeAndPanPlugin*> (v.get()))
            {
                vp->edit.getUndoManager().beginNewTransaction ("Panoramique"_fr);
                vp->setPan (0.0f);
            }
        });
    }

    if (onShowRack)
    {
        m.addSeparator();
        m.addItem ("Réglages de la voie : inserts, EQ, envois (E)"_fr, [sp] { if (sp != nullptr && sp->onShowRack) sp->onShowRack(); });
    }

    return m;
}

void ChannelStrip::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! nameArea.contains (e.getPosition()))
        return;

    te::Track::Ptr t (&track);
    askForText ("Renommer la piste", "Nouveau nom :", track.getName(), "Renommer", [t] (juce::String name)
    {
        if (name.trim().isNotEmpty())
        {
            t->edit.getUndoManager().beginNewTransaction ("Renommer la piste");
            Tracks::rename (*t, name.trim());
        }
    });
}

void ChannelStrip::showInputMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Entrée de la carte son pour "_fr + track.getName());
    auto current = EditHelpers::getTrackInput (track);
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);

    for (auto in : EditHelpers::getWaveInputs (edit))
    {
        const auto name = EditHelpers::getInputName (in);

        m.addItem (name, true, in == current, [t, name]
        {
            for (auto i : EditHelpers::getWaveInputs (t->edit))
                if (EditHelpers::getInputName (i) == name)
                    EditHelpers::setTrackInput (*t, i);
        });
    }

    m.addItem ("Aucune entrée"_fr, true, current == nullptr, [t] { EditHelpers::setTrackInput (*t, nullptr); });
    m.addSeparator();
    m.addItem ("Configurer la carte son...", [] { runCommand (CommandIDs::studioSetup); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&inputButton));
}

void ChannelStrip::showOutputMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Sortie de "_fr + track.getName());
    juce::ReferenceCountedObjectPtr<te::AudioTrack> t (&track);
    auto current = track.getOutput().getDestinationTrack();

    m.addItem ("Master", true, current == nullptr, [t] { t->edit.getUndoManager().beginNewTransaction ("Sortie"); Tracks::setOutput (*t, nullptr); });

    for (auto g : Tracks::getGroupTracks (track.edit))
    {
        if (g == &track)
            continue;

        // Un groupe qui ferait revenir le son dans la piste : grisé, avec la raison
        if (Tracks::wouldLoopOutput (track, *g))
        {
            m.addItem (g->getName() + "  (impossible : boucle de son)", false, false, [] {});
            continue;
        }

        juce::ReferenceCountedObjectPtr<te::AudioTrack> dest (g);
        m.addItem (g->getName(), true, current == g, [t, dest]
        {
            t->edit.getUndoManager().beginNewTransaction ("Sortie");
            Tracks::setOutput (*t, dest.get());
        });
    }

    if (Tracks::getGroupTracks (track.edit).isEmpty())
        m.addItem ("(Pas encore de groupe : clic droit sur des pistes, Créer un groupe)"_fr, false, false, [] {});

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&outputButton));
}

//==============================================================================
// Tranche d'une entrée
//==============================================================================
InputStrip::InputStrip (EditViewState& vs, te::InputDeviceInstance& in) : StripBase (vs), inputName (EditHelpers::getInputName (&in))
{
    styleSmallButton (assignButton);
    assignButton.setButtonText ("Assigner...");
    assignButton.setTooltip ("Choisir la piste qui enregistre depuis cette entrée"_fr);
    assignButton.onClick = [this] { showAssignMenu(); };
    addAndMakeVisible (assignButton);
    meter.setTooltip ("Niveau de l'entrée en direct : règle le gain de ta carte son pour rester dans le vert et le jaune."_fr);
    startTimerHz (25);
}

te::InputDeviceInstance* InputStrip::findInput() const
{
    for (auto in : EditHelpers::getWaveInputs (edit))
        if (EditHelpers::getInputName (in) == inputName)
            return in;

    return nullptr;
}

void InputStrip::timerCallback()
{
    auto input = findInput();

    if (input == nullptr)
        return;

    if (auto* mon = viewState.inputMonitor)
    {
        const auto channels = Mixer::getDeviceChannels (input);
        float l = 0.0f, r = 0.0f;

        if (! channels.empty())
        {
            l = mon->getLastPeak (channels[0]);
            r = channels.size() > 1 ? mon->getLastPeak (channels[1]) : l;
        }

        meter.setLevels (juce::Decibels::gainToDecibels (l, -100.0f), juce::Decibels::gainToDecibels (r, -100.0f), channels.size() > 1);
    }

    juce::StringArray names;

    for (auto t : Mixer::getTracksOnInput (edit, input))
        names.add (t->getName());

    const auto text = names.isEmpty() ? juce::String ("aucune piste") : names.joinIntoString ("\n");

    if (text != tracksText)
    {
        tracksText = text;
        repaint();
    }
}

void InputStrip::paint (juce::Graphics& g)
{
    paintBackground (g, Theme::monitor, false);
    auto r = getLocalBounds().reduced (7, 6);
    r.removeFromTop (3);

    g.setColour (Theme::text);
    g.setFont (Theme::font (12.0f, true));
    g.drawText (inputName, r.removeFromTop (18), juce::Justification::centredLeft, true);
    g.setColour (Theme::monitor);
    g.setFont (Theme::captionFont());
    g.drawText ("ENTRÉE"_fr, r.removeFromTop (14), juce::Justification::centredLeft, false);

    r.removeFromTop (8);
    g.setColour (Theme::textFaint);
    g.drawText ("PISTES", r.removeFromTop (14), juce::Justification::centredLeft, false);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (11.0f));
    g.drawFittedText (tracksText, r.removeFromTop (60), juce::Justification::topLeft, 4);
}

void InputStrip::resized()
{
    auto r = getLocalBounds().reduced (7, 6);
    assignButton.setBounds (r.removeFromBottom (20));
    r.removeFromBottom (6);
    r.removeFromTop (130);
    meter.setBounds (r.withSizeKeepingCentre (14, r.getHeight()));
}

void InputStrip::showAssignMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Enregistrer " + inputName + " sur :");
    const auto name = inputName;
    auto& e = edit;
    auto input = findInput();

    for (auto t : te::getAudioTracks (edit))
    {
        if (! Tracks::canHoldClips (*t))
            continue;

        juce::ReferenceCountedObjectPtr<te::AudioTrack> tp (t);
        m.addItem (t->getName(), true, input != nullptr && EditHelpers::getTrackInput (*t) == input, [tp, name, &e]
        {
            for (auto i : EditHelpers::getWaveInputs (e))
                if (EditHelpers::getInputName (i) == name)
                    EditHelpers::setTrackInput (*tp, i);
        });
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&assignButton));
}

//==============================================================================
// Tranche du Master
//==============================================================================
MasterStrip::MasterStrip (EditViewState& vs)
    : StripBase (vs), inserts (vs.edit, [&e = vs.edit] { return &e.getMasterPluginList(); }, vs.showMessage)
{
    setupFader (edit.getMasterVolumePlugin().get());
    inserts.onScanRequested = [this] { if (onScanRequested) onScanRequested(); };
    addAndMakeVisible (inserts);

    styleSmallButton (outputButton);
    outputButton.setTooltip ("Sortie de la carte son (changer dans Configuration du studio)");
    outputButton.onClick = [] { runCommand (CommandIDs::studioSetup); };
    addAndMakeVisible (outputButton);

    edit.getTransport().addListener (this);
    attachMeter();
    startTimerHz (25);
}

MasterStrip::~MasterStrip()
{
    stopTimer();
    edit.getTransport().removeListener (this);
    detachMeter();
}

void MasterStrip::attachMeter()
{
    // Le vumètre du Master est dans la lecture du moteur : quand elle est recréée, on s'y rebranche
    auto epc = edit.getTransport().getCurrentPlaybackContext();

    if (epc != nullptr)
    {
        epc->masterLevels.removeClient (*this);
        epc->masterLevels.addClient (*this);
    }

    registeredContext = epc;
}

void MasterStrip::detachMeter()
{
    auto epc = edit.getTransport().getCurrentPlaybackContext();

    if (epc != nullptr && epc == registeredContext)
        epc->masterLevels.removeClient (*this);

    registeredContext = nullptr;
}

void MasterStrip::timerCallback()
{
    if (edit.getTransport().getCurrentPlaybackContext() != registeredContext)
        attachMeter();

    meter.setLevels (getAndClearAudioLevel (0).dB, getAndClearAudioLevel (1).dB, true);
    syncFader();

    const auto out = juce::String::fromUTF8 ("\xe2\x86\x92 ") + Mixer::getOutputDeviceName (edit);

    if (outputButton.getButtonText() != out)
        outputButton.setButtonText (out);

    inserts.repaint();
}

void MasterStrip::paint (juce::Graphics& g)
{
    paintBackground (g, Theme::gold, false);
    auto r = getLocalBounds().reduced (7, 6);
    r.removeFromTop (3);
    g.setColour (Theme::gold);
    g.setFont (Theme::font (13.0f, true));
    g.drawText ("MASTER", r.removeFromTop (18), juce::Justification::centredLeft, false);
    g.setColour (Theme::textFaint);
    g.setFont (Theme::captionFont());
    g.drawText ("SORTIE GÉNÉRALE"_fr, r.removeFromTop (14), juce::Justification::centredLeft, false);
    g.drawText ("INSERTS", inserts.getBounds().translated (0, -14).withHeight (13), juce::Justification::centredLeft, false);
}

void MasterStrip::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        createMasterMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

juce::PopupMenu MasterStrip::createMasterMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Master");
    te::Plugin::Ptr v (edit.getMasterVolumePlugin().get());
    m.addItem ("Volume à 0 dB (double-clic sur le fader)"_fr, [v]
    {
        if (auto vp = dynamic_cast<te::VolumeAndPanPlugin*> (v.get()))
        {
            vp->edit.getUndoManager().beginNewTransaction ("Volume");
            vp->setVolumeDb (0.0f);
        }
    });
    m.addItem ("Sortie de la carte son (Configuration du studio)...", [] { runCommand (CommandIDs::studioSetup); });
    return m;
}

void MasterStrip::resized()
{
    auto r = getLocalBounds().reduced (7, 6);
    r.removeFromTop (3 + 34);
    r.removeFromTop (18);
    inserts.setBounds (r.removeFromTop (Mixer::numInsertSlots * slotHeight));
    r.removeFromTop (6);
    outputButton.setBounds (r.removeFromBottom (20));
    r.removeFromBottom (4);
    valueButton.setBounds (r.removeFromBottom (18).reduced (16, 0));
    r.removeFromBottom (4);
    pan.setVisible (false);
    faderArea = r;
    meter.setBounds (r.removeFromRight (16));
    r.removeFromRight (4);
    fader.setBounds (r.reduced (8, 0));
}

//==============================================================================
// La console
//==============================================================================
MixerView::MixerView (EditViewState& vs) : viewState (vs), edit (vs.edit)
{
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (true, true);     // vertical : seulement si la fenêtre est trop basse

    styleSmallButton (scanButton);
    styleSmallButton (closeButton);
    scanButton.setButtonText ("Rechercher mes plugins (VST3 / AU)...");
    scanButton.onClick = [this] { runCommand (CommandIDs::showPluginScanner); };
    closeButton.setButtonText ("Fenêtre projet (F3)"_fr);
    closeButton.onClick = [] { runCommand (CommandIDs::toggleMixer); };
    addAndMakeVisible (scanButton);
    addAndMakeVisible (closeButton);

    styleSmallButton (rackButton);
    rackButton.setButtonText ("Voie : inserts, EQ, envois (E)");
    rackButton.setTooltip ("Afficher ou masquer les réglages de la voie sélectionnée, en haut de la console (touche E)"_fr);
    rackButton.setClickingTogglesState (false);
    rackButton.setColour (juce::TextButton::buttonOnColourId, Theme::goldDim);
    rackButton.onClick = [this] { setRackShown (! isRackShown()); };
    addAndMakeVisible (rackButton);

    // Ancien projet (sans ce réglage) : les réglages de la voie sont affichés
    addChildComponent (rack);
    rackWanted = (int) edit.state.getProperty ("docartMixerRack", 1) != 0;
    rack.setVisible (rackWanted);
    rackButton.setToggleState (rackWanted, juce::dontSendNotification);

    edit.state.addListener (this);
    rebuild();
    startTimer (1000);
}

MixerView::~MixerView()
{
    stopTimer();
    edit.state.removeListener (this);
}

void MixerView::rebuild()
{
    if (! isVisible())
    {
        if (! strips.isEmpty() || ! inputStrips.isEmpty() || master != nullptr)
        {
            inputStrips.clear();
            strips.clear();
            master.reset();
            lastLayout = {};
        }

        return;
    }

    // Rien n'a changé dans la liste des pistes et des entrées : on garde les tranches (un fader en cours reste en main)
    juce::String layout;
    const auto inputs = EditHelpers::getWaveInputsFor (edit, false);
    const auto tracks = Mixer::getStripTracks (edit);

    for (auto in : inputs)
        layout << EditHelpers::getInputName (in) << "|";

    for (auto t : tracks)
        layout << t->itemID.toString() << (Tracks::canSend (*t) ? "s" : "") << ":" << Tracks::getFxTracks (edit).size() << "|";

    if (layout == lastLayout && master != nullptr)
        return;

    lastLayout = layout;
    inputStrips.clear();
    strips.clear();

    auto scan = [this] { runCommand (CommandIDs::showPluginScanner); };

    for (auto in : inputs)
        holder.addAndMakeVisible (inputStrips.add (new InputStrip (viewState, *in)));

    for (auto t : tracks)
    {
        auto s = strips.add (new ChannelStrip (viewState, *t));
        s->onScanRequested = scan;
        s->onShowRack = [this, sp = juce::Component::SafePointer<ChannelStrip> (s)]
        {
            if (sp != nullptr)
                viewState.setSelectedTrack (&sp->getTrack());

            setRackShown (true);
        };
        holder.addAndMakeVisible (s);
    }

    if (master == nullptr)
    {
        master = std::make_unique<MasterStrip> (viewState);
        master->onScanRequested = scan;
        addAndMakeVisible (*master);
    }

    resized();
}

void MixerView::setRackShown (bool shouldShow)
{
    // Gardé dans la session, sans entrer dans l'historique (ce n'est pas une modification du son)
    edit.state.setProperty ("docartMixerRack", shouldShow ? 1 : 0, nullptr);
    rackWanted = shouldShow;
    rack.setVisible (shouldShow);
    rackButton.setToggleState (shouldShow, juce::dontSendNotification);
    resized();
}

ChannelStrip* MixerView::findStrip (te::AudioTrack& t)
{
    for (auto s : strips)
        if (&s->getTrack() == &t)
            return s;

    return nullptr;
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
    auto header = getLocalBounds().removeFromTop (40);
    g.setColour (Theme::surface2);
    g.fillRect (header);
    g.setColour (Theme::border);
    g.fillRect (header.removeFromBottom (1));

    g.setColour (Theme::gold);
    g.setFont (Theme::font (15.0f, true));
    g.drawText ("CONSOLE", juce::Rectangle<int> (14, 0, 120, 40), juce::Justification::centredLeft, false);
    g.setColour (Theme::textDim);
    g.setFont (Theme::font (12.0f));
    g.drawText (juce::String (inputStrips.size()) + (inputStrips.size() > 1 ? " entrées, "_fr : " entrée, "_fr)
                  + juce::String (strips.size()) + " pistes, Master",
                juce::Rectangle<int> (110, 0, 300, 40), juce::Justification::centredLeft, true);

    // Séparation entre les entrées et les pistes
    if (! inputStrips.isEmpty())
    {
        const int x = viewport.getX() + inputStrips.size() * InputStrip::stripWidth + 3 - viewport.getViewPositionX();
        g.setColour (Theme::border);
        g.fillRect (x, viewport.getY() + 6, 1, viewport.getHeight() - 20);
    }
}

void MixerView::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (40).reduced (10, 7);
    closeButton.setBounds (header.removeFromRight (150));
    header.removeFromRight (8);
    scanButton.setBounds (header.removeFromRight (250));
    header.removeFromRight (8);
    rackButton.setBounds (header.removeFromRight (220));

    r.removeFromTop (6);
    r.removeFromBottom (4);

    if (master != nullptr)
        master->setBounds (r.removeFromRight (MasterStrip::stripWidth).withTrimmedRight (6).withTrimmedBottom (12));

    // Les tranches gardent toujours leur hauteur minimum (fader et vumètre visibles) :
    // sur un petit écran, les réglages de la voie rétrécissent, ou se masquent s'il ne reste plus assez de place
    int stripNeed = 300;

    for (auto s : strips)
        stripNeed = juce::jmax (stripNeed, s->getMinimumHeight());

    const int rackSpace = r.getHeight() - 6 - stripNeed - viewport.getScrollBarThickness();
    const int rackH = juce::jmin ((int) ConsoleRack::rackHeight, rackSpace);
    rack.setVisible (rackWanted && rackH >= 120);

    if (rack.isVisible())
    {
        rack.setBounds (r.removeFromTop (rackH).withTrimmedLeft (4).withTrimmedRight (6));
        r.removeFromTop (6);
    }

    viewport.setBounds (r.withTrimmedLeft (4));

    const int h = juce::jmax (stripNeed, viewport.getHeight() - viewport.getScrollBarThickness());
    int x = 0;

    for (auto s : inputStrips)
    {
        s->setBounds (x, 0, InputStrip::stripWidth, h);
        x += InputStrip::stripWidth;
    }

    if (! inputStrips.isEmpty())
        x += 8;

    for (auto s : strips)
    {
        s->setBounds (x, 0, ChannelStrip::stripWidth, h);
        x += ChannelStrip::stripWidth;
    }

    holder.setSize (juce::jmax (x, 10), h);
    repaint();
}

static bool isStructural (const juce::ValueTree& v)
{
    return v.hasType (te::IDs::TRACK) || v.hasType (te::IDs::FOLDERTRACK) || v.hasType (te::IDs::PLUGIN);
}

void MixerView::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id)
{
    if ((v.hasType (te::IDs::TRACK) || v.hasType (te::IDs::FOLDERTRACK)) && (id == te::IDs::name || id == te::IDs::colour))
        repaint();
}

void MixerView::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    if (isStructural (child))
        triggerAsyncUpdate();
}

void MixerView::valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& child, int)
{
    if (isStructural (child))
        triggerAsyncUpdate();
}

void MixerView::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int)
{
    if (parent.hasType (te::IDs::EDIT) || parent.hasType (te::IDs::FOLDERTRACK))
        triggerAsyncUpdate();
}

//==============================================================================
void MixerView::showPluginScanner (te::Engine& engine, juce::Component* parent)
{
    auto pedal = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                    .getChildFile ("DOC ART STUDIO").getChildFile ("recherche-plugins.txt");
    pedal.getParentDirectory().createDirectory();

    struct Panel  : public juce::Component
    {
        Panel (te::Engine& e, const juce::File& f)
            : list (e.getPluginManager().pluginFormatManager, e.getPluginManager().knownPluginList, f, nullptr, true)
        {
            help.setText ("Tes plugins VST3"
                         #if JUCE_MAC
                          " et Audio Unit (AU)"
                         #endif
                          " : clique sur « Options... » en bas, puis sur la recherche des plugins. La recherche se fait à part : "
                          "un plugin qui plante ne fait pas planter le studio. Ensuite, tes plugins apparaissent dans les cases "
                          "d'effets de la console, rangés par fabricant."_fr, juce::dontSendNotification);
            help.setColour (juce::Label::textColourId, Theme::textDim);
            help.setFont (Theme::font (12.5f));
            help.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (help);
            addAndMakeVisible (list);
            setSize (760, 540);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            help.setBounds (r.removeFromTop (58));
            list.setBounds (r);
        }

        juce::Label help;
        juce::PluginListComponent list;
    };

    showPanelWindow ("Mes plugins (VST3 / AU)", new Panel (engine, pedal), parent);
}
