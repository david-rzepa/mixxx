#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <QString>
#include <QtDebug>
#include <memory>
#include <tuple>
#include <vector>

#include "effects/backends/effectsbackendmanager.h"
#include "effects/effectchain.h"
#include "effects/effectslot.h"
#include "effects/effectsmanager.h"
#include "engine/channels/enginechannel.h"
#include "engine/enginemixer.h"
#include "gtest/gtest.h"
#include "test/signalpathtest.h"
#include "util/sample.h"
#include "util/types.h"

using ::testing::Return;
using ::testing::_;

namespace {

class EngineChannelMock : public EngineChannel {
  public:
    EngineChannelMock(const QString& group,
            ChannelOrientation defaultOrientation,
            EngineMixer* pEngineMixer)
            : EngineChannel(pEngineMixer->registerChannelGroup(group),
                      defaultOrientation,
                      nullptr,
                      /*isTalkoverChannel*/ false,
                      /*isPrimarydeck*/ true) {
    }

    void applyVolume(CSAMPLE*, const std::size_t) {
    }

    MOCK_METHOD(ActiveState, updateActiveState, (), (override));
    MOCK_METHOD(bool, isActive, (), (override));
    MOCK_METHOD(bool, isMainMixEnabled, (), (override, const));
    MOCK_METHOD(bool, isPflEnabled, (), (override, const));
    MOCK_METHOD(void, process, (CSAMPLE * pInOut, const std::size_t bufferSize), (override));
    MOCK_METHOD(void, collectFeatures, (GroupFeatureState * pGroupFeatures), (override, const));
    MOCK_METHOD(void, postProcess, (const std::size_t bufferSize), (override));
};

class EngineMixerTest
        : public BaseSignalPathTest,
          public testing::WithParamInterface<std::tuple<int, bool>> {
  protected:
    void assertMainBufferMatchesGolden(const QString& testName) {
        assertBufferMatchesReference(m_pEngineMixer->getMainBuffer(),
                QStringLiteral("%1-main").arg(testName));
    };

    void assertHeadphoneBufferMatchesGolden(const QString& testName) {
        assertBufferMatchesReference(m_pEngineMixer->getHeadphoneBuffer(),
                QStringLiteral("%1-headphone").arg(testName));
    };
    void assertBuffers() {
        QString testname = QString(::testing::UnitTest::GetInstance()->current_test_info()->name());
        assertMainBufferMatchesGolden(testname);
        assertHeadphoneBufferMatchesGolden(testname);
    }

    // this contains all the ugliness...
    std::pair<EngineChannelMock*, std::span<const CSAMPLE>> makeChannel(
            const QString& group, float bufferInitValue) {
        auto pChannelOwner = std::make_unique<EngineChannelMock>(
                group, EngineChannel::CENTER, m_pEngineMixer.get());
        auto* pChannel = pChannelOwner.get();
        m_pEngineMixer->addChannel(std::move(pChannelOwner));

        // Pretend that the channel processed the buffer by filling it with values
        auto buffer = m_pEngineMixer->getChannelBuffer(group);
        SampleUtil::fill(const_cast<CSAMPLE*>(buffer.data()), bufferInitValue, buffer.size());
        return {pChannel, buffer};
    }

  public:
    static std::string nameGenerator(
            const testing::TestParamInfo<EngineMixerTest::ParamType>& info) {
        auto [channelCount, isPfl] = info.param;
        std::string name;
        switch (channelCount) {
        case 1:
            name = "Single";
            break;
        case 2:
            name = "Two";
            break;
        case 3:
            name = "Three";
            break;
        }
        name += "Channel";
        if (isPfl) {
            name += "PFL";
        }
        return name;
    };
};

INSTANTIATE_TEST_SUITE_P(EngineMixerTestSuite,
        EngineMixerTest,
        testing::Combine(testing::Values(1, 2, 3), testing::Bool()),
        EngineMixerTest::nameGenerator);

TEST_P(EngineMixerTest, OutputWorks) {
    const auto [channelCount, isPfl] = GetParam();

    std::vector<std::pair<EngineChannelMock*, std::span<const CSAMPLE>>> channels;
    channels.reserve(channelCount);
    for (int i = 1; i <= channelCount; ++i) {
        QString group = QStringLiteral("[Test%1]").arg(i);
        CSAMPLE bufferInitValue = i * 0.1f;
        channels.push_back(makeChannel(group, bufferInitValue));
    }

    for (auto [pChannel, buffer] : channels) {
        // Instruct the mock to claim it is active and main
        EXPECT_CALL(*pChannel, updateActiveState())
                .Times(1)
                .WillOnce(Return(EngineChannel::ActiveState::Active));
        // behavior needs to differ slightly depending on whether channel is PFL
        if (isPfl) {
            EXPECT_CALL(*pChannel, isActive())
                    .Times(2)
                    .WillRepeatedly(Return(true));
        } else {
            EXPECT_CALL(*pChannel, isActive())
                    .Times(1)
                    .WillOnce(Return(true));
        }
        EXPECT_CALL(*pChannel, isMainMixEnabled())
                .Times(1)
                .WillOnce(Return(true));
        EXPECT_CALL(*pChannel, isPflEnabled())
                .Times(1)
                .WillOnce(Return(isPfl));
        EXPECT_CALL(*pChannel, collectFeatures(_))
                .Times(1);
        EXPECT_CALL(*pChannel, postProcess(static_cast<int>(buffer.size())))
                .Times(1);

        // Instruct the mock to just return when process() gets called.
        EXPECT_CALL(*pChannel, process(_, static_cast<int>(buffer.size())))
                .Times(1)
                .WillOnce(Return());
    }

    m_pEngineMixer->process(static_cast<int>(channels.at(0).second.size()));

    assertBuffers();
}

TEST_P(EngineMixerTest, MasterLimiterAndCueStayAligned) {
    if (GetParam() != std::make_tuple(1, true)) {
        GTEST_SKIP();
    }
    const auto manifest = m_pEffectsManager->getBackendManager()->getManifest(
            QStringLiteral("https://dave.local/lv2/master-limiter"), EffectBackendType::LV2);
    if (!manifest) GTEST_SKIP() << "Master limiter LV2 is not available";
    m_pEffectsManager->setup();
    auto chain = m_pEffectsManager->getStandardEffectChain(0);
    auto slot = chain->getEffectSlot(0);
    slot->loadEffectWithDefaults(manifest);
    slot->setEnabled(true);
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1]", "group_[Master]_enable"), 1);
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1]", "mix"), 1);
    ControlObject::set(ConfigKey("[Master]", "headMix"), -1);
    ControlObject::set(ConfigKey("[App]", "samplerate"), 48000);
    QCoreApplication::processEvents();
    EXPECT_TRUE(chain->getActiveChannels().contains(m_pEngineMixer->getChannelGroup("[Master]")));
    EXPECT_TRUE(slot->isLoaded());
    EXPECT_EQ(ControlObject::get(ConfigKey("[EffectRack1_EffectUnit1_Effect1]", "enabled")), 1);
    EXPECT_EQ(ControlObject::get(ConfigKey("[EffectRack1_EffectUnit1]", "enabled")), 1);
    EXPECT_EQ(ControlObject::get(ConfigKey("[EffectRack1_EffectUnit1]", "mix")), 1);
    auto [channel, buffer] = makeChannel("[TestCue]", 0);
    EXPECT_CALL(*channel, updateActiveState()).WillRepeatedly(Return(EngineChannel::ActiveState::Active));
    EXPECT_CALL(*channel, isActive()).WillRepeatedly(Return(true));
    EXPECT_CALL(*channel, isMainMixEnabled()).WillRepeatedly(Return(true));
    EXPECT_CALL(*channel, isPflEnabled()).WillRepeatedly(Return(true));
    EXPECT_CALL(*channel, collectFeatures(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*channel, postProcess(_)).Times(testing::AnyNumber());
    EXPECT_CALL(*channel, process(_, _)).Times(testing::AnyNumber());
    for (int i = 0; i < 3; ++i) m_pEngineMixer->process(buffer.size());
    auto* samples = const_cast<CSAMPLE*>(buffer.data());
    samples[100] = samples[101] = 0.2f;
    m_pEngineMixer->process(buffer.size());
    const auto main = m_pEngineMixer->getMainBuffer();
    const auto cue = m_pEngineMixer->getHeadphoneBuffer();
    auto mainPeak = std::max_element(main.begin(), main.end());
    auto cuePeak = std::max_element(cue.begin(), cue.end());
    EXPECT_GT(*mainPeak, 0.001f);
    EXPECT_GT(*cuePeak, 0.001f);
    EXPECT_EQ(std::distance(main.begin(), mainPeak), 100 + 2 * 240);
    EXPECT_EQ(std::distance(main.begin(), mainPeak), std::distance(cue.begin(), cuePeak));
    samples[100] = samples[101] = 0;
    const auto valveManifest = m_pEffectsManager->getBackendManager()->getManifest(
            QStringLiteral("org.mixxx.effects.valvewarm"), EffectBackendType::BuiltIn);
    ASSERT_TRUE(valveManifest);
    auto valve = chain->getEffectSlot(1);
    valve->loadEffectWithDefaults(valveManifest);
    valve->setEnabled(true);
    for (int i = 0; i < 4; ++i) m_pEngineMixer->process(buffer.size());
    samples[100] = samples[101] = 0.2f;
    m_pEngineMixer->process(buffer.size());
    mainPeak = std::max_element(main.begin(), main.end());
    cuePeak = std::max_element(cue.begin(), cue.end());
    EXPECT_EQ(std::distance(main.begin(), mainPeak), 100 + 2 * (240 + 32));
    EXPECT_EQ(std::distance(main.begin(), mainPeak), std::distance(cue.begin(), cuePeak));
    samples[100] = samples[101] = 0;
    valve->setEnabled(false);
    slot->setEnabled(false);
    for (int i = 0; i < 4; ++i) m_pEngineMixer->process(buffer.size());
    samples[100] = samples[101] = 0.2f;
    m_pEngineMixer->process(buffer.size());
    mainPeak = std::max_element(main.begin(), main.end());
    cuePeak = std::max_element(cue.begin(), cue.end());
    EXPECT_EQ(std::distance(main.begin(), mainPeak), 100);
    EXPECT_EQ(std::distance(cue.begin(), cuePeak), 100);
    const auto testManifest = m_pEffectsManager->getBackendManager()->getManifest(
            QStringLiteral("https://dave.local/lv2/latency-test"), EffectBackendType::LV2);
    if (!testManifest) return;
    ASSERT_EQ(testManifest->parameters().size(), 1);
    samples[100] = samples[101] = 0;
    slot->loadEffectWithDefaults(testManifest);
    slot->setEnabled(true);
    for (int i = 0; i < 4; ++i) m_pEngineMixer->process(buffer.size());
    samples[100] = samples[101] = 0.2f;
    m_pEngineMixer->process(buffer.size());
    mainPeak = std::max_element(main.begin(), main.end());
    cuePeak = std::max_element(cue.begin(), cue.end());
    EXPECT_EQ(std::distance(main.begin(), mainPeak), 100 + 2 * 40);
    EXPECT_EQ(std::distance(main.begin(), mainPeak), std::distance(cue.begin(), cuePeak));
    samples[100] = samples[101] = 0;
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1_Effect1]", "parameter1"), 80);
    for (int i = 0; i < 4; ++i) m_pEngineMixer->process(buffer.size());
    samples[100] = samples[101] = 0.2f;
    m_pEngineMixer->process(buffer.size());
    mainPeak = std::max_element(main.begin(), main.end());
    cuePeak = std::max_element(cue.begin(), cue.end());
    EXPECT_EQ(std::distance(main.begin(), mainPeak), 100 + 2 * 80);
    EXPECT_EQ(std::distance(main.begin(), mainPeak), std::distance(cue.begin(), cuePeak));
}

TEST_P(EngineMixerTest, CueEffectDoesNotDelaySourceTwice) {
    if (GetParam() != std::make_tuple(1, true)) GTEST_SKIP();
    const auto manifest = m_pEffectsManager->getBackendManager()->getManifest(
            QStringLiteral("https://dave.local/lv2/latency-test"), EffectBackendType::LV2);
    if (!manifest) GTEST_SKIP() << "Latency test LV2 is not available";
    auto [first, firstBuffer] = makeChannel("[TestCue1]", 0);
    auto [second, secondBuffer] = makeChannel("[TestCue2]", 0);
    m_pEffectsManager->registerInputChannel(m_pEngineMixer->getChannelGroup("[TestCue1]"));
    m_pEffectsManager->registerInputChannel(m_pEngineMixer->getChannelGroup("[TestCue2]"));
    m_pEffectsManager->setup();
    auto slot = m_pEffectsManager->getStandardEffectChain(0)->getEffectSlot(0);
    slot->loadEffectWithDefaults(manifest);
    slot->setEnabled(true);
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1]", "group_[TestCue1]_enable"), 1);
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1]", "mix"), 1);
    ControlObject::set(ConfigKey("[Master]", "headMix"), -1);
    ControlObject::set(ConfigKey("[App]", "samplerate"), 48000);
    QCoreApplication::processEvents();
    for (auto* channel : {first, second}) {
        EXPECT_CALL(*channel, updateActiveState()).WillRepeatedly(Return(EngineChannel::ActiveState::Active));
        EXPECT_CALL(*channel, isActive()).WillRepeatedly(Return(true));
        EXPECT_CALL(*channel, isMainMixEnabled()).WillRepeatedly(Return(true));
        EXPECT_CALL(*channel, isPflEnabled()).WillRepeatedly(Return(true));
        EXPECT_CALL(*channel, collectFeatures(_)).Times(testing::AnyNumber());
        EXPECT_CALL(*channel, postProcess(_)).Times(testing::AnyNumber());
        EXPECT_CALL(*channel, process(_, _)).Times(testing::AnyNumber());
    }
    for (int i = 0; i < 4; ++i) m_pEngineMixer->process(firstBuffer.size());
    const_cast<CSAMPLE*>(firstBuffer.data())[100] = 0.2f;
    const_cast<CSAMPLE*>(secondBuffer.data())[101] = 0.2f;
    m_pEngineMixer->process(firstBuffer.size());
    const auto main = m_pEngineMixer->getMainBuffer();
    const auto cue = m_pEngineMixer->getHeadphoneBuffer();
    auto peak = [](std::span<const CSAMPLE> data, int channel) {
        int index = channel;
        for (int i = channel; i < static_cast<int>(data.size()); i += 2) {
            if (std::abs(data[i]) > std::abs(data[index])) index = i;
        }
        return index / 2;
    };
    EXPECT_EQ(peak(cue, 0), 90);
    EXPECT_EQ(peak(main, 0), peak(cue, 0));
    EXPECT_EQ(peak(main, 1), 50);
}

} // namespace
