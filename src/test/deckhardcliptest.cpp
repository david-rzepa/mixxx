#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <vector>

#include "engine/deckhardclip.h"

TEST(DeckHardClipTest, BelowThresholdIsTransparentWithSixteenFrameDelay) {
    mixxx::DeckHardClip clip;
    constexpr int n = 1024;
    std::vector<CSAMPLE> samples(n * 2), input(n * 2);
    for (int i = 0; i < n; ++i) samples[2 * i] = samples[2 * i + 1] = static_cast<CSAMPLE>(0.4 * std::sin(i * 0.13));
    input = samples;
    clip.process(samples.data(), n, 2);
    for (int i = 40; i < n; ++i) EXPECT_NEAR(samples[2 * i], input[2 * (i - clip.kDelayFrames)], 0.001);
}

TEST(DeckHardClipTest, ClipsOverdrivenSignal) {
    mixxx::DeckHardClip clip;
    std::vector<CSAMPLE> samples(2048, 2.0f);
    clip.process(samples.data(), samples.size() / 2, 2);
    EXPECT_NEAR(samples[1000], 1.0, 0.001);
}

TEST(DeckHardClipTest, OversamplingReducesAliasingFromClipping) {
    mixxx::DeckHardClip clip;
    constexpr int frames = 24000;
    constexpr double pi = 3.14159265358979323846;
    std::vector<CSAMPLE> samples(frames * 2);
    double rawSin = 0, rawCos = 0;
    for (int i = 0; i < frames; ++i) {
        const double signal = 2 * std::sin(2 * pi * 7000 * i / 48000.0);
        samples[2 * i] = samples[2 * i + 1] = static_cast<CSAMPLE>(signal);
        if (i >= 128) {
            const double raw = std::clamp(signal, -1.0, 1.0);
            rawSin += raw * std::sin(2 * pi * 13000 * i / 48000.0);
            rawCos += raw * std::cos(2 * pi * 13000 * i / 48000.0);
        }
    }
    clip.process(samples.data(), frames, 2);
    double filteredSin = 0, filteredCos = 0;
    for (int i = 128; i < frames; ++i) {
        filteredSin += samples[2 * i] * std::sin(2 * pi * 13000 * i / 48000.0);
        filteredCos += samples[2 * i] * std::cos(2 * pi * 13000 * i / 48000.0);
    }
    EXPECT_LT(std::hypot(filteredSin, filteredCos), 0.25 * std::hypot(rawSin, rawCos));
}

TEST(DeckHardClipTest, StemMixAndIndividualStemsRemainConsistent) {
    mixxx::DeckHardClip clip;
    std::vector<CSAMPLE> stems(512 * 4), mix(512 * 2);
    for (int i = 0; i < 512; ++i) {
        stems[4 * i] = stems[4 * i + 1] = 1.5f;
        stems[4 * i + 2] = stems[4 * i + 3] = 0.5f;
    }
    clip.process(stems.data(), 512, 4, mix.data());
    for (int i = 0; i < 512; ++i) {
        EXPECT_NEAR(stems[4 * i] + stems[4 * i + 2], mix[2 * i], 1e-6);
        EXPECT_NEAR(stems[4 * i + 1] + stems[4 * i + 3], mix[2 * i + 1], 1e-6);
    }
    EXPECT_NEAR(mix[1000], 1.f, 0.001);
}
