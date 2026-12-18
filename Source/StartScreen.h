#pragma once

#include "Dialogs.h"

//==============================================================================
/** L'écran d'accueil : créer une session (nom, tempo, tonalité) ou rouvrir une session récente.
    Une nouvelle session est totalement vide ; le modèle « Production vocale » seulement si on le choisit. */
class StartScreen  : public juce::Component
{
public:
    StartScreen()
    {
        auto setupLabel = [this] (juce::Label& l, const juce::String& text)
        {
            l.setText (text, juce::dontSendNotification);
            l.setFont (Theme::captionFont());
            l.setColour (juce::Label::textColourId, Theme::textDim);
            addAndMakeVisible (l);
        };

        setupLabel (nameLabel, "NOM DE LA SESSION");
        setupLabel (tempoLabel, "TEMPO DU BEAT (BPM)");
        setupLabel (keyLabel, "TONALITÉ"_fr);
        setupLabel (templateLabel, "MODÈLE"_fr);

        auto setupEditor = [this] (juce::TextEditor& e)
        {
            e.setFont (Theme::font (16.0f));
            e.setIndents (10, 7);
            e.setColour (juce::TextEditor::backgroundColourId, Theme::bg);
            e.setColour (juce::TextEditor::outlineColourId, Theme::border);
            e.setColour (juce::TextEditor::focusedOutlineColourId, Theme::gold);
            e.setColour (juce::TextEditor::textColourId, Theme::text);
            addAndMakeVisible (e);
        };

        setupEditor (nameEditor);
        setupEditor (tempoEditor);
        tempoEditor.setInputRestrictions (6, "0123456789.,");
        tempoEditor.setText ("98", false);
        nameEditor.onReturnKey = [this] { create(); };
        tempoEditor.onReturnKey = [this] { create(); };

        auto notes = VocalSession::getNoteNames();

        for (int i = 0; i < notes.size(); ++i)
            noteBox.addItem (notes[i], i + 1);

        noteBox.setSelectedId (10, juce::dontSendNotification);   // La
        modeBox.addItem ("mineur", 1);
        modeBox.addItem ("majeur", 2);
        modeBox.setSelectedId (1, juce::dontSendNotification);
        addAndMakeVisible (noteBox);
        addAndMakeVisible (modeBox);

        // Projet vide par défaut : aucune piste créée. Le modèle voix seulement si on le choisit.
        templateBox.addItem ("Projet vide (aucune piste)", emptyTemplateId);
        templateBox.addItem ("Production vocale (9 pistes déjà branchées)"_fr, vocalTemplateId);
        templateBox.setSelectedId (emptyTemplateId, juce::dontSendNotification);
        templateBox.onChange = [this] { repaint(); };
        templateBox.setTooltip ("Projet vide : tu crées toi-même tes pistes. Production vocale : Beat, Lead, Double, Backs, "
                                "Chœurs, Ad-libs, Reverb, Delay et Bus Voix déjà branchés (tout reste modifiable)."_fr);
        addAndMakeVisible (templateBox);

        createButton.setColour (juce::TextButton::buttonColourId, Theme::gold);
        createButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
        createButton.onClick = [this] { create(); };
        addAndMakeVisible (createButton);

        browseButton.onClick = [this] { if (onBrowse) onBrowse(); };
        addAndMakeVisible (browseButton);

        backButton.onClick = [this] { if (onBack) onBack(); };
        addChildComponent (backButton);

        hint.setText ("Tu ne connais pas le tempo ? Laisse 98 : si le nom du fichier du beat contient le tempo "
                      "(ex. « beat 102 bpm.wav »), DOC ART STUDIO le reprend tout seul."_fr,
                      juce::dontSendNotification);
        hint.setFont (Theme::font (12.5f));
        hint.setColour (juce::Label::textColourId, Theme::textFaint);
        hint.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint);

        refresh();
    }

    /** Appelé avec les réglages choisis quand on clique sur « Créer la session ». */
    std::function<void (VocalSession::Settings)> onCreate;
    std::function<void (juce::File)> onOpenRecent;
    std::function<void()> onBrowse;
    std::function<void()> onBack;

    /** Bouton « Retour à la session » quand une session est déjà ouverte. */
    void setBackButtonVisible (bool shouldShow)
    {
        backButton.setVisible (shouldShow);
        resized();
    }

    /** Recharge les sessions récentes et propose un nom libre. */
    void refresh()
    {
        int n = 1;
        auto folder = AppSettings::getProjectsFolder();

        while (folder.getChildFile ("Session " + juce::String (n)).exists())
            ++n;

        nameEditor.setText ("Session " + juce::String (n), false);

        recents.clear();

        for (auto& path : AppSettings::get()->getRecentProjects())
        {
            juce::File f (path);

            if (! f.existsAsFile() || recents.size() >= 7)
                continue;

            auto* b = recents.add (new RecentButton (f));
            b->onClick = [this, f] { if (onOpenRecent) onOpenRecent (f); };
            addAndMakeVisible (b);
        }

        resized();
        repaint();
    }

    /** Le modèle choisi (pour le test automatique) : vrai = Production vocale. */
    bool isVocalTemplateChosen() const      { return templateBox.getSelectedId() == vocalTemplateId; }
    void setVocalTemplateChosen (bool b)    { templateBox.setSelectedId (b ? vocalTemplateId : emptyTemplateId, juce::sendNotificationSync); }

    void grabNameFocus()
    {
        nameEditor.grabKeyboardFocus();
        nameEditor.selectAll();
    }

    //==============================================================================
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bg);

        // Lueur dorée discrète en haut à gauche
        juce::ColourGradient glow (Theme::gold.withAlpha (0.10f), 0.0f, 0.0f,
                                   Theme::bg.withAlpha (0.0f), (float) getWidth() * 0.55f, (float) getHeight() * 0.7f, true);
        g.setGradientFill (glow);
        g.fillRect (getLocalBounds());

        // Titre : "DOC ART" en or, "STUDIO" en blanc
        auto t = titleArea;
        auto line1 = t.removeFromTop (48);
        const auto titleFont = Theme::font (40.0f, true).withExtraKerningFactor (0.04f);
        g.setFont (titleFont);
        g.setColour (Theme::gold);
        g.drawText ("DOC ART", line1, juce::Justification::bottomLeft, false);
        g.setColour (Theme::text);
        g.drawText ("STUDIO", line1.withTrimmedLeft (juce::GlyphArrangement::getStringWidthInt (titleFont, "DOC ART ")),
                    juce::Justification::bottomLeft, false);

        g.setColour (Theme::textDim);
        g.setFont (Theme::font (17.0f));
        g.drawText ("Le studio voix : enregistrer, choisir ses prises, mixer, exporter."_fr,
                    t.removeFromTop (30), juce::Justification::centredLeft, false);

        g.setColour (Theme::goldDim);
        g.setFont (Theme::captionFont());
        g.drawText (VocalSession::getStageCaption(), t.removeFromTop (20), juce::Justification::centredLeft, false);

        // Cartes
        auto drawCard = [&g] (juce::Rectangle<int> r, const juce::String& heading)
        {
            g.setColour (Theme::surface1);
            g.fillRoundedRectangle (r.toFloat(), 10.0f);
            g.setColour (Theme::border);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 1.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (19.0f, true));
            g.drawText (heading, r.reduced (24, 0).withTop (r.getY() + 18).withHeight (28), juce::Justification::centredLeft, false);
        };

        drawCard (newCard, "Nouvelle session");
        drawCard (recentCard, "Sessions récentes"_fr);

        // Les pistes qui seront créées : aucune pour un projet vide
        g.setColour (Theme::textDim);
        g.setFont (Theme::captionFont());

        if (! isVocalTemplateChosen())
        {
            g.drawText ("AUCUNE PISTE CRÉÉE"_fr, chipsTitle, juce::Justification::centredLeft, false);
            g.setColour (Theme::textFaint);
            g.setFont (Theme::font (12.5f));
            g.drawFittedText ("Le projet s'ouvre vide : tu ajoutes, nommes et ranges toi-même tes pistes "
                              "(Projet > Ajouter une piste), ou tu glisses un fichier audio."_fr,
                              chipsArea, juce::Justification::topLeft, 3);
        }
        else
        {
            g.drawText ("PISTES CRÉÉES ET DÉJÀ BRANCHÉES"_fr, chipsTitle, juce::Justification::centredLeft, false);

            using R = VocalSession::Role;
            const std::pair<juce::String, R> chips[] = { { "Beat", R::beat }, { "Lead", R::lead }, { "Double", R::doubleVoice },
                                                         { "Backs", R::backs }, { "Chœurs"_fr, R::choirs }, { "Ad-libs", R::adlibs },
                                                         { "Reverb", R::reverb }, { "Delay", R::delay }, { "Bus Voix", R::bus } };
            auto area = chipsArea;
            int x = area.getX(), y = area.getY();
            g.setFont (Theme::font (13.0f, true));

            for (auto& c : chips)
            {
                const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), c.first) + 26;

                if (x + w > area.getRight())
                {
                    x = area.getX();
                    y += 30;
                }

                juce::Rectangle<float> chip ((float) x, (float) y, (float) w, 24.0f);
                auto colour = VocalSession::getRoleColour (c.second);
                g.setColour (colour.withAlpha (0.16f));
                g.fillRoundedRectangle (chip, 12.0f);
                g.setColour (colour);
                g.fillEllipse (chip.getX() + 9.0f, chip.getCentreY() - 3.5f, 7.0f, 7.0f);
                g.setColour (Theme::text);
                g.drawText (c.first, chip.withTrimmedLeft (20.0f).toNearestInt(), juce::Justification::centredLeft, false);
                x += w + 8;
            }
        }

        if (recents.isEmpty())
        {
            g.setColour (Theme::textFaint);
            g.setFont (Theme::font (14.0f));
            g.drawText ("Aucune session pour l'instant."_fr, recentCard.reduced (24).withTrimmedTop (50).withHeight (30),
                        juce::Justification::centredLeft, false);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (juce::jmax (30, getWidth() / 14), juce::jmax (24, getHeight() / 12));
        titleArea = r.removeFromTop (100);
        r.removeFromTop (22);

        const int gap = 24;
        auto cards = r.withHeight (juce::jmin (r.getHeight(), 470));
        newCard = cards.removeFromLeft ((cards.getWidth() - gap) * 58 / 100);
        cards.removeFromLeft (gap);
        recentCard = cards;

        // Carte "Nouvelle session"
        auto c = newCard.reduced (24).withTrimmedTop (44);
        nameLabel.setBounds (c.removeFromTop (20));
        nameEditor.setBounds (c.removeFromTop (38));
        c.removeFromTop (14);

        auto row = c.removeFromTop (20);
        auto rowW = row.getWidth();
        tempoLabel.setBounds (row.removeFromLeft (rowW * 40 / 100));
        row.removeFromLeft (16);
        keyLabel.setBounds (row);

        row = c.removeFromTop (38);
        tempoEditor.setBounds (row.removeFromLeft (rowW * 40 / 100));
        row.removeFromLeft (16);
        noteBox.setBounds (row.removeFromLeft ((row.getWidth() - 8) / 2));
        row.removeFromLeft (8);
        modeBox.setBounds (row);

        c.removeFromTop (12);
        templateLabel.setBounds (c.removeFromTop (20));
        templateBox.setBounds (c.removeFromTop (34));
        c.removeFromTop (8);
        hint.setBounds (c.removeFromTop (36));
        c.removeFromTop (8);
        chipsTitle = c.removeFromTop (18);
        chipsArea = c.removeFromTop (62);

        auto bottom = c.removeFromBottom (42);
        createButton.setBounds (bottom.removeFromLeft (220));
        bottom.removeFromLeft (10);

        if (backButton.isVisible())
            backButton.setBounds (bottom.removeFromLeft (200));

        // Carte "Sessions récentes"
        auto rc = recentCard.reduced (16).withTrimmedTop (48);
        browseButton.setBounds (rc.removeFromBottom (38).reduced (8, 0));
        rc.removeFromBottom (10);

        for (auto* b : recents)
        {
            if (rc.getHeight() < 44)
            {
                b->setVisible (false);
                continue;
            }

            b->setVisible (true);
            b->setBounds (rc.removeFromTop (44));
            rc.removeFromTop (4);
        }
    }

private:
    //==============================================================================
    /** Une session récente : nom + date de modification. */
    struct RecentButton  : public juce::Button
    {
        explicit RecentButton (const juce::File& f) : juce::Button (f.getFileNameWithoutExtension()), file (f)
        {
            setWantsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (down ? Theme::surface4 : (over ? Theme::surface3 : Theme::surface2));
            g.fillRoundedRectangle (r, 7.0f);

            auto inner = getLocalBounds().reduced (14, 0);
            g.setColour (Theme::gold);
            g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, (float) getHeight() * 0.5f - 9.0f, 3.0f, 18.0f), 1.5f);

            g.setColour (Theme::text);
            g.setFont (Theme::font (14.5f, true));
            g.drawText (getName(), inner.removeFromTop (getHeight() / 2 + 3).withTrimmedTop (4), juce::Justification::bottomLeft, true);

            g.setColour (Theme::textFaint);
            g.setFont (Theme::font (11.5f));
            g.drawText ("Modifiée le "_fr + file.getLastModificationTime().formatted ("%d/%m/%Y %H:%M"),
                        inner, juce::Justification::topLeft, true);
        }

        juce::File file;
    };

    void create()
    {
        VocalSession::Settings s;
        s.name = nameEditor.getText().trim();
        s.bpm = juce::jlimit (40.0, 240.0, tempoEditor.getText().replaceCharacter (',', '.').getDoubleValue());

        if (s.bpm < 40.0 || tempoEditor.getText().trim().isEmpty())
            s.bpm = 98.0;

        s.keyRoot = juce::jmax (0, noteBox.getSelectedId() - 1);
        s.minor = modeBox.getSelectedId() != 2;
        s.vocalTemplate = isVocalTemplateChosen();

        if (s.name.isEmpty())
            s.name = "Session";

        if (onCreate)
            onCreate (s);
    }

    static constexpr int emptyTemplateId = 1, vocalTemplateId = 2;

    juce::Label nameLabel, tempoLabel, keyLabel, templateLabel, hint;
    juce::TextEditor nameEditor, tempoEditor;
    juce::ComboBox noteBox, modeBox, templateBox;
    juce::TextButton createButton { "Créer la session"_fr }, browseButton { "Ouvrir une autre session..." },
                     backButton { "Retour à la session"_fr };
    juce::OwnedArray<RecentButton> recents;

    juce::Rectangle<int> titleArea, newCard, recentCard, chipsTitle, chipsArea;
};
