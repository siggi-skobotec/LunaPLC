# Generic Luna.py monitor and project adapters

Status: implemented first generic shell; no runtime plugin download/discovery.

## Page and ownership

`scripts/luna/web/monitor.html` is the always-available System page. It does not
require L260009 or even an attached target. It displays connection state,
LunaPLC version, Zephyr version, project name/numeric ID, firmware version and
Build-ID, a compact timing indicator, CPU/RAM and booked interface counts.
Unknown or stale metrics are explicitly unavailable, never invented zeroes.
Detailed health/runtime/panic records remain behind an expandable detail view
and in the unchanged machine-readable API.

The user-supplied `luna_banner.png` is served unchanged through an allowlisted
asset route. CSS limits its height/width and fades its lower portion into the
background. No generated derivative or external image service is required.

`monitor_projects/l260009.py` contains the project-specific sensor/CAN decoders,
command map, polling description and tab descriptor. The explicit registry in
`monitor_projects/__init__.py` maps known numeric application IDs to adapters.
The first adapter uses the existing bridge state/locking helpers; it never owns
serial I/O. `web/l260009.html` holds the project's controls, sensor reports and
CAN diagnostics. The generic page mounts its content directly in a Shadow DOM
when selected, with `l260009.js` providing scoped handlers and polling cleanup.
There is no iframe, fixed-height project viewport or second vertical scrollbar.
The outer document alone scrolls; `scrollbar-gutter: stable` avoids width jumps
as status text wraps. The CAN search/recovery section follows the sensor and
controller tables. Both views read the same RAM cache.

CPU and RAM show a primary percentage and a labelled progress bar; peak CPU
and free KiB are secondary text. The banner fades only over its final 28 percent,
and the page heading starts slightly higher over the darkened lower edge.

`GET /api/v1/tabs` returns `{api_version:1,data:[...]}` with allowlisted
`id`, `label`, `page` entries. Currently zero or one project entry is emitted,
only for a supported application and advertised Process 128. System is implicit
and always present. A project/session change removes an inapplicable tab.
No MCU-provided filename, Python module or JavaScript is executed. Additional
generic service/project adapters can extend this registry and shell later;
multi-plugin dispatch and simultaneous active-detail interests are not promised
by this first revision.

## Generic compatibility versus project capability

The bridge accepts the supported LunaPLC wire codec independently of the
application ID. It can therefore read common Core/Health/Runtime data for an
unknown project. Unknown LunaPLC wire versions remain incompatible and passive.
Only a known project enables its decoder, periodic project requests and commands.
Mutating endpoints still check the advertised process and online state. The
bridge selects the known project's active process, or Core for an unknown one.
Per-browser focus arbitration is still not implemented; HTTP reads never
increase the UART publication schedule.

The generic shell does not automatically equip every historical firmware with
a monitor. Each target must configure a diagnostic UART and the common Luna
monitor services. Targets lacking them show an unavailable/disconnected page.
The E31B role supplies all new metadata; other roles can adopt the same public
setup contract without including any L260009 presentation code.

## Identity and resource provider

The additive MCU/watchdog capability and M4 adoption are specified in
[MCU platform and watchdogs](../development/mcu-platform-and-watchdogs.md).
New capability-v1 images report image-heap RAM statistics through the MCU API,
not heap-free bytes against whole SRAM. The page labels the measurement scope.

Core's additive metadata capability is `system_metadata` (bit 4, `0x10`).
The bridge requests metadata once per target generation/serial open after this
capability appears in the manifest. Old Core identity responses remain byte-for-
byte unchanged. Old targets without the capability receive no new request.

- LunaPLC version comes from the common `src/config/luna_version.hpp` constants
  used by the Core heartbeat.
- Project name, numeric ID and Build-ID retain the existing identity contract.
- Firmware version is supplied by `sLunaMonitorIdentity::firmware_version`;
  E31B uses its existing `LUNA_FIRMWARE_VERSION` definition.
- Zephyr version comes from the compiled `KERNEL_VERSION_STRING`, not the host's
  Python environment or a guessed repository version.
- Build-ID means firmware build identity, not MCU UID, flashing-session ID or
  a post-flash checksum verification. The current E31B build retains its source-
  derived build identifier; no new version is fabricated from it.

`sLunaMonitorSystemSetup::resource_provider` returns fixed UART/I2C/CAN counts
from the owning application/hardware layer. Its context has system lifetime;
it runs in Processing and must neither allocate nor wait. `UINT16_MAX` means
unknown and decodes as JSON null. A missing provider therefore does not claim
zero booked resources. Counts describe successfully booked/initialized physical
interfaces, not namespace aliases, configured-but-unused Devicetree nodes,
attached devices or online sensor count.

E31B counts booked thermocouple, debug and DeSAB UART objects and successfully
initialized NOx CAN endpoints. Its role does not initialize I2C, so that count
is explicitly zero. This provider does not impose booking policy on the generic
Device Registry. Future interface categories require a versioned extension.

CPU and RAM use heartbeat validity flags and fresh heartbeat metadata. CPU is
displayed as average/peak percent. RAM displays the reported free bytes against
the provider's total usable SRAM denominator; measurement quality remains the
provider's responsibility. Neither value is derived from Python process usage.

## Timing indicator

The bridge owns the classification so browser and automation see identical
results in `diagnostics.timing_status`. The result contains `level`, `reason`,
`window_s:60` and `frequent_extensions:3`.

| Level | Rule, highest severity wins |
|---|---|
| red | Panic/FATAL; at least three new extended Main cycles in the observation window; evidence of a further additional Main frame |
| orange | A new extended Main cycle or currently active Main recovery |
| yellow | New budget/phase overruns, missed ticks/FastRun, PIT overrun or service-gap indications |
| green | Fresh supported timing data, at least two observations and none of the above |
| unknown | Missing/stale health or insufficient/unsupported observations |

Further-frame evidence is growth of third/fourth-frame completion counters,
more dropped Main frames than extended cycles in the window, or active recovery
with at most three frames remaining in the current five-frame policy.
Orange means the first additional 10-ms frame; red means a further additional
frame or frequent extensions. These colors do **not** change the scheduler's
existing five-frame FATAL threshold or choose a new machine safety policy.

The bridge keeps at most 64 health snapshots, selects those received within
60 seconds and compares cumulative counters. Classification is sampled at the
existing health cadence (about 2 s), not exact per-event MCU timing. Cumulative
counter changes straddling a window boundary can be classified conservatively.
The initial sample is a baseline: historical boot counters do not permanently
make a new monitor session red. A target-generation change clears the window.
Missing fields cannot establish green; host GET frequency never adds samples.
Once an event ages out, the indicator can return to green without resetting MCU
counters. Panic remains red until a new target generation clears its record.

## Verification and deployment

Host tests cover an unknown application using the supported codec, metadata
length/schema/resource-null decoding, generation clearing, all five indicator
states, existing project command/decoder behavior and parallel HTTP access.
The E31B target must compile after changes to the public setup/wire contracts.

Restart the Python bridge after updating Python files. Existing firmware can
still use the generic page but lacks new metadata fields until its updated
image is flashed. Updating Python/HTML does not itself authorize or perform a
firmware flash, Git commit or release. Check the worktree and any project image
licensing separately before publishing a final repository version.
