#include <gtest/gtest.h>

#include <array>

#include "effects/backends/builtin/builtinbackend.h"
#include "effects/backends/builtin/hardclipper.h"
#include "effects/backends/effectmanifest.h"

TEST(HardClipperTest, ClipsOnlySamplesOutsideFullScale) {
    HardClipper effect;
    HardClipperState state;
    std::array<CSAMPLE, 8> input{-1.4f, -1.f, -0.5f, 0.f, 0.5f, 1.f, 1.4f, -2.f};
    std::array<CSAMPLE, 8> output{};
    effect.processChannel(&state, input.data(), output.data(), mixxx::EngineParameters(mixxx::audio::SampleRate(48000), 4), EffectEnableState::Enabled, GroupFeatureState{});
    const std::array<CSAMPLE, 8> expected{-1.f, -1.f, -0.5f, 0.f, 0.5f, 1.f, 1.f, -1.f};
    EXPECT_EQ(output, expected);
    EXPECT_EQ(effect.getGroupDelayFrames(), 0);
}

TEST(HardClipperTest, AvailableInBuiltInEffectsWithoutParameters) {
    BuiltInBackend backend;
    const auto manifest = backend.getManifest(HardClipper::getId());
    ASSERT_TRUE(manifest);
    EXPECT_TRUE(manifest->parameters().isEmpty());
    EXPECT_TRUE(backend.createProcessor(manifest));
}
