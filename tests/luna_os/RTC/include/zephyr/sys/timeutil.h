// SPDX-License-Identifier: Apache-2.0
// Host declarations for compiling the unmodified workspace Zephyr timeutil.c.
#pragma once
#include <stdint.h>
#include <time.h>
#include <stdbool.h>
#define TIME_UTILS_BASE_YEAR 1900
#define SYS_TIME_T_MAX INT64_MAX
#define SYS_TIME_T_MIN INT64_MIN
struct timeutil_sync_config {uint32_t ref_Hz,local_Hz;};
struct timeutil_sync_instant {uint64_t ref,local;};
struct timeutil_sync_state {const struct timeutil_sync_config* cfg;struct timeutil_sync_instant base,latest;float skew;};
static inline bool timespec_is_valid(const struct timespec* ts){return ts->tv_nsec>=0 && ts->tv_nsec<1000000000;}
#ifdef __cplusplus
extern "C" {
#endif
int64_t timeutil_timegm64(const struct tm*);
#ifdef __cplusplus
}
#endif
