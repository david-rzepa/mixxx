#pragma once

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <span>

#include "util/types.h"

namespace mixxx {

inline bool rawWaveformWindowCovered(SINT bufferStart,
        SINT bufferFrames,
        SINT sourceEnd,
        SINT viewStart,
        SINT viewEnd) {
    if (bufferFrames < 0 || sourceEnd < 0 || viewEnd <= viewStart) {
        return false;
    }
    const SINT first = std::max<SINT>(viewStart, 0);
    const SINT last = std::min(viewEnd, sourceEnd);
    return first >= last || (bufferStart <= first && bufferStart + bufferFrames >= last);
}

inline bool rawWaveformNeedsPrefetch(SINT bufferStart,
        SINT bufferFrames,
        SINT sourceEnd,
        SINT viewEnd,
        SINT sampleRate) {
    if (bufferFrames <= 0 || sampleRate <= 0) {
        return false;
    }
    const SINT bufferEnd = bufferStart + bufferFrames;
    return bufferEnd < sourceEnd && viewEnd + sampleRate * 3 >= bufferEnd;
}

inline std::optional<std::array<float, 2>> rawWaveformPixel(
        std::span<const float> samples,
        SINT dataStart,
        SINT viewStart,
        SINT viewEnd,
        int pixel,
        int pixels) {
    if (pixels <= 0 || pixel < 0 || pixel >= pixels || viewEnd <= viewStart) {
        return std::nullopt;
    }
    const double framesPerPixel = static_cast<double>(viewEnd - viewStart) / pixels;
    const SINT pixelStart = viewStart + static_cast<SINT>(pixel * framesPerPixel);
    const SINT pixelEnd = std::max(pixelStart + 1,
            viewStart + static_cast<SINT>((pixel + 1) * framesPerPixel));
    const SINT first = std::max(pixelStart, dataStart);
    const SINT last = std::min(pixelEnd, dataStart + static_cast<SINT>(samples.size() / 2));
    if (first >= last) {
        return std::nullopt;
    }
    float minimum = std::numeric_limits<float>::max();
    float maximum = std::numeric_limits<float>::lowest();
    for (SINT frame = first; frame < last; ++frame) {
        const auto index = static_cast<std::size_t>((frame - dataStart) * 2);
        minimum = std::min({minimum, samples[index], samples[index + 1]});
        maximum = std::max({maximum, samples[index], samples[index + 1]});
    }
    return std::array<float, 2>{minimum, maximum};
}

} // namespace mixxx
