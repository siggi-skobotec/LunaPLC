# N947 multicore and shared-memory bring-up

Implementation: 2026-09-17.

Design revision 2026-09-21: [Multicore](../multicore.md) and
[User-Memory](../user-memory.md) are now authoritative. The new requirement to
place all PLC objects in User-Memory is migration work, not part of the tests
recorded here. Earlier references below to local/shared allocation selection
are superseded by that rule.

Implementation scope: Scope: the first executable work package from
[the multicore work order](shared-memory-work-order.md). The production Marker,
DeSAB LAN transport and USB stability investigation remain separate work.

## Runtime and ownership

- Application identities are `plc / 0 / mainCore` and
  `network / 1 / auxiliaryCore`. Physical CPU selection is in the N947 adapter.
- Both images run `cLuna` and the existing Main/FastRun scheduler. The main
  hardware ISR advances the single 64-bit time and signals the peer's MAILBOX
  interrupt. The peer only acknowledges the IRQ and wakes its local semaphore.
  Normal system messages do not generate interrupts. FATAL additionally wakes
  the peer so stopping the main timer cannot hide the fatal latch.
- Clock snapshots use a bounded sequence check and a locally serialized cached
  coherent value. Neither scheduler backlog nor mailbox coalescing reconstructs
  elapsed time. Existing 50-tick local overrun rules remain in force.
- Registration checks logical numbers, exactly one main, exact signed image
  cohort and shared ABI. Setup must complete before publication is sealed.
  N947 expects two participants. General dynamic core discovery is not provided.
- Main supervises completed auxiliary Main work, with a 100-ms progress deadline.
  A 6-second hardware watchdog covers a stalled main. FATAL stops normal work,
  attempts bounded diagnosis and restarts the MCU after the configured 3-second
  cooldown; the watchdog remains the fallback. There is no auxiliary-only reset.
- Startup agreement is bounded at 30 seconds. The inherited boot watchdog is
  60 seconds; the runtime watchdog is installed during main board setup. A
  missing peer can therefore trigger watchdog recovery before the setup limit.

## Storage and synchronization

`driver/mcu/shared/cSharedMemory.*` contains portable policy;
`cSharedMemoryPlatform.cpp` contains N947 RAM, hardware mutex, mailbox and cohort
access. `cMemArena::allocate()` supplies checked alignment and capacity handling.

The first **32 KiB of RAMX** are reserved as NOLOAD in both linkers, using the
secure alias `0x14000000` (physical alias `0x04000000`). It is one physical region,
not two independent allocations. The rest of RAMX is outside this reservation.
The object contains:

| Storage | Bound |
|---|---:|
| Logical core records | 4 |
| System messages, globally | 10 × 16 bytes |
| Shared path/type/owner/reader descriptors | 24 |
| Update records plus occupancy words | 5 × (36 + 4) = 200 bytes |
| Delegated/managed payload arena | 16 KiB |

Only setup reserves entries. Runtime copy operations attempt the cross-core
hardware mutex once, with local interrupts masked; they return `busy` instead
of spinning. Callers must retain/retry work. Priority receive preserves FIFO
within equal priorities. Queue occupancy, high-water and rejection counts are
available in the debugger and UART shell. FATAL uses a separate per-core latch,
so queue saturation or a stuck queue lock cannot suppress it.

A managed entry has one writer and permitted readers. Copies are compared before
incrementing its generation. This byte comparison is for the fixed bring-up
fixtures, not a specification for future arbitrary C++ Marker values/padding.
Delegated driver storage is returned only during setup; its driver owns field
synchronization thereafter. This is API ownership, not MPU isolation.

The `cMarker` in `core/cMarker.hpp` is explicitly a nonfunctional 24-byte size
fixture. The auxiliary requests byte value 42 in Output; the main applies it in
next Input. The requester confirms the value, counts attempts and retains its
original 1-second deadline. Expiry removes old wishes from tick 3 onwards under
the same nonblocking lock; epoch checks reject stale work even after missed
frames. Phase/epoch calculation uses the full 64-bit clock across low-word wrap.

Warm-reset diagnostics retain only a best-effort boot count, previous fatal
code/core/time and current hardware reset flags. They are not EEPROM logs or
power-fail-safe storage; reset during a clock write yields no previous timestamp.

## Namespace and device example

Shared descriptors carry paths, numeric schema IDs, owner/readers and arena
offsets. Executable C++ objects and Zephyr pointers stay in their own image.
The N947 example binds a typed local `cSharedDevice` at `/dev/ethernet/0` on each
core, backed by the same authoritative report/control reservations.

The current fixture explicitly binds these shared endpoints during board setup.
**TODO:** automatic migration of the entire generic `cLunaNamespace` tree,
remote representatives for other device classes, and local/MCU Marker allocation
selection. Existing single-core firmware retains its ordinary namespace/heap
and timer behavior. The portable manager can use caller-provided storage;
the target shared singleton is currently enabled only for the N947 pair.
No raw foreign object pointers or guessed Marker IDs are used as a substitute.

Ethernet, DHCP, DNS and sockets stay on `network`. A low-priority worker samples
reports and runs potentially blocking Zephyr management calls outside Luna's
cyclic callbacks. `plc` obtains copies and emits bounded management commands.

| Field | Meaning |
|---|---|
| Report `state` bit 0 / 1 / 2 | Administrative UP / carrier present / IPv4 address present |
| IPv4, mask, gateway, DNS | Network byte order; two DNS slots |
| `dhcp` | Zephyr DHCP state; setup value selects DHCP vs supplied static settings |
| `updatedMs` | Low word of the common clock |
| `trafficLayer` | 1: Zephyr interface bytes/IPv4 packets; 2: MAC counters if exposed |
| Command 0 / 1 / 2 / 3 / 255 | IDLE / disable / enable / renew DHCP / BUSY |
| ACK 0 / 1 / 2 / 3 | NONE / SUCCESS / FAILED / ILLEGAL |

The installed ENET-QOS driver has no MAC-statistics provider, so this target
reports the labeled interface/IP counters. These are sampled diagnostics,
not an atomic history of every packet. SUCCESS means command acceptance, not
DHCP completion. The command record retains the requested command for SPS
context; ILLEGAL does not force a driver-local FATAL. The diagnostic SPS accepts
ILLEGAL deliberately during the unsupported-command test.

Setup uses the report storage for initial configuration, then releases ownership
to the network side. General static-address/DNS configuration and multiple
adapter bring-up remain unqualified; the current board qualifies one DHCP LAN.
Ethernet buffers remain the prior Zephyr pools. Pool tuning, web HMI, remote
sockets and DeSAB packet bridging are not part of this change.

## Hardware integration corrections

1. CPU1 is configured by the bootstrap core as a secure bus master. The board
   now defines `CPU1_IS_SECURE_MASTER` for its SDK compilation, matching the
   secure peripheral aliases in the DTS. With assertions enabled, mismatched
   SDK instance tables previously failed during LP_FLEXCOMM initialization.
2. Shortening the inherited WWDT window requires a synchronized transition.
   The HAL opens the window, updates/reloads TC and waits boundedly for the
   independent watchdog clock before Zephyr installs its final window. Directly
   installing a shorter window while TV still contains the old boot count caused
   immediate resets. This setup-only transition leaves supervision enabled.
3. A PRE_KERNEL initialization restores the actual `SystemCoreClock` after
   initialized-data copying; otherwise it overwrites the early clock-hook value
   with the SDK default. N947 FATAL cooldown uses `SystemCoreClock` for DWT deadlines, rather than
   assuming the Zephyr OS timer has the CPU frequency.
4. Flashing modified images also requires the factory image's cleared transaction
   journal/trailers. Use the project full-build export, not a bare merged HEX.

## Repeatable verification

Host tests:

```sh
cmake -S tests/luna_os/SharedMemory -B /tmp/luna-shared-tests
cmake --build /tmp/luna-shared-tests
ctest --test-dir /tmp/luna-shared-tests --output-on-failure
```

UART hardware checks (authorized bench only; the normal test changes LAN state):

```sh
../.venv/bin/python tests/hardware/n947_multicore.py --port /dev/ttyUSB0
../.venv/bin/python tests/hardware/n947_multicore.py --port /dev/ttyUSB0 --fault fatal
../.venv/bin/python tests/hardware/n947_multicore.py --port /dev/ttyUSB0 --fault mainfatal
../.venv/bin/python tests/hardware/n947_multicore.py --port /dev/ttyUSB0 --fault stall
../.venv/bin/python tests/hardware/n947_multicore.py --port /dev/ttyUSB0 --fault mainstall
```

Shell: `multicore`, `multicore send`, `multicore report`,
`multicore command <number>`, `phycheck`, `net iface`, `net ping <address>`.
Fault commands are deliberately present in this development target only.
The report-request/reply mechanism and message IDs 1–7 are test fixtures, not
DeSAB or production system-message wire definitions. Pending replies survive
short mutex contention and are retried from Output.

## Qualification results — 2026-09-17

The complete N947 firmware set (MCUboot and both signed core images) was built
and flashed through MCU-Link. UART tests used the CP2102 at 115200 baud, with
no debugger holding either core. The LAN cable was connected to the user's
TP-Link DHCP router; Internet access was not needed.

| Verification | Observed result |
|---|---|
| Shared-memory host tests | Passed, including ownership, contention, queue bounds, clock rollover, request expiry, duplicate registration/version and 100-ms supervision |
| Address/undefined-behavior sanitizers | Passed; leak detection disabled in this environment |
| Existing HF tick and namespace host tests | Passed |
| MCXA156 single-core regression build | Passed |
| Both Luna schedulers | Both report ready, advancing Main progress, one shared clock |
| Dummy request | Value 42 observed, one attempt in the normal bring-up |
| System messages and owner report | Round-trip reply and main-core Ethernet report confirmed |
| Device commands | Unsupported command returns ILLEGAL; disable, enable and renew accepted; DHCP recovers |
| PHY management | LAN8720 ID `0007:c0f1`, zero failures in 100 reads |
| LAN addressing | IPv4 `192.168.0.122`, gateway and DNS `192.168.0.1` |
| MCU to router ping | Three replies, each reported as 0 ms by the shell |
| FATAL from auxiliary / main | Complete system recovers in about 5.21 s each, retained source core and local-FATAL code |
| Auxiliary Main stalled | Global `subCoreNotWorking`, complete recovery in about 5.21 s |
| Main stalled | Hardware watchdog reset flag `0x10`, complete recovery in about 8.22 s |
| Normal test after all fault injections | Passed again |

Recovery times include the configured cooldown/watchdog, bootloader and PHY
startup. They are bench observations, not new timing guarantees. The host test
checks the supervision boundary at 99/100 ms. A ping from the tool host was
filtered by its network environment and does not qualify host-to-board access;
use the MCU's UART `net ping` command to test the directly attached router.

Linker allocation for the qualified build:

| Image | Flash used | Ordinary RAM used / available |
|---|---:|---:|
| MCUboot | 50,092 bytes | 30,256 / 262,144 bytes |
| `plc` | 138,332 bytes | 69,760 / 262,144 bytes |
| `network` | 253,228 bytes | 84,296 / 131,072 bytes |

The shared object occupies 19,304 bytes inside the single 32-KiB RAMX
reservation. Its payload arena currently uses 104 of 16,384 bytes. The two
images' RAMX entries refer to the same storage and must not be added together.
Linker figures include reserved stacks/heaps; they are not stack high-water
measurements.

The final build has no C++ compiler warnings from the new shared implementation.
Two configuration warnings remain: MCUboot's inherited UART interrupt setting
has unmet dependencies, and the auxiliary image's counter log-level choice is
inactive. Both images build and the UART/timer paths above were exercised.

Build, UART and fault-injection logs plus matching firmware/symbols are retained
locally under `<workspace>/temp/n947-multicore/release-2026-09-17/`.
USB diagnostics, long-duration endurance, production Marker behavior and the
TODOs above are not qualified by these tests.
