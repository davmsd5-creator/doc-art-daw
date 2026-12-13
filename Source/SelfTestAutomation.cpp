// =============================================================================
//  Tests automatiques de l'automation (V6, étape 4) :
//  au1) les couloirs sous la piste et les points à la souris (poser, glisser, double-clic, annuler) ;
//  au2) le volume automatisé dans le rendu (sans clic), « Lire l'automation » coupé ;
//  au3) le panoramique et un réglage d'effet automatisés, enregistrés dans le projet ;
//  au4) écrire pendant la lecture : Touch (retour à la courbe d'avant), Latch, Écriture, Lecture, annuler un passage ;
//  au5) le fader de la console écrit en Touch ; capture de la fenêtre projet avec ses couloirs.
// =============================================================================

#include "SelfTestKit.h"
#include "Automation.h"
#include "Lanes.h"
#include "Tracks.h"
#include "MixerView.h"
#include "Fx/FxPlugin.h"
#include "Fx/FxEffects.h"

using namespace SelfTestKit;

namespace AutoTest
{
    te::AudioTrack* toneTrack (te::Edit& edit, const juce::File& folder, const juce::String& name, double hz, float amp, double seconds)
    {
        auto f = folder.getChildFile (name + ".wav");

        if (! writeTone (f, hz, seconds, amp, 1))
            return nullptr;

        edit.ensureNumberOfAudioTracks (te::getAudioTracks (edit).size() + 1);
        auto t = te::getAudioTracks (edit).getLast();
        t->setName (name);

        if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
            Lanes::placeNewClip (*t, *c);

        return t;
    }

    float faderPos (float db)      { return te::decibelsToVolumeFaderPosition (db); }
    float faderDb (float pos)      { return te::volumeFaderPositionToDB (pos); }

    double db (double amplitude)   { return 20.0 * std::log10 (juce::jmax (1.0e-9, amplitude)); }

    /** Le plus grand saut d'un échantillon au suivant (un clic se voit tout de suite). */
    float maxStep (te::Engine& engine, const juce::File& file, double t1, double t2)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

        if (reader == nullptr)
            return 1.0f;

        const auto s1 = (juce::int64) (t1 * reader->sampleRate);
        const int n = (int) ((t2 - t1) * reader->sampleRate);
        juce::AudioBuffer<float> b ((int) reader->numChannels, n);
        reader->read (&b, 0, n, s1, true, true);
        float m = 0.0f;

        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 1; i < n; ++i)
                m = juce::jmax (m, std::abs (b.getSample (ch, i) - b.getSample (ch, i - 1)));

        return m;
    }

    /** Le rectangle d'un couloir d'automation dans la zone des pistes. */
    juce::Rectangle<float> laneArea (EditViewState& vs, te::AudioTrack& t, int lane, int canvasWidth)
    {
        for (auto& row : vs.getRows())
            if (row.track == &t)
                return { 0.0f, (float) (row.y - vs.scrollY + row.autoTop + lane * vs.autoLaneHeight), (float) canvasWidth, (float) vs.autoLaneHeight };

        return {};
    }

    /** La hauteur dans le couloir pour une valeur (comme le dessin de la courbe). */
    float yFor (te::AutomatableParameter& p, float value, juce::Rectangle<float> lane)
    {
        auto area = lane.reduced (0.0f, 7.0f).withTrimmedBottom (1.0f);
        return area.getBottom() - p.valueRange.convertTo0to1 (value) * area.getHeight();
    }

    juce::String txt (double v, int decimals = 2)    { return juce::String (v, decimals).replaceCharacter ('.', ','); }
}

using namespace AutoTest;

void SelfTestKit::addAutomationTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);

    struct State
    {
        te::AudioTrack::Ptr track;
        te::Plugin::Ptr eq;
        int pointsBefore = 0;
        bool snapWas = true;
        double ppsWas = 60.0, viewStartWas = 0.0;
    };

    auto st = std::make_shared<State>();

    //==============================================================================
    // au1) Les couloirs et les points à la souris
    steps.push_back ([sp, st, check, info] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& vs = sp->getArrangeView()->getViewState();
        auto& canvas = sp->getArrangeView()->getCanvas();
        auto folder = sp->getSessionFile().getParentDirectory();
        st->track = toneTrack (edit, folder, "Test automation", 1000.0, 0.25f, 3.0);

        if (st->track == nullptr)
        {
            check (false, "Automation : la piste de test se crée"_fr);
            next();
            return;
        }

        auto& t = *st->track;
        auto* volume = Automation::getVolume (t);
        int heightBefore = 0, heightAfter = 0, lanesShown = 0;

        for (auto& row : vs.getRows())
            if (row.track == &t)
                heightBefore = row.height;

        vs.setAutomationOpen (t, true);

        for (auto& row : vs.getRows())
            if (row.track == &t)
            {
                heightAfter = row.height;
                lanesShown = row.numAutoLanes;
            }

        check (volume != nullptr && lanesShown == 1 && heightAfter == heightBefore + vs.autoLaneHeight
                 && Automation::getLanes (t).getFirst() == volume && Automation::getDisplayName (*volume) == "Volume",
               "A (afficher l'automation) : un couloir « Volume » s'ouvre sous la piste (+"_fr + juce::String (heightAfter - heightBefore) + " px)");

        // La page : la piste en haut, 200 pixels par seconde, sans la grille (positions exactes)
        st->snapWas = vs.snapEnabled;
        st->ppsWas = vs.pixelsPerSecond;
        st->viewStartWas = vs.viewStart;
        vs.snapEnabled = false;
        vs.setPixelsPerSecond (200.0);
        vs.setViewStart (0.0);

        for (auto& row : vs.getRows())
            if (row.track == &t)
                vs.setScrollY (juce::jmax (0, row.y - 10));

        auto lane = laneArea (vs, t, 0, canvas.getWidth());
        const bool visible = lane.getBottom() <= (float) canvas.getHeight() && lane.getY() >= 0.0f;
        info ("Couloir du volume : y = "_fr + juce::String (lane.getY(), 0) + ", zone des pistes " + juce::String (canvas.getWidth()) + " x " + juce::String (canvas.getHeight()));

        // Clic : un point à 1,0 s vers -10 dB
        const juce::Point<float> p1 (vs.timeToX (1.0), yFor (*volume, faderPos (-10.0f), lane));
        clickMouse (canvas, p1);
        auto& curve = volume->getCurve();
        const bool added = curve.getNumPoints() == 1 && std::abs (curve.getPointTime (0).inSeconds() - 1.0) < 0.006
                             && std::abs (faderDb (curve.getPointValue (0)) + 10.0f) < 2.0f;
        check (visible && added, "Clic dans le couloir : un point à 1,00 s vers -10 dB (posé à "_fr
                                   + txt (curve.getNumPoints() > 0 ? curve.getPointTime (0).inSeconds() : -1.0) + " s, "
                                   + txt (curve.getNumPoints() > 0 ? faderDb (curve.getPointValue (0)) : 0.0f, 1) + " dB)");

        // Glisser le point vers 1,5 s et -20 dB
        const juce::Point<float> p2 (vs.timeToX (1.5), yFor (*volume, faderPos (-20.0f), lane));
        dragMouse (canvas, p1, p2);
        const bool moved = curve.getNumPoints() == 1 && std::abs (curve.getPointTime (0).inSeconds() - 1.5) < 0.006
                             && std::abs (faderDb (curve.getPointValue (0)) + 20.0f) < 2.5f;
        check (moved, "Glisser le point : il part à 1,50 s et -20 dB (mesuré "_fr
                        + txt (curve.getNumPoints() > 0 ? curve.getPointTime (0).inSeconds() : -1.0) + " s, "
                        + txt (curve.getNumPoints() > 0 ? faderDb (curve.getPointValue (0)) : 0.0f, 1) + " dB)");

        // Un deuxième point avant : l'ordre est gardé
        const juce::Point<float> p3 (vs.timeToX (0.5), yFor (*volume, faderPos (0.0f), lane));
        clickMouse (canvas, p3);
        const bool two = curve.getNumPoints() == 2 && curve.getPointTime (0).inSeconds() < curve.getPointTime (1).inSeconds()
                           && std::abs (curve.getPointTime (0).inSeconds() - 0.5) < 0.006;
        check (two, "Un deuxième point à 0,50 s : 2 points, dans l'ordre"_fr);

        // Double-clic sur le premier : il s'en va ; Annuler le remet
        sendMouse (canvas, MouseAction::down, p3, p3);
        sendMouse (canvas, MouseAction::up, p3, p3);
        sendMouse (canvas, MouseAction::doubleClick, p3, p3);
        const int afterDouble = curve.getNumPoints();
        edit.undo();
        const int afterUndo = curve.getNumPoints();
        check (afterDouble == 1 && afterUndo == 2,
               "Double-clic sur un point : supprimé ("_fr + juce::String (afterDouble) + " point), Annuler le remet ("
                 + juce::String (afterUndo) + " points)");

        // Pas de point sans le vouloir : cliquer sur un point existant ne rajoute rien
        clickMouse (canvas, p3);
        check (curve.getNumPoints() == 2, "Cliquer sur un point existant ne crée pas de point en plus"_fr);

        next();
    });

    //==============================================================================
    // au2) Le volume automatisé dans le rendu
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->track;
        auto* volume = Automation::getVolume (t);

        edit.getUndoManager().beginNewTransaction ("Test");
        Automation::clear (*volume);
        Automation::addPoint (*volume, 0.0, faderPos (0.0f));
        Automation::addPoint (*volume, 1.0, faderPos (0.0f));
        Automation::addPoint (*volume, 1.5, faderPos (-20.0f));
        Automation::addPoint (*volume, 3.0, faderPos (-20.0f));

        const float mid = faderDb (Automation::getValueAt (*volume, 1.25));
        check (std::abs (faderDb (Automation::getValueAt (*volume, 0.5))) < 0.01f && std::abs (faderDb (Automation::getValueAt (*volume, 2.0)) + 20.0f) < 0.01f
                 && mid < -3.0f && mid > -17.0f,
               "La courbe : 0 dB jusqu'à 1 s, descente jusqu'à -20 dB à 1,5 s (à 1,25 s : "_fr + txt (mid, 1) + " dB)");

        auto file = outDir.getChildFile ("automation-volume.wav");

        renderTracks (edit, { &t }, 3.0, file, [sp, st, check, info, outDir, file, next] (bool ok)
        {
            auto& engine = sp->getEdit()->engine;
            const double a1 = toneAmplitude (engine, file, 1000.0, 0.2, 0.9);
            const double a2 = toneAmplitude (engine, file, 1000.0, 1.7, 2.8);
            const double diff = db (a1) - db (a2);
            const float step = maxStep (engine, file, 0.95, 1.6);
            const float sineStep = (float) (a1 * juce::MathConstants<double>::twoPi * 1000.0 / 44100.0);
            check (ok && std::abs (diff - 20.0) < 0.3,
                   "Dans le rendu, le volume suit la courbe : "_fr + txt (diff) + " dB de moins après la descente (attendu 20)");
            check (ok && step < sineStep * 1.15f,
                   "La descente est douce, sans clic (plus grand saut "_fr + juce::String (step, 4) + ", celui du son seul "
                     + juce::String (sineStep, 4) + ")");

            // « Lire l'automation » coupé : le volume ne bouge plus
            Automation::setReading (*sp->getEdit(), false);
            auto off = outDir.getChildFile ("automation-volume-coupee.wav");

            renderTracks (*sp->getEdit(), { st->track.get() }, 3.0, off, [sp, st, check, off, next] (bool ok2)
            {
                auto& eng = sp->getEdit()->engine;
                const double b1 = toneAmplitude (eng, off, 1000.0, 0.2, 0.9);
                const double b2 = toneAmplitude (eng, off, 1000.0, 1.7, 2.8);
                Automation::setReading (*sp->getEdit(), true);
                check (ok2 && std::abs (db (b1) - db (b2)) < 0.3,
                       "« Lire l'automation » décoché : les courbes ne sont plus jouées (écart "_fr + txt (db (b1) - db (b2)) + " dB), rien n'est effacé ("
                         + juce::String (Automation::getVolume (*st->track)->getCurve().getNumPoints()) + " points)");
                next();
            });
        });
    });

    //==============================================================================
    // au3) Le panoramique et un réglage d'effet automatisés, enregistrés dans le projet
    steps.push_back ([sp, st, check, info, outDir] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->track;
        auto* volume = Automation::getVolume (t);
        auto* pan = Automation::getPan (t);

        edit.getUndoManager().beginNewTransaction ("Test");
        Automation::clear (*volume);
        volume->setParameter (faderPos (0.0f), juce::sendNotificationSync);
        Automation::addLane (t, *pan);
        Automation::addPoint (*pan, 0.0, -1.0f);
        Automation::addPoint (*pan, 1.0, -1.0f);
        Automation::addPoint (*pan, 1.2, 1.0f);
        Automation::addPoint (*pan, 3.0, 1.0f);

        auto file = outDir.getChildFile ("automation-pan.wav");

        renderTracks (edit, { &t }, 3.0, file, [sp, st, check, info, outDir, file, next] (bool ok)
        {
            auto& engine = sp->getEdit()->engine;
            const double l1 = db (channelPeakBetween (engine, file, 0, 0.2, 0.9)), r1 = db (channelPeakBetween (engine, file, 1, 0.2, 0.9));
            const double l2 = db (channelPeakBetween (engine, file, 0, 1.5, 2.8)), r2 = db (channelPeakBetween (engine, file, 1, 1.5, 2.8));
            check (ok && l1 - r1 > 20.0 && r2 - l2 > 20.0,
                   "Panoramique automatisé : à gauche avant 1 s (G "_fr + txt (l1, 1) + " / D " + txt (r1, 1) + " dB), à droite après (G "
                     + txt (l2, 1) + " / D " + txt (r2, 1) + " dB)");

            // Un réglage d'effet : la SORTIE de DOC ART EQ descend de 12 dB à 1 s
            auto& edit2 = *sp->getEdit();
            auto& t2 = *st->track;
            Automation::clear (*Automation::getPan (t2));
            Automation::getPan (t2)->setParameter (0.0f, juce::sendNotificationSync);

            st->eq = edit2.getPluginCache().createNewPlugin (FxEqPlugin::xmlTypeName, {});
            auto* eq = dynamic_cast<NativePlugin*> (st->eq.get());

            if (eq == nullptr)
            {
                check (false, "DOC ART EQ se crée pour l'automation"_fr);
                next();
                return;
            }

            t2.pluginList.insertPlugin (st->eq, 0, nullptr);
            auto* out = eq->getParameterById ("out");
            Automation::addLane (t2, *out);
            Automation::addPoint (*out, 0.0, 0.0f);
            Automation::addPoint (*out, 1.0, 0.0f);
            Automation::addPoint (*out, 1.05, -12.0f);
            Automation::addPoint (*out, 3.0, -12.0f);

            const auto name = Automation::getDisplayName (*out);
            bool listed = false;

            for (auto& [group, p] : Automation::getCandidates (t2))
                listed = listed || p == out;

            check (listed && name.contains ("EQ") && Automation::getLanes (t2).size() == 3,
                   "Les réglages des effets de la piste se choisissent dans le couloir : « "_fr + name + " » ("
                     + juce::String ((int) Automation::getCandidates (t2).size()) + " réglages automatisables sur la piste)");

            auto fxFile = outDir.getChildFile ("automation-effet.wav");

            renderTracks (edit2, { &t2 }, 3.0, fxFile, [sp, st, check, info, fxFile, next] (bool ok2)
            {
                auto& eng = sp->getEdit()->engine;
                const double a1 = toneAmplitude (eng, fxFile, 1000.0, 0.2, 0.9);
                const double a2 = toneAmplitude (eng, fxFile, 1000.0, 1.5, 2.8);
                check (ok2 && std::abs ((db (a1) - db (a2)) - 12.0) < 0.3,
                       "Réglage d'effet automatisé dans le rendu : la SORTIE de DOC ART EQ baisse de "_fr + txt (db (a1) - db (a2)) + " dB (attendu 12)");

                // Enregistré dans le projet : courbes et couloirs retrouvés
                auto& edit3 = *sp->getEdit();
                edit3.flushState();
                te::Edit::Options eo { edit3.engine, edit3.state.createCopy(), te::ProjectItemID::createNewID (te::ProjectID {}) };
                eo.role = te::Edit::forRendering;
                eo.numUndoLevelsToStore = 0;
                auto copy = te::Edit::createEdit (std::move (eo));
                te::AudioTrack* copied = nullptr;

                if (copy != nullptr)
                    for (auto* ct : te::getAudioTracks (*copy))
                        if (ct->itemID == st->track->itemID)
                            copied = ct;

                int outPoints = -1;
                juce::StringArray names;

                if (copied != nullptr)
                {
                    for (auto* p : Automation::getLanes (*copied))
                    {
                        names.add (Automation::getDisplayName (*p));

                        if (p->paramID == "out")
                            outPoints = p->getCurve().getNumPoints();
                    }
                }

                check (copied != nullptr && names.size() == 3 && outPoints == 4,
                       "Enregistré dans le projet : la session rouverte retrouve les couloirs ("_fr + names.joinIntoString (", ")
                         + ") et la courbe de l'effet (" + juce::String (outPoints) + " points)");
                copy.reset();
                next();
            });
        });
    });

    //==============================================================================
    // au4) Écrire pendant la lecture
    auto settle = [] (std::function<void()> f, int ms = 140) { juce::Timer::callAfterDelay (ms, f); };

    // Touch : on tient le fader de 0,5 à 1,0 s à -12 dB ; quand on lâche, le volume d'avant revient
    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->track;
        auto* volume = Automation::getVolume (t);
        auto* out = dynamic_cast<NativePlugin*> (st->eq.get())->getParameterById ("out");
        Automation::clear (*out);
        out->setParameter (0.0f, juce::sendNotificationSync);
        Automation::clear (*volume);
        volume->setParameter (faderPos (0.0f), juce::sendNotificationSync);
        Automation::setMode (t, te::AutomationMode::touch);

        auto& tc = edit.getTransport();
        tc.looping = false;
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* volume = Automation::getVolume (*st->track);
        pumpAudio (edit.engine, 0.5);
        edit.getUndoManager().beginNewTransaction ("Test : Touch");
        volume->parameterChangeGestureBegin();
        volume->setParameter (faderPos (-12.0f), juce::sendNotificationSync);
        pumpAudio (edit.engine, 0.2);
        settle (next);
    });

    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 0.3);
        auto* volume = Automation::getVolume (*st->track);
        volume->parameterChangeGestureEnd();
        pumpAudio (edit.engine, 0.5);
        settle (next);
    });

    steps.push_back ([sp, st, check, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        edit.getTransport().stop (false, false);
        settle ([sp, st, check, next]
        {
            auto& edit2 = *sp->getEdit();

            if (auto* w = sp->getAutomationWriter())
                w->checkNow();

            auto* volume = Automation::getVolume (*st->track);
            const float v1 = faderDb (Automation::getValueAt (*volume, 0.25));
            const float v2 = faderDb (Automation::getValueAt (*volume, 0.8));
            const float v3 = faderDb (Automation::getValueAt (*volume, 1.3));
            check (std::abs (v1) < 0.1f && std::abs (v2 + 12.0f) < 0.2f && std::abs (v3) < 0.1f,
                   "Touch : la courbe s'écrit pendant qu'on tient le fader (0,8 s : "_fr + txt (v2, 1) + " dB), avant elle ne bouge pas ("
                     + txt (v1, 1) + " dB), et quand on lâche le volume d'avant revient (1,3 s : " + txt (v3, 1) + " dB)");

            // Annuler : tout le passage s'en va d'un coup
            const int written = volume->getCurve().getNumPoints();
            edit2.undo();
            const int afterUndo = volume->getCurve().getNumPoints();
            check (written >= 2 && afterUndo == 0,
                   "Annuler efface tout le passage écrit d'un coup ("_fr + juce::String (written) + " points, puis " + juce::String (afterUndo) + ")");
            next();
        }, 200);
    });

    // Latch : on touche à 0,4 s (-6 dB), on lâche à 0,6 s, l'écriture continue jusqu'à l'arrêt (1,2 s)
    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->track;
        auto* volume = Automation::getVolume (t);
        Automation::clear (*volume);
        volume->setParameter (faderPos (0.0f), juce::sendNotificationSync);
        Automation::setMode (t, te::AutomationMode::latch);

        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* volume = Automation::getVolume (*st->track);
        pumpAudio (edit.engine, 0.4);
        edit.getUndoManager().beginNewTransaction ("Test : Latch");
        volume->parameterChangeGestureBegin();
        volume->setParameter (faderPos (-6.0f), juce::sendNotificationSync);
        pumpAudio (edit.engine, 0.2);
        volume->parameterChangeGestureEnd();
        settle (next);
    });

    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 0.3);
        settle (next);
    });

    steps.push_back ([sp, st, check, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 0.3);
        edit.getTransport().stop (false, false);
        settle ([sp, st, check, next]
        {
            if (auto* w = sp->getAutomationWriter())
                w->checkNow();

            auto* volume = Automation::getVolume (*st->track);
            const float v1 = faderDb (Automation::getValueAt (*volume, 0.2));
            const float v2 = faderDb (Automation::getValueAt (*volume, 1.0));
            const float v3 = faderDb (Automation::getValueAt (*volume, 1.5));
            check (std::abs (v1) < 0.1f && std::abs (v2 + 6.0f) < 0.2f && std::abs (v3) < 0.1f,
                   "Latch : touché à 0,4 s puis lâché à 0,6 s, la valeur continue de s'écrire jusqu'à l'arrêt (1,0 s : "_fr + txt (v2, 1)
                     + " dB) ; après l'arrêt, la courbe d'avant (1,5 s : " + txt (v3, 1) + " dB)");
            next();
        }, 200);
    });

    // Écriture : dès le départ ; on tient à -3 dB de 0,3 à 0,8 s ; ensuite la piste passe en Latch
    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& t = *st->track;
        Automation::setMode (t, te::AutomationMode::write);
        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* volume = Automation::getVolume (*st->track);
        pumpAudio (edit.engine, 0.3);
        st->pointsBefore = volume->getCurve().getNumPoints();
        volume->parameterChangeGestureBegin();
        volume->setParameter (faderPos (-3.0f), juce::sendNotificationSync);
        pumpAudio (edit.engine, 0.2);
        settle (next);
    });

    steps.push_back ([sp, st, check, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* volume = Automation::getVolume (*st->track);
        pumpAudio (edit.engine, 0.3);
        volume->parameterChangeGestureEnd();
        const auto modeAfter = Automation::getMode (*st->track);
        pumpAudio (edit.engine, 0.2);
        edit.getTransport().stop (false, false);

        settle ([sp, st, check, modeAfter, next]
        {
            auto* volume2 = Automation::getVolume (*st->track);
            const float v = faderDb (Automation::getValueAt (*volume2, 0.6));
            check (std::abs (v + 3.0f) < 0.2f && modeAfter == te::AutomationMode::latch,
                   "Écriture : la courbe est réécrite pendant la lecture (0,6 s : "_fr + txt (v, 1) + " dB) ; quand on lâche, la piste passe en "
                     + Automation::getModeName (modeAfter) + " (pour ne pas tout effacer au passage suivant)");
            next();
        }, 200);
    });

    // Lecture : rien ne s'écrit
    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        Automation::setMode (*st->track, te::AutomationMode::read);
        st->pointsBefore = Automation::getVolume (*st->track)->getCurve().getNumPoints();
        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, check, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* volume = Automation::getVolume (*st->track);
        pumpAudio (edit.engine, 0.3);
        volume->parameterChangeGestureBegin();
        volume->setParameter (faderPos (-20.0f), juce::sendNotificationSync);
        pumpAudio (edit.engine, 0.2);
        volume->parameterChangeGestureEnd();

        settle ([sp, st, check, next]
        {
            sp->getEdit()->getTransport().stop (false, false);
            auto* volume2 = Automation::getVolume (*st->track);
            const float v = faderDb (Automation::getValueAt (*volume2, 0.4));
            check (volume2->getCurve().getNumPoints() == st->pointsBefore && v > -10.0f,
                   "Lecture : bouger le fader pendant la lecture n'écrit rien ("_fr + juce::String (volume2->getCurve().getNumPoints())
                     + " points comme avant, 0,4 s : " + txt (v, 1) + " dB)");
            next();
        }, 160);
    });

    //==============================================================================
    // au5) Le fader de la console écrit en Touch ; la capture de la fenêtre projet
    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* volume = Automation::getVolume (*st->track);
        Automation::clear (*volume);
        volume->setParameter (faderPos (0.0f), juce::sendNotificationSync);
        Automation::setMode (*st->track, te::AutomationMode::touch);

        // La console à l'écran (ses tranches n'existent que quand elle est affichée)
        if (! sp->isMixerShown())
            sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 300);
    });

    steps.push_back ([sp, st, check, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* strip = sp->getMixerView() != nullptr ? sp->getMixerView()->findStrip (*st->track) : nullptr;

        if (strip == nullptr)
        {
            check (false, "La tranche de la console de la piste de test existe"_fr);
            edit.getTransport().stop (false, false);

            if (sp->isMixerShown())
                sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

            next();
            return;
        }

        pumpAudio (edit.engine, 0.4);
        auto& fader = strip->getFader();

        if (fader.onDragStart)
            fader.onDragStart();

        fader.setValue (faderPos (-9.0f), juce::sendNotificationSync);
        pumpAudio (edit.engine, 0.3);

        settle ([sp, st, check, settle, next]
        {
            auto& e = *sp->getEdit();
            auto* s = sp->getMixerView()->findStrip (*st->track);
            pumpAudio (e.engine, 0.2);

            if (s != nullptr && s->getFader().onDragEnd)
                s->getFader().onDragEnd();

            pumpAudio (e.engine, 0.4);
            e.getTransport().stop (false, false);

            settle ([sp, st, check, next]
            {
                if (auto* w = sp->getAutomationWriter())
                    w->checkNow();

                auto* volume = Automation::getVolume (*st->track);
                const float v1 = faderDb (Automation::getValueAt (*volume, 0.6));
                const float v2 = faderDb (Automation::getValueAt (*volume, 1.25));
                check (std::abs (v1 + 9.0f) < 0.3f && std::abs (v2) < 0.1f,
                       "Le fader de la console écrit l'automation en Touch : -9 dB tant qu'on le tient (0,6 s : "_fr + txt (v1, 1)
                         + " dB), le volume d'avant quand on le lâche (1,25 s : " + txt (v2, 1) + " dB)");

                if (sp->isMixerShown())
                    sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

                next();
            }, 200);
        });
    });

    // Un bouton de la fenêtre d'un effet DOC ART écrit aussi (le geste vient de la fenêtre)
    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 0.3);

        if (auto* h = dynamic_cast<NativePlugin*> (st->eq.get())->getParam ("mGain"))
        {
            h->beginGesture();
            h->set (6.0f);
        }

        pumpAudio (edit.engine, 0.3);
        settle (next);
    });

    steps.push_back ([sp, st, check, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 0.2);

        if (auto* h = dynamic_cast<NativePlugin*> (st->eq.get())->getParam ("mGain"))
            h->endGesture();

        pumpAudio (edit.engine, 0.4);
        edit.getTransport().stop (false, false);

        settle ([sp, st, check, next]
        {
            if (auto* w = sp->getAutomationWriter())
                w->checkNow();

            auto* eq = dynamic_cast<NativePlugin*> (st->eq.get());
            auto* gain = eq->getParameterById ("mGain");
            const float v1 = Automation::getValueAt (*gain, 0.15);
            const float v2 = Automation::getValueAt (*gain, 0.5);
            const float v3 = Automation::getValueAt (*gain, 1.1);
            check (std::abs (v1) < 0.05f && std::abs (v2 - 6.0f) < 0.05f && std::abs (v3) < 0.05f,
                   "Un bouton de la fenêtre de DOC ART EQ écrit l'automation en Touch (Médium : "_fr + txt (v1, 1) + " / "
                     + txt (v2, 1) + " / " + txt (v3, 1) + " dB avant, pendant, après)");
            next();
        }, 200);
    });

    steps.push_back ([sp, st, check, outDir] (std::function<void()> next)
    {
        auto& t = *st->track;
        auto* pan = Automation::getPan (t);
        auto* out = dynamic_cast<NativePlugin*> (st->eq.get())->getParameterById ("out");

        // De quoi voir : le panoramique qui balance, la sortie de l'EQ en escalier
        sp->getEdit()->getUndoManager().beginNewTransaction ("Test");
        Automation::addPoint (*pan, 0.2, -0.6f);
        Automation::addPoint (*pan, 1.0, 0.6f);
        Automation::addPoint (*pan, 1.8, -0.6f);
        Automation::addPoint (*pan, 2.6, 0.6f);
        Automation::addPoint (*out, 0.4, 0.0f);
        Automation::addPoint (*out, 1.2, -6.0f);
        Automation::addPoint (*out, 2.2, 3.0f);
        Automation::setMode (t, te::AutomationMode::touch);

        auto* view = sp->getArrangeView();
        view->getViewState().notify();
        view->resized();

        juce::Timer::callAfterDelay (500, [sp, st, check, outDir, next]
        {
            auto* v = sp->getArrangeView();
            auto& vs = v->getViewState();
            int lanes = 0;

            for (auto& row : vs.getRows())
                if (row.track == st->track.get())
                    lanes = row.numAutoLanes;

            check (lanes == 3 && saveSnapshot (*v, outDir.getChildFile ("capture-fx-automation.png")),
                   "La fenêtre projet montre les couloirs d'automation sous la piste : volume, panoramique, sortie de l'EQ (capture-fx-automation.png)"_fr);

            // Ménage
            vs.snapEnabled = st->snapWas;
            vs.setPixelsPerSecond (st->ppsWas);
            vs.setViewStart (st->viewStartWas);
            vs.setScrollY (0);

            if (sp != nullptr && st->track != nullptr)
                Tracks::deleteTracks (*sp->getEdit(), { st->track.get() });

            st->track = nullptr;
            st->eq = nullptr;
            next();
        });
    });
}
