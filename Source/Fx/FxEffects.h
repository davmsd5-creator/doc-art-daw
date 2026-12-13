#pragma once

#include "Fx/FxPlugin.h"

//==============================================================================
/** Tous les effets DOC ART de la V6 : leurs descripteurs et leurs types pour le moteur.
    Pour ajouter un effet : écrire son descripteur (Fx/FxXxx.cpp), le déclarer ici, l'ajouter dans
    getAllDescriptors() et registerNativePlugins() (Fx/FxEffects.cpp). */
namespace Fx
{
    const Descriptor& eqDescriptor();

    std::vector<const Descriptor*> getAllDescriptors();
}

DOCART_NATIVE_PLUGIN (FxEqPlugin, Fx::eqDescriptor)
