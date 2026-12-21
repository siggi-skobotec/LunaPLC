/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>
namespace nsLunaPLC { class cLuna; }
namespace luna::update {
/** Setup-only MCUboot component-set service. One fixed SMP worker owns uploads;
 * no flash operations run in ISR/cyclic callbacks. The maintenance owner reports
 * joint health from its cyclic checks, and provides a SAFE-only callback that
 * parks other flash-executing cores before any erase/write. Null means no peers.
 * Session must be a fresh nonzero boot nonce. Setup failure is fatal to setup.
 * A trial deadline is mandatory, measured from service setup (milliseconds).
 * The hardware watchdog must independently cover setup/worker/bootloader hangs.
 */
bool setup(nsLunaPLC::cLuna&, uint32_t session, uint32_t trial_deadline_ms,
           bool (*quiesce)() noexcept = nullptr) noexcept;
/** Bounded atomic publication by the maintenance owner, not a boot confirmation.
 * True means all required components passed their startup/liveness criteria.
 * The service alone commits the common decision after reaching SAFE. */
void reportHealthy(bool healthy) noexcept;
/** Setup owner only, after successful setup(): immutable for this boot.
 * Allows the board to retain boot-watchdog coverage for an unconfirmed trial. */
bool trialPending() noexcept;
}
