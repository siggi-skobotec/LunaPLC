// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstddef>
#include "luna_os/core/cMarker.hpp"
namespace nsLunaPLC {
enum class ecCoreType : uint32_t { mainCore = 1, auxiliaryCore = 2 };
enum class ecSharedResult { ok, busy, invalid, full, denied, sealed };
enum class ecCoreFault : uint32_t { none, duplicateNumber, duplicateMain, version,
    missingCore, subCoreNotWorking, restart, updateTimeout, invariant, localFatal };
struct sCoreIdentity { const char* name; uint32_t number; ecCoreType type; };
struct sCoreRecord {
    uint32_t present, number, type, ready, progress, fatal;
    char name[24]; uint8_t cohort[32];
};
struct sSystemMessage {
    uint8_t recipient, sender, priority, reserved;
    uint32_t id; uint8_t payload[8];
};
static_assert(sizeof(sSystemMessage) == 16);
struct sSharedEntry {
    char path[64]; uint32_t type, owner, readers, offset, size, generation;
};
struct sSharedRequest { uint32_t entry, epoch, length; uint8_t bytes[24]; };
struct sDeviceChannel { uint32_t command, acknowledgement, configurationReady, requestedCommand; };
struct sEthernetReport {
    uint32_t schema, state, dhcp, address, netmask, gateway, dns[2];
    uint32_t rxBytes, txBytes, rxPackets, txPackets, errors, updatedMs;
    uint32_t trafficLayer; // 0 unavailable, 1 Zephyr interface/IP, 2 Ethernet MAC
};
/** Shared ABI contains no executable pointers. Access through manager/atomics only.
 * Queue/arena/registry protected by one non-waiting HAL try-lock. The clock and
 * fatal records never take this lock. All storage survives until whole MCU reset.
 */
struct alignas(8) sSharedState {
    uint32_t magic, abi, sealed, expected, used, entryCount;
    uint32_t clockSequence, clockLow, clockHigh, running, maintenance;
    sCoreRecord cores[4];
    sSystemMessage messages[10]; uint32_t messageUsed[10], queued, highWater, rejected;
    sSharedEntry entries[24];
    sSharedRequest requests[5]; // 180 bytes, below the 200-byte request budget
    uint32_t requestUsed[5], expired, retries;
    alignas(8) uint8_t arena[16384];
    // Best-effort warm-reset evidence only; not persistent storage.
    uint32_t bootCount, resetCause, previousFault, previousCore;
    uint64_t previousMs;
};
/** Platform-independent manager. Setup operations are checked and bounded.
 * Lock callbacks mask local IRQs and attempt a cross-core lock once: never spin.
 * Runtime methods may return busy/full; caller owns retry/deadline policy.
 * Ordinary memory operations are thread-mode only. tick/publishFatal are ISR-safe.
 */
class cSharedMemory {
public:
    using TryLock = bool (*)(uint32_t&); using Unlock = void (*)(uint32_t);
    using LocalLock = uint32_t (*)();
    cSharedMemory(sSharedState& state, TryLock lock, Unlock unlock,
        LocalLock localLock = nullptr, Unlock localUnlock = nullptr) noexcept
        : s_(state), lock_(lock), unlock_(unlock), localLock_(localLock), localUnlock_(localUnlock) {}
    void initialize(uint32_t expected) noexcept; // sole bootstrap owner, peers held reset
    ecSharedResult registerCore(sCoreIdentity id, const uint8_t cohort[32]) noexcept;
    ecSharedResult ready() noexcept;
    bool allReady() const noexcept;
    ecSharedResult seal() noexcept;
    bool isMain() const noexcept { return identity_.type == ecCoreType::mainCore; }
    uint32_t number() const noexcept { return identity_.number; }
    bool attached() const noexcept { return slot_ < 4; }
    void tick() noexcept;
    uint64_t time() const noexcept; // bounded retries; last coherent snapshot on contention
    void completed() noexcept;
    void supervise() noexcept;
    void publishFatal(ecCoreFault reason) noexcept;
    uint32_t fatal() const noexcept;
    void maintain() noexcept;
    ecSharedResult send(const sSystemMessage& message) noexcept;
    ecSharedResult receive(sSystemMessage& message) noexcept;
    ecSharedResult reserve(const char* path, uint32_t type, uint32_t owner,
        uint32_t readers, uint32_t bytes, uint32_t& entry) noexcept;
    ecSharedResult find(const char* path, uint32_t type, uint32_t& entry) noexcept;
    ecSharedResult read(uint32_t entry, void* out, uint32_t bytes, uint32_t* generation = nullptr) noexcept;
    ecSharedResult write(uint32_t entry, const void* in, uint32_t bytes) noexcept;
    void* delegate(uint32_t entry) noexcept; // setup only; owner/client manages payload
    ecSharedResult request(uint32_t entry, const void* value, uint32_t bytes) noexcept;
    void applyRequests() noexcept;
    void expireRequests() noexcept;
    sSharedState& state() noexcept { return s_; } // debugger/target administrative view
private:
    sSharedState& s_; TryLock lock_; Unlock unlock_;
    LocalLock localLock_; Unlock localUnlock_;
    sCoreIdentity identity_{"local", 0, ecCoreType::mainCore}; uint32_t slot_=4;
    mutable uint64_t cachedTime_=0;
    uint32_t observed_[4]{}, lastProgress_[4]{}; bool supervised_=false;
    bool allowed(const sSharedEntry& e) const noexcept;
};
namespace shared {
// Target singleton is absent on single-core targets; no regression of local ms.
cSharedMemory* instance() noexcept;
/** Setup-only User-Memory object backing (8-byte maximum alignment). Main owner
 * only on multicore; singlecore uses a fixed 4-KiB local arena. No heap fallback.
 * Existing non-RTC PLC allocations still require the documented migration. */
void* allocateUserStorage(const char* path, uint32_t type, uint32_t bytes) noexcept;
/** Target-configured core numbers, including peers still held in reset. */
uint32_t configuredCoreMask() noexcept;
void sealUserStorage() noexcept;
bool initialize(sCoreIdentity identity) noexcept;
bool awaitReady() noexcept;
void startTick(void (*callback)(void*), void* context) noexcept;
void signalTick() noexcept;
void fatal(uint32_t code) noexcept;
}
}
