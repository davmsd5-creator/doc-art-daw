#pragma once

#include "DocArtCommon.h"

//==============================================================================
/** Surveillance du moteur audio (V6, étape 9) : charge du processeur, décrochages (xruns),
    taille du tampon et latence de la carte son. Lecture seule, sur le fil de l'interface :
    rien ici ne tourne sur le fil audio. */
namespace EngineMonitor
{
    struct Snapshot
    {
        bool hasDevice = false;
        juce::String deviceName;
        double sampleRate = 0.0;
        int bufferSamples = 0;
        double bufferMs = 0.0;          // durée d'un tampon
        double inputMs = 0.0;           // latence d'entrée annoncée par la carte son
        double outputMs = 0.0;          // latence de sortie annoncée par la carte son
        double roundTripMs = 0.0;       // entrée + sortie : le retard entendu au casque en monitoring
        int cpuPercent = 0;             // part du temps audio utilisée par le traitement
        int xruns = 0;                  // décrochages comptés par la carte son / le moteur
    };

    /** « 5,8 » : un nombre avec une virgule, comme on l'écrit en français. */
    inline juce::String comma (double value, int decimals)
    {
        return juce::String (value, decimals).replaceCharacter ('.', ',');
    }

    /** Latence en millisecondes d'un nombre d'échantillons. */
    inline double samplesToMs (int samples, double sampleRate)
    {
        return sampleRate > 0.0 ? 1000.0 * (double) samples / sampleRate : 0.0;
    }

    inline Snapshot snapshot (te::Engine& engine)
    {
        Snapshot s;
        auto& dm = engine.getDeviceManager().deviceManager;
        s.cpuPercent = juce::jlimit (0, 999, juce::roundToInt (dm.getCpuUsage() * 100.0));
        s.xruns = juce::jmax (0, dm.getXRunCount());

        if (auto* d = dm.getCurrentAudioDevice())
        {
            s.hasDevice = true;
            s.deviceName = d->getName();
            s.sampleRate = d->getCurrentSampleRate();
            s.bufferSamples = d->getCurrentBufferSizeSamples();
            s.bufferMs = samplesToMs (s.bufferSamples, s.sampleRate);
            s.inputMs = samplesToMs (d->getInputLatencyInSamples(), s.sampleRate);
            s.outputMs = samplesToMs (d->getOutputLatencyInSamples(), s.sampleRate);
            s.roundTripMs = s.inputMs + s.outputMs;
        }

        return s;
    }

    /** Le texte court de la barre de transport : « 12 % · 0 décroch. » */
    inline juce::String transportText (const Snapshot& s, int xrunsSinceStart)
    {
        if (! s.hasDevice)
            return "aucune carte"_fr;

        return juce::String (s.cpuPercent) + " % · " + juce::String (juce::jmax (0, xrunsSinceStart)) + " décroch."_fr;
    }

    /** Le texte détaillé de la fenêtre « Carte son » : tampon, latences, charge, décrochages. */
    inline juce::String detailText (const Snapshot& s)
    {
        if (! s.hasDevice)
            return "Aucune carte son choisie pour l'instant."_fr;

        juce::String t;
        t << s.deviceName << "  |  " << comma (s.sampleRate / 1000.0, 1) << " kHz"
          << "  |  " << "tampon "_fr << s.bufferSamples << " (" << comma (s.bufferMs, 1) << " ms)"
          << "\n"
          << "Latence : entrée "_fr << comma (s.inputMs, 1) << " ms, sortie " << comma (s.outputMs, 1)
          << " ms, aller-retour " << comma (s.roundTripMs, 1) << " ms"
          << "  |  " << "processeur " << s.cpuPercent << " %"
          << "  |  " << "décrochages "_fr << s.xruns;
        return t;
    }
}
