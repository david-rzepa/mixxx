#include "effects/backends/builtin/reversebeateffect.h"

#include <algorithm>
#include <cmath>

#include "effects/backends/effectmanifest.h"
#include "engine/effects/engineeffectparameter.h"

namespace {
constexpr double kPi = 3.14159265358979323846;
}

QString ReverseBeatEffect::getId() {
    return "org.mixxx.effects.reversebeat";
}

EffectManifestPointer ReverseBeatEffect::getManifest() {
    EffectManifestPointer manifest(new EffectManifest);
    manifest->setId(getId());
    manifest->setName(QObject::tr("Reverse Beat"));
    manifest->setShortName(QObject::tr("Reverse"));
    manifest->setAuthor("Mixxx Custom");
    manifest->setVersion("1.0");
    manifest->setDescription(QObject::tr("Mixes the previous beat backwards over the current beat."));
    auto active = manifest->addParameter();
    active->setId("active");
    active->setName(QObject::tr("Active"));
    active->setShortName(QObject::tr("Active"));
    active->setDescription(QObject::tr("Bring the reverse layer in or out."));
    active->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    active->setRange(0, 0, 1);
    auto mix = manifest->addParameter();
    mix->setId("mix");
    mix->setName(QObject::tr("Reverse Level"));
    mix->setShortName(QObject::tr("Level"));
    mix->setDescription(QObject::tr("Amount of reversed audio added to the live signal."));
    mix->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    mix->setRange(0, 0.5, 1);
    auto offset = manifest->addParameter();
    offset->setId("offset");
    offset->setName(QObject::tr("Timing Offset"));
    offset->setShortName(QObject::tr("Offset"));
    offset->setDescription(QObject::tr("Move the reverse layer earlier or later, in beats."));
    offset->setValueScaler(EffectManifestParameter::ValueScaler::Linear);
    offset->setRange(-0.5, 0, 0.5);
    return manifest;
}

void ReverseBeatEffect::loadEngineEffectParameters(const QMap<QString, EngineEffectParameterPointer>& parameters) {
    m_active = parameters.value("active");
    m_mix = parameters.value("mix");
    m_offset = parameters.value("offset");
}

void ReverseBeatEffect::processChannel(ReverseBeatState* state,
        const CSAMPLE* input,
        CSAMPLE* output,
        const mixxx::EngineParameters& parameters,
        EffectEnableState,
        const GroupFeatureState& features) {
    const int channels = parameters.channelCount();
    if (channels != 2) {
        SampleUtil::copy(output, input, parameters.samplesPerBuffer());
        return;
    }
    const int frames = parameters.framesPerBuffer();
    const double sampleRate = parameters.sampleRate();
    const bool hasBeat = features.beat_length && features.beat_fraction_buffer_end &&
            features.beat_length->seconds > 0 && std::isfinite(features.beat_length->seconds);
    const double beatFrames = hasBeat ? features.beat_length->seconds * sampleRate : 0.0;
    const bool usableBeat = beatFrames >= 2 && beatFrames * 2 + 2 < ReverseBeatState::kCapacityFrames;
    double phase = usableBeat ? *features.beat_fraction_buffer_end - frames / beatFrames : 0.0;
    phase -= std::floor(phase);
    const double targetWet = std::clamp(m_active->value(), 0.0, 1.0) * std::clamp(m_mix->value(), 0.0, 1.0);
    const double targetOffset = std::clamp(m_offset->value(), -0.5, 0.5);
    const double ramp = 1.0 - std::exp(-1.0 / (0.01 * sampleRate));
    for (int frame = 0; frame < frames; ++frame) {
        const CSAMPLE left = input[2 * frame];
        const CSAMPLE right = input[2 * frame + 1];
        state->offset += ramp * (targetOffset - state->offset);
        double shiftedPhase = phase - state->offset;
        shiftedPhase -= std::floor(shiftedPhase);
        bool available = false;
        double reverseLeft = 0, reverseRight = 0;
        if (usableBeat) {
            const int offset = 1 + 2 * static_cast<int>(shiftedPhase * beatFrames);
            if (offset <= state->written && offset < ReverseBeatState::kCapacityFrames) {
                available = true;
                const int index = (state->writePosition - offset + ReverseBeatState::kCapacityFrames) % ReverseBeatState::kCapacityFrames;
                const double window = std::sin(kPi * shiftedPhase);
                reverseLeft = state->history[index][0] * window;
                reverseRight = state->history[index][1] * window;
            }
        }
        state->wet += ramp * ((available ? targetWet : 0.0) - state->wet);
        state->history[state->writePosition] = {left, right};
        state->writePosition = (state->writePosition + 1) % ReverseBeatState::kCapacityFrames;
        state->written = std::min(state->written + 1, ReverseBeatState::kCapacityFrames);
        output[2 * frame] = static_cast<CSAMPLE>(left + state->wet * reverseLeft);
        output[2 * frame + 1] = static_cast<CSAMPLE>(right + state->wet * reverseRight);
        if (usableBeat) {
            phase += 1.0 / beatFrames;
            phase -= std::floor(phase);
        }
    }
}
