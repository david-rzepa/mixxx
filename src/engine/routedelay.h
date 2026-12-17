#pragma once

#include <algorithm>
#include <cstddef>

#include "audio/types.h"
#include "util/sample.h"
#include "util/samplebuffer.h"

class RouteDelay {
  public:
    static constexpr SINT kCapacity = mixxx::audio::SampleRate::kValueMax;

    RouteDelay() : m_history(2 * kCapacity) {
        m_history.clear();
    }

    void reset() {
        m_valid = 0;
        m_previous = 0;
    }

    void process(CSAMPLE* audio, std::size_t samples, SINT frames) {
        const SINT delay = std::clamp<SINT>(frames, 0, kCapacity - 1);
        if (m_valid == 0) {
            m_previous = delay;
        }
        if (delay == 0 && m_previous == 0) {
            const SINT framesToWrite = static_cast<SINT>(samples / 2);
            const SINT first = std::min(framesToWrite, kCapacity - m_write);
            SampleUtil::copy(m_history.data() + 2 * m_write, audio, 2 * first);
            if (first < framesToWrite) {
                SampleUtil::copy(m_history.data(), audio + 2 * first, 2 * (framesToWrite - first));
            }
            m_write = (m_write + framesToWrite) % kCapacity;
            m_valid = std::min(m_valid + framesToWrite, kCapacity);
            return;
        }
        for (std::size_t i = 0; i < samples; i += 2) {
            const SINT current = (m_write + kCapacity - delay) % kCapacity;
            const SINT previous = (m_write + kCapacity - m_previous) % kCapacity;
            const auto weight = static_cast<CSAMPLE>(i) / static_cast<CSAMPLE>(samples);
            for (int side = 0; side < 2; ++side) {
                m_history[2 * m_write + side] = audio[i + side];
                const auto value = delay <= m_valid ? m_history[2 * current + side] : 0.f;
                if (delay == m_previous) {
                    audio[i + side] = value;
                } else {
                    const auto old = m_previous <= m_valid ? m_history[2 * previous + side] : 0.f;
                    audio[i + side] = old + weight * (value - old);
                }
            }
            m_write = (m_write + 1) % kCapacity;
            m_valid = std::min(m_valid + 1, kCapacity);
        }
        m_previous = delay;
    }

  private:
    mixxx::SampleBuffer m_history;
    SINT m_write = 0;
    SINT m_valid = 0;
    SINT m_previous = 0;
};
