// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace nsLunaPLC {
/** Nonfunctional size fixture for the first shared-memory bring-up.
 * TODO: define process types, MIDs, persistence and service interfaces in the
 * separate Marker design session. These bytes are not a production Marker ABI.
 */
struct cMarker final {
    alignas(8) uint8_t reserved[24]{};
};
}
