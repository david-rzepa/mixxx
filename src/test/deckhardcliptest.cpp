#include <gtest/gtest.h>

#include <array>

#include "engine/deckhardclip.h"

TEST(DeckHardClipTest, ClipsOnlySamplesOutsideFullScale) {
    std::array<CSAMPLE, 8> samples{-1.4f, -1.f, -0.5f, 0.f, 0.5f, 1.f, 1.4f, -2.f};
    mixxx::hardClipDeck(samples.data(), samples.size());
    const std::array<CSAMPLE, 8> expected{-1.f, -1.f, -0.5f, 0.f, 0.5f, 1.f, 1.f, -1.f};
    EXPECT_EQ(samples, expected);
}

TEST(DeckHardClipTest, StemMixAndIndividualStemsRemainConsistent) {
    std::array<CSAMPLE, 4> mix{2.f, -1.5f, 0.5f, -0.5f};
    std::array<CSAMPLE, 8> stems{1.5f, -1.f, 0.5f, -0.5f, 0.3f, -0.2f, 0.2f, -0.3f};
    mixxx::hardClipDeckStems(mix.data(), stems.data(), 2, 4);
    EXPECT_FLOAT_EQ(mix[0], 1.f);
    EXPECT_FLOAT_EQ(mix[1], -1.f);
    for (int frame = 0; frame < 2; ++frame) {
        for (int side = 0; side < 2; ++side) {
            EXPECT_NEAR(stems[frame * 4 + side] + stems[frame * 4 + 2 + side], mix[frame * 2 + side], 1e-6);
        }
    }
    EXPECT_FLOAT_EQ(stems[4], 0.3f);
}
