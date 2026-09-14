// SPDX-License-Identifier: Apache-2.0
#pragma once
namespace nsLunaPLC { class cLuna; }
/** Setup-only target adapter. SMP owns a fixed worker and buffers, never runs
 * flash operations in a PLC callback/ISR. Shutdown has no deadline. SAFE has
 * an inactivity deadline, then reset. No update writes outside slot 1. */
bool setupFirmwareUpdate(nsLunaPLC::cLuna& luna) noexcept;
