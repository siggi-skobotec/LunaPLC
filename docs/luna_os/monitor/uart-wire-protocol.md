# Luna Monitor UART protocol

Status: canonical initial wire protocol

## E31B PIT and binary panic extension (2026-09-05)

Health now additionally accepts 160 bytes: at offset 132, seven LE uint32
values: PIT count, service gaps (>150 us), maximum gap cycles, maximum callback
cycles, overruns (>=100 us), maximum tenth callback cycles, DWT frequency Hz.
Runtime remains 82 bytes. Host decoders retain all previously accepted lengths.

Core sub-ID 0x0a is an unsolicited terminal panic frame. It uses the same
magic, length and CRC16 as normal Monitor frames, sequence zero, and requires
no handshake or interest. V1 payload starts with 37 LE uint32 words:
version, transport (0 polling/1 PIT), register-valid flag, Zephyr reason,
Luna code, signed param1/param2, uptime low/high, IPSR, PC/LR/xPSR,
R0/R1/R2/R3/R12, CFSR/HFSR/BFAR/MMFAR, seven PIT words as above,
scheduler-valid, dropped FastRun/Main, extended Main, third/fourth-window
callbacks, last overrun callback/task. This is followed by 32 zero-padded
ASCII build-identity bytes (128-bit source/config hash). Register-valid applies only to the stacked CPU
registers; fault-address validity follows CFSR. Scheduler data is the last
published snapshot, not a traversal of current tasks.

The extension contains source PC (return site of the originating Luna call),
UART count (<=16) and triples instance/RX-loss/hardware-error, CAN-valid bitmap
and four quadruples RX/RX-drop/DRW-TX/TX-error, IRQ count (<=4) and triples
vector/count/maximum-cycles (the four longest available observations).
All fields are LE uint32; total payload <=512 bytes. CAN values are cached in
normal processing; no CAN driver is called in panic. Python retains panic
reports even without normal identity and can symbolize PC/LR/source using the
matching archived ELF. Partial old wire data is resynchronized through CRC.
After discarding old TX data the sender emits a bounded 522-byte zero guard
before the panic frame, ensuring an abandoned maximum-size frame cannot hide
the panic indefinitely in a host waiting for its remaining bytes. The guard is
framing recovery, not a text log. `transport` reports the initially selected
transport; a subsequently stalled PIT can still cause fallback polling.

## 1. Scope

The Luna Monitor UART protocol is a deliberately small binary point-to-point
interface between one LunaPLC target and one monitor bridge. Its first transport
is the target's booked diagnostic `cUART`, normally 115200 baud, 8 data bits, no
parity, one stop bit and no hardware flow control.

It is not a generic network protocol. It provides no routing, broadcast,
multicast, target address, fragmentation, transport acknowledgement or retry.
DeSAB is not encapsulated or partially reimplemented.

The same envelope is used in both directions. A Process ID and process-local
Sub ID define the meaning and permitted direction of each record. Direction and
Sub-ID validity are contracts of the service owning the Process ID, not fields
interpreted by the generic monitor parser or manager. There is no generic
frame-type field.

## 2. Compatibility is the LunaPLC version

The envelope has no independent protocol-version field. The target publishes
its LunaPLC version in every one-second target heartbeat. The bridge selects an
explicitly implemented decoder for that LunaPLC version before transmitting any
command.

Rules:

- LunaPLC version is the authoritative compatibility identity;
- an incompatible Process ID, Sub ID or payload change requires a LunaPLC
  version change;
- an unknown LunaPLC version is displayed as incompatible and receives no
  command;
- application/build identity supplements LunaPLC version but does not replace
  it;
- if a future LunaPLC version must change the envelope itself, it uses a new
  magic signature instead of reinterpreting this one.

## 3. Envelope

All multibyte fields are little-endian:

| Offset | Size | Field | Meaning |
|---:|---:|---|---|
| 0 | 1 | magic 0 | `0xA5` |
| 1 | 1 | magic 1 | `0x5A` |
| 2 | 1 | Process ID | owning Luna/common/application process |
| 3 | 1 | Sub ID | process-local command or publication |
| 4 | 2 | sequence | sender-local monotonically increasing sequence |
| 6 | 2 | payload length | number of payload bytes |
| 8 | N | payload | explicitly documented fixed-width fields |
| 8+N | 2 | CRC16 | low byte, then high byte |

Total frame size is `10 + payload_length`. The length field is 16 bit to keep a
future compatible envelope from requiring another length encoding. It does not
authorize unbounded records: the initial target accepts at most 512 payload
bytes and may configure a smaller limit. Oversize candidates are discarded and
counted.

Frames do not use C string termination. Native C++ layout, padding, enum size
and alignment are never wire-format properties.

CRC covers Process ID through the last payload byte, including sequence and
both length bytes. Magic is excluded so it remains solely the synchronization
candidate.

CRC is CRC-16/CCITT-FALSE:

```text
polynomial:  0x1021
initial:     0xFFFF
reflect in:  false
reflect out: false
xor out:     0x0000
```

## 4. Process and Sub IDs

Process IDs have these initial ranges:

```text
0x00       Luna Core, discovery and flow control
0x01       common system health
0x02       scheduler/runtime diagnostics
0x03       logs and structured Luna events
0x04..0x1F reserved Luna processes
0x20..0x7F standardized Luna subsystem processes
0x80..0xEF application-specific processes
0xF0..0xFE experimental
0xFF       invalid/no active process
```

Every Process ID has its own `enum class` of Sub IDs. A Sub ID has one
documented payload and permitted direction for the matching LunaPLC version.
It is not meaningful without its Process ID. Application-specific meaning is
also qualified by the application identity in the target heartbeat.

`Process ID` is the wire identity. In the C++ architecture, one registered
`vLunaMonitorService` owns exactly one Process ID; the terms are related but are
not interchangeable API fields.

The initial code uses speaking strongly typed values conceptually equivalent to:

```cpp
enum class ecLunaMonitorProcessId : uint8_t {
    core = 0x00,
    system_health = 0x01,
    runtime = 0x02,
    logging = 0x03,
    l260009 = 0x80,
    invalid = 0xFF,
};
```

## 5. Direction and responsibility

Direction plus `(Process ID, Sub ID)` replaces a frame type.

- Host-to-target records are explicit commands or snapshot requests.
- Target-to-host records are state, diagnostics, logs or requested snapshots.
- No generic ACK, NACK, response or error frame exists.
- LunaMonitor validates and routes an accepted host record but does not
  interpret its Sub ID, direction, flags, payload or process semantics and does
  not wait for a process result.
- the manager looks up only the Process ID; an unknown Process ID is discarded
  and may be counted without invoking Luna error handling.
- The service owning that Process ID decides whether and when it publishes a
  target record.
- A command is never retried automatically. Its effect is verified from a
  later authoritative state publication.

When correlation is needed, the process-specific response payload explicitly
contains the triggering host sequence. The target envelope sequence remains a
target-generated monotonic value and is never replaced by a host sequence.

## 6. Sequence and session

Host and target each own an independent global `uint16_t` sequence counter.
The sequence is assigned when a complete frame is accepted for transmission
and wraps from 65535 to 0.

Within one sender session:

- equal sequence: duplicate;
- modular delta `1..32767`: newer;
- modular delta `32768..65535`: older;
- a forward delta greater than one: accepted gap/loss indication.

The target heartbeat contains a `session_id` which changes on every boot. A new
session invalidates host caches and all prior target sequence comparisons. The
host starts a new outbound sequence domain whenever it opens a new serial-owner
session and identifies that domain with `host_session_id` in its heartbeat. A
service comparing or coalescing commands uses `(host_session_id, sequence)` and
shall not apply a stale retained command merely because its numeric sequence
appears newer after reconnect.

Session IDs are continuity markers, not authentication tokens. Their generators
are target/bridge implementation details and have no cryptographic requirement;
they only need to distinguish a new boot or newly opened serial-owner session
from the preceding session in normal operation.

Sequence detects gaps, duplicates and reordering. It does not provide delivery
or execution acknowledgement.

## 7. Core Sub IDs

Initial Core Process (`0x00`) Sub IDs are:

```text
0x01 TARGET_HEARTBEAT    target -> host
0x02 MANIFEST_REQUEST    host   -> target
0x03 MANIFEST_SNAPSHOT   target -> host
0x04 IDENTITY_REQUEST    host   -> target
0x05 IDENTITY_SNAPSHOT   target -> host
0x06 RX_PAUSE            target -> host
0x07 RX_RESUME           target -> host
0x08 HOST_HEARTBEAT      host   -> target
0x0B METADATA_REQUEST    host   -> target
0x0C METADATA_SNAPSHOT   target -> host
```

The paired request/snapshot Sub IDs are deliberately distinct. Core, not the
generic monitor router, decides how to react to the request.

### 7.1 TARGET_HEARTBEAT

The target offers one heartbeat every second even when no host is listening.
One non-blocking publication attempt is made; a missed heartbeat is counted but
not replayed.

Payload:

| Field | Type |
|---|---|
| LunaPLC major/minor/patch | three `uint8_t` |
| application ID | `uint32_t` |
| session ID | `uint32_t` |
| uptime milliseconds | `uint64_t` |
| CPU average/1-ms peak | two `uint16_t`, permille |
| RAM free/declared total | two `uint32_t` |
| scheduler dropped FastRun executions | `uint32_t` |
| validity/health flags | `uint16_t` |
| last Luna error/FATAL code | `uint32_t` |
| controlled restart count | `uint16_t` |
| registered process count | `uint8_t` |

The compact heartbeat count is a headline indication, not the complete
realtime diagnosis. Runtime/Health service records distinguish elapsed tick
gaps, dropped FastRun executions, extended Main cycles, dropped Main frames and
continuous-recovery state as defined by the canonical realtime rules. Extending
an existing fixed service payload to carry those additional fields is an
explicit service-wire revision; the generic monitor envelope does not assign
their semantics.

The current Health snapshot is 132 bytes and the Runtime summary is 82 bytes.
Their final eight bytes are two little-endian cumulative `uint32_t` counters:
Main callback completions in the third 10 ms frame, followed by completions in
the fourth 10 ms frame. The bridge continues accepting the earlier 124-/74-byte
and legacy 95-/45-byte records for diagnostic compatibility.

### 7.2 MANIFEST

`MANIFEST_REQUEST` has an empty payload. `MANIFEST_SNAPSHOT` begins with the
triggering host sequence, followed by process count and bounded descriptors:

```text
request sequence       uint16
process count          uint8
per process:
    Process ID         uint8
    capability flags   uint8
```

The complete manifest must fit one target frame. There is no continuation or
multi-frame manifest.

### 7.3 IDENTITY

`IDENTITY_REQUEST` has an empty payload. `IDENTITY_SNAPSHOT` starts with the
triggering host sequence and then carries bounded UTF-8 display strings with
explicit lengths. It must fit one target frame.

### 7.4 HOST_HEARTBEAT and active view

The bridge sends `HOST_HEARTBEAT` once per second and immediately after its
active view changes:

```text
host session ID     uint32
host flags          uint8
active Process ID   uint8   (`0xFF` means no detailed process view)
active view ID      uint8   (process-local, zero when unused)
```

The target expires client activity after a target-configured bounded timeout;
the initial value is three seconds. Page-dependent publications stop after
expiry. Target heartbeat and important error events remain independent of host
activity.

The MCU knows Process/View IDs, never HTML routes or frontend component names.

### 7.5 RX_PAUSE and RX_RESUME

These are advisory software flow-control publications because the physical
UART has no RTS/CTS. Their payload is:

```text
RX bytes currently queued   uint16
RX capacity                 uint16
RX overflow count           uint32
```

`RX_PAUSE` is emitted once when the receive ring crosses its configured high
watermark, before overflow. A compliant bridge stops sending new commands and
requests but continues receiving target traffic. `RX_RESUME` is emitted once
after the receive ring and current candidate are empty. Hysteresis prevents a
message for every byte.

If overflow occurs despite this warning, the newest incomplete candidate is
discarded, the counter advances and parsing resynchronizes. Already delivered
commands are never overwritten. Flow control is not an ACK and cannot recover
a command already lost before it was validated.

Monitor RX overflow is deliberately non-fatal because this interface is an
optional, lossy diagnostic/operating channel and cannot own PLC availability.
The monitor UART booking therefore records overflow without installing the
fatal latch used by a loss-intolerant transport. This does not weaken DeSAB's
separate rule that loss of bytes already accepted by its configured transport
is FATAL.

## 8. Initial L260009 Sub IDs

Process `0x80` initially defines:

```text
0x01 SENSOR_SNAPSHOT          target -> host
0x02 SENSOR_SNAPSHOT_REQUEST  host   -> target
0x03 CAN_BUS_SNAPSHOT         target -> host
0x04 CAN_BUS_SNAPSHOT_REQUEST host   -> target
0x10 ACTIVATE_SENSOR          host   -> target
0x11 DEACTIVATE_SENSOR        host   -> target
0x12 SET_DEWPOINT_OVERRIDE    host   -> target
0x13 CLEAR_DEWPOINT_OVERRIDE  host   -> target
```

Core capability bit 4 (`0x10`, `system_metadata`) advertises the optional
metadata extension. `METADATA_REQUEST` is empty. `METADATA_SNAPSHOT` contains
request sequence u16 LE, schema u8 = 1, firmware-version length u8 + UTF-8 bytes,
Zephyr-version length u8 + UTF-8 bytes (each at most 63 bytes), then booked UART,
I2C and CAN interface counts (three u16 LE; `0xFFFF` = unknown). The maximum
payload is 137 bytes. Original identity messages are unchanged. Request this
extension only after its capability is advertised; it belongs to Core, not to
the application Process 128.

The physical port is the first payload byte instead of a generic envelope
instance. Every command is an explicit state setter; toggle is forbidden.

`CAN_BUS_SNAPSHOT_REQUEST` carries one bus index `0..3`. Its original 20-byte response
contains bus index, CAN state, TX/RX error counters and four cumulative
`uint32_t` counters for received frames, RX queue drops, transmitted DRW frames
and transmit errors. FastRun only captures the request; the application reads
the controller and publishes the snapshot later in Processing.

The E31B CAN-recovery firmware emits a **56-byte extension** retaining that
20-byte prefix. Python accepts both lengths; older strict 20-byte decoders must
be updated before flashing. Multibyte fields use little endian:

| Offset | Type | Meaning |
|---|---|---|
| 20 | u8 | TX pending (0/1) |
| 21 | u8 | Recovery: 0 running, 1 stopping, 2 cooldown, 3 starting, 4 fault |
| 22/23 | u8 each | Saved pre-stop TX/RX hardware error counters |
| 24 | u32 | Current observed pending age, ms |
| 28 | u32 | Maximum observed pending age, ms |
| 32 | u32 | Recovery requests |
| 36 | u32 | Latched recovery failures |
| 40 | u32 | Observed ACK-error accumulation across restarts |
| 44 | i32 | Last TX callback/submission result (negative errno or 0) |
| 48 | u32 | Maximum stop/start worker elapsed time, us |
| 52 | i32 | Last recovery operation/submission result |

See [CAN recovery](../devices/can-recovery.md) for counter/reset semantics.

Example, activate physical port 3 with host sequence `0x002A`:

```text
A5 5A  80 10  2A 00  01 00  03  <CRC-low> <CRC-high>
magic  proc sub sequence length  port
```

The CRC bytes are supplied by normative golden-vector tests rather than copied
from illustrative documentation.

`SENSOR_SNAPSHOT` uses a 19-byte payload. Bytes 0..17 retain the original
layout: port, application state, `uint16` flags, signed x10 temperature/O2/NOx,
thermocouple age, CAN age and accepted DATA1 count. Flag bit 8 independently
marks the thermocouple temperature valid; bit 2 continues to qualify the
combined NOx/O2 process values. This permits a known temperature to remain
visible during sensor pre-heat without treating unavailable gas values as
measurements. Decoders may accept the legacy 18-byte record, where bit 2 also
qualified temperature.

Byte 18 packs the last DATA1 report states as four two-bit values:

```text
bits 1..0  power/supply (P)
bits 3..2  heater temperature (H)
bits 5..4  NOx cell (N)
bits 7..6  oxygen cell (O)
```

The display mapping is `0=W` (waiting/not valid), `1=V` (valid), `2=F`
(explicit fault) and `3=-` (unavailable/no DATA1). Dewpoint request, local
condition, transmitted release and dewpoint-override state remain independent
flag bits 3..6.

## 9. Parser and FastRun bound

The parser is a state machine:

```text
SEARCH_MAGIC_0 -> SEARCH_MAGIC_1 -> READ_HEADER -> READ_PAYLOAD
               -> READ_CRC -> VALIDATE -> ROUTE / DISCARD
```

Rules:

- one fixed target-configured packet buffer is owned by LunaMonitor;
- UART ISR work remains bounded hardware/ring transfer only;
- FastRun consumes at most a configured byte budget and finishes at most one
  complete packet candidate per 1-ms invocation, whether accepted or rejected;
- bytes after that packet remain in the UART RX ring;
- an incomplete candidate is abandoned after a bounded inter-byte timeout;
- CRC, unknown Process ID, oversize, timeout and overflow errors are counted by
  the generic monitor layer;
- Sub-ID, direction and payload errors are validated and counted only by the
  registered service that owns the Process ID;
- there is no central queue of validated requests;
- a registered service receives a non-owning packet view valid only during its
  synchronous handler call and copies any required state into its own fixed
  mailbox;
- a handler performs only bounded atomic publication, never hardware policy,
  formatting, waiting or dynamic allocation.

At 115200 baud approximately 11.52 bytes arrive per millisecond. The configured
byte budget must exceed that sustained rate with margin; the initial design uses
at least 32 bytes per FastRun. The one-frame limit still requires the bridge to
obey `RX_PAUSE` and avoid an unlimited burst of minimum-sized commands.

The initial L260009 target uses a 1024-byte RX ring, a 768-byte pause threshold,
a 512-byte maximum payload and a 100-ms inter-byte timeout. A maximum initial
frame occupies about 45 ms at 115200 baud, so the timeout does not abandon a
valid continuously arriving frame.

## 10. Target publication and backpressure

Services never access cUART directly. They submit a Process ID, Sub ID and
bounded payload to LunaMonitor with a non-blocking `tryPublish` operation.
LunaMonitor assigns the target sequence, constructs length/CRC and attempts one
atomic enqueue of the complete frame into the asynchronous cUART TX ring.

The physical UART TX path is not exclusive to LunaMonitor. A monitor frame must
be submitted as one complete `cUART::write()` operation, and every normal
concurrent raw producer must use the same non-blocking cUART producer gate.
Consequently raw output may be queued before or after a monitor frame but cannot
be inserted into it. A producer that bypasses cUART and writes directly to the
hardware while monitor operation is active violates this contract. Early output
before handover and the separately bounded Panic/FATAL mode are exceptions.
The single-byte `writeByte()` path must either participate in the same gate or
must not be used by a concurrent normal producer after monitor activation.

The result is only `accepted`, `busy`, `no_space` or invalid input. LunaMonitor
does not inspect the service's business state. The service decides whether a
replaceable snapshot is dropped, regenerated at its next normal deadline or
represented by an owning monotonic counter. Nothing waits for UART capacity or
physical transmission.

Optional publishers may not consume a small target-configured TX reserve kept
for one Core flow-control record. `RX_PAUSE` and `RX_RESUME` may use that
reserve. If even that publication cannot be accepted, the failure is counted;
software flow control remains advisory and never blocks the target.

Every initial logical record fits one frame. There is no fragmentation,
continuation flag or reassembly. A larger future logical object requires an
explicitly designed indexed/snapshot representation, not an implicit byte
stream hidden behind the current envelope.

## 11. Logs and FATAL

The Logging Process (`0x03`) uses distinct Sub IDs for bounded Zephyr text
events and structured Luna system events. Logs are not acknowledged or
replayed; loss is counted.

Early output before cUART booking may remain raw ASCII. During normal monitor
operation Zephyr logs enter the Logging Process. Other explicitly retained raw
Zephyr output must be submitted as complete chunks through the same cUART
producer gate; CRC allows the host parser to skip those raw bytes, while the
shared gate prevents them from splitting a monitor frame.

FATAL remains deliberately human-readable. The central FATAL policy switches
the canonical UART into its bounded panic path, drains accepted normal output
as far as the single cooldown deadline permits and then emits Zephyr/Luna fatal
text. FATAL recovery never depends on a binary monitor consumer.

## 12. Explicit exclusions

The initial protocol has no:

- frame-type or independent protocol-version field;
- generic instance or operation field outside Process/Sub semantics;
- dynamic negotiation;
- broadcast/multicast or network address;
- fragmentation/reassembly;
- ACK/NACK or target retry;
- routing/topology discovery;
- compression or encryption/authentication;
- generic memory/register/shell access.

Security and transactional programming are separate future designs. When
multi-controller topology is required, carrying monitor semantics over DeSAB is
preferred to expanding this local UART protocol into another network stack.
