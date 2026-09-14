// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cmath>
#include <cstdint>
namespace nsThermocouple {
// Processing-owned: ten new, consecutive one-second ADC means, never history.
struct LaboratoryZero {
    static constexpr uint32_t target = 10;
    uint32_t request = 0, host = 0, result = 0, count = 0, last = 0;
    double mean = 0;
    bool active() const { return result == 1; }
    void abort() { if (active()) result = 3; }
    void start(uint32_t id, uint32_t owner, uint32_t second) {
        request = id; host = owner; last = second; count = 0; mean = 0; result = 1;
    }
    bool sample(uint32_t second, float voltage) {
        if (!active() || second == last) return false;
        if (second != last + 1 || !std::isfinite(voltage) || voltage < 0 || voltage > 2000) {
            abort(); return false;
        }
        last = second; ++count; mean += (voltage - mean) / count;
        return count == target;
    }
};
}
