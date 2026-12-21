# Component-set USB updates (Luna-PLC 0.1.3)

The German [bootloader handbook](../../../Dokumente/Bootloader-Handbuch.md) explains
partitions, boot and flash sequences, implementation, CLI operation and the web
interface. The English [design guidelines](../bootloader/design-guidelines.md)
define the canonical architecture and implementation contracts.
This document is the compact SMP v2 protocol reference.

This extends the A156 application-side USB CDC/SMP and MCUboot offset-swap
mechanism to 1..8 signed components. Component count is independent of core
count. The generic adapter lives under `src/boards/common/mcuboot`, outside
LunaOS. N947 Core0 owns maintenance; Core1 never confirms its own image.
Hardware qualification status is in the [implementation ledger](../development/l260009-n947-implementation-log.md).

## Package and compatibility boundary

Multicore owner policy, 2026-09-17: always flash/update the complete participating
core-image set; auxiliary-only updates are not supported. Runtime MainCore also
checks strict project/release/shared-layout identity using the existing protected
cohort/version authority, with mismatch causing global FATAL. There is no
compatibility allowlist in this first implementation. Per-component binaries
and signatures naturally differ; equality of their file hashes is not required.
This does not require rewriting MCUboot on every application update; the package
boundary below remains unchanged. No flash-endurance qualification is implied
by choosing full-set updates.

A full Sysbuild produces `build/luna-update.lunafw`: a bounded ZIP_STORED
manifest plus `image-0.bin` through `image-(N-1).bin`. Every signed image contains
the native component class UUID, Luna identity and protected build cohort.
The ordered device inventory must match the package completely. The manifest
cannot override authenticated image data. USB update packages exclude MCUboot.
`luna_full.hex` is factory provisioning and also clears trailers/journal; it is
not a runtime update artifact.
Zephyr signs HEX and BIN separately with randomized RSA-PSS signatures. They
may therefore have different whole-file hashes despite identical authenticated
payload/cohort. Rollback comparisons use the actual pre-update device inventory,
not the sibling BIN file of a factory HEX.

The shared Python updater and monitor accept `.lunafw` as well as the old
single-image `.bin` host adapter for older firmware. SMP v2 deliberately changes
the Luna application commands. New A156 firmware uses the same v2 service with
one component and no peer-parking callback.
No compatibility with released 0.1.2 firmware is required. A156 now reserves
64 KiB for MCUboot, 472 KiB per slot and 16 KiB for two journal banks. Its new
class UUID is UUIDv5/URL of
`luna-plc:L260007_V40:MCXA156_0:C0_M33F:mcxa156-64k-472k-472k-journal16k-offset-v1`.
Changing this layout requires complete factory reprovisioning with the matching
bootloader; it cannot be installed as an application-only update of the old map.

## SMP v2 commands

SMP uses group 64 and its existing CDC framing. Native image erase, upload,
confirmation and generic reset commands are denied by the command gate.
The set service writes secondary slots through Zephyr `flash_img`, retaining
MCUboot's native offset-swap storage mechanism. Commands are serialized with
the service deadline worker; flash access never runs in a cyclic callback.

| Command | Operation | Request | Result / effect |
|---|---|---|---|
| 0 | Read | empty | Protocol, serial, boot session, count, operating state, journal state and upload progress |
| 1 | Write | `serial`, `session`, `cohort` (32-byte byte string), `images` (36 bytes/component) | RAM-only preparation and cyclic Shutdown request |
| 2 | Write | empty | Recheck every completed image; durably append PREPARED, then reset |
| 3 | Read | `image` index | Active identity/version, usable capacity, whole-file SHA256 and cohort |
| 4 | Write | `image`, `off`, `data` (1..512 bytes) | Sequential secondary-slot upload, permitted only in SAFE |

The preparation descriptor stores the signed-file size as little-endian uint32
followed by its 32-byte SHA256, in configured component order. All descriptors
must fit before Shutdown is requested. Polling does not extend the inactivity
deadline. Repeating the last identical chunk acknowledges it without another
write. Out-of-order chunks are rejected; an actual flash/hash failure locks
the transfer until reset. There is no automatic transfer retry.

On N947, the SAFE callback first waits for Core1's stop acknowledgement, then
holds Core1 in reset. A heartbeat loop in flash alone is insufficient during
flash programming. Core0 preserves safe outputs throughout maintenance.

## Boot decision and confirmation

The host validates signatures and compatibility before preparation. The device
checks complete-file digests, ordered class UUIDs and cohort before PREPARED;
MCUboot performs the authoritative signature validation before application
handoff. The durable journal and common-cohort gate prevent a mixed application
set from being released. Native MCUboot owns copying, trailers and revert.

The trial application publishes joint startup health from the normal scheduler.
The service requests Shutdown, reaches SAFE, parks peers, and appends ACCEPTED
before reset. MCUboot completes individual confirmations from that durable
joint decision. A reset before ACCEPTED causes the unconfirmed set to revert.
Only the subsequent accepted boot with all expected active hashes/cohorts is
reported as update success by the host. If the activation acknowledgement is
lost, the host only observes the subsequent boot; it never repeats activation.
An acknowledgement loss cannot prove that the durable commit did not happen.

Bring-up uses a configurable 30-second software trial deadline from update
service setup. MCUboot starts a 60-second hardware watchdog and feeds it at its
native swap-progress points. Setup/feed failures prevent application handoff.
The N947 trial retains inherited watchdog coverage until joint acceptance.
For accepted Bring-up firmware with the halt policy, the MCU adapter stops
the inherited functional watchdog clock; later SAFE maintenance arms a new
60-second watchdog. Selecting `LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART=1` instead
books the normal 6-second watchdog at app setup, with the existing 3-second
FATAL cooldown. A156 retains its configured automatic-restart policy.
The native WWDT driver does not implement debugger pause. A hardware reset between native swap-copy steps has been verified. Power
interruption during individual flash writes and physical ECC recovery still
require qualification.
Failed transfers time out in SAFE and reboot to the unchanged old set; a failed
trial returns FAILED. The technician must manually start a new attempt.

USB update access follows the existing local maintenance model. The fresh
N947 hardware-random boot nonce binds a preview to a device session; it is not
user authentication. A156 retains its previous cycle-counter/retained-boot-count
nonce and still needs separate cold-power-cycle freshness qualification.
Production key provisioning and interface authorization remain product policy.
