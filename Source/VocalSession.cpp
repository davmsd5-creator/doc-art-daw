#include "VocalSession.h"

namespace VocalSession
{

juce::String getStageText()
{
    return "V5 - Outils intelligents : le beat écouté, le mix des voix, le master"_fr;
}

juce::String getStageCaption()
{
    return "V5 - OUTILS INTELLIGENTS"_fr;
}

//==============================================================================
// Rôles des pistes
//==============================================================================
static const juce::Identifier roleProperty ("docartRole");
static const juce::Identifier keyRootProperty ("docartKeyRoot");
static const juce::Identifier keyMinorProperty ("docartKeyMinor");

static const char* roleIds[] = { "beat", "lead", "double", "backs", "choirs", "adlibs", "voice", "reverb", "delay", "bus", "other",
                                  "group", "fx" };

Role getRole (const te::Track& t)
{
    const auto id = t.state.getProperty (roleProperty).toString();

    for (int i = 0; i < (int) std::size (roleIds); ++i)
        if (id == roleIds[i])
            return (Role) i;

    return Role::other;
}

void setRole (te::Track& t, Role r)
{
    t.state.setProperty (roleProperty, roleIds[(int) r], nullptr);
}

juce::String getRoleLabel (Role r)
{
    switch (r)
    {
        case Role::beat:         return "BEAT";
        case Role::lead:         return "LEAD";
        case Role::doubleVoice:  return "DOUBLE";
        case Role::backs:        return "BACKS";
        case Role::choirs:       return "CHŒURS"_fr;
        case Role::adlibs:       return "AD-LIBS";
        case Role::voice:        return "VOIX";
        case Role::reverb:       return "RETOUR FX";
        case Role::delay:        return "RETOUR FX";
        case Role::bus:          return "BUS";
        case Role::group:        return "GROUPE";
        case Role::fx:           return "EFFET";
        case Role::other:        break;
    }

    return "AUDIO";
}

juce::String getRoleHint (Role r)
{
    switch (r)
    {
        case Role::beat:         return "Ton instru. Glisse ton beat ici (WAV, MP3...)."_fr;
        case Role::lead:         return "La voix principale."_fr;
        case Role::doubleVoice:  return "La doublure du lead : tu rechantes les mêmes phrases pour épaissir la voix."_fr;
        case Role::backs:        return "Les voix de fond qui soutiennent le lead."_fr;
        case Role::choirs:       return "Les chœurs : harmonies et refrains à plusieurs voix."_fr;
        case Role::adlibs:       return "Les ad-libs : cris, petites phrases, gimmicks entre les lignes."_fr;
        case Role::voice:        return "Une piste voix de plus, branchée sur le Bus Voix."_fr;
        case Role::reverb:       return "Retour d'effet : la réverbération partagée par toutes les voix (envois « Reverb »)."_fr;
        case Role::delay:        return "Retour d'effet : l'écho (croche pointée, calé sur le tempo) partagé par toutes les voix."_fr;
        case Role::bus:          return "Toutes les voix et leurs effets arrivent ici : un seul fader pour monter ou baisser toutes les voix."_fr;
        case Role::group:        return "Piste groupe : les pistes envoyées ici sont mixées ensemble. Un seul fader, un seul mute pour toutes."_fr;
        case Role::fx:           return "Piste d'effet : reçoit les envois des pistes (clic droit sur une piste, « Envois ») et renvoie l'effet."_fr;
        case Role::other:        break;
    }

    return "Piste audio."_fr;
}

juce::Colour getRoleColour (Role r)
{
    switch (r)
    {
        case Role::beat:         return juce::Colour (0xff6c7d96);
        case Role::lead:         return juce::Colour (0xffe2a52b);
        case Role::doubleVoice:  return juce::Colour (0xffde7f32);
        case Role::backs:        return juce::Colour (0xff2fb8a2);
        case Role::choirs:       return juce::Colour (0xff9575dd);
        case Role::adlibs:       return juce::Colour (0xffe25d82);
        case Role::voice:        return juce::Colour (0xffcfae6c);
        case Role::reverb:       return juce::Colour (0xff4691d8);
        case Role::delay:        return juce::Colour (0xff38b7d2);
        case Role::bus:          return juce::Colour (0xff42bd72);
        case Role::group:        return juce::Colour (0xff8fbf4a);
        case Role::fx:           return juce::Colour (0xff6f8ff0);
        case Role::other:        break;
    }

    return juce::Colour (0xff7d828c);
}

bool isVocal (Role r)
{
    return r == Role::lead || r == Role::doubleVoice || r == Role::backs
        || r == Role::choirs || r == Role::adlibs || r == Role::voice;
}

bool isReturnOrBus (Role r)
{
    return isGroupRole (r) || isFxRole (r);
}

bool isGroupRole (Role r)
{
    return r == Role::bus || r == Role::group;
}

bool isFxRole (Role r)
{
    return r == Role::reverb || r == Role::delay || r == Role::fx;
}

//==============================================================================
// Pistes
//==============================================================================
juce::Array<te::AudioTrack*> getAllTracks (te::Edit& edit)
{
    return EditHelpers::getTracks (edit);
}

te::AudioTrack* findTrack (te::Edit& edit, Role r)
{
    for (auto t : getAllTracks (edit))
        if (getRole (*t) == r)
            return t;

    return nullptr;
}

juce::Array<te::AudioTrack*> getVocalTracks (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> list;

    for (auto t : getAllTracks (edit))
        if (isVocal (getRole (*t)))
            list.add (t);

    return list;
}

juce::String getOutputName (te::AudioTrack& t)
{
    if (auto dest = t.getOutput().getDestinationTrack())
        return dest->getName();

    return "Master";
}

te::AuxSendPlugin* getSend (te::AudioTrack& t, int bus)
{
    for (auto p : t.pluginList)
        if (auto send = dynamic_cast<te::AuxSendPlugin*> (p))
            if (send->getBusNumber() == bus)
                return send;

    return nullptr;
}

//==============================================================================
// Tonalité
//==============================================================================
juce::StringArray getNoteNames()
{
    return { "Do", "Do#", "Ré"_fr, "Mib", "Mi", "Fa", "Fa#", "Sol", "Lab", "La", "Sib", "Si" };
}

int getKeyRoot (const te::Edit& edit)
{
    return juce::jlimit (0, 11, (int) edit.state.getProperty (keyRootProperty, 9));
}

bool isMinor (const te::Edit& edit)
{
    return (bool) edit.state.getProperty (keyMinorProperty, true);
}

void setKey (te::Edit& edit, int root, bool minor)
{
    auto* um = &edit.getUndoManager();
    edit.state.setProperty (keyRootProperty, juce::jlimit (0, 11, root), um);
    edit.state.setProperty (keyMinorProperty, minor, um);
}

juce::String getKeyName (int root, bool minor)
{
    return getNoteNames()[juce::jlimit (0, 11, root)] + (minor ? " mineur" : " majeur");
}

juce::String getKeyName (const te::Edit& edit)
{
    return getKeyName (getKeyRoot (edit), isMinor (edit));
}

//==============================================================================
double findBpmInFileName (const juce::String& fileName)
{
    const auto s = fileName.toLowerCase();
    auto isSep = [] (juce::juce_wchar c) { return c == ' ' || c == '_' || c == '-' || c == '.' || c == ':' || c == '('; };
    auto isNum = [] (juce::juce_wchar c) { return juce::CharacterFunctions::isDigit (c) || c == ',' || c == '.'; };

    for (int idx = s.indexOf ("bpm"); idx >= 0; idx = s.indexOf (idx + 3, "bpm"))
    {
        // Le nombre juste avant : "98bpm", "98 BPM", "98_bpm"
        int end = idx;

        while (end > 0 && (s[end - 1] == ' ' || s[end - 1] == '_' || s[end - 1] == '-'))
            --end;

        int start = end;

        while (start > 0 && isNum (s[start - 1]))
            --start;

        auto before = s.substring (start, end).replaceCharacter (',', '.').trimCharactersAtEnd (".").getDoubleValue();

        if (before >= 50.0 && before <= 220.0)
            return before;

        // Le nombre juste après : "bpm98", "BPM 98"
        int a = idx + 3;

        while (a < s.length() && isSep (s[a]))
            ++a;

        int b = a;

        while (b < s.length() && isNum (s[b]))
            ++b;

        auto after = s.substring (a, b).replaceCharacter (',', '.').trimCharactersAtEnd (".").getDoubleValue();

        if (after >= 50.0 && after <= 220.0)
            return after;
    }

    return 0.0;
}

void updateDelayTime (te::Edit& edit)
{
    if (auto t = findTrack (edit, Role::delay))
        for (auto p : t->pluginList)
            if (auto d = dynamic_cast<te::DelayPlugin*> (p))
                d->lengthMs = juce::jlimit (20, 2000, juce::roundToInt (60000.0 / juce::jmax (30.0, EditHelpers::getBpm (edit)) * 0.75));
}

//==============================================================================
// Création de la session
//==============================================================================
static te::Plugin::Ptr createPlugin (te::Edit& edit, const char* type)
{
    return edit.getPluginCache().createNewPlugin (type, {});
}

static void setupReturn (te::AudioTrack& t, int bus, te::Plugin::Ptr effect)
{
    if (auto ret = createPlugin (t.edit, te::AuxReturnPlugin::xmlTypeName))
    {
        if (auto r = dynamic_cast<te::AuxReturnPlugin*> (ret.get()))
            r->busNumber = bus;

        t.pluginList.insertPlugin (ret, 0, nullptr);
    }

    if (effect != nullptr)
        t.pluginList.insertPlugin (effect, 1, nullptr);
}

static void addSend (te::AudioTrack& t, int bus, float db)
{
    auto plugin = createPlugin (t.edit, te::AuxSendPlugin::xmlTypeName);
    auto send = dynamic_cast<te::AuxSendPlugin*> (plugin.get());

    if (send == nullptr)
        return;

    send->busNumber = bus;
    send->setGainDb (db);

    // Après le volume de la piste (envoi post-fader, comme dans Cubase)
    const int volumeIndex = t.pluginList.indexOf (t.getVolumePlugin());
    t.pluginList.insertPlugin (plugin, volumeIndex >= 0 ? volumeIndex + 1 : -1, nullptr);
}

te::AudioTrack* addTrackBelow (te::AudioTrack& reference, const juce::String& name, Role role)
{
    auto& edit = reference.edit;
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint (nullptr, &reference), nullptr, true);

    if (track == nullptr)
        return nullptr;

    track->setName (name);
    setRole (*track, role);
    track->setColour (EditHelpers::getTrackColour (reference));

    // Même sortie que la piste d'origine (le Bus Voix pour une voix)
    if (auto dest = reference.getOutput().getDestinationTrack())
        track->getOutput().setOutputToTrack (dest);

    // Mêmes envois vers les retours d'effets
    for (int bus = 0; bus < 2; ++bus)
        if (auto send = getSend (reference, bus))
            addSend (*track, bus, send->getGainDb());

    // Même volume et même panoramique
    if (auto from = reference.getVolumePlugin())
    {
        if (auto to = track->getVolumePlugin())
        {
            to->setVolumeDb (from->getVolumeDb());
            to->setPan (from->getPan());
        }
    }

    return track.get();
}

void createTemplate (te::Edit& edit, const Settings& s)
{
    for (auto t : getAllTracks (edit))
        edit.deleteTrack (t);

    EditHelpers::setBpm (edit, s.bpm);
    setKey (edit, s.keyRoot, s.minor);
    edit.setAuxBusName (0, "Reverb");
    edit.setAuxBusName (1, "Delay");

    auto add = [&] (const juce::String& name, Role role) -> te::AudioTrack*
    {
        auto t = EditHelpers::addAudioTrack (edit, nullptr, name);

        if (t != nullptr)
        {
            setRole (*t, role);
            t->setColour (getRoleColour (role));
        }

        return t;
    };

    auto beat   = add ("Beat", Role::beat);
    auto lead   = add ("Lead", Role::lead);
    auto dbl    = add ("Double", Role::doubleVoice);
    auto backs  = add ("Backs", Role::backs);
    auto choirs = add ("Chœurs"_fr, Role::choirs);
    auto adlibs = add ("Ad-libs", Role::adlibs);
    auto reverb = add ("Reverb", Role::reverb);
    auto delay  = add ("Delay", Role::delay);
    auto bus    = add ("Bus Voix", Role::bus);

    juce::ignoreUnused (beat);

    if (reverb == nullptr || delay == nullptr || bus == nullptr)
        return;

    // Retour Reverb : 100 % d'effet (le son sec reste sur les pistes)
    {
        auto p = createPlugin (edit, te::ReverbPlugin::xmlTypeName);

        if (auto rv = dynamic_cast<te::ReverbPlugin*> (p.get()))
        {
            rv->setRoomSize (0.62f);
            rv->setDamp (0.45f);
            rv->setWidth (1.0f);
            rv->setDry (0.0f);
            rv->setWet (0.34f);
        }

        setupReturn (*reverb, 0, p);
    }

    // Retour Delay : croche pointée calée sur le tempo
    {
        auto p = createPlugin (edit, te::DelayPlugin::xmlTypeName);

        if (auto d = dynamic_cast<te::DelayPlugin*> (p.get()))
        {
            d->mixValue = 1.0f;
            d->feedbackValue = -9.0f;
        }

        setupReturn (*delay, 1, p);
        updateDelayTime (edit);
    }

    // Toutes les voix (et leurs effets) passent par le Bus Voix
    struct VoiceSends { te::AudioTrack* track; float reverbDb, delayDb; };

    // Envois à zéro au départ : on entend sa voix telle quelle. On les monte dans la console.
    const VoiceSends voices[] = { { lead,   -100.0f, -100.0f },
                                  { dbl,    -100.0f, -100.0f },
                                  { backs,  -100.0f, -100.0f },
                                  { choirs, -100.0f, -100.0f },
                                  { adlibs, -100.0f, -100.0f } };

    for (auto& v : voices)
    {
        if (v.track == nullptr)
            continue;

        v.track->getOutput().setOutputToTrack (bus);
        addSend (*v.track, 0, v.reverbDb);
        addSend (*v.track, 1, v.delayDb);
    }

    reverb->getOutput().setOutputToTrack (bus);
    delay->getOutput().setOutputToTrack (bus);
}

} // namespace VocalSession
