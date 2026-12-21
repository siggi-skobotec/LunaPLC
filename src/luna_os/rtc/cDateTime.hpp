// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "ecTimeZone.hpp"
#include <cstdint>
namespace nsLunaPLC::nsRTC {
enum class ecResult : uint8_t { ok, busy, unsupported, invalid, timeout, io_error,
    out_of_range, invalid_date, invalid_zone, nonexistent_local_time, ambiguous_local_time };
enum class ecFold : uint8_t { reject, earlier, later };
/** Binary values, never BCD. Monday=1 ... Sunday=7. Year cannot fit in a byte.
 * UTC seconds are POSIX seconds (no separately representable leap second).
 * UTC: 1970..9999; regional rules: UTC instants in 2000..2099. */
struct cDateTime {
    uint16_t year=0;
    uint8_t month=0, day=0, hour=0, minute=0, second=0, weekday=0;
    int32_t utc_offset=0;
    bool daylight_saving=false;
};
constexpr int64_t maximum_timestamp = 253402300799LL;
/** Bounded, allocation-free, thread-mode conversion. No global TZ mutation.
 * Output is changed only on success; invalid inputs are never normalized. */
ecResult toTimestamp(const cDateTime&, ecTimeZone, int64_t&, ecFold=ecFold::reject) noexcept;
ecResult fromTimestamp(int64_t, ecTimeZone, cDateTime&) noexcept;
const char* zoneName(ecTimeZone) noexcept;
}
