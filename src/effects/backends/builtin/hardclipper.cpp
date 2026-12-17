#include "effects/backends/builtin/hardclipper.h"

#include <algorithm>

#include "effects/backends/effectmanifest.h"

QString HardClipper::getId() {
    return "org.mixxx.effects.hardclipper";
}

EffectManifestPointer HardClipper::getManifest() {
    EffectManifestPointer manifest(new EffectManifest);
    manifest->setId(getId());
    manifest->setName(QObject::tr("Hard Clipper"));
    manifest->setShortName(QObject::tr("Hard Clip"));
    manifest->setAuthor("Mixxx Custom");
    manifest->setVersion("1.0");
    manifest->setDescription(QObject::tr("Hard-clips samples at digital full scale."));
    return manifest;
}

void HardClipper::processChannel(HardClipperState*,
        const CSAMPLE* input,
        CSAMPLE* output,
        const mixxx::EngineParameters& parameters,
        EffectEnableState,
        const GroupFeatureState&) {
    for (int i = 0; i < parameters.samplesPerBuffer(); ++i) {
        output[i] = std::clamp(input[i], CSAMPLE(-1), CSAMPLE(1));
    }
}
