// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace nsThermocouple {
inline constexpr double baseline = 274.0;
inline constexpr double gain = 30.0;
inline double temperature(double signal, double board, double zero) noexcept
{
    const double u = (signal - zero) / gain;
    return board + u * (19.542 - 0.1652 * u);
}

/** One or ten consecutive seconds. Uncalibrated voltage/board means and
 * sufficient moments retain the exact fit/noise under any zero offset.
 * A is temperature at the fixed mathematical baseline, B its zero derivative.
 * M2/covariances are centered sums, NOT variances; time is in seconds.
 * Owned and accessed only in Processing. Fixed storage, no allocation. */
struct Record {
    uint32_t end = 0, count = 0;
    double signal = 0, board = 0, a = 0, b = 0;
    double aa = 0, bb = 0, ab = 0, ta = 0, tb = 0;
    void add(uint32_t second, double voltage, double cold) noexcept {
        const double av = temperature(voltage, cold, baseline);
        const double bv = -(19.542 - 0.3304 * (voltage - baseline) / gain) / gain;
        const double da = av - a, db = bv - b;
        const double dt = (count + 1.0) / 2.0;
        ++count; end = second;
        signal += (voltage - signal) / count;
        board += (cold - board) / count;
        a += da / count; b += db / count;
        aa += da * (av - a); bb += db * (bv - b);
        ab += da * (bv - b);
        if (count > 1) { ta += dt * (av - a); tb += dt * (bv - b); }
    }
};
class History {
public:
    std::array<Record, 180> records{};
    Record live{}, accumulator{};
    uint32_t next = 0, last = 0;
    void sample(uint32_t second, double voltage, double cold, bool valid) noexcept {
        if (second == last) return;
        if (second != last + 1 || !valid) accumulator = {};
        last = second; live = {};
        if (!valid || !std::isfinite(voltage) || !std::isfinite(cold)) return;
        live.add(second, voltage, cold);
        accumulator.add(second, voltage, cold);
        if (second % 10 == 0) {
            if (accumulator.count == 10) {
                records[next] = accumulator;
                next = (next + 1) % records.size();
            }
            accumulator = {};
        }
    }
};
}
