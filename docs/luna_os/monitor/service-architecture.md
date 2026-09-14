# Luna Monitor service architecture

Status: canonical initial service and ownership design

## 1. Purpose

Luna Monitor services expose bounded diagnostics, observation and deliberately
authorized operating commands to a local engineering bridge. They move
presentation work out of realtime firmware without turning an external UI into
a PLC dependency.

The interface is designed to grow toward commissioning and programming, but
the initial implementation is not a programming protocol. Firmware update, application download,
online change and safety-relevant parameter activation require separate future
transaction, authorization and rollback contracts.

## 2. Layers

```text
application/device/runtime state owners
          |
          | immutable snapshot or bounded command
          v
vLunaMonitorService implementations
          |
          | borrowed input view / non-blocking publication
          v
cLunaMonitorManager
  Process-ID registry + framing + parser + common transport state
          |
          | framed bytes
          v
monitor transport adapter
          |
          v
canonical booked cUART
```

The service interface must not include Zephyr UART types. Monitor framing and
monitor RX ownership stay below the manager. The physical UART TX path may also
carry bounded raw Early/Panic/FATAL output and explicitly permitted Zephyr
output, but every normal concurrent producer must use the same atomic cUART
producer gate so it cannot split an already accepted monitor frame. An
application service may reference its own long-lived application objects
non-owningly, provided their lifetime is the complete runtime lifetime.

## 3. Service contract

The intended public abstraction is conceptually:

```cpp
class vLunaMonitorService
{
public:
    virtual ~vLunaMonitorService() = default;

    virtual ecLunaMonitorProcessId processId() const noexcept = 0;
    virtual sLunaMonitorServiceCapabilities capabilities() const noexcept = 0;

    virtual void handlePacket(
        const sLunaMonitorPacketView& packet) noexcept = 0;
};
```

Exact C++ spelling may follow implementation conventions, but the following
properties are binding:

- Process ID is a stable property of a service within its owning LunaPLC
  version;
- the manager owns neither the concrete service nor its application state;
- registered service objects outlive the sealed manager;
- the packet view and its payload are borrowed only for the duration of
  `handlePacket()` and shall never be retained;
- the view includes Process/Sub ID, sender sequence and the current host session
  identity established by `HOST_HEARTBEAT`;
- the manager selects a service solely by Process ID and does not interpret or
  validate Sub ID, direction, service flags, payload layout or command
  semantics;
- a service copies required command state into its own fixed atomic mailbox;
- every Sub ID validates exact payload length before reading fields;
- every handler has a documented worst-case execution bound;
- no handler waits for a peer, UART capacity, hardware completion or another
  service;
- a handler does not execute hardware sequencing or application policy;
- rejected/invalid commands are represented by service-owned counters and the
  next authoritative state publication, not a generic response frame.

Virtual dispatch is acceptable in FastRun only under this deliberately narrow
contract: the call performs bounded validation and atomic publication, never
the deferred work itself. The scheduler records LunaMonitor parser/dispatch
time, and the manager additionally retains maximum dispatch time by Process/Sub
ID so a misbehaving implementation remains diagnosable.

Services publish asynchronously through a borrowed monitor-facing interface,
conceptually:

```cpp
class vLunaMonitorPublisher
{
public:
    virtual ecLunaMonitorTxResult tryPublish(
        ecLunaMonitorProcessId process_id,
        uint8_t sub_id,
        std::span<const uint8_t> payload) noexcept = 0;

    virtual bool isClientInterested(
        ecLunaMonitorProcessId process_id,
        uint8_t view_id = 0U) const noexcept = 0;
};
```

The publisher is owned by LunaMonitor and outlives registered services. A
service does not retain a payload view passed to `tryPublish`; LunaMonitor must
copy an accepted record completely before returning. Client interest is a
read-only hint for suppressing optional publications, never permission for
control or a PLC operating dependency.

## 4. Registration and sealing

`cLuna` owns one monitor manager. Concrete services are registered during board
or application setup into a target-configured fixed-capacity table. Registration
fails deterministically on:

- null service reference;
- invalid/reserved identity;
- duplicate Process ID;
- capacity exhaustion;
- registration after sealing.

Before RUN, `cLuna` seals the table together with other structural runtime
registries. Runtime Process-ID discovery means discovery by the external bridge;
it does not mean dynamic service creation or plugin loading on the MCU.

The monitor service registry is distinct from the Device Registry and DeSAB
service table. It maps each service to one externally visible Process ID; it
contains neither hardware ownership nor routed network endpoints.

## 5. Manager ownership and storage

The manager owns fixed storage for:

- parser state and one maximum receive frame;
- common protocol/error counters;
- registered non-owning service pointers;
- one global target transmit sequence;
- client heartbeat, active Process/View and flow-control state.

The registry lookup is only `Process ID -> registered service`. A complete
envelope with an unregistered Process ID is discarded and may increment a
diagnostic counter. This is ordinary lossy monitor-channel behavior and does
not trigger Luna error handling. Once a service is found, the complete borrowed
packet view is passed to it without generic Sub-ID, direction or semantic
validation.

Target configuration selects capacities before compilation/setup. Runtime does
not allocate, free or resize any of these resources. Exhaustion is an ordinary
diagnostic condition and never a reason to block the SPS.

There is no central validated-request queue. The canonical UART RX ring is made
large enough for bounded bursts. LunaMonitor removes only enough bytes to form
the one packet it can validate and route in that FastRun invocation; remaining
bytes stay in the UART ring. A service owns any mailbox needed after its handler
returns.

## 6. Execution contexts

### UART ISR

The existing canonical `cUART` ISR only moves a bounded number of bytes between
hardware FIFO and fixed rings. It does not recognize monitor frames or invoke a
service.

### FastRun

A transport parser consumes a compile-time-capped number of received bytes,
updates its small state machine and routes at most one completely validated
packet to its registered service. The handler may only validate and copy into a
fixed mailbox or update atomic state. It does not execute application policy,
hardware access or formatting.

### Main process

Application and runtime owners consume their monitor mailboxes, build snapshots
and advance state during their normal bounded scheduler phases. This work is
owned by those services/subsystems, not dispatched centrally by LunaMonitor.

### Output/transmit

A service calls the monitor publisher at a suitable normal system time.
LunaMonitor assigns sequence, encodes framing/CRC and offers the complete frame
non-blockingly to cUART. Lack of capacity is returned to the service and counted.
The service decides whether its state is dropped or regenerated later. Physical
UART transmission continues asynchronously.

### FATAL

Normal monitor packet routing stops. FATAL output is best effort under the central
cooldown policy and cannot delay halt/restart past its deadline. A future compact
FATAL event may supplement the existing bounded text, but recovery must not
depend on it being received.

## 7. Common services and their Process IDs

### Core (`0x00`)

Owns the proactive heartbeat, runtime/application/build identity, session ID,
client heartbeat, software flow control and sealed process manifest. It does
not negotiate a separate protocol version and does not expose arbitrary memory
or C++ type metadata.

Core owns the Sub IDs and payload formats for these functions. In particular,
it validates `HOST_HEARTBEAT` and updates the manager-owned host session and
active Process/View through a narrow internal interface. The generic manager
does not interpret heartbeat flags, identity fields or capability-bit meaning.

### Health (`0x01`)

Publishes compact health state. The target heartbeat already carries the
one-second headline fields; additional health data is published when the
corresponding Process/View is active or after an explicit request. It reuses
authoritative scheduler and memory providers and does not create parallel
CPU/RAM statistics.

### Runtime (`0x02`)

Exposes scheduler task IDs, callback IDs, queue/phase, one-second average and
maximum, callback-budget/reserve overruns, missed and dropped FastRun
executions, extended Main cycles, dropped Main frames, continuous-recovery state,
ISR count/total/maximum and retained FATAL diagnostics.
Detailed entries are published by explicit index/request or as a naturally
fitting fixed group while the Runtime view is active. Every publication is one
self-contained record; there is no fragmented logical transfer. Reading
monitor data shall not erase authoritative lifetime counters.

Interval presentation should use cumulative counters wherever practical. The
bridge calculates deltas, so two clients or views cannot reset one another's
measurement window.

The scheduler may be extended with a bounded read-only diagnostic interface for
this service. It exposes the setup-fixed entry count and copies one entry by
index into an immutable value snapshot containing stable task/service and
callback IDs, queue/phase, execution counts, runtime statistics and overruns.
A bounded published execution-trace snapshot may supplement those entries.
Callers never receive mutable scheduler-entry pointers, and reading diagnostics
does not alter scheduling state or reset another consumer's reporting window.
The monitor parser/dispatch itself receives a stable scheduler identity so its
runtime is distinguishable from application work.

Interrupt diagnostics follow the same multi-consumer rule. Their public view is
a non-destructive snapshot of cumulative count/total/maximum values and, where
needed, a centrally published interval snapshot. Reading it never exchanges
authoritative counters to zero. Fixed capacity and atomic publication preserve
the interrupt and runtime bounds defined by the realtime rules.

### Log (`0x03`)

Carries bounded log/event records. It is a sink for already detected events,
not the owner of subsystem counters or safety policy. Log loss increments a
counter; it cannot block the originating subsystem.

### Application services (`0x80..0xEF`)

The concrete application registers its own monitor service where generic Luna
services cannot express the process meaning. L260009 registers one sensor/port
service under Process ID `0x80`. The service presents physical/application
concepts such as sensor state and requested power rather than CAN identifiers,
BTT pins or routing internals.

## 8. L260009 initial service

The initial application service supports physical ports 2 through 9. Port is a
payload field, not a generic envelope instance. Its sensor snapshot may contain:

- port number and configured/present flags;
- requested/observed power state;
- existing NOx state code;
- temperature, O2 and NOx in documented scaled integers;
- value-validity flags and source age;
- dewpoint requested, condition met and actually released;
- relevant monotonic communication/error counters.

Initial Sub IDs are direction-specific and state-setting, never toggling:

```text
0x01 SENSOR_SNAPSHOT          target -> host
0x02 SENSOR_SNAPSHOT_REQUEST  host   -> target
0x03 CAN_BUS_SNAPSHOT         target -> host
0x04 CAN_BUS_SNAPSHOT_REQUEST host   -> target
0x10 ACTIVATE_SENSOR          host   -> target
0x11 DEACTIVATE_SENSOR        host   -> target
0x12 SET_VIRTUAL_DEWPOINT     host   -> target
0x13 CLEAR_VIRTUAL_DEWPOINT   host   -> target
```

The monitor service handler validates a command and atomically publishes it to
an application-owned fixed mailbox. The application consumes that mailbox in
its normal Processing phase and calls existing application/device APIs. The
monitor service does not create a second NOx state machine, bypass warm-up
arbitration, infer CAN status from current, or manipulate GPIO directly.

CAN diagnostic requests use a separate fixed four-bit mailbox. Processing
services at most one requested controller per invocation and publishes its
cumulative callback/queue/error state as one self-contained record. This keeps
`can_get_state()` and publishing out of FastRun and makes all four physical CAN
controllers observable during bring-up without periodic work when no client
asks for it.

The L260009 application also owns all BTT output policy. It combines monitor
requests with its local switch context, startup sequencing, Manual-OFF latches,
power-budget arbitration and other application state before calling
`cBtt6030::setChannel()`. The monitor service never controls a BTT instance
directly. The reusable BTT driver remains a hardware mechanism and does not
acquire monitor, switch or machine-policy knowledge.

Values unavailable or invalid on the MCU retain explicit validity flags. The
bridge/frontend decides display text such as `-`; it does not infer validity
from a magic numeric value.

Every command/request payload is exactly one byte containing physical port
`2..9`. State commands are deliberately not acknowledged. Their effect is
confirmed from a later authoritative `SENSOR_SNAPSHOT`.

While the host heartbeat identifies L260009 as the active Process/View, the
application publishes sensor snapshots at its own staggered bounded schedule.
With no interested client it stops optional cyclic sensor publications. An
explicit snapshot request may cause a later snapshot but does not force work or
transmission inside the FastRun handler.

A change of active View updates demand immediately but does not generically
guarantee an immediate snapshot. Each service decides whether its next bounded
publication deadline is advanced or whether publication continues at its
normal schedule. The manager never synthesizes or requests service snapshots.

The initial `SENSOR_SNAPSHOT` payload is exactly 18 bytes:

| Offset | Size | Field | Encoding |
|---:|---:|---|---|
| 0 | 1 | physical port | `uint8_t`, 2..9 |
| 1 | 1 | sensor state | existing application status code |
| 2 | 2 | flags | little-endian bitmap below |
| 4 | 2 | temperature | signed `int16_t`, degree C x10 |
| 6 | 2 | O2 | signed `int16_t`, percent x10 |
| 8 | 2 | NOx | signed `int16_t`, ppm x10 |
| 10 | 2 | thermocouple age | ms, saturated; `0xFFFF` unavailable |
| 12 | 2 | CAN-data age | ms, saturated; `0xFFFF` unavailable |
| 14 | 4 | accepted CAN frames | cumulative `uint32_t` |

Initial flags are:

```text
bit 0  power requested/enabled
bit 1  CAN communication present
bit 2  all three published values valid
bit 3  dewpoint requested
bit 4  dewpoint temperature/override condition met
bit 5  dewpoint actually released to sensor
bit 6  virtual dewpoint override enabled
bit 7  sensor malfunction
bit 8..15 reserved, transmitted as zero
```

Invalid measurement numbers are transmitted as zero but ignored unless bit 2
is set. This preserves the existing HMI policy without confusing a valid zero
with unavailable state. Unknown future sensor-state values remain numeric and
make values invalid until supported.

## 9. Capability and compatibility rules

Manifest capability bits state whether a service/Process ID supports snapshots,
mutation, spontaneous state or logs. They do not grant authorization.
Bit 6 (`0x40`, `persistent_settings`) additionally advertises the bounded
[L260009 settings mailbox/snapshot extension](../development/l260009-dewpoint-eeprom.md).
Its rare synchronous persistence work is an explicit project Processing timing
exception, never a packet-handler or generic monitor responsibility.

There is no independent process or UART-protocol version. The LunaPLC version
carried by TARGET_HEARTBEAT is authoritative for Process IDs, Sub IDs and
payload layouts. An incompatible service payload change therefore requires a
LunaPLC version change and a
matching monitor codec. The bridge refuses an unsupported LunaPLC version and
does not guess from a familiar Process ID.

Unknown processes and capability bits of a supported LunaPLC version remain in
manifest JSON. The frontend may ignore them but the bridge does not hide their
existence.

## 10. Polling and event policy

The one-second target heartbeat is always proactive. The host heartbeat selects
one active Process/View. The corresponding service may then publish state at
its own bounded schedule. Other state is sent only when intrinsically important
or explicitly requested.

Rules:

- a silent/expired host does not create optional target traffic or backlog;
- high-frequency views read the bridge cache, not the MCU directly;
- browser refresh frequency never directly changes target publication rate;
- a view change is represented by the next host heartbeat, not a burst of GETs;
- services use non-blocking publication and own their drop/latest-state policy;
- missed replaceable state is not replayed;
- commands never take priority over PLC work.

## 11. Future control and programming boundary

Future program or safety-related configuration changes require all of:

- authenticated/authorized session policy appropriate to the deployment;
- explicit object and schema versions;
- complete transfer into bounded staging storage;
- integrity and compatibility validation before activation;
- transactional commit semantics;
- defined power-loss behavior and rollback;
- audit/event reporting;
- separation between inspecting, preparing and activating a change.

The initial monitor service must not add generic read-memory, write-memory,
call-address or arbitrary-shell commands as shortcuts. Such primitives would
bypass Luna ownership and safety boundaries.

## 12. Architecture invariants

1. The manager is the sole owner of monitor framing, Process-ID routing and
   monitor-framed publication; it is not the exclusive owner of all physical
   UART TX bytes.
2. A service owns semantics and any deferred mailbox; the manager owns no
   validated-request queue.
3. Services register once during setup and remain alive through RUN/FATAL.
4. No monitor activity is required for correct PLC operation.
5. No monitor path blocks or allocates during runtime.
6. The MCU emits binary values, not presentation JSON or formatted tables.
7. FastRun handlers only publish atomic bounded state; application policy runs
   in the owning normal scheduler phase.
8. Application monitor commands use existing application APIs and policy.
9. Numeric Process/Sub IDs and the LunaPLC version are compatibility-sensitive.
10. Unknown data is represented explicitly, never fabricated.
11. Programming support is a future secured transactional layer, not an
    accidental extension of debug commands.
