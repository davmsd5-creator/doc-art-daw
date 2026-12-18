#pragma once

#include "DocArtCommon.h"

//==============================================================================
// Le look DOC ART STUDIO : noir profond, panneaux graphite et touches d'or.
//==============================================================================
namespace Theme
{
    inline const juce::Colour bg            { 0xff0f1012 };   // fond général
    inline const juce::Colour surface1      { 0xff16171a };   // panneaux
    inline const juce::Colour surface2      { 0xff1e1f23 };   // en-têtes
    inline const juce::Colour surface3      { 0xff292a2f };   // boutons
    inline const juce::Colour surface4      { 0xff34363c };   // survol
    inline const juce::Colour border        { 0xff2c2e33 };
    inline const juce::Colour lane          { 0xff131416 };   // fond des pistes
    inline const juce::Colour laneSelected  { 0xff1b1c20 };
    inline const juce::Colour text          { 0xffece9e3 };
    inline const juce::Colour textDim       { 0xff9c998f };
    inline const juce::Colour textFaint     { 0xff66645e };
    inline const juce::Colour gold          { 0xffe2a52b };
    inline const juce::Colour goldBright    { 0xfff6c453 };
    inline const juce::Colour goldDim       { 0xff8a6418 };
    inline const juce::Colour record        { 0xffe5484d };
    inline const juce::Colour play          { 0xff3dd68c };
    inline const juce::Colour mute          { 0xffe58a2b };
    inline const juce::Colour solo          { 0xfff2d024 };
    inline const juce::Colour monitor       { 0xff3da9f5 };
    inline const juce::Colour automation    { 0xff4fd1c5 };   // courbes d'automation
    inline const juce::Colour meterGreen    { 0xff3dd68c };
    inline const juce::Colour meterYellow   { 0xfff2d024 };
    inline const juce::Colour meterRed      { 0xffe5484d };

    /** Couleurs proposées pour les pistes. */
    inline juce::Colour trackColour (int index)
    {
        static const juce::uint32 palette[] = { 0xffe2a52b, 0xff3da9f5, 0xff3dd68c, 0xffe5484d,
                                                0xffb37feb, 0xfff07ac8, 0xff32c8c8, 0xfff08c3a };
        return juce::Colour (palette[(size_t) (index < 0 ? 0 : index) % std::size (palette)]);
    }

    inline juce::StringArray trackColourNames()
    {
        return { "Or", "Bleu", "Vert", "Rouge", "Violet", "Rose", "Turquoise", "Orange" };
    }

    //==============================================================================
    // Polices Inter (licence SIL OFL, voir Resources/fonts/OFL.txt)
    inline juce::Typeface::Ptr regularTypeface()
    {
        static juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor (DocArtData::InterRegular_otf,
                                                                                 (size_t) DocArtData::InterRegular_otfSize);
        return tf;
    }

    inline juce::Typeface::Ptr semiboldTypeface()
    {
        static juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor (DocArtData::InterSemiBold_otf,
                                                                                 (size_t) DocArtData::InterSemiBold_otfSize);
        return tf;
    }

    inline juce::Font font (float height, bool semibold = false)
    {
        auto tf = semibold ? semiboldTypeface() : regularTypeface();

        if (tf != nullptr)
            return juce::Font (juce::FontOptions (tf).withHeight (height));

        return juce::Font (juce::FontOptions (height, semibold ? juce::Font::bold : juce::Font::plain));
    }

    /** Petit texte en capitales, pour les titres de zones. */
    inline juce::Font captionFont()  { return font (10.5f, true).withExtraKerningFactor (0.06f); }
}

//==============================================================================
// Icônes vectorielles (dessinées dans un carré de 24 x 24)
//==============================================================================
namespace Icons
{
    inline juce::Path stroked (const juce::Path& p, float thickness = 2.0f)
    {
        juce::Path out;
        juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (out, p);
        return out;
    }

    inline juce::Path play()
    {
        juce::Path p;
        p.addTriangle (7.0f, 4.5f, 7.0f, 19.5f, 19.5f, 12.0f);
        return p;
    }

    inline juce::Path stop()
    {
        juce::Path p;
        p.addRoundedRectangle (6.0f, 6.0f, 12.0f, 12.0f, 1.5f);
        return p;
    }

    inline juce::Path record()
    {
        juce::Path p;
        p.addEllipse (5.5f, 5.5f, 13.0f, 13.0f);
        return p;
    }

    inline juce::Path toStart()
    {
        juce::Path p;
        p.addRectangle (5.0f, 6.0f, 2.5f, 12.0f);
        p.addTriangle (19.0f, 6.0f, 19.0f, 18.0f, 8.5f, 12.0f);
        return p;
    }

    inline juce::Path loop()
    {
        juce::Path p;
        p.startNewSubPath (5.0f, 13.0f);
        p.lineTo (5.0f, 10.0f);
        p.quadraticTo (5.0f, 7.0f, 8.0f, 7.0f);
        p.lineTo (17.0f, 7.0f);
        p.startNewSubPath (19.0f, 11.0f);
        p.lineTo (19.0f, 14.0f);
        p.quadraticTo (19.0f, 17.0f, 16.0f, 17.0f);
        p.lineTo (7.0f, 17.0f);
        auto out = stroked (p, 2.0f);
        out.addTriangle (16.0f, 3.8f, 16.0f, 10.2f, 20.5f, 7.0f);
        out.addTriangle (8.0f, 13.8f, 8.0f, 20.2f, 3.5f, 17.0f);
        return out;
    }

    inline juce::Path metronome()
    {
        juce::Path p;
        p.startNewSubPath (9.0f, 4.0f);
        p.lineTo (15.0f, 4.0f);
        p.lineTo (19.0f, 20.0f);
        p.lineTo (5.0f, 20.0f);
        p.closeSubPath();
        auto out = stroked (p, 1.8f);
        juce::Path arm;
        arm.startNewSubPath (12.0f, 16.0f);
        arm.lineTo (17.5f, 7.0f);
        out.addPath (stroked (arm, 1.8f));
        out.addEllipse (10.5f, 14.5f, 3.0f, 3.0f);
        return out;
    }

    inline juce::Path plus()
    {
        juce::Path p;
        p.startNewSubPath (12.0f, 5.0f);  p.lineTo (12.0f, 19.0f);
        p.startNewSubPath (5.0f, 12.0f);  p.lineTo (19.0f, 12.0f);
        return stroked (p, 2.2f);
    }

    inline juce::Path minus()
    {
        juce::Path p;
        p.startNewSubPath (5.0f, 12.0f);  p.lineTo (19.0f, 12.0f);
        return stroked (p, 2.2f);
    }

    inline juce::Path importAudio()
    {
        juce::Path p;
        p.startNewSubPath (12.0f, 3.5f);  p.lineTo (12.0f, 14.0f);
        p.startNewSubPath (7.5f, 10.0f);  p.lineTo (12.0f, 14.5f);  p.lineTo (16.5f, 10.0f);
        p.startNewSubPath (4.5f, 15.0f);  p.lineTo (4.5f, 19.5f);  p.lineTo (19.5f, 19.5f);  p.lineTo (19.5f, 15.0f);
        return stroked (p, 2.0f);
    }

    inline juce::Path exportAudio()
    {
        juce::Path p;
        p.startNewSubPath (12.0f, 14.5f); p.lineTo (12.0f, 4.0f);
        p.startNewSubPath (7.5f, 8.0f);   p.lineTo (12.0f, 3.5f);  p.lineTo (16.5f, 8.0f);
        p.startNewSubPath (4.5f, 15.0f);  p.lineTo (4.5f, 19.5f);  p.lineTo (19.5f, 19.5f);  p.lineTo (19.5f, 15.0f);
        return stroked (p, 2.0f);
    }

    inline juce::Path mixer()
    {
        juce::Path p;
        for (auto x : { 6.0f, 12.0f, 18.0f })
        {
            p.startNewSubPath (x, 4.0f);
            p.lineTo (x, 20.0f);
        }
        auto out = stroked (p, 1.6f);
        out.addRoundedRectangle (3.5f, 13.0f, 5.0f, 3.5f, 1.0f);
        out.addRoundedRectangle (9.5f, 6.5f, 5.0f, 3.5f, 1.0f);
        out.addRoundedRectangle (15.5f, 11.0f, 5.0f, 3.5f, 1.0f);
        return out;
    }

    /** L'inspecteur : un panneau avec sa colonne à gauche. */
    inline juce::Path inspector()
    {
        juce::Path p;
        p.addRoundedRectangle (3.5f, 4.5f, 17.0f, 15.0f, 2.0f);
        p.startNewSubPath (9.5f, 4.5f);  p.lineTo (9.5f, 19.5f);
        p.startNewSubPath (5.5f, 8.5f);  p.lineTo (7.5f, 8.5f);
        p.startNewSubPath (5.5f, 11.5f); p.lineTo (7.5f, 11.5f);
        return stroked (p, 1.6f);
    }

    inline juce::Path plug()
    {
        juce::Path p;
        p.startNewSubPath (9.0f, 3.5f);   p.lineTo (9.0f, 8.0f);
        p.startNewSubPath (15.0f, 3.5f);  p.lineTo (15.0f, 8.0f);
        p.startNewSubPath (12.0f, 16.0f); p.lineTo (12.0f, 20.5f);
        auto out = stroked (p, 2.0f);
        juce::Path body;
        body.addRoundedRectangle (6.0f, 8.0f, 12.0f, 8.5f, 3.0f);
        out.addPath (stroked (body, 2.0f));
        return out;
    }

    inline juce::Path gear()
    {
        juce::Path out;
        juce::Path ring;
        ring.addEllipse (7.0f, 7.0f, 10.0f, 10.0f);
        out.addPath (stroked (ring, 2.2f));

        for (int i = 0; i < 8; ++i)
        {
            juce::Path tooth;
            tooth.addRoundedRectangle (10.6f, 2.5f, 2.8f, 4.2f, 0.8f);
            tooth.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::twoPi * (float) i / 8.0f, 12.0f, 12.0f));
            out.addPath (tooth);
        }

        return out;
    }

    inline juce::Path magnet()
    {
        juce::Path p;
        p.startNewSubPath (6.0f, 4.0f);
        p.lineTo (6.0f, 12.0f);
        p.cubicTo (6.0f, 20.5f, 18.0f, 20.5f, 18.0f, 12.0f);
        p.lineTo (18.0f, 4.0f);
        auto out = stroked (p, 3.2f);
        out.addRectangle (3.8f, 3.5f, 4.4f, 3.0f);
        out.addRectangle (15.8f, 3.5f, 4.4f, 3.0f);
        return out;
    }

    inline juce::Path zoomIn()
    {
        juce::Path p;
        p.addEllipse (4.0f, 4.0f, 12.0f, 12.0f);
        p.startNewSubPath (14.5f, 14.5f); p.lineTo (20.0f, 20.0f);
        p.startNewSubPath (10.0f, 7.0f);  p.lineTo (10.0f, 13.0f);
        p.startNewSubPath (7.0f, 10.0f);  p.lineTo (13.0f, 10.0f);
        return stroked (p, 2.0f);
    }

    inline juce::Path zoomOut()
    {
        juce::Path p;
        p.addEllipse (4.0f, 4.0f, 12.0f, 12.0f);
        p.startNewSubPath (14.5f, 14.5f); p.lineTo (20.0f, 20.0f);
        p.startNewSubPath (7.0f, 10.0f);  p.lineTo (13.0f, 10.0f);
        return stroked (p, 2.0f);
    }

    inline juce::Path headphones()
    {
        juce::Path p;
        p.startNewSubPath (5.0f, 15.0f);
        p.lineTo (5.0f, 12.0f);
        p.cubicTo (5.0f, 3.0f, 19.0f, 3.0f, 19.0f, 12.0f);
        p.lineTo (19.0f, 15.0f);
        auto out = stroked (p, 2.0f);
        out.addRoundedRectangle (3.5f, 13.0f, 4.5f, 7.0f, 1.5f);
        out.addRoundedRectangle (16.0f, 13.0f, 4.5f, 7.0f, 1.5f);
        return out;
    }

    inline juce::Path save()
    {
        juce::Path p;
        p.startNewSubPath (5.0f, 4.5f);
        p.lineTo (16.0f, 4.5f);
        p.lineTo (19.5f, 8.0f);
        p.lineTo (19.5f, 19.5f);
        p.lineTo (4.5f, 19.5f);
        p.lineTo (4.5f, 4.5f);
        p.closeSubPath();
        auto out = stroked (p, 1.8f);
        out.addRectangle (8.0f, 5.0f, 7.0f, 4.0f);
        out.addRoundedRectangle (8.0f, 12.5f, 8.0f, 5.0f, 1.0f);
        return out;
    }

    inline juce::Path folder()
    {
        juce::Path p;
        p.startNewSubPath (3.5f, 6.0f);
        p.lineTo (9.5f, 6.0f);
        p.lineTo (11.5f, 8.0f);
        p.lineTo (20.5f, 8.0f);
        p.lineTo (20.5f, 18.5f);
        p.lineTo (3.5f, 18.5f);
        p.closeSubPath();
        return stroked (p, 1.8f);
    }

    inline juce::Path undo()
    {
        juce::Path p;
        p.startNewSubPath (8.0f, 9.0f);
        p.lineTo (15.0f, 9.0f);
        p.cubicTo (21.0f, 9.0f, 21.0f, 19.0f, 15.0f, 19.0f);
        p.lineTo (10.0f, 19.0f);
        auto out = stroked (p, 2.0f);
        out.addTriangle (9.0f, 4.5f, 9.0f, 13.5f, 3.5f, 9.0f);
        return out;
    }

    inline juce::Path redo()
    {
        auto p = undo();
        p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, 12.0f, 12.0f));
        return p;
    }

    inline juce::Path trash()
    {
        juce::Path p;
        p.startNewSubPath (4.5f, 6.5f);  p.lineTo (19.5f, 6.5f);
        p.startNewSubPath (9.5f, 6.0f);  p.lineTo (10.0f, 3.8f); p.lineTo (14.0f, 3.8f); p.lineTo (14.5f, 6.0f);
        p.startNewSubPath (6.5f, 7.0f);  p.lineTo (7.5f, 20.0f); p.lineTo (16.5f, 20.0f); p.lineTo (17.5f, 7.0f);
        return stroked (p, 1.8f);
    }
}

//==============================================================================
/** Bouton à icône (avec texte optionnel) dans le style DOC ART. */
class IconButton  : public juce::Button
{
public:
    IconButton (const juce::String& name, juce::Path iconToUse, juce::Colour onColourToUse = Theme::gold)
        : juce::Button (name), icon (std::move (iconToUse)), onColour (onColourToUse)
    {
        // Les boutons ne prennent pas le clavier : la barre d'espace reste pour la lecture
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void setIcon (juce::Path newIcon)                 { icon = std::move (newIcon); repaint(); }
    void setLabel (const juce::String& newLabel)      { label = newLabel; repaint(); }
    void setOnColour (juce::Colour c)                 { onColour = c; repaint(); }
    void setIconColourWhenOff (juce::Colour c)        { offIconColour = c; repaint(); }
    void setFlat (bool shouldBeFlat)                  { flat = shouldBeFlat; repaint(); }

    void paintButton (juce::Graphics& g, bool isHighlighted, bool isDown) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();

        juce::Colour back = flat ? juce::Colours::transparentBlack : Theme::surface3;

        if (on)
            back = onColour.withAlpha (0.20f);
        else if (isDown)
            back = Theme::surface4.brighter (0.05f);
        else if (isHighlighted)
            back = flat ? Theme::surface3 : Theme::surface4;

        if (! isEnabled())
            back = back.withMultipliedAlpha (0.5f);

        g.setColour (back);
        g.fillRoundedRectangle (r, 5.0f);

        if (on)
        {
            g.setColour (onColour.withAlpha (0.65f));
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }

        auto iconColour = on ? onColour : (offIconColour.isTransparent() ? Theme::text : offIconColour);

        if (! isEnabled())
            iconColour = iconColour.withMultipliedAlpha (0.35f);

        auto content = getLocalBounds().reduced (6, 4);
        const int iconSize = juce::jmin (content.getHeight(), 20);
        juce::Rectangle<int> iconArea;

        if (label.isEmpty())
        {
            iconArea = content.withSizeKeepingCentre (iconSize, iconSize);
        }
        else
        {
            g.setFont (Theme::font (13.0f, true));
            const int textW = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), label);
            const int total = iconSize + 6 + textW;
            auto row = content.withSizeKeepingCentre (juce::jmin (total, content.getWidth()), content.getHeight());
            iconArea = row.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize);
            row.removeFromLeft (6);
            g.setColour (isEnabled() ? (on ? onColour.brighter (0.2f) : Theme::text) : Theme::textFaint);
            g.drawText (label, row, juce::Justification::centredLeft, false);
        }

        if (! icon.isEmpty())
        {
            g.setColour (iconColour);
            g.fillPath (icon, juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                  .getTransformToFit (juce::Rectangle<float> (0.0f, 0.0f, 24.0f, 24.0f), iconArea.toFloat()));
        }
    }

private:
    juce::Path icon;
    juce::String label;
    juce::Colour onColour, offIconColour { juce::Colours::transparentBlack };
    bool flat = false;
};

//==============================================================================
/** Petit bouton carré à lettre (M, S, R...) pour les pistes. */
class LetterButton  : public juce::Button
{
public:
    LetterButton (const juce::String& letterToShow, juce::Colour onColourToUse, juce::Colour onTextColourToUse = juce::Colours::black)
        : juce::Button (letterToShow), letter (letterToShow), onColour (onColourToUse), onTextColour (onTextColourToUse)
    {
        setClickingTogglesState (false);
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void setIcon (juce::Path p)     { icon = std::move (p); repaint(); }

    void paintButton (juce::Graphics& g, bool isHighlighted, bool isDown) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();

        g.setColour (on ? onColour : (isDown ? Theme::surface4 : (isHighlighted ? Theme::surface4 : Theme::surface3)));
        g.fillRoundedRectangle (r, 3.5f);

        auto c = on ? onTextColour : Theme::textDim;

        if (! isEnabled())
            c = c.withMultipliedAlpha (0.4f);

        g.setColour (c);

        if (! icon.isEmpty())
        {
            auto area = r.reduced (r.getHeight() * 0.18f);
            g.fillPath (icon, juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                  .getTransformToFit (juce::Rectangle<float> (0.0f, 0.0f, 24.0f, 24.0f), area));
        }
        else
        {
            g.setFont (Theme::font (juce::jmin (13.0f, r.getHeight() * 0.62f), true));
            g.drawText (letter, getLocalBounds(), juce::Justification::centred, false);
        }
    }

private:
    juce::String letter;
    juce::Path icon;
    juce::Colour onColour, onTextColour;
};

//==============================================================================
/** Le "LookAndFeel" : apparence de tous les éléments standard (menus, curseurs, fenêtres...). */
class DocArtLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    DocArtLookAndFeel()
        : juce::LookAndFeel_V4 (juce::LookAndFeel_V4::ColourScheme {
              Theme::bg,          // windowBackground
              Theme::surface2,    // widgetBackground
              juce::Colour (0xff1b1c20), // menuBackground
              Theme::border,      // outline
              Theme::text,        // defaultText
              Theme::surface3,    // defaultFill
              juce::Colours::black, // highlightedText
              Theme::gold,        // highlightedFill
              Theme::text })      // menuText
    {
        if (auto tf = Theme::regularTypeface())
            setDefaultSansSerifTypeface (tf);

        setColour (juce::ResizableWindow::backgroundColourId, Theme::bg);
        setColour (juce::DocumentWindow::textColourId, Theme::text);
        setColour (juce::TextButton::buttonColourId, Theme::surface3);
        setColour (juce::TextButton::buttonOnColourId, Theme::gold);
        setColour (juce::TextButton::textColourOffId, Theme::text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        setColour (juce::ComboBox::backgroundColourId, Theme::surface3);
        setColour (juce::ComboBox::outlineColourId, Theme::border);
        setColour (juce::ComboBox::arrowColourId, Theme::gold);
        setColour (juce::ComboBox::textColourId, Theme::text);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1b1c20));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::gold.withAlpha (0.9f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
        setColour (juce::PopupMenu::textColourId, Theme::text);
        setColour (juce::PopupMenu::headerTextColourId, Theme::gold);
        setColour (juce::Label::textColourId, Theme::text);
        setColour (juce::Label::textWhenEditingColourId, Theme::text);
        setColour (juce::Label::backgroundWhenEditingColourId, Theme::bg);
        setColour (juce::Label::outlineWhenEditingColourId, Theme::gold);
        setColour (juce::TextEditor::backgroundColourId, Theme::bg);
        setColour (juce::TextEditor::textColourId, Theme::text);
        setColour (juce::TextEditor::outlineColourId, Theme::border);
        setColour (juce::TextEditor::focusedOutlineColourId, Theme::gold);
        setColour (juce::TextEditor::highlightColourId, Theme::gold.withAlpha (0.35f));
        setColour (juce::CaretComponent::caretColourId, Theme::goldBright);
        setColour (juce::Slider::thumbColourId, Theme::text);
        setColour (juce::Slider::trackColourId, Theme::gold);
        setColour (juce::Slider::backgroundColourId, Theme::surface3);
        setColour (juce::Slider::rotarySliderFillColourId, Theme::gold);
        setColour (juce::Slider::rotarySliderOutlineColourId, Theme::surface4);
        setColour (juce::Slider::textBoxTextColourId, Theme::text);
        setColour (juce::Slider::textBoxBackgroundColourId, Theme::bg);
        setColour (juce::Slider::textBoxOutlineColourId, Theme::border);
        setColour (juce::ScrollBar::thumbColourId, Theme::surface4);
        setColour (juce::ListBox::backgroundColourId, Theme::surface1);
        setColour (juce::ListBox::outlineColourId, Theme::border);
        setColour (juce::ListBox::textColourId, Theme::text);
        setColour (juce::TableHeaderComponent::backgroundColourId, Theme::surface2);
        setColour (juce::TableHeaderComponent::textColourId, Theme::text);
        setColour (juce::TableHeaderComponent::outlineColourId, Theme::border);
        setColour (juce::ToggleButton::textColourId, Theme::text);
        setColour (juce::ToggleButton::tickColourId, Theme::gold);
        setColour (juce::ToggleButton::tickDisabledColourId, Theme::textFaint);
        setColour (juce::AlertWindow::backgroundColourId, Theme::surface1);
        setColour (juce::AlertWindow::textColourId, Theme::text);
        setColour (juce::AlertWindow::outlineColourId, Theme::border);
        setColour (juce::ProgressBar::foregroundColourId, Theme::gold);
        setColour (juce::ProgressBar::backgroundColourId, Theme::surface3);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff24252a));
        setColour (juce::TooltipWindow::textColourId, Theme::text);
        setColour (juce::TooltipWindow::outlineColourId, Theme::border);
        setColour (juce::TabbedButtonBar::tabOutlineColourId, Theme::border);
        setColour (juce::TabbedButtonBar::frontOutlineColourId, Theme::gold);
        setColour (juce::TabbedComponent::backgroundColourId, Theme::surface1);
        setColour (juce::TabbedComponent::outlineColourId, Theme::border);
        setColour (juce::GroupComponent::outlineColourId, Theme::border);
        setColour (juce::GroupComponent::textColourId, Theme::textDim);
        setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, Theme::gold.withAlpha (0.8f));
        setColour (juce::FileTreeComponent::linesColourId, Theme::border);
        setColour (juce::HyperlinkButton::textColourId, Theme::goldBright);
    }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        const auto style = f.getTypefaceStyle();

        if (f.isBold() || style.containsIgnoreCase ("bold") || style.containsIgnoreCase ("semi"))
            if (auto tf = Theme::semiboldTypeface())
                return tf;

        if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()
             || f.getTypefaceName() == juce::Font::getDefaultSerifFontName())
            if (auto tf = Theme::regularTypeface())
                return tf;

        return juce::LookAndFeel_V4::getTypefaceForFont (f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return Theme::font (juce::jmin (14.0f, (float) buttonHeight * 0.55f), true);
    }

    juce::Font getPopupMenuFont() override               { return Theme::font (14.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return Theme::font (14.0f); }
    juce::Font getAlertWindowTitleFont() override         { return Theme::font (17.0f, true); }
    juce::Font getAlertWindowMessageFont() override       { return Theme::font (14.5f); }
    juce::Font getAlertWindowFont() override              { return Theme::font (14.0f); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                               bool isHighlighted, bool isDown) override
    {
        auto r = button.getLocalBounds().toFloat().reduced (0.5f);
        auto c = backgroundColour;

        if (button.getToggleState())
            c = button.findColour (juce::TextButton::buttonOnColourId);

        if (isDown)
            c = c.brighter (0.12f);
        else if (isHighlighted)
            c = c.brighter (0.07f);

        if (! button.isEnabled())
            c = c.withMultipliedAlpha (0.5f);

        g.setColour (c);
        g.fillRoundedRectangle (r, 5.0f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
        {
            juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
            return;
        }

        const bool vertical = slider.isVertical();
        auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const auto accent = slider.findColour (juce::Slider::trackColourId);

        if (vertical)
        {
            auto track = bounds.withSizeKeepingCentre (4.0f, bounds.getHeight());
            g.setColour (Theme::bg);
            g.fillRoundedRectangle (track.expanded (1.0f), 2.5f);
            auto filled = track.withTop (sliderPos);
            g.setColour (accent.withAlpha (slider.isEnabled() ? 0.85f : 0.3f));
            g.fillRoundedRectangle (filled, 2.0f);

            auto thumb = juce::Rectangle<float> (juce::jmin (30.0f, bounds.getWidth() - 2.0f), 14.0f).withCentre ({ bounds.getCentreX(), sliderPos });
            g.setColour (juce::Colour (0xff3a3c42));
            g.fillRoundedRectangle (thumb, 3.0f);
            g.setColour (Theme::text.withAlpha (0.85f));
            g.fillRect (thumb.withSizeKeepingCentre (thumb.getWidth() - 8.0f, 1.5f));
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawRoundedRectangle (thumb, 3.0f, 1.0f);
        }
        else
        {
            auto track = bounds.withSizeKeepingCentre (bounds.getWidth(), 4.0f);
            g.setColour (Theme::bg);
            g.fillRoundedRectangle (track.expanded (1.0f), 2.5f);
            auto filled = track.withRight (sliderPos);
            g.setColour (accent.withAlpha (slider.isEnabled() ? 0.85f : 0.3f));
            g.fillRoundedRectangle (filled, 2.0f);

            auto thumb = juce::Rectangle<float> (10.0f, juce::jmin (14.0f, bounds.getHeight())).withCentre ({ sliderPos, bounds.getCentreY() });
            g.setColour (Theme::text);
            g.fillRoundedRectangle (thumb, 2.5f);
        }
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider) override
    {
        auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float lineW = juce::jmin (3.0f, radius * 0.3f);
        const float arcRadius = radius - lineW * 0.5f;

        juce::Path backgroundArc;
        backgroundArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour (Theme::surface4);
        g.strokePath (backgroundArc, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Les potentiomètres de panoramique partent du centre
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float fromAngle = bipolar ? (rotaryStartAngle + rotaryEndAngle) * 0.5f : rotaryStartAngle;

        if (std::abs (angle - fromAngle) > 0.01f)
        {
            juce::Path valueArc;
            valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                    juce::jmin (fromAngle, angle), juce::jmax (fromAngle, angle), true);
            g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
            g.strokePath (valueArc, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float knobR = radius - lineW - 2.0f;
        g.setColour (juce::Colour (0xff2e3035));
        g.fillEllipse (juce::Rectangle<float> (knobR * 2.0f, knobR * 2.0f).withCentre (centre));

        juce::Path pointer;
        pointer.addRoundedRectangle (-1.0f, -knobR, 2.0f, knobR * 0.6f, 1.0f);
        g.setColour (Theme::text);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
    }

    int getDefaultScrollbarWidth() override     { return 11; }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override
    {
        g.setColour (Theme::surface1);
        g.fillRect (x, y, width, height);

        juce::Rectangle<float> thumb;

        if (isScrollbarVertical)
            thumb = juce::Rectangle<float> ((float) x + 2.0f, (float) thumbStartPosition, (float) width - 4.0f, (float) thumbSize);
        else
            thumb = juce::Rectangle<float> ((float) thumbStartPosition, (float) y + 2.0f, (float) thumbSize, (float) height - 4.0f);

        g.setColour (isMouseDown ? Theme::gold.withAlpha (0.7f) : (isMouseOver ? Theme::textFaint : Theme::surface4));
        g.fillRoundedRectangle (thumb.reduced (0.5f), 3.5f);
    }

    void drawProgressBar (juce::Graphics& g, juce::ProgressBar& bar, int width, int height,
                          double progress, const juce::String& textToShow) override
    {
        auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
        g.setColour (Theme::surface3);
        g.fillRoundedRectangle (r, 4.0f);

        if (progress >= 0.0 && progress <= 1.0)
        {
            g.setColour (Theme::gold);
            g.fillRoundedRectangle (r.withWidth (r.getWidth() * (float) progress), 4.0f);
        }

        if (textToShow.isNotEmpty())
        {
            g.setColour (Theme::text);
            g.setFont (Theme::font (13.0f, true));
            g.drawText (textToShow, r.toNearestInt(), juce::Justification::centred, false);
        }

        juce::ignoreUnused (bar);
    }
};
