#include "Automation.h"
#include "EditHelpers.h"
#include "Mixer.h"
#include "Tracks.h"
#include "VocalSession.h"

namespace Automation
{

namespace
{
    const juce::Identifier lanesProperty ("docartAutomationLanes");
    const juce::Identifier shownProperty ("docartAutomationShown");
    const juce::Identifier trackOffProperty ("docartAutomationOff");          // l'automation de la piste est coupée
    const juce::Identifier offBeforeProperty ("docartAutomationOffBefore");   // les courbes déjà coupées avant

    juce::StringArray getKeys (te::AudioTrack& t)
    {
        return juce::StringArray::fromTokens (t.state.getProperty (lanesProperty).toString(), "|", {});
    }

    void setKeys (te::AudioTrack& t, const juce::StringArray& keys)
    {
        // L'affichage des couloirs n'est pas une action à annuler (c'est la vue, pas le son)
        t.state.setProperty (lanesProperty, keys.joinIntoString ("|"), nullptr);
    }

    juce::UndoManager* um (te::AutomatableParameter& p)
    {
        return &p.getEdit().getUndoManager();
    }
}

bool isShown (te::AudioTrack& t)
{
    return (bool) t.state.getProperty (shownProperty, false);
}

void setShown (te::AudioTrack& t, bool b)
{
    t.state.setProperty (shownProperty, b, nullptr);
}

bool hasAnyAutomation (te::AudioTrack& t)
{
    for (auto* p : t.getAllAutomatableParams())
        if (p->hasAutomationPoints())
            return true;

    return false;
}

juce::String formatValue (te::AutomatableParameter& p, float value)
{
    if (isFaderLevel (p))
    {
        const float db = Mixer::faderPositionToDb (value);

        if (db <= -99.0f)
            return "-inf dB";

        return (db > 0.05f ? "+" : "") + juce::String (std::abs (db) < 0.05f ? 0.0f : db, 1).replaceCharacter ('.', ',') + " dB";
    }

    if (p.paramID == "pan" && dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()) != nullptr)
        return Mixer::formatPan (value);

    auto text = p.valueToString (value).trim();
    const auto label = p.getLabel().trim();

    if (label.isNotEmpty() && ! text.endsWithIgnoreCase (label))
        text << " " << label;

    // Les nombres à la française : virgule décimale (« 1,25 kHz »)
    juce::String french;

    for (int i = 0; i < text.length(); ++i)
    {
        const bool decimalPoint = text[i] == '.' && i > 0 && i + 1 < text.length()
                                    && juce::CharacterFunctions::isDigit (text[i - 1]) && juce::CharacterFunctions::isDigit (text[i + 1]);
        french << (decimalPoint ? juce::juce_wchar (',') : text[i]);
    }

    return french;
}

juce::String keyFor (te::AutomatableParameter& p)
{
    if (auto plugin = p.getPlugin())
        return plugin->itemID.toString() + "/" + p.paramID;

    return p.paramID;
}

te::AutomatableParameter* findByKey (te::AudioTrack& t, const juce::String& key)
{
    for (auto* p : t.getAllAutomatableParams())
        if (keyFor (*p) == key)
            return p;

    return nullptr;
}

juce::Array<te::AutomatableParameter*> getLanes (te::AudioTrack& t)
{
    juce::Array<te::AutomatableParameter*> lanes;

    for (auto& key : getKeys (t))
        if (auto* p = findByKey (t, key))
            lanes.addIfNotAlreadyThere (p);

    return lanes;
}

void addLane (te::AudioTrack& t, te::AutomatableParameter& p)
{
    auto keys = getKeys (t);
    keys.addIfNotAlreadyThere (keyFor (p));
    setKeys (t, keys);
}

void removeLane (te::AudioTrack& t, int laneIndex)
{
    auto lanes = getLanes (t);

    if (! juce::isPositiveAndBelow (laneIndex, lanes.size()))
        return;

    auto keys = getKeys (t);
    keys.removeString (keyFor (*lanes[laneIndex]));
    setKeys (t, keys);
}

void replaceLane (te::AudioTrack& t, int laneIndex, te::AutomatableParameter& p)
{
    auto lanes = getLanes (t);

    if (! juce::isPositiveAndBelow (laneIndex, lanes.size()))
    {
        addLane (t, p);
        return;
    }

    juce::StringArray keys;

    for (int i = 0; i < lanes.size(); ++i)
        keys.addIfNotAlreadyThere (i == laneIndex ? keyFor (p) : keyFor (*lanes[i]));

    setKeys (t, keys);
}

te::AutomatableParameter* getVolume (te::AudioTrack& t)
{
    auto* v = t.getVolumePlugin();
    return v != nullptr ? v->volParam.get() : nullptr;
}

te::AutomatableParameter* getPan (te::AudioTrack& t)
{
    auto* v = t.getVolumePlugin();
    return v != nullptr ? v->panParam.get() : nullptr;
}

juce::String getDisplayName (te::AutomatableParameter& p)
{
    if (auto* plugin = p.getPlugin())
    {
        if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) != nullptr)
        {
            if (p.paramID == "volume")  return "Volume";
            if (p.paramID == "pan")     return "Panoramique";
        }

        if (auto send = dynamic_cast<te::AuxSendPlugin*> (plugin))
        {
            const int bus = send->getBusNumber();
            juce::String name = send->edit.getAuxBusName (bus);

            for (auto fx : Tracks::getFxTracks (send->edit))
                if (Tracks::getFxBus (*fx) == bus)
                    name = fx->getName();

            return "Envoi vers « "_fr + (name.isNotEmpty() ? name : juce::String (bus + 1)) + " »"_fr;
        }

        return EditHelpers::getPluginDisplayName (*plugin).upToFirstOccurrenceOf (" (", false, false) + " : " + p.getParameterName();
    }

    return p.getParameterName();
}

std::vector<std::pair<juce::String, te::AutomatableParameter*>> getCandidates (te::AudioTrack& t)
{
    std::vector<std::pair<juce::String, te::AutomatableParameter*>> list;

    if (auto* v = getVolume (t))
        list.push_back ({ "Piste", v });

    if (auto* p = getPan (t))
        list.push_back ({ "Piste", p });

    // Le niveau des envois vers les pistes d'effet
    for (auto* plugin : t.pluginList)
        if (auto send = dynamic_cast<te::AuxSendPlugin*> (plugin))
            list.push_back ({ "Envois", send->gain.get() });

    for (auto* plugin : t.pluginList)
    {
        if (! EditHelpers::isUserPlugin (*plugin))
            continue;

        const auto group = EditHelpers::getPluginDisplayName (*plugin).upToFirstOccurrenceOf (" (", false, false);

        for (auto* p : plugin->getAutomatableParameters())
            list.push_back ({ group, p });
    }

    return list;
}

//==============================================================================
int addPoint (te::AutomatableParameter& p, double seconds, float value)
{
    const auto range = p.getValueRange();
    const int index = p.getCurve().addPoint (te::TimePosition::fromSeconds (juce::jmax (0.0, seconds)),
                                             juce::jlimit (range.getStart(), range.getEnd(), value), 0.0f, um (p));

    // Une nouvelle courbe sur une piste dont l'automation est coupée : coupée elle aussi
    if (auto* t = dynamic_cast<te::AudioTrack*> (p.getTrack()); t != nullptr && ! isTrackOn (*t) && isCurveOn (p))
        setCurveOn (p, false);

    return index;
}

int movePoint (te::AutomatableParameter& p, int index, double seconds, float value)
{
    const auto range = p.getValueRange();
    return p.getCurve().movePoint (p, index, te::TimePosition::fromSeconds (juce::jmax (0.0, seconds)),
                                   juce::jlimit (range.getStart(), range.getEnd(), value), false, um (p));
}

void removePoint (te::AutomatableParameter& p, int index)
{
    if (juce::isPositiveAndBelow (index, p.getCurve().getNumPoints()))
        p.getCurve().removePoint (index, um (p));
}

void clear (te::AutomatableParameter& p)
{
    p.getCurve().clear (um (p));
}

float getValueAt (te::AutomatableParameter& p, double seconds)
{
    return p.getCurve().getValueAt (te::TimePosition::fromSeconds (seconds), p.getCurrentBaseValue());
}

int findPoint (te::AutomatableParameter& p, double seconds, float normalised, double maxSeconds, float maxNormDelta)
{
    auto& curve = p.getCurve();
    int best = -1;
    double bestScore = 1.0e9;

    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        const double dt = std::abs (curve.getPointTime (i).inSeconds() - seconds);
        const float dv = std::abs (p.valueRange.convertTo0to1 (curve.getPointValue (i)) - normalised);

        if (dt <= maxSeconds && dv <= maxNormDelta)
        {
            const double score = dt / maxSeconds + dv / maxNormDelta;

            if (score < bestScore)
            {
                bestScore = score;
                best = i;
            }
        }
    }

    return best;
}

//==============================================================================
//==============================================================================
// Automation complète
//==============================================================================
bool isSendLevel (te::AutomatableParameter& p)
{
    if (auto send = dynamic_cast<te::AuxSendPlugin*> (p.getPlugin()))
        return &p == send->gain.get();

    return false;
}

bool isFaderLevel (te::AutomatableParameter& p)
{
    return (p.paramID == "volume" && dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()) != nullptr) || isSendLevel (p);
}

bool isCurveOn (te::AutomatableParameter& p)
{
    return ! p.getCurve().bypass.get();
}

void setCurveOn (te::AutomatableParameter& p, bool on)
{
    auto& curve = p.getCurve();

    // Par l'état de la courbe, pour que Cmd+Z remette le choix d'avant
    if (curve.state.isValid())
        curve.state.setProperty (te::IDs::bypass, ! on, um (p));
    else
        curve.bypass = ! on;
}

juce::Array<te::AutomatableParameter*> getAutomated (te::AudioTrack& t)
{
    juce::Array<te::AutomatableParameter*> list;

    for (auto* p : t.getAllAutomatableParams())
        if (p->hasAutomationPoints())
            list.add (p);

    return list;
}

int countPoints (te::AudioTrack& t)
{
    int n = 0;

    for (auto* p : getAutomated (t))
        n += p->getCurve().getNumPoints();

    return n;
}

bool isTrackOn (te::AudioTrack& t)
{
    return ! (bool) t.state.getProperty (trackOffProperty, false);
}

void setTrackOn (te::AudioTrack& t, bool on)
{
    if (isTrackOn (t) == on)
        return;

    auto* undo = &t.edit.getUndoManager();
    const auto automated = getAutomated (t);

    if (! on)
    {
        // On retient les courbes déjà coupées une à une : elles le resteront quand on rallumera la piste
        juce::StringArray offBefore;

        for (auto* p : automated)
            if (! isCurveOn (*p))
                offBefore.add (keyFor (*p));

        t.state.setProperty (offBeforeProperty, offBefore.joinIntoString ("|"), undo);
        t.state.setProperty (trackOffProperty, true, undo);

        for (auto* p : automated)
            setCurveOn (*p, false);
    }
    else
    {
        const auto offBefore = juce::StringArray::fromTokens (t.state.getProperty (offBeforeProperty).toString(), "|", {});

        for (auto* p : automated)
            setCurveOn (*p, ! offBefore.contains (keyFor (*p)));

        t.state.removeProperty (trackOffProperty, undo);
        t.state.removeProperty (offBeforeProperty, undo);
    }
}

int clearTrack (te::AudioTrack& t)
{
    int n = 0;

    for (auto* p : getAutomated (t))
    {
        n += p->getCurve().getNumPoints();
        clear (*p);
    }

    return n;
}

te::AutomatableParameter* findMatching (te::AudioTrack& destination, te::AutomatableParameter& p)
{
    auto* plugin = p.getPlugin();

    if (plugin == nullptr)
        return nullptr;

    // Volume et panoramique de la piste
    if (auto source = p.getTrack(); source != nullptr && dynamic_cast<te::VolumeAndPanPlugin*> (plugin) != nullptr)
        if (auto* at = dynamic_cast<te::AudioTrack*> (source); at != nullptr && plugin == at->getVolumePlugin())
            return p.paramID == "volume" ? getVolume (destination) : p.paramID == "pan" ? getPan (destination) : nullptr;

    // Envoi : seulement si la piste d'arrivée envoie déjà vers le même bus
    if (auto send = dynamic_cast<te::AuxSendPlugin*> (plugin))
    {
        auto other = VocalSession::getSend (destination, send->getBusNumber());
        return other != nullptr ? other->gain.get() : nullptr;
    }

    // Le même effet : même type, dans le même ordre parmi les effets de ce type
    auto* source = dynamic_cast<te::AudioTrack*> (p.getTrack());

    if (source == nullptr)
        return nullptr;

    int nth = 0;

    for (auto* q : source->pluginList)
    {
        if (q == plugin)
            break;

        if (q->getPluginType() == plugin->getPluginType() && q->getName() == plugin->getName())
            ++nth;
    }

    for (auto* q : destination.pluginList)
    {
        if (q->getPluginType() != plugin->getPluginType() || q->getName() != plugin->getName())
            continue;

        if (nth-- > 0)
            continue;

        for (auto* candidate : q->getAutomatableParameters())
            if (candidate->paramID == p.paramID)
                return candidate;

        return nullptr;
    }

    return nullptr;
}

CopyResult copyTrack (te::AudioTrack& from, te::AudioTrack& to)
{
    CopyResult r;

    if (&from == &to)
        return r;

    for (auto* p : getAutomated (from))
    {
        auto* target = findMatching (to, *p);

        if (target == nullptr)
        {
            r.missing.add (getDisplayName (*p));
            continue;
        }

        auto& curve = p->getCurve();
        clear (*target);

        for (int i = 0; i < curve.getNumPoints(); ++i)
            target->getCurve().addPoint (curve.getPointTime (i), curve.getPointValue (i), curve.getPointCurve (i), um (*target));

        setCurveOn (*target, isCurveOn (*p) && isTrackOn (to));
        addLane (to, *target);
        ++r.curves;
        r.points += curve.getNumPoints();
    }

    if (r.curves > 0)
        setShown (to, true);

    return r;
}

int drawTo (te::AutomatableParameter& p, double fromSeconds, double toSeconds, float value)
{
    auto& curve = p.getCurve();
    const double a = juce::jmin (fromSeconds, toSeconds), b = juce::jmax (fromSeconds, toSeconds);
    const bool forward = toSeconds >= fromSeconds;

    // Le trait passe par-dessus : les anciens points sous le trait s'en vont (le point d'où l'on vient reste)
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const double t = curve.getPointTime (i).inSeconds();
        const bool inside = forward ? (t > a + 1.0e-6 && t <= b + 1.0e-6) : (t >= a - 1.0e-6 && t < b - 1.0e-6);

        if (inside)
            curve.removePoint (i, um (p));
    }

    return addPoint (p, toSeconds, value);
}

te::AutomationMode getMode (te::Track& t)
{
    return t.automationMode.get();
}

void setMode (te::Track& t, te::AutomationMode m)
{
    t.edit.getUndoManager().beginNewTransaction ("Mode d'automation : "_fr + getModeName (m));
    t.automationMode = m;
}

juce::String getModeName (te::AutomationMode m)
{
    switch (m)
    {
        case te::AutomationMode::touch: return "Touch";
        case te::AutomationMode::latch: return "Latch";
        case te::AutomationMode::write: return "Écriture"_fr;
        case te::AutomationMode::read:
        default:                        return "Lecture";
    }
}

std::array<te::AutomationMode, 4> getModes()
{
    return { te::AutomationMode::read, te::AutomationMode::touch, te::AutomationMode::latch, te::AutomationMode::write };
}

bool isReading (te::Edit& edit)
{
    return edit.getAutomationRecordManager().isReadingAutomation();
}

void setReading (te::Edit& edit, bool b)
{
    edit.getAutomationRecordManager().setReadingAutomation (b);
}

void prepareEdit (te::Edit& edit)
{
    edit.getAutomationRecordManager().setWritingAutomation (true);
}

//==============================================================================
Writer::Writer (te::Edit& e)
    : edit (e)
{
    edit.getTransport().addChangeListener (this);
}

Writer::~Writer()
{
    edit.getTransport().removeChangeListener (this);
    stopTimer();
    inhibitor.reset();
}

void Writer::takeSnapshot()
{
    watched.clear();

    for (auto* t : te::getAudioTracks (edit))
    {
        for (auto* p : t->getAllAutomatableParams())
        {
            Watched w;
            w.param = p;
            w.baseValue = p->getCurrentBaseValue();
            auto& curve = p->getCurve();

            for (int i = 0; i < curve.getNumPoints(); ++i)
                w.before.push_back (curve.getPoint (i));

            w.wasRecording = edit.getAutomationRecordManager().isParameterRecording (p);
            watched.push_back (std::move (w));
        }
    }
}

void Writer::changeListenerCallback (juce::ChangeBroadcaster*)
{
    auto& tc = edit.getTransport();
    const bool nowPlaying = tc.isPlaying() || tc.isRecording();

    if (nowPlaying == playing)
        return;

    playing = nowPlaying;

    if (playing)
    {
        takeSnapshot();
        ticksAfterStop = 0;
        startTimerHz (25);
    }
    else
    {
        ticksAfterStop = 0;
    }
}

void Writer::checkNow()
{
    auto& arm = edit.getAutomationRecordManager();
    bool anyRecording = false;

    for (auto& w : watched)
    {
        const bool rec = arm.isParameterRecording (w.param.get());

        // Le début d'un passage écrit : une nouvelle action à annuler, gardée d'un seul tenant jusqu'à la fin
        if (rec && ! w.wasRecording && inhibitor == nullptr)
        {
            edit.getUndoManager().beginNewTransaction ("Écriture d'automation"_fr);
            inhibitor = std::make_unique<te::Edit::UndoTransactionInhibitor> (edit);
        }

        if (w.wasRecording && ! rec)
            returnToCurveBefore (w);

        w.wasRecording = rec;
        anyRecording = anyRecording || rec;
    }

    if (! anyRecording)
        inhibitor.reset();
}

void Writer::timerCallback()
{
    checkNow();

    // Après l'arrêt, encore quelques tours : le moteur termine le Latch à l'arrêt
    if (! playing && ++ticksAfterStop > 3)
    {
        stopTimer();
        watched.clear();
    }
}

void Writer::returnToCurveBefore (Watched& w)
{
    auto& param = *w.param;
    auto& curve = param.getCurve();

    // En boucle, le passage écrit peut faire le tour : on laisse le moteur faire
    if (edit.getTransport().looping.get())
        return;

    // La fin du passage écrit : le dernier point qui n'existait pas au début de la lecture
    auto existedBefore = [&w] (const te::AutomationCurve::AutomationPoint& pt)
    {
        for (auto& b : w.before)
            if (std::abs (toUnderlying (b.time) - toUnderlying (pt.time)) < 1.0e-6 && std::abs (b.value - pt.value) < 1.0e-6f)
                return true;

        return false;
    };

    double writtenEnd = -1.0;

    for (int i = 0; i < curve.getNumPoints(); ++i)
        if (! existedBefore (curve.getPoint (i)))
            writtenEnd = juce::jmax (writtenEnd, curve.getPointTime (i).inSeconds());

    if (writtenEnd < 0.0)
        return;

    // La valeur que la courbe d'avant avait à cet endroit
    const double returnTime = writtenEnd + returnSeconds;
    float valueBefore = w.baseValue;

    if (! w.before.empty())
    {
        te::AutomationCurve old (edit, te::AutomationCurve::TimeBase::time);

        for (auto& b : w.before)
            old.addPoint (b.time, b.value, b.curve, nullptr);

        valueBefore = old.getValueAt (te::TimePosition::fromSeconds (returnTime), w.baseValue);
    }

    const auto at = te::TimePosition::fromSeconds (returnTime);

    if (std::abs (curve.getValueAt (at, param.getCurrentBaseValue()) - valueBefore) < 1.0e-5f)
        return;

    auto* um = &edit.getUndoManager();
    curve.removePointsInRegion (te::TimeRange (te::TimePosition::fromSeconds (writtenEnd + 1.0e-6), at), um);
    curve.addPoint (at, valueBefore, param.isDiscrete() ? 1.0f : 0.0f, um);
}

} // namespace Automation
