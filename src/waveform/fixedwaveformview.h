#pragma once

#include <array>

namespace mixxx {

inline constexpr std::array<int, 7> kFixedWaveformBeatCounts{0, 1, 2, 4, 8, 16, 32};

inline int fixedWaveformBeatCount(int selection) {
    return selection >= 0 && selection < static_cast<int>(kFixedWaveformBeatCounts.size())
            ? kFixedWaveformBeatCounts[selection]
            : 0;
}

inline int migrateFixedWaveformSelection(int selection, int version) {
    if (version < 1 && selection >= 1 && selection <= 4) {
        ++selection;
    }
    if (version < 2 && selection >= 2 && selection <= 5) {
        ++selection;
    }
    return selection;
}

} // namespace mixxx
