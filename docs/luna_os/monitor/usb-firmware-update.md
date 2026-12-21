# USB monitor and firmware update implementation ledger

**Historical v1 ledger.** Luna-PLC 0.1.3 now uses the shared
[component-set USB protocol](firmware-set-update.md) on both N947 and A156.
The A156 application adapter described below has been replaced. Its old layout
and `.bin` examples describe the earlier release, not new provisioning.

Status: **revision 14 implemented and hardware smoke-tested on L260007 MCXA156**.
See the [revision 14 test report](l260007-rev14-usb-test.md) for successful tests,
faults found during integration and remaining qualification limits. The older
[revision 13 report](l260007-rev13-hardware-test.md) covers the foundation only.
Bootloader upload/recovery is deliberately NOT part of this design. A failed
application or bootloader is repaired using MCU-Link.

Current application: **0.1.1+14**, boot identity **v1**.

## Accepted structure

- Setup is outside cyclic execution. There is no Bringup program/flag.
- MainLoop includes all engineer-defined startup and HMI sequencing.
- Shutdown and EmergencyStop are obligatory ordinary cyclic programs; full-cycle
  boundaries, priority and engineer obligations are specified in
  [Operating programs](../operating-programs.md).
- Shutdown has no universal total deadline. SAFE/update inactivity does have a
  finite deadline followed by reset. No resume exists in this version.
- USB and physical UART are independent monitor endpoints, exclusive by default,
  with one heartbeat per endpoint and a busy indication on the non-owner.
  Multiple monitors are optional; mutations and update ownership remain serialized.
- MCUboot is a separate image. Runtime lifecycle/monitor abstractions stay generic;
  flash layout, signing and update/reset adapter remain target-specific.
- The application receives the image over a separate USB CDC/SMP endpoint.
  It first requests cyclic Shutdown; only after SAFE may it erase/write slot 1.
  After transfer/hash/class checks, it marks a test upgrade and resets. MCUboot
  verifies the signature/class and activates the image, without any upload role.
- Browser selects and inspects a **signed application BIN**, then separately
  starts the transaction. ELF, merged factory HEX and bootloader replacement are
  not normal update inputs. No automatic local signing of an uploaded file.
- Backend owns a separate update-port actor; no firmware data on the monitor
  protocol, no direct serial calls in HTTP handlers, one update transaction.
- Identify the same MCU again after USB re-enumeration. Bind preview, immutable
  staged bytes/hash and target identity to the actual start operation.
- Project changes and downgrades require expert confirmation. Hardware/CID,
  layout, size and cryptographic checks have no expert bypass.
- Update writes must never address the boot partition or active slot. Device
  upload hooks enforce slot 1; generic image erase/state-write/reset commands
  are denied. The legacy USB stack and MCUboot serial recovery stay disabled.
- Existing electrical zero and temperature-offset EEPROM records are preserved.

## Implemented foundation

- [x] Pure bounded operating-program arbiter with boundary and priority tests.
- [x] Scheduler boundaries and mandatory cLuna stop/SAFE maintenance methods.
- [x] Explicit bindings for all three concrete cLuna applications. Remote update
  stop control is enabled only for L260007; M4 host supervision remains separate.
- [x] Private development key ignored, unchanged key identity.
- [x] Native MCUboot image-class validation on L260007; same class UUID feeds
  image signing and bootloader's expected hardware/layout identity.
- [x] Python image inspector, compatibility preflight, CLI and bounded HTTP actor.
- [x] Separate application USB debug and SMP channels; no bootloader upload.

## Revision 14 integration

`CONFIG_LUNA_USB_SERVICE` enables explicit Zephyr next-stack initialization,
without waiting for DTR. `CONFIG_LUNA_USB_UPDATE` enables the separate application
SMP endpoint. L260007 enables both; other targets do not inherit USB buffers.
USB VID/PID are configurable. The default `ffff:2607` is an unassigned laboratory
placeholder, NOT an approved shipping identity. Obtain assigned IDs before
distribution. No NXP or Zephyr vendor identity is claimed.

The debug CDC uses the existing fixed-capacity UART abstraction with setup-only
storage allocation. The physical and USB monitor parsers each consume at most
16 bytes per FastRun tick (the previous aggregate 32-byte budget). Each emits
its own heartbeat; flag bit 3 means occupied by another monitor. The first
accepted host heartbeat acquires the lease; it expires after 3 seconds without
that owner's heartbeat. Nonowners send heartbeats only. Optional
`CONFIG_LUNA_MONITOR_CONCURRENT` broadcasts snapshots and allows additional
read-only services; mutation-capable services remain exclusive as a conservative
service-level gate. It is off by default.

RX CRC is accumulated per byte, not recalculated over a complete 512-byte frame
at dispatch. Core and Runtime callbacks publish at most one frame per invocation;
the second Core endpoint has its own scheduler entry. For the enabled USB target,
Core/peer Core budgets are 400 us, Health 800 us and Runtime 500 us. These are
diagnostic budgets, not a relaxation of phase/deadline or watchdog rules.

The target adapter is `cFirmwareUpdate.cpp`, outside the generic Luna runtime.
Zephyr MCUmgr handles serial SMP framing, CBOR, chunk reception and Flash Image
writes. Its separate worker uses priority 10, a 4096-byte stack and four
1024-byte packet buffers. CDC has its own 2048-byte worker stack. Fixed RX/TX
FIFOs are declared in the application-only `usb.overlay`; no CDC is a console.
The CDC worker inherits system-workqueue priority 5; UDC work uses priority 4.
Both are preemptible by the priority-0 PLC thread. Transport-byte logging is
disabled, including locally instrumented native CDC drivers, to prevent feedback
through the monitor logger. Native buffer/log defaults are conditional Kconfig
defaults, not enabled consumers left behind when USB is disabled.

An extra configuration fragment can turn USB off with
`CONFIG_LUNA_USB_SERVICE=n` and `CONFIG_LUNA_USB_UPDATE=n`; pass its path through
`-DEXTRA_CONF_FILE=...` for an application build. Devicetree describes physical CDC
instances; disabling only the update feature disables its consumer and handlers,
not the extra CDC node's descriptor/storage. MCUboot remains the independently
built boot image, configured through Zephyr/Sysbuild's native bootloader options.

SMP user group 64 is **Luna update v1**:

| Command | Operation | Contract |
| --- | --- | --- |
| 0 | Read | Identity, serial, boot session, program state, progress, usable capacity, clocks/watchdog/reset diagnostics |
| 1 | Write | Prepare: `serial`, `session`, `size`, binary 32-byte whole-file `sha`; latch Shutdown |
| 2 | Write | Activate complete slot-1 image after SHA256 and protected hardware-class checks |

Native group 1 upload is allowed only after Prepare and SAFE, only for image 0
and the slot-1 area. The first chunk must carry the prepared file SHA/size.
The host explicitly sends `upgrade=false`: equal versions may always be uploaded.
Native `CONFIG_IMG_ENABLE_IMAGE_CHECK` is disabled because its identical-secondary
image shortcut skips writing and does not follow the normal completion hook.
Instead, activation uses Zephyr `flash_area_check_int_sha256` with a fixed 512-byte
read buffer and the prepared complete-file SHA256. Every reinstall writes anew;
there is no implicit resume/skip shortcut and no weakening of MCUboot validation.
Received bytes alone are not success. Activation verifies the complete file
again and MCUboot independently checks its signature/class. A test image is
confirmed by the application's existing successful-start policy. The host checks
serial, a new boot session, expected version AND active/confirmed native image
hash after restart, including when reinstalling an identical image.

The unchanged 64/480/480-KiB layout has ample room. The upload limit is 475,136
bytes, conservatively reserving complete first and last 8-KiB sectors for swap
offset and trailer/status. Generic trailer-flag offsets alone are not a complete
swap-space reservation.

SAFE timeout is 60 seconds without forward upload progress, configurable by
`CONFIG_LUNA_UPDATE_IDLE_TIMEOUT_MS`. Identity polling does not extend it.
There is no overall Shutdown timeout. Timeout/activation resets are serialized
against SMP operations and never intentionally interrupt an erase/write call.
Required SAFE maintenance and watchdog supervision remain scheduled; MCU flash
stall timing still requires target qualification, not assumptions based on SAFE.
L260007 uses CTIMER hardware periodic reload, not a rearmed absolute alarm: an
IRQ-masked flash operation must not leave the next match behind the counter and
stop the PLC clock. Missed hardware ticks are never replayed into `cLuna::ms()`.
SMP status exposes `uptime_ms` (Zephyr), `plc_ms`, `watchdog_feeds`, `idle_ms` and
`reset_cause` (Zephyr HWINFO reset bits), making stalls and reset provenance visible.

## Host usage

### Obtain a signed application file

The monitor entry is a collapsed **Firmware update** section at the bottom of
**System**, not a top-level tab. Its local file chooser stays available even
when no update port was configured; preview and transfer still require the
separate application SMP port. The panel explains this distinction in English
and German. Selecting a file alone performs no MCU operation.

The web expert policy uses the global footer toggle, not a separate update
checkbox. All pages in the current browser document share `expert-mode.js`.
Expert mode starts off after each page reload and is retained when changing
System/project tabs. The header becomes lilac while enabled; the footer offers
the corresponding disable action. Any toggle invalidates an existing update
preview locally, including a pending preview request, so a new preview is
required before starting. A transfer already started is not cancelled.

L260007 laboratory CAL/EEPROM controls and the editable temperature-offset
panel are hidden and disabled outside expert mode. Measured values, the graph
and the displayed stored offset remain visible. Switching mode does not send
device commands: it neither switches CAL off nor stops an EEPROM operation.
Re-enable expert mode to operate CAL. This is a UI convenience, not an access
control or authentication mechanism; server/firmware checks remain authoritative.
Other project pages share the same mode but their controls are not reclassified
automatically.

For L260007, run in the workspace:

```sh
./luna.py build L260007_V40 MCXA156_0 full
./luna.py export-update build/C0_M33F/zephyr/zephyr.signed.bin --output thermosensor.signed.bin
```

Native Zephyr/MCUboot signing is already part of this full build. The configured
private key must match the installed bootloader. It is git-ignored; obtain it
from the project maintainer if unavailable. Do not generate a replacement key
just to complete an update build. Alternatively obtain the ready signed BIN
from the firmware supplier.

`export-update IMAGE --output NEW.bin` verifies the existing image with the
repository's L260007 development public key and copies its exact bytes. It
prints project, version and SHA256. `--public-key TRUSTED.pem` selects another
trusted verification key; it does not change the web monitor's trust mapping.
Paths are workspace-relative unless absolute. Output must not already exist.
The command neither signs arbitrary files nor flashes a device and does not
copy the bootloader, keys or a combined production image. Target compatibility
is checked separately by the update preview. Use the application signed BIN,
not ELF, HEX or the combined factory image.

After changing Python CLI/server code, restart the Python monitor to load it;
reload the browser for frontend changes. No firmware flash is required for
these host-side changes.

Use stable `/dev/serial/by-id/...` paths for the two USB interfaces. The USB
interface strings distinguish `Luna Debug` and `Luna SMP Update`.

```sh
./luna.py monitor DEBUG_PORT --update-port SMP_PORT
./luna.py update SMP_PORT zephyr.signed.bin --public-key TARGET_PUBLIC_KEY.pem
./luna.py update SMP_PORT zephyr.signed.bin --public-key TARGET_PUBLIC_KEY.pem --apply
```

Without `--apply`, CLI update only inspects. Expert project/downgrade policy is
enabled with `--expert`; hardware/layout/signature failures cannot be overridden.
For `luna.py update`, relative image/key paths are workspace-relative; absolute
paths are accepted. The standalone Python module uses its working directory.
The web monitor uses the repository's trusted L260007 development public key,
not a key supplied with the upload. Other target trust mappings remain future
work. Its single update actor stages at most one immutable 2-MiB file and binds
an unpredictable preview token to file, target, session and expert choice.

`GET /api/v1/update` returns cached actor status, without device I/O.
`POST /api/v1/update/preview` takes a raw BIN body (optional `X-Luna-Expert: 1`).
`POST /api/v1/update/start` takes JSON `{"token":"..."}`. Both return 202 for
accepted actor work, not success. Same-origin guards apply; HTTP handlers never
open the update UART. The service remains loopback-only, not network-authenticated.

Remaining qualification includes transport disconnect/flood handling, runtime
flash timing, interrupted swaps, wrong-image rejection on hardware and M4 host
supervision before adapting this service to other targets.

## Image identity format

The MCUboot header is authoritative for firmware version. Native protected TLV
`IMAGE_TLV_UUID_CID` (0x75) is the hardware/layout class. Protected custom TLV
0x00a0 contains UTF-8 JSON schema 1, with the fields in
`src/boards/luna/L260007_V40/update-identity.json`. That manifest currently binds
this one application to its hardware. A future application on the same hardware
uses the same hardware fields/CID with its own application fields.

The current inspector deliberately supports only plain unpadded SHA256 /
RSA2048-PSS images with key hash, CID and Luna metadata. Unknown suites, extra
TLVs, combined images, absent metadata and invalid structure fail closed until
explicitly supported. No filename determines compatibility. Without a configured
trusted public key it reports inspection only, never update eligibility.

CID enforcement rejects older images lacking this identity. Provision the new
bootloader and a matching newly signed application together. The existing key
is not rotated. Bootloader identification presently consists of a UART startup
log, not a queryable recovery service. Runtime SMP reports MCU identity/status;
an unbootable application requires MCU-Link, by design.

## Qualification checklist

- All three existing application builds after the mandatory API change.
- Normal/early shutdown, emergency preemption, repeated and simultaneous requests,
  long shutdown, SAFE output publication, driver continuation and main-policy
  suppression; no stopping inside a partial cycle.
- Disconnect/no host/slow host/flood/malformed input on both monitor endpoints;
  RAM, stack, queues, interrupt load and scheduler deadlines under sustained load.
- Wrong hardware, same CPU/wrong board, project override, downgrade, wrong key,
  corrupt/truncated/oversized image, unknown metadata, duplicate transaction.
- Disconnect and power failure during reception, erase, swap and confirmation;
  never infer success from disappearance of a serial port.
- Update activation reset, update inactivity reset, old-image fallback and no
  automatic return from a still-running physical shutdown after cable loss.
- Web reload, stale preview/device replacement, current-version unknown, origin
  checks, upload bounds, temporary-file cleanup and no mutations on GET.
- EEPROM electrical zero and DeltaT unchanged across successful and failed updates.

## Historical foundation results and test limitations

The runtime API integration built successfully for L260007 MCXA156, L260009
MCXE31B and L260009 i.MX8MM M4. The L260007 full Sysbuild also built with native
CID checking. Before application USB integration, its bootloader used 47,444 bytes of 64 KiB;
the application used 105,644 bytes of flash and 39,504 bytes of RAM. Current USB
resource measurements are in the revision 14 report. Four selected C++ host targets and
27 Python tests (6 image, 17 thermocouple, 4 offset) passed. The real generated
signed image also passed the new inspector against the existing public key.

The existing `luna_thermocouple_monitor_test` in the Monitor host suite predates
the laboratory CAL protocol, still sends the removed old calibration command,
and lacks a GPIO shim required by the current implementation. It cannot be
counted as passing. The new lifecycle and image-inspection tests are separate;
do not hide that pre-existing test gap by disabling assertions or fabricating a
successful legacy command.
