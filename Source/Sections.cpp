#include "Sections.h"
#include "Dialogs.h"
#include "Commands.h"
#include "ClipEdit.h"

namespace Sections
{

static constexpr double tiny = 0.002;
static const juce::Identifier customColourID ("docartCustomColour");

static double startOf (const te::Clip& c)  { return c.getPosition().getStart().inSeconds(); }
static double endOf (const te::Clip& c)    { return c.getPosition().getEnd().inSeconds(); }
static te::TimePosition at (double s)      { return te::TimePosition::fromSeconds (juce::jmax (0.0, s)); }

static te::ArrangerTrack* getTrack (te::Edit& edit)
{
    edit.ensureArrangerTrack();
    return edit.getArrangerTrack();
}

juce::StringArray getPresetNames()
{
    return { "Intro", "Couplet", "Pré-refrain"_fr, "Refrain", "Pont", "Break", "Outro" };
}

juce::Colour getColourFor (const juce::String& name)
{
    const auto n = name.toLowerCase();

    if (n.contains ("pré"_fr) || n.contains ("pre-") || n.contains ("pre "))  return juce::Colour (0xff2bb5a0);   // pré-refrain
    if (n.contains ("refrain") || n.contains ("hook") || n.contains ("chorus"))     return juce::Colour (0xffe2a52b);
    if (n.contains ("couplet") || n.contains ("verse"))                              return juce::Colour (0xff4cbf74);
    if (n.contains ("intro"))                                                        return juce::Colour (0xff3da9f5);
    if (n.contains ("outro") || n.contains ("fin"))                                  return juce::Colour (0xff7b8cde);
    if (n.contains ("pont") || n.contains ("bridge"))                                return juce::Colour (0xffb46be0);
    if (n.contains ("break") || n.contains ("drop") || n.contains ("instru"))        return juce::Colour (0xffe58a2b);
    return juce::Colour (0xff8d8a80);
}

juce::Array<te::Clip*> getAll (te::Edit& edit)
{
    juce::Array<te::Clip*> list;

    if (auto t = getTrack (edit))
        for (auto c : t->getClips())
            list.add (c);

    std::stable_sort (list.begin(), list.end(), [] (te::Clip* a, te::Clip* b) { return startOf (*a) < startOf (*b); });
    return list;
}

te::Clip* getAt (te::Edit& edit, te::TimePosition time)
{
    const double x = time.inSeconds();

    for (auto c : getAll (edit))
        if (x >= startOf (*c) - tiny && x < endOf (*c) - tiny)
            return c;

    return nullptr;
}

juce::String suggestName (te::Edit& edit, te::TimePosition time)
{
    int before = 0;

    for (auto c : getAll (edit))
        if (startOf (*c) < time.inSeconds() - tiny)
            ++before;

    const juce::StringArray sequence { "Intro", "Couplet 1", "Refrain", "Couplet 2", "Refrain", "Pont", "Refrain", "Outro" };
    return before < sequence.size() ? sequence[before] : "Section " + juce::String (before + 1);
}

te::TimeRange getFreeRange (te::Edit& edit, const te::Clip* ignore, te::TimePosition around)
{
    const double x = around.inSeconds();
    double lo = 0.0, hi = te::Edit::getMaximumLength().inSeconds();

    for (auto c : getAll (edit))
    {
        if (c == ignore)
            continue;

        if (startOf (*c) <= x + tiny)
            lo = juce::jmax (lo, endOf (*c));
        else
            hi = juce::jmin (hi, startOf (*c));
    }

    return { at (lo), at (juce::jmax (lo, hi)) };
}

int barOf (te::Edit& edit, te::TimePosition t)
{
    const double barBeats = (double) EditHelpers::getTimeSigNumerator (edit);
    return (int) std::floor (edit.tempoSequence.toBeats (t).inBeats() / barBeats + 1.0e-6) + 1;
}

te::TimePosition timeOfBar (te::Edit& edit, double bar)
{
    const double barBeats = (double) EditHelpers::getTimeSigNumerator (edit);
    return edit.tempoSequence.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, bar) * barBeats));
}

te::Clip* add (te::Edit& edit, te::TimeRange range, const juce::String& name)
{
    if (getAt (edit, range.getStart() + te::TimeDuration::fromSeconds (tiny * 2)) != nullptr)
        return nullptr;

    auto free = getFreeRange (edit, nullptr, range.getStart());
    auto r = range.getIntersectionWith (free);

    if (r.getLength().inSeconds() < 0.05)
        return nullptr;

    auto t = getTrack (edit);

    if (t == nullptr)
        return nullptr;

    const auto finalName = name.isNotEmpty() ? name : suggestName (edit, r.getStart());
    auto c = t->insertNewClip (te::TrackItem::Type::arranger, finalName, r, nullptr);

    if (c != nullptr)
        c->setColour (getColourFor (finalName));

    return c;
}

te::Clip* addAtBar (te::Edit& edit, te::TimePosition time)
{
    if (getAt (edit, time) != nullptr)
        return nullptr;

    const int bar = barOf (edit, time) - 1;
    auto start = timeOfBar (edit, bar);
    auto free = getFreeRange (edit, nullptr, time);

    if (start < free.getStart())
        start = free.getStart();

    auto end = timeOfBar (edit, bar + 8);

    if (end > free.getEnd())
        end = free.getEnd();

    return add (edit, { start, end });
}

void rename (te::Clip& c, const juce::String& newName)
{
    const auto n = newName.trim();

    if (n.isEmpty())
        return;

    c.setName (n);

    if (! (bool) c.state.getProperty (customColourID, false))
        c.setColour (getColourFor (n));
}

void setColour (te::Clip& c, juce::Colour colour)
{
    if (colour.isTransparent())
    {
        c.state.setProperty (customColourID, false, &c.edit.getUndoManager());
        c.setColour (getColourFor (c.getName()));
        return;
    }

    c.state.setProperty (customColourID, true, &c.edit.getUndoManager());
    c.setColour (colour);
}

bool move (te::Clip& c, te::TimePosition newStart)
{
    const double length = endOf (c) - startOf (c);
    auto gap = getFreeRange (c.edit, &c, at (newStart.inSeconds() + length * 0.5));

    if (gap.getLength().inSeconds() < length - tiny)
        return false;

    const double s = juce::jlimit (gap.getStart().inSeconds(), gap.getEnd().inSeconds() - length, newStart.inSeconds());

    if (std::abs (s - startOf (c)) < tiny)
        return false;

    c.setStart (at (s), false, true);
    return true;
}

bool resize (te::Clip& c, te::TimePosition newStart, te::TimePosition newEnd)
{
    auto gap = getFreeRange (c.edit, &c, at ((startOf (c) + endOf (c)) * 0.5));
    const double s = juce::jmax (newStart.inSeconds(), gap.getStart().inSeconds());
    const double e = juce::jmin (newEnd.inSeconds(), gap.getEnd().inSeconds());

    if (e - s < 0.1)
        return false;

    c.setPosition ({ { at (s), at (e) }, {} });
    return true;
}

void remove (te::Clip& c)
{
    c.removeFromParent();
}

juce::String describe (te::Edit& edit)
{
    juce::StringArray parts;

    for (auto c : getAll (edit))
        parts.add (c->getName() + " " + juce::String (barOf (edit, c->getPosition().getStart()))
                   + "-" + juce::String (barOf (edit, at (endOf (*c) - 0.01))));

    return parts.joinIntoString (", ");
}

} // namespace Sections

//==============================================================================
// La bande des sections
//==============================================================================
SectionsLane::SectionsLane (EditViewState& vs) : viewState (vs), edit (vs.edit)
{
    viewState.addListener (this);
    viewState.selectionManager.addChangeListener (this);
    setTooltip ("Sections du morceau : glisse ici pour marquer un couplet, un refrain... Clic : aller à la section, "
                "double-clic : renommer, clic droit : boucler, couleur, supprimer."_fr);
}

SectionsLane::~SectionsLane()
{
    viewState.selectionManager.removeChangeListener (this);
    viewState.removeListener (this);
}

te::TimePosition SectionsLane::snap (double seconds) const
{
    auto t = te::TimePosition::fromSeconds (juce::jmax (0.0, seconds));
    return viewState.snapEnabled ? viewState.snapToBar (t) : t;
}

te::Clip* SectionsLane::sectionAtX (float x) const
{
    for (auto c : Sections::getAll (edit))
    {
        const float x1 = viewState.timeToX (c->getPosition().getStart()), x2 = viewState.timeToX (c->getPosition().getEnd());

        if (x >= x1 - 1.0f && x <= x2 + 1.0f)
            return c;
    }

    return nullptr;
}

SectionsLane::Mode SectionsLane::hitTest (te::Clip* c, float x) const
{
    if (c == nullptr)
        return Mode::create;

    const float x1 = viewState.timeToX (c->getPosition().getStart()), x2 = viewState.timeToX (c->getPosition().getEnd());

    if (x2 - x1 > 14.0f)
    {
        if (x < x1 + 6.0f)  return Mode::resizeStart;
        if (x > x2 - 6.0f)  return Mode::resizeEnd;
    }

    return Mode::move;
}

void SectionsLane::paint (juce::Graphics& g)
{
    g.fillAll (Theme::surface1);
    g.setColour (Theme::border);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    const auto sections = Sections::getAll (edit);

    if (sections.isEmpty() && mode != Mode::create)
    {
        g.setColour (Theme::textFaint);
        g.setFont (Theme::font (11.5f));
        g.drawText ("Glisse ici pour marquer une section (intro, couplet, refrain...)", getLocalBounds().withTrimmedLeft (8),
                    juce::Justification::centredLeft, true);
    }

    for (auto c : sections)
    {
        if (mode != Mode::none && movedEnough && c == dragged.get() && mode != Mode::create)
            continue;

        const float x1 = viewState.timeToX (c->getPosition().getStart()), x2 = viewState.timeToX (c->getPosition().getEnd());

        if (x2 < 0.0f || x1 > (float) getWidth())
            continue;

        auto r = juce::Rectangle<float> (x1, 3.0f, juce::jmax (2.0f, x2 - x1), (float) getHeight() - 7.0f);
        const bool selected = viewState.selectionManager.isSelected (c);
        const auto colour = c->getColour();

        g.setColour (colour.withAlpha (selected ? 0.62f : 0.34f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (selected ? juce::Colours::white.withAlpha (0.9f) : colour.withAlpha (0.95f));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, selected ? 1.5f : 1.0f);

        g.setColour (selected ? juce::Colours::black.withAlpha (0.9f) : Theme::text);
        g.setFont (Theme::font (11.5f, true));
        auto textArea = r.reduced (6.0f, 0.0f);

        if (textArea.getX() < 4.0f)
            textArea.setLeft (juce::jmin (4.0f, textArea.getRight()));

        g.drawText (c->getName(), textArea.toNearestInt(), juce::Justification::centredLeft, true);
    }

    // Aperçu pendant qu'on glisse
    if (mode != Mode::none && movedEnough)
    {
        const float x1 = viewState.timeToX (previewStart), x2 = viewState.timeToX (previewEnd);
        auto r = juce::Rectangle<float> (x1, 3.0f, juce::jmax (2.0f, x2 - x1), (float) getHeight() - 7.0f);
        const auto colour = dragged != nullptr ? dragged->getColour() : Theme::gold;
        g.setColour (colour.withAlpha (0.45f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Theme::goldBright);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.5f);

        g.setColour (Theme::text);
        g.setFont (Theme::font (11.0f, true));
        const auto label = (dragged != nullptr ? dragged->getName() + "  " : juce::String())
                         + "mesures "_fr + juce::String (Sections::barOf (edit, te::TimePosition::fromSeconds (previewStart)))
                         + " à "_fr + juce::String (Sections::barOf (edit, te::TimePosition::fromSeconds (juce::jmax (previewStart, previewEnd - 0.01))));
        g.drawText (label, r.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
    }
}

void SectionsLane::mouseMove (const juce::MouseEvent& e)
{
    const auto m = hitTest (sectionAtX ((float) e.x), (float) e.x);
    setMouseCursor (m == Mode::resizeStart || m == Mode::resizeEnd ? juce::MouseCursor::LeftRightResizeCursor
                                                                    : juce::MouseCursor::NormalCursor);
}

void SectionsLane::mouseDown (const juce::MouseEvent& e)
{
    downX = (float) e.x;
    downTime = viewState.xToTime ((float) e.x);
    movedEnough = false;
    dragged = nullptr;
    auto s = sectionAtX ((float) e.x);

    if (e.mods.isPopupMenu())
    {
        mode = Mode::none;

        if (s != nullptr)
        {
            viewState.selectionManager.selectOnly (s);
            showSectionMenu (*s);
        }
        else
        {
            juce::PopupMenu m;
            const auto time = te::TimePosition::fromSeconds (juce::jmax (0.0, downTime));
            juce::Component::SafePointer<SectionsLane> sp (this);

            m.addItem ("Ajouter une section ici (8 mesures)", [sp, time]
            {
                if (sp == nullptr)
                    return;

                sp->edit.getUndoManager().beginNewTransaction ("Ajouter une section");

                if (auto c = Sections::addAtBar (sp->edit, time))
                    sp->viewState.selectionManager.selectOnly (c);
                else if (sp->viewState.showMessage)
                    sp->viewState.showMessage ("Pas de place pour une section ici."_fr);

                sp->repaint();
            });

            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        }

        repaint();
        return;
    }

    if (s != nullptr)
    {
        viewState.selectionManager.selectOnly (s);
        dragged = s;
        mode = hitTest (s, (float) e.x);
        origStart = s->getPosition().getStart().inSeconds();
        origEnd = s->getPosition().getEnd().inSeconds();
    }
    else
    {
        viewState.selectionManager.deselectAll();
        mode = Mode::create;
        origStart = origEnd = snap (downTime).inSeconds();
    }

    previewStart = origStart;
    previewEnd = origEnd;
    repaint();
}

void SectionsLane::mouseDrag (const juce::MouseEvent& e)
{
    if (mode == Mode::none)
        return;

    if (std::abs ((float) e.x - downX) > 3.0f)
        movedEnough = true;

    const double t = viewState.xToTime ((float) e.x);

    switch (mode)
    {
        case Mode::create:
        {
            const double a = snap (downTime).inSeconds(), b = snap (t).inSeconds();
            previewStart = juce::jmin (a, b);
            previewEnd = juce::jmax (a, b);
            break;
        }

        case Mode::move:
        {
            const double length = origEnd - origStart;
            previewStart = snap (origStart + (t - downTime)).inSeconds();
            previewEnd = previewStart + length;
            break;
        }

        case Mode::resizeStart:
            previewStart = juce::jmin (snap (t).inSeconds(), origEnd - 0.1);
            previewEnd = origEnd;
            break;

        case Mode::resizeEnd:
            previewStart = origStart;
            previewEnd = juce::jmax (snap (t).inSeconds(), origStart + 0.1);
            break;

        case Mode::none:
        default:
            break;
    }

    repaint();
}

void SectionsLane::mouseUp (const juce::MouseEvent&)
{
    const auto m = mode;
    mode = Mode::none;
    auto section = dragged;
    dragged = nullptr;

    if (m == Mode::none)
        return;

    if (! movedEnough)
    {
        // Un clic sur une section : la tête de lecture va à son début
        if (section != nullptr)
        {
            edit.getTransport().setPosition (section->getPosition().getStart());

            if (viewState.showMessage)
                viewState.showMessage (section->getName() + " : mesures "_fr + juce::String (Sections::barOf (edit, section->getPosition().getStart()))
                                       + " à "_fr + juce::String (Sections::barOf (edit, section->getPosition().getEnd() - te::TimeDuration::fromSeconds (0.01)))
                                       + ". Double-clic : renommer. Clic droit : boucler, couleur, supprimer. Touche P : boucle sur la section."_fr);
        }

        repaint();
        return;
    }

    switch (m)
    {
        case Mode::create:
            if (previewEnd - previewStart >= 0.1)
            {
                edit.getUndoManager().beginNewTransaction ("Ajouter une section");

                if (auto c = Sections::add (edit, { te::TimePosition::fromSeconds (previewStart), te::TimePosition::fromSeconds (previewEnd) }))
                {
                    viewState.selectionManager.selectOnly (c);

                    if (viewState.showMessage)
                        viewState.showMessage ("Section « "_fr + c->getName() + " » ajoutée. Double-clic pour la renommer, clic droit pour choisir un autre nom."_fr);
                }
                else if (viewState.showMessage)
                {
                    viewState.showMessage ("Pas de place pour une section ici (elles ne se chevauchent pas)."_fr);
                }
            }
            break;

        case Mode::move:
            if (section != nullptr)
            {
                edit.getUndoManager().beginNewTransaction ("Déplacer la section"_fr);

                if (! Sections::move (*section, te::TimePosition::fromSeconds (previewStart)) && viewState.showMessage)
                    viewState.showMessage ("La section ne peut pas aller là : elle chevaucherait une autre section."_fr);
            }
            break;

        case Mode::resizeStart:
        case Mode::resizeEnd:
            if (section != nullptr)
            {
                edit.getUndoManager().beginNewTransaction ("Changer la longueur de la section");
                Sections::resize (*section, te::TimePosition::fromSeconds (previewStart), te::TimePosition::fromSeconds (previewEnd));
            }
            break;

        case Mode::none:
        default:
            break;
    }

    repaint();
}

void SectionsLane::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (auto s = sectionAtX ((float) e.x))
    {
        askRename (*s);
        return;
    }

    edit.getUndoManager().beginNewTransaction ("Ajouter une section");

    if (auto c = Sections::addAtBar (edit, te::TimePosition::fromSeconds (juce::jmax (0.0, viewState.xToTime ((float) e.x)))))
        viewState.selectionManager.selectOnly (c);

    repaint();
}

void SectionsLane::askRename (te::Clip& section)
{
    te::Clip::Ptr c (&section);
    juce::Component::SafePointer<SectionsLane> sp (this);

    askForText ("Renommer la section", "Nom de la section :", section.getName(), "Renommer", [c, sp] (juce::String name)
    {
        if (c->getParent() == nullptr || name.trim().isEmpty())
            return;

        c->edit.getUndoManager().beginNewTransaction ("Renommer la section");
        Sections::rename (*c, name);

        if (sp != nullptr)
            sp->repaint();
    });
}

void SectionsLane::showSectionMenu (te::Clip& section)
{
    te::Clip::Ptr c (&section);
    juce::Component::SafePointer<SectionsLane> sp (this);
    auto& vs = viewState;

    juce::PopupMenu m;
    m.addSectionHeader (section.getName());
    m.addItem ("Renommer...", [sp, c] { if (sp != nullptr) sp->askRename (*c); });

    juce::PopupMenu names;

    for (auto& n : Sections::getPresetNames())
        names.addItem (n, [sp, c, n]
        {
            c->edit.getUndoManager().beginNewTransaction ("Renommer la section");
            Sections::rename (*c, n);
            if (sp != nullptr) sp->repaint();
        });

    m.addSubMenu ("Nom", names);

    const auto colourNames = Theme::trackColourNames();
    juce::PopupMenu colourMenu;
    colourMenu.addItem ("Couleur selon le nom", [sp, c]
    {
        c->edit.getUndoManager().beginNewTransaction ("Couleur de la section");
        Sections::setColour (*c, juce::Colours::transparentBlack);
        if (sp != nullptr) sp->repaint();
    });
    colourMenu.addSeparator();

    for (int i = 0; i < colourNames.size(); ++i)
    {
        const auto colour = Theme::trackColour (i);
        juce::PopupMenu::Item item (colourNames[i]);
        item.colour = colour;
        item.action = [sp, c, colour]
        {
            c->edit.getUndoManager().beginNewTransaction ("Couleur de la section");
            Sections::setColour (*c, colour);
            if (sp != nullptr) sp->repaint();
        };
        colourMenu.addItem (item);
    }

    m.addSubMenu ("Couleur", colourMenu);
    m.addSeparator();

    m.addItem ("Aller au début de la section"_fr, [c] { c->edit.getTransport().setPosition (c->getPosition().getStart()); });
    m.addItem ("Boucler cette section", [c, sp]
    {
        auto& transport = c->edit.getTransport();
        transport.setLoopRange (c->getEditTimeRange());
        transport.looping = true;

        if (sp != nullptr && sp->viewState.showMessage)
            sp->viewState.showMessage ("Boucle sur la section « "_fr + c->getName() + " »"_fr);
    });
    m.addItem ("Sélectionner les clips de la section"_fr, [c, &vs]
    {
        const auto range = c->getEditTimeRange();
        vs.selectionManager.deselectAll();

        for (auto clip : ClipEdit::getAllPlayedClips (c->edit))
            if (clip->getEditTimeRange().overlaps (range))
                vs.selectionManager.addToSelection (clip);
    });
    m.addSeparator();
    m.addItem ("Supprimer la section", [c, &vs]
    {
        c->edit.getUndoManager().beginNewTransaction ("Supprimer la section");
        vs.selectionManager.deselectAll();
        Sections::remove (*c);
    });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}
