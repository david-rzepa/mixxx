#include <gtest/gtest.h>

#include <QDir>
#include <QtDebug>
#include <vector>

#include "analyzer/analyzertrack.h"
#include "analyzer/analyzerwaveform.h"
#include "library/dao/analysisdao.h"
#include "test/mixxxtest.h"
#include "track/track.h"
#include "waveform/rawwaveformpixel.h"

namespace {

constexpr std::size_t kBigBufSize = 2 * 1920; // Matches the WaveformSummary
constexpr std::size_t kCanarySize = 1024 * 4;
constexpr float kMagicFloat = 1234.567890f;
constexpr float kCanaryFloat = 0.0f;
constexpr int kChannelCount = 2;
const QString kReferenceBuffersPath = QStringLiteral("reference_buffers/");

class AnalyzerWaveformTest : public MixxxTest {
  protected:
    AnalyzerWaveformTest()
            : m_aw(config(), QSqlDatabase()) {
    }

    void SetUp() override {
        m_pTrack = Track::newTemporary();
        m_pTrack->setAudioProperties(
                mixxx::audio::ChannelCount(kChannelCount),
                mixxx::audio::SampleRate(44100),
                mixxx::audio::Bitrate(),
                mixxx::Duration::fromMillis(1000));

        // Memory layout for m_canaryBigBuf looks like
        //   [ canary | big buf | canary ]

        m_canaryBigBuf.resize(kBigBufSize + 2 * kCanarySize);
        for (std::size_t i = 0; i < kCanarySize; i++) {
            m_canaryBigBuf[i] = kCanaryFloat;
        }
        for (std::size_t i = kCanarySize; i < kCanarySize + kBigBufSize; i++) {
            m_canaryBigBuf[i] = kMagicFloat;
        }
        for (std::size_t i = kCanarySize + kBigBufSize; i < 2 * kCanarySize + kBigBufSize; i++) {
            m_canaryBigBuf[i] = kCanaryFloat;
        }
    }

    void assertWaveformReference(
            ConstWaveformPointer pWaveform,
            const QString& reference_title) {
        pWaveform->dump();

        QFile f(getTestDir().filePath(kReferenceBuffersPath + reference_title));
        bool pass = true;
        // If the file is not there, we will fail and write out the .actual
        // reference file.
        const QByteArray actual = pWaveform->toByteArray();

        ASSERT_TRUE(f.open(QFile::ReadOnly));
        const QByteArray reference = f.readAll();

        if (actual.size() == reference.size()) {
            for (int i = 0; i < actual.size(); ++i) {
                if (actual.at(i) != reference.at(i)) {
                    qDebug() << "#" << i << QString::number(actual[i], 16)
                             << QString::number(reference[i], 16);
                    pass = false;
                }
            }
        } else {
            qDebug() << "##" << actual.size() << reference.size();
            pass = false;
        }

        // Fail if either we didn't pass, or the comparison file was empty.
        if (!pass) {
            QString fname_actual = reference_title + ".actual";
            qWarning() << "Buffer does not match" << reference_title
                       << ", actual buffer written to "
                       << "reference_buffers/" + fname_actual;
            QFile actualFile(getTestDir().filePath(kReferenceBuffersPath + fname_actual));
            ASSERT_TRUE(actualFile.open(QFile::WriteOnly));
            actualFile.write(actual);
            actualFile.close();
            EXPECT_TRUE(false);
        }
        f.close();
    }

    void TearDown() override {
    }

  protected:
    AnalyzerWaveform m_aw;
    TrackPointer m_pTrack;
    std::vector<CSAMPLE> m_canaryBigBuf;
};

// Basic test to make sure we don't alter the input buffer and don't step out of bounds.
TEST_F(AnalyzerWaveformTest, canary) {
    m_aw.initialize(AnalyzerTrack(m_pTrack),
            m_pTrack->getSampleRate(),
            m_pTrack->getChannels(),
            kBigBufSize / kChannelCount);
    m_aw.processSamples(&m_canaryBigBuf[kCanarySize], kBigBufSize);
    m_aw.storeResults(m_pTrack);
    m_aw.cleanup();
    std::size_t i = 0;
    for (; i < kCanarySize; i++) {
        EXPECT_FLOAT_EQ(m_canaryBigBuf[i], kCanaryFloat);
    }
    for (; i < kCanarySize + kBigBufSize; i++) {
        EXPECT_FLOAT_EQ(m_canaryBigBuf[i], kMagicFloat);
    }
    for (; i < 2 * kCanarySize + kBigBufSize; i++) {
        EXPECT_FLOAT_EQ(m_canaryBigBuf[i], kCanaryFloat);
    }

    // Small reference, compare bitwise
    assertWaveformReference(m_pTrack->getWaveform(), "AnalyzerWaveformsTest");

    // The summary is always big, so we check only the metadata
    ConstWaveformPointer pWaveformSummary = m_pTrack->getWaveformSummary();
    ASSERT_NE(pWaveformSummary, nullptr);
    EXPECT_EQ(pWaveformSummary->getDataSize(), 3842);
    EXPECT_EQ(pWaveformSummary->getCompletion(), 3842);
    EXPECT_DOUBLE_EQ(pWaveformSummary->getAudioVisualRatio(), 1.0);
}

} // namespace

TEST(RawWaveformPixelTest, PreservesSignedExtremaAcrossBothChannels) {
    const std::vector<float> samples{0.5f, -0.25f, -0.75f, 0.125f,
            0.2f, 0.75f, -0.5f, -1.0f};
    const auto first = mixxx::rawWaveformPixel(samples, 10, 10, 14, 0, 4);
    ASSERT_TRUE(first);
    EXPECT_FLOAT_EQ((*first)[0], -0.25f);
    EXPECT_FLOAT_EQ((*first)[1], 0.5f);
    const auto reduced = mixxx::rawWaveformPixel(samples, 10, 10, 14, 0, 2);
    ASSERT_TRUE(reduced);
    EXPECT_FLOAT_EQ((*reduced)[0], -0.75f);
    EXPECT_FLOAT_EQ((*reduced)[1], 0.5f);
    const auto positive = mixxx::rawWaveformPixel(samples, 10, 10, 14, 2, 4);
    ASSERT_TRUE(positive);
    EXPECT_FLOAT_EQ((*positive)[0], 0.2f);
    EXPECT_FLOAT_EQ((*positive)[1], 0.75f);
    const auto negative = mixxx::rawWaveformPixel(samples, 10, 10, 14, 3, 4);
    ASSERT_TRUE(negative);
    EXPECT_FLOAT_EQ((*negative)[0], -1.0f);
    EXPECT_FLOAT_EQ((*negative)[1], -0.5f);
    const auto zoomed = mixxx::rawWaveformPixel(samples, 10, 10, 14, 1, 8);
    ASSERT_TRUE(zoomed);
    EXPECT_FLOAT_EQ((*zoomed)[0], -0.25f);
    EXPECT_FLOAT_EQ((*zoomed)[1], 0.5f);
    const auto partial = mixxx::rawWaveformPixel(samples, 10, 8, 12, 1, 2);
    ASSERT_TRUE(partial);
    EXPECT_FLOAT_EQ((*partial)[0], -0.75f);
    EXPECT_FLOAT_EQ((*partial)[1], 0.5f);
    EXPECT_FALSE(mixxx::rawWaveformPixel(samples, 10, 8, 12, 0, 4));
    EXPECT_FALSE(mixxx::rawWaveformPixel(samples, 10, 10, 14, 4, 4));
    EXPECT_FALSE(mixxx::rawWaveformPixel(samples, 10, 10, 14, 0, 0));
}

TEST(RawWaveformPixelTest, BufferCoverageHandlesTrackEdgesAndMissingData) {
    EXPECT_TRUE(mixxx::rawWaveformWindowCovered(0, 100, 100, -20, 30));
    EXPECT_TRUE(mixxx::rawWaveformWindowCovered(0, 100, 100, 80, 120));
    EXPECT_TRUE(mixxx::rawWaveformWindowCovered(20, 40, 100, 25, 60));
    EXPECT_FALSE(mixxx::rawWaveformWindowCovered(20, 39, 100, 25, 60));
    EXPECT_FALSE(mixxx::rawWaveformWindowCovered(26, 40, 100, 25, 60));
    EXPECT_FALSE(mixxx::rawWaveformWindowCovered(0, 100, 100, 50, 50));
}

TEST(RawWaveformPixelTest, PrefetchStartsBeforeTheCurrentBufferEnds) {
    EXPECT_FALSE(mixxx::rawWaveformNeedsPrefetch(0, 1200, 3000, 899, 100));
    EXPECT_TRUE(mixxx::rawWaveformNeedsPrefetch(0, 1200, 3000, 900, 100));
    EXPECT_TRUE(mixxx::rawWaveformWindowCovered(0, 1200, 3000, 850, 950));
    EXPECT_TRUE(mixxx::rawWaveformWindowCovered(850, 1200, 3000, 900, 1000));
    EXPECT_FALSE(mixxx::rawWaveformNeedsPrefetch(1800, 1200, 3000, 2900, 100));
}
