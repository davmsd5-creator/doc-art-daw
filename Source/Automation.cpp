#include "Automation.h"
#include "EditHelpers.h"
#include "Mixer.h"

namespace Automation
{

namespace
{
    const juce::Identifier lanesProperty ("docartAutomationLanes");
    const juce::Identifier shownProperty ("docartAutomationShown");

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
    if (dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()) != nullptr)
    {
        if (p.paramID == "volume")
        {
            const float db = Mixer::faderPositionToDb (value);

            if (db <= -99.0f)
                return "-inf dB";

            return (db > 0.05f ? "+" : "") + juce::String (std::abs (db) < 0.05f ? 0.0f : db, 1).replaceCharacter ('.', ',') + " dB";
        }

        if (p.paramID == "pan")
            return Mixer::formatPan (value);
    }

    auto text = p.valueToString (value).trim();
    const auto label = p.getLabel().trim();

    if (label.isNotEmpty() && ! text.endsWithIgnoreCase (label))
        text << " " << label;

    return text;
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
    return p.getCurve().addPoint (te::TimePosition::fromSeconds (juce::jmax (0.0, seconds)),
                                  juce::jlimit (range.getStart(), range.getEnd(), value), 0.0f, um (p));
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
