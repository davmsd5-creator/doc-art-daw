// =============================================================================
//  Test automatique de l'automation complète :
//  projet vide sans automation ; réglages automatisables (volume, panoramique, envois, groupes, effets) ;
//  en lecture la courbe pilote le réglage (envoi, groupe) ; le niveau d'un envoi s'écrit en Touch depuis la console ;
//  dessin à main levée (Alt+glisser) et réglage fin (Maj+glisser) ; couper / rallumer une courbe, une piste,
//  tout le projet sans perdre les courbes ; effacer une courbe ou toute la piste (compte, confirmation, Cmd+Z) ;
//  copier l'automation vers une autre piste ; gardé dans la session.
// =============================================================================

#include "SelfTestKit.h"
#include "Automation.h"
#include "AutomationActions.h"
#include "Lanes.h"
#include "Tracks.h"
#include "Mixer.h"
#include "MixerView.h"
#include "VocalSession.h"

using namespace SelfTestKit;

namespace
{
    struct FullState
    {
        juce::File folder;
        te::EditItemID a, b, group, fx;
        int bus = -1;
        bool snapWas = true;
    };

    float pos (float db)    { return te::decibelsToVolumeFaderPosition (db); }
    float dbOf (float p)    { return te::volumeFaderPositionToDB (p); }
    juce::String txt (double v, int d = 1)  { return juce::String (v, d).replaceCharacter ('.', ','); }

    void pump (int ms)  { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    juce::StringArray menuTexts (const juce::PopupMenu& m)
    {
        juce::StringArray texts;

        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.isNotEmpty() && ! it.getItem().isSectionHeader)
                texts.add (it.getItem().text);

        return texts;
    }

    te::AudioTrack* addToneTrack (te::Edit& edit, const juce::File& folder, const juce::String& name, double hz)
    {
        auto f = folder.getChildFile (name + ".wav");

        if (! writeTone (f, hz, 3.0, 0.25f, 1))
            return nullptr;

        Tracks::NewTracks o;
        o.type = Tracks::NewType::audioMono;
        o.name = name;
        o.inputName = "-";
        o.outputToMaster = true;
        auto made = Tracks::addTracks (edit, o, nullptr);
        auto* t = made.isEmpty() ? nullptr : dynamic_cast<te::AudioTrack*> (made[0]);

        if (t != nullptr)
            if (auto c = EditHelpers::insertAudioFile (*t, f, 0_tp))
                Lanes::placeNewClip (*t, *c);

        return t;
    }

    juce::Rectangle<float> laneArea (EditViewState& vs, te::AudioTrack& t, int lane, int width)
    {
        for (auto& row : vs.getRows())
            if (row.track == &t)
                return { 0.0f, (float) (row.y - vs.scrollY + row.autoTop + lane * vs.autoLaneHeight), (float) width, (float) vs.autoLaneHeight };

        return {};
    }

    juce::Rectangle<float> curveArea (juce::Rectangle<float> lane)    { return lane.reduced (0.0f, 7.0f).withTrimmedBottom (1.0f); }

    float yFor (te::AutomatableParameter& p, float value, juce::Rectangle<float> lane)
    {
        auto area = curveArea (lane);
        return area.getBottom() - p.valueRange.convertTo0to1 (value) * area.getHeight();
    }

    juce::AlertWindow* findAlert()
    {
        for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
            if (auto aw = dynamic_cast<juce::AlertWindow*> (juce::TopLevelWindow::getTopLevelWindow (i)))
                return aw;

        return nullptr;
    }
}

void SelfTestKit::addAutomationFullTests (MainComponent& mc, std::vector<Step>& steps, Check check, Info info, juce::File outDir)
{
    auto sp = juce::Component::SafePointer<MainComponent> (&mc);
    auto st = std::make_shared<FullState>();
    auto track = [sp] (te::EditItemID id) { return sp != nullptr && sp->getEdit() != nullptr ? te::findAudioTrackForID (*sp->getEdit(), id) : nullptr; };
    auto settle = [] (std::function<void()> f, int ms = 140) { juce::Timer::callAfterDelay (ms, f); };

    auto ready = [sp, st, track, check] (const juce::String& step)
    {
        const bool ok = sp != nullptr && sp->getEdit() != nullptr && sp->getArrangeView() != nullptr
                          && track (st->a) != nullptr && track (st->b) != nullptr && track (st->group) != nullptr
                          && track (st->fx) != nullptr && st->bus >= 0;

        if (! ok)
            check (false, "Automation complète, "_fr + step + " : sauté, une piste de l'étape d'avant manque"_fr);

        return ok;
    };

    // ac1) Projet vide : aucune automation ; puis Voix A, Voix B, un groupe et une Reverb (envoi de Voix A)
    steps.push_back ([sp, st, check, info, track, outDir] (std::function<void()> next)
    {
        info ("--- Automation complète ---"_fr);
        VocalSession::Settings s;
        s.name = "Automation complete";
        st->folder = outDir.getChildFile ("automation-complete");
        st->folder.deleteRecursively();
        st->folder.createDirectory();
        const bool created = sp->createSessionForTest (s, st->folder);
        auto& edit = *sp->getEdit();

        int curves = 0;

        for (auto* p : te::getAllPlugins (edit, true))
            for (auto* param : p->getAutomatableParameters())
                if (param->hasAutomationPoints())
                    ++curves;

        check (created && te::getAudioTracks (edit).isEmpty() && curves == 0,
               "Projet vide : aucune piste, aucune courbe d'automation (Master compris)"_fr);

        auto* a = addToneTrack (edit, st->folder, "Voix A", 1000.0);
        auto* b = addToneTrack (edit, st->folder, "Voix B", 700.0);

        if (a == nullptr || b == nullptr)
        {
            check (false, "Automation complète : les pistes de test se créent"_fr);
            next();
            return;
        }

        st->a = a->itemID;
        st->b = b->itemID;
        auto g = Tracks::createGroup (edit, "Groupe voix", {}, { a }, nullptr);
        auto fx = Tracks::createFxGroup (edit, "Reverb", {}, te::ReverbPlugin::xmlTypeName, { a }, -12.0f, nullptr);
        st->group = g.track != nullptr ? g.track->itemID : te::EditItemID();
        st->fx = fx.track != nullptr ? fx.track->itemID : te::EditItemID();
        st->bus = fx.track != nullptr ? Tracks::getFxBus (*fx.track) : -1;

        // Une Reverb aussi en insert de Voix A (un effet déjà présent)
        a->pluginList.insertPlugin (edit.getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {}), 0, nullptr);

        check (g.track != nullptr && fx.track != nullptr && st->bus >= 0 && VocalSession::getSend (*a, st->bus) != nullptr,
               "Pistes de test : Voix A (vers « Groupe voix », envoi vers « Reverb » à -12 dB, une Reverb en insert), Voix B"_fr);
        next();
    });

    // ac2) Les réglages automatisables, avec des valeurs en français
    steps.push_back ([sp, st, check, track, ready] (std::function<void()> next)
    {
        if (! ready ("ac2")) { next(); return; }

        auto* a = track (st->a);
        auto* g = track (st->group);
        juce::StringArray groups, names;
        te::AutomatableParameter* sendParam = nullptr;
        juce::String pluginValue;

        for (auto& [group, p] : Automation::getCandidates (*a))
        {
            groups.addIfNotAlreadyThere (group);
            names.add (Automation::getDisplayName (*p));

            if (Automation::isSendLevel (*p))
                sendParam = p;
            else if (group != "Piste" && group != "Envois" && pluginValue.isEmpty() && p->valueToString (p->getCurrentValue()).contains ("."))
                pluginValue = Automation::formatValue (*p, p->getCurrentValue());
        }

        const auto sendText = sendParam != nullptr ? Automation::formatValue (*sendParam, sendParam->getCurrentValue()) : juce::String();
        bool groupOk = false;

        for (auto& [group, p] : Automation::getCandidates (*g))
            groupOk = groupOk || Automation::getDisplayName (*p) == "Volume";

        bool frenchDecimal = true;

        for (int i = 1; i + 1 < pluginValue.length(); ++i)
            if (pluginValue[i] == '.' && juce::CharacterFunctions::isDigit (pluginValue[i - 1]) && juce::CharacterFunctions::isDigit (pluginValue[i + 1]))
                frenchDecimal = false;

        check (groups.contains ("Piste") && groups.contains ("Envois") && names.contains ("Volume") && names.contains ("Panoramique")
                 && names.contains ("Envoi vers « Reverb »"_fr) && sendText == "-12,0 dB" && groupOk && frenchDecimal,
               "Automatisables : volume, panoramique, envoi (« Envoi vers Reverb », "_fr + sendText + "), effets ("
                 + juce::String (names.size() - 3) + " réglages, ex. "_fr + pluginValue + "), et le volume du groupe");
        next();
    });

    // ac3) En lecture, la courbe pilote le réglage toute seule : envoi de Voix A et volume du groupe
    steps.push_back ([sp, st, track, ready, settle] (std::function<void()> next)
    {
        if (! ready ("ac3")) { next(); return; }

        auto& edit = *sp->getEdit();
        auto* a = track (st->a);
        auto* g = track (st->group);
        auto* send = VocalSession::getSend (*a, st->bus)->gain.get();
        auto* gv = Automation::getVolume (*g);
        edit.getUndoManager().beginNewTransaction ("Test");

        for (auto [p, db0, db1] : { std::tuple<te::AutomatableParameter*, float, float> { send, -12.0f, -40.0f }, { gv, 0.0f, -6.0f } })
        {
            Automation::clear (*p);
            Automation::addPoint (*p, 0.0, pos (db0));
            Automation::addPoint (*p, 0.8, pos (db0));
            Automation::addPoint (*p, 1.0, pos (db1));
            Automation::addPoint (*p, 3.0, pos (db1));
        }

        Automation::setMode (*a, te::AutomationMode::read);
        Automation::setMode (*g, te::AutomationMode::read);
        auto& tc = edit.getTransport();
        tc.looping = false;
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, check, track, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 0.3);
        auto* a = track (st->a);
        auto* g = track (st->group);
        const float sendEarly = a != nullptr ? Tracks::getSendDb (*a, st->bus) : 0.0f;
        const float groupEarly = g != nullptr ? g->getVolumePlugin()->getVolumeDb() : 1.0f;
        pumpAudio (edit.engine, 1.2);

        settle ([sp, st, check, track, sendEarly, groupEarly, next]
        {
            auto* a2 = track (st->a);
            auto* g2 = track (st->group);
            const float sendLate = a2 != nullptr ? Tracks::getSendDb (*a2, st->bus) : 0.0f;
            const float groupLate = g2 != nullptr ? g2->getVolumePlugin()->getVolumeDb() : 0.0f;
            sp->getEdit()->getTransport().stop (false, false);
            check (std::abs (sendEarly + 12.0f) < 0.5f && std::abs (sendLate + 40.0f) < 0.5f
                     && std::abs (groupEarly) < 0.3f && std::abs (groupLate + 6.0f) < 0.3f,
                   "En lecture, la courbe pilote le réglage toute seule : envoi "_fr + txt (sendEarly) + " puis " + txt (sendLate)
                     + " dB, volume du groupe " + txt (groupEarly) + " puis " + txt (groupLate) + " dB");
            next();
        });
    });

    // ac4) Le niveau d'un envoi s'écrit en Touch depuis la console (on tient la barre, puis on lâche)
    steps.push_back ([sp, st, track, ready, settle] (std::function<void()> next)
    {
        if (! ready ("ac4")) { next(); return; }

        auto& edit = *sp->getEdit();
        auto* a = track (st->a);
        auto* send = VocalSession::getSend (*a, st->bus);
        edit.getUndoManager().beginNewTransaction ("Test");
        Automation::clear (*send->gain);
        send->setGainDb (-12.0f);
        Automation::setMode (*a, te::AutomationMode::touch);

        if (! sp->isMixerShown())
            sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

        sp->getArrangeView()->getViewState().setSelectedTrack (a);
        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 300);
    });

    steps.push_back ([sp, st, check, track, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        auto* strip = sp->getMixerView() != nullptr ? sp->getMixerView()->findStrip (*track (st->a)) : nullptr;
        auto* sends = strip != nullptr ? strip->getSends() : nullptr;
        const int row = sends != nullptr ? sends->getFxTracks().indexOf (track (st->fx)) : -1;

        if (row < 0)
        {
            check (false, "Console : la liste des envois de Voix A existe"_fr);
            edit.getTransport().stop (false, false);
            next();
            return;
        }

        pumpAudio (edit.engine, 0.4);
        auto bar = sends->getBarArea (row);
        const juce::Point<float> at ((float) bar.getX() + pos (-20.0f) * (float) bar.getWidth(), (float) bar.getCentreY());
        sendMouse (*sends, MouseAction::down, at, at);
        pumpAudio (edit.engine, 0.3);

        settle ([sp, st, check, track, settle, next, at]
        {
            auto& e = *sp->getEdit();
            pumpAudio (e.engine, 0.2);

            if (auto* s = sp->getMixerView()->findStrip (*track (st->a)); s != nullptr && s->getSends() != nullptr)
                sendMouse (*s->getSends(), MouseAction::up, at, at);

            pumpAudio (e.engine, 0.5);
            e.getTransport().stop (false, false);

            settle ([sp, st, check, track, next]
            {
                if (auto* w = sp->getAutomationWriter())
                    w->checkNow();

                auto* a = track (st->a);
                auto* gain = VocalSession::getSend (*a, st->bus)->gain.get();
                const float v1 = dbOf (Automation::getValueAt (*gain, 0.6));
                const float v2 = dbOf (Automation::getValueAt (*gain, 1.35));
                check (gain->getCurve().getNumPoints() >= 2 && std::abs (v1 + 20.0f) < 1.0f && std::abs (v2 + 12.0f) < 0.3f,
                       "Écriture (Touch) : la barre d'envoi tenue dans la console écrit la courbe (0,6 s : "_fr + txt (v1)
                         + " dB), lâchée le niveau d'avant revient (1,35 s : "_fr + txt (v2) + " dB)");

                Automation::setMode (*a, te::AutomationMode::read);

                if (sp->isMixerShown())
                    sp->getCommandManager().invokeDirectly (CommandIDs::toggleMixer, false);

                next();
            }, 200);
        });
    });

    // ac5) Dessin à main levée (Alt+glisser) puis réglage fin (Maj+glisser) dans le couloir du volume de Voix B
    steps.push_back ([sp, st, check, track, ready] (std::function<void()> next)
    {
        if (! ready ("ac5")) { next(); return; }

        auto& edit = *sp->getEdit();
        auto& vs = sp->getArrangeView()->getViewState();
        auto& canvas = sp->getArrangeView()->getCanvas();
        auto* b = track (st->b);
        auto* volume = Automation::getVolume (*b);

        st->snapWas = vs.snapEnabled;
        vs.snapEnabled = false;
        vs.setPixelsPerSecond (200.0);
        vs.setViewStart (0.0);
        vs.setAutomationOpen (*b, true);

        for (auto& row : vs.getRows())
            if (row.track == b)
                vs.setScrollY (juce::jmax (0, row.y - 10));

        pump (100);
        auto lane = laneArea (vs, *b, Automation::getLanes (*b).indexOf (volume), canvas.getWidth());
        auto& curve = volume->getCurve();

        const juce::Point<float> from (vs.timeToX (0.5), yFor (*volume, pos (-20.0f), lane));
        const juce::Point<float> to (vs.timeToX (2.0), yFor (*volume, pos (0.0f), lane));
        dragMouse (canvas, from, to, juce::ModifierKeys::altModifier);

        const int drawn = curve.getNumPoints();
        const bool shape = drawn >= 5 && std::abs (curve.getPointTime (0).inSeconds() - 0.5) < 0.02
                             && std::abs (curve.getPointTime (drawn - 1).inSeconds() - 2.0) < 0.02
                             && curve.getPointValue (drawn - 1) > curve.getPointValue (0);
        edit.undo();
        const int afterUndo = curve.getNumPoints();
        check (shape && afterUndo == 0,
               "Alt+glisser dans le couloir : la courbe se dessine à main levée ("_fr + juce::String (drawn) + " points de 0,5 à 2 s, en montant) ; "
               "un seul Cmd+Z l'efface ("_fr + juce::String (afterUndo) + " point)");

        // Réglage fin : un point à 1 s vers -10 dB, Maj+glisser de 40 pixels vers le bas
        const juce::Point<float> p1 (vs.timeToX (1.0), yFor (*volume, pos (-10.0f), lane));
        clickMouse (canvas, p1);
        const float before = curve.getNumPoints() == 1 ? volume->valueRange.convertTo0to1 (curve.getPointValue (0)) : -1.0f;
        dragMouse (canvas, p1, p1 + juce::Point<float> (25.0f, 40.0f), juce::ModifierKeys::shiftModifier);
        const float after = curve.getNumPoints() == 1 ? volume->valueRange.convertTo0to1 (curve.getPointValue (0)) : -1.0f;
        const float expected = 40.0f / curveArea (lane).getHeight() * 0.1f;
        const bool fine = curve.getNumPoints() == 1 && std::abs ((before - after) - expected) < 0.01f
                            && std::abs (curve.getPointTime (0).inSeconds() - 1.0) < 0.006;
        check (fine, "Maj+glisser un point : réglage fin, dix fois plus précis, le temps ne bouge pas ("_fr
                       + Automation::formatValue (*volume, before >= 0.0f ? volume->valueRange.convertFrom0to1 (before) : 0.0f) + " vers "
                       + Automation::formatValue (*volume, after >= 0.0f ? volume->valueRange.convertFrom0to1 (after) : 0.0f) + ")");

        // Pour la suite : la courbe de Voix B, propre
        edit.getUndoManager().beginNewTransaction ("Test");
        Automation::clear (*volume);
        vs.snapEnabled = st->snapWas;
        next();
    });

    // ac6) Couper / rallumer : une courbe, toute une piste, tout le projet ; les courbes restent
    steps.push_back ([sp, st, check, track, ready, settle] (std::function<void()> next)
    {
        if (! ready ("ac6")) { next(); return; }

        auto& edit = *sp->getEdit();
        auto& vs = sp->getArrangeView()->getViewState();
        auto* a = track (st->a);
        auto* g = track (st->group);
        auto* pan = Automation::getPan (*a);
        auto* volume = Automation::getVolume (*a);
        auto* send = VocalSession::getSend (*a, st->bus)->gain.get();
        edit.getUndoManager().beginNewTransaction ("Test");
        Automation::addPoint (*pan, 0.0, -1.0f);
        Automation::addPoint (*pan, 2.0, 1.0f);
        Automation::addPoint (*volume, 0.0, pos (-3.0f));
        Automation::addPoint (*volume, 2.0, pos (-9.0f));

        // Une courbe (Alt+clic sur le nom fait la même chose)
        AutomationActions::toggleCurve (vs, *a, Automation::keyFor (*pan));
        const bool curveOff = ! Automation::isCurveOn (*pan) && pan->getCurve().getNumPoints() == 2;
        edit.undo();
        const bool curveUndo = Automation::isCurveOn (*pan);
        AutomationActions::toggleCurve (vs, *a, Automation::keyFor (*pan));     // la panoramique reste coupée pour la suite
        check (curveOff && curveUndo, "Couper une courbe : elle ne pilote plus le réglage, ses 2 points restent ; Cmd+Z la rallume"_fr);

        // Toute la piste (Maj+A sur la piste choisie) : tout est coupé ; rallumée, la panoramique coupée à la main le reste
        vs.setSelectedTrack (a);
        auto& cm = sp->getCommandManager();
        const auto keys = cm.getKeyMappings()->getKeyPressesAssignedToCommand (CommandIDs::toggleTrackAutomation);
        cm.getKeyMappings()->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::shiftModifier, 0), sp.getComponent());
        pump (100);
        const bool trackOff = ! Automation::isTrackOn (*a) && ! Automation::isCurveOn (*volume) && ! Automation::isCurveOn (*send)
                                && volume->getCurve().getNumPoints() == 2;
        cm.getKeyMappings()->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::shiftModifier, 0), sp.getComponent());
        pump (100);
        const bool trackOn = Automation::isTrackOn (*a) && Automation::isCurveOn (*volume) && Automation::isCurveOn (*send) && ! Automation::isCurveOn (*pan);
        AutomationActions::toggleTrack (vs, *a);
        edit.undo();
        const bool trackUndo = Automation::isTrackOn (*a) && Automation::isCurveOn (*volume);
        check (keys.contains (juce::KeyPress ('a', juce::ModifierKeys::shiftModifier, 0)) && trackOff && trackOn && trackUndo,
               "Maj+A : l'automation de la piste coupée (courbes gardées), puis rallumée ; la courbe coupée à la main le reste ; Cmd+Z annule"_fr);

        // Tout le projet (Cmd+Maj+A) : plus rien n'est joué, rien n'est effacé
        Automation::setReading (edit, false);
        const bool globalOff = ! Automation::isReading (edit) && ! edit.getAutomationRecordManager().isReadingAutomation()
                                 && volume->getCurve().getNumPoints() == 2 && Automation::getVolume (*g)->getCurve().getNumPoints() == 4;
        Automation::setReading (edit, true);
        const auto globalKeys = cm.getKeyMappings()->getKeyPressesAssignedToCommand (CommandIDs::toggleAutomationRead);
        check (globalOff && Automation::isReading (edit)
                 && globalKeys.contains (juce::KeyPress ('a', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)),
               "Lire l'automation (Cmd+Maj+A, tout le projet) : coupée, plus rien n'est joué et les courbes restent ; remise"_fr);

        // Pendant la lecture : la piste « Groupe voix » coupée, son volume ne suit plus la courbe
        AutomationActions::toggleTrack (vs, *g);
        g->getVolumePlugin()->setVolumeDb (-2.0f);
        auto& tc = edit.getTransport();
        tc.setPosition (0_tp);
        tc.play (false);
        settle (next, 80);
    });

    steps.push_back ([sp, st, check, track, settle] (std::function<void()> next)
    {
        auto& edit = *sp->getEdit();
        pumpAudio (edit.engine, 1.5);

        settle ([sp, st, check, track, next]
        {
            auto* g = track (st->group);
            const float v = g != nullptr ? g->getVolumePlugin()->getVolumeDb() : 0.0f;
            sp->getEdit()->getTransport().stop (false, false);
            check (g != nullptr && std::abs (v + 2.0f) < 0.3f && Automation::getVolume (*g)->getCurve().getNumPoints() == 4,
                   "Piste coupée pendant la lecture : son volume reste fixe ("_fr + txt (v) + " dB) au lieu de suivre la courbe (-6 dB), courbe gardée");

            if (g != nullptr)
                AutomationActions::toggleTrack (sp->getArrangeView()->getViewState(), *g);

            next();
        });
    });

    // ac7) Effacer une courbe ou toute l'automation d'une piste : compte exact, confirmation, Cmd+Z
    steps.push_back ([sp, st, check, track, ready] (std::function<void()> next)
    {
        if (! ready ("ac7")) { next(); return; }

        auto& edit = *sp->getEdit();
        auto& vs = sp->getArrangeView()->getViewState();
        auto* a = track (st->a);
        const int curves = Automation::getAutomated (*a).size();
        const int points = Automation::countPoints (*a);

        // La confirmation : Annuler n'efface rien
        AutomationActions::askClearTrack (vs, *a);
        pump (200);
        auto* box = findAlert();
        const auto okText = "Effacer "_fr + juce::String (curves) + " courbes";
        const bool asked = box != nullptr && box->getName() == "Effacer l'automation de la piste"_fr
                             && box->getButton (okText) != nullptr && box->getButton ("Annuler") != nullptr;

        if (box != nullptr)
            box->exitModalState (0);

        pump (200);
        const bool kept = Automation::countPoints (*a) == points;

        auto texts = menuTexts (AutomationActions::createTrackMenu (vs, *a));
        const bool inMenu = texts.contains ("Effacer toute l'automation de la piste ("_fr + AutomationActions::describe (*a) + ")...")
                              && texts.contains ("Couper l'automation de la piste (les courbes restent)"_fr)
                              && texts.contains ("Voix B");
        check (curves == 3 && asked && kept && inMenu,
               "Effacer toute l'automation de Voix A : confirmation (« "_fr + okText + " » / « Annuler »), Annuler n'efface rien ; menu : "_fr
                 + texts.joinIntoString (" | "));

        const auto text = AutomationActions::clearTrackNow (*a);
        const bool cleared = Automation::getAutomated (*a).isEmpty()
                               && text.contains (juce::String (curves) + " courbes, " + juce::String (points) + " points");
        edit.undo();
        const bool back = Automation::getAutomated (*a).size() == curves && Automation::countPoints (*a) == points;
        check (cleared && back, "Effacée : "_fr + text + " ; Cmd+Z remet les "_fr + juce::String (curves) + " courbes");

        // Une seule courbe
        auto* volume = Automation::getVolume (*a);
        AutomationActions::askClearCurve (vs, *a, Automation::keyFor (*volume));
        pump (200);
        box = findAlert();
        const bool askedCurve = box != nullptr && box->getButton ("Effacer 2 points") != nullptr;

        if (box != nullptr)
            box->exitModalState (0);

        pump (200);
        const auto curveText = AutomationActions::clearCurveNow (*a, Automation::keyFor (*volume));
        const bool curveCleared = ! volume->hasAutomationPoints() && Automation::getAutomated (*a).size() == curves - 1;
        edit.undo();
        check (askedCurve && curveCleared && volume->getCurve().getNumPoints() == 2,
               "Effacer une courbe : confirmation (« Effacer 2 points »), puis "_fr + curveText + " ; Cmd+Z la remet");
        next();
    });

    // ac8) Copier l'automation de Voix A vers Voix B
    steps.push_back ([sp, st, check, track, ready] (std::function<void()> next)
    {
        if (! ready ("ac8")) { next(); return; }

        auto& edit = *sp->getEdit();
        auto* a = track (st->a);
        auto* b = track (st->b);
        const auto text = AutomationActions::copyNow (*a, *b);
        auto* av = Automation::getVolume (*a);
        auto* bv = Automation::getVolume (*b);
        bool same = bv->getCurve().getNumPoints() == av->getCurve().getNumPoints();

        for (int i = 0; same && i < av->getCurve().getNumPoints(); ++i)
            same = std::abs (av->getCurve().getPointValue (i) - bv->getCurve().getPointValue (i)) < 1.0e-5f
                     && std::abs (av->getCurve().getPointTime (i).inSeconds() - bv->getCurve().getPointTime (i).inSeconds()) < 1.0e-6;

        const bool panCopied = Automation::getPan (*b)->getCurve().getNumPoints() == 2 && ! Automation::isCurveOn (*Automation::getPan (*b));
        const bool missing = text.contains ("Envoi vers « Reverb »"_fr) && text.contains ("Pas copi");
        edit.undo();
        const bool undone = ! Automation::getVolume (*b)->hasAutomationPoints();
        check (same && panCopied && missing && undone && Automation::isShown (*b),
               "Copier l'automation vers Voix B : volume et panoramique (coupée, comme sur Voix A) copiés ; l'envoi non (Voix B n'a pas d'envoi) ; Cmd+Z annule. "_fr
                 + text);

        // Pour la sauvegarde : la copie refaite, et l'automation de Voix B coupée
        AutomationActions::copyNow (*a, *b);
        edit.getUndoManager().beginNewTransaction ("Test");
        Automation::setTrackOn (*b, false);
        next();
    });

    // ac9) Enregistré puis rouvert : courbes, courbe coupée, piste coupée, envoi automatisé
    steps.push_back ([sp, st, check, track, ready] (std::function<void()> next)
    {
        if (! ready ("ac9")) { next(); return; }

        auto* a = track (st->a);
        const int aPoints = Automation::countPoints (*a);
        te::EditFileOperations (*sp->getEdit()).save (false, true, false);
        const bool reopened = sp->reopenSessionForTest();
        pump (300);
        a = track (st->a);
        auto* b = track (st->b);
        bool kept = reopened && a != nullptr && b != nullptr;

        if (kept)
        {
            auto send = VocalSession::getSend (*a, st->bus);
            kept = Automation::countPoints (*a) == aPoints && send != nullptr && send->gain->hasAutomationPoints()
                     && ! Automation::isCurveOn (*Automation::getPan (*a)) && Automation::isCurveOn (*Automation::getVolume (*a))
                     && ! Automation::isTrackOn (*b) && ! Automation::isCurveOn (*Automation::getVolume (*b))
                     && Automation::getVolume (*b)->getCurve().getNumPoints() == 2;

            sp->getArrangeView()->getViewState().edit.getUndoManager().beginNewTransaction ("Test");
            Automation::setTrackOn (*b, true);
            kept = kept && Automation::isCurveOn (*Automation::getVolume (*b)) && ! Automation::isCurveOn (*Automation::getPan (*b));
        }

        check (kept, "Enregistré puis rouvert : les courbes de Voix A ("_fr + juce::String (aPoints)
                       + " points, envoi compris), la panoramique coupée, la piste Voix B coupée ; rallumée, ses courbes rejouent"_fr);
        next();
    });
}
