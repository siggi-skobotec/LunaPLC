# Multicore — verbindliche Designrichtlinie

Status: **verbindliche Designrichtlinie**, Projektentscheidung vom 2026-09-21.
„Muss“, „darf nicht“ und die entsprechenden englischen Formulierungen bezeichnen
verbindliche Anforderungen. Ausdrücklich als TODO bezeichnete Erweiterungen
sind keine bereits implementierten Funktionen.

Diese Richtlinie ersetzt den [Arbeitsauftrag vom 2026-09-17](development/shared-memory-work-order.md)
als normative Quelle in ihrem Themenbereich. Der [N947-Bring-up-Bericht](development/n947-multicore-bringup.md)
ist Implementierungs- und Testnachweis, keine konkurrierende Designautorität.

## Geltung und Abgrenzung

Diese Datei regelt Kernrollen, Zeitbasis, Start, Überwachung und Kommunikation
innerhalb einer MCU. [User-Memory](user-memory.md) regelt die Ablage aller
PLC-Objekte, Speicherrechte und Prozessdatenänderungen. Beide Richtlinien gelten
zusammen. Physische CPU-Nummern und N947-Speichergrößen sind Boardkonfiguration,
keine allgemeine Rollen- oder Kapazitätsvorgabe.

## 0. Core identity, startup and supervision

Logical identities are assigned at `cLuna` initialization: a bounded name,
a unique configured core number, and a role such as
`nsLunaPLC::ecCoreType::{mainCore, auxiliaryCore}`.
Physical CPU indices remain in the target mapping only. Shared code and APIs
use logical identities, not assumptions that hardware core 0 is always main.

Each registering core must detect duplicate logical numbers. Main-core
registration must detect another main core. Both are global FATAL conditions.
The check and claim must be serialized/atomic across cores, not an unchecked
read followed by a write. RUN requires exactly one main core and the expected
participants. The debugger-readable bounded core list includes name, number,
role, firmware/layout compatibility information and readiness/progress state.
The main core coordinates registration, validates firmware compatibility and
monitors auxiliary-core functionality. Require an exact match of the declared
project/release/shared-layout version identity, using the existing build-cohort
contract where available, not a compatibility allowlist. Per-role binary hashes
are naturally different. Mismatch is FATAL. All participating core images are
built/flashed/updated as one complete set; no auxiliary-only update is allowed.

Every actual FATAL terminates normal Luna operation system-wide. An auxiliary
fatal message causes global FATAL; an unresponsive auxiliary also causes global
FATAL even if it cannot report (for example `SubCoreNotWorking`). Only the main
core owns/feeds the hardware watchdog. Main failure is covered by that watchdog;
an IRQ heartbeat alone does not prove that a core's Luna work is progressing.
Independent auxiliary restart is unsupported: restart requests or detected
unexpected re-entry cause global FATAL. Any restart is a whole-system restart.
For current owner-selected deployments, global FATAL stops normal operation,
performs bounded best-effort diagnostics/fail-safe handling and restarts the
whole system. Successful log persistence is not a prerequisite. A hardware
watchdog may reset FATAL and covers a stuck main core/fatal handler. The main
core must not feed the watchdog in FATAL. This is the explicitly selected
automatic-recovery policy, not an accidental change of unrelated target defaults.
An auxiliary with no demonstrated functional progress for 100 ms (ten nominal
Main frames) triggers global FATAL. Existing local five-frame overrun FATAL may
occur earlier; the 100-ms supervision does not relax that rule. The implementation
must not promise software can halt a physically unresponsive core.

## 5. One global time and a Luna cycle on every core


Every participating Luna core runs its own Luna cycle and local scheduler state.
Only the main/SPS core advances the authoritative `ms` through `cLuna` calling
the memory manager's internal time operation. Other cores only read. Trust the
internal main-core call contract; no elaborate runtime authorization is needed.

`ms` is a special object, without a Merker change generation. Its shared 64-bit
snapshot must be consistent on 32-bit targets and the timer writer must never
wait on a normal reader or device lock. The MCU HAL must provide and verify a bounded publication algorithm.
The N947 implementation uses a sequence-checked snapshot with a coherent local fallback. A cycle may retain a time snapshot;
the authoritative time itself continues advancing for deadline observation.

The main timer publishes time before waking the local scheduler and signalling
the other core. For N947, a mailbox interrupt supplies the remote tick wakeup.
The HAL hides hardware timer versus inter-core IRQ vectors/acknowledgement.
Local semaphores wake each separate Zephyr instance; kernel semaphore objects
are not shared between the two images. Notifications may coalesce; no secondary
core increments or reconstructs time from notification counts. Missed work uses
the current global time and is not replayed.

Zephyr kernel timers remain responsible for their own scheduling/network timers.
Ordinary messages are polled in cyclic execution, not signalled by extra IRQs.
This design does not cure primary timer-service loss or establish wall-clock
accuracy; drift investigation is deferred.

## 6. MCU-wide namespace, devices and booking


One logical MCU-wide Luna namespace exposes explicitly registered resources.
The shared structure uses stable object/type identities and shared-safe links
or offsets; each core binds identities to its local objects. Do not copy the
current C++ object/type pointers or vtables between independent firmware images.
Namespace lookup remains generic, type-checked, allocation-free and sealed before
RUN. Owner core, permitted users and booking state belong to the Registry/device
layer, never the generic namespace node.

There is one hardware owner and authoritative booking state per physical device.
During setup, register the owner and allowed core users, validate each supported
use, allocate its endpoint resources, construct local representatives, then seal.
A proxy refers to the same device identity; it is not an independent hardware
owner or a second incompatible booking. Discovery does not itself grant access.

Use one delegated communication region per owner/client core relationship where
remote access is supported. Each endpoint retains local implementation state.
No arbitrary universal remote-device API is required. Zephyr DT/device objects
remain per-image low-level configuration; the common Luna view is not a shared
live Zephyr `struct device` graph or an automatic DT mirror.

## 7. Ethernet scope and reports


Ethernet hardware, Zephyr TCP/IP and DHCP/DNS run on the Ethernet owner core
(N947 auxiliary role). A future webserver runs there too. DeSAB LAN adapter
placement/access is deferred with its transport design; it is not an exception
to the first-package rule that all DeSAB devices stay on MainCore. General Luna PLC communication over LAN
uses DeSAB. There is no general cross-core socket/Ethernet proxy in this design.
The SPS core obtains a status/control representative via the namespace.

A MCU may have multiple network adapters, for example wired Ethernet and WLAN.
Each has its own identity, command/status endpoint and address state. Under this
project contract different Ethernet adapters belong to different networks; do
not collapse their reports into one MCU IP address.

Ethernet publishes one compact consistent report per adapter containing link state/speed,
assigned addresses/prefixes, gateway, DNS servers, RX/TX traffic counters, errors,
drops and freshness information. Exact bounded layout, including prepared IPv6
support, remains driver design. Diagnostics use reports, not guessed MIDs or a
new parallel discovery directory. Detailed traffic inspection is not implied.

## 8. Minimal device management and setup ownership transfer


All device representatives provide a bounded management channel. Supported
commands are device-specific, for example disable, enable/reinitialize or
request a new address. One command byte and one acknowledgement byte are the
logical starting model, not a finalized packed ABI. Only one request is active.

| Stage | Command | Acknowledgement |
|---|---|---|
| Available | IDLE | NONE or previous result |
| Requested | Device command | NONE |
| Executing | BUSY | NONE |
| Complete | IDLE | SUCCESS, FAILED or ILLEGAL |

Only the SPS submits while IDLE. It clears acknowledgement before publishing
the command. The driver captures the command before publishing BUSY. It writes
the result before returning to IDLE. HAL publication rules must make these
orders observable; `volatile` alone is insufficient. The SPS retains its original
request/context until it consumes completion and does not overwrite BUSY work.
Command codes must not collide with reserved states. Timeout handling and exact
encoding remain to be defined.

- SUCCESS: the command was understood and accepted for execution, not a
  guarantee that its eventual physical/network result has succeeded.
- FAILED: a recognized request could not be accepted/initiated; later
  operational failure after acceptance is reflected in the device report.
- ILLEGAL: unknown, unsupported or contractually inadmissible command.

**ILLEGAL does not automatically trigger driver FATAL.** The SPS reads it and
decides using its retained intent/context. Normally unexpected ILLEGAL enters
the central FATAL policy; an explicitly anticipated unsupported command may be
accepted by SPS policy. This supersedes the earlier discussion proposing
unconditional driver FATAL for ILLEGAL. Independent actual driver invariants
still obey the ordinary fatal contract.

BUSY covers bounded command acceptance, not the whole asynchronous DHCP
operation. Once accepted, SUCCESS may release the command slot while the actual
operation continues; IP/status fields report progress and results. Invalid or
incompatible concurrent operations must be handled by the device contract.
Additional failure detail belongs in the report. Do not add counter-reset commands contrary to lifetime diagnostic rules.

During bring-up the report area has staged ownership:

1. Allocate endpoints; devices do not yet publish.
2. SPS writes startup configuration, including static addresses and mode.
3. SPS publishes configuration readiness and relinquishes write access.
4. Driver snapshots required settings locally and initializes its hardware.
5. Driver owns report publication; SPS reads operational values only.

Use an explicit setup phase/readiness handoff, not timing assumptions alone.
Distinguish configuration from valid operational reports. The driver retains
required static settings locally before replacing report fields with actual
values, including for disable/re-enable. Namespace readiness, layout identity
and core start/stop coordination remain bounded administrative data.

## 9. Central DeSAB with remote transports


Revision: all DeSAB networks, services and devices reside on the logical main
core under the current binding design. Remote transports and the former per-device
RX/TX shared packet slots are not part of this implementation. A possible later
cross-core bridge is to be considered at router level, with a separate design.
No packet ownership or wire protocol changes are authorized here.

Source review on 2026-09-17 confirms `cLunaNet` owns the TX packet pool:
`reserveApplicationTx()` returns `application_tx_exhausted` when full. The UART
transport `submit(const cPackage&)` borrows a packet and returns `busy` if already
occupied. It does not own that packet pool. Keep this implemented and documented
contract, rather than implementing a new one based on recollection.

DeSAB-over-LAN transport selection, ports/framing, and any main-to-Ethernet-core
packet path are TODOs outside initial multicore qualification. In particular,
main-core DeSAB plus auxiliary-core Ethernet does not yet constitute a working
DeSAB LAN adapter. Existing main-core transports remain usable unchanged.

Ethernet is a diagnostic channel, not a hard realtime communication guarantee.
DeSAB communication likewise may take multiple cycles. Large outgoing responses
may be slow and fragmented. The sizing direction is at most five outgoing
Ethernet packets and one or two incoming packets. These are not yet a validated
mapping onto Zephyr descriptors, net_pkt objects, TCP buffers or net_buf fragments;
do not shrink unrelated pools by interpreting all of them as complete packets.
The current design preserves the functioning stack and records exact packet
budget mapping as TODO unless it prevents bounded initial operation. Local Luna
realtime execution rules still apply even though communication is delayed.

## 10. Reserved system messages


System messages are distinct from Merker requests and driver packet buffers.
They are polled with priority in the Fastlane/FastTrack and do not cause an
additional message interrupt. Reserve fixed storage; **ten messages** is the
agreed initial total capacity across the MCU, not per recipient. Track current use, maximum use (`MaxStack`/high-water)
and rejected submissions. This is a priority queue, not a LIFO stack.

Initial record: recipient byte, sender byte, priority byte, a fixed-width
32-bit message ID, and eight payload bytes. One reserved alignment byte makes
a 16-byte record (160 bytes for ten, excluding administration). The shared ABI must declare priority encodings and layout. Equal-priority
messages are delivered FIFO; the N947 ABI uses larger values for higher priority.

FATAL messages take priority over ordinary system messages. A receiver that
cannot execute its Fastlane cannot be rescued by queue priority. Fatal operation
must not depend on queue locks, space, acknowledgement or diagnostics delivery.
A queue-independent bounded fatal latch/propagation mechanism must ensure that
ordinary queue exhaustion cannot suppress global FATAL. Its implementation is
local technical design; ordinary system-message capacity remains ten. Auxiliary
progress supervision covers a sender that cannot publish at all. Failure of the
main core falls to its hardware watchdog. This concerns actual fatal events,
not the ILLEGAL command result whose interpretation belongs to the SPS.

## 11. Initial N947 placement and deferred work


N947 board mapping for the first test: hardware CPU0 implements the named main
role, hardware CPU1 a named auxiliary role. This mapping is board configuration,
not a generic `cLuna` identity rule. Main uses USB-CDC diagnosis, auxiliary uses
the ordinary UART console through CP2102. No USB-stability work is included.
Current Ethernet evidence remains in the [N947 log](development/l260009-n947-ethernet.md).
The RAMX reservation and existing 128-KiB auxiliary RAM allocation are retained
subject to actual linker accounting. Retention and EEPROM behaviour are separate.

The active N947 main-core watchdog requirement supersedes the old bring-up
behaviour that disables the inherited watchdog after accepted startup. Preserve
boot-trial/update safety while implementing runtime supervision. Do not claim
watchdog coverage before it is configured and tested.

Settled: whole-system restart after bounded FATAL handling; auxiliary progress
limit 100 ms; strict version identity and full core-image-set updates.
Update-retry deadline, setup deadline, diagnostic drain limit and main
hardware-watchdog timeout are centrally configured target parameters; watchdog
and cooldown ordering must be consistent. The qualified N947 values are
1 s for the dummy request, 30 s for setup agreement, 3 s FATAL cooldown and
6 s runtime watchdog. These are not universal values for every target. The expected-core manifest and concrete version
fields must use existing project/build metadata rather than a second authority.

Future platform requirement: every Luna device is to have at least 8 KiB EEPROM,
including eventual durable fatal records. This is a follow-on hardware/persistence
contract, not a claim that an EEPROM driver or durable logging already exists.
Do not perform unbounded EEPROM work in FATAL or claim current boards meet the
requirement without checking them. Define record format, wear control and crash
consistency in the later persistence design.

Bounded time publication, unique registration, arena epochs, message priority,
command handoff and report snapshots are implementation details to specify/test,
not reasons to design a full Merker service or network transport now. See the
[bring-up report](development/n947-multicore-bringup.md) for implementation scope and tests.

## Verbindliche Prüfung und Umsetzungsgrenzen

Eine Implementierung muss Registrierung und Versionsfehler, konsistente Zeit,
verlorene/zusammengefasste Wecksignale, überfüllte Nachrichtenqueue bei FATAL,
Hilfskernstillstand, Hauptkern-Watchdog und globalen Neustart prüfen. Geordnete
Wartungsstopps müssen vom Fehlerfall unterschieden werden; normaler RUN darf
während eines solchen Stopps nicht weiterlaufen. Normale Nachrichten erzeugen
keine zusätzlichen Interrupts.

Der N947-Bring-up erfüllt einen ersten geprüften Teilumfang. Vollständige
Namespace-Migration, weitere Gerätevertreter, DeSAB-LAN/Routerbrücke, IPv6-
Qualifikation und USB-Stabilisierung bleiben gesonderte Arbeit. Diese TODOs
setzen Rollen-, Speicher-, Ownership- und FATAL-Regeln nicht außer Kraft.
