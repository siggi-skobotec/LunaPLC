/* Luna-PLC 0.1.3; Iteration: 1; Created: 2026-09-14
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#include "luna_os/core/cHfTick.hpp"
#include <cassert>
using nsLunaPLC::cHfTick;
int main() {
    for (unsigned hz : {1000U, 10000U, 25000U}) {
        cHfTick tick;
        assert(tick.configure(hz));
        unsigned ms = 0;
        for (unsigned i = 1; i <= hz; ++i) {
            const bool advance = tick.advance();
            assert(advance == (i % (hz / 1000) == 0));
            ms += advance;
        }
        assert(ms == 1000);
    }
    cHfTick tick;
    unsigned actions = 0;
    cHfTick::Action action{[](void* p) noexcept { ++*static_cast<unsigned*>(p); }, &actions, 3};
    assert(tick.configure(25000, &action, 1));
    assert(!tick.configure(999));
    assert(!tick.configure(1250));
    assert(!tick.configure(10000, nullptr, 1));
    assert(!tick.configure(10000, &action, cHfTick::capacity + 1));
    // No action execution during disabled intervals; no catch-up afterwards.
    for (unsigned i = 0; i < 100; ++i) { tick.advance(); }
    assert(actions == 0);
    tick.runActions(); tick.runActions(); assert(actions == 0);
    tick.runActions(); assert(actions == 1);
    action.every_ticks = 0;
    assert(!tick.configure(10000, &action, 1));
    tick.runActions(); tick.runActions(); tick.runActions();
    assert(actions == 2); // Failed setup preserves the existing valid descriptor.
}
