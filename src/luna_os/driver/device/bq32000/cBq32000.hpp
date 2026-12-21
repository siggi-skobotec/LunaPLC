// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "luna_os/core/cLunaNamespace/cLunaNamespace.hpp"
#include "luna_os/rtc/vTimeSource.hpp"
#include <atomic>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>

namespace nsLunaPLC::nsRTC {
class cBq32000 final : public vTimeSource
{
public:
    // Absolute CAL setting, -31..31. Positive speeds up, negative slows
    // down. Disabled preserves the chip's existing trim, enabled zero clears it.
    struct Calibration { bool enabled; int steps; };
    struct CalibrationReport {
        ecResult result = ecResult::busy;
        uint8_t before = 0, after = 0;
    };
    explicit cBq32000(i2c_dt_spec bus) noexcept : bus_(bus) {}
    cBq32000(i2c_dt_spec bus, Calibration trim) noexcept : bus_(bus), trim_(trim) {}
    // Owner thread only. Calibration failure does not invalidate a readable calendar.
    CalibrationReport calibration() const noexcept { return report_; }
    sTimeSourceInfo info() const noexcept override { return {"TI BQ32000", "I2C", true, true, false}; }
    ecResult book() noexcept override;
    ecResult read(uint64_t now_ms, sTimeSample& sample) noexcept override;
    ecResult write(int64_t timestamp) noexcept override;

private:
    enum class ecJobState { idle, running, complete };
    struct sJob {
        k_work work{};
        cBq32000* owner = nullptr;
        std::atomic<ecJobState> state{ecJobState::idle};
        ecResult result = ecResult::busy;
    };
    static void readWork(k_work* work) noexcept;
    static void writeWork(k_work* work) noexcept;
    ecResult readCalendar(sTimeSample& sample) const noexcept;
    ecResult writeCalendar(int64_t timestamp) const noexcept;
    ecResult applyCalibration(CalibrationReport& report) const noexcept;
    static ecResult submit(sJob& job) noexcept;

    const i2c_dt_spec bus_;
    const Calibration trim_{false,0};
    CalibrationReport worker_report_{}, report_{};
    sJob read_job_, write_job_;
    sTimeSample read_sample_{};
    int64_t write_timestamp_ = 0;
    int64_t ready_after_ms_ = 0;
};
}

namespace nsLunaPLC {
template<> struct sLunaNamespaceObjectTraits<nsRTC::cBq32000> {
    static constexpr bool supported = true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept {
        static const sLunaNamespaceObjectTypeInfo info{"hardware-rtc", nullptr};
        return info;
    }
};
}
