#include "Fx/FxEffects.h"

const char* FxEqPlugin::xmlTypeName = "docartEq";
const char* FxCompPlugin::xmlTypeName = "docartComp";
const char* FxGatePlugin::xmlTypeName = "docartGate";
const char* FxDeEsserPlugin::xmlTypeName = "docartDeEsser";
const char* FxTransientPlugin::xmlTypeName = "docartTransient";
const char* FxLimiterPlugin::xmlTypeName = "docartLimiter";

namespace Fx
{
    std::vector<const Descriptor*> getAllDescriptors()
    {
        return { &eqDescriptor(), &compDescriptor(), &gateDescriptor(), &deEsserDescriptor(), &transientDescriptor(),
                 &limiterDescriptor() };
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
    }
}
