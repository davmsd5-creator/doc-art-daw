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

    // La famille Dynamique (phase 6, suite)
    const Descriptor& busCompDescriptor();
    const Descriptor& fetDescriptor();
    const Descriptor& optoDescriptor();
    const Descriptor& la2aDescriptor();
    const Descriptor& asaDescriptor();
    const Descriptor& variMuDescriptor();
    const Descriptor& dCompDescriptor();
    const Descriptor& sootheDescriptor();
    const Descriptor& lproDescriptor();
    const Descriptor& limit2Descriptor();
    const Descriptor& maximDescriptor();
    const Descriptor& softLimitDescriptor();
    const Descriptor& mv2Descriptor();
    const Descriptor& parallelDescriptor();
    const Descriptor& devilDocDescriptor();
    // Phase 7 : la famille Multibande
    const Descriptor& docC4Descriptor();
    const Descriptor& docC6Descriptor();
    const Descriptor& mbProDescriptor();
    const Descriptor& dynEqDescriptor();
    const Descriptor& mbSatDescriptor();
    const Descriptor& eq31Descriptor();
    const Descriptor& pultecDescriptor();
    const Descriptor& apiEqDescriptor();
    const Descriptor& neveEqDescriptor();
    const Descriptor& sslEqDescriptor();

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
DOCART_NATIVE_PLUGIN (FxBusCompPlugin, Fx::busCompDescriptor)
DOCART_NATIVE_PLUGIN (FxFetPlugin, Fx::fetDescriptor)
DOCART_NATIVE_PLUGIN (FxOptoPlugin, Fx::optoDescriptor)
DOCART_NATIVE_PLUGIN (FxLa2aPlugin, Fx::la2aDescriptor)
DOCART_NATIVE_PLUGIN (FxAsa6aPlugin, Fx::asaDescriptor)
DOCART_NATIVE_PLUGIN (FxVariMuPlugin, Fx::variMuDescriptor)
DOCART_NATIVE_PLUGIN (FxDCompPlugin, Fx::dCompDescriptor)
DOCART_NATIVE_PLUGIN (FxSoothePlugin, Fx::sootheDescriptor)
DOCART_NATIVE_PLUGIN (FxLProPlugin, Fx::lproDescriptor)
DOCART_NATIVE_PLUGIN (FxLimit2Plugin, Fx::limit2Descriptor)
DOCART_NATIVE_PLUGIN (FxMaximPlugin, Fx::maximDescriptor)
DOCART_NATIVE_PLUGIN (FxSoftLimitPlugin, Fx::softLimitDescriptor)
DOCART_NATIVE_PLUGIN (FxMv2Plugin, Fx::mv2Descriptor)
DOCART_NATIVE_PLUGIN (FxParallelPlugin, Fx::parallelDescriptor)
DOCART_NATIVE_PLUGIN (FxDevilDocPlugin, Fx::devilDocDescriptor)
DOCART_NATIVE_PLUGIN (FxDocC4Plugin, Fx::docC4Descriptor)
DOCART_NATIVE_PLUGIN (FxDocC6Plugin, Fx::docC6Descriptor)
DOCART_NATIVE_PLUGIN (FxMbProPlugin, Fx::mbProDescriptor)
DOCART_NATIVE_PLUGIN (FxDynEqPlugin, Fx::dynEqDescriptor)
DOCART_NATIVE_PLUGIN (FxMbSatPlugin, Fx::mbSatDescriptor)
DOCART_NATIVE_PLUGIN (FxEq31Plugin, Fx::eq31Descriptor)
DOCART_NATIVE_PLUGIN (FxPultecPlugin, Fx::pultecDescriptor)
DOCART_NATIVE_PLUGIN (FxApiEqPlugin, Fx::apiEqDescriptor)
DOCART_NATIVE_PLUGIN (FxNeveEqPlugin, Fx::neveEqDescriptor)
DOCART_NATIVE_PLUGIN (FxSslEqPlugin, Fx::sslEqDescriptor)
