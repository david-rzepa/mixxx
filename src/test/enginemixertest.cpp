#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <QString>
#include <QtDebug>
#include <array>
#include <memory>
#include <tuple>
#include <vector>

#include "effects/backends/effectsbackendmanager.h"
#include "effects/chains/equalizereffectchain.h"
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
    EXPECT_EQ(peak(main, 1), 90);
    EXPECT_EQ(peak(cue, 1), 90);
}

TEST(RouteDelayTest, StereoHistoryWrapAndReset) {
    RouteDelay delay;
    std::array<CSAMPLE, 514> block{};
    const int frames = block.size() / 2;
    for (int i = 0; i < 2 * RouteDelay::kCapacity; i += frames) {
        const int lag = i < RouteDelay::kCapacity ? 0 : 401;
        for (int j = 0; j < frames; ++j) {
            block[2 * j] = i + j;
            block[2 * j + 1] = -(i + j);
        }
        delay.process(block.data(), block.size(), lag);
        if (lag == 0 || i >= RouteDelay::kCapacity + frames) {
            for (int j = 0; j < frames; ++j) {
                ASSERT_EQ(block[2 * j], i + j - lag);
                ASSERT_EQ(block[2 * j + 1], -(i + j - lag));
            }
        } else {
            for (int j = 0; j < frames; ++j) {
                ASSERT_EQ(block[2 * j], -block[2 * j + 1]);
            }
        }
    }
    delay.reset();
    block.fill(1);
    delay.process(block.data(), block.size(), 401);
    EXPECT_TRUE(std::all_of(block.begin(), block.end(), [](CSAMPLE v) { return v == 0; }));
}

class PulseChannel final : public EngineChannel {
  public:
    PulseChannel(const QString& group,
            EngineMixer* mixer,
            EffectsManager* effects,
            ChannelOrientation orientation,
            int side,
            int stems)
            : EngineChannel(mixer->registerChannelGroup(group), orientation, effects, false, true),
              m_side(side) {
        for (int i = 0; i < stems; ++i) {
            auto stem = mixer->registerChannelGroup(QStringLiteral("[PulseStem%1]").arg(i));
            effects->registerInputChannel(stem);
            m_handles.push_back(stem.handle());
        }
        m_active = true;
        setMainMix(true);
        setPfl(true);
    }

    ActiveState updateActiveState() override {
        return ActiveState::Active;
    }
    void collectFeatures(GroupFeatureState*) const override {
    }
    void process(CSAMPLE* audio, std::size_t samples) override {
        SampleUtil::clear(audio, samples);
        if (pulse) {
            audio[14 + m_side] = 0.1f;
        }
    }
    int subChannelCount() const override {
        return static_cast<int>(m_handles.size());
    }
    ChannelHandle subChannelHandle(int i) const override {
        return m_handles.at(i);
    }
    void copySubChannel(CSAMPLE* audio, int i, std::size_t samples) const override {
        SampleUtil::clear(audio, samples);
        if (pulse) {
            audio[14 + i % 2] = 0.05f;
        }
    }

    bool pulse = false;

  private:
    int m_side;
    std::vector<ChannelHandle> m_handles;
};

class MixerLatencyTest : public BaseSignalPathTest {
  protected:
    void SetUp() override {
        BaseSignalPathTest::SetUp();
        if (!m_pEffectsManager->getBackendManager()->getManifest(
                    QStringLiteral("https://dave.local/lv2/latency-test"), EffectBackendType::LV2)) {
            GTEST_SKIP() << "Latency test LV2 is not available";
        }
        ControlObject::set(ConfigKey("[Master]", "headMix"), -1);
        ControlObject::set(ConfigKey("[App]", "samplerate"), 48000);
    }

    PulseChannel* add(const QString& group,
            EngineChannel::ChannelOrientation orientation,
            int side,
            int stems = 0) {
        auto channel = std::make_unique<PulseChannel>(
                group, m_pEngineMixer.get(), m_pEffectsManager.get(), orientation, side, stems);
        channels.push_back(channel.get());
        m_pEngineMixer->addChannel(std::move(channel));
        return channels.back();
    }

    void route(int unit, const QStringList& groups, int frames, double mix = 1) {
        auto chain = m_pEffectsManager->getStandardEffectChain(unit - 1);
        ASSERT_TRUE(chain);
        auto slot = chain->getEffectSlot(0);
        slot->loadEffectWithDefaults(m_pEffectsManager->getBackendManager()->getManifest(
                QStringLiteral("https://dave.local/lv2/latency-test"), EffectBackendType::LV2));
        slot->setEnabled(true);
        const auto rack = QStringLiteral("[EffectRack1_EffectUnit%1]").arg(unit);
        const auto defaults = chain->getActiveChannels();
        for (const auto& input : defaults) {
            ControlObject::set(ConfigKey(rack, QStringLiteral("group_%1_enable").arg(input.name())), 0);
        }
        for (const auto& group : groups) {
            ControlObject::set(ConfigKey(rack, QStringLiteral("group_%1_enable").arg(group)), 1);
            ASSERT_TRUE(chain->getActiveChannels().contains(m_pEngineMixer->getChannelGroup(group)));
        }
        ControlObject::set(ConfigKey(rack, "mix"), mix);
        ControlObject::set(ConfigKey(
                QStringLiteral("[EffectRack1_EffectUnit%1_Effect1]").arg(unit), "parameter1"), frames);
    }

    void check(int delay, int mainMask = 3, int cueMask = 3) {
        QCoreApplication::processEvents();
        constexpr int samples = 64;
        for (int block = 0; block < 16; ++block) {
            m_pEngineMixer->process(samples);
        }
        for (int block = 0; block < 16; ++block) {
            for (auto* channel : channels) {
                channel->pulse = block == 0;
            }
            m_pEngineMixer->process(samples);
            auto verify = [&](const char* name, std::span<const CSAMPLE> audio, int mask) {
                for (int i = 0; i < samples; ++i) {
                    const int frame = (block * samples + i) / 2;
                    const bool expected = frame == 7 + delay && (mask & (1 << (i % 2)));
                    EXPECT_EQ(std::abs(audio[i]) > 0.00001f, expected)
                            << name << " frame " << frame << " side " << i % 2
                            << " sample " << audio[i] << " delay " << delay;
                }
            };
            verify("main", m_pEngineMixer->getMainBuffer(), mainMask);
            verify("booth", m_pEngineMixer->getBoothBuffer(), mainMask);
            verify("cue", m_pEngineMixer->getHeadphoneBuffer(), cueMask);
        }
    }

    std::vector<PulseChannel*> channels;
};

TEST_F(MixerLatencyTest, RealDeckClipperAndPrefaderAgainstDryChannel) {
    auto* dry = add("[PulseDry]", EngineChannel::CENTER, 1);
    m_pEffectsManager->addDeck(m_pEngineMixer->getChannelGroup(m_sGroup1));
    m_pEffectsManager->setup();
    auto eq = m_pEffectsManager->getEqualizerEffectChain(m_sGroup1)->getEffectSlot(0);
    eq->loadEffectWithDefaults(m_pEffectsManager->getBackendManager()->getManifest(
            QStringLiteral("https://dave.local/lv2/latency-test"), EffectBackendType::LV2));
    eq->setEnabled(true);
    route(1, {"[Master]"}, 80);
    const AudioInput input(AudioPathType::VinylControl, 0, mixxx::audio::ChannelCount::stereo(), 0);
    const AudioOutput deck(AudioPathType::Deck, 0, mixxx::audio::ChannelCount::stereo(), 0);
    const AudioOutput bus(AudioPathType::Bus, 0, mixxx::audio::ChannelCount::stereo(),
            EngineChannel::CENTER);
    m_pEngineMixer->onOutputConnected(deck);
    m_pEngineMixer->onOutputConnected(bus);
    m_pChannel1->onInputConfigured(input);
    ControlObject::set(ConfigKey(m_sGroup1, "passthrough"), 1);
    m_pChannel1->setPfl(true);
    QCoreApplication::processEvents();
    std::array<CSAMPLE, 512> audio{};
    for (int i = 0; i < 6; ++i) {
        dry->pulse = i == 5;
        audio[14] = dry->pulse ? 0.1f : 0;
        m_pChannel1->receiveBuffer(input, audio.data(), audio.size() / 2);
        m_pEngineMixer->process(audio.size());
    }
    EXPECT_EQ(m_pChannel1->inputLatencyFrames(), mixxx::DeckHardClip::kDelayFrames + 40);
    for (auto output : {m_pEngineMixer->getMainBuffer(),
                 m_pEngineMixer->getHeadphoneBuffer(),
                 m_pEngineMixer->getOutputBusBuffer(EngineChannel::CENTER),
                 m_pEngineMixer->getDeckBuffer(0)}) {
        for (int side : {0, 1}) {
            if (side == 1 && output.data() == m_pEngineMixer->getDeckBuffer(0).data()) {
                continue;
            }
            int peak = side;
            for (int i = side; i < static_cast<int>(audio.size()); i += 2) {
                if (std::abs(output[i]) > std::abs(output[peak])) {
                    peak = i;
                }
            }
            EXPECT_GT(std::abs(output[peak]), 0.001f);
            EXPECT_EQ(peak / 2, 7 + mixxx::DeckHardClip::kDelayFrames + 40 + 80);
        }
    }
    m_pChannel1->onInputUnconfigured(input);
    m_pEngineMixer->onOutputDisconnected(deck);
    m_pEngineMixer->onOutputDisconnected(bus);
}

TEST_F(MixerLatencyTest, CrossfaderBusesAndSlowerCue) {
    add("[PulseA]", EngineChannel::LEFT, 0);
    add("[PulseB]", EngineChannel::RIGHT, 1);
    m_pEffectsManager->setup();
    route(1, {"[PulseA]"}, 40);
    route(2, {"[BusRight]"}, 80);
    route(3, {"[Master]"}, 40);
    route(4, {"[Headphone]"}, 80);
    check(120);
    m_pEffectsManager->getStandardEffectChain(2)->getEffectSlot(0)->setEnabled(false);
    check(120);
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1_Effect1]", "parameter1"), 80);
    ControlObject::set(ConfigKey("[Master]", "headMix"), 0);
    check(160);
    m_pEffectsManager->getStandardEffectChain(3)->getEffectSlot(0)->setEnabled(false);
    check(80);
}

#ifdef __STEM__
TEST_F(MixerLatencyTest, DecodedStemsRecombineAtTheSameFrame) {
    for (int i = 0; i < mixxx::kMaxSupportedStems; ++i) {
        const auto group = m_pEngineMixer->registerChannelGroup(
                QStringLiteral("[Channel1_Stem%1]").arg(i + 1));
        m_pChannel1->addStemHandle(group);
        m_pEffectsManager->addStem(group);
    }
    m_pEffectsManager->setup();
    const auto path = getTestDir().filePath(QStringLiteral("stems/stem01/sin_ALAC_24bit.stem.mp4"));
    ASSERT_TRUE(loadTrack(m_pMixerDeck1.get(), TrackPointer(Track::newTemporary(path))));
    m_pChannel1->setPfl(true);
    for (int i = 1; i <= mixxx::kMaxSupportedStems; ++i) {
        const auto group = QStringLiteral("[Channel1_Stem%1]").arg(i);
        ControlObject::set(ConfigKey(group, "volume"), 1);
        ControlObject::set(ConfigKey(QStringLiteral("[QuickEffectRack1_%1]").arg(group), "enabled"), 0);
    }
    route(1, {"[Channel1_Stem1]"}, 80);
    route(2, {"[Channel1_Stem3]"}, 40);
    route(3, {"[Master]"}, 40);
    QCoreApplication::processEvents();
    m_pChannel1->getEngineBuffer()->queueNewPlaypos(
            mixxx::audio::FramePos{0}, EngineBuffer::SEEK_STANDARD);
    PollingControlProxy play(m_sGroup1, "play");
    play.set(1);
    ASSERT_EQ(play.get(), 1);
    std::vector<CSAMPLE> expected;
    std::vector<CSAMPLE> stem(kProcessBufferSize);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        ProcessBuffer();
        const auto main = m_pEngineMixer->getMainBuffer().first(kProcessBufferSize);
        return std::any_of(main.begin(), main.end(), [](CSAMPLE v) { return std::abs(v) > 0.01f; });
    }, 2000));
    for (int block = 0; block < 8; ++block) {
        ProcessBuffer();
        ASSERT_EQ(m_pChannel1->subChannelCount(), 4);
        expected.resize(expected.size() + kProcessBufferSize);
        for (int i = 0; i < 4; ++i) {
            m_pChannel1->copySubChannel(stem.data(), i, kProcessBufferSize);
            SampleUtil::add(expected.data() + block * kProcessBufferSize, stem.data(), kProcessBufferSize);
        }
        if (block >= 2) {
            for (auto output : {m_pEngineMixer->getMainBuffer(), m_pEngineMixer->getHeadphoneBuffer()}) {
                for (int i = 0; i < kProcessBufferSize; ++i) {
                    ASSERT_NEAR(output[i], expected[block * kProcessBufferSize + i - 2 * 120], 0.00001f)
                            << "block " << block << " sample " << i;
                }
            }
        }
    }
    EXPECT_GT(*std::max_element(expected.begin(), expected.end()), 0.01f);
}
#endif

TEST_F(MixerLatencyTest, StemsDeckAndOutputInSeries) {
    add("[PulseA]", EngineChannel::CENTER, 0, 4);
    add("[PulseB]", EngineChannel::CENTER, 1);
    m_pEffectsManager->setup();
    route(1, {"[PulseStem0]", "[PulseStem3]"}, 80, 0.5);
    route(2, {"[PulseStem1]", "[PulseA]"}, 40);
    route(3, {"[Master]"}, 40);
    route(4, {"[MasterOutput]"}, 80);
    check(240);
    ControlObject::set(ConfigKey("[EffectRack1_EffectUnit1_Effect1]", "parameter1"), 40);
    check(200);
}

TEST_F(MixerLatencyTest, IndependentCueAndMainWithSplitMonitoring) {
    auto* main = add("[PulseA]", EngineChannel::CENTER, 0);
    auto* cue = add("[PulseB]", EngineChannel::CENTER, 1);
    main->setPfl(false);
    cue->setMainMix(false);
    m_pEffectsManager->setup();
    route(1, {"[PulseB]"}, 80);
    route(2, {"[Master]"}, 40);
    route(3, {"[MasterOutput]"}, 40);
    check(120, 1, 2);
    ControlObject::set(ConfigKey("[Master]", "headSplit"), 1);
    check(120, 1, 3);
    cue->setPfl(false);
    check(80, 1, 2);
}

TEST_F(MixerLatencyTest, TalkoverAndBooth) {
    add("[PulseA]", EngineChannel::CENTER, 0);
    auto* mic = add("[PulseB]", EngineChannel::CENTER, 1);
    const AudioInput input(AudioPathType::Microphone, 0, mixxx::audio::ChannelCount::stereo(), 0);
    m_pEngineMixer->onInputConnected(input);
    mic->setTalkover(true);
    ControlObject::set(ConfigKey("[Master]", "talkover_mix"),
            static_cast<int>(EngineMixer::MicMonitorMode::MainAndBooth));
    m_pEffectsManager->setup();
    route(1, {"[BusTalkover]"}, 80);
    route(2, {"[Master]"}, 40);
    check(80);
    m_pEffectsManager->getStandardEffectChain(0)->getEffectSlot(0)->setEnabled(false);
    check(40);
    m_pEngineMixer->onInputDisconnected(input);
}

TEST_F(MixerLatencyTest, ReenablingDoesNotReplayOldDryAudio) {
    auto* deck = add("[PulseA]", EngineChannel::CENTER, 0);
    m_pEffectsManager->setup();
    route(1, {"[PulseA]"}, 80, 0.5);
    QCoreApplication::processEvents();
    constexpr int samples = 64;
    for (int i = 0; i < 5; ++i) {
        m_pEngineMixer->process(samples);
    }
    deck->pulse = true;
    m_pEngineMixer->process(samples);
    deck->pulse = false;
    auto slot = m_pEffectsManager->getStandardEffectChain(0)->getEffectSlot(0);
    slot->setEnabled(false);
    for (int i = 0; i < 6; ++i) {
        m_pEngineMixer->process(samples);
    }
    slot->setEnabled(true);
    for (int i = 0; i < 5; ++i) {
        m_pEngineMixer->process(samples);
        for (auto output : {m_pEngineMixer->getMainBuffer(), m_pEngineMixer->getHeadphoneBuffer()}) {
            for (auto sample : output.first(samples)) {
                ASSERT_EQ(sample, 0);
            }
        }
    }
}

TEST_F(MixerLatencyTest, SharedHalfWetChainKeepsCueAndMainSeparate) {
    auto* a = add("[PulseA]", EngineChannel::CENTER, 0);
    auto* b = add("[PulseB]", EngineChannel::CENTER, 1);
    m_pEffectsManager->setup();
    route(1, {"[PulseA]", "[PulseB]"}, 80, 0.5);
    a->setPfl(false);
    b->setMainMix(false);
    check(80, 1, 2);
    a->setPfl(true);
    b->setMainMix(true);
    check(80);
}

} // namespace
