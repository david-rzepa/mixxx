#pragma once

#include <array>

#include "effects/backends/effectprocessor.h"

struct ValveWarmState : public EffectState {
    static constexpr int kTaps = 129;
    static constexpr int kInputTaps = 33;
    struct Channel {
        std::array<double, kInputTaps> input{};
        std::array<double, kTaps> shaped{};
        std::array<double, 32> dry{};
        int inputIndex = 0;
        int shapedIndex = 0;
        double dcInput = 0;
        double dcOutput = 0;
        double low = 0;
        double high = 0;
    };
    ValveWarmState();
    std::array<double, kTaps> coefficients{};
    std::array<Channel, 2> channels{};
    double drive = 0.25;
    double tone = 0.35;
    double mix = 1.0;
    double punch = 0.0;
    double character = 0.5;
    double fastEnvelope = 0.0;
    double slowEnvelope = 0.0;
    double transientEnvelope = 0.0;
    std::array<double, 32> transientDelay{};
    int delayIndex = 0;
};

class ValveWarmEffect : public EffectProcessorImpl<ValveWarmState> {
  public:
    static QString getId();
    static EffectManifestPointer getManifest();
    void loadEngineEffectParameters(
            const QMap<QString, EngineEffectParameterPointer>& parameters) override;
    void processChannel(ValveWarmState* state,
            const CSAMPLE* input,
            CSAMPLE* output,
            const mixxx::EngineParameters& parameters,
            EffectEnableState enableState,
            const GroupFeatureState& features) override;
    SINT getGroupDelayFrames() override {
        return 32;
    }

  private:
    EngineEffectParameterPointer m_drive;
    EngineEffectParameterPointer m_tone;
    EngineEffectParameterPointer m_mix;
    EngineEffectParameterPointer m_punch;
    EngineEffectParameterPointer m_character;
};
