#include "Fx/FxEffects.h"

const char* FxEqPlugin::xmlTypeName = "docartEq";

namespace Fx
{
    std::vector<const Descriptor*> getAllDescriptors()
    {
        return { &eqDescriptor() };
    }

    void registerNativePlugins (te::Engine& engine)
    {
        auto& pm = engine.getPluginManager();
        pm.createBuiltInType<FxEqPlugin>();
    }
}
