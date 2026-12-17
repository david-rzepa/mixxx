#include <gtest/gtest.h>

#include "util/transientpeakgain.h"

TEST(TransientPeakGainTest, FindsLargestWindowMinimumAcrossBothChannels) {
    TransientPeakGain analyzer(2);
    for (const auto value : {0.1f, 0.8f, 0.9f, 0.7f, 0.6f, 0.1f}) {
        analyzer.add(value, 0.1f);
    }
    EXPECT_NEAR(analyzer.gain(), 0.98 / 0.7, 1e-6);
}

TEST(TransientPeakGainTest, DoesNotCombineAlternatingChannelPeaks) {
    TransientPeakGain analyzer(2);
    analyzer.add(0.9f, 0.1f);
    analyzer.add(0.1f, 0.9f);
    analyzer.add(0.9f, 0.1f);
    analyzer.add(0.1f, 0.9f);
    EXPECT_NEAR(analyzer.gain(), 9.8, 1e-5);
}

TEST(TransientPeakGainTest, RejectsSilenceAndIncompleteAudio) {
    TransientPeakGain silent(4);
    for (int i = 0; i < 20; ++i) {
        silent.add(0.0f, 0.0f);
    }
    EXPECT_EQ(silent.gain(), 0.0);
    TransientPeakGain shortTrack(4);
    shortTrack.add(1.0f, 1.0f);
    EXPECT_EQ(shortTrack.gain(), 0.0);
}
