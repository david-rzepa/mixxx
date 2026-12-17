#include "effects/backends/builtin/valvewarmeffect.h"

#include <algorithm>
#include <cmath>

#include "effects/backends/effectmanifest.h"
#include "engine/effects/engineeffectparameter.h"

namespace {
constexpr double kPi = 3.14159265358979323846;
}

ValveWarmState::ValveWarmState() {
    double sum = 0;
    for (int i = 0; i < kTaps; ++i) {
        const int n = i - (kTaps - 1) / 2;
        const double sinc = n == 0 ? 0.235 : std::sin(kPi * 0.235 * n) / (kPi * n);
        const double window = 0.42 - 0.5 * std::cos(2 * kPi * i / (kTaps - 1)) +
                0.08 * std::cos(4 * kPi * i / (kTaps - 1));
        coefficients[i] = sinc * window;
        sum += coefficients[i];
    }
    for (double& coefficient : coefficients) {
        coefficient /= sum;
    }
}

QString ValveWarmEffect::getId() {
    return "org.mixxx.effects.valvewarm";
}

EffectManifestPointer ValveWarmEffect::getManifest() {
    EffectManifestPointer manifest(new EffectManifest);
    manifest->setId(getId());
    manifest->setName(QObject::tr("Valve Warmth"));
    manifest->setShortName(QObject::tr("Valve"));
    manifest->setAuthor("Mixxx Custom");
    manifest->setVersion("1.0");
    manifest->setDescription(QObject::tr("Valve-inspired saturation with warm tone shaping."));
    manifest->setMetaknobDefault(0.25);
    auto drive = manifest->addParameter();
    drive->setId("drive");
    drive->setName(QObject::tr("Drive"));
    drive->setShortName(QObject::tr("Drive"));
    drive->setDescription(QObject::tr("Amount of valve-style saturation."));
    drive->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    drive->setDefaultLinkType(EffectManifestParameter::LinkType::Linked);
    drive->setRange(0, 0.25, 1);
    auto tone = manifest->addParameter();
    tone->setId("tone");
    tone->setName(QObject::tr("Warmth"));
    tone->setShortName(QObject::tr("Tone"));
    tone->setDescription(QObject::tr("Adds low warmth and softens high frequencies."));
    tone->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    tone->setRange(0, 0.35, 1);
    auto punch = manifest->addParameter();
    punch->setId("punch");
    punch->setName(QObject::tr("Punch"));
    punch->setShortName(QObject::tr("Punch"));
    punch->setDescription(QObject::tr("Preserves clean transients from the original signal."));
    punch->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    punch->setRange(0, 0, 1);
    auto mix = manifest->addParameter();
    mix->setId("mix");
    mix->setName(QObject::tr("Mix"));
    mix->setShortName(QObject::tr("Mix"));
    mix->setDescription(QObject::tr("Blends clean and saturated audio."));
    mix->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    mix->setRange(0, 1, 1);
    auto character = manifest->addParameter();
    character->setId("character");
    character->setName(QObject::tr("Character"));
    character->setShortName(QObject::tr("Character"));
    character->setDescription(QObject::tr("Changes saturation from smooth to crunchy."));
    character->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    character->setRange(0, 0.5, 1);
    return manifest;
}

void ValveWarmEffect::loadEngineEffectParameters(
        const QMap<QString, EngineEffectParameterPointer>& parameters) {
    m_drive = parameters.value("drive");
    m_tone = parameters.value("tone");
    m_punch = parameters.value("punch");
    m_mix = parameters.value("mix");
    m_character = parameters.value("character");
}

void ValveWarmEffect::processChannel(ValveWarmState* state,
        const CSAMPLE* input,
        CSAMPLE* output,
        const mixxx::EngineParameters& parameters,
        EffectEnableState,
        const GroupFeatureState&) {
    const double sampleRate = parameters.sampleRate();
    const double smoothing = 1.0 - std::exp(-1.0 / (0.03 * sampleRate));
    const double dcCoefficient = std::exp(-2 * kPi * 8.0 / (sampleRate * 4.0));
    const double lowCoefficient = 1.0 - std::exp(-2 * kPi * 180.0 / sampleRate);
    const double highCoefficient = 1.0 - std::exp(-2 * kPi * 3500.0 / sampleRate);
    const double fastCoeff = 1.0 - std::exp(-1.0 / (0.003 * sampleRate));
    const double slowCoeff = 1.0 - std::exp(-1.0 / (0.060 * sampleRate));
    const double transientRelease = std::exp(-1.0 / (0.035 * sampleRate));
    const double targetMix = std::clamp(m_mix->value(), 0.0, 1.0);
    const double targetPunch = std::clamp(m_punch->value(), 0.0, 1.0);
    const double targetCharacter = std::clamp(m_character->value(), 0.0, 1.0);
    const double targetDrive = std::clamp(m_drive->value(), 0.0, 1.0);
    const double targetTone = std::clamp(m_tone->value(), 0.0, 1.0);
    const int channels = parameters.channelCount();
    if (channels != 2) {
        SampleUtil::copy(output, input, parameters.samplesPerBuffer());
        return;
    }
    for (int frame = 0; frame < parameters.samplesPerBuffer(); frame += channels) {
        state->drive += smoothing * (targetDrive - state->drive);
        state->tone += smoothing * (targetTone - state->tone);
        state->mix += smoothing * (targetMix - state->mix);
        state->punch += smoothing * (targetPunch - state->punch);
        state->character += smoothing * (targetCharacter - state->character);
        const double level = std::max(std::abs(static_cast<double>(input[frame])),
                std::abs(static_cast<double>(input[frame + 1])));
        state->fastEnvelope += fastCoeff * (level - state->fastEnvelope);
        state->slowEnvelope += slowCoeff * (level - state->slowEnvelope);
        const double transient = std::clamp(
                ((state->fastEnvelope - state->slowEnvelope) / (state->slowEnvelope + 0.01) - 0.08) / 0.92, 0.0, 1.0);
        state->transientEnvelope = std::max(transient, state->transientEnvelope * transientRelease);
        const double delayedTransient = state->transientDelay[state->delayIndex];
        state->transientDelay[state->delayIndex] = state->transientEnvelope;
        const double wetMix = state->mix * (1.0 - state->punch * delayedTransient);
        const double driveCubed = state->drive * state->drive * state->drive;
        const double gain = (1.0 + 4.0 * state->drive + 35.0 * driveCubed) *
                (1.0 + 1.4 * (state->character - 0.5) * state->drive);
        const double bias = 0.18 * state->drive;
        const double biasValue = std::tanh(bias);
        const double normalization = gain * (1.0 - biasValue * biasValue) / (1.0 + 3.0 * driveCubed);
        for (int ch = 0; ch < channels; ++ch) {
            auto& c = state->channels[ch];
            const double dry = c.dry[state->delayIndex];
            c.dry[state->delayIndex] = input[frame + ch];
            c.input[c.inputIndex] = input[frame + ch];
            double wet = 0;
            for (int phase = 0; phase < 4; ++phase) {
                double up = 0;
                for (int tap = phase, n = 0; tap < ValveWarmState::kTaps; tap += 4, ++n) {
                    const int index = (c.inputIndex - n + ValveWarmState::kInputTaps) % ValveWarmState::kInputTaps;
                    up += 4.0 * state->coefficients[tap] * c.input[index];
                }
                const double saturated = (std::tanh(gain * up + bias) - biasValue) / normalization;
                const double shaped = up + state->drive * (saturated - up);
                const double dc = shaped - c.dcInput + dcCoefficient * c.dcOutput;
                c.dcInput = shaped;
                c.dcOutput = dc;
                c.shaped[c.shapedIndex] = dc;
                c.shapedIndex = (c.shapedIndex + 1) % ValveWarmState::kTaps;
                if (phase == 0) {
                    for (int tap = 0; tap < ValveWarmState::kTaps; ++tap) {
                        const int index = (c.shapedIndex - 1 - tap + ValveWarmState::kTaps) % ValveWarmState::kTaps;
                        wet += state->coefficients[tap] * c.shaped[index];
                    }
                }
            }
            c.inputIndex = (c.inputIndex + 1) % ValveWarmState::kInputTaps;
            c.low += lowCoefficient * (wet - c.low);
            c.high += highCoefficient * (wet - c.high);
            const double colored = wet + state->tone * (0.18 * c.low - 0.35 * (wet - c.high));
            output[frame + ch] = static_cast<CSAMPLE>(dry + wetMix * (colored - dry));
        }
        state->delayIndex = (state->delayIndex + 1) % 32;
    }
}
