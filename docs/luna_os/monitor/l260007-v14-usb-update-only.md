# L260007 V14 — USB update only (2026-09-09)

This delivery variant intentionally retains firmware version **0.1.1+14**, as
requested. It is not byte-identical to the earlier V14 composite USB firmware.
Identify it by the `usb-update-only` filename and SHA-256, not version alone.

## Scope

* Physical debug UART and Python monitor remain enabled, including thermocouple
  display and the existing calibration/EEPROM functions.
* USB exposes only the application SMP firmware-update CDC interface.
* USB debug peer is not constructed; its devicetree CDC node is disabled.
* `CONFIG_LUNA_USB_DEBUG=n`, `CONFIG_LUNA_USB_TRACE=n` (unavailable with debug off),
  `CONFIG_LUNA_USB_SERVICE=y`, `CONFIG_LUNA_USB_UPDATE=y`.
* Diagnostic driver copies/hooks are not linked into this variant. The native
  Zephyr USB implementation is used; the earlier USB stall is not claimed fixed.
* No calibration constants or EEPROM layout were changed by this variant.
* Shutdown/SAFE update gating, signed-image verification and MCUboot remain.

## Port assignment

There is now one USB CDC port. Its persistent path ends in **`-if00`**, replacing
the former update port's `-if02`. This is an **update port**, not a debug console.
Do not point the monitor's main serial argument at it.

Example for the attached laboratory board:

```sh
./luna.py --offline --no-update-check monitor /dev/ttyUSB0 --update-port /dev/serial/by-id/usb-SkoBoTec_UG_Luna_service__development__E1E4149E93C89514C9D152179A2889FC-if00 --http-port 8080
```

Other MCUs have different serial strings. Prefer the CP2102 by-id path for the
physical UART as well. No Python source change is required for this mapping.

## Delivery files

Files are archived in workspace `temp/releases/L260007_V40_V14_usb-update-only_20260909/`:

* `L260007_V40_V14_usb-update-only.signed.bin`: signed application, USB upload.
* `L260007_V40_V14_usb-update-only.signed.hex`: signed application, slot 0; requires
  a compatible installed bootloader.
* `L260007_V40_V14_usb-update-only.full.hex`: complete MCU-Link image including
  MCUboot, for initial programming. Do not upload this as an application via USB.
* `L260007_V40_V14_usb-update-only.elf`: matching symbols for diagnostics.

Signed BIN SHA-256:
`1317dda6702149371e64a8b7d93f433a668f64f934eb66bbc55bb90ad87dae6b`

Full HEX SHA-256:
`59afbb95eca1e78fe5887643588a577dd63c17277aa9fd7590b999e86aa7c618`

Normal project build/initial flashing remains:

```sh
./luna.py --offline --no-update-check build L260007_V40 MCXA156_0 full
./luna.py --offline --no-update-check flash L260007_V40 MCXA156_0 full
```

Changing build timestamps changes the signed file hash. The hashes above identify
the archived and tested files, not an arbitrary later rebuild.

## Verification and limits

Full build succeeded: application FLASH 157352 B, RAM 67192 B. Symbol inspection
found no USBTrace/wrapper/debug-peer symbols. Eight updater and four temperature
offset host tests passed.

On MCU `9E14E4E11495C8931752D1C9FC89289A`, migration from diagnostic V15 succeeded
over USB, followed by a second successful upload of the **same V14 file**. Both
verified a new MCU session and the active, confirmed image hash. The one-time
migration selected the new interface after reset; ordinary subsequent updates
use the standard updater on `-if00`. The version downgrade from V15 required
expert permission; repeating V14 does not.

Only one CDC device remains enumerated. The physical UART monitor reports V14,
Run and an armed watchdog. Initial UART parser counters included seven CRC and
four oversize errors while attaching/across the update; steady-state deltas must
be assessed separately. No EEPROM calibration was overwritten to test a write.

This removes the continuously loaded USB-debug path; it is **not a long-term
qualification or a fix for all possible Zephyr USB/reconnect faults**. MCU-Link
remains the recovery path if a USB update cannot start or the system cannot boot.
The optional V16 diagnostic work is retained disabled and is not this delivery.

Post-update UART observation: 180 seconds, 90 samples, zero unavailable samples,
zero HTTP errors, zero generation changes and no new CRC/oversize/decode errors.
Two scheduler `budget_overruns` were counted; this is not a clean realtime
qualification. Live thermocouple and offset/calibration status were readable.
The removed diagnostic SMP command correctly returned unsupported (rc 8);
ordinary updater identity/status remained accessible. No MCU reset occurred
during this observation.
