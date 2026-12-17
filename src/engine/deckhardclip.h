#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "util/types.h"

namespace mixxx {
class DeckHardClip {
  public:
    static constexpr int kOversample = 4;
    static constexpr int kTaps = 65;
    static constexpr int kHistory = 17;
    static constexpr int kMaxChannels = 8;
    static constexpr int kDelayFrames = 16;

    DeckHardClip() {
        constexpr double pi = 3.14159265358979323846;
        double sum = 0;
        for (int i = 0; i < kTaps; ++i) {
            const double x = (i - 32) / 4.0;
            const double sinc = std::abs(x) < 1e-12 ? 1 : std::sin(pi * x) / (pi * x);
            const double window = 0.42 - 0.5 * std::cos(2 * pi * i / 64) +
                    0.08 * std::cos(4 * pi * i / 64);
            m_down[i] = sinc * window;
            sum += m_down[i];
        }
        for (int i = 0; i < kTaps; ++i) m_down[i] /= sum;
        for (int phase = 0; phase < kOversample; ++phase) {
            double phaseSum = 0;
            for (int tap = phase; tap < kTaps; tap += kOversample) phaseSum += m_down[tap];
            for (int tap = phase; tap < kTaps; tap += kOversample) m_up[tap] = m_down[tap] / phaseSum;
        }
    }

    void process(CSAMPLE* samples, std::size_t frames, int channels, CSAMPLE* mix = nullptr) {
        if (channels < 2 || channels > kMaxChannels || channels % 2) return;
        if (channels != m_channels) {
            m_input = {};
            m_output = {};
            m_inputPos = m_outputPos = 0;
            m_channels = channels;
        }
        for (std::size_t frame = 0; frame < frames; ++frame) {
            for (int ch = 0; ch < channels; ++ch) {
                m_input[ch][m_inputPos] = samples[frame * channels + ch];
            }
            for (int phase = 0; phase < kOversample; ++phase) {
                std::array<double, kMaxChannels> values{};
                for (int ch = 0; ch < channels; ++ch) {
                    for (int tap = phase; tap < kTaps; tap += kOversample) {
                        const int delay = tap / kOversample;
                        values[ch] += m_up[tap] * m_input[ch][(m_inputPos + kHistory - delay) % kHistory];
                    }
                }
                for (int side = 0; side < 2; ++side) {
                    double total = 0;
                    for (int ch = side; ch < channels; ch += 2) total += values[ch];
                    const double factor = std::abs(total) > 1 ? 1 / std::abs(total) : 1;
                    for (int ch = side; ch < channels; ch += 2) m_output[ch][m_outputPos] = values[ch] * factor;
                }
                if (phase == 0) {
                    for (int ch = 0; ch < channels; ++ch) {
                        double result = 0;
                        for (int tap = 0; tap < kTaps; ++tap) {
                            result += m_down[tap] * m_output[ch][(m_outputPos + kTaps - tap) % kTaps];
                        }
                        samples[frame * channels + ch] = static_cast<CSAMPLE>(result);
                    }
                }
                m_outputPos = (m_outputPos + 1) % kTaps;
            }
            if (mix) {
                mix[2 * frame] = mix[2 * frame + 1] = 0;
                for (int ch = 0; ch < channels; ++ch) mix[2 * frame + ch % 2] += samples[frame * channels + ch];
            }
            m_inputPos = (m_inputPos + 1) % kHistory;
        }
    }
  private:
    std::array<double, kTaps> m_up{}, m_down{};
    std::array<std::array<double, kHistory>, kMaxChannels> m_input{};
    std::array<std::array<double, kTaps>, kMaxChannels> m_output{};
    int m_inputPos = 0, m_outputPos = 0, m_channels = 0;
};
} // namespace mixxx
