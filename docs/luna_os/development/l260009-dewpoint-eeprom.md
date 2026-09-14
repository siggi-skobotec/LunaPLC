# L260009 E31B: persistent NOx dewpoint threshold

Implemented 2026-09-06 as a small project-local configuration store, not the
future generic EEPROM/MemArena API. M4, DeSAB batches and PHP are unchanged.

## Hardware and ownership

Zephyr initializes and exclusively drives LPI2C0, 100 kbit/s, PTD14=SCL,
PTD13=SDA. The M24C01 is at **7-bit address 0x54** (E2=1, E1=E0=0),
128 bytes, 16-byte pages, 8-bit memory address, 5 ms programming cycle.
WC is wired to ground; external pull-ups are required.

The bidirectional SIUL2 pinmux combines each pin's NXP `_O` and `_I` encoding
into one configuration with both input/output enabled. Separate groups would
overwrite that pin's MSCR. MCXE31x does not have pad open-drain configuration:
LPI2C supplies pseudo-open-drain. See MCXE31x RM Rev.2, SIUL2 integration and
Table159 (UTEST), in the supplied NXP reference manual. The platform's
`uniqueId()` reads the eight NXP-programmed bytes at **0x1B000040..47**, in
increasing address order; zero/all-FF identities are rejected. It never writes
UTEST. Other MCU adapters currently report unsupported through this API.

M24C01 properties follow the [ST datasheet](https://www.st.com/resource/en/datasheet/m24c01-w.pdf)
and Zephyr's local `atmel,at24` binding. No separate EEPROM driver is introduced.

## Six-byte storage contract

| Offset | Type, little endian | Meaning |
| --- | --- | --- |
| 0..3 | uint32 | `crc32_ieee()` of the eight MCU UID bytes |
| 4..5 | int16 | global dewpoint threshold, integral degrees Celsius |

Valid values are **30..500 inclusive**. Default is **140 °C**.
At boot, a matching marker and valid value are loaded without writes. A wrong
marker or invalid value initializes 140: write/read-back value first, then
write/read-back marker if required. EEPROM/device/UID failures use 140 in RAM,
set `persisted=false`, and retain an error and failure count; they do not make
EEPROM availability a boot/FATAL dependency. A later explicit save may retry.

Runtime changes use the existing fixed FastRun-to-Processing mailbox (16 slots,
15 usable, shared with sensor commands). The packet handler only validates and
copies. Processing performs at most one EEPROM save per Main cycle. A verified,
unchanged value does not wear the EEPROM. A changed value becomes active only
after successful write and read-back. Failures preserve the previous runtime
value and clear persistence certainty because storage may have changed partially.
No automatic background retries and no write on monitor polling.

The UID CRC is an initialization/MCU-binding marker, **not a data checksum**,
authentication or atomic transaction journal. A power failure can leave another
in-range value which the next boot accepts. This limitation is intentional for
the requested small implementation; future persistence must use a versioned,
CRC-protected transaction format. Moving the EEPROM to another MCU resets the
threshold to 140. A 32-bit CRC collision is also possible.

The existing release comparison remains `temperature > threshold`, not `>=`.
Per-sensor `Over` remains independent. Changing the threshold is not a command
to reset a sensor or revoke an already latched DRWReady release.

## Bounded waiting and timing exception

The user explicitly allows rare synchronous saves to exceed the normal
Processing budget. This does **not** suppress scheduler overrun measurements,
pause PIT/UART service, change the five-frame FATAL policy or feed the watchdog.
FastRun on the same cooperative thread can be delayed until the callback returns.

Upstream `i2c_mcux_lpi2c.c` waited indefinitely for completion. The E31B CMake
adapter creates a build-local, SHA-guarded copy with 2 ms controller-lock and
per-message completion waits. Timeout disables peripheral interrupts, aborts
the transfer and clears the completion semaphore in a short IRQ critical section;
no bus/programming wait is inside that section. NXP SDK `I2C_RETRY_TIMES=16000`
also bounds its polling loops. External Zephyr/SDK files remain unchanged.
Upstream driver changes deliberately stop the build pending review.

AT24 still has its 5 ms ACK-retry window, and can perform a final attempt after
that window. This is **not a hard 5 ms end-to-end limit**: programming, I2C
transactions, tick rounding, scheduling and read-back add overhead. Boot or a
save after failed initialization can write both value and marker. The EEPROM
driver mutex has one exclusive owner in this role and cannot be contended by
another application consumer. Do not add another consumer without reviewing
this assumption. IRQ starvation remains a system watchdog case.

`write_attempts` counts physical write calls (including failures; initial
provisioning normally two), `failures` counts failed logical operations,
`last_error` is zero or negative errno, `maximum_us` is the largest complete
setup/save wall time since boot. Read-back mismatch is `-EIO`; no valid UID is
`-ENODATA`. Maximum timing includes boot, unchanged saves and failure paths.
Host tests use a simulated clock; actual hardware timing requires qualification.

## Monitor wire extension

Process **0x80** advertises additive capability **0x40** (`persistent_settings`),
making its current manifest bits 0x47. Existing sensor/CAN payloads are unchanged.
Unknown capability bits remain forward-compatible. New clients never send the
extension to firmware lacking the capability.

| Sub-ID | Direction | Exact payload |
| --- | --- | --- |
| 0x06 | host → MCU | empty: request settings snapshot |
| 0x14 | host → MCU | int16 LE threshold, 30..500 |
| 0x05 | MCU → host | 26-byte settings snapshot below |

Snapshot fields, in order (`<BBhIHiIII`):

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | u8 | schema=1 |
| 1 | u8 | bit0=persisted; bit1=has completed command result; others zero |
| 2 | i16 | active threshold °C |
| 4 | u32 | host-session ID of last completed settings command |
| 8 | u16 | sender sequence of that command |
| 10 | i32 | last error |
| 14 | u32 | write attempts |
| 18 | u32 | failed operations |
| 22 | u32 | maximum operation time, µs |

Snapshots are constructed/published non-blockingly in Processing. They are
requested every 2 s by the single Python serial actor, independently of HTTP
readers, and after a set command. A publication queued immediately after a
command can still describe the preceding result; clients must correlate.
Queue overflow/invalid packets use the existing service counters; an absent
result means unknown, not success. Only the latest completed result is retained,
so concurrent writers can supersede observations. There is no result history or
automatic POST retry. Use this endpoint for rare operator changes, not a stream.

See [Luna.py API](../monitor/luna-py-api.md#persistent-dewpoint-settings-e31b).

## Verification

Result for firmware **012-dewpoint-eeprom**: E31B build successful, both native
C++ test executables passed, and all 23 selected Python/HTTP regression tests
passed. No flash, running-server replacement or physical EEPROM test was
performed in this implementation round; browser rendering is not qualified.

Host coverage: initialization/MCU change, valid reload, 30/500 boundaries,
invalid values, no-op saves, missing device/UID, failed write/read-back,
wire lengths and command correlation, cache age, reboot cache clearing,
HTTP validation and transmitted-versus-persisted semantics. Run:

```sh
cmake -S tests/luna_os/Monitor -B /tmp/luna-eeprom-tests
cmake --build /tmp/luna-eeprom-tests
ctest --test-dir /tmp/luna-eeprom-tests --output-on-failure
python3 -m unittest tests.scripts.test_monitor_api tests.scripts.test_monitor_web tests.scripts.test_dewpoint_settings
../luna.py --offline --no-update-check build L260009_V10 MCXE31B_0 C0_M7F
```

Before hardware release: flash explicitly, restart the Python server on the new
source, inspect settings diagnostics, change a value and verify it survives a
power cycle. Test missing EEPROM/stuck bus in a maintenance setup. Compare
`maximum_us` and Runtime/Scheduler counters before/after one write under load.
The implementation build/host tests do not prove EEPROM wiring, pull-ups,
physical read-back, Firefox rendering or MCU worst-case timing.

### Physical qualification, 2026-09-06

Flashed `012-dewpoint-eeprom`, Build-ID
`73cb2c5715de54bc8baedbd656ea8e13`, through MCU-Link Pro. Python monitor on
`/dev/ttyUSB1`, HTTP port 8080. Initially only proactive heartbeats arrived;
MCU inspection showed one erroneous RX byte and zero accepted monitor packets.
The user identified incorrect wiring. Once corrected, two-way communication
resumed. A separate bridge bug (startup metadata requested only once) was fixed
with bounded 2 s retries and regression coverage; all 24 selected Python tests
pass. The updated server was started and left running.

| Test | Observed result |
| --- | --- |
| Boot read | 140 °C, persisted, no error; approximately 900 µs |
| API set 141 °C | Matching host/sequence, persisted; one write, zero failures, maximum 4579 µs |
| Hardware reset | New MCU session; 141 °C loaded, zero boot writes, approximately 900 µs |
| Set unchanged 141 °C | Matching confirmation, still zero writes since reset |
| API set 29 / 501 °C | Both rejected with HTTP 400 |
| Restore 140 °C | Matching confirmation, persisted; one write, zero failures, maximum 4620 µs |
| Second hardware reset | 140 °C loaded and verified, zero writes/failures, 900 µs |

The write produced the expected scheduler timing warning without preventing
normal operation. These are individual wall-time observations, not a worst-case
bound. Debugger attachment disturbed execution and required a clean hardware
reset; those intervals must not be interpreted as a normal-load stability test.
No supply-off/power-interruption or physically disconnected-EEPROM fault test
was performed. Sensor/CAN status publications returned, but the observed sensor
records had no valid temperatures or NOx communication; that is distinct from
the now-working monitor transport.
Final post-reset observation at approximately 25 s: all available monitor
records fresh, eight sensor snapshots, no valid sensor measurements; zero host
CRC/decode errors, UART RX overruns, missed FastRun ticks, PIT service gaps or
scheduler overruns. PIT maximum measured ISR duration 20.788 µs and service gap
106.981 µs. This short observation is not a long-duration load test.
