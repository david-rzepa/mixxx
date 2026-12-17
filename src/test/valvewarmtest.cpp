#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "effects/backends/builtin/builtinbackend.h"
#include "effects/backends/builtin/valvewarmeffect.h"
#include "effects/backends/effectmanifest.h"
#include "engine/effects/engineeffectparameter.h"

namespace {
class ValveWarmTest : public ::testing::Test {
  protected:
    ValveWarmTest() {
        const auto manifest = ValveWarmEffect::getManifest();
        for (const auto& parameter : manifest->parameters()) {
            values.insert(parameter->id(), EngineEffectParameterPointer(new EngineEffectParameter(parameter)));
        }
        effect.loadEngineEffectParameters(values);
    }
    ValveWarmEffect effect;
    ValveWarmState state;
    QMap<QString, EngineEffectParameterPointer> values;
};

TEST_F(ValveWarmTest, SilenceAndStereoIsolation) {
    constexpr int frames = 512;
    mixxx::EngineParameters parameters(mixxx::audio::SampleRate(48000), frames);
    std::vector<CSAMPLE> input(frames * 2, 0), output(frames * 2);
    input[0] = 0.5;
    effect.processChannel(&state, input.data(), output.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    double leftEnergy = 0;
    double peak = 0;
    int peakFrame = 0;
    for (int i = 0; i < frames; ++i) {
        EXPECT_TRUE(std::isfinite(output[2 * i]));
        EXPECT_EQ(output[2 * i + 1], 0);
        leftEnergy += output[2 * i] * output[2 * i];
        if (std::abs(output[2 * i]) > peak) {
            peak = std::abs(output[2 * i]);
            peakFrame = i;
        }
    }
    EXPECT_GT(leftEnergy, 0.01);
    EXPECT_EQ(effect.getGroupDelayFrames(), 32);
    EXPECT_NEAR(peakFrame, effect.getGroupDelayFrames(), 1);
}

TEST_F(ValveWarmTest, SteadySignalProducesHarmonicsWithoutDcOffset) {
    constexpr int frames = 48000;
    constexpr double pi = 3.14159265358979323846;
    mixxx::EngineParameters parameters(mixxx::audio::SampleRate(48000), frames);
    std::vector<CSAMPLE> input(frames * 2), output(frames * 2);
    values["drive"]->setValue(1.0);
    values["tone"]->setValue(0.0);
    for (int i = 0; i < frames; ++i) {
        input[2 * i] = input[2 * i + 1] = static_cast<CSAMPLE>(0.1 * std::sin(2 * pi * 1000 * i / 48000));
    }
    effect.processChannel(&state, input.data(), output.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    double mean = 0, harmonic2sin = 0, harmonic2cos = 0;
    for (int i = frames / 2; i < frames; ++i) {
        const double sample = output[2 * i];
        EXPECT_TRUE(std::isfinite(sample));
        EXPECT_FLOAT_EQ(output[2 * i], output[2 * i + 1]);
        mean += sample;
        harmonic2sin += sample * std::sin(2 * pi * 2000 * i / 48000);
        harmonic2cos += sample * std::cos(2 * pi * 2000 * i / 48000);
    }
    EXPECT_LT(std::abs(mean / (frames / 2)), 0.001);
    EXPECT_GT(std::hypot(harmonic2sin, harmonic2cos) / (frames / 2), 0.001);
}
TEST_F(ValveWarmTest, OversamplingSuppressesThirdHarmonicAliasing) {
    constexpr int frames = 48000;
    constexpr double pi = 3.14159265358979323846;
    mixxx::EngineParameters parameters(mixxx::audio::SampleRate(48000), frames);
    std::vector<CSAMPLE> input(frames * 2), output(frames * 2);
    values["drive"]->setValue(1.0);
    values["tone"]->setValue(0.0);
    for (int i = 0; i < frames; ++i) {
        input[2 * i] = input[2 * i + 1] = static_cast<CSAMPLE>(0.7 * std::sin(2 * pi * 11000 * i / 48000));
    }
    effect.processChannel(&state, input.data(), output.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    double actualSin = 0, actualCos = 0, referenceSin = 0, referenceCos = 0;
    const double bias = 0.18;
    const double biasValue = std::tanh(bias);
    for (int i = frames / 2; i < frames; ++i) {
        const double reference = (std::tanh(40.0 * input[2 * i] + bias) - biasValue) /
                (10.0 * (1.0 - biasValue * biasValue));
        const double sine = std::sin(2 * pi * 15000 * i / 48000);
        const double cosine = std::cos(2 * pi * 15000 * i / 48000);
        actualSin += output[2 * i] * sine;
        actualCos += output[2 * i] * cosine;
        referenceSin += reference * sine;
        referenceCos += reference * cosine;
    }
    EXPECT_LT(std::hypot(actualSin, actualCos),
            0.1 * std::hypot(referenceSin, referenceCos));
}

TEST_F(ValveWarmTest, ProcessingIsIndependentOfBufferSize) {
    constexpr int blockFrames = 128;
    constexpr int blocks = 16;
    constexpr int totalFrames = blockFrames * blocks;
    constexpr double pi = 3.14159265358979323846;
    std::vector<CSAMPLE> input(totalFrames * 2), whole(totalFrames * 2), split(totalFrames * 2);
    for (int i = 0; i < totalFrames; ++i) {
        input[2 * i] = static_cast<CSAMPLE>(0.6 * std::sin(2 * pi * 440 * i / 44100));
        input[2 * i + 1] = static_cast<CSAMPLE>(0.4 * std::sin(2 * pi * 1300 * i / 44100));
    }
    values["drive"]->setValue(0.8);
    values["tone"]->setValue(0.6);
    ValveWarmState splitState;
    effect.processChannel(&state, input.data(), whole.data(), mixxx::EngineParameters(mixxx::audio::SampleRate(44100), totalFrames), EffectEnableState::Enabled, GroupFeatureState{});
    for (int block = 0; block < blocks; ++block) {
        effect.processChannel(&splitState, input.data() + block * blockFrames * 2, split.data() + block * blockFrames * 2, mixxx::EngineParameters(mixxx::audio::SampleRate(44100), blockFrames), EffectEnableState::Enabled, GroupFeatureState{});
    }
    for (int i = 0; i < totalFrames * 2; ++i) {
        EXPECT_FLOAT_EQ(whole[i], split[i]);
    }
}

TEST_F(ValveWarmTest, FullDriveAudiblyDistortsTypicalMasterLevel) {
    constexpr int frames = 48000;
    constexpr double pi = 3.14159265358979323846;
    std::vector<CSAMPLE> input(frames * 2), output(frames * 2);
    values["drive"]->setValue(1.0);
    values["tone"]->setValue(0.0);
    for (int i = 0; i < frames; ++i) {
        input[2 * i] = input[2 * i + 1] =
                static_cast<CSAMPLE>(0.1 * std::sin(2 * pi * 1000 * i / 48000));
    }
    effect.processChannel(&state, input.data(), output.data(), mixxx::EngineParameters(mixxx::audio::SampleRate(48000), frames), EffectEnableState::Enabled, GroupFeatureState{});
    double fundamentalSin = 0, fundamentalCos = 0, thirdSin = 0, thirdCos = 0;
    for (int i = frames / 2; i < frames; ++i) {
        const double sample = output[2 * i];
        EXPECT_LT(std::abs(sample), 0.5);
        fundamentalSin += sample * std::sin(2 * pi * 1000 * i / 48000);
        fundamentalCos += sample * std::cos(2 * pi * 1000 * i / 48000);
        thirdSin += sample * std::sin(2 * pi * 3000 * i / 48000);
        thirdCos += sample * std::cos(2 * pi * 3000 * i / 48000);
    }
    EXPECT_GT(std::hypot(thirdSin, thirdCos),
            0.15 * std::hypot(fundamentalSin, fundamentalCos));
}

TEST_F(ValveWarmTest, MixAtZeroReturnsDelayedCleanSignal) {
    constexpr int frames = 12000;
    constexpr double pi = 3.14159265358979323846;
    std::vector<CSAMPLE> input(frames * 2), output(frames * 2);
    values["mix"]->setValue(0.0);
    values["drive"]->setValue(1.0);
    for (int i = 0; i < frames; ++i) {
        input[2 * i] = input[2 * i + 1] = static_cast<CSAMPLE>(0.1 * std::sin(2 * pi * 1000 * i / 48000));
    }
    effect.processChannel(&state, input.data(), output.data(), mixxx::EngineParameters(mixxx::audio::SampleRate(48000), frames), EffectEnableState::Enabled, GroupFeatureState{});
    for (int i = frames - 1000; i < frames; ++i) {
        EXPECT_NEAR(output[2 * i], input[2 * (i - 32)], 0.0001);
    }
}

TEST_F(ValveWarmTest, PunchRestoresLinkedStereoAttack) {
    constexpr int frames = 16000;
    constexpr int onset = 8000;
    constexpr double pi = 3.14159265358979323846;
    std::vector<CSAMPLE> input(frames * 2), punchOutput(frames * 2), wetOutput(frames * 2);
    values["punch"]->setValue(1.0);
    values["drive"]->setValue(1.0);
    values["tone"]->setValue(0.0);
    for (int i = onset; i < frames; ++i) {
        const auto sample = static_cast<CSAMPLE>(0.4 * std::sin(2 * pi * 1000 * (i - onset) / 48000));
        input[2 * i] = sample;
        input[2 * i + 1] = sample * 0.5f;
    }
    ValveWarmState wetState;
    const mixxx::EngineParameters parameters(mixxx::audio::SampleRate(48000), frames);
    effect.processChannel(&state, input.data(), punchOutput.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    values["punch"]->setValue(0.0);
    effect.processChannel(&wetState, input.data(), wetOutput.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    double punchEnergy = 0, wetEnergy = 0;
    for (int i = onset + 32; i < onset + 500; ++i) {
        punchEnergy += punchOutput[2 * i] * punchOutput[2 * i];
        wetEnergy += wetOutput[2 * i] * wetOutput[2 * i];
    }
    EXPECT_GT(punchEnergy, 2.0 * wetEnergy);
    double lateDifference = 0;
    for (int i = frames - 1000; i < frames; ++i) {
        lateDifference += std::abs(punchOutput[2 * i] - wetOutput[2 * i]);
    }
    EXPECT_LT(lateDifference / 1000, 0.01);
}

TEST_F(ValveWarmTest, CharacterChangesSaturation) {
    constexpr int frames = 12000;
    constexpr double pi = 3.14159265358979323846;
    std::vector<CSAMPLE> input(frames * 2), smooth(frames * 2), crunchy(frames * 2);
    for (int i = 0; i < frames; ++i) {
        input[2 * i] = input[2 * i + 1] = static_cast<CSAMPLE>(0.1 * std::sin(2 * pi * 1000 * i / 48000));
    }
    values["drive"]->setValue(1.0);
    values["character"]->setValue(0.0);
    const mixxx::EngineParameters parameters(mixxx::audio::SampleRate(48000), frames);
    effect.processChannel(&state, input.data(), smooth.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    ValveWarmState crunchyState;
    values["character"]->setValue(1.0);
    effect.processChannel(&crunchyState, input.data(), crunchy.data(), parameters, EffectEnableState::Enabled, GroupFeatureState{});
    double difference = 0;
    for (int i = frames - 1000; i < frames; ++i) {
        difference += std::abs(smooth[2 * i] - crunchy[2 * i]);
    }
    EXPECT_GT(difference / 1000, 0.001);
}

TEST(ValveWarmRegistrationTest, AvailableInBuiltInEffects) {
    BuiltInBackend backend;
    EXPECT_TRUE(backend.canInstantiateEffect(ValveWarmEffect::getId()));
    ASSERT_TRUE(backend.getManifest(ValveWarmEffect::getId()));
    EXPECT_TRUE(backend.createProcessor(backend.getManifest(ValveWarmEffect::getId())));
}

} // namespace
