#pragma once

#include "audio/types.h"
#include "engine/channelhandle.h"
#include "engine/effects/message.h"
#include "util/samplebuffer.h"
#include "util/types.h"

class EngineEffectChain;
class EngineEffect;
struct GroupFeatureState;

/// EngineEffectsManager is the entry point for processing effects in the audio
/// thread. It also passes EffectsRequests from EffectsMessenger down to the
/// EngineEffectChains and EngineEffects at the beginning of the audio thread cycle.
///
/// Signal flow diagram (disable word wrapping in your editor to read):
/// EngineChannel ---> EqualizerEffectChains --> channel faders & crossfader --> QuickEffectChains & StandardEffectChains --> mix channels into main mix --> main mix effect processing
///                                          |
///                                      PFL switch --> QuickEffectChains & StandardEffectChains --> mix channels into headphone mix --> headphone effect processing
class EngineEffectsManager final : public EffectsRequestHandler {
  public:
    // passing by rvalue-ref because we want to ensure we're the only on with access to that pipe
    EngineEffectsManager(EffectsResponsePipe&& responsePipe);
    ~EngineEffectsManager() override = default;

    void onCallbackStart();

    /// Process the prefader EngineEffectChains on the pInOut buffer, modifying
    /// the contents of the input buffer.
    void processPreFaderInPlace(
            const ChannelHandle& inputHandle,
            const ChannelHandle& outputHandle,
            CSAMPLE* pInOut,
            std::size_t numSamples,
            mixxx::audio::SampleRate sampleRate);

    /// Process the postfader EngineEffectChains on the pInOut buffer, modifying
    /// the contents of the input buffer.
    void processPostFaderInPlace(
            const ChannelHandle& inputHandle,
            const ChannelHandle& outputHandle,
            CSAMPLE* pInOut,
            std::size_t numSamples,
            mixxx::audio::SampleRate sampleRate,
            const GroupFeatureState& groupFeatures,
            CSAMPLE_GAIN oldGain = CSAMPLE_GAIN_ONE,
            CSAMPLE_GAIN newGain = CSAMPLE_GAIN_ONE,
            bool fadeout = false);

    bool processEffectsRequest(
            const EffectsRequest& message,
            EffectsResponsePipe* pResponsePipe) override;

    SINT lastProcessLatency() const { return m_lastProcessLatency; }

  private:
    SINT m_lastProcessLatency = 0;
    QString debugString() const {
        return QString("EngineEffectsManager");
    }

    bool addEffectChain(EngineEffectChain* pChain, SignalProcessingStage stage);
    bool removeEffectChain(EngineEffectChain* pChain, SignalProcessingStage stage);

    void processInner(const SignalProcessingStage stage,
            const ChannelHandle& inputHandle,
            const ChannelHandle& outputHandle,
            CSAMPLE* pInOut,
            std::size_t numSamples,
            mixxx::audio::SampleRate sampleRate,
            const GroupFeatureState& groupFeatures,
            CSAMPLE_GAIN oldGain = CSAMPLE_GAIN_ONE,
            CSAMPLE_GAIN newGain = CSAMPLE_GAIN_ONE,
            bool fadeout = false);

    EffectsResponsePipe m_responsePipe;
    QHash<SignalProcessingStage, QList<EngineEffectChain*>> m_chainsByStage;
    QList<EngineEffect*> m_effects;
};
