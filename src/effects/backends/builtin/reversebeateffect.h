#pragma once

#include <array>
#include <vector>

#include "effects/backends/effectprocessor.h"

struct ReverseBeatState : public EffectState {
    static constexpr int kCapacityFrames = 768000;
    ReverseBeatState()
            : history(kCapacityFrames) {
    }
    std::vector<std::array<CSAMPLE, 2>> history;
    int writePosition = 0;
    int written = 0;
    double wet = 0;
    double offset = 0;
};

class ReverseBeatEffect : public EffectProcessorImpl<ReverseBeatState> {
  public:
    static QString getId();
    static EffectManifestPointer getManifest();
    void loadEngineEffectParameters(const QMap<QString, EngineEffectParameterPointer>& parameters) override;
    void processChannel(ReverseBeatState* state,
            const CSAMPLE* input,
            CSAMPLE* output,
            const mixxx::EngineParameters& parameters,
            EffectEnableState enableState,
            const GroupFeatureState& features) override;

  private:
    EngineEffectParameterPointer m_active;
    EngineEffectParameterPointer m_mix;
    EngineEffectParameterPointer m_offset;
};
