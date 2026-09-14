// SPDX-License-Identifier: Apache-2.0
#pragma once
/** Setup-only, explicit USB initialization. Never waits for a host or DTR.
 * CDC instances are separate fixed-buffer byte owners; never console backends.
 * Call once after monitor/update consumers have been installed. */
bool setupUSBService() noexcept;
