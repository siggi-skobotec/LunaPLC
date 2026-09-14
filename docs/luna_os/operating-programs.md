# Cyclic operating programs

Status: accepted architecture; first runtime integration implemented. Update
transport and SAFE reset deadlines are implemented for the L260007 update
adapter. Host-supervised restart integration remains pending. This is not a
hardware qualification or a safety certification.

## Setup is not a cycle

Setup creates the infrastructure, registers devices and seals fixed ownership.
An intolerable setup failure is FATAL. A tolerable failure may be passed as an
explicit unavailable/degraded input to the application, provided the required
execution infrastructure is valid. There is no program change inside Setup.

Bringup is **not** a Luna operating program or flag. Application-specific startup,
including HMI interaction and multi-stage commissioning, belongs in MainLoop.

## Programs and boundaries

`cLuna` owns one `cOperatingProgram`. The scheduler begins a program cycle before
Input and completes it after the entire Output phase and timing validation.

| Program | Application policy |
| --- | --- |
| MainLoop | Normal process, including optional application bringup |
| Shutdown | Orderly process shutdown; total duration may be hours |
| EmergencyStop | Supplemental response to an independent hardware interlock |
| SAFE | Maintain safe conditions while awaiting update/reset |

Thread/ISR requests only latch fixed atomic flags. The next cycle boundary
selects the requested program. Requests never split a running cycle. EmergencyStop
has priority over Shutdown, including an emergency arriving in its final cycle.
At least one EmergencyStop cycle must run before that emergency can complete.
Repeated requests do not restart either program. There is no clear/continue API.
MainLoop can be entered only after Setup of a new runtime instance. There is no
transition back from Shutdown, EmergencyStop or SAFE to MainLoop.

The root Processing callback invokes the obligatory project methods `Shutdown()`
or `EmergencyStop()`. They return `in_progress`, `complete` or `failed`. `complete`
is only a proposal until the entire Output phase succeeds. `failed` invokes the
central fatal policy; it never claims SAFE. `MaintainSafe()` is mandatory and
continues bounded maintenance of required safe outputs in SAFE.

## Mandatory engineer contract

Both stop programs must handle all reachable process states, including zero
previous MainLoop cycles, incomplete startup, active ramps, missing optional
devices, expired measurements and broken communication. They must not assume
all initialisation succeeded, or block remaining stop actions waiting for one
unavailable acknowledgement. Each call is bounded under the **same** scheduler
budgets, recovery classification and watchdog rules as MainLoop. Long physical
waits require repeated cycles, never blocking loops. Luna has no general timeout
for total shutdown duration; process-specific limits belong to the application.

Input, Output, driver and required system callbacks keep running. A registration
containing normal application policy alone is explicitly marked
`main_program_only` during Setup. A callback mixing drivers and application
policy must separate these responsibilities or gate only its normal-policy
portion on `operatingProgram()`. The engineer must audit **all** callbacks,
including FastRun, timers and communication commands: no other producer may
restore normal outputs while a stop program owns the process. Registrations
and ownership are never rebuilt at runtime.

EmergencyStop complements, never replaces, the independent hardware stop path.
It must tolerate already-open interlocks and unpowered devices; it must not
release interlocks, acknowledge them automatically, or request an autonomous
restart. Its software actions start in the next program cycle, not immediately
at the electrical event. External input acquisition and Output timing contribute
to response latency. FATAL, stack corruption and a non-completing cycle cannot
promise this cooperative response and keep the minimal central fault path.

OFFLINE and UNKNOWN describe observer connection/knowledge, not PLC programs.

## SAFE and reset contract

SAFE must preserve the physical conditions established by the stop program.
It is not permission to stop all drivers. Every SAFE exit currently requires
a reset; controlled resume is deliberately absent. Ordinary SAFE and inactive
update/recovery use finite deadlines, followed by reset. Cable loss while
Shutdown is still running never short-circuits that physical shutdown.

The running application receives and writes an update after reaching SAFE.
The bootloader has no upload role; it verifies/activates the staged image on
reset. An unbootable application or bootloader requires MCU-Link recovery.
No upload may erase the boot partition or active application slot. A failed/incomplete upload is not
activated; reset selects a valid image. The updater must not reset mid-operation
without respecting the flash driver's operation boundaries. Hardware faults and
power failure remain independent cases to test. A still-active emergency must
inhibit normal process startup after reset; reset is not acknowledgement.

## Current project bindings

- L260007: stop normal thermocouple publications and EEPROM processing, open CAL;
  ADC/TMP117 drivers and common diagnostics remain scheduled. An already queued
  bounded RS485 transmission may drain; the receiver's normal freshness timeout
  remains authoritative. SAFE maintains CAL open. This does not invent a new
  legacy telegram or claim immediate remote shutdown.
- L260009 E31B: request all switched sensor supplies off, suppress normal startup,
  application commands and heater policy; existing CAN drains and Input/Output
  measurement continue. Physical behaviour still needs target qualification.
- L260009 M4: no local process outputs; suppress its application forwarding
  callback. Host-supervision/restart coordination must be integrated before
  exposing remote stop controls for this target. Stopping this bridge does not
  claim to stop the E31B or the complete installation.

These bindings are source-level policies, not measurements of hardware state.
An engineer must validate the complete machine's safe-state definition.

## Verification

The pure host state-machine test covers boundary-only changes, first-cycle
requests, repeated requests, emergency preemption, delayed SAFE publication,
latched failure and 400,000 progressing shutdown cycles without a global timeout.
Scheduler/driver integration and physical output sequencing additionally require
target tests; the pure test alone does not establish them.
