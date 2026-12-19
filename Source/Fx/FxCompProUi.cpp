// =============================================================================
//  La fenêtre de Comp Pro (phase 6), d'après la maquette validée par Doc :
//  en-tête (logo DA doré, annuler / rétablir, A/B, copie, réglages < >, aide, épingle),
//  grand écran (onde de la voix qui arrive, courbe rouge de la réduction, courbe de transfert verte,
//  seuil déplaçable), vumètres entrée / sortie / réduction, boutons, panneau sidechain, barre du bas.
//  Thèmes de couleur : touches 1 à 9 et 0 ; chaque réglage d'usine change la couleur.
// =============================================================================

#include "Fx/FxEffects.h"
#include "Fx/FxCompPro.h"
#include "Fx/FxUi.h"
#include "Presets.h"
#include "PresetLibrary.h"
#include "Dialogs.h"

namespace Fx
{

namespace
{
    constexpr float startAngle = juce::MathConstants<float>::pi * 1.2f;
    constexpr float endAngle = juce::MathConstants<float>::pi * 2.8f;
    constexpr int historySize = 2048;

    /** Les couleurs du thème choisi (réglage « theme »). */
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

    //==============================================================================
    /** Un bouton rotatif : glisser (Maj : fin), molette, double-clic = défaut, clic droit = menu.
        `autoParam` : le mot « AUTO » devant l'étiquette, cliquable (relâchement / compensation auto). */
    class CompKnob  : public juce::Component,
                      public juce::SettableTooltipClient,
                      public Refreshable
    {
    public:
        CompKnob (ParamHandle& p, const ThemeSource& t, ParamHandle* autoP = nullptr, juce::String labelText = {})
            : param (p), autoParam (autoP), themeSource (t), label (labelText.isNotEmpty() ? labelText : p.getSpec().label)
        {
            setTooltip (param.getSpec().name + " : glisser ou molette, Maj = fin, double-clic = valeur par défaut"_fr);
        }

        std::function<void (juce::Graphics&, juce::Rectangle<float>)> paintExtra;

        void refresh() override
        {
            const float v = param.get();
            const float a = autoParam != nullptr ? autoParam->get() : 0.0f;

            if (v != shown || a != shownAuto)
            {
                shown = v;
                shownAuto = a;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto& theme = themeSource.theme();
            auto& spec = param.getSpec();
            auto b = getLocalBounds().toFloat();
            auto valueArea = b.removeFromBottom (14.0f);
            labelArea = b.removeFromBottom (16.0f);

            // Étiquette : « AUTO » cliquable (allumé = couleur du thème), puis le nom
            g.setFont (Theme::font (12.0f, true));
            const juce::String name = label;

            if (autoParam != nullptr)
            {
                const bool on = autoParam->get() > 0.5f;
                const int autoW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), "AUTO ");
                const int nameW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), name);
                auto line = labelArea.withSizeKeepingCentre ((float) (autoW + nameW), labelArea.getHeight());
                autoArea = line.removeFromLeft ((float) autoW);
                g.setColour (on ? theme.accent : Theme::textFaint);
                g.drawText ("AUTO", autoArea, juce::Justification::centredLeft, false);
                g.setColour (Theme::text);
                g.drawText (name, line, juce::Justification::centredLeft, false);
            }
            else
            {
                g.setColour (Theme::text);
                g.drawText (name, labelArea, juce::Justification::centred, false);
            }

            g.setColour (isMouseOverOrDragging() ? theme.accent.brighter (0.3f) : Theme::textDim);
            g.setFont (Theme::font (11.0f));
            g.drawText (param.getText(), valueArea, juce::Justification::centred, false);

            const float size = juce::jmin (b.getWidth(), b.getHeight()) - 4.0f;
            auto knob = juce::Rectangle<float> (size, size).withCentre (b.getCentre());
            const float radius = size * 0.5f, cx = knob.getCentreX(), cy = knob.getCentreY();
            const auto range = spec.getRange();
            const float norm = range.convertTo0to1 (juce::jlimit (spec.min, spec.max, shown));
            const float angle = startAngle + norm * (endAngle - startAngle);

            juce::Path track;
            track.addCentredArc (cx, cy, radius - 3.0f, radius - 3.0f, 0.0f, startAngle, endAngle, true);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.strokePath (track, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            juce::Path arc;
            arc.addCentredArc (cx, cy, radius - 3.0f, radius - 3.0f, 0.0f, startAngle, juce::jmax (startAngle + 0.001f, angle), true);
            g.setColour (theme.accent);
            g.strokePath (arc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float body = radius - 9.0f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b2c30), cx, cy - body, juce::Colour (0xff0c0c0e), cx, cy + body, false));
            g.fillEllipse (cx - body, cy - body, body * 2.0f, body * 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawEllipse (cx - body, cy - body, body * 2.0f, body * 2.0f, 1.0f);

            const auto dot = juce::Point<float> (cx, cy).getPointOnCircumference (body * 0.80f, angle);
            g.setColour (Theme::text);
            g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (dot));

            if (paintExtra)
                paintExtra (g, knob);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (autoParam != nullptr && autoArea.contains (e.position))
            {
                gesture (*autoParam, autoParam->get() > 0.5f ? 0.0f : 1.0f);
                onAutoArea = true;
                return;
            }

            onAutoArea = false;

            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addItem ("Valeur par défaut ("_fr + param.getSpec().toText (param.getSpec().def) + ")",
                           [this] { gesture (param, param.getSpec().def); });

                if (autoParam != nullptr)
                    m.addItem (autoParam->getSpec().name, true, autoParam->get() > 0.5f,
                               [this] { gesture (*autoParam, autoParam->get() > 0.5f ? 0.0f : 1.0f); });

                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
                return;
            }

            dragStart = param.getSpec().getRange().convertTo0to1 (param.get());
            dragOrigin = e.position;
            param.beginGesture();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || onAutoArea)
                return;

            const float delta = ((dragOrigin.y - e.position.y) + (e.position.x - dragOrigin.x)) / (e.mods.isShiftDown() ? 900.0f : 220.0f);
            param.set (param.getSpec().getRange().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, dragStart + delta)));
            refresh();
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu() && ! onAutoArea)
                param.endGesture();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (! autoArea.contains (e.position))
                gesture (param, param.getSpec().def);
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const auto range = param.getSpec().getRange();
            const float step = (w.deltaY + w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
            gesture (param, range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (param.get()) + step)));
        }

        ParamHandle& getParam()     { return param; }

    private:
        ParamHandle& param;
        ParamHandle* autoParam;
        const ThemeSource& themeSource;
        juce::String label;
        juce::Rectangle<float> labelArea, autoArea;
        float shown = -1.0e9f, shownAuto = -1.0f, dragStart = 0.0f;
        juce::Point<float> dragOrigin;
        bool onAutoArea = false;
    };

    //==============================================================================
    /** Un petit curseur en arc (genou, plage, lookahead, maintien) : glisser à gauche / à droite. */
    class ArcSlider  : public juce::Component,
                       public juce::SettableTooltipClient,
                       public Refreshable
    {
    public:
        ArcSlider (ParamHandle& p, const ThemeSource& t) : param (p), themeSource (t)
        {
            setTooltip (param.getSpec().name + " : glisser, molette, double-clic = valeur par défaut"_fr);
        }

        void refresh() override
        {
            if (param.get() != shown)
            {
                shown = param.get();
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            auto text = b.removeFromBottom (15.0f);
            auto curve = b.reduced (6.0f, 2.0f);
            const float norm = param.getSpec().getRange().convertTo0to1 (juce::jlimit (param.getSpec().min, param.getSpec().max, shown));

            juce::Path p;
            p.startNewSubPath (curve.getX(), curve.getY());
            p.quadraticTo (curve.getCentreX(), curve.getBottom() + curve.getHeight() * 0.6f, curve.getRight(), curve.getY());
            g.setColour (themeSource.theme().accent.withAlpha (0.35f));
            g.strokePath (p, juce::PathStrokeType (1.5f));

            const auto pt = p.getPointAlongPath (norm * p.getLength());
            const auto pt2 = p.getPointAlongPath (juce::jmin (1.0f, norm + 0.06f) * p.getLength());
            g.setColour (themeSource.theme().accent);
            g.drawLine ({ pt, pt2 }, 4.0f);

            g.setFont (Theme::font (11.5f, true));
            g.setColour (Theme::text);
            const bool active = isMouseOverOrDragging();
            g.drawText (active ? param.getText() : param.getSpec().label, text, juce::Justification::centred, false);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragStart = param.getSpec().getRange().convertTo0to1 (param.get());
            originX = e.position.x;
            param.beginGesture();
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            const float delta = (e.position.x - originX) / (e.mods.isShiftDown() ? 600.0f : 160.0f);
            param.set (param.getSpec().getRange().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, dragStart + delta)));
            refresh();
        }

        void mouseUp (const juce::MouseEvent&) override             { param.endGesture(); }
        void mouseDoubleClick (const juce::MouseEvent&) override    { gesture (param, param.getSpec().def); }
        void mouseEnter (const juce::MouseEvent&) override          { repaint(); }
        void mouseExit (const juce::MouseEvent&) override           { repaint(); }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            const auto range = param.getSpec().getRange();
            gesture (param, range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (param.get()) + (w.deltaY + w.deltaX) * 0.08f)));
        }

    private:
        ParamHandle& param;
        const ThemeSource& themeSource;
        float shown = -1.0e9f, dragStart = 0.0f, originX = 0.0f;
    };

    //==============================================================================
    /** Un bouton texte dessiné à la main (en-tête, barre du bas), avec un état allumé facultatif. */
    class FlatButton  : public juce::Component,
                        public juce::SettableTooltipClient
    {
    public:
        FlatButton (const ThemeSource& t, juce::String textToShow) : themeSource (t), text (std::move (textToShow)) {}

        std::function<void()> onClick;
        std::function<bool()> isOn;
        juce::Path icon;
        bool pill = false;      // bouton en pastille (le style, au centre)
        bool toggleSwitch = false;  // petit interrupteur allumé / éteint, le texte à droite (Contourner)

        void setText (const juce::String& t)    { if (t != text) { text = t; repaint(); } }
        const juce::String& getText() const     { return text; }

        void paint (juce::Graphics& g) override
        {
            const bool on = isOn != nullptr && isOn();
            auto b = getLocalBounds().toFloat();

            if (pill)
            {
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3b40), 0.0f, b.getY(), juce::Colour (0xff1a1b1e), 0.0f, b.getBottom(), false));
                g.fillRoundedRectangle (b.reduced (1.0f), b.getHeight() * 0.35f);
                g.setColour (themeSource.theme().accent.withAlpha (0.6f));
                g.drawRoundedRectangle (b.reduced (1.0f), b.getHeight() * 0.35f, 1.0f);
            }

            if (isMouseOver())
            {
                g.setColour (juce::Colours::white.withAlpha (0.06f));
                g.fillRoundedRectangle (b, 4.0f);
            }

            const auto colour = on ? themeSource.theme().accent : (isEnabled() ? Theme::text : Theme::textFaint);

            if (toggleSwitch)
            {
                auto r = getLocalBounds();
                auto sw = r.removeFromLeft (30).toFloat().withSizeKeepingCentre (28.0f, 14.0f);
                g.setColour (on ? themeSource.theme().accent : juce::Colour (0xff3a3b40));
                g.fillRoundedRectangle (sw, 7.0f);
                g.setColour (juce::Colours::black.withAlpha (0.5f));
                g.drawRoundedRectangle (sw, 7.0f, 1.0f);
                g.setColour (on ? juce::Colours::white : Theme::textDim);
                g.fillEllipse ((on ? sw.getRight() - 13.0f : sw.getX() + 1.0f), sw.getY() + 1.0f, 12.0f, 12.0f);
                g.setColour (on ? themeSource.theme().accent : Theme::textDim);
                g.setFont (Theme::font (12.0f));
                g.drawFittedText (text, r.withTrimmedLeft (6), juce::Justification::centredLeft, 1, 0.8f);
                return;
            }

            if (! icon.isEmpty())
            {
                g.setColour (colour);
                g.fillPath (icon, icon.getTransformToScaleToFit (b.reduced (b.getHeight() * 0.25f), true));
                return;
            }

            g.setColour (colour);
            g.setFont (Theme::font (13.0f, true));
            g.drawFittedText (text, getLocalBounds(), juce::Justification::centred, 1, 0.7f);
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

    juce::Path arrowPath (bool left)
    {
        juce::Path p;
        p.startNewSubPath (left ? 6.0f : 0.0f, 0.0f);
        p.lineTo (left ? 0.0f : 6.0f, 6.0f);
        p.lineTo (left ? 6.0f : 0.0f, 12.0f);
        return Icons::stroked (p, 1.8f);
    }

    juce::Path undoPath (bool redo)
    {
        juce::Path p;
        p.addCentredArc (8.0f, 9.0f, 6.0f, 5.0f, 0.0f, -1.9f, 1.6f, true);
        p.startNewSubPath (1.0f, 4.0f);
        p.lineTo (2.6f, 9.0f);
        p.lineTo (7.0f, 6.5f);
        auto s = Icons::stroked (p, 1.7f);

        if (redo)
            s.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, 8.0f, 0.0f));

        return s;
    }

    juce::Path pinPath()
    {
        juce::Path p;
        p.addRoundedRectangle (4.0f, 0.0f, 8.0f, 7.0f, 1.5f);
        p.addTriangle (1.0f, 9.0f, 15.0f, 9.0f, 8.0f, 6.0f);
        p.addRectangle (7.2f, 9.0f, 1.6f, 7.0f);
        return p;
    }

    juce::Path headphonesPath()
    {
        juce::Path p;
        p.addCentredArc (8.0f, 9.0f, 6.0f, 6.0f, 0.0f, -1.9f, 1.9f, true);
        auto s = Icons::stroked (p, 1.6f);
        s.addRoundedRectangle (1.0f, 9.0f, 3.5f, 6.0f, 1.2f);
        s.addRoundedRectangle (11.5f, 9.0f, 3.5f, 6.0f, 1.2f);
        return s;
    }
}

//==============================================================================
class CompProEditor  : public juce::Component,
                       public ThemeSource,
                       private juce::Timer
{
public:
    explicit CompProEditor (EditorHost& h) : host (h), plugin (dynamic_cast<NativePlugin*> (&h))
    {
        setWantsKeyboardFocus (true);
        setOpaque (true);

        auto& d = host.getDescriptor();
        auto p = [this] (const char* id) -> ParamHandle& { return *host.getParam (id); };

        // Les boutons principaux (rangée de la maquette)
        threshold = make<CompKnob> (p ("threshold"), *this);
        ratio = make<CompKnob> (p ("ratio"), *this);
        attack = make<CompKnob> (p ("attack"), *this);
        release = make<CompKnob> (p ("release"), *this, &p ("autoRelease"));
        makeup = make<CompKnob> (p ("makeup"), *this, &p ("autoMakeup"), "GAIN");
        mix = make<CompKnob> (p ("mix"), *this);

        // Petits curseurs
        knee = make<ArcSlider> (p ("knee"), *this);
        range = make<ArcSlider> (p ("range"), *this);
        lookahead = make<ArcSlider> (p ("lookahead"), *this);
        hold = make<ArcSlider> (p ("hold"), *this);

        // Panneau sidechain
        scHpf = make<ArcSlider> (p ("sidechainHpf"), *this);
        link = make<ArcSlider> (p ("link"), *this);
        detection = make<ChoiceBox> (p ("detection"));
        stereoMode = make<ChoiceBox> (p ("stereoMode"));

        // Écoute du sidechain : le casque à côté du seuil (comme sur la maquette)
        listenButton = makeButton ({}, [this] { toggle ("scListen"); }, [this] { return value ("scListen") > 0.5f; });
        listenButton->icon = headphonesPath();
        listenButton->setTooltip ("Écouter le sidechain : ce que le détecteur entend (touche E)"_fr);

        styleButton = makeButton ({}, [this] { showStyleMenu(); });
        styleButton->pill = true;
        styleButton->setTooltip ("Style de compression : clic = liste, molette ou flèches haut / bas = suivant"_fr);

        sidechainButton = makeButton ("SIDECHAIN", [this] { setSidechainOpen (! sidechainOpen); }, [this] { return sidechainOpen; });
        sidechainButton->setTooltip ("Ouvrir le sidechain : source, coupe-bas, détection, liaison stéréo, mid/side (touche S)"_fr);

        sourceButton = makeButton ({}, [this] { showSourceMenu(); });
        sourceButton->setTooltip ("La piste qui commande la compression (sidechain externe), ou le son de la piste (interne)"_fr);

        // En-tête
        undoButton = makeButton ({}, [this] { if (plugin != nullptr) plugin->edit.getUndoManager().undo(); });
        undoButton->icon = undoPath (false);
        undoButton->setTooltip ("Annuler (Ctrl+Z)");
        redoButton = makeButton ({}, [this] { if (plugin != nullptr) plugin->edit.getUndoManager().redo(); });
        redoButton->icon = undoPath (true);
        redoButton->setTooltip ("Rétablir (Ctrl+Maj+Z)"_fr);
        abButton = makeButton ("A/B", [this] { switchAB(); });
        abButton->setTooltip ("Passer de A à B : deux réglages à comparer (touche A)"_fr);
        copyButton = makeButton ("Copier", [this] { copyAB(); });
        copyButton->setTooltip ("Copier le réglage en cours dans l'autre (A vers B, ou B vers A)"_fr);
        prevButton = makeButton ({}, [this] { stepPreset (-1); });
        prevButton->icon = arrowPath (true);
        prevButton->setTooltip ("Réglage précédent (flèche gauche)"_fr);
        nextButton = makeButton ({}, [this] { stepPreset (1); });
        nextButton->icon = arrowPath (false);
        nextButton->setTooltip ("Réglage suivant (flèche droite)"_fr);
        presetButton = makeButton ({}, [this] { showPresetMenu(); });
        presetButton->setTooltip ("Réglages d'usine par catégorie, et les miens (enregistrer, charger)"_fr);
        themeButton = makeButton ({}, [this] { showThemeMenu(); });
        themeButton->setTooltip ("Thème de couleur (touches 1 à 9 et 0)"_fr);
        helpButton = makeButton ("Aide", [this] { showHelp(); });
        helpButton->setTooltip ("Les gestes et les raccourcis (touche H)");
        pinButton = makeButton ({}, [this] { setPinned (! isPinned()); }, [this] { return isPinned(); });
        pinButton->icon = pinPath();
        pinButton->setTooltip ("Épingler : la fenêtre reste devant le projet (touche P)"_fr);

        // Barre du bas
        bypassButton = makeButton ("Contourner", [this] { host.setBypassed (! host.isBypassed()); }, [this] { return host.isBypassed(); });
        bypassButton->toggleSwitch = true;
        bypassButton->setTooltip ("Contourner Comp Pro : allumé, le son passe sans traitement (touche B)"_fr);
        inputKnob = make<ArcSlider> (*host.getParam ("in"), *this);
        outputKnob = make<ArcSlider> (*host.getParam ("out"), *this);
        displayRangeButton = makeButton ({}, [this] { cycleDisplayRange(); });
        displayRangeButton->setTooltip ("Échelle de l'écran (clic = suivante)"_fr);

        if (plugin != nullptr)
        {
            displayRange = (float) (double) plugin->getWindowProperty ("displayRange");
            sidechainOpen = (bool) plugin->getWindowProperty ("sidechainOpen");
        }

        if (displayRange < 6.0f)
            displayRange = 36.0f;

        setSidechainOpen (sidechainOpen);
        setSize (d.width, d.height);
        refreshAll();
        startTimerHz (30);
    }

    ~CompProEditor() override
    {
        stopTimer();
    }

    //==============================================================================
    const CompPro::ThemeColours& theme() const override
    {
        return CompPro::getTheme (juce::roundToInt (value ("theme")));
    }

    float value (const char* id) const
    {
        auto* p = host.getParam (id);
        return p != nullptr ? p->get() : 0.0f;
    }

    void setParam (const char* id, float v)
    {
        if (auto* p = host.getParam (id))
            gesture (*p, v);
    }

    void toggle (const char* id)        { setParam (id, value (id) > 0.5f ? 0.0f : 1.0f); }

    //==============================================================================
    // A / B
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
            plugin->restoreState (other, "Comp Pro : réglage "_fr + to);
        else
            plugin->setWindowProperty ("ab" + to, now);     // B part du réglage A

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

    //==============================================================================
    // Réglages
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
        applyFactory (index < 0 ? (delta > 0 ? 0 : n - 1) : (index + delta + n) % n);
    }

    void showPresetMenu()
    {
        juce::PopupMenu m;
        auto& presets = host.getDescriptor().presets;

        for (auto& category : CompPro::getPresetCategories())
        {
            juce::PopupMenu sub;

            for (size_t i = 0; i < presets.size(); ++i)
                if (presets[i].category == category)
                    sub.addItem (presets[i].name, true, presets[i].name == presetName(), [this, i] { applyFactory ((int) i); });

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
        juce::Component::SafePointer<CompProEditor> sp (this);
        askForText ("Enregistrer mes réglages"_fr, "Nom du réglage (tu le retrouveras dans toutes tes sessions) :"_fr,
                    presetName().isNotEmpty() ? presetName() : juce::String ("Mon Comp Pro"), "Enregistrer",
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

    //==============================================================================
    void showStyleMenu()
    {
        juce::PopupMenu m;
        const auto names = CompPro::getStyleNames();

        for (int i = 0; i < names.size(); ++i)
            m.addItem (names[i], true, juce::roundToInt (value ("style")) == i, [this, i] { setParam ("style", (float) i); });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (styleButton));
    }

    void stepStyle (int delta)
    {
        const int n = CompPro::getStyleNames().size();
        setParam ("style", (float) ((juce::roundToInt (value ("style")) + delta + n) % n));
    }

    void showThemeMenu()
    {
        juce::PopupMenu m;

        for (int i = 0; i < CompPro::getNumThemes(); ++i)
            m.addItem (CompPro::getTheme (i).name, true, juce::roundToInt (value ("theme")) == i, [this, i] { setParam ("theme", (float) i); });

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (themeButton));
    }

    void showSourceMenu()
    {
        if (plugin == nullptr)
            return;

        juce::PopupMenu m;
        const auto current = plugin->getSidechainTrackName();
        m.addItem ("Interne (le son de cette piste)", true, current.isEmpty(), [this] { plugin->setSidechainTrack ({}); refreshAll(); });
        m.addSeparator();
        m.addSectionHeader ("Externe : une autre piste commande la compression");

        const auto choices = plugin->getSidechainChoices();

        for (auto& c : choices)
            m.addItem (c, true, c == current, [this, c] { plugin->setSidechainTrack (c); refreshAll(); });

        if (choices.isEmpty())
            m.addItem ("(aucune autre piste audio)", false, false, [] {});

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sourceButton));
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
        // Seulement une fois la fenêtre posée à l'écran (premier tic du minuteur, ou clic) : changer « au-dessus »
        // pendant que la fenêtre s'ouvre la recrée avant qu'elle ait sa taille (fenêtre 128 x 128 sur Mac).
        if (auto* top = getTopLevelComponent(); top != nullptr && top != this && top->isOnDesktop())
            top->setAlwaysOnTop (isPinned());
    }

    void cycleDisplayRange()
    {
        const float ranges[] = { 12.0f, 24.0f, 36.0f, 48.0f, 60.0f };
        float next = ranges[0];

        for (auto r : ranges)
            if (r > displayRange + 0.5f)
            {
                next = r;
                break;
            }

        displayRange = next;

        if (plugin != nullptr)
            plugin->setWindowProperty ("displayRange", displayRange);

        repaint();
    }

    void setSidechainOpen (bool open)
    {
        sidechainOpen = open;

        if (plugin != nullptr)
            plugin->setWindowProperty ("sidechainOpen", open);

        for (auto* c : { (juce::Component*) scHpf, (juce::Component*) link, (juce::Component*) detection,
                         (juce::Component*) stereoMode, (juce::Component*) sourceButton })
            c->setVisible (open);

        resized();
        repaint();
    }

    void showHelp()
    {
        const juce::String text =
            "Écran : glisser la ligne pointillée = seuil ; molette sur l'écran = ratio ; double-clic = seuil par défaut. "
            "Gris : la voix qui arrive. Rouge : la réduction qui descend. Vert : la courbe entrée / sortie.\n\n"
            "Boutons : glisser ou molette (Maj = fin), double-clic = valeur par défaut, clic droit = menu. "
            "Cliquer sur AUTO allume le relâchement ou la compensation automatique.\n\n"
            "Raccourcis (fenêtre active) : 1 à 9 et 0 = thème de couleur ; flèches gauche / droite = réglage précédent / suivant ; "
            "flèches haut / bas = style ; A = A/B ; B = contourner ; S = sidechain ; E = écouter le sidechain ; "
            "P = épingler ; H = cette aide ; Ctrl+Z / Ctrl+Maj+Z = annuler / rétablir.\n\n"
            "Styles : Clean (transparent), Classic (rond), Opto (doux, longue queue), Vocal (nivelle la voix, ignore les graves), "
            "Mastering (discret), Bus (colle), Punch (laisse passer l'attaque), Pumping (ça pompe), Smooth (le plus doux)."_fr;

        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Comp Pro : aide", text, "OK", this);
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

            return true;
        }

        if (mods.isCommandDown() || mods.isAltDown())
            return false;

        if (c >= '0' && c <= '9')
        {
            setParam ("theme", (float) (c == '0' ? 9 : c - '1'));
            return true;
        }

        if (key.isKeyCode (juce::KeyPress::leftKey))   { stepPreset (-1); return true; }
        if (key.isKeyCode (juce::KeyPress::rightKey))  { stepPreset (1); return true; }
        if (key.isKeyCode (juce::KeyPress::upKey))     { stepStyle (-1); return true; }
        if (key.isKeyCode (juce::KeyPress::downKey))   { stepStyle (1); return true; }

        switch (juce::CharacterFunctions::toLowerCase (c))
        {
            case 'a':   switchAB(); return true;
            case 'b':   host.setBypassed (! host.isBypassed()); refreshAll(); return true;
            case 's':   setSidechainOpen (! sidechainOpen); return true;
            case 'e':   toggle ("scListen"); return true;
            case 'p':   setPinned (! isPinned()); return true;
            case 'h':   showHelp(); return true;
            default:    break;
        }

        return false;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();

        if (screen.contains (e.getPosition()))
        {
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addItem ("Seuil par défaut"_fr, [this] { setParam ("threshold", host.getParam ("threshold")->getSpec().def); });
                m.addItem (curveShown ? "Cacher la courbe entrée / sortie"_fr : "Montrer la courbe entrée / sortie"_fr, [this] { curveShown = ! curveShown; repaint(); });
                juce::PopupMenu themes;

                for (int i = 0; i < CompPro::getNumThemes(); ++i)
                    themes.addItem (CompPro::getTheme (i).name, true, juce::roundToInt (value ("theme")) == i, [this, i] { setParam ("theme", (float) i); });

                m.addSubMenu ("Thème de couleur"_fr, themes);
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
                return;
            }

            if (curveTab.contains (e.getPosition()))
            {
                curveShown = ! curveShown;
                repaint();
                return;
            }

            draggingThreshold = true;
            host.getParam ("threshold")->beginGesture();
            mouseDrag (e);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! draggingThreshold)
            return;

        auto* p = host.getParam ("threshold");
        const float db = -displayRange * juce::jlimit (0.0f, 1.0f, (float) (e.position.y - scale.getY()) / (float) scale.getHeight());
        p->set (juce::jlimit (p->getSpec().min, p->getSpec().max, e.mods.isShiftDown() ? std::round (db * 10.0f) / 10.0f : std::round (db * 2.0f) / 2.0f));
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (draggingThreshold)
        {
            draggingThreshold = false;
            host.getParam ("threshold")->endGesture();
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (screen.contains (e.getPosition()) && ! curveTab.contains (e.getPosition()))
            setParam ("threshold", host.getParam ("threshold")->getSpec().def);
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! screen.contains (e.getPosition()))
            return;

        auto* p = host.getParam ("ratio");
        const auto range = p->getSpec().getRange();
        gesture (*p, range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (p->get()) + (w.deltaY + w.deltaX) * 0.05f)));
    }

    //==============================================================================
    void resized() override
    {
        auto r = getLocalBounds();
        header = r.removeFromTop (54);
        bottomBar = r.removeFromBottom (30);
        meters = r.removeFromRight (96);
        screen = r;

        // En-tête
        {
            auto h = header.reduced (8, 10);
            logoArea = h.removeFromLeft (230);
            pinButton->setBounds (h.removeFromRight (34));
            helpButton->setBounds (h.removeFromRight (56));
            themeButton->setBounds (h.removeFromRight (40));
            h.removeFromRight (6);
            undoButton->setBounds (h.removeFromLeft (34));
            redoButton->setBounds (h.removeFromLeft (34));
            h.removeFromLeft (14);
            abButton->setBounds (h.removeFromLeft (46));
            copyButton->setBounds (h.removeFromLeft (64));
            h.removeFromLeft (10);
            prevButton->setBounds (h.removeFromLeft (28));
            nextButton->setBounds (h.removeFromRight (28));
            presetButton->setBounds (h);
        }

        // Vumètres à droite
        displayRangeButton->setBounds (meters.getX() + 6, meters.getBottom() - 30, meters.getWidth() - 12, 24);

        // Barre du bas
        {
            auto b = bottomBar.reduced (8, 3);
            bypassButton->setBounds (b.removeFromLeft (110));
            outputKnob->setBounds (b.removeFromRight (90));
            inputKnob->setBounds (b.removeFromRight (90));
            statusArea = b;
        }

        // Les boutons recouvrent le bas de l'écran (comme sur la maquette)
        auto controls = screen.withTrimmedTop (screen.getHeight() - (sidechainOpen ? 300 : 220));
        controlsTop = controls.getY();
        auto sc = sidechainOpen ? controls.removeFromBottom (80) : juce::Rectangle<int>();
        auto small = controls.removeFromBottom (48);
        auto big = controls;
        const int w = screen.getWidth();
        const int col = w / 7;

        auto place = [&] (juce::Component& c, int index, int size, int yOffset = 0)
        {
            const int cx = screen.getX() + col / 2 + index * col + col / 4;
            c.setBounds (juce::Rectangle<int> (juce::jmax (size, 150), size + 30).withCentre ({ cx, big.getCentreY() + yOffset }));
        };

        place (*threshold, 0, 110);
        place (*ratio, 1, 100);
        place (*attack, 3, 100);
        place (*release, 4, 100);
        place (*makeup, 5, 66, -40);
        place (*mix, 5, 56, 52);

        const int styleX = screen.getX() + col / 2 + 2 * col + col / 4;
        styleButton->setBounds (juce::Rectangle<int> (120, 34).withCentre ({ styleX, big.getCentreY() + 20 }));
        sidechainButton->setBounds (juce::Rectangle<int> (120, 24).withCentre ({ styleX, small.getCentreY() + 4 }));
        listenButton->setBounds (threshold->getX() - 6, threshold->getY() + 2, 28, 28);

        auto smallSlot = [&] (juce::Component& c, int index)
        {
            const int cx = screen.getX() + col / 2 + index * col + col / 4;
            c.setBounds (juce::Rectangle<int> (juce::jmin (130, col - 12), 44).withCentre ({ cx, small.getCentreY() }));
        };

        smallSlot (*knee, 0);
        smallSlot (*range, 1);
        smallSlot (*lookahead, 3);
        smallSlot (*hold, 4);

        if (sidechainOpen)
        {
            auto s = sc.reduced (16, 8);
            sidechainPanel = sc;
            const int sw = s.getWidth() / 5;
            sourceButton->setBounds (s.removeFromLeft (sw).withSizeKeepingCentre (sw - 10, 30));
            scHpf->setBounds (s.removeFromLeft (sw).withSizeKeepingCentre (sw - 10, 46));
            detection->setBounds (s.removeFromLeft (sw).withSizeKeepingCentre (sw - 16, 40));
            link->setBounds (s.removeFromLeft (sw).withSizeKeepingCentre (sw - 10, 46));
            stereoMode->setBounds (s.withSizeKeepingCentre (sw - 16, 40));
        }
        else
        {
            sidechainPanel = {};
        }

        // L'échelle de l'écran (0 dB en haut, -échelle en bas), au-dessus des boutons
        scale = screen.withTrimmedTop (14).withTrimmedBottom (14).withTrimmedRight (34);
        curveArea = scale.withWidth (juce::jmin (scale.getHeight(), scale.getWidth() / 2));
        curveTab = juce::Rectangle<int> (18, 90).withCentre ({ curveArea.getRight() + 9, curveArea.getCentreY() - 60 });
    }

    //==============================================================================
    float yFor (float db) const
    {
        return (float) scale.getY() + juce::jlimit (0.0f, 1.0f, -db / displayRange) * (float) scale.getHeight();
    }

    void paint (juce::Graphics& g) override
    {
        auto& t = theme();
        g.fillAll (t.background);

        paintScreen (g, t);
        paintHeader (g, t);
        paintMeters (g, t);

        // Barre du bas
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (bottomBar);
        g.setColour (Theme::border);
        g.drawHorizontalLine (bottomBar.getY(), 0.0f, (float) getWidth());
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::textDim);

        const int la = juce::roundToInt (value ("lookahead") * 10.0f);
        juce::String status = "Lookahead : " + (la > 0 ? juce::String ("Oui (") + commaNumber (la / 10.0f, 1) + " ms)" : juce::String ("Non"));
        status << "     Style : " << CompPro::getStyleNames()[juce::roundToInt (value ("style"))];
        status << "     Mélange : "_fr << juce::roundToInt (value ("mix")) << " %";
        status << "     " << currentSlot();

        if (flashTicks > 0)
            status << "     " << flash;

        g.drawText (status, statusArea.reduced (8, 0), juce::Justification::centredLeft, true);
    }

    void paintHeader (juce::Graphics& g, const CompPro::ThemeColours& t)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1e22), 0.0f, 0.0f, t.background, 0.0f, (float) header.getBottom(), false));
        g.fillRect (header);

        auto l = logoArea;

        if (logo.isNull())
            logo = juce::ImageCache::getFromMemory (DocArtData::icon_png, DocArtData::icon_pngSize);

        auto icon = l.removeFromLeft (40).withSizeKeepingCentre (38, 38);
        g.drawImage (logo, icon.toFloat(), juce::RectanglePlacement::centred);
        l.removeFromLeft (8);

        g.setColour (Theme::gold.withAlpha (0.75f));
        g.setFont (Theme::font (9.5f, true).withExtraKerningFactor (0.45f));
        g.drawText ("DOC ART STUDIO", l.removeFromTop (12), juce::Justification::centredLeft, false);

        // « Comp Pro » en or (dégradé, penché)
        g.setGradientFill (juce::ColourGradient (Theme::goldBright, (float) l.getX(), (float) l.getY(), Theme::goldDim,
                                                 (float) l.getX(), (float) l.getBottom(), false));
        g.setFont (Theme::font (25.0f, true).italicised());
        g.drawText ("Comp Pro", l, juce::Justification::centredLeft, false);

        // A / B : la lettre allumée
        abButton->setText (currentSlot() == "A" ? "A / b" : "a / B");
        auto name = presetName();
        presetButton->setText (name.isNotEmpty() ? name : juce::String ("Réglages d'usine"_fr));
        themeButton->setText (CompPro::getTheme (juce::roundToInt (value ("theme"))).name.substring (0, 1));
        styleButton->setText (CompPro::getStyleNames()[juce::roundToInt (value ("style"))]);
        displayRangeButton->setText (juce::String (juce::roundToInt (displayRange)) + " dB");

        if (plugin != nullptr)
        {
            const auto source = plugin->getSidechainTrackName();
            sourceButton->setText (source.isEmpty() ? juce::String ("Source : interne") : "Source : " + source);
            undoButton->setEnabled (plugin->edit.getUndoManager().canUndo());
            redoButton->setEnabled (plugin->edit.getUndoManager().canRedo());
        }

        // Le point de couleur du thème
        g.setColour (t.accent);
        g.fillEllipse (themeButton->getBounds().toFloat().withSizeKeepingCentre (8.0f, 8.0f).translated (12.0f, -9.0f));
    }

    void paintScreen (juce::Graphics& g, const CompPro::ThemeColours& t)
    {
        g.setGradientFill (juce::ColourGradient (t.background.brighter (0.08f), (float) screen.getCentreX(), (float) screen.getY(),
                                                 t.background.darker (0.3f), (float) screen.getCentreX(), (float) screen.getBottom(), false));
        g.fillRect (screen);

        // Grille et échelle en dB (de 3 en 3, ou plus selon l'échelle)
        const float step = displayRange <= 24.0f ? 3.0f : (displayRange <= 36.0f ? 3.0f : 6.0f);
        g.setFont (Theme::font (11.0f));

        for (float db = 0.0f; db >= -displayRange - 0.01f; db -= step)
        {
            const float y = yFor (db);
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.drawHorizontalLine ((int) y, (float) screen.getX(), (float) scale.getRight());
            g.setColour (Theme::textDim);
            g.drawText (db == 0.0f ? juce::String ("0") : juce::String (juce::roundToInt (db)),
                        juce::Rectangle<int> (scale.getRight() + 2, (int) y - 7, 30, 14), juce::Justification::centredLeft, false);
        }

        // L'historique : l'onde qui arrive (gris), la sortie (plus clair), la réduction (rouge, depuis le haut)
        const int w = scale.getWidth();
        const int count = juce::jmin (filled, w, historySize);

        if (count > 1)
        {
            juce::Path in, out, gr;
            const float bottom = (float) scale.getBottom();

            for (int i = 0; i < count; ++i)
            {
                const int idx = (historyPos - count + i + historySize * 2) % historySize;
                const float x = (float) (scale.getRight() - count + i);
                const float yi = yFor (juce::jmax (-displayRange, historyIn[(size_t) idx]));
                const float yo = yFor (juce::jmax (-displayRange, historyOut[(size_t) idx]));
                const float yg = yFor (juce::jmax (-displayRange, historyGr[(size_t) idx]));

                if (i == 0)
                {
                    in.startNewSubPath (x, bottom);
                    in.lineTo (x, yi);
                    out.startNewSubPath (x, yo);
                    gr.startNewSubPath (x, yg);
                }
                else
                {
                    in.lineTo (x, yi);
                    out.lineTo (x, yo);
                    gr.lineTo (x, yg);
                }
            }

            in.lineTo ((float) scale.getRight(), bottom);
            in.closeSubPath();
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.fillPath (in);
            g.setColour (juce::Colours::white.withAlpha (0.38f));
            g.strokePath (in, juce::PathStrokeType (1.0f));
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.strokePath (out, juce::PathStrokeType (1.0f));
            g.setColour (t.reduction);
            g.strokePath (gr, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Le seuil : une ligne pointillée qu'on glisse
        const float ty = yFor (value ("threshold"));
        const float dashes[] = { 6.0f, 5.0f };
        g.setColour (t.accent.withAlpha (draggingThreshold ? 0.95f : 0.6f));
        g.drawDashedLine ({ (float) screen.getX(), ty, (float) scale.getRight(), ty }, dashes, 2, 1.2f);
        // Le nom sur la ligne, seulement au-dessus des boutons (sinon le bouton SEUIL l'affiche déjà, sans rien superposer)
        if (ty - 16.0f > (float) scale.getY() && ty < (float) controlsTop - 4.0f)
        {
            g.setFont (Theme::font (11.0f, true));
            g.drawText ("SEUIL " + host.getParam ("threshold")->getText(), scale.getX() + 8, (int) ty - 16, 160, 14,
                        juce::Justification::centredLeft, false);
        }

        // La courbe entrée / sortie (verte), sur un carré à gauche, et l'onglet pour la cacher
        if (curveShown)
        {
            std::vector<float> p (host.getDescriptor().params.size());

            for (size_t i = 0; i < p.size(); ++i)
                p[i] = host.getParam (host.getDescriptor().params[i].id)->get();

            juce::Path curve;
            const auto area = curveArea.toFloat();

            for (int i = 0; i <= 120; ++i)
            {
                const float inDb = -displayRange + displayRange * (float) i / 120.0f;
                const float outDb = CompPro::transfer (p.data(), inDb);
                const float x = area.getX() + area.getWidth() * (float) i / 120.0f;
                const float y = yFor (juce::jlimit (-displayRange, 0.0f, outDb));
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }

            g.setColour (t.curve.withAlpha (0.25f));
            g.strokePath (curve, juce::PathStrokeType (6.0f));
            g.setColour (t.curve);
            g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawVerticalLine (curveArea.getRight(), (float) scale.getY(), (float) scale.getBottom());
        }

        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (curveTab.toFloat(), 5.0f);
        g.setColour (Theme::textDim);
        g.setFont (Theme::font (10.5f, true));
        g.addTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, (float) curveTab.getCentreX(), (float) curveTab.getCentreY()));
        g.drawText (curveShown ? "COURBE <<" : "COURBE >>", curveTab.withSizeKeepingCentre (90, 18), juce::Justification::centred, false);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, (float) curveTab.getCentreX(), (float) curveTab.getCentreY()));

        // Le panneau sidechain
        if (! sidechainPanel.isEmpty())
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (sidechainPanel.reduced (8, 2).toFloat(), 8.0f);
            g.setColour (t.accent.withAlpha (0.35f));
            g.drawRoundedRectangle (sidechainPanel.reduced (8, 2).toFloat(), 8.0f, 1.0f);

            if (plugin != nullptr && plugin->getSidechainTrackName().isNotEmpty() && ! plugin->isSidechainConnected())
            {
                g.setColour (Theme::textDim);
                g.setFont (Theme::font (10.5f));
                g.drawText ("(branché à la prochaine lecture)"_fr, sidechainPanel.reduced (24, 4).removeFromBottom (12),
                            juce::Justification::centredLeft, false);
            }
        }

        if (host.isBypassed())
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRect (screen);
            g.setColour (t.accent);
            g.setFont (Theme::font (16.0f, true));
            g.drawText ("CONTOURNÉ"_fr, screen.withHeight (60).translated (0, 40), juce::Justification::centred, false);
        }
    }

    void paintMeters (juce::Graphics& g, const CompPro::ThemeColours& t)
    {
        auto m = meters.reduced (8, 0).withTrimmedTop (30).withTrimmedBottom (40);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (meters);

        const float barW = 9.0f;
        auto bar = [&] (int index, float db, float holdDb, juce::Colour c)
        {
            auto r = juce::Rectangle<float> ((float) m.getX() + index * (barW + 3.0f) + (index >= 2 ? 6.0f : 0.0f), (float) m.getY(), barW, (float) m.getHeight());
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRect (r);
            const float y = meterY (db, r, -60.0f, 0.0f);
            g.setGradientFill (juce::ColourGradient (Theme::meterRed, r.getX(), r.getY(), c, r.getX(), r.getBottom(), false));
            g.fillRect (r.withTop (y));
            g.setColour (Theme::meterYellow);
            g.fillRect (r.getX(), meterY (holdDb, r, -60.0f, 0.0f) - 1.0f, r.getWidth(), 2.0f);
        };

        // Réduction : barre rouge depuis le haut
        {
            auto r = juce::Rectangle<float> ((float) m.getX(), (float) m.getY(), barW, (float) m.getHeight());
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRect (r);
            g.setColour (t.reduction);
            g.fillRect (r.withHeight (r.getHeight() * juce::jlimit (0.0f, 1.0f, reductionShown / displayRange)));
        }

        bar (1, inDb, inHold, Theme::meterGreen);
        bar (2, outDb, outHold, Theme::meterGreen);

        g.setFont (Theme::font (10.5f));
        g.setColour (Theme::textDim);
        auto labels = meters.reduced (4, 0).removeFromTop (28);
        auto third = labels.getWidth() / 3;
        g.drawText (commaNumber (-reductionHold, 1), labels.removeFromLeft (third), juce::Justification::centred, false);
        g.drawText (inHold > -59.0f ? commaNumber (inHold, 1) : juce::String ("-inf"), labels.removeFromLeft (third), juce::Justification::centred, false);
        g.drawText (outHold > -59.0f ? commaNumber (outHold, 1) : juce::String ("-inf"), labels, juce::Justification::centred, false);
        g.setFont (Theme::font (9.0f, true));
        auto names = juce::Rectangle<int> (meters.getX() + 4, m.getBottom() + 2, meters.getWidth() - 8, 10);
        third = names.getWidth() / 3;
        g.drawText ("RÉD."_fr, names.removeFromLeft (third), juce::Justification::centred, false);
        g.drawText ("ENT."_fr, names.removeFromLeft (third), juce::Justification::centred, false);
        g.drawText ("SORT.", names, juce::Justification::centred, false);
    }

    //==============================================================================
    void timerCallback() override
    {
        // Les trames du son : entrée, sortie, réduction
        if (auto* fifo = host.getAnalyzer())
        {
            float frame[CompPro::frameValues * 64];
            int got;

            while ((got = fifo->pull (frame, (int) std::size (frame))) > 0)
            {
                for (int i = 0; i + CompPro::frameValues <= got; i += CompPro::frameValues)
                {
                    historyIn[(size_t) historyPos] = frame[i];
                    historyOut[(size_t) historyPos] = frame[i + 1];
                    historyGr[(size_t) historyPos] = frame[i + 2];
                    historyPos = (historyPos + 1) % historySize;
                    filled = juce::jmin (historySize, filled + 1);
                }
            }
        }

        auto& meters = host.getMeters();
        const float in = gainToDb (juce::jmax (Meters::take (meters.in[0]), Meters::take (meters.in[1])));
        const float out = gainToDb (juce::jmax (Meters::take (meters.out[0]), Meters::take (meters.out[1])));
        const float red = Meters::take (meters.reduction);
        inDb = juce::jmax (in, inDb - 1.5f);
        outDb = juce::jmax (out, outDb - 1.5f);
        reductionShown = juce::jmax (red, reductionShown * 0.85f);
        inHold = juce::jmax (inHold, in);
        outHold = juce::jmax (outHold, out);
        reductionHold = juce::jmax (reductionHold, red);

        if (flashTicks > 0)
            --flashTicks;

        // La fenêtre du studio se met « toujours devant » après nous : l'épingle choisie passe ensuite
        if (! pinApplied)
            if (auto* top = getTopLevelComponent(); top != nullptr && top != this && top->isOnDesktop() && top->isShowing())
            {
                applyPin();
                pinApplied = true;
            }

        for (auto* r : refreshables)
            r->refresh();

        repaint();
    }

    void refreshAll()
    {
        for (auto* r : refreshables)
            r->refresh();

        repaint();
    }

    // Pour les tests
    juce::Component* findChild (const juce::String& name) const
    {
        for (auto* c : getChildren())
            if (c->getName() == name)
                return c;

        return nullptr;
    }

    void resetPeakHolds()      { inHold = outHold = -100.0f; reductionHold = 0.0f; }
    float getReductionHold() const     { return reductionHold; }
    int getHistoryFilled() const       { return filled; }
    bool sidechainOpenState() const    { return sidechainOpen; }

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

    FlatButton* makeButton (const juce::String& text, std::function<void()> click, std::function<bool()> on = {})
    {
        auto* b = make<FlatButton> (*this, text);
        b->onClick = [this, click] { click(); refreshAll(); };
        b->isOn = std::move (on);
        b->setName (text);
        return b;
    }

    EditorHost& host;
    NativePlugin* plugin = nullptr;
    juce::OwnedArray<juce::Component> owned;
    std::vector<Refreshable*> refreshables;

    CompKnob* threshold = nullptr, * ratio = nullptr, * attack = nullptr, * release = nullptr, * makeup = nullptr, * mix = nullptr;
    ArcSlider* knee = nullptr, * range = nullptr, * lookahead = nullptr, * hold = nullptr, * scHpf = nullptr, * link = nullptr;
    ArcSlider* inputKnob = nullptr, * outputKnob = nullptr;
    ChoiceBox* detection = nullptr, * stereoMode = nullptr;
    FlatButton* listenButton = nullptr, * styleButton = nullptr, * sidechainButton = nullptr, * sourceButton = nullptr;
    FlatButton* undoButton = nullptr, * redoButton = nullptr, * abButton = nullptr, * copyButton = nullptr;
    FlatButton* prevButton = nullptr, * nextButton = nullptr, * presetButton = nullptr, * themeButton = nullptr;
    FlatButton* helpButton = nullptr, * pinButton = nullptr, * bypassButton = nullptr, * displayRangeButton = nullptr;

    juce::Rectangle<int> header, bottomBar, meters, screen, scale, curveArea, curveTab, logoArea, statusArea, sidechainPanel;
    juce::Image logo;
    std::vector<float> historyIn = std::vector<float> (historySize, -120.0f), historyOut = std::vector<float> (historySize, -120.0f),
                       historyGr = std::vector<float> (historySize, 0.0f);
    int historyPos = 0, filled = 0, flashTicks = 0;
    juce::String flash;
    float displayRange = 36.0f, inDb = -100.0f, outDb = -100.0f, reductionShown = 0.0f;
    float inHold = -100.0f, outHold = -100.0f, reductionHold = 0.0f;
    bool sidechainOpen = false, curveShown = true, draggingThreshold = false, pinApplied = false;
    int controlsTop = 0;

};

std::unique_ptr<juce::Component> createCompProEditor (EditorHost& host)
{
    return std::make_unique<CompProEditor> (host);
}

//==============================================================================
/** Pour le test automatique : les actions de la fenêtre, sans souris. */
namespace CompPro
{
    bool editorAction (juce::Component& editor, const juce::String& action)
    {
        auto* e = dynamic_cast<CompProEditor*> (&editor);

        if (e == nullptr)
            return false;

        if (action == "ab")             e->switchAB();
        else if (action == "copy")      e->copyAB();
        else if (action == "next")      e->stepPreset (1);
        else if (action == "prev")      e->stepPreset (-1);
        else if (action == "pin")       e->setPinned (! e->isPinned());
        else if (action == "sidechain") e->setSidechainOpen (! e->sidechainOpenState());
        else if (action == "paint")     { auto img = e->createComponentSnapshot (e->getLocalBounds()); return img.isValid(); }
        else if (action.startsWith ("key:"))
            return e->keyPressed (juce::KeyPress (action.getLastCharacter(), {}, action.getLastCharacter()));
        else
            return false;

        return true;
    }

    juce::String editorState (juce::Component& editor, const juce::String& what)
    {
        auto* e = dynamic_cast<CompProEditor*> (&editor);

        if (e == nullptr)
            return {};

        if (what == "slot")        return e->currentSlot();
        if (what == "preset")      return e->presetName();
        if (what == "pinned")      return e->isPinned() ? "1" : "0";
        if (what == "sidechain")   return e->sidechainOpenState() ? "1" : "0";
        if (what == "history")     return juce::String (e->getHistoryFilled());
        if (what == "accent")      return e->theme().accent.toDisplayString (false);
        return {};
    }
}

} // namespace Fx
