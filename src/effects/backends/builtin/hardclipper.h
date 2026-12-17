#pragma once

#include "effects/backends/effectprocessor.h"

struct HardClipperState : public EffectState {};

class HardClipper : public EffectProcessorImpl<HardClipperState> {
  public:
    static QString getId();
    static EffectManifestPointer getManifest();
    void loadEngineEffectParameters(
            const QMap<QString, EngineEffectParameterPointer>&) override {
    }
    void processChannel(HardClipperState* state,
            const CSAMPLE* input,
            CSAMPLE* output,
            const mixxx::EngineParameters& parameters,
            EffectEnableState enableState,
            const GroupFeatureState& features) override;
};
