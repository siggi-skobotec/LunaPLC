# Bootloader and firmware-update design guidelines

Status: implemented Luna-PLC **0.1.3** architecture, 2026-09-15.
Scope: the common MCUboot component-set integration used by L260009_V10/N947a
and L260007_V40/MCXA156_0. Other targets may use direct boot or a different
board-specific boot configuration. Do not assume this service exists on every MCU.

These guidelines are the canonical architecture document for this subsystem.
The German [Bootloader-Handbuch](../../../Dokumente/Bootloader-Handbuch.md) explains
operation and implementation. The [SMP v2 reference](../monitor/firmware-set-update.md)
defines the compact command contract. Update these documents together when a
public contract changes. Implementation observations and remaining qualification
are recorded in the [N947 ledger](../development/l260009-n947-implementation-log.md).

## Contents

1. [General operation and ownership](#1-general-operation-and-ownership)
2. [Partitions and memory](#2-partitions-and-memory)
3. [Boot sequence](#3-boot-sequence)
4. [Programming and update sequences](#4-programming-and-update-sequences)
5. [Implementation and persistent formats](#5-implementation-and-persistent-formats)
6. [Runtime reception and communication](#6-runtime-reception-and-communication)
7. [Luna tooling, CLI and web integration](#7-luna-tooling-cli-and-web-integration)
8. [Failure, security and recovery policy](#8-failure-security-and-recovery-policy)
9. [Porting and verification](#9-porting-and-verification)

## 1. General operation and ownership

### 1.1 Architecture boundary

The bootloader is a separate Zephyr/Sysbuild image. It is not a LunaOS runtime
component. Generic LunaOS must not include MCUboot headers, select partitions or
confirm firmware. Board/project configuration owns boot mode, flash layout,
signing policy and hardware-specific handoff.

| Layer | Responsibility |
|---|---|
| MCU ROM/reset logic | Vendor-specific reset entry and selection of the configured flash program |
| Native MCUboot | Signature/class validation, per-image trailers, swap/revert and CPU handoff |
| Common Luna boot adapter | Whole-set transaction, signed cohort consistency and baseline creation |
| Runtime update service | Secondary reception, maintenance coordination and durable joint acceptance |
| Application | Process-safe Shutdown/SAFE behaviour and all required startup/liveness criteria |
| LunaOS | Generic scheduling, operating programs and MCU abstraction |
| Host tooling | Building, package verification, transfer, operator interaction and result observation |

On N947, Core0 owns PLC and maintenance work and supervises Core1. Core1 is an
auxiliary core; it must not independently accept its image. Watchdogs supervise
Core0. Protocol or driver work on Core1 must preserve this ownership.

### 1.2 Components and cohorts

A component is one separately signed image, not necessarily one CPU core. The
common implementation is bounded to 1..8 ordered components. A156 is the
one-component case; N947 currently uses two. Each component has a primary and a
secondary slot. The entire configured inventory is updated as one coherent set.

Every full build binds its images to one protected cohort: exactly 32 lowercase
ASCII hexadecimal bytes. Matching version strings alone do not prove a common
build. All components must have the same cohort and version, compatible target
metadata, and distinct component-class UUIDs.

### 1.3 Why offset swap is used

Current applications execute from fixed, linked flash addresses. Selecting a
secondary slot through an EEPROM byte would not relocate their code. MCUboot's
swap-using-offset mode copies the candidate to its primary execution location
and retains the old image for revert. Native progress records allow interrupted
copying to resume.

No separate scratch partition is used. The secondary's first sector and slot
end reservations support the native scheme. The common journal stores decisions,
sizes and hashes, never firmware backups. It does not replace native swap state.

## 2. Partitions and memory

### 2.1 N947 layout

Canonical source: [memory.dtsi](../../../src/boards/luna/L260009_V10/mcxn947/memory.dtsi).
Addresses below are flash offsets, not debugger secure-alias addresses. End
addresses are exclusive; sizes are KiB.

| Purpose | DT label | Start | Size | End |
|---|---|---:|---:|---:|
| MCUboot | `boot_partition` | `0x000000` | 128 | `0x020000` |
| Core0 primary | `slot0_partition` | `0x020000` | 472 | `0x096000` |
| Core0 secondary | `slot1_partition` | `0x096000` | 472 | `0x10C000` |
| Core1 primary | `slot2_partition` | `0x10C000` | 472 | `0x182000` |
| Core1 secondary | `slot3_partition` | `0x182000` | 472 | `0x1F8000` |
| Common journal | `boot_transaction` | `0x1F8000` | 32 | `0x200000` |

The 2-MiB flash is fully allocated. The journal has two independently erasable
16-KiB banks. Current RAM allocation is 320 KiB for Core0 at `0x20000000`,
64 KiB for Core1 at `0x20050000`, and 32 KiB IPC at `0x20060000`. RAM regions
are not update slots; their definitions must agree across both applications.

### 2.2 A156 layout

Canonical source: [L260007_V40.dts](../../../src/boards/luna/L260007_V40/L260007_V40.dts).

| Purpose | DT label | Start | Size, KiB | End |
|---|---|---:|---:|---:|
| MCUboot | `boot_partition` | `0x000000` | 64 | `0x010000` |
| Primary | `slot0_partition` | `0x010000` | 472 | `0x086000` |
| Secondary | `slot1_partition` | `0x086000` | 472 | `0x0FC000` |
| Journal | `boot_transaction` | `0x0FC000` | 16 | `0x100000` |

This is the new 0.1.3 component-set layout and class UUID. Migrating from the old
A156 map requires factory reprovisioning with the matching bootloader. An
application-only update cannot change the installed bootloader's partition map.

### 2.3 Capacity and layout changes

The current uniform-sector runtime adapter reports
`secondary_size - 2 * sector_size` as usable signed-file capacity. With 8-KiB
sectors and 472-KiB slots this is 466,944 bytes (456 KiB), including the image's
header and signature metadata. Linker and signing reserves must also fit.
Upload offset zero is mapped behind the first secondary sector by Zephyr's
`flash_img`; hosts must never encode physical flash addresses in upload offsets.

Do not generalize this calculation to arbitrary sector geometries. Every new
flash port must verify alignment, erase boundaries, trailers and native swap
support. Unequal component sizes are possible but require a consistent rebuild
of all affected definitions and a migration plan for already installed layouts.

## 3. Boot sequence

### 3.1 Accepted firmware

1. ROM/reset logic enters MCUboot. Boot hardware and watchdog are initialized.
2. `boot_go_hook()` reads the common journal. For ACCEPTED, all primary signed-file
   hashes must match the stored new images.
3. The hook completes any interrupted native individual confirmations from that
   durable common decision before native revert decisions run.
4. Native `boot_go()` validates images and handles pending swap/revert work.
5. The Luna hook verifies equal protected cohorts and the expected whole set.
6. Only a successful result permits the native ARM handoff to Core0.
7. N947 Core0 initializes its application and releases Core1 at its primary vector
   table using `CPBOOT`, access configuration and clock/reset control.

MCUboot does not itself release N947 Core1. Core0 supplies the common clock setup;
Core1 updates its local clock information and publishes session/heartbeat state
through shared RAM. Stack/vector handoff and native CPU cleanup remain MCUboot
responsibilities, not generic LunaOS code.

### 3.2 Baseline initialization

Without a valid journal, initialization is permitted only if every native swap
state is clear. Native validation must authenticate all primaries and the cohort
check must establish a coherent set before the adapter records an ACCEPTED
baseline with actual sizes/hashes.

The portable journal parser treats dirty storage without a committed record as
an error. Only the boot adapter may reconstruct a baseline under the conditions
above, including recovery from a torn first initialization. Pending native state
must not be silently converted into an accepted baseline.

### 3.3 Trial and joint acceptance

For PREPARED, the hook first checks the old primary set. It then marks every
component as a native test update and durably records SWAPPING. MCUboot performs
the native swap and signature/class checks. A coherent primary set matching all
new hashes becomes TESTING before handoff.

The new application is running at this point but is not permanently accepted.
The maintenance owner must publish health only after every required component
meets its startup criteria. N947 currently requires normal Main execution, a
fresh Core1 heartbeat in the same session and at least ten Output callbacks.

The service requests Shutdown, reaches SAFE, quiesces peers and commits ACCEPTED
before resetting. The following boot completes the per-image confirmation flags.
No component may independently confirm itself before durable joint acceptance.
The host must wait for the subsequent accepted boot and exact image inventory.

### 3.4 Interrupted installation and revert

A reset during native copying may resume installation and lead to a successful
trial; it does not automatically imply failure. A reset of an unconfirmed trial
causes native revert. The adapter coordinates ROLLING_BACK and records FAILED
only when the entire old primary set matches its saved hashes.

FAILED describes the unsuccessful update, not necessarily a failed operating
system. It allows the old coherent application to run. Pending flags are written
only from PREPARED, so a failed staged set is not automatically retried.

## 4. Programming and update sequences

### 4.1 Factory programming

```mermaid
flowchart LR
    B[Full Sysbuild] --> H[luna_full.hex]
    H --> P[LinkServer / SWD]
    P --> R[Reset]
    R --> V[Authenticate primaries and initialize baseline]
    V --> A[Application]
```

Factory HEX combines bootloader and application images. For the integrated
layouts the generated HEX fills the configured flash range outside actual image
data with `0xff`, resetting secondary slots, trailers and the journal. Special
configuration areas such as PFR are outside this factory flash range.

This route bypasses the runtime Shutdown and transactional update service.
Interrupted direct programming can leave an incomplete device; recovery is
another complete programming operation through the debug interface.

### 4.2 Runtime installation

```mermaid
sequenceDiagram
    participant H as Luna host
    participant A as Runtime service / Core0
    participant F as Slots and journal
    participant B as MCUboot
    H->>A: Read device/session/inventory
    H->>H: Verify package and compatibility
    H->>A: Prepare complete set
    A->>A: Shutdown, SAFE, quiesce peers
    H->>A: Ordered image blocks
    A->>F: Write and verify secondaries
    H->>A: Activate
    A->>F: Commit PREPARED
    A->>B: Reset
    B->>F: SWAPPING, native swap, TESTING
    B->>A: Start trial
    A->>A: Joint health, Shutdown, SAFE
    A->>F: Commit ACCEPTED
    A->>B: Reset
    B->>A: Complete confirmations and start
    H->>A: Verify fresh accepted inventory
```

Preparation is RAM-only until activation. It must not arm a slot. All files are
received and verified before PREPARED can be committed. An abandoned upload
therefore leaves the primary set unchanged. The receiver uses buffered
`flash_img` writes with progressive erasure; completed candidates are checked
again before activation. Device signature authentication occurs in MCUboot.

A block acknowledgement proves reception progress. An activation acknowledgement
proves the durable preparation decision, not a successful trial. Update success
requires a fresh accepted boot with all expected hashes and cohorts.

## 5. Implementation and persistent formats

### 5.1 Code organization

Paths below are repository-relative. Native MCUboot lives in the external
workspace `bootloader/mcuboot/`, Zephyr in `zephyr/`. The qualified workspace used
MCUboot 2.4.0 and Zephyr 4.4.1. Keep Luna extensions in the repository rather than
editing external dependencies as if they were project-owned source.

| Source | Responsibility |
|---|---|
| `src/boards/common/mcuboot/boot_cohort.c` | Common boot hook, baseline, state transitions and coherence gate |
| `src/boards/common/mcuboot/boot_watchdog.c` | Strict setup/feed adapter; failure invokes FIH-PANIC |
| `src/boards/common/mcuboot/transaction_storage.c/.h` | DT slot mapping, journal geometry, flash I/O, image sizes and SHA256 |
| `src/common/firmware/journal.c/.h` | Portable bounded journal implementation without allocation |
| `src/common/firmware/image_set.c/.h` | Bounded protected-TLV parsing; parsing is not authentication |
| `src/boards/common/mcuboot/update_service.cpp/.hpp` | Application-side receiver and joint acceptance worker |
| `src/boards/common/mcuboot/integration.cmake` | Shared boot sources and factory flash range generation |
| Board-specific `boot_identity.c` / `mcuboot_identity.c` | Native component-class policy |
| App `sysbuild.conf`, `sysbuild.cmake`, `sysbuild/mcuboot.conf` | Boot mode, signing, image count and boot options |
| `scripts/luna/sysbuild/CMakeLists.txt` | Fresh shared cohort and full-build signing arguments |

### 5.2 Journal contract

Two equally sized independently erasable banks contain fixed 1024-byte records.
All words below are little-endian. Unused bytes are zero.

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 4 | Magic `LUJT` |
| 4 | 4 | Format version 1 |
| 8 | 4 | Sequence |
| 12 | 4 | Transaction state |
| 16 | 4 | Component count |
| 32 | Up to 8 × 72 | Per component: old size, new size, old SHA256, new SHA256 |
| 1004 | 4 | CRC32/IEEE over bytes 0..1003 |
| 1008 | 16 | Commit: `LUJC`, sequence, complemented sequence, same CRC |

Write the aligned 16-byte commit last. Success requires verified readback. A
new bank may be erased only while the other bank retains the latest valid
record. Torn uncommitted records may be skipped when a committed predecessor
exists. After a write error re-read before deciding whether a commit succeeded.

Banks must be integral multiples of 1024 bytes, at most 64 KiB each, and their
boundaries must match erase boundaries. Flash write alignment must divide 16.
All journal access is serialized by the owner and occurs outside ISR/cyclic work.

| Value | State | Meaning |
|---:|---|---|
| 1 | PREPARED | Complete candidate durably authorized for installation |
| 2 | SWAPPING | Native installation in progress |
| 3 | TESTING | New set running without joint acceptance |
| 4 | ACCEPTED | Durable joint acceptance; individual flags may be completed |
| 5 | ROLLING_BACK | Revert being coordinated |
| 6 | FAILED | Old set restored; manual retry required |

Normal progression is `ACCEPTED → PREPARED → SWAPPING → TESTING → ACCEPTED`.
Failure can pass through ROLLING_BACK to FAILED or recognize an already restored
old set directly. The USB `prepared` RAM flag is not journal PREPARED.

### 5.3 Signed images and package

Current images use RSA-2048/PSS and native MCUboot headers, payload and TLVs.
Protected fields include native class UUID `0x75`, Luna JSON identity `0xa0`,
and cohort `0xa1`. Identity covers hardware, MCU, core, layout and application.

The `.lunafw` file is ZIP_STORED with `manifest.json` and ordered `image-N.bin`
files. Manifest fields are `format="luna-firmware-set"`, `schema=1`, `cohort` and
`images`; each image entry contains `id`, `file`, `size`, `sha256`. The manifest
indexes individually signed files and cannot override their authenticated data.

Limits are eight images, 2 MiB per image, 4096 bytes for the manifest and
16 MiB plus 8192 bytes overall. Reject encrypted/compressed, duplicate, extra or
inconsistent archive members. Do not extract to disk. Check the smaller actual
device capacity independently of parser limits.

HEX and BIN signing runs may generate different RSA-PSS signature bytes for the
same payload. Whole signed-file hashes can therefore differ. Rollback comparison
must use the actual pre-update device inventory, not a sibling BIN of a factory
HEX. A native image hash is also distinct from the whole signed-file digest.

## 6. Runtime reception and communication

### 6.1 Transport and commands

N947 uses the wired USB1 HS service interface. USB CDC carries serial SMP
framing with Base64, length and CRC16. SMP headers are big-endian and payloads
CBOR. The descriptor size fields are explicitly little-endian.

The service is part of the application on Core0. Current N947 MCUboot serial
recovery and USB DFU reception are disabled. The service port can disappear during
reset/boot. Without a working service application, recovery uses SWD.

| Group 64 command | Operation | Responsibility |
|---:|---|---|
| 0 | Read | Protocol/device/session, operating state, transaction and progress |
| 1 | Write | Prepare descriptors for the current device/session and request Shutdown |
| 2 | Write | Recheck candidates and commit PREPARED |
| 3 | Read | One component's identity/version/capacity/hash/cohort |
| 4 | Write | Component index, file offset and 1..512 data bytes |

The [protocol reference](../monitor/firmware-set-update.md) specifies fields.
Native image upload/erase/confirmation and generic reset commands must remain
blocked by the command gate, preventing independent bypass of the set decision.

`state` is the Luna operating program (Main=1, SAFE=4); `transaction` is the
journal enum. `completed` is a component bitmask and `received` counts bytes of
the current component. `reset_cause` reports Zephyr reset flags or zero when
unavailable. Device serial/session bind a preview to the current boot.

### 6.2 Setup, execution context and quiescence

The owner calls `luna::update::setup(luna, session, trial_ms, quiesce)` during
initialization with a fresh nonzero session and positive trial deadline. Setup
failure must fail application setup. `reportHealthy()` is an atomic publication
from normal application checks; it never writes flash or confirms a slot.

A fixed SMP worker and a 100-ms delayed deadline worker share an atomic lock.
All parsing, hashing, flash access and acceptance decisions stay outside
hardware ISRs and cyclic callbacks. Fixed state includes one flash stream and a
512-byte last-block buffer. Generic LunaOS supplies Shutdown/SAFE mechanisms,
not board-specific flash policy.

Reception must wait for SAFE and successful peer quiescence. N947 disables HF
actions, sets the LED safe, requests Core1 stop, waits for acknowledgement, then
holds Core1 in reset before writing. Leaving a peer in a flash-resident wait
loop is insufficient while programming that flash.

### 6.3 Ordering and deadlines

Upload components and offsets sequentially. Only the last identical block is
idempotently acknowledged; this is not arbitrary resume support. Actual flash
or hash failure locks the attempt until reset. No automatic upload retry exists.

Current timing policy:

- Shutdown is application/process policy; the host adds no invented overall
  process-stop timeout. MCU watchdog policy still applies.
- SAFE inactivity is 60 seconds; received data advances progress time, status
  polling does not.
- Activation schedules reset after approximately one second.
- Software trial deadline is 30 seconds from service setup.
- Hardware boot supervision is 60 seconds; normal application policy is separate.
- Host post-activation observation is bounded to 90 seconds.

If activation acknowledgement is lost, observe the following boot without
reissuing activation: the durable decision may already exist. A host observation
timeout does not prove whether the new or old set ultimately became active.

## 7. Luna tooling, CLI and web integration

### 7.1 Build and artifact contract

Run examples from the workspace containing `luna-plc/`. Relative artifact paths
are workspace-relative.

```bash
./luna.py --offline build L260009_V10 N947a full
./luna.py --offline build L260007_V40 MCXA156_0 full
```

Choose the appropriate target; a later build can replace the build directory.
Full Sysbuild emits `build/luna_full.hex` for factory provisioning and
`build/luna-update.lunafw` for application updates. ELF files are debug symbols,
not upload packages. Core-only builds are not complete signed sets.

The development signing policy currently shares the A156 project key with N947.
The public verification key, relative to the workspace, is:

```text
luna-plc/src/apps/L260007_V40/MCXA156_0/C0_M33F/keys/l260007_v40-dev-rsa-2048-public.pem
```

Use a deliberate external production-key policy before deployment. Do not infer
that a checked-in development private key is suitable for production.

### 7.2 Direct CLI programming

`luna.py flash` uses the last successful build selection and configured West
runner. An explicit board/MCU/core selection performs build preparation first.
For a prepared HEX, use the direct LinkServer route:

```bash
./luna.py --offline --no-update-check flash-file build/luna_full.hex --device MCXN947 --dry-run
./luna.py --offline --no-update-check flash-file build/luna_full.hex --device MCXN947
```

Add `--probe SERIAL` for a specific probe or `--linkserver PATH`. A156 uses device
`MCXA156`. The actual N947 board uses the generic `MCXN947` profile.

`commands/flash_file.py` validates bounded Intel HEX records/checksums/EOF and
prints the file hash and exact command. It invokes LinkServer `flash --update-mode
none ... load`, without West, rebuilding, automatic mass erase or probe firmware
update. It does not verify target compatibility/signatures before writing.
HEX addresses determine the programming range. A successful flash command is
not itself evidence of application health.

### 7.3 Runtime CLI and export

Replace `UPDATE_PORT` and `PUBLIC_KEY.pem` with the service path and trusted key.

```bash
./luna.py --offline update UPDATE_PORT build/luna-update.lunafw --public-key PUBLIC_KEY.pem
./luna.py --offline update UPDATE_PORT build/luna-update.lunafw --public-key PUBLIC_KEY.pem --apply
```

Without `--apply`, only inspect the package and device. Before transfer, re-read
device/session/full inventory and reject a changed preview. `--expert` permits
application changes and downgrades but never bypasses signatures, hardware/core/
layout/UUID, capacity or set consistency. This is host policy, not a secure
hardware monotonic rollback counter.

`firmware_update.py` dispatches packages to `firmware_set_update.py`; the legacy
BIN/v1 host adapter remains for older firmware. New firmware need not be backward
compatible. Do not use that legacy adapter as an alternate v2 device protocol.

```bash
./luna.py --offline export-update build/luna-update.lunafw --output temp/n947-0.1.3.lunafw --public-key PUBLIC_KEY.pem
```

Export verifies existing signatures and writes unchanged bytes using exclusive
file creation. It neither signs nor touches hardware. The destination directory
must exist and existing files are not overwritten. Export supports `.lunafw`
and legacy `.bin`; some current CLI help strings still describe only BIN.

### 7.4 Web usage and implementation

```bash
./luna.py --offline monitor DEBUG_UART --update-port UPDATE_PORT --open-browser
```

The local Python host serves the browser on `127.0.0.1:8080`; this is not the
future Core1 webserver. Debug and update ports must differ. The host opens the
service port exclusively, so a separate CLI updater must not use it concurrently.
Without `--update-port`, firmware updating is disabled.

The operator selects a complete package under System / Firmware update, requests
preview, checks target/components and starts the update after confirming Shutdown.
File or expert-mode changes invalidate the previous preview. Completion must
include accepted-inventory verification, not merely a full progress bar.

`web/firmware-update.js` calls the local HTTP layer in `commands/monitor.py`.
`firmware_update_actor.py` owns a serialized worker using the same preview and
transfer functions as CLI. Do not implement a separate browser flash protocol.

| HTTP endpoint | Purpose |
|---|---|
| `GET /api/v1/update` | Cached actor status, progress and preview |
| `POST /api/v1/update/preview` | Bounded package bytes; `X-Luna-Expert` selects expert policy |
| `POST /api/v1/update/start` | Start the stored preview using its one-use token |

The actor retains package bytes and expected inventory. A random token binds
start to that preview and is consumed at start. The HTTP layer checks size and
cross-origin indicators. Loopback serving and preview tokens are not MCU user
authentication. The UI currently has no separate upload-resume button.

The web host currently loads the fixed development public key above; there is
no monitor CLI option to replace it. A production-key migration must update
bootloader trust, signing and both CLI/web verification configuration coherently.

## 8. Failure, security and recovery policy

### 8.1 Verification boundaries

The host checks signatures and complete compatibility before Shutdown. The
runtime checks file integrity, class UUID and cohort. MCUboot independently
authenticates images before execution. The common hook gates coherent handoff.
Journal CRC detects incomplete/corrupted records but does not cryptographically
authenticate the journal. Boot nonce freshness does not authenticate an operator.

N947 uses hardware randomness for its session. A156 retains its cycle-counter/
retained-boot-count method and needs cold-power-cycle freshness qualification.
Image encryption, production authorization, debug protection and secure
anti-rollback are separate product policies, not implied by this POC.

### 8.2 Watchdog ownership

MCUboot configures a 60-second watchdog and feeds it at native progress points.
Setup/feed errors invoke FIH-PANIC. Do not add an independent unconditional
feeder that masks stalled boot or application execution.

N947 retains inherited supervision during TESTING. With normal halt policy,
accepted/rolled-back setup stops the inherited watchdog through the MCU adapter;
this requires halting the functional WWDT divider as well as driver disable.
SAFE maintenance arms a new 60-second watchdog.

`LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART` is currently 0 for N947. Value 1 enables
the configured normal 6-second watchdog and 3-second FATAL cooldown. A156 retains
automatic restart. Boot/trial supervision and normal FATAL policy must remain
explicitly separated; see [error handling](../error-handling.md).

### 8.3 Failure decisions

| Condition | Required interpretation/action |
|---|---|
| Invalid signature or incompatible preview | Do not start; choose correct package/key |
| Changed device/session | Recreate preview |
| Aborted upload | Do not retry automatically; verify old set after maintenance reset |
| Lost activation reply | Observe actual restart; do not repeat activation |
| FAILED with exact old inventory | Report rollback and require manual retry |
| ACCEPTED with unexpected hashes | Do not report success; inspect actual device state |
| No working service application | Diagnose/reprovision through SWD |
| Conflicting journal/native swap state | Fail closed; preserve evidence instead of editing selection bytes |

A normal fault occurring after ACCEPTED does not automatically revert firmware.
The mechanism assumes valid original firmware and specified flash behaviour; it
cannot guarantee recovery of independently corrupted old images. Direct SWD
programming bypasses runtime transactional protection.

## 9. Porting and verification

### 9.1 Adding a target or component

1. Define ordered component roles, primary/secondary pairs and journal banks.
   Component i maps to slots `2*i` and `2*i+1`.
2. Verify physical write/erase geometry, native offset-swap support and reserves.
3. Link applications for their primaries and nonconflicting RAM, define class UUIDs
   and layout identities, and implement peer start/quiescence.
4. Configure consistent image count, validation, signing and full Sysbuild metadata;
   include the common adapter.
5. Establish one maintenance owner, setup failure handling, SAFE behaviour,
   collective health criteria and watchdog policy.
6. Rebuild/provision the complete set and test successful and interrupted updates,
   failed trials and rollback on real hardware.

A third component does not require a new package format, but does require real
memory/start/health integration. Updating MCUboot itself is outside the current
application package and needs factory programming or a separately designed safe
bootloader migration path.

### 9.2 Qualification and documentation maintenance

Hardware evidence covers N947 complete updates, upload abort, invalid signature,
missing health confirmation, watchdog rollback and reset between native swap
copy steps. Host tests cover journal interruption, parsers and update behaviour.
These do not qualify physical ECC after power failure during a flash write.

True brownout/power-cut tests, A156 hardware migration, USB electrical checks,
production-key policy and interactive browser qualification remain outstanding.
See the [implementation ledger](../development/l260009-n947-implementation-log.md)
for exact evidence and limitations; do not turn a POC result into a production claim.

Keep source tests and architecture in Git. Store generated measurements, symbols
and fault packages under workspace `../temp/` according to the
[temporary-data policy](../development/temporary-workspace-data.md).
Changes to layout, identity, protocol, ownership or acceptance must update these
guidelines, the protocol reference and the German handbook together. Historical
[single-image documentation](../monitor/usb-firmware-update.md) is background,
not a competing current design authority.
