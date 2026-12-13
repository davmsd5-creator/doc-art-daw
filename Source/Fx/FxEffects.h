#pragma once

#include "Fx/FxPlugin.h"

//==============================================================================
/** Tous les effets DOC ART de la V6 : leurs descripteurs et leurs types pour le moteur.
    Pour ajouter un effet : écrire son descripteur (Fx/FxXxx.cpp), le déclarer ici, l'ajouter dans
    getAllDescriptors() et registerNativePlugins() (Fx/FxEffects.cpp). */
namespace Fx
{
    const Descriptor& eqDescriptor();
    const Descriptor& compDescriptor();
    const Descriptor& gateDescriptor();
    const Descriptor& deEsserDescriptor();
    const Descriptor& transientDescriptor();
    const Descriptor& limiterDescriptor();
    const Descriptor& reverbDescriptor();
    const Descriptor& delayDescriptor();
    const Descriptor& saturationDescriptor();
    const Descriptor& imagerDescriptor();

    std::vector<const Descriptor*> getAllDescriptors();
}

DOCART_NATIVE_PLUGIN (FxEqPlugin, Fx::eqDescriptor)
DOCART_NATIVE_PLUGIN (FxCompPlugin, Fx::compDescriptor)
DOCART_NATIVE_PLUGIN (FxGatePlugin, Fx::gateDescriptor)
DOCART_NATIVE_PLUGIN (FxDeEsserPlugin, Fx::deEsserDescriptor)
DOCART_NATIVE_PLUGIN (FxTransientPlugin, Fx::transientDescriptor)
DOCART_NATIVE_PLUGIN (FxLimiterPlugin, Fx::limiterDescriptor)
DOCART_NATIVE_PLUGIN (FxReverbPlugin, Fx::reverbDescriptor)
DOCART_NATIVE_PLUGIN (FxDelayPlugin, Fx::delayDescriptor)
DOCART_NATIVE_PLUGIN (FxSaturationPlugin, Fx::saturationDescriptor)
DOCART_NATIVE_PLUGIN (FxImagerPlugin, Fx::imagerDescriptor)
