#include "engine/channelmixer.h"

#include <algorithm>
#include <array>

#include "engine/effects/engineeffectsmanager.h"
#include "util/defs.h"
#include "util/sample.h"
#include "util/timer.h"

namespace {
SINT mixStems(EngineMixer::ChannelInfo& info,
        EngineMixer::MixRoute& route,
        CSAMPLE* mix,
        CSAMPLE* scratch,
        const ChannelHandle& outputHandle,
        std::size_t bufferSize,
        mixxx::audio::SampleRate sampleRate,
        EngineEffectsManager& effects,
        CSAMPLE_GAIN oldGain,
        CSAMPLE_GAIN newGain,
        bool fadeout) {
    std::array<SINT, mixxx::kMaxSupportedStems> latency{};
    SINT longest = 0;
    SampleUtil::clear(mix, bufferSize);
    VERIFY_OR_DEBUG_ASSERT(route.stemDelays && route.stems <= mixxx::kMaxSupportedStems) {
        return 0;
    }
    for (int i = 0; i < route.stems; ++i) {
        auto* stem = scratch + i * kMaxEngineSamples;
        info.m_pChannel->copySubChannel(stem, i, bufferSize);
        effects.processPostFaderInPlace(info.m_pChannel->subChannelHandle(i),
                outputHandle, stem, bufferSize, sampleRate, info.m_features, oldGain, newGain, fadeout);
        latency[i] = effects.lastProcessLatency();
        longest = std::max(longest, latency[i]);
    }
    for (int i = 0; i < route.stems; ++i) {
        auto* stem = scratch + i * kMaxEngineSamples;
        route.stemDelays[i].process(stem, bufferSize, longest - latency[i]);
        SampleUtil::add(mix, stem, bufferSize);
    }
    effects.processPreFaderInPlace(info.m_handle, outputHandle, mix, bufferSize, sampleRate);
    return longest + effects.lastProcessLatency();
}
}

SINT ChannelMixer::applyEffectsAndMixChannels(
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
        CSAMPLE* stemScratch) {
    ScopedTimer t(QStringLiteral("EngineMixer::applyEffectsAndMixChannels"));
    SampleUtil::clear(output, bufferSize);
    const bool inPlace = route == &EngineMixer::ChannelInfo::main;
    SINT longest = 0;
    for (auto* info : activeChannels) {
        auto& path = info->*route;
        auto& cache = (*channelGainCache)[info->m_index];
        auto& channel = *info->m_pChannel;
        const int stems = channel.subChannelCount();
        if (path.lastCallback + 1 != callback || path.stems != stems) {
            path.delay.reset();
            if (path.stemDelays) {
                for (int i = 0; i < mixxx::kMaxSupportedStems; ++i) {
                    path.stemDelays[i].reset();
                }
            }
        }
        path.stems = stems;
        path.lastCallback = callback;
        path.latency = channel.inputLatencyFrames();
        const bool fadeout = cache.m_fadeout || !channel.isActive();
        const auto oldGain = cache.m_gain;
        const auto newGain = fadeout ? CSAMPLE_GAIN_ZERO : gainCalculator.getGain(info);
        cache = {newGain, false};
        auto* audio = inPlace ? info->m_pBuffer.data() : info->m_scratch.data();
        if (stems > 0) {
            path.latency += mixStems(*info, path, audio, stemScratch, outputHandle,
                    bufferSize, sampleRate, *effects, oldGain, newGain, fadeout);
        } else if (!inPlace) {
            SampleUtil::copy(audio, info->m_pBuffer.data(), bufferSize);
        }
        effects->processPostFaderInPlace(info->m_handle,
                outputHandle, audio, bufferSize, sampleRate, info->m_features,
                stems > 0 ? CSAMPLE_GAIN_ONE : oldGain,
                stems > 0 ? CSAMPLE_GAIN_ONE : newGain, fadeout);
        path.latency += effects->lastProcessLatency();
        longest = std::max(longest, path.latency);
    }
    for (auto* info : activeChannels) {
        auto& path = info->*route;
        auto* audio = inPlace ? info->m_pBuffer.data() : info->m_scratch.data();
        path.delay.process(audio, bufferSize, longest - path.latency);
        path.latency = longest;
        SampleUtil::add(output, audio, bufferSize);
    }
    return longest;
}
