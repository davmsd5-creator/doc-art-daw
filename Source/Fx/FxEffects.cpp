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
const char* FxBusCompPlugin::xmlTypeName = "docartBusComp";
const char* FxFetPlugin::xmlTypeName = "docartFet";
const char* FxOptoPlugin::xmlTypeName = "docartOpto";
const char* FxLa2aPlugin::xmlTypeName = "docartLa2a";
const char* FxAsa6aPlugin::xmlTypeName = "docartAsa6a";
const char* FxVariMuPlugin::xmlTypeName = "docartVariMu";
const char* FxDCompPlugin::xmlTypeName = "docartDComp";
const char* FxSoothePlugin::xmlTypeName = "docartSoothe";
const char* FxLProPlugin::xmlTypeName = "docartLPro";
const char* FxLimit2Plugin::xmlTypeName = "docartLimit2";
const char* FxMaximPlugin::xmlTypeName = "docartMaxim";
const char* FxSoftLimitPlugin::xmlTypeName = "docartSoftLimit";
const char* FxMv2Plugin::xmlTypeName = "docartMv2";
const char* FxParallelPlugin::xmlTypeName = "docartParallel";
const char* FxDevilDocPlugin::xmlTypeName = "docartDevilDoc";
const char* FxDocC4Plugin::xmlTypeName = "docartC4";
const char* FxDocC6Plugin::xmlTypeName = "docartC6";
const char* FxMbProPlugin::xmlTypeName = "docartMbPro";
const char* FxDynEqPlugin::xmlTypeName = "docartDynEq";
const char* FxMbSatPlugin::xmlTypeName = "docartMbSat";
const char* FxEq31Plugin::xmlTypeName = "docartEq31";
const char* FxPultecPlugin::xmlTypeName = "docartPultec";
const char* FxApiEqPlugin::xmlTypeName = "docartApiEq";
const char* FxNeveEqPlugin::xmlTypeName = "docartNeveEq";
const char* FxSslEqPlugin::xmlTypeName = "docartSslEq";

namespace Fx
{
    std::vector<const Descriptor*> getAllDescriptors()
    {
        // Famille Égaliseurs, Comp Pro, puis la famille Dynamique dans l'ordre du cahier, puis les autres
        return { &eqDescriptor(), &eq31Descriptor(), &pultecDescriptor(), &apiEqDescriptor(), &neveEqDescriptor(), &sslEqDescriptor(),
                 &compDescriptor(),
                 &busCompDescriptor(), &fetDescriptor(), &optoDescriptor(), &la2aDescriptor(), &asaDescriptor(), &variMuDescriptor(), &dCompDescriptor(), &gateDescriptor(), &deEsserDescriptor(), &sootheDescriptor(), &lproDescriptor(), &limit2Descriptor(), &maximDescriptor(), &limiterDescriptor(), &softLimitDescriptor(), &mv2Descriptor(), &parallelDescriptor(), &devilDocDescriptor(),
                 &docC4Descriptor(), &docC6Descriptor(), &mbProDescriptor(), &dynEqDescriptor(), &mbSatDescriptor(),
                 &transientDescriptor(), &reverbDescriptor(), &delayDescriptor(), &saturationDescriptor(), &imagerDescriptor() };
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
        pm.createBuiltInType<FxBusCompPlugin>();
        pm.createBuiltInType<FxFetPlugin>();
        pm.createBuiltInType<FxOptoPlugin>();
        pm.createBuiltInType<FxLa2aPlugin>();
        pm.createBuiltInType<FxAsa6aPlugin>();
        pm.createBuiltInType<FxVariMuPlugin>();
        pm.createBuiltInType<FxDCompPlugin>();
        pm.createBuiltInType<FxSoothePlugin>();
        pm.createBuiltInType<FxLProPlugin>();
        pm.createBuiltInType<FxLimit2Plugin>();
        pm.createBuiltInType<FxMaximPlugin>();
        pm.createBuiltInType<FxSoftLimitPlugin>();
        pm.createBuiltInType<FxMv2Plugin>();
        pm.createBuiltInType<FxParallelPlugin>();
        pm.createBuiltInType<FxDevilDocPlugin>();
        pm.createBuiltInType<FxDocC4Plugin>();
        pm.createBuiltInType<FxDocC6Plugin>();
        pm.createBuiltInType<FxMbProPlugin>();
        pm.createBuiltInType<FxDynEqPlugin>();
        pm.createBuiltInType<FxMbSatPlugin>();
        pm.createBuiltInType<FxEq31Plugin>();
        pm.createBuiltInType<FxPultecPlugin>();
        pm.createBuiltInType<FxApiEqPlugin>();
        pm.createBuiltInType<FxNeveEqPlugin>();
        pm.createBuiltInType<FxSslEqPlugin>();
    }
}
