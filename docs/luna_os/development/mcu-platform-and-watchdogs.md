# MCU platform and supervised recovery

Release update: the required files and UART ownership fix are incorporated in
the [2026-09-06 r4 installer](l260009-installer-2026-09-06.md). Statements below
about the earlier image lacking them describe the initial deployment stage.

Status: initial implementation, 2026-09-06. Source/build tests are not hardware
qualification. Do not deploy the supervised M4 ELF without its Linux supervisor.

Read-only check on Module 1 (`verdin-imx8mm-08596577`) on 2026-09-06 confirmed
`imx2+ watchdog`, state active, effective timeout 30 s, PID1
`RuntimeWatchdogUSec=30s`, `RebootWatchdogUSec=1min`. No extra hardware feeder
is needed there. The running firmware was still the 2026-09-05 ELF; this check
did not install new firmware, modify watchdog configuration or exercise resets.

Verification: M4 and E31B firmware builds succeeded; native supervisor compiled
for host and Linux AArch64 with warnings treated as errors; host policy tests
cover startup, Main/worker stalls, fatal, retry escalation, clean re-arm, counter
wrap and unknown ABI. Python monitor/API and ELF-manifest tests passed.
`systemd-analyze verify` on the development host reported the expected missing
deployment executable; full installed-unit validation remains part of deployment.

## Ownership and virtual API

### MCXA156 thermocouple, revisions 8–9

`cMcxa156` specializes `cZephyrMcu` in `driver/mcu/cLunaMcu.cpp`. It uses the
SoC DeviceTree `uuid` region (16 factory bytes in increasing address order),
`SystemCoreClock`, and the chosen SRAM/flash region sizes. All-zero/all-FF UIDs
are unavailable, never a fabricated serial. The Core monitor caches the UID
during setup; runtime publication does not reread factory memory. CPU load
continues to come from the scheduler. `heapSnapshot()` reports the libc heap,
with runtime heap statistics enabled; it must not be presented as total RAM.

L260007 now enables `wwdt0`, alias `watchdog0`, and calls the existing platform
watchdog adapter before peripheral setup. Timeout is 6000 ms, feeding occurs
only on completed Main cycles, and target-local automatic FATAL recovery is
enabled with a 3000-ms cooldown. Watchdog installation failure itself enters
central FATAL. No service-specific halt or watchdog feeder is added. Boot ROM
and MCUboot execute before this watchdog is installed and are outside this
application guarantee. Debugger pause is not implemented by the current
Zephyr MCUX WWDT driver despite the generic setup option. Real timeout, reset,
UID reads and EEPROM calibration recovery after reset require hardware tests.

Core MCU snapshot schema 2 extends schema 1's fixed fields/name with a byte UID
length (0..16), that many UID bytes, three LE uint32 values (CPU Hz, configured
SRAM bytes, configured flash bytes), and a byte core count. The name remains
length-delimited. MCXA156 emits schema 2; other current targets retain schema 1.
The updated bridge accepts both. Old bridges cannot decode the new inventory
and need updating with revision 8. Common CPU/heap heartbeats are unchanged.

Revision 9 restores the explicit application entrypoint, uses the CPU clock
for DWT-based FATAL deadlines, and selects Zephyr idle accounting for CPU load
on this target. The measured UART/MCU inventory and debugger-independent
FATAL/watchdog recovery results are documented in the
[thermocouple qualification notes](../monitor/l260007-thermocouple.md#hardware-qualification-2026-09-06).

`driver/mcu/vLunaMcu.hpp` is the generic LunaOS API. A statically allocated,
compile-time-selected implementation owns the MCU/OS-specific substructure.
`cLuna::mcu()` returns a borrowed system-lifetime reference. No runtime discovery,
allocation or virtual dispatch in the timer ISR is introduced. Selection uses
Zephyr `CONFIG_SOC_*`; existing NXP/Devicetree definitions remain authoritative.
The new watchdog API takes a timeout, not a Zephyr device pointer. The platform
selects its owned `watchdog0` alias internally. The previous local
`cLuna::configureWatchdog(device, timeout)` call becomes
`cLuna::configureWatchdog(timeout)`; the E31B caller is migrated with it.

The initial implementation covers watchdog setup/feed/status, completed Main
cycles, communication-worker progress, bounded fatal publication, MCU name and
the existing libc heap statistic. MCX images use the Zephyr hardware-watchdog
adapter. The i.MX8MM M4 specialization deliberately refuses local watchdog
booking: Linux owns the SoC watchdog. It reports `host_supervised`, not an
invented assertion that the external supervisor is armed.

Hardware watchdog feed now occurs after a successfully completed Main cycle,
at most once per 100 ms, not merely on scheduler wakeup. Configure errors must
fail setup; feed errors enter central FATAL. Fatal never feeds the watchdog.
Existing E31B setup retains its 6 s watchdog and 3 s fatal cooldown. Platform
reset scope is not interchangeable: local `WDT_FLAG_RESET_SOC` is not a verified
M4-only reset operation on Verdin.

## Accepted follow-on design (not speculative implementation)


Revision 2026-09-17: `cLuna` registers a logical core name, number and type
(mainCore/auxiliaryCore) in a bounded debugger-readable shared list. Duplicate
number/main role checks must be atomic with registration. MainCore validates
firmware and expected participants, monitors real auxiliary progress and owns
an active hardware watchdog. An auxiliary restart is a global fatal condition;
independent-core recovery is outside initial scope. The historical N947 policy
of disabling the accepted boot watchdog does not satisfy this new runtime
requirement. Current deployment policy is whole-system restart after bounded FATAL handling;
watchdog reset of FATAL is allowed. Auxiliary progress deadline is 100 ms.
Firmware version identity is strict and updates always contain all core images.
Binding rules are in [Multicore](../multicore.md); configured N947 timeout values
and qualification are recorded in the [bring-up report](n947-multicore-bringup.md).



The binding [User-Memory guideline](../user-memory.md) names `cSharedMemory`
as the common MCU-managed storage foundation. All PLC objects use User-Memory;
on multicore its entire backing must be shared, even for logically local objects.
Selective local-heap placement is deferred to a future design revision.
Its target HAL supplies region and inter-core primitives; common code supplies
allocation policy. It delegates driver buffers and retains reservation/accounting
rather than managing their payloads. Managed Merkers and the special global time
object have separate access contracts. The arena requirements below remain in
force, including reuse of `cMemArena`, checked setup allocation and physical
accounting. This does not make every ordinary variable a managed shared object.


The E31B EEPROM addition implements the small setup-only `uniqueId(buffer,
capacity)` platform API: eight factory UID bytes, or zero for unsupported/invalid
identity or insufficient capacity. See [dewpoint EEPROM](l260009-dewpoint-eeprom.md)
for the MCXE31x UTEST reference. Full core inventory/UID serialization remains
follow-on work; no other MCU is assigned a fabricated UID.

The future SystemInfo snapshot separates hardware UID, module identity and
firmware Build-ID. Bounded core descriptors carry type, ownership and status:
`active`, `disabled`, `not_used`, `standby`, `fatal`, `unknown`,
`externally_managed` (Fremdgenutzt). The last value only states existence outside
Luna supervision, not liveness. Standby does not implement automatic task
migration. Unsupported UID/core observations are unknown, never fabricated.

Physical RAM segments remain separate with base/size, access/cache/DMA/retention
properties. Aliases must not double-count physical memory. Linker data/BSS,
code-in-RAM, IPC, stacks and retained storage are reserved before declaring
additional memory available. Additional free RAM is used exclusively through
MCU-managed arena handles, with linker/DT reservations preventing overlap.

Arena accounting is hierarchical: backing storage is counted physically once;
the parent explicitly delegates capacity to a child arena. Arena-local free
bytes are not parent-heap-free bytes. Heap allocator overhead remains accounted.
Stack-backed temporary arenas cannot outlive their stack scope or remain in the
system registry; stack high-watermarks still include their actual stack cost.
Noncontiguous segments never become one falsely contiguous allocation range.

Reuse `cMemArena` behind a small C allocator/descriptor API with a thin C++
typed facade. One instance per arena, not a subclass per region. Harden absolute
address alignment and integer-overflow checks first. A linear arena cannot
pretend to implement arbitrary framework `free/realloc`. Runtime allocation
prohibitions remain in force. The full region/arena/UID/core inventory is deferred.

## M4 independent progress mailbox

`luna_supervision_mailbox_v1` is a 48-byte LE fixed record in M4 data TCM.
`supervision_mailbox.h` is the C ABI shared by firmware and native Linux reader:

| u32 index | Meaning |
| --- | --- |
| 0, 1 | magic `0x4c535631`, version 1 |
| 2, 3 | completed Main cycles, completed RPMsg manager iterations |
| 4 | fatal commit `0xfa170001` (written last after a hardware barrier) |
| 5..8 | Zephyr reason, Luna code, signed parameter 1/2 bit patterns |
| 9, 10 | fatal uptime low/high |
| 11 | reserved, zero |

Counters have one writer each; fatal fields are immutable after commit. Linux
reads with barriers and checks the commit again. The data TCM is not M4
data-cached. No RPMsg reader, UART consumer, Python server or sensor is needed.
Worker progress proves the worker loop runs, not that PHP receives sensor data.

The address is derived from the exact ELF symbol, checked to be aligned and
inside M4 `0x20000000..0x2001ffff`, translated by `-0x1f800000` to Linux
physical TCM. **Never reuse an address after relinking.** The manifest tool
binds physical address to firmware SHA-256 and remoteproc firmware name. Firmware
and manifest must be updated as a pair with the supervisor stopped. Do not swap
firmware behind a running supervisor. `/dev/mem` is a read-only, root-only
platform adapter for this first version; a future kernel/UIO driver can replace
it without changing Luna's API. No broad register writes are permitted.

On fatal the M4 commits diagnostics, then waits for host recovery without text
drain, IPC or unreliable local NVIC reset. If the fatal handler itself fails,
missing progress still triggers recovery. `__noinit` alone is not preserved
across remoteproc reload; the host saves the record before restart. Power-loss
persistence is best effort, never a prerequisite for recovery.

## Host recovery state machine

`m4_watchdog.c` is a native host C service, independent of Docker/PHP/Python:

- Poll at 1 s. Boot grace at most 120 s for both Main and RPMsg progress.
- After both have progressed, 15 s without either progressing triggers recovery.
- A committed fatal triggers recovery immediately on the next poll.
- Save latest observation to `/var/lib/luna-watchdog/last-recovery.txt` (bounded
  storage), also emit journal text. No dependency on successful persistence.
- Attempt `systemctl restart l260009-m4.service` once, bounded to 70 s.
- Failure, timeout or another fault before 120 s of healthy operation exits
  with failure. Unit `FailureAction=reboot-force` restarts the entire module.
- 120 continuous healthy seconds re-arm one M4-only recovery attempt.
- Supervisor stalls are caught by `WatchdogSec=90s`; it notifies PID1 once per
  poll and only during a bounded recovery attempt. Startup failures also reboot.
- PID1 alone feeds the actual `/dev/watchdog0` (`RuntimeWatchdogSec=30s`).
  `RebootWatchdogSec=60s` protects late shutdown. Device-supported effective
  timeouts must be read back; these values are requests, not hardware guarantees.

A bad deployment can intentionally cause reboot loops; there is no permanent
failed-service endpoint in this policy. Maintenance must stop supervision before
stopping/replacing firmware. Stop is not itself a failure/reboot request. No
software watchdog can guarantee recovery from loss of supply or broken reset
hardware. Module reset does not assert that every SPS carrier peripheral loses
power. Brownout protection remains a PMIC/SoC responsibility.

## Build and staged installation

1. Build M4 with `../luna.py --offline --no-update-check build L260009_V10 mimx8mm C4_M4F`.
2. Build host binary from repository root, using the target-compatible compiler:
   `aarch64-linux-gnu-gcc -std=c11 -O2 -static -Wall -Wextra -Werror -Isrc src/apps/L260009_V10/linux/m4_watchdog.c -o /tmp/m4-watchdog`.
3. Generate environment with `python3 scripts/luna/m4_watchdog_manifest.py ELF
   --installed ABSOLUTE_INSTALLED_ELF --remoteproc-name NAME_FROM_SYSFS`. Install
   output root-owned mode 0600 at `/etc/luna/m4-watchdog.env`. No hard-coded ELF
   date/address is part of the runtime supervisor.
4. Install native binary and executable `l260009-m4-watchdog-start` into
   `/usr/libexec/l260009/`; unit into `/etc/systemd/system/`.
5. Verify `/sys/class/watchdog/watchdog0/{identity,state,timeout}`, actual
   Linux driver/DT ownership and reset wiring. Do not open `/dev/watchdog0` with
   a diagnostic tool: opening can arm it. Check existing PID1 watchdog settings;
   do not install a competing feeder.
6. After review, install `l260009-watchdog.conf` in
   `/etc/systemd/system.conf.d/`, apply PID1 configuration in a controlled
   maintenance/reboot window, verify the hardware watchdog is active.
7. Load matching M4 ELF/manifest and activate/enable the supervisor. Its wrapper
   refuses inactive hardware watchdog, mismatched name or SHA. Do not activate
   failure-triggered reboots until these preflight checks pass manually.
8. Add all files, firmware selection and enablement to the Torizon image; copying
   the ELF alone is insufficient. This repository change does not rebuild or
   install the external Torizon image automatically.

Qualification before release: normal operation with no sensors; M4 fatal;
Main stall with worker still active; worker stall with Main active; supervisor
SIGSTOP; failed remoteproc restart; healthy reconnect and 120 s re-arm; effective
hardware timeout and reboot while shutdown is stuck. Tests causing resets require
a maintenance window. Verify PHP resumes without contract changes and saved
diagnostics survive a module reboot. Host unit/state-machine tests do not replace
these physical tests.

## M4 USB monitor and compatible extension

**Mandatory Linux DT prerequisite:** disable SoC UART2 in the Luna HMP overlay,
as well as UART4. The previous overlay reserved only UART4. During first monitor
deployment this caused Linux `imx_uart_int+0x2c` to external-abort on UART2's
USR1 register (IRQ 17, physical base 0x30890000) immediately after M4 startup.
The kernel's configured five-second panic reboot produced a boot loop; this was
not a successful M4-watchdog test. The supervised loader now checks UART2's
disabled DT status before loading firmware. Linux console is UART1 at
0x30860000 and remains enabled. Deploy the corrected overlay before the new M4
firmware on every module and include it in the next Torizon image.

Verdin UART1 connector is SoC UART2 (`luna-debug`, already RX/TX pinmuxed).
The M4 now books it as `/dev/uart/2`, 115200 8N1, RX 1024 / TX 4096 bytes. Common
Core/Health/Runtime/Logging services use existing framing. Early boot is text;
after attach the stock UART log backend is disabled and logging uses Luna TX.
Monitor overflow is diagnostic, not DeSAB-fatal. No project sensor control tab
is advertised on M4. UART4/DeSAB and PHP formats are unchanged.

Core capability bit 5 (`0x20`) advertises request `0x0d` (empty) / reply `0x0e`:
u16 request sequence, u8 schema=1, u8 recovery (0 unsupported/1 local SoC/2 host),
u8 local-watchdog-armed, u32 feed count, u32 failures, u8 name length, name
(max 63 bytes). Python polls only advertised support, every 2 s; MCU snapshots
become stale after 6 s and clear on target-generation change. They appear at
`data.mcu` in the existing diagnostics API and the generic page.

For these capability-v1 images, heartbeat/health RAM fields now consistently
mean **image libc heap**, free and allocated payload accounted by the same
allocator. They do not claim total physical SRAM or stack availability. Python
labels this scope. Unknown old firmware retains its historical interpretation.
The full segmented memory inventory is not implemented by this scalar snapshot.

Use a separate bridge instance/HTTP port for M4, e.g. `../luna.py monitor
/dev/ttyUSB0 --http-port 8081`. Never open a second
reader while a monitor owns that serial device. The existing E31B bridge can
continue independently. Monitor activity never feeds a watchdog.

## Module 1 qualification, 2026-09-06

Carrier: Dahlia, module serial 08596577; no SPS/sensor load. Linux console:
`/dev/ttyUSB5`. Corrected active HMP overlay excludes Linux UART2 and UART4.
The external installer image must still receive this overlay and the supervised
loader; repairing the live module does not update that image.

Qualification firmware: `0.1.2-m4-supervised-test`, SHA-256
`580d77d55794d329944eff51cb1c181eec1db4c362266f2b13f51a927c2947ab`.
Production artifact: `2026-09-06_L260009_V10-imx8mm_M4-0.1.2.elf`, version
`0.1.2-m4-supervised`, SHA-256
`bf97af27907f9f3c653fbd4636898c0eb91740bf174f630f7115b962358e539a`.
Only the qualification build exposes the root-only RAM fault command. Build
option `LUNA_M4_FAULT_INJECTION` defaults OFF and must be OFF after qualification.

Measured using Linux monotonic time and one-second mailbox samples:

| Injection | Observation |
| --- | --- |
| Actual M4 `k_panic()` at 93.583 s | Supervisor saved fatal commit `fa170001`, reason 4 at 94.067 s; new Main counter at 94.584 s, both counters progressing by 95.585 s. Linux did not restart. |
| M4 interrupt-masked infinite loop at 336.619 s | Main and worker stopped, fatal remained zero; supervisor requested recovery at 352.209 s. New Main counter at 352.631 s, both progressing by 353.632 s. Linux did not restart. |
| Supervisor `SIGSTOP`, then M4 fatal at 383.007 s | Fatal commit and frozen counters confirmed. Last supervisor notification was 382.234 s; shutdown began at approximately 472.599 s and Linux issued restart at 488.836 s. Both M4 and supervisor started automatically after reboot. This tests a failed process, not administrative removal of its systemd watchdog. |
| Linux SysRq panic with runtime `kernel.panic=0` at 68.438 s | Console reached terminal panic without the usual five-second software reboot. Automatic boot was observed within 37 s (coarse host observation including boot output). Hardware watchdog was active with a 30 s timeout. Kernel has no LKDTM hardlockup injection: this is a panic/no-software-reboot substitute, not proof for every hardlockup. Bootloader reported POR and watchdog bootstatus was zero, so reset-source registers did not independently identify the watchdog. |

Records and JSON samples are staged on the module under
`/home/torizon/luna-watchdog-20260906/`. The supervisor retains only the latest
recovery record; the volatile journal contains decisions only until reboot.
Save journal excerpts before resets when detailed decision history is required.
Sampling bounds are
not exact instruction-level restart times. These are individual fault tests,
not a statistical reliability or SPS load qualification.

After tests, the production artifact above was selected through the shared
manifest and restarted; both services remained enabled. The local build cache
was restored to `LUNA_M4_FAULT_INJECTION=OFF` and rebuilt successfully. The
post-test local rebuild is a separate build artifact; the installed production
SHA above identifies the exact deployed ELF. Runtime `kernel.panic` returned to
the boot default of 5 seconds; hardware watchdog remained active at 30 seconds.

Separate deployment issue observed: Docker Compose references a nonexistent
Docker network and cannot start the web stack. This is distinct from the fixed
UART external abort; do not report PHP or sensor end-to-end operation as verified.

## N947 shared-memory bring-up

The first dual-core runtime, mailbox time distribution, fixed RAMX reservation,
progress supervision and boot-to-runtime WWDT transition are described in the
[N947 multicore implementation record](n947-multicore-bringup.md).
The Marker remains a size fixture; no production EEPROM mechanism is implied.
