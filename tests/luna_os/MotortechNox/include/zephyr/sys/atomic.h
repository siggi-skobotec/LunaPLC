// SPDX-License-Identifier: Apache-2.0
#pragma once
using atomic_t = int;
inline int atomic_get(const atomic_t* p) { return *p; }
inline void atomic_set(atomic_t* p, int value) { *p = value; }
inline void atomic_inc(atomic_t* p) { ++*p; }
inline void atomic_clear(atomic_t* p) { *p = 0; }
inline bool atomic_cas(atomic_t* p, int old, int value) {
    if (*p != old) { return false; } *p = value; return true;
}
