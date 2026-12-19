// =============================================================================
//  La fenêtre commune de la famille Dynamique (phase 6, suite), sans photo : propre et simple.
//  En-tête : logo DA doré, nom en or, petit bouton rond de contournement, annuler / rétablir, A/B, copie,
//  réglages < >, thème, Afficher (50 à 200 %), aide, épingle. Au milieu : aiguille VU (compresseurs),
//  écran (onde qui arrive en gris, réduction en rouge, courbe de transfert, seuil / plafond déplaçable),
//  vumètres. En bas : les boutons de l'effet, par sections. Tout s'agrandit ensemble (même dessin).
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxRack.h"
#include "Fx/FxCompPro.h"
#include "Fx/FxUi.h"
#include "Presets.h"
#include "PresetLibrary.h"
#include "Dialogs.h"

namespace Fx
{

namespace Rack
{
    juce::StringArray getPresetCategories()
    {
        return { "Vocals", "Drums", "Bass", "Guitars", "Keys", "Mix Bus", "Mastering", "Creative" };
    }
}

namespace
{
    constexpr float startAngle = juce::MathConstants<float>::pi * 1.2f;
    constexpr float endAngle = juce::MathConstants<float>::pi * 2.8f;
    constexpr int historySize = 600;    // 6 secondes de trames de 10 ms

    struct ThemeSource
    {
        virtual ~ThemeSource() = default;
        virtual const CompPro::ThemeColours& theme() const = 0;
    };

    void gesture (ParamHandle& p, float v)
    {
        p.beginGesture();
        p.set (v);
        p.endGesture();
    }

    juce::Path makeUndoPath (bool redo)
    {
        juce::Path p;
        p.startNewSubPath (18.0f, 16.0f);
        p.cubicTo (18.0f, 8.0f, 10.0f, 5.0f, 5.0f, 9.0f);
        p.startNewSubPath (5.0f, 4.0f);
        p.lineTo (5.0f, 9.5f);
        p.lineTo (10.5f, 9.5f);
        auto s = Icons::stroked (p, 2.0f);

        if (redo)
            s.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, 11.5f, 10.0f));

        return s;
    }

    juce::Path makeArrowPath (bool left)
    {
        juce::Path p;
        p.startNewSubPath (left ? 13.0f : 7.0f, 4.0f);
        p.lineTo (left ? 7.0f : 13.0f, 10.0f);
        p.lineTo (left ? 13.0f : 7.0f, 16.0f);
        return Icons::stroked (p, 2.2f);
    }

    juce::Path makePinPath()
    {
        juce::Path p;
        p.addRoundedRectangle (6.0f, 2.0f, 8.0f, 9.0f, 1.5f);
        p.addRectangle (3.0f, 11.0f, 14.0f, 2.0f);
        p.addRectangle (9.2f, 13.0f, 1.6f, 6.0f);
        return p;
    }

    //==============================================================================
    /** Les éléments de réglage : savent dire la largeur dont leur texte a besoin (test : aucun texte coupé). */
    class Control  : public juce::Component,
                     public juce::SettableTooltipClient,
                     public Refreshable
    {
    public:
        virtual int neededWidth() const = 0;
    };

    int textWidth (const juce::Font& f, const juce::String& s)    { return juce::GlyphArrangement::getStringWidthInt (f, s); }

    //==============================================================================
    /** Un bouton rotatif : glisser (Maj : fin), molette, double-clic = défaut, clic droit = menu. */
    class RackKnob  : public Control
    {
    public:
        RackKnob (ParamHandle& p, const ThemeSource& t) : param (p), themeSource (t)
        {
            setTooltip (param.getSpec().name + " : glisser ou molette, Maj = fin, double-clic = valeur par défaut"_fr);
        }

        void refresh() override
        {
            if (param.get() != shown)
            {
                shown = param.get();
                repaint();
            }
        }

        static juce::Font labelFont()       { return Theme::font (11.5f, true); }
        static juce::Font valueFont()       { return Theme::font (11.0f); }

        int neededWidth() const override
        {
            return juce::jmax (textWidth (labelFont(), param.getSpec().label), textWidth (valueFont(), longestValue())) + 4
                     + (isCompact() ? getHeight() + 4 : 0);
        }

        juce::String longestValue() const
        {
            auto& s = param.getSpec();
            juce::String best;

            for (auto v : { s.min, s.max, s.def, (s.min + s.max) * 0.5f })
                if (s.toText (v).length() > best.length())
                    best = s.toText (v);

            return best;
        }

        /** Petit format (le pied de la fenêtre : Entrée, Sortie) : le bouton à gauche, le nom et la valeur à droite. */
        bool isCompact() const      { return getHeight() < 50; }

        void paint (juce::Graphics& g) override
        {
            auto& t = themeSource.theme();
            auto& spec = param.getSpec();
            auto b = getLocalBounds().toFloat();
            juce::Rectangle<float> valueArea, labelArea;

            if (isCompact())
            {
                auto text = b.withTrimmedLeft (b.getHeight() + 4.0f);
                b = b.withWidth (b.getHeight());
                labelArea = text.removeFromTop (text.getHeight() * 0.5f);
                valueArea = text;
            }
            else
            {
                valueArea = b.removeFromBottom (14.0f);
                labelArea = b.removeFromTop (15.0f);
            }

            const auto just = isCompact() ? juce::Justification::centredLeft : juce::Justification::centred;
            g.setFont (labelFont());
            g.setColour (Theme::text);
            g.drawText (spec.label, labelArea, just, false);

            g.setFont (valueFont());
            g.setColour (isMouseOverOrDragging() ? t.accent.brighter (0.3f) : Theme::textDim);
            g.drawText (param.getText(), valueArea, just, false);

            const float size = juce::jmin (b.getWidth(), b.getHeight()) - 2.0f;
            auto knob = juce::Rectangle<float> (size, size).withCentre (b.getCentre());
            const float radius = size * 0.5f, cx = knob.getCentreX(), cy = knob.getCentreY();
            const float norm = spec.getRange().convertTo0to1 (juce::jlimit (spec.min, spec.max, shown));
            const float angle = startAngle + norm * (endAngle - startAngle);
            const float from = spec.isBipolar() ? startAngle + spec.getRange().convertTo0to1 (0.0f) * (endAngle - startAngle) : startAngle;

            juce::Path track;
            track.addCentredArc (cx, cy, radius - 3.0f, radius - 3.0f, 0.0f, startAngle, endAngle, true);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.strokePath (track, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            juce::Path arc;
            arc.addCentredArc (cx, cy, radius - 3.0f, radius - 3.0f, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle) + 0.001f, true);
            g.setColour (t.accent);
            g.strokePath (arc, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float body = radius - 8.0f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2d2e33), cx, cy - body, juce::Colour (0xff0d0d0f), cx, cy + body, false));
            g.fillEllipse (cx - body, cy - body, body * 2.0f, body * 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawEllipse (cx - body, cy - body, body * 2.0f, body * 2.0f, 1.0f);
            const auto dot = juce::Point<float> (cx, cy).getPointOnCircumference (body * 0.78f, angle);
            g.setColour (Theme::text);
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (dot));
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addItem ("Valeur par défaut ("_fr + param.getSpec().toText (param.getSpec().def) + ")", [this] { gesture (param, param.getSpec().def); });
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
                return;
            }

            dragStart = param.getSpec().getRange().convertTo0to1 (param.get());
            dragOrigin = e.position;
            param.beginGesture();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                return;

            const float delta = ((dragOrigin.y - e.position.y) + (e.position.x - dragOrigin.x)) / (e.mods.isShiftDown() ? 900.0f : 220.0f);
            param.set (param.getSpec().getRange().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, dragStart + delta)));
            refresh();
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu())
                param.endGesture();
        }

        void mouseDoubleClick (const juce::MouseEvent&) override   { gesture (param, param.getSpec().def); }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const auto range = param.getSpec().getRange();
            const float step = (w.deltaY + w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
            gesture (param, range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (param.get()) + step)));
        }

    private:
        ParamHandle& param;
        const ThemeSource& themeSource;
        float shown = -1.0e9f, dragStart = 0.0f;
        juce::Point<float> dragOrigin;
    };

    //==============================================================================
    /** Un choix : des cases côte à côte (clic = choisir, molette = suivante), l'étiquette au-dessus. */
    class ChoiceRow  : public Control
    {
    public:
        ChoiceRow (ParamHandle& p, const ThemeSource& t) : param (p), themeSource (t)
        {
            setTooltip (param.getSpec().name + " : clic sur un choix, molette = suivant"_fr);
        }

        static juce::Font labelFont()       { return Theme::font (11.5f, true); }
        static juce::Font itemFont()        { return Theme::font (11.0f, true); }

        int neededWidth() const override
        {
            auto& choices = param.getSpec().choices;
            int sum = 0;

            for (auto& c : choices)
                sum += textWidth (itemFont(), c) + 12;

            return juce::jmax (textWidth (labelFont(), param.getSpec().label) + 4, sum);
        }

        void refresh() override
        {
            const int v = juce::roundToInt (param.get());

            if (v != shown)
            {
                shown = v;
                repaint();
            }
        }

        juce::Rectangle<float> itemArea (int index) const
        {
            auto b = getLocalBounds().toFloat();
            b.removeFromTop (17.0f);
            auto row = b.withSizeKeepingCentre (b.getWidth(), juce::jmin (26.0f, b.getHeight()));
            auto& choices = param.getSpec().choices;
            float total = 0.0f;

            for (auto& c : choices)
                total += (float) textWidth (itemFont(), c) + 12.0f;

            const float scale = total > 0.0f ? row.getWidth() / total : 1.0f;
            float x = row.getX();

            for (int i = 0; i < choices.size(); ++i)
            {
                const float w = ((float) textWidth (itemFont(), choices[i]) + 12.0f) * scale;

                if (i == index)
                    return { x, row.getY(), w, row.getHeight() };

                x += w;
            }

            return {};
        }

        void paint (juce::Graphics& g) override
        {
            auto& t = themeSource.theme();
            auto& choices = param.getSpec().choices;
            g.setFont (labelFont());
            g.setColour (Theme::text);
            g.drawText (param.getSpec().label, getLocalBounds().removeFromTop (15), juce::Justification::centred, false);

            for (int i = 0; i < choices.size(); ++i)
            {
                auto r = itemArea (i).reduced (1.0f, 0.0f);
                const bool on = i == shown;
                g.setColour (on ? t.accent.withAlpha (0.85f) : juce::Colour (0xff26272b));
                g.fillRoundedRectangle (r, 4.0f);
                g.setColour (juce::Colours::black.withAlpha (0.5f));
                g.drawRoundedRectangle (r, 4.0f, 1.0f);
                g.setColour (on ? juce::Colours::black : Theme::textDim);
                g.setFont (itemFont());
                g.drawText (choices[i], r, juce::Justification::centred, false);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            for (int i = 0; i < param.getSpec().choices.size(); ++i)
                if (itemArea (i).contains (e.position))
                    gesture (param, (float) i);

            refresh();
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            const int n = param.getSpec().choices.size();
            const int step = (w.deltaY + w.deltaX) > 0.0f ? 1 : -1;
            gesture (param, (float) juce::jlimit (0, n - 1, juce::roundToInt (param.get()) + step));
            refresh();
        }

    private:
        ParamHandle& param;
        const ThemeSource& themeSource;
        int shown = -1;
    };

    //==============================================================================
    /** Un interrupteur (oui / non) : petit rond allumé ou éteint, l'étiquette à côté. */
    class ToggleChip  : public Control
    {
    public:
        ToggleChip (ParamHandle& p, const ThemeSource& t) : param (p), themeSource (t)
        {
            setTooltip (param.getSpec().name + " : clic = allumer / éteindre"_fr);
        }

        static juce::Font labelFont()       { return Theme::font (11.5f, true); }
        int neededWidth() const override    { return textWidth (labelFont(), param.getSpec().label) + 26; }

        void refresh() override
        {
            const bool on = param.get() > 0.5f;

            if (on != shown)
            {
                shown = on;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto& t = themeSource.theme();
            auto b = getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), 22.0f);
            auto dot = b.removeFromLeft (20.0f).withSizeKeepingCentre (14.0f, 14.0f);
            g.setColour (shown ? t.accent : juce::Colour (0xff2a2b30));
            g.fillEllipse (dot);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawEllipse (dot, 1.0f);

            if (shown)
            {
                g.setColour (t.accent.withAlpha (0.25f));
                g.drawEllipse (dot.expanded (3.0f), 2.0f);
            }

            g.setFont (labelFont());
            g.setColour (shown ? Theme::text : Theme::textDim);
            g.drawText (param.getSpec().label, b.withTrimmedLeft (4.0f), juce::Justification::centredLeft, false);
        }

        void mouseDown (const juce::MouseEvent&) override
        {
            gesture (param, param.get() > 0.5f ? 0.0f : 1.0f);
            refresh();
        }

    private:
        ParamHandle& param;
        const ThemeSource& themeSource;
        bool shown = false;
    };

    //==============================================================================
    /** Un bouton de l'en-tête : texte ou icône, allumé ou non. */
    class HeaderButton  : public juce::Component,
                          public juce::SettableTooltipClient
    {
    public:
        HeaderButton (const ThemeSource& t, juce::String s) : themeSource (t), text (std::move (s)) {}

        std::function<void()> onClick;
        std::function<bool()> isOn;
        juce::Path icon;
        bool round = false;     // le petit bouton rond de contournement

        void setText (const juce::String& s)    { if (s != text) { text = s; repaint(); } }
        const juce::String& getText() const     { return text; }
        static juce::Font font()                { return Theme::font (12.5f, true); }

        void paint (juce::Graphics& g) override
        {
            auto& t = themeSource.theme();
            const bool on = isOn != nullptr && isOn();
            auto b = getLocalBounds().toFloat();

            if (round)
            {
                // Allumé = l'effet travaille ; éteint (gris) = contourné
                auto c = b.withSizeKeepingCentre (20.0f, 20.0f);
                g.setColour (on ? t.accent : juce::Colour (0xff2a2b30));
                g.fillEllipse (c);
                g.setColour (on ? juce::Colours::black.withAlpha (0.75f) : Theme::textDim);
                juce::Path power;
                power.addCentredArc (c.getCentreX(), c.getCentreY(), 5.0f, 5.0f, 0.0f, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
                power.startNewSubPath (c.getCentreX(), c.getCentreY() - 7.0f);
                power.lineTo (c.getCentreX(), c.getCentreY() - 1.5f);
                g.strokePath (power, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }

            if (isMouseOver())
            {
                g.setColour (juce::Colours::white.withAlpha (0.07f));
                g.fillRoundedRectangle (b, 4.0f);
            }

            const auto colour = on ? t.accent : (isEnabled() ? Theme::text : Theme::textFaint);
            g.setColour (colour);

            if (! icon.isEmpty())
            {
                g.fillPath (icon, icon.getTransformToScaleToFit (b.reduced (b.getHeight() * 0.27f), true));
                return;
            }

            g.setFont (font());
            g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (isEnabled() && getLocalBounds().contains (e.getPosition()) && onClick)
                onClick();
        }

        void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
        void mouseExit (const juce::MouseEvent&) override   { repaint(); }

    private:
        const ThemeSource& themeSource;
        juce::String text;
    };

    //==============================================================================
    /** La fenêtre commune. */
    class RackEditor  : public juce::Component,
                        public ThemeSource,
                        private juce::Timer
    {
    public:
        struct Group
        {
            juce::String title;
            std::vector<Control*> controls;
        };

        RackEditor (EditorHost& h, Rack::Info i) : host (h), info (std::move (i)), plugin (dynamic_cast<NativePlugin*> (&h))
        {
            setWantsKeyboardFocus (true);
            auto& d = host.getDescriptor();

            // Les réglages de l'effet, par sections (le thème est dans l'en-tête)
            for (auto& section : d.sections)
            {
                Group group { section.title, {} };

                for (auto& id : section.ids)
                    if (auto* p = host.getParam (id))
                    {
                        Control* c = nullptr;
                        auto& spec = p->getSpec();

                        if (spec.isChoice() && spec.choices.size() == 2 && spec.choices[0] == "Non")
                            c = make<ToggleChip> (*p, *this);
                        else if (spec.isChoice())
                            c = make<ChoiceRow> (*p, *this);
                        else
                            c = make<RackKnob> (*p, *this);

                        c->setName (id);
                        group.controls.push_back (c);
                    }

                if (! group.controls.empty())
                    groups.push_back (group);
            }

            bypassButton = makeButton ({}, [this] { host.setBypassed (! host.isBypassed()); }, [this] { return ! host.isBypassed(); });
            bypassButton->round = true;
            bypassButton->setName ("Contourner");
            bypassButton->setTooltip ("Allumé : l'effet travaille. Clic (ou touche B) : contourné, le son passe sans traitement."_fr);
            undoButton = makeButton ({}, [this] { if (plugin != nullptr) plugin->edit.getUndoManager().undo(); });
            undoButton->icon = makeUndoPath (false);
            undoButton->setTooltip ("Annuler (Cmd+Z)");
            redoButton = makeButton ({}, [this] { if (plugin != nullptr) plugin->edit.getUndoManager().redo(); });
            redoButton->icon = makeUndoPath (true);
            redoButton->setTooltip ("Rétablir (Cmd+Maj+Z)"_fr);
            abButton = makeButton ("A / b", [this] { switchAB(); });
            abButton->setTooltip ("Deux réglages à comparer : A ou B (touche A)"_fr);
            copyButton = makeButton ("Copier", [this] { copyAB(); });
            copyButton->setTooltip ("Copier le réglage en cours dans l'autre (A vers B, ou B vers A)"_fr);
            prevButton = makeButton ({}, [this] { stepPreset (-1); });
            prevButton->icon = makeArrowPath (true);
            prevButton->setTooltip ("Réglage précédent (flèche gauche)"_fr);
            nextButton = makeButton ({}, [this] { stepPreset (1); });
            nextButton->icon = makeArrowPath (false);
            nextButton->setTooltip ("Réglage suivant (flèche droite)"_fr);
            presetButton = makeButton ({}, [this] { showPresetMenu(); });
            presetButton->setTooltip ("Réglages d'usine par catégorie, et les miens (enregistrer, charger)"_fr);
            themeButton = makeButton ({}, [this] { showThemeMenu(); });
            themeButton->setTooltip ("Couleur (touches 1 à 9 et 0)"_fr);
            zoomButton = makeButton ({}, [this] { showZoomMenu(); });
            zoomButton->setTooltip ("Afficher : taille de la fenêtre, 50 à 200 % (touches + et -). On peut aussi tirer le coin."_fr);
            helpButton = makeButton ("Aide", [this] { showHelp(); });
            helpButton->setTooltip ("Les gestes et les raccourcis (touche H)");
            pinButton = makeButton ({}, [this] { setPinned (! isPinned()); }, [this] { return isPinned(); });
            pinButton->icon = makePinPath();
            pinButton->setTooltip ("Épingler : la fenêtre reste devant le projet (touche P)"_fr);

            if (auto* in = host.getParam ("in"))
                (inputKnob = make<RackKnob> (*in, *this))->setName ("in");

            if (auto* out = host.getParam ("out"))
                (outputKnob = make<RackKnob> (*out, *this))->setName ("out");

            historyIn.assign (historySize, -120.0f);
            historyOut.assign (historySize, -120.0f);
            historyGr.assign (historySize, 0.0f);

            setSize (info.width, info.height);
            refreshAll();
            startTimerHz (30);
        }

        ~RackEditor() override      { stopTimer(); }

        //==============================================================================
        const CompPro::ThemeColours& theme() const override     { return CompPro::getTheme (juce::roundToInt (value ("theme"))); }

        float value (const juce::String& id) const
        {
            auto* p = host.getParam (id);
            return p != nullptr ? p->get() : 0.0f;
        }

        void setParam (const juce::String& id, float v)
        {
            if (auto* p = host.getParam (id))
                gesture (*p, v);
        }

        //==============================================================================
        // A / B, réglages, thème, taille, épingle
        juce::String currentSlot() const
        {
            return plugin != nullptr && plugin->getWindowProperty ("abSlot").toString() == "B" ? "B" : "A";
        }

        void switchAB()
        {
            if (plugin == nullptr)
                return;

            const juce::String from = currentSlot(), to = from == "A" ? "B" : "A";
            const auto now = plugin->captureState();
            const auto other = plugin->getWindowProperty ("ab" + to).toString();
            plugin->setWindowProperty ("ab" + from, now);
            plugin->setWindowProperty ("abSlot", to);

            if (other.isNotEmpty())
                plugin->restoreState (other, host.getDescriptor().name + " : réglage "_fr + to);
            else
                plugin->setWindowProperty ("ab" + to, now);

            refreshAll();
        }

        void copyAB()
        {
            if (plugin == nullptr)
                return;

            const auto other = currentSlot() == "A" ? "B" : "A";
            plugin->setWindowProperty ("ab" + juce::String (other), plugin->captureState());
            flash = "Copié dans "_fr + juce::String (other);
            flashTicks = 45;
            refreshAll();
        }

        juce::String presetName() const
        {
            return plugin != nullptr ? plugin->getWindowProperty ("preset").toString() : juce::String();
        }

        void applyFactory (int index)
        {
            auto& presets = host.getDescriptor().presets;

            if (plugin == nullptr || ! juce::isPositiveAndBelow (index, (int) presets.size()))
                return;

            plugin->applyFactoryPreset (index);
            plugin->setWindowProperty ("preset", presets[(size_t) index].name);
            refreshAll();
        }

        void stepPreset (int delta)
        {
            auto& presets = host.getDescriptor().presets;
            int index = -1;

            for (size_t i = 0; i < presets.size(); ++i)
                if (presets[i].name == presetName())
                    index = (int) i;

            const int n = (int) presets.size();

            if (n > 0)
                applyFactory (index < 0 ? (delta > 0 ? 0 : n - 1) : (index + delta + n) % n);
        }

        void showPresetMenu()
        {
            juce::PopupMenu m;
            auto& presets = host.getDescriptor().presets;

            for (auto& category : Rack::getPresetCategories())
            {
                juce::PopupMenu sub;

                for (size_t i = 0; i < presets.size(); ++i)
                    if (presets[i].category == category)
                        sub.addItem (presets[i].name, true, presets[i].name == presetName(), [this, i] { applyFactory ((int) i); });

                if (sub.getNumItems() > 0)
                    m.addSubMenu (category, sub);
            }

            if (plugin != nullptr)
            {
                m.addSeparator();
                m.addSectionHeader ("Mes réglages"_fr);
                const auto mine = Presets::getNames (Presets::getKey (*plugin));

                for (auto& name : mine)
                    m.addItem (name, [this, name]
                    {
                        if (Presets::load (*plugin, name))
                        {
                            plugin->setWindowProperty ("preset", name);
                            refreshAll();
                        }
                    });

                if (mine.isEmpty())
                    m.addItem ("(aucun pour l'instant)", false, false, [] {});

                m.addItem ("Enregistrer mes réglages..."_fr, [this] { askSaveName(); });
            }

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton));
        }

        void askSaveName()
        {
            juce::Component::SafePointer<RackEditor> sp (this);
            askForText ("Enregistrer mes réglages"_fr, "Nom du réglage (tu le retrouveras dans toutes tes sessions) :"_fr,
                        presetName().isNotEmpty() ? presetName() : "Mon " + host.getDescriptor().name, "Enregistrer",
                        [sp] (juce::String name)
            {
                name = name.trim();

                if (sp == nullptr || sp->plugin == nullptr || name.isEmpty())
                    return;

                // Un réglage à moi ne s'écrase jamais sans confirmation (l'ancien reste dans les versions)
                PresetLibrary::confirmReplace (PresetLibrary::presetExists (*sp->plugin, name), name, [sp, name]
                {
                    if (sp != nullptr && PresetLibrary::savePreset (*sp->plugin, name, {}))
                    {
                        sp->plugin->setWindowProperty ("preset", name);
                        sp->refreshAll();
                    }
                });
            });
        }

        void showThemeMenu()
        {
            juce::PopupMenu m;

            for (int i = 0; i < CompPro::getNumThemes(); ++i)
                m.addItem (CompPro::getTheme (i).name, true,
                           juce::roundToInt (value ("theme")) == i, [this, i] { setParam ("theme", (float) i); });

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (themeButton));
        }

        double getScale() const
        {
            return getTransform().getScaleFactor() > 0.0f ? (double) getTransform().getScaleFactor() : 1.0;
        }

        void setScale (double s)
        {
            s = juce::jlimit (0.5, 2.0, s);
            const int w = juce::roundToInt (getWidth() * s), h = juce::roundToInt (getHeight() * s);

            if (auto* window = findParentComponentOfClass<juce::ResizableWindow>())
                window->setContentComponentSize (w, h);
            else if (auto* parent = getParentComponent())
                parent->setSize (w, h);
            else
                setTransform (juce::AffineTransform::scale ((float) s));

            if (plugin != nullptr && getParentComponent() == nullptr)
                plugin->setWindowProperty ("scale", s);

            refreshAll();
        }

        void showZoomMenu()
        {
            juce::PopupMenu m;
            m.addSectionHeader ("Afficher");

            for (int pc : { 50, 75, 100, 125, 150, 200 })
                m.addItem (juce::String (pc) + " %", true, std::abs (getScale() * 100.0 - pc) < 1.0, [this, pc] { setScale (pc / 100.0); });

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (zoomButton));
        }

        void stepZoom (int delta)
        {
            const double steps[] = { 0.5, 0.75, 1.0, 1.25, 1.5, 2.0 };
            int index = 2;

            for (int i = 0; i < 6; ++i)
                if (std::abs (steps[i] - getScale()) < std::abs (steps[index] - getScale()))
                    index = i;

            setScale (steps[juce::jlimit (0, 5, index + delta)]);
        }

        bool isPinned() const
        {
            return plugin == nullptr || plugin->getWindowProperty ("pinned").isVoid() || (bool) plugin->getWindowProperty ("pinned");
        }

        void setPinned (bool pinned)
        {
            if (plugin != nullptr)
                plugin->setWindowProperty ("pinned", pinned);

            applyPin();
            refreshAll();
        }

        void applyPin()
        {
            // Seulement une fois la fenêtre à l'écran (changer « au-dessus » pendant l'ouverture la recrée sans sa taille)
            if (auto* top = getTopLevelComponent(); top != nullptr && top != this && top->isOnDesktop())
                top->setAlwaysOnTop (isPinned());
        }

        void showHelp()
        {
            juce::String text = info.help;

            if (text.isNotEmpty())
                text << "\n\n";

            text << "Boutons : glisser ou molette (Maj = fin), double-clic = valeur par défaut, clic droit = menu. "
                    "Écran : glisser la ligne pointillée (seuil ou plafond). Aiguille : clic = réduction ou sortie.\n\n"
                    "Raccourcis (fenêtre active) : 1 à 9 et 0 = couleur ; flèches gauche / droite = réglage précédent / suivant ; "
                    "A = A/B ; B = contourner ; P = épingler ; + et - = taille ; H = cette aide ; Cmd+Z / Cmd+Maj+Z = annuler / rétablir. "
                    "Le coin de la fenêtre s'agrandit à la souris, la taille est gardée."_fr;

            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, host.getDescriptor().name + " : aide", text, "OK", this);
        }

        //==============================================================================
        bool keyPressed (const juce::KeyPress& key) override
        {
            const auto c = key.getTextCharacter();
            const auto mods = key.getModifiers();

            if (mods.isCommandDown() && key.getKeyCode() == 'Z' && plugin != nullptr)
            {
                if (mods.isShiftDown())
                    plugin->edit.getUndoManager().redo();
                else
                    plugin->edit.getUndoManager().undo();

                refreshAll();
                return true;
            }

            if (mods.isCommandDown() || mods.isAltDown())
                return false;

            if (c >= '0' && c <= '9')
            {
                setParam ("theme", (float) (c == '0' ? 9 : c - '1'));
                refreshAll();
                return true;
            }

            if (key.isKeyCode (juce::KeyPress::leftKey))   { stepPreset (-1); return true; }
            if (key.isKeyCode (juce::KeyPress::rightKey))  { stepPreset (1); return true; }

            switch (juce::CharacterFunctions::toLowerCase (c))
            {
                case 'a':   switchAB(); return true;
                case 'b':   host.setBypassed (! host.isBypassed()); refreshAll(); return true;
                case 'p':   setPinned (! isPinned()); return true;
                case 'h':   showHelp(); return true;
                case '+':   case '=':   stepZoom (1); return true;
                case '-':   stepZoom (-1); return true;
                default:    break;
            }

            return false;
        }

        //==============================================================================
        // L'écran : glisser la ligne (seuil ou plafond), molette sur l'écran = la même chose, plus fin
        void mouseDown (const juce::MouseEvent& e) override
        {
            grabKeyboardFocus();

            if (vuArea.contains (e.getPosition()))
            {
                vuShowsOutput = ! vuShowsOutput;

                if (plugin != nullptr)
                    plugin->setWindowProperty ("vuOutput", vuShowsOutput);

                repaint();
                return;
            }

            if (info.lineId.isNotEmpty() && scale.contains (e.getPosition()) && std::abs ((float) e.y - lineY()) < 10.0f)
                if (auto* p = host.getParam (info.lineId))
                {
                    draggingLine = true;
                    p->beginGesture();
                }
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! draggingLine)
                return;

            if (auto* p = host.getParam (info.lineId))
            {
                const float db = -juce::jlimit (0.0f, 1.0f, (float) (e.y - scale.getY()) / (float) scale.getHeight()) * displayRange;
                p->set (juce::jlimit (p->getSpec().min, p->getSpec().max, db));
                repaint();
            }
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (draggingLine)
                if (auto* p = host.getParam (info.lineId))
                    p->endGesture();

            draggingLine = false;
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const bool over = info.lineId.isNotEmpty() && scale.contains (e.getPosition()) && std::abs ((float) e.y - lineY()) < 10.0f;
            setMouseCursor (over ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (info.lineId.isNotEmpty() && scale.contains (e.getPosition()))
                if (auto* p = host.getParam (info.lineId))
                    gesture (*p, juce::jlimit (p->getSpec().min, p->getSpec().max, p->get() + (w.deltaY + w.deltaX) * 4.0f));
        }

        //==============================================================================
        void resized() override
        {
            auto r = getLocalBounds();
            header = r.removeFromTop (54);
            footer = r.removeFromBottom (40);

            const int rows = numControlRows();
            controlsArea = r.removeFromBottom (rows > 1 ? 232 : 150);
            body = r.reduced (10, 6);

            // En-tête
            {
                auto h = header.reduced (8, 10);
                logoArea = h.removeFromLeft (238);
                bypassButton->setBounds (h.removeFromLeft (32));
                h.removeFromLeft (6);
                pinButton->setBounds (h.removeFromRight (32));
                helpButton->setBounds (h.removeFromRight (52));
                zoomButton->setBounds (h.removeFromRight (62));
                themeButton->setBounds (h.removeFromRight (34));
                h.removeFromRight (4);
                undoButton->setBounds (h.removeFromLeft (32));
                redoButton->setBounds (h.removeFromLeft (32));
                h.removeFromLeft (8);
                abButton->setBounds (h.removeFromLeft (52));
                copyButton->setBounds (h.removeFromLeft (64));
                h.removeFromLeft (6);
                prevButton->setBounds (h.removeFromLeft (28));
                nextButton->setBounds (h.removeFromRight (28));
                presetButton->setBounds (h);
            }

            // Le milieu : aiguille (compresseurs), écran, vumètres
            {
                auto b = body;
                meterArea = b.removeFromRight (92);
                b.removeFromRight (8);

                if (info.kind == Rack::Kind::compressor)
                {
                    vuArea = b.removeFromLeft (juce::jmin (250, b.getWidth() / 3));
                    b.removeFromLeft (8);
                }
                else
                {
                    vuArea = {};
                }

                screen = b;
                scale = screen.reduced (0, 12).withTrimmedRight (34);
                curveArea = info.transfer ? scale.withWidth (juce::jmin (scale.getHeight(), scale.getWidth() / 3)) : juce::Rectangle<int>();
            }

            // Les réglages, par sections, sur une ou deux lignes
            layoutControls();

            // Le pied : Entrée / Sortie
            {
                auto f = footer.reduced (10, 2);

                if (outputKnob != nullptr)  outputKnob->setBounds (f.removeFromRight (112));
                f.removeFromRight (8);
                if (inputKnob != nullptr)   inputKnob->setBounds (f.removeFromRight (112));
                f.removeFromRight (8);

                statusArea = f;
            }
        }

        int numControls() const
        {
            int n = 0;

            for (auto& g : groups)
                n += (int) g.controls.size();

            return n;
        }

        /** Deux lignes de réglages quand une seule ne tient pas : trop de réglages, trop de sections, ou des
            textes trop larges pour la largeur de la fenêtre (aucun texte coupé). */
        int numControlRows() const
        {
            if (numControls() > 8 || groups.size() > 4)
                return 2;

            int needed = 10 * juce::jmax (0, (int) groups.size() - 1);

            for (auto& g : groups)
                needed += groupWeight (g);

            return needed > info.width - 20 ? 2 : 1;
        }

        void layoutControls()
        {
            sectionAreas.clear();
            auto area = controlsArea.reduced (10, 4);
            const int rows = numControlRows();

            // Répartit les sections en lignes, équilibrées par nombre de réglages
            std::vector<std::vector<size_t>> lines ((size_t) rows);

            if (rows == 1)
            {
                for (size_t i = 0; i < groups.size(); ++i)
                    lines[0].push_back (i);
            }
            else
            {
                const int half = (numControls() + 1) / 2;
                int count = 0;

                for (size_t i = 0; i < groups.size(); ++i)
                {
                    const bool second = count >= half || (count > 0 && count + (int) groups[i].controls.size() > half + 1 && lines[1].empty() && i + 1 == groups.size());
                    lines[second ? 1 : 0].push_back (i);
                    count += (int) groups[i].controls.size();
                }

                if (lines[1].empty() && lines[0].size() > 1)
                {
                    lines[1].push_back (lines[0].back());
                    lines[0].pop_back();
                }
            }

            const int rowH = area.getHeight() / rows;

            for (int row = 0; row < rows; ++row)
            {
                auto line = area.removeFromTop (rowH);

                if (rows > 1)
                    line = row == 0 ? line.withTrimmedBottom (4) : line.withTrimmedTop (4);   // un espace entre les deux lignes
                int weight = 0;

                for (auto gi : lines[(size_t) row])
                    weight += groupWeight (groups[gi]);

                const int gap = 10;
                const int usable = line.getWidth() - gap * juce::jmax (0, (int) lines[(size_t) row].size() - 1);

                for (auto gi : lines[(size_t) row])
                {
                    auto& g = groups[gi];
                    const int w = weight > 0 ? usable * groupWeight (g) / weight : usable;
                    auto box = line.removeFromLeft (w);
                    line.removeFromLeft (gap);
                    sectionAreas.push_back ({ g.title, box });

                    auto inner = box.reduced (6, 0);
                    inner.removeFromTop (18);   // le titre de la section

                    int gw = 0;

                    for (auto* c : g.controls)
                        gw += controlWeight (*c);

                    const int innerWidth = inner.getWidth();    // la part de chacun, prise sur toute la section

                    for (auto* c : g.controls)
                    {
                        const int cw = gw > 0 ? innerWidth * controlWeight (*c) / gw : innerWidth;
                        auto cell = inner.removeFromLeft (cw);

                        if (dynamic_cast<RackKnob*> (c) != nullptr)
                        {
                            const int knobSize = juce::jmin (cell.getWidth() - 6, cell.getHeight() - 32, 78);
                            c->setBounds (cell.withSizeKeepingCentre (juce::jmax (knobSize, c->neededWidth()), knobSize + 32));
                        }
                        else if (dynamic_cast<ChoiceRow*> (c) != nullptr)
                        {
                            c->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, juce::jmin (cell.getHeight(), 48)));
                        }
                        else
                        {
                            c->setBounds (cell.withSizeKeepingCentre (cell.getWidth() - 4, 26));
                        }
                    }
                }
            }
        }

        static int controlWeight (Control& c)
        {
            if (auto* choice = dynamic_cast<ChoiceRow*> (&c))
                return juce::jmax (100, choice->neededWidth() + 8);

            return juce::jmax (92, c.neededWidth() + 10);
        }

        static int groupWeight (const Group& g)
        {
            int w = 0;

            for (auto* c : g.controls)
                w += controlWeight (*c);

            return w + 12;
        }

        //==============================================================================
        float yFor (float db) const     { return (float) scale.getY() + juce::jlimit (0.0f, 1.0f, -db / displayRange) * (float) scale.getHeight(); }
        float lineY() const             { return info.lineId.isNotEmpty() ? yFor (value (info.lineId)) : -100.0f; }

        void paint (juce::Graphics& g) override
        {
            auto& t = theme();
            g.fillAll (t.background);
            paintHeader (g, t);

            if (info.kind == Rack::Kind::compressor)
                paintVu (g, t);

            if (info.kind == Rack::Kind::soothe)
                paintSoothe (g, t);
            else
                paintScreen (g, t);

            paintMeters (g, t);

            // Les sections
            for (auto& s : sectionAreas)
            {
                g.setColour (juce::Colours::white.withAlpha (0.035f));
                g.fillRoundedRectangle (s.second.toFloat(), 6.0f);
                g.setColour (t.accent.withAlpha (0.75f));
                g.setFont (Theme::font (10.5f, true).withExtraKerningFactor (0.12f));
                g.drawText (s.first, s.second.withHeight (18).reduced (8, 0), juce::Justification::centredLeft, false);
            }

            // Le pied
            g.setColour (juce::Colours::black.withAlpha (0.4f));
            g.fillRect (footer);
            g.setColour (Theme::border);
            g.drawHorizontalLine (footer.getY(), 0.0f, (float) getWidth());
            g.setFont (Theme::font (12.0f));
            g.setColour (Theme::textDim);
            juce::String status = (host.isBypassed() ? juce::String ("Contourné : le son passe sans traitement"_fr)
                                                     : info.status ? info.status (host) : host.getDescriptor().tagline);

            if (flashTicks > 0)
                status = flash;

            g.drawFittedText (status + "     Mémoire "_fr + currentSlot(), statusArea.reduced (4, 0), juce::Justification::centredLeft, 1, 0.85f);
        }

        void paintHeader (juce::Graphics& g, const CompPro::ThemeColours& t)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1e22), 0.0f, 0.0f, t.background, 0.0f, (float) header.getBottom(), false));
            g.fillRect (header);
            g.setColour (Theme::border);
            g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());

            auto l = logoArea;

            if (logo.isNull())
                logo = juce::ImageCache::getFromMemory (DocArtData::icon_png, DocArtData::icon_pngSize);

            g.drawImage (logo, l.removeFromLeft (38).withSizeKeepingCentre (36, 36).toFloat(), juce::RectanglePlacement::centred);
            l.removeFromLeft (8);
            g.setColour (Theme::gold.withAlpha (0.75f));
            g.setFont (Theme::font (9.5f, true).withExtraKerningFactor (0.45f));
            g.drawText ("DOC ART STUDIO", l.removeFromTop (11), juce::Justification::centredLeft, false);

            g.setGradientFill (juce::ColourGradient (Theme::goldBright, (float) l.getX(), (float) l.getY(), Theme::goldDim,
                                                     (float) l.getX(), (float) l.getBottom(), false));
            auto nameFont = Theme::font (23.0f, true).italicised();
            const auto name = host.getDescriptor().name;

            while (textWidth (nameFont, name) > l.getWidth() - 4 && nameFont.getHeight() > 14.0f)
                nameFont = nameFont.withHeight (nameFont.getHeight() - 1.0f);

            g.setFont (nameFont);
            g.drawText (name, l, juce::Justification::centredLeft, false);
        }

        void paintVu (juce::Graphics& g, const CompPro::ThemeColours& t)
        {
            auto r = vuArea.toFloat();
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff1e4c3), r.getCentreX(), r.getY(), juce::Colour (0xffd8c597),
                                                     r.getCentreX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (juce::Colours::black.withAlpha (0.65f));
            g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f);

            // Échelle VU : -20 à +3 (la réduction se lit vers la gauche depuis 0)
            const auto pivot = juce::Point<float> (r.getCentreX(), r.getBottom() - 16.0f);
            const float radius = juce::jmin (r.getWidth() * 0.46f, r.getHeight() - 40.0f);
            auto angleFor = [] (float vu) { return juce::jmap (juce::jlimit (-20.0f, 3.0f, vu), -20.0f, 3.0f, -0.85f, 0.85f); };

            g.setFont (Theme::font (10.0f, true));

            for (float vu : { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f })
            {
                const float a = angleFor (vu);
                const auto p1 = pivot.getPointOnCircumference (radius, a), p2 = pivot.getPointOnCircumference (radius - 9.0f, a);
                g.setColour (vu > 0.0f ? juce::Colour (0xffb3261e) : juce::Colour (0xff2b2418));
                g.drawLine ({ p1, p2 }, 1.6f);

                if (vu == -20.0f || vu == -10.0f || vu == -5.0f || vu == -3.0f || vu == 0.0f || vu == 3.0f)
                {
                    const auto lp = pivot.getPointOnCircumference (radius + 10.0f, a);
                    g.drawText (vu > 0.0f ? "+" + juce::String ((int) vu) : juce::String ((int) vu),
                                juce::Rectangle<float> (30.0f, 12.0f).withCentre (lp), juce::Justification::centred, false);
                }
            }

            juce::Path arc;
            arc.addCentredArc (pivot.x, pivot.y, radius, radius, 0.0f, angleFor (-20.0f), angleFor (0.0f), true);
            g.setColour (juce::Colour (0xff2b2418));
            g.strokePath (arc, juce::PathStrokeType (1.2f));
            juce::Path red;
            red.addCentredArc (pivot.x, pivot.y, radius, radius, 0.0f, angleFor (0.0f), angleFor (3.0f), true);
            g.setColour (juce::Colour (0xffb3261e));
            g.strokePath (red, juce::PathStrokeType (3.0f));

            g.setColour (juce::Colour (0xff2b2418));
            g.setFont (Theme::font (12.0f, true));
            g.drawText ("VU", r.withTrimmedTop (r.getHeight() * 0.52f).withHeight (16.0f), juce::Justification::centred, false);
            g.setFont (Theme::font (10.0f, true));
            g.drawText (vuShowsOutput ? "SORTIE" : "RÉDUCTION"_fr, r.removeFromBottom (14.0f).translated (0.0f, -2.0f), juce::Justification::centred, false);

            // L'aiguille
            const float a = angleFor (vuValue);
            g.setColour (juce::Colour (0xff141210));
            g.drawLine ({ pivot, pivot.getPointOnCircumference (radius + 2.0f, a) }, 1.8f);
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (pivot));
            juce::ignoreUnused (t);
        }

        void paintScreen (juce::Graphics& g, const CompPro::ThemeColours& t)
        {
            g.setColour (juce::Colour (0xff0d0e11));
            g.fillRoundedRectangle (screen.toFloat(), 6.0f);

            // Grille et échelle
            g.setFont (Theme::font (10.0f));

            for (int db = 0; db <= (int) displayRange; db += (displayRange > 30.0f ? 6 : 3))
            {
                const float y = yFor ((float) -db);
                g.setColour (juce::Colours::white.withAlpha (0.05f));
                g.drawHorizontalLine ((int) y, (float) scale.getX(), (float) scale.getRight());
                g.setColour (Theme::textFaint);
                g.drawText (juce::String (-db), scale.getRight() + 2, (int) y - 6, 30, 12, juce::Justification::centredLeft, false);
            }

            // Historique : l'onde qui arrive (gris), ce qui sort, la réduction (rouge, du haut)
            auto hist = scale.toFloat();

            if (curveArea.getWidth() > 0)
                hist = hist.withTrimmedLeft ((float) curveArea.getWidth() + 10.0f);

            if (filled > 1)
            {
                juce::Path in, out, gr;
                const int n = juce::jmin (filled, historySize);
                const float dx = hist.getWidth() / (float) (historySize - 1);
                in.startNewSubPath (hist.getRight(), hist.getBottom());

                for (int k = 0; k < n; ++k)
                {
                    const int idx = (historyPos - 1 - k + historySize * 2) % historySize;
                    const float x = hist.getRight() - (float) k * dx;
                    in.lineTo (x, yFor (historyIn[(size_t) idx]));
                    const float oy = yFor (historyOut[(size_t) idx]);
                    const float gy = hist.getY() + juce::jlimit (0.0f, 1.0f, historyGr[(size_t) idx] / displayRange) * hist.getHeight();

                    if (k == 0)  { out.startNewSubPath (x, oy); gr.startNewSubPath (x, gy); }
                    else         { out.lineTo (x, oy); gr.lineTo (x, gy); }
                }

                in.lineTo (hist.getRight() - (float) (n - 1) * dx, hist.getBottom());
                in.closeSubPath();
                g.setColour (juce::Colours::white.withAlpha (0.13f));
                g.fillPath (in);
                g.setColour (juce::Colours::white.withAlpha (0.45f));
                g.strokePath (out, juce::PathStrokeType (1.0f));
                g.setColour (t.reduction);
                g.strokePath (gr, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // La courbe de transfert (entrée -> sortie)
            if (curveArea.getWidth() > 0 && info.transfer)
            {
                auto c = curveArea.toFloat();
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRect (c);
                g.setColour (juce::Colours::white.withAlpha (0.12f));
                g.drawLine (c.getX(), c.getBottom(), c.getRight(), c.getY(), 1.0f);
                std::vector<float> params;
                gatherParams (params);
                juce::Path curve;

                for (int k = 0; k <= 60; ++k)
                {
                    const float inDb = -displayRange + displayRange * (float) k / 60.0f;
                    const float outDb = info.transfer (params.data(), inDb);
                    const float x = c.getX() + c.getWidth() * (float) k / 60.0f;
                    const float y = c.getY() + juce::jlimit (0.0f, 1.0f, -outDb / displayRange) * c.getHeight();

                    if (k == 0) curve.startNewSubPath (x, y);
                    else        curve.lineTo (x, y);
                }

                g.setColour (t.curve);
                g.strokePath (curve, juce::PathStrokeType (2.0f));
                g.setColour (Theme::textFaint);
                g.setFont (Theme::font (9.5f, true));
                g.drawText ("COURBE", c.withHeight (12.0f).translated (4.0f, 2.0f), juce::Justification::centredLeft, false);
            }

            // Le seuil / le plafond : une ligne pointillée qu'on glisse
            if (info.lineId.isNotEmpty())
            {
                const float y = lineY();
                const float dashes[] = { 6.0f, 5.0f };
                g.setColour (t.accent.withAlpha (draggingLine ? 0.95f : 0.65f));
                g.drawDashedLine ({ (float) scale.getX(), y, (float) scale.getRight(), y }, dashes, 2, 1.2f);

                if (auto* p = host.getParam (info.lineId))
                {
                    g.setFont (Theme::font (11.0f, true));
                    const float ty = y - 16.0f > (float) scale.getY() ? y - 16.0f : y + 3.0f;
                    g.drawText (p->getSpec().label + " " + p->getText(), juce::Rectangle<float> ((float) scale.getRight() - 210.0f, ty, 204.0f, 14.0f),
                                juce::Justification::centredRight, false);
                }
            }
        }

        void paintSoothe (juce::Graphics& g, const CompPro::ThemeColours& t)
        {
            g.setColour (juce::Colour (0xff0d0e11));
            g.fillRoundedRectangle (screen.toFloat(), 6.0f);
            auto r = screen.reduced (12, 14).toFloat();
            auto xFor = [&r] (float hz) { return r.getX() + r.getWidth() * std::log (juce::jlimit (20.0f, 20000.0f, hz) / 20.0f) / std::log (1000.0f); };

            // La zone travaillée
            const float lo = value ("lowFreq"), hi = value ("highFreq");
            g.setColour (t.accent.withAlpha (0.08f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (lo), r.getY(), xFor (juce::jmax (lo, hi)), r.getBottom()));

            g.setFont (Theme::font (10.0f));

            for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            {
                g.setColour (juce::Colours::white.withAlpha (0.06f));
                g.drawVerticalLine ((int) xFor (hz), r.getY(), r.getBottom());
                g.setColour (Theme::textFaint);
                g.drawText (hz >= 1000.0f ? juce::String (hz / 1000.0f, 0) + "k" : juce::String ((int) hz),
                            juce::Rectangle<float> (36.0f, 12.0f).withCentre ({ xFor (hz), r.getBottom() + 6.0f }), juce::Justification::centred, false);
            }

            // La réduction de chaque bande (rouge, du haut) : ce qui est calmé en ce moment
            const float bandW = r.getWidth() / (float) Rack::sootheBands;

            for (int b = 0; b < Rack::sootheBands; ++b)
            {
                const float db = juce::jlimit (0.0f, 18.0f, sootheShown[(size_t) b]);
                const float h = r.getHeight() * db / 18.0f;
                g.setColour (t.reduction.withAlpha (0.85f));
                g.fillRect (r.getX() + (float) b * bandW + 1.0f, r.getY(), bandW - 2.0f, h);
            }

            g.setColour (Theme::textDim);
            g.setFont (Theme::font (11.0f, true));
            g.drawText ("RÉSONANCES CALMÉES (dB, du haut)"_fr, r.withHeight (14.0f).translated (0.0f, r.getHeight() - 30.0f),
                        juce::Justification::centredRight, false);
        }

        void paintMeters (juce::Graphics& g, const CompPro::ThemeColours& t)
        {
            auto m = meterArea;
            g.setColour (juce::Colour (0xff0d0e11));
            g.fillRoundedRectangle (m.toFloat(), 6.0f);
            auto labels = m.removeFromBottom (30);
            auto top = m.removeFromTop (16);
            const int w = (m.getWidth() - 16) / 3;
            auto bar = [&] (int index, float db, juce::Colour c, bool fromTop, float range)
            {
                auto b = juce::Rectangle<int> (m.getX() + 4 + index * (w + 4), m.getY() + 2, w, m.getHeight() - 4).toFloat();
                g.setColour (juce::Colours::black);
                g.fillRect (b);
                const float norm = juce::jlimit (0.0f, 1.0f, fromTop ? db / range : (db + range) / range);
                g.setColour (c);

                if (fromTop)    g.fillRect (b.withHeight (b.getHeight() * norm));
                else            g.fillRect (b.withTrimmedTop (b.getHeight() * (1.0f - norm)));
            };

            bar (0, reductionShown, t.reduction, true, 24.0f);
            bar (1, inDb, t.accent.withAlpha (0.8f), false, 60.0f);
            bar (2, outDb, t.accent, false, 60.0f);

            g.setFont (Theme::font (9.5f, true));
            g.setColour (Theme::textDim);
            const char* names[] = { "RÉD.", "ENT.", "SORT." };

            for (int i = 0; i < 3; ++i)
                g.drawText (juce::String::fromUTF8 (names[i]), juce::Rectangle<int> (m.getX() + 2 + i * (w + 4), labels.getY(), w + 4, 12),
                            juce::Justification::centred, false);

            g.setFont (Theme::font (11.0f, true));
            g.setColour (Theme::text);
            g.drawText ("-" + commaNumber (reductionHold, 1) + " dB", labels.withTrimmedTop (13), juce::Justification::centred, false);
            g.setColour (Theme::textFaint);
            g.drawText (outHold > -119.0f ? commaNumber (outHold, 1) : juce::String ("-inf"), top, juce::Justification::centred, false);
        }

        void gatherParams (std::vector<float>& out) const
        {
            auto& d = host.getDescriptor();
            out.resize (d.params.size());

            for (size_t i = 0; i < d.params.size(); ++i)
                out[i] = value (d.params[i].id);
        }

        //==============================================================================
        void timerCallback() override
        {
            if (auto* fifo = host.getAnalyzer())
            {
                const int frameSize = Rack::frameValues + (info.kind == Rack::Kind::soothe ? Rack::sootheBands : 0);
                float frame[(Rack::frameValues + Rack::sootheBands) * 16];
                const int capacity = frameSize * 16;
                int got;

                while ((got = fifo->pull (frame, capacity)) > 0)
                {
                    for (int i = 0; i + frameSize <= got; i += frameSize)
                    {
                        historyIn[(size_t) historyPos] = frame[i];
                        historyOut[(size_t) historyPos] = frame[i + 1];
                        historyGr[(size_t) historyPos] = frame[i + 2];
                        historyPos = (historyPos + 1) % historySize;
                        filled = juce::jmin (historySize, filled + 1);

                        if (info.kind == Rack::Kind::soothe)
                            for (int b = 0; b < Rack::sootheBands; ++b)
                                sootheShown[(size_t) b] = juce::jmax (frame[i + Rack::frameValues + b], sootheShown[(size_t) b] * 0.9f);
                    }

                    if (got < capacity)
                        break;
                }
            }

            auto& meters = host.getMeters();
            const float in = gainToDb (juce::jmax (Meters::take (meters.in[0]), Meters::take (meters.in[1])));
            const float out = gainToDb (juce::jmax (Meters::take (meters.out[0]), Meters::take (meters.out[1])));
            const float red = Meters::take (meters.reduction);
            inDb = juce::jmax (in, inDb - 1.5f);
            outDb = juce::jmax (out, outDb - 1.5f);
            reductionShown = juce::jmax (red, reductionShown * 0.85f);
            outHold = juce::jmax (outHold, out);
            reductionHold = juce::jmax (reductionHold, red);

            // L'aiguille : un VU (environ 300 ms pour monter)
            const float target = vuShowsOutput ? juce::jlimit (-20.0f, 3.0f, outDb + 18.0f) : -juce::jlimit (0.0f, 20.0f, reductionShown);
            vuValue += (target - vuValue) * 0.28f;

            if (flashTicks > 0)
                --flashTicks;

            if (! pinApplied)
                if (auto* top = getTopLevelComponent(); top != nullptr && top != this && top->isOnDesktop() && top->isShowing())
                {
                    applyPin();
                    pinApplied = true;
                }

            refreshAll();
        }

        void refreshAll()
        {
            abButton->setText (currentSlot() == "A" ? "A / b" : "a / B");
            const auto name = presetName();
            presetButton->setText (name.isNotEmpty() ? name : juce::String ("Réglages d'usine"_fr));
            themeButton->setText (juce::String ((juce::roundToInt (value ("theme")) + 1) % 10));
            zoomButton->setText (juce::String (juce::roundToInt (getScale() * 100.0)) + " %");

            if (plugin != nullptr)
            {
                undoButton->setEnabled (plugin->edit.getUndoManager().canUndo());
                redoButton->setEnabled (plugin->edit.getUndoManager().canRedo());
                vuShowsOutput = (bool) plugin->getWindowProperty ("vuOutput");
            }

            for (auto* r : refreshables)
                r->refresh();

            repaint();
        }

        //==============================================================================
        // Pour les tests
        int countOverlapsAndCuts (juce::StringArray* detail = nullptr) const
        {
            int problems = 0;
            auto note = [detail] (const juce::String& what) { if (detail != nullptr) detail->add (what); };
            std::vector<juce::Component*> all;

            for (auto& g : groups)
                for (auto* c : g.controls)
                {
                    all.push_back (c);

                    if (c->neededWidth() > c->getWidth() + 1)
                    {
                        ++problems;     // texte plus large que sa place
                        note (c->getName() + " coupé "_fr + juce::String (c->neededWidth()) + ">" + juce::String (c->getWidth()));
                    }
                }

            for (size_t a = 0; a < all.size(); ++a)
                for (size_t b = a + 1; b < all.size(); ++b)
                    if (all[a]->getBounds().intersects (all[b]->getBounds()))
                    {
                        ++problems;
                        note (all[a]->getName() + " sur " + all[b]->getName());
                    }

            for (auto* c : all)
                if (! controlsArea.contains (c->getBounds()))
                {
                    ++problems;
                    note (c->getName() + " dehors");
                }

            for (auto* k : { inputKnob, outputKnob })
                if (k != nullptr && k->neededWidth() > k->getWidth() + 1)
                {
                    ++problems;
                    note (k->getName() + " coupé"_fr);
                }

            for (auto* b : { abButton, copyButton, helpButton, zoomButton })
                if (textWidth (HeaderButton::font(), b->getText()) > b->getWidth())
                {
                    ++problems;
                    note (b->getText() + " coupé"_fr);
                }

            return problems;
        }

        int getHistoryFilled() const        { return filled; }

        Rack::Info info;

    private:
        template <typename T, typename... Args>
        T* make (Args&&... args)
        {
            auto* c = new T (std::forward<Args> (args)...);
            owned.add (c);
            addAndMakeVisible (c);

            if (auto* r = dynamic_cast<Refreshable*> (c))
                refreshables.push_back (r);

            return c;
        }

        HeaderButton* makeButton (const juce::String& text, std::function<void()> click, std::function<bool()> on = {})
        {
            auto* b = make<HeaderButton> (*this, text);
            b->onClick = [this, click] { click(); refreshAll(); };
            b->isOn = std::move (on);
            b->setName (text);
            return b;
        }

        EditorHost& host;
        NativePlugin* plugin = nullptr;
        juce::OwnedArray<juce::Component> owned;
        std::vector<Refreshable*> refreshables;
        std::vector<Group> groups;
        std::vector<std::pair<juce::String, juce::Rectangle<int>>> sectionAreas;

        HeaderButton* bypassButton = nullptr, * undoButton = nullptr, * redoButton = nullptr, * abButton = nullptr, * copyButton = nullptr,
                    * prevButton = nullptr, * nextButton = nullptr, * presetButton = nullptr, * themeButton = nullptr,
                    * zoomButton = nullptr, * helpButton = nullptr, * pinButton = nullptr;
        RackKnob* inputKnob = nullptr, * outputKnob = nullptr;

        juce::Rectangle<int> header, footer, body, controlsArea, logoArea, meterArea, vuArea, screen, scale, curveArea, statusArea;
        juce::Image logo;
        std::vector<float> historyIn, historyOut, historyGr;
        std::array<float, Rack::sootheBands> sootheShown {};
        int historyPos = 0, filled = 0, flashTicks = 0;
        float displayRange = 36.0f, inDb = -120.0f, outDb = -120.0f, reductionShown = 0.0f, outHold = -120.0f, reductionHold = 0.0f, vuValue = 0.0f;
        bool draggingLine = false, vuShowsOutput = false, pinApplied = false;
        juce::String flash;
    };
}

//==============================================================================
namespace Rack
{
    void attach (Descriptor& d, Info info)
    {
        d.width = info.width;
        d.height = info.height;
        d.scalable = true;

        if (d.analyzerCapacity == 0)
            d.analyzerCapacity = (frameValues + (info.kind == Kind::soothe ? sootheBands : 0)) * 256;

        d.createEditor = [info] (EditorHost& h) -> std::unique_ptr<juce::Component>
        {
            return std::make_unique<RackEditor> (h, info);
        };
    }

    bool editorAction (juce::Component& editor, const juce::String& action)
    {
        auto* e = dynamic_cast<RackEditor*> (&editor);

        if (e == nullptr)
            return false;

        if (action == "ab")                 e->switchAB();
        else if (action == "copy")          e->copyAB();
        else if (action == "next")          e->stepPreset (1);
        else if (action == "prev")          e->stepPreset (-1);
        else if (action == "pin")           e->setPinned (! e->isPinned());
        else if (action.startsWith ("zoom:")) e->setScale (action.fromFirstOccurrenceOf (":", false, false).getDoubleValue() / 100.0);
        else if (action == "paint")         { auto img = e->createComponentSnapshot (e->getLocalBounds()); return img.isValid(); }
        else if (action.startsWith ("key:"))
            return e->keyPressed (juce::KeyPress (action.getLastCharacter(), {}, action.getLastCharacter()));
        else
            return false;

        return true;
    }

    juce::String editorState (juce::Component& editor, const juce::String& what)
    {
        auto* e = dynamic_cast<RackEditor*> (&editor);

        if (e == nullptr)
            return {};

        if (what == "slot")         return e->currentSlot();
        if (what == "preset")       return e->presetName();
        if (what == "pinned")       return e->isPinned() ? "1" : "0";
        if (what == "theme")        return e->theme().name;
        if (what == "scale")        return juce::String (juce::roundToInt (e->getScale() * 100.0));
        if (what == "history")      return juce::String (e->getHistoryFilled());
        if (what == "overlaps")     return juce::String (e->countOverlapsAndCuts());
        if (what == "overlapsDetail") { juce::StringArray d; e->countOverlapsAndCuts (&d); return d.joinIntoString (", "); }
        if (what == "kind")         return juce::String ((int) e->info.kind);
        return {};
    }
}

} // namespace Fx
