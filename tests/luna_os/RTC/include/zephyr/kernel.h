// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#define CONTAINER_OF(ptr, type, member) reinterpret_cast<type*>(reinterpret_cast<char*>(ptr)-offsetof(type,member))
struct k_work { void (*handler)(k_work*); };
inline void k_work_init(k_work* w, void (*handler)(k_work*)) { w->handler=handler; }
inline int k_work_submit(k_work* w) { w->handler(w); return 1; }
inline int64_t test_uptime;
inline int64_t k_uptime_get() { return test_uptime; }
