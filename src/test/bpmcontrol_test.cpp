#include "engine/controls/bpmcontrol.h"

#include <gtest/gtest.h>

#include <QScopedPointer>
#include <QtDebug>

#include "audio/types.h"
#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "mixxxtest.h"
#include "track/beats.h"
#include "track/track.h"
#include "waveform/beatgridsubdivisions.h"
#include "waveform/fixedwaveformview.h"

class BpmControlTest : public MixxxTest {
};

TEST_F(BpmControlTest, ShortestPercentageChange) {
    const double kEpsilon = 0.0000000001;
    EXPECT_NEAR(-0.02, BpmControl::shortestPercentageChange(0.01, 0.99), kEpsilon);
    EXPECT_NEAR(0.02, BpmControl::shortestPercentageChange(0.99, 0.01), kEpsilon);
    EXPECT_NEAR(0.40, BpmControl::shortestPercentageChange(0.80, 0.20), kEpsilon);
    EXPECT_NEAR(-0.40, BpmControl::shortestPercentageChange(0.20, 0.80), kEpsilon);
}

TEST_F(BpmControlTest, BeatContext_BeatGrid) {
    constexpr auto sampleRate = mixxx::audio::SampleRate(44100);

    TrackPointer pTrack = Track::newTemporary();
    pTrack->setAudioProperties(
            mixxx::audio::ChannelCount(2),
            mixxx::audio::SampleRate(sampleRate),
            mixxx::audio::Bitrate(),
            mixxx::Duration::fromSeconds(180));

    const auto bpm = mixxx::Bpm(60.0);
    const mixxx::audio::FrameDiff_t expectedBeatLengthFrames = (60.0 * sampleRate / bpm.value());

    const mixxx::BeatsPointer pBeats = mixxx::Beats::fromConstTempo(
            pTrack->getSampleRate(), mixxx::audio::kStartFramePos, bpm);

    // On a beat.
    mixxx::audio::FramePos prevBeatPosition;
    mixxx::audio::FramePos nextBeatPosition;
    mixxx::audio::FrameDiff_t beatLengthFrames;
    double beatPercentage;
    EXPECT_TRUE(BpmControl::getBeatContext(pBeats,
            mixxx::audio::kStartFramePos,
            &prevBeatPosition,
            &nextBeatPosition,
            &beatLengthFrames,
            &beatPercentage));
    EXPECT_EQ(mixxx::audio::kStartFramePos, prevBeatPosition);
    EXPECT_EQ(mixxx::audio::FramePos{beatLengthFrames}, nextBeatPosition);
    EXPECT_DOUBLE_EQ(expectedBeatLengthFrames, beatLengthFrames);
    EXPECT_DOUBLE_EQ(0.0, beatPercentage);
}

TEST_F(BpmControlTest, SixteenthNotesAlignToBeatGrid) {
    const auto beats = mixxx::Beats::fromConstTempo(mixxx::audio::SampleRate(44100),
            mixxx::audio::FramePos(44100), mixxx::Bpm(120));
    const auto positions = mixxx::beatgridSixteenthNotes(*beats,
            mixxx::audio::FramePos(33075), mixxx::audio::FramePos(55125));
    ASSERT_EQ(positions.size(), 4);
    EXPECT_DOUBLE_EQ(positions[0].value(), 33075);
    EXPECT_DOUBLE_EQ(positions[1].value(), 38587.5);
    EXPECT_DOUBLE_EQ(positions[2].value(), 49612.5);
    EXPECT_DOUBLE_EQ(positions[3].value(), 55125);
    EXPECT_TRUE(mixxx::beatgridSixteenthNotes(*beats,
            mixxx::audio::FramePos(44100), mixxx::audio::FramePos(44100)).empty());
}

TEST_F(BpmControlTest, TwoBeatModePreservesPriorSelections) {
    EXPECT_EQ(mixxx::fixedWaveformBeatCount(1), 1);
    EXPECT_EQ(mixxx::fixedWaveformBeatCount(2), 2);
    EXPECT_EQ(mixxx::fixedWaveformBeatCount(3), 4);
    EXPECT_EQ(mixxx::fixedWaveformBeatCount(6), 32);
    EXPECT_EQ(mixxx::fixedWaveformBeatCount(7), 0);
    EXPECT_EQ(mixxx::migrateFixedWaveformSelection(1, 1), 1);
    EXPECT_EQ(mixxx::migrateFixedWaveformSelection(2, 1), 3);
    EXPECT_EQ(mixxx::migrateFixedWaveformSelection(5, 1), 6);
    EXPECT_EQ(mixxx::migrateFixedWaveformSelection(1, 0), 3);
    EXPECT_EQ(mixxx::migrateFixedWaveformSelection(2, 2), 2);
    const auto beats = mixxx::Beats::fromConstTempo(mixxx::audio::SampleRate(44100),
            mixxx::audio::FramePos(44100), mixxx::Bpm(120));
    const auto subdivisions = mixxx::beatgridSixteenthNotes(*beats,
            mixxx::audio::FramePos(44100), mixxx::audio::FramePos(88200));
    ASSERT_EQ(subdivisions.size(), 6);
    EXPECT_DOUBLE_EQ(subdivisions.front().value(), 49612.5);
    EXPECT_DOUBLE_EQ(subdivisions.back().value(), 82687.5);
}
