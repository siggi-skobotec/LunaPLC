// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>
#define K_NO_WAIT 0
#define K_THREAD_STACK_DEFINE(name, size) char name[size]
#define K_THREAD_STACK_SIZEOF(name) sizeof(name)
struct k_work { void (*handler)(k_work*); };
struct k_work_q {};
inline std::deque<k_work*> jobs;
inline void k_work_init(k_work* w, void (*fn)(k_work*)) { w->handler = fn; }
inline void k_work_queue_start(k_work_q*, char*, unsigned, int, void*) {}
inline int k_work_submit_to_queue(k_work_q*, k_work* w) { jobs.push_back(w); return 1; }
inline void run_jobs() { while (!jobs.empty()) { auto* w=jobs.front(); jobs.pop_front(); w->handler(w); } }
inline uint32_t k_cycle_get_32() { static uint32_t t=0; return ++t; }
inline uint32_t k_cyc_to_us_floor32(uint32_t v) { return v; }
struct k_msgq { unsigned size=0, capacity=0; std::deque<std::vector<char>> data; };
inline void k_msgq_init(k_msgq* q, char*, unsigned size, unsigned cap) { q->size=size; q->capacity=cap; }
inline int k_msgq_put(k_msgq* q, const void* p, int) {
    if(q->data.size() == q->capacity) return -1;
    const auto* b=static_cast<const char*>(p); q->data.emplace_back(b,b+q->size); return 0;
}
inline int k_msgq_get(k_msgq* q, void* p, int) {
    if(q->data.empty()) return -1;
    std::memcpy(p,q->data.front().data(),q->size); q->data.pop_front(); return 0;
}
