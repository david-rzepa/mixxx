#pragma once

#include "engine/enginemixer.h"

class ChannelMixer {
  public:
    using Route = EngineMixer::MixRoute EngineMixer::ChannelInfo::*;

    static SINT applyEffectsAndMixChannels(
            Route route,
            uint64_t callback,
            const EngineMixer::GainCalculator& gainCalculator,
            const QVarLengthArray<EngineMixer::ChannelInfo*, kPreallocatedChannels>& activeChannels,
            QVarLengthArray<EngineMixer::GainCache, kPreallocatedChannels>* channelGainCache,
            CSAMPLE* output,
            const ChannelHandle& outputHandle,
            std::size_t bufferSize,
            mixxx::audio::SampleRate sampleRate,
            EngineEffectsManager* effects,
            CSAMPLE* stemScratch);
};
