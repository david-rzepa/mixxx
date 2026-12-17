#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <utility>

class TransientPeakGain {
  public:
    explicit TransientPeakGain(std::uint64_t maxClippedFrames)
            : m_window(maxClippedFrames + 1) {
    }

    void add(float left, float right) {
        const std::array<float, 2> samples{left, right};
        for (int channel = 0; channel < 2; ++channel) {
            const float value = std::abs(samples[channel]);
            if (!std::isfinite(value)) {
                m_invalid = true;
                return;
            }
            auto& queue = m_minimum[channel];
            while (!queue.empty() && queue.back().second >= value) {
                queue.pop_back();
            }
            queue.emplace_back(m_frame, value);
            while (!queue.empty() && queue.front().first + m_window <= m_frame) {
                queue.pop_front();
            }
            if (m_frame + 1 >= m_window) {
                m_threshold = std::max(m_threshold, static_cast<double>(queue.front().second));
            }
        }
        ++m_frame;
    }

    double gain() const {
        return !m_invalid && m_frame >= m_window && m_threshold > 0.0 ? 0.98 / m_threshold : 0.0;
    }

  private:
    std::uint64_t m_window;
    std::uint64_t m_frame = 0;
    double m_threshold = 0;
    bool m_invalid = false;
    std::array<std::deque<std::pair<std::uint64_t, float>>, 2> m_minimum;
};
