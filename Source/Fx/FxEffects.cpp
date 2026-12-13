#include "Fx/FxEffects.h"

const char* FxEqPlugin::xmlTypeName = "docartEq";
const char* FxCompPlugin::xmlTypeName = "docartComp";
const char* FxGatePlugin::xmlTypeName = "docartGate";
const char* FxDeEsserPlugin::xmlTypeName = "docartDeEsser";
const char* FxTransientPlugin::xmlTypeName = "docartTransient";
const char* FxLimiterPlugin::xmlTypeName = "docartLimiter";
const char* FxReverbPlugin::xmlTypeName = "docartReverb";
const char* FxDelayPlugin::xmlTypeName = "docartDelay";
const char* FxSaturationPlugin::xmlTypeName = "docartSaturation";
const char* FxImagerPlugin::xmlTypeName = "docartImager";

namespace Fx
{
    std::vector<const Descriptor*> getAllDescriptors()
    {
        return { &eqDescriptor(), &compDescriptor(), &gateDescriptor(), &deEsserDescriptor(), &transientDescriptor(),
                 &limiterDescriptor(), &reverbDescriptor(), &delayDescriptor(), &saturationDescriptor(), &imagerDescriptor() };
    }

    void registerNativePlugins (te::Engine& engine)
    {
        auto& pm = engine.getPluginManager();
        pm.createBuiltInType<FxEqPlugin>();
        pm.createBuiltInType<FxCompPlugin>();
        pm.createBuiltInType<FxGatePlugin>();
        pm.createBuiltInType<FxDeEsserPlugin>();
        pm.createBuiltInType<FxTransientPlugin>();
        pm.createBuiltInType<FxLimiterPlugin>();
        pm.createBuiltInType<FxReverbPlugin>();
        pm.createBuiltInType<FxDelayPlugin>();
        pm.createBuiltInType<FxSaturationPlugin>();
        pm.createBuiltInType<FxImagerPlugin>();
    }
}
