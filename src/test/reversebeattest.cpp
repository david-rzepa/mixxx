#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "effects/backends/builtin/builtinbackend.h"
#include "effects/backends/builtin/reversebeateffect.h"
#include "effects/backends/effectmanifest.h"
#include "engine/effects/engineeffectparameter.h"

namespace {
class ReverseBeatTest : public ::testing::Test {
  protected:
    ReverseBeatTest() {
        const auto manifest = ReverseBeatEffect::getManifest();
        for (const auto& parameter : manifest->parameters()) {
            values.insert(parameter->id(), EngineEffectParameterPointer(new EngineEffectParameter(parameter)));
        }
        effect.loadEngineEffectParameters(values);
    }
    ReverseBeatEffect effect;
    ReverseBeatState state;
    QMap<QString, EngineEffectParameterPointer> values;
};

TEST_F(ReverseBeatTest, ReversesPreviousBeatOverLiveAudio) {
    constexpr int frames = 4800;
    std::vector<CSAMPLE> first(frames * 2), silence(frames * 2, 0), out(frames * 2);
    for (int i = 0; i < frames; ++i) {
        first[2 * i] = static_cast<CSAMPLE>(i / static_cast<double>(frames));
        first[2 * i + 1] = -first[2 * i];
    }
    mixxx::EngineParameters params(mixxx::audio::SampleRate(48000), frames);
    GroupFeatureState features;
    features.beat_length = GroupFeatureBeatLength{0.1, 1.0};
    features.beat_fraction_buffer_end = 0.0;
    effect.processChannel(&state, first.data(), out.data(), params, EffectEnableState::Enabled, features);
    values["active"]->setValue(1.0);
    values["mix"]->setValue(1.0);
    effect.processChannel(&state, silence.data(), out.data(), params, EffectEnableState::Enabled, features);
    EXPECT_NEAR(out[2 * 2400], first[2 * 2399], 0.01);
    EXPECT_NEAR(out[2 * 2400 + 1], first[2 * 2399 + 1], 0.01);
    EXPECT_NEAR(out[0], 0.0, 1e-6);
    EXPECT_NEAR(out[2 * (frames - 1)], 0.0, 0.002);
}

TEST_F(ReverseBeatTest, PreservesBeatPhaseAcrossNormalAudioBuffers) {
    constexpr int beatFrames = 24000;
    constexpr int blockFrames = 256;
    std::vector<CSAMPLE> input(blockFrames * 2), output(blockFrames * 2);
    GroupFeatureState features;
    features.beat_length = GroupFeatureBeatLength{0.5, 1.0};
    values["mix"]->setValue(1.0);
    double observed = 0;
    for (int start = 0; start < 2 * beatFrames;) {
        const int frames = std::min(blockFrames, 2 * beatFrames - start);
        if (start >= beatFrames) {
            values["active"]->setValue(1.0);
        }
        for (int i = 0; i < frames; ++i) {
            const int position = start + i;
            input[2 * i] = position < beatFrames ? static_cast<CSAMPLE>(position / double(beatFrames)) : 0;
            input[2 * i + 1] = 0;
        }
        features.beat_fraction_buffer_end = ((start + frames) % beatFrames) / double(beatFrames);
        effect.processChannel(&state, input.data(), output.data(), mixxx::EngineParameters(mixxx::audio::SampleRate(48000), frames), EffectEnableState::Enabled, features);
        if (start <= beatFrames + beatFrames / 2 && start + frames > beatFrames + beatFrames / 2) {
            observed = output[2 * (beatFrames + beatFrames / 2 - start)];
        }
        start += frames;
    }
    EXPECT_NEAR(observed, 0.5, 0.005);
}

TEST_F(ReverseBeatTest, OffsetMovesReverseEarlierAndLater) {
    constexpr int frames = 4800;
    std::vector<CSAMPLE> first(frames * 2), silence(frames * 2, 0), out(frames * 2);
    for (int i = 0; i < frames; ++i) {
        first[2 * i] = static_cast<CSAMPLE>(i / double(frames));
    }
    mixxx::EngineParameters params(mixxx::audio::SampleRate(48000), frames);
    GroupFeatureState features;
    features.beat_length = GroupFeatureBeatLength{0.1, 1.0};
    features.beat_fraction_buffer_end = 0.0;
    values["active"]->setValue(1);
    values["mix"]->setValue(1);
    values["offset"]->setValue(0.25);
    effect.processChannel(&state, first.data(), out.data(), params, EffectEnableState::Enabled, features);
    effect.processChannel(&state, silence.data(), out.data(), params, EffectEnableState::Enabled, features);
    EXPECT_NEAR(out[2 * 3600], 0.75, 0.01);

    ReverseBeatState earlyState;
    values["offset"]->setValue(-0.25);
    effect.processChannel(&earlyState, first.data(), out.data(), params, EffectEnableState::Enabled, features);
    effect.processChannel(&earlyState, silence.data(), out.data(), params, EffectEnableState::Enabled, features);
    EXPECT_NEAR(out[2 * 1200], 0.25, 0.01);
}

TEST_F(ReverseBeatTest, BypassesWithoutBeatAndFadesOnRelease) {
    constexpr int frames = 4800;
    std::vector<CSAMPLE> input(frames * 2, 0.25f), output(frames * 2);
    mixxx::EngineParameters params(mixxx::audio::SampleRate(48000), frames);
    values["active"]->setValue(1.0);
    effect.processChannel(&state, input.data(), output.data(), params, EffectEnableState::Enabled, GroupFeatureState{});
    EXPECT_EQ(input, output);
    GroupFeatureState features;
    features.beat_length = GroupFeatureBeatLength{0.1, 1.0};
    features.beat_fraction_buffer_end = 0.0;
    effect.processChannel(&state, input.data(), output.data(), params, EffectEnableState::Enabled, features);
    values["active"]->setValue(0.0);
    effect.processChannel(&state, input.data(), output.data(), params, EffectEnableState::Enabled, features);
    EXPECT_GT(output[2 * 100], input[2 * 100]);
    EXPECT_NEAR(output[2 * 4000], input[2 * 4000], 0.0001);
}

TEST(ReverseBeatRegistrationTest, AvailableInBuiltInEffects) {
    BuiltInBackend backend;
    ASSERT_TRUE(backend.canInstantiateEffect(ReverseBeatEffect::getId()));
    EXPECT_TRUE(backend.createProcessor(backend.getManifest(ReverseBeatEffect::getId())));
}
} // namespace
