# L260007 thermocouple laboratory zero monitor

Firmware revision **12**, MCUboot image **0.1.1+12**, application identity
`0x26000740`. The immutable RS-485 receiver prefix remains `L260007_V40-6-`.

## Laboratory workflow

Start `luna.py monitor <UART> --open-browser` and open **Thermoelement**.
The bridge is the only UART owner. The tab shows ADC/INA output in mV,
temperature history, display-only linear trend and residual noise.

Only calibrate with an externally shorted input or a thermocouple whose tip
and board connector are at the same temperature. The on-board TS5A3159 alone
does not guarantee zero thermoelectric voltage because its resistance is finite.
Input bias and output REF are different: the soldered 2.048 V input bias is
not separately measured by the ADC.

1. Enable CAL and wait for device confirmation and the settling interval.
2. Press **Nullpunkt ins EEPROM schreiben** beside CAL.
3. The MCU collects ten NEW consecutive one-second ADC means AFTER the command.
   The tab shows count and running mean. Neither history nor prior live data
   participates, and the browser never sends an arbitrary zero voltage.
4. The MCU writes the mean to the inactive EEPROM page and reads it back.
   Only verified data updates the active RAM zero and calibration revision.
5. Disable CAL to resume temperature measurement after settling.

CAL alone never writes EEPROM. Explicit CAL commands abort any active collection.
Invalid/out-of-range ADC samples, skipped seconds, loss of monitor heartbeat or
host-session change abort without a write. No automatic retry or periodic
calibration exists. Failed EEPROM verification retains the active RAM value;
as before, a write followed by a read failure can have uncertain persistence
until the next startup reads both slots.

CAL is inactive at startup. Loss of host interest/session releases it (heartbeat
timeout defaults to 3000 ms). Browser closure alone need not stop the Python
bridge heartbeat. GPIO failure is reported; a failed disconnect release is
retried by Processing. Confirmation reflects GPIO driver success, not electrical
switch feedback. Temperature/history/RS-485 publications are suppressed during
CAL and until three MCU second boundaries after switching. Voltage diagnostics
continue during settling. Each diagnostic sample must have a newly observed
ADC update; an old averaged value cannot be counted twice for the zero.

The reference-temperature input, inverse calculation, red preview and previous
preview/save HTTP endpoints have been removed. UART command 0x10 is rejected.
The former cINA351 one-value calibration setter has also been removed.
Existing saved EEPROM calibration remains readable; flashing does not recalibrate.

## Separate temperature offset (revision 12)

The calibrated electrical output zero U_Cal and the temperature correction are
independent EEPROM settings. The temperature offset defaults to **0 K** when no
valid offset record exists. Startup never writes the default, and re-flashing
preserves a previously stored offset. Allowed range: **−20 to +20 K**, finite
values only. The web input uses 0.01 K steps; positive raises, negative lowers
the reported probe temperature.

The binary Python Monitor stream and its one-/ten-second records retain the
actual ADC voltage, TMP117 temperature and uncorrected conversion moments.
Offset status is transmitted separately. Python exposes both the raw fit mean
and corrected mean; drift and noise are invariant under this constant offset.
The browser displays the stored offset explicitly and calculates:

```text
T_live = T_ref_actual + type_J_delta(U_Thermo) + offset_K
```

Current and previous interpretation curves include their respective offsets;
the red dotted board curve remains the actual TMP117 value. Changing the offset
reinterprets retained history; it does not modify or re-save raw records.
U_ADC, U_Cal, U_Thermo and electrical delta-T stay unchanged.

The legacy 72-byte master telegram remains format V6. **Only XB changes**:
`XB = actual_TMP117_temperature + offset_K`. XC and XD are unchanged and retain
their polynomial consistency. Thus the unmodified master computes the same
corrected temperature as the Python UI, including its dewpoint threshold input.
XB must now be understood as a corrected cold-junction estimate, not the raw
board temperature. No master firmware or telegram format change is required.

Use the separate Temperature offset form below electrical calibration. Saving
requires a fresh compatible offset status and live measurements, CAL off, and
no active/pending calibration. It never starts CAL or changes U_Cal. The MCU
also checks host session, expected offset revision, value range and settling,
and changes its active RAM offset only after EEPROM readback verification.
HTTP acceptance alone is not a success indication. Timeout/failure is shown
without automatic retry. A write followed by failed readback has uncertain
persistence across restart; read the device's reported value again.

### Batch retrofit procedure (50 returned sensors)

1. Record the sensor's hardware serial number and physical unit identification.
   Perform the agreed electrical modifications separately; this software change
   does not qualify the modified circuit.
2. Flash the signed revision-12 application using the existing bootloader
   procedure without erasing EEPROM or unnecessarily replacing MCUboot.
3. Restart the Python monitor and reload the browser. Check project/serial
   number and firmware version before each unit. Verify initial offset 0 K
   on a previously unconfigured unit; existing offsets are deliberately retained.
4. Perform the electrical laboratory zero calibration under a known physical
   zero condition, wait for EEPROM readback confirmation, then disable CAL and
   wait for fresh normal measurements.
5. Compare with the calibrated reference thermometer after thermal settling.
   Set the per-unit temperature offset in the web form and explicitly save.
   For an already applied offset: `new_offset = old_offset + reference - T_live`.
   A common offset is appropriate only if the reference experiments support it.
6. Verify the saved/read-back indication and displayed offset. Power-cycle the
   sensor and check that **both U_Cal and the temperature offset** persist.
   Compare the master reading with corrected T_live; TMP117 raw temperature
   need not match either.
7. Log serial number, firmware version, U_Cal, offset, reference measurements
   and the result of the operational dewpoint-release test. Move to the next
   sensor only after this check; never assume another unit's values apply.

The offset POST includes the browser-observed bridge ID and device generation;
the bridge rejects a stale view after a detected sensor/session change. The UI
resets an unsaved offset draft on such a change. This guard supplements, not
replaces, checking the physical unit's serial number.

## Observation and history

The measurement table and chart are stacked ahead of laboratory calibration,
with a third explanation column and minimal spacing. The optional Compact
checkbox restores side-by-side layout at desktop widths (1000 px and above).
The shared header has identical layout across all tabs and the chart height
adapts to the viewport. Table cells have 7 px vertical padding. Browser regression
checks both panels fit in WQHD (2560×1440), 4K (3840×2160), and a 1920×1080
CSS window representing scaled 4K. The former 1366×768 target is retired. Normal
"Live-Temperaturmessung" status text is omitted; CAL, missing data and error
notices remain. Drift has its own table row; noise appears in delta-T's
explanation column as "Measurement noise: … K*" with four decimal places,
without a ± prefix. Explanations are starred footnotes at the bottom. These are
30-live-second statistics, not guaranteed accuracy or delta-T uncertainty;
the EEPROM collection remains ten new seconds.

The complete monitor UI supports German and English according to browser
language preferences, with English fallback. Texts live in separate JSON
catalogs; see [Localization](web-interface.md#15-delivered-thermocouple-layout-and-localization).

The compact table displays U_ADC (INA output), U_Cal (stored output zero),
U_Thermo = (U_ADC - U_Cal) / 30, ΔT from the type-J polynomial, T_ref (TMP117
board temperature), T_live = T_ref + ΔT, drift and residual noise. Voltages
in mV and temperatures/differences use two decimal places for display only;
U_Thermo is displayed in µV with no decimal places (mV × 1000); internal
calculation and EEPROM precision are unchanged. U_Thermo/ΔT share a highlighted
group. During CAL they describe the electrical zero residual, not probe
temperature; unavailable board/live temperatures and stale statistics show —.
The redundant mean-temperature card and duplicate ADC display were removed.
Checkboxes toggle current/previous calibration and board-temperature curves
independently, with autoscaling based only on visible curves. The board curve
is enabled by default and uses the recorded TMP117 values directly (live and
ten-second historical means), independent of calibration, on the same °C axis.
It is a thin red dotted line; history retains the same 45% transparency.
All curves may be hidden; the previous
curve control is disabled until a previous calibration is available.
Chart temperature-axis labels use two decimal places, with space measured
to fit the labels. Curve coordinates retain unrounded converted values;
table rounding never feeds back into the graph. No smoothing is applied.

The MCU keeps 180 ten-second raw aggregates in RAM (30 minutes); reboot discards
history. The bridge polls every 0.5 seconds and deduplicates by MCU second.
Historical refresh remains every 15 seconds. CAL values never enter history.

Blue shows the current stored interpretation, gray the previous calibration.
Historical segments retain 45% transparency (55% opacity), live segments are
opaque. Display statistics use the latest thirty live seconds, never enable writing,
and do not assess whether laboratory zero conditions are physically satisfied.

The existing A156 type-J approximation is unchanged:

```
u_mV = (signal_mV - zero_mV) / 30
temperature_C = cold_junction_C + u_mV * (19.542 - 0.1652 * u_mV)
```

Each retained record contains sufficient moments A/B/AA/BB/AB/tA/tB for exact
aggregate conversion and display statistics under a changed zero. 274 mV is
only the fixed algebraic basis for these moments, not the actual calibration.

## UART protocol (process 0x80)

Standard Luna Monitor framing, host sessions, sequences and CRC apply.
Capability bits remain 0x47. All integers and IEEE-754 values are little-endian.

| Sub-ID | Direction | Payload |
|---|---|---|
| 0x01 | MCU → bridge | live record, 80 bytes; count 0 unavailable |
| 0x02 | bridge → MCU | empty; request live and all current statuses |
| 0x03 | MCU → bridge | ten-second history record, 80 bytes |
| 0x04 | bridge → MCU | empty; request bounded history scan |
| 0x05 | MCU → bridge | saved-zero state, 20 bytes |
| 0x06 | MCU → bridge | CAL/voltage state, 20 bytes |
| 0x07 | MCU → bridge | laboratory collection state, 24 bytes |
| 0x08 | MCU → bridge | temperature offset state, 20 bytes (revision 12) |
| 0x11 | bridge → MCU | uint32 request_id, uint8 enabled (0/1) |
| 0x12 | bridge → MCU | uint32 expected_revision, expected_CAL_request_id, request_id |
| 0x13 | bridge → MCU | uint32 expected_offset_revision, request_id; float offset_K (revision 12) |

0x05: float zero_mV; uint32 revision, result, request_id, latest_valid_second.
Result: 0 initial, 1 saved/readback verified, 2 legacy rejection, 3 EEPROM failure.

0x06: uint32 sample_second, enabled, result, request_id; float voltage_mV.
Result: 0 initial, 1 applied, 2 rejected, 3 GPIO failure. NaN voltage unavailable.

0x07: uint32 request_id, result, count, target, ready; float mean_mV.
Target is 10. Result: 0 idle, 1 collecting, 2 saved/readback verified,
3 aborted/rejected, 4 EEPROM failure. Mean is NaN before the first sample.
Ready requires CAL, settling complete, a current valid ADC sample and active
matching host interest. Duplicate/old sequences and obsolete CAL/revision
requests cannot start a new collection. Concurrent start commands are ignored
while collecting. Old firmware without 0x07 leaves the write button disabled.

0x08: float offset_K; uint32 offset_revision, result, request_id, host_session_id.
Result: 0 initial/current state, 1 saved/readback verified, 2 rejected,
3 EEPROM failure. Published with each 0x02 poll and after an offset command.
The bridge matches both request and host before confirming its own write.
Old firmware without 0x08 remains viewable with offset 0 K and a visible
unavailable-status notice, but offset writes are disabled. The existing 0x47
capabilities and all old payloads are unchanged; the fresh 0x08 response
identifies support for this additive operation.

Record: uint32 end_uptime_seconds, count; nine doubles signal_mV, board_C,
A, B, AA, BB, AB, tA, tB. Count is 0, 1 or 10.

## Ownership and persistence

FastRun only copies the bounded command mailbox. Processing owns CAL,
collection, history and EEPROM. Borrowed GPIO/EEPROM/manager objects live for
runtime; no runtime allocation. Ten-second mean storage is fixed-size.
The collection core is in cLaboratoryZero.hpp with host regression tests.

Two alternating 16-byte pages at addresses 16 and 32 contain magic 0x3743544c,
revision, float zero, two reserved bytes and CRC16 over bytes 0..13.
If neither page is valid, startup reads the legacy float at address zero and
falls back to 274 mV if invalid. Startup never writes defaults.

Temperature correction uses separate 16-byte pages at **48 and 64**:
magic 0x464F544C, uint32 revision, float offset_K, two reserved bytes, CRC16
over bytes 0..13. Select the newest valid revision with wrap-aware comparison.
Save to the inactive page, read back and verify before selecting it in RAM.
The electrical pages at 16/32 and legacy address 0 are never changed by offset
operations. Invalid/blank offset records default to 0 K; EEPROM read I/O errors
fail setup rather than silently loading a presumed correction.

## HTTP

- GET /api/v1/thermocouple: cached observation, CAL, laboratory and EEPROM state.
- POST /api/v1/thermocouple/cal: boolean enabled; explicit switch.
- POST /api/v1/thermocouple/zero: empty JSON object; explicit new collection.
- POST /api/v1/thermocouple/offset: JSON `offset_k`, `generation`, `bridge_id`;
  the latter two come from a fresh GET /api/v1/thermocouple.
- Former /preview and /save operations are rejected.

Commands check online identity, freshness and readiness at enqueue/transmission;
the MCU independently enforces its guards. HTTP 202 means sent, not persisted.
The UI waits for the device result. Unknown outcomes expire without retries.
Cross-origin mutation requests are rejected. Restart the Python bridge after
updating and reload the browser.

## Verification

Revision 12 was built and signed on 2026-09-08; **not flashed** in this change.
The host EEPROM tests cover defaults, reload, invalid values, torn writes,
write/read failures and preservation of the electrical calibration region.
The existing master receiver is tested unchanged with corrected XB and
identical XC/XD. Python/browser tests exercise independent raw data, explicit
confirmation, stale/session guards, both languages and WQHD/4K layouts.
Real EEPROM power-cycle/power-cut and all 50-unit hardware qualifications remain
operator-controlled tasks.

Revision 11 was built/signed and flashed successfully on 2026-09-07 via MCU-Link
I3O0AJVK1NDQQ, using the primary signed image at 0x10000 without mass erase.
17 Python tests and the simulated browser workflow passed. The laboratory mean
host test passed. No real CAL/EEPROM calibration was initiated and the Python
server was not restarted by this change; hardware EEPROM qualification remains
operator-controlled.

Host tests cover ten-new-sample mean, duplicates, gaps, invalid ADC values,
abort, backend freshness/readiness, removed endpoints, history/statistics and
a real browser using a simulated MCU. The actual laboratory EEPROM write must
be qualified with the operator's known zero condition.

### Hardware qualification, 2026-09-06

Revision 9 was built and flashed through MCU-Link serial `I3O0AJVK1NDQQ`,
using the signed primary-slot image and `--no-erase` to preserve MCUboot.
It restores the explicit `main()` entrypoint: without it Zephyr's weak empty
main linked successfully but never started Luna. A regression test covers
this omission. MCXA156 FATAL deadlines now use `SystemCoreClock` for DWT;
the 1 MHz Zephyr OS timer frequency is not the CPU-cycle frequency.

SWD inspection confirmed application setup, live ADC/TMP117 measurements,
UART TX activity and successful watchdog feeding. Factory UID bytes were
`7A9E9C7C6BD32A94375EFD83A70743B2`. These checks do not establish temperature
accuracy. No calibration value was written.

UART reception on ttyUSB0 was established after the operator checked the
wiring. The live record, retained history, factory identity and watchdog
statistics were received by the Python bridge. CPU load initially read nearly
100%: this MCXA156 clock setup does not support the E31B assumption that DWT
delta excludes idle time. Revision 9 enables Zephyr CPU_LOAD idle hooks and
uses their atomic snapshot for load accounting (approximately 12% observed).
Syscall tracing is disabled because its generated flash macros collide with
the NXP ROM API. Scheduler task timing still uses DWT independently.

Debugger-context manipulations caused stack/lockup faults and misleading
reset observations. They are not accepted as reset qualification. Instead a
separately linked, temporary qualification module executed two injections
without a connected debugger: `k_oops()` at 10.2 s, then an IRQ-disabled WFI
stall at 10.2 s after reboot. A RAM-only retained marker advanced through
both phases. UART session changes were 13.671 s and 16.624 s apart, respectively;
subtracting the 10.2 s trigger and about 0.5 s boot overhead matches the
configured 3 s FATAL cooldown and 6 s hardware watchdog. The final phase
reported both injections completed. Measurements resumed after each restart.
The WWDT driver required no timeout scaling change.

The normal image was restored afterward; its ELF contains `main` and no
qualification symbols. Signed image SHA-256:
`1245976be92cf2926d953a6871d9db3dbecb4ee22c9cc85bdd19ede05d9f0b5a`.
Live sustained-operation and browser observations are recorded separately;
EEPROM write/power-cut qualification still requires an agreed reference/test.
