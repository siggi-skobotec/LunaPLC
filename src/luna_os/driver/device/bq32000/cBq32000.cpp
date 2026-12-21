// SPDX-License-Identifier: Apache-2.0
#include "cBq32000.hpp"

#include <array>
#include <cerrno>

namespace nsLunaPLC::nsRTC {
namespace {
constexpr uint8_t stopped = 0x80;
constexpr uint8_t oscillator_fail = 0x80;
constexpr uint8_t century_enable = 0x80;
constexpr uint8_t next_century = 0x40;
constexpr uint16_t first_year = 2000;

uint8_t fromBcd(uint8_t value) noexcept
{
    const uint8_t units = value & 0x0F;
    const uint8_t tens = value >> 4;
    return units < 10 && tens < 10 ? tens * 10 + units : UINT8_MAX;
}

uint8_t toBcd(uint8_t value) noexcept { return (value / 10) * 16 + value % 10; }

ecResult transferResult(int result) noexcept
{
    return result == 0 ? ecResult::ok : result == -ETIMEDOUT ? ecResult::timeout : ecResult::io_error;
}
}

ecResult cBq32000::book() noexcept
{
    if (trim_.enabled && (trim_.steps < -31 || trim_.steps > 31)) return ecResult::out_of_range;
    if (!i2c_is_ready_dt(&bus_)) return ecResult::io_error;
    read_job_.owner = write_job_.owner = this;
    k_work_init(&read_job_.work, readWork);
    k_work_init(&write_job_.work, writeWork);
    // TI requires more than one second after leaving battery backup.
    ready_after_ms_ = k_uptime_get() + 1100;
    return ecResult::ok;
}

ecResult cBq32000::submit(sJob& job) noexcept
{
    job.state.store(ecJobState::running, std::memory_order_relaxed);
    if (k_work_submit(&job.work) >= 0) return ecResult::busy;
    job.state.store(ecJobState::idle, std::memory_order_relaxed);
    return ecResult::io_error;
}

ecResult cBq32000::read(uint64_t now_ms, sTimeSample& sample) noexcept
{
    if (k_uptime_get() < ready_after_ms_ || write_job_.state.load() == ecJobState::running)
        return ecResult::busy;
    switch (read_job_.state.load(std::memory_order_acquire)) {
    case ecJobState::idle: return submit(read_job_);
    case ecJobState::running: return ecResult::busy;
    case ecJobState::complete:
        sample = read_sample_;
        report_ = worker_report_;
        sample.captured_ms = now_ms;
        read_job_.state.store(ecJobState::idle, std::memory_order_relaxed);
        return read_job_.result;
    }
    return ecResult::invalid;
}

ecResult cBq32000::write(int64_t timestamp) noexcept
{
    if (k_uptime_get() < ready_after_ms_) return ecResult::busy;
    switch (write_job_.state.load(std::memory_order_acquire)) {
    case ecJobState::running: return ecResult::busy;
    case ecJobState::complete:
        if (timestamp == write_timestamp_) {
            write_job_.state.store(ecJobState::idle, std::memory_order_relaxed);
            return write_job_.result;
        }
        break;
    case ecJobState::idle: break;
    }
    // Discard any old in-flight read before writing a new calendar.
    if (read_job_.state.load(std::memory_order_acquire) == ecJobState::running)
        return ecResult::busy;
    read_job_.state.store(ecJobState::idle, std::memory_order_relaxed);
    write_timestamp_ = timestamp;
    return submit(write_job_);
}

void cBq32000::readWork(k_work* work) noexcept
{
    auto& job = *CONTAINER_OF(work, sJob, work);
    job.owner->read_sample_ = {};
    job.result = job.owner->readCalendar(job.owner->read_sample_);
    if (job.result == ecResult::ok) {
        auto& report = job.owner->worker_report_;
        report = {};
        report.result = job.owner->applyCalibration(report);
    }
    job.state.store(ecJobState::complete, std::memory_order_release);
}

ecResult cBq32000::applyCalibration(CalibrationReport& report) const noexcept
{
    if (!trim_.enabled) return ecResult::unsupported;
    // TI SLUS900F, 7.2.8. Preserve IRQ output and frequency test (OUT, FT).
    // The calendar, special function keys and charger registers are separate.
    constexpr uint8_t cal_cfg1 = 0x07;
    const uint8_t bits = trim_.steps > 0 ? 0x20 | trim_.steps : -trim_.steps;
    auto result = transferResult(i2c_reg_read_byte_dt(&bus_, cal_cfg1, &report.before));
    if (result != ecResult::ok) return result;
    const uint8_t desired = (report.before & 0xC0) | bits;
    report.after = report.before;
    if (desired == report.before) return ecResult::ok;
    result = transferResult(i2c_reg_write_byte_dt(&bus_, cal_cfg1, desired));
    if (result != ecResult::ok) return result;
    result = transferResult(i2c_reg_read_byte_dt(&bus_, cal_cfg1, &report.after));
    if (result != ecResult::ok) return result;
    return report.after == desired ? ecResult::ok : ecResult::io_error;
}

void cBq32000::writeWork(k_work* work) noexcept
{
    auto& job = *CONTAINER_OF(work, sJob, work);
    job.result = job.owner->writeCalendar(job.owner->write_timestamp_);
    job.state.store(ecJobState::complete, std::memory_order_release);
}

ecResult cBq32000::readCalendar(sTimeSample& sample) const noexcept
{
    std::array<uint8_t, 7> data{};
    const auto result = transferResult(i2c_burst_read_dt(&bus_, 0, data.data(), data.size()));
    if (result != ecResult::ok) return result;

    sample.oscillator_failed = (data[0] & stopped) || (data[1] & oscillator_fail);
    uint8_t second = 0;
    const auto reread = transferResult(i2c_reg_read_byte_dt(&bus_, 0, &second));
    if (reread != ecResult::ok) return reread;
    if (second != data[0]) return ecResult::busy;
    const auto year = fromBcd(data[6]);
    if (year == UINT8_MAX) return ecResult::invalid_date;
    if ((data[2] & (century_enable | next_century)) == (century_enable | next_century))
        return ecResult::out_of_range;

    const cDateTime date{static_cast<uint16_t>(first_year + year), fromBcd(data[5] & 0x1F),
        fromBcd(data[4] & 0x3F), fromBcd(data[2] & 0x3F), fromBcd(data[1] & 0x7F),
        fromBcd(data[0] & 0x7F)};
    return toTimestamp(date, ecTimeZone::UTC, sample.timestamp);
}

ecResult cBq32000::writeCalendar(int64_t timestamp) const noexcept
{
    cDateTime date{};
    auto result = fromTimestamp(timestamp, ecTimeZone::UTC, date);
    if (result != ecResult::ok) return result;
    if (date.year < first_year || date.year >= first_year + 100) return ecResult::out_of_range;

    // Register zero followed by the seven calendar bytes, with STOP and OF clear.
    const std::array<uint8_t, 8> data{0, toBcd(date.second), toBcd(date.minute),
        static_cast<uint8_t>(century_enable | toBcd(date.hour)),
        static_cast<uint8_t>(date.weekday % 7 + 1), toBcd(date.day), toBcd(date.month),
        toBcd(date.year - first_year)};
    result = transferResult(i2c_write_dt(&bus_, data.data(), data.size()));
    if (result != ecResult::ok) return result;
    sTimeSample verification{};
    result = readCalendar(verification);
    if (result == ecResult::busy) result = readCalendar(verification);
    if (result == ecResult::busy) return ecResult::io_error;
    if (result != ecResult::ok) return result;
    return !verification.oscillator_failed && verification.timestamp >= timestamp &&
        verification.timestamp <= timestamp + 1 ? ecResult::ok : ecResult::io_error;
}
}
