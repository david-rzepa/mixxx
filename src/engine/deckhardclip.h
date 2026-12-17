#pragma once

#include <algorithm>
#include <cstddef>

#include "util/types.h"

namespace mixxx {
inline void hardClipDeck(CSAMPLE* samples, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        samples[i] = std::clamp(samples[i], CSAMPLE(-1), CSAMPLE(1));
    }
}

inline void hardClipDeckStems(CSAMPLE* mix, CSAMPLE* stems, std::size_t frames, int channels) {
    for (std::size_t frame = 0; frame < frames; ++frame) {
        for (int side = 0; side < 2; ++side) {
            CSAMPLE& sample = mix[frame * 2 + side];
            const CSAMPLE clipped = std::clamp(sample, CSAMPLE(-1), CSAMPLE(1));
            if (sample != clipped) {
                const CSAMPLE factor = clipped / sample;
                for (int channel = side; channel < channels; channel += 2) {
                    stems[frame * channels + channel] *= factor;
                }
                sample = clipped;
            }
        }
    }
}
} // namespace mixxx
