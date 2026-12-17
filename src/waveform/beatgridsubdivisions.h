#pragma once

#include <vector>

#include "track/beats.h"

namespace mixxx {

inline std::vector<audio::FramePos> beatgridSixteenthNotes(
        const Beats& beats, audio::FramePos start, audio::FramePos end) {
    std::vector<audio::FramePos> positions;
    if (!start.isValid() || !end.isValid() || end <= start) {
        return positions;
    }
    auto current = beats.iteratorFrom(start);
    if (current == beats.cend()) {
        return positions;
    }
    if (*current > start) {
        if (current == beats.cbegin()) {
            return positions;
        }
        --current;
    }
    while (current != beats.cend() && *current <= end) {
        auto next = current;
        ++next;
        if (next == beats.cend() || !current->isValid() || !next->isValid() || *next <= *current) {
            break;
        }
        const auto beatLength = *next - *current;
        for (int subdivision = 1; subdivision < 4; ++subdivision) {
            const auto position = *current + beatLength * (subdivision / 4.0);
            if (position >= start && position <= end) {
                positions.push_back(position);
            }
        }
        current = next;
    }
    return positions;
}

} // namespace mixxx
