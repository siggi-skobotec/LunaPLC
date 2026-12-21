# LunaPLC Error Handling Philosophy

Status: canonical system-wide error and fail-safe guideline

Controlled cyclic Shutdown/EmergencyStop and post-shutdown SAFE are specified in
[Operating programs](operating-programs.md). They require trusted execution and
do not replace the minimal FATAL path. There is no direct resume from these stop
programs: SAFE is followed by reset, optionally after firmware update. Bringup
is application MainLoop logic, not an additional Luna operating state.

L260009 i.MX8MM M4 explicitly selects **host-supervised automatic recovery**,
including full-module reboot if bounded M4 recovery fails. See
[MCU platform and watchdogs](development/mcu-platform-and-watchdogs.md).
Its terminal wait is owned by an independent Linux deadline, not the generic
permanent-halt default; deploying this firmware requires the matching supervisor.

E31B terminal diagnostics follow the accepted
[PIT/UART and binary panic contract](development/e31b-pit-uart.md).
Controlled thread-mode Luna errors enter that central policy before raising a
Zephyr exception; faults enter through the Zephyr fatal hook. Old TX data is
discarded once. Binary output bypasses normal producer gates and text logging.
PIT serves only monitor TX where eligible; a deadline-bounded direct NXP
fallback handles masked/exception/failed-PIT contexts. The halt/restart choice
below remains unchanged. E31B no longer uses the text-flushing sequence.

## 1. Purpose

### Multicore supervision revision, 2026-09-17

For the planned multicore mode, every actual FATAL ends normal execution
system-wide. MainCore monitors auxiliary progress and owns the hardware watchdog;
an auxiliary failure to report does not prevent a global SubCoreNotWorking
failure. Watchdog covers MainCore failure. Duplicate logical numbers, multiple
main cores, incompatible firmware and auxiliary restart requests/re-entry are
fatal setup/runtime violations. ILLEGAL command acknowledgement alone retains
the SPS-context decision rule below.

This requires replacing the N947 bring-up watchdog-disable behaviour documented
later in this file. For the current owner-selected multicore deployments, automatic whole-system
restart after bounded best-effort diagnostics/fail-safe is now explicitly required.
The hardware watchdog may reset a FATAL handler; do not feed it in FATAL or wait
indefinitely for persistence. The main core detects auxiliary nonprogress after
100 ms; this does not extend earlier local overrun deadlines. Existing unrelated
target defaults are not silently changed. See [the revised work order](development/shared-memory-work-order.md).



### Accepted multicore device-command distinction

The planned [device management channel](multicore.md#8-minimal-device-management-and-setup-ownership-transfer)
reports SUCCESS, FAILED or ILLEGAL. ILLEGAL means an unsupported or inadmissible
command; the driver publishes it and completes the handshake without entering
FATAL solely for that result. The SPS retains the original request and intent,
then selects the contextual response when it reads completion. Unexpected ILLEGAL
normally enters this central FATAL policy; explicitly anticipated unsupported
commands may follow a defined SPS exception. FAILED is an operational failure
of a valid command. This distinction does not suppress independent fatal driver
invariants or let drivers select terminal halt/restart policy.

Actual cross-core fatal notification uses the planned
[reserved system-message mechanism](multicore.md#10-reserved-system-messages).
Message delivery, queue space and a functioning recipient are not prerequisites
for the local central fatal path. The queue-independent fallback remains design
work; no implemented multicore fatal guarantee is claimed.


Error handling in LunaPLC is based on one fundamental principle:

> **A detected failure must never be silently converted into an undefined or untrusted operating state.**

LunaPLC shall attempt to remain in a defined and trustworthy state for as long as reasonably possible.

If continued execution can no longer be trusted, LunaPLC shall prefer a controlled failure or fail-stop condition over continuing operation with partially corrupted, inconsistent, or unknown state.

This is a design philosophy and engineering objective, not an absolute guarantee. LunaPLC is general-purpose open-source PLC software and is not intended to replace certified functional-safety systems where such systems are required.

---

## 2. Invalid Input Must Not Cause Undefined Behaviour

LunaPLC shall be designed so that arbitrary input data does not, by its content alone, cause memory corruption or undefined behaviour.

This includes:

- malformed input;
- incomplete input;
- syntactically invalid input;
- contradictory input;
- unexpected values;
- unsupported values;
- arbitrary byte sequences received from external interfaces.

Such input shall either be processed according to its defined semantics or rejected with a defined error.

The validity of memory supplied by internal C or C++ callers remains an API precondition. Luna cannot generally protect itself against arbitrary invalid pointers on hardware without appropriate memory protection.

The goal is therefore:

> **Invalid data is allowed to fail. It must not be allowed to corrupt the system merely because it is invalid.**

---

## 3. Do Not Guess

LunaPLC shall not silently reinterpret ambiguous or malformed input in an attempt to determine what the caller may have intended.

If an operation has more than one plausible interpretation, the operation should fail unless its meaning is explicitly defined by the relevant interface.

Convenience must not introduce hidden behaviour into control-system configuration or runtime operation.

Examples include:

- no implicit namespace search paths;
- no silent correction of malformed paths;
- no automatic substitution of missing configuration;
- no silently selecting one of multiple conflicting objects;
- no hidden fallback to another device unless explicitly specified by the subsystem.

A configuration error discovered early is preferable to an apparently functional system operating on an unintended assumption.

---

## 4. Errors Have Different Severity

Not every error is a system failure.

LunaPLC shall distinguish at least conceptually between recoverable errors, subsystem failures, violated system invariants, and failures that invalidate trust in the execution environment.

### 4.1 Recoverable Error

Examples:

- requested object does not exist;
- malformed packet;
- unavailable optional resource;
- buffer temporarily full;
- invalid user input.

The operation fails with a defined error. Normal execution may continue.

### 4.2 Local or Subsystem Failure

Examples:

- communication device stops responding;
- optional service cannot start;
- peripheral reports a persistent hardware error.

The affected subsystem may be disabled, isolated, restarted, or reported as failed if the subsystem explicitly supports such behaviour.

Other independent functionality may continue if its correctness is not affected.

### 4.3 System Invariant Violation

Examples:

- impossible internal state transition;
- corrupted internal ownership relationship;
- allocation attempted after the runtime heap freeze;
- internal data structure found inconsistent.

Such failures indicate that assumptions required by Luna itself have been violated.

They shall normally be escalated to a fatal system error rather than hidden or treated as an ordinary return-value error.

### 4.4 Execution Integrity Failure

Examples:

- CPU BusFault;
- invalid memory access;
- stack corruption;
- processor lockup;
- illegal instruction;
- other failures where the integrity of the current execution context can no longer be trusted.

In this state Luna must assume that complex software recovery may itself be unsafe or unreliable.

The fatal path shall therefore be deliberately minimal.

### 4.5 Canonical diagnostic severity labels

Subsystems use the following common labels rather than redefining severity
locally:

#### WARNING

A noteworthy condition occurred, but the affected operation or subsystem may
continue under its documented contract. A WARNING is recorded and visible; it
must not be silently swallowed. Project policy may escalate it.

Examples include an isolated NACK, a normal noncritical Service rejecting one
replaceable state update, or a single recoverable communication-line error.

#### ERROR

A local device, communication relation or subsystem can no longer satisfy its
normal contract. The condition is recorded and the affected scope may enter a
degraded/malfunction state. Whether the complete SPS may continue is project
policy.

#### FATAL

A required setup condition or runtime invariant has failed such that Luna must
not enter or continue normal RUN. FATAL enters the central fail-safe/failure
path; it does not wait for ordinary logging, network acknowledgement or
application callbacks.

FATAL does not by itself prescribe whether the processor remains halted or is
restarted. The terminal action is one centrally configured MCU/SPS policy. The
recommended and mandatory fallback default is a permanent safe halt. A project
may explicitly select controlled automatic restart as described in
[Configurable FATAL termination policy](#71-configurable-fatal-termination-policy).

These labels describe Luna software severity. They do not claim certified
functional-safety behaviour or define the physically safe machine state.

Scheduler timing severity is classified only by
[realtime execution](realtime-execution.md). An individual callback-budget
overrun, reserve use or dropped FastRun execution is diagnostic and does not by
itself enter the FATAL path. FATAL applies only when five consecutive complete
10 ms Main-frame deadlines pass without active Main work completing. Separate
extensions are recorded but never accumulated into this decision.

### 4.6 Subsystem error-code namespaces

Subsystems reserve coherent ranges in the Luna error-code namespace and retain
the common low-nibble severity encoding. DeSAB requires distinct local codes
for at least received NACK, exhausted ACK retry/timeout, control-TX exhaustion,
oversize frame, UART line/frame error, UART RX overrun, transport RX overflow,
profile incompatibility, hop-limit rejection, unknown/late ACK/NACK, unknown
peer and ingress/route mismatch.

These local codes are not DeSAB wire NACK reasons. In particular, a local
`DESAB_PROTOCOL_PROFILE_UNSUPPORTED`-style ERROR reports incompatible static
firmware/profile state and sends no ACK/NACK. Wire reasons and response rules
are defined only in
[DeSAB Packet Structure](DeSAB/packet-structure.md).

The exact numeric bases follow the existing Luna namespace allocation scheme
and may be assigned during implementation without changing protocol semantics.

---

## 5. The More Severe the Failure, the Less Code Should Run

When the integrity of Luna's own execution environment is uncertain, Luna shall not attempt a complex shutdown sequence through normal services.

A severe CPU or memory fault must not result in code attempting to:

- communicate with multiple devices;
- send network messages;
- acquire locks;
- allocate memory;
- flush filesystems;
- call arbitrary application callbacks;
- execute a normal control cycle;
- perform a software-defined machine shutdown through the regular driver stack.

Those operations depend on software state which may already be damaged.

For severe failures, the preferred principle is:

> **Fail with the smallest remaining trusted code path.**

Where supported, this may consist only of:

1. disabling or restricting further execution;
2. deasserting the Luna operational output;
3. storing a minimal amount of preallocated diagnostic information on a best-effort basis;
4. halting, resetting, or allowing the watchdog to reset the MCU.

No step in this fatal path shall be described as guaranteed.

An IRQ may latch a preallocated fatal code/state, but must not format messages,
allocate, wait for network traffic or traverse arbitrary callbacks. The trusted
non-IRQ fail-safe path consumes the latch where execution integrity permits.

---

## 6. Luna Operational Output

A platform may provide one dedicated hardware output indicating whether Luna currently claims normal operational status.

Its electrical semantics are fixed:

- **LOW — MCU/Luna is not asserting a normal working condition**
- **HIGH — Luna has explicitly entered normal operation**

The output should default to LOW through hardware where practical.

It shall remain LOW during:

- reset;
- early boot;
- Luna initialization;
- application setup;
- detected fatal conditions;
- fail-safe recovery state.

It may transition to HIGH only after all required initialization and setup steps have completed successfully and Luna has positively accepted normal control operation.

> **HIGH must be earned. LOW is the default.**

### 6.1 Fatal Access

The operational output is special infrastructure and should not depend on the normal runtime GPIO abstraction.

Where practical, the MCU-specific implementation should provide the shortest possible direct hardware operation for forcing the output LOW.

This path should avoid dependencies on:

- Zephyr GPIO device objects;
- Luna device management;
- dynamic memory;
- mutexes;
- schedulers;
- normal driver state.

A direct MCU register write is preferred where appropriate.

The necessary pin configuration, clocks, direction and hardware setup shall already have been completed before normal runtime operation.

### 6.2 Not a Safety Function

The Luna operational output is explicitly a **best-effort status signal**.

Luna does not guarantee that every possible hardware or software failure can force the signal LOW.

External hardware may use the signal for any desired purpose, including:

- removing an enable signal;
- informing another controller;
- triggering an external shutdown mechanism;
- diagnostic indication.

The interpretation of the signal and any safety-related action performed in response to it are responsibilities of the surrounding system design.

---

## 7. Watchdogs, Brownout Detection and Supervisors

Watchdogs, brownout detectors, supervisory MCUs, heartbeat monitoring and similar mechanisms are important independent layers of robustness.

None of them provides perfect fault coverage.

Complex systems may use an independent supervisory controller whose primary task is to verify the behaviour of other controllers. Such monitoring may include more than simple heartbeat messages and may verify changing values, sequence counters, timing constraints or challenge/response behaviour.

LunaPLC treats these mechanisms as complementary layers rather than absolute guarantees.

> **Robustness is built from multiple independent layers. No individual layer shall be assumed infallible.**

Systems requiring certified functional safety must use an architecture and development process appropriate to that requirement.

### 7.1 Configurable FATAL termination policy

Owner decision 2026-09-17: the current multicore work package explicitly selects
the automatic restart branch below. Permanent halt is not its normal configured
terminal behaviour. Future minimum-8-KiB EEPROM fatal logging is separate work;
logging failure never prevents restart. Historical N947 halt-policy qualification
below describes the old bring-up, which must be migrated before claiming the new
runtime watchdog contract is implemented.

Every MCU/SPS image has exactly one FATAL termination policy. Individual
drivers, services and applications shall not choose their own terminal action
after entering the central FATAL path.

The recommended default is:

```text
FATAL -> minimal diagnostic record -> fail-safe -> permanent safe halt
```

This default is used whenever automatic recovery is absent, disabled, invalid
or cannot be executed reliably. It reflects that a processor reset does not
prove that the cause of a severe failure has disappeared.

For a deliberately assessed application, especially a largely unattended
system where a permanent halt would create the greater operational risk, the
MCU/SPS configuration may explicitly enable:

```text
FATAL -> minimal diagnostic record -> fail-safe
      -> bounded diagnostic/cooldown interval -> controlled restart
```

Automatic FATAL recovery is a static deployment policy, not a dynamic service
decision. A suitable target-local configuration authority is
`mcu_parameter.h`. The intended configuration contract is equivalent to:

```c
/* Missing or zero selects the recommended permanent-halt default. */
#define LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART 0

/* Used only when automatic restart is enabled. */
#define LUNA_FATAL_RECOVERY_COOLDOWN_MS 3000U
```

The cooldown must be finite and bounded. It permits best-effort transmission
of already buffered and final FATAL diagnostics, but successful logging is
never a condition for reaching the configured halt or restart action. The
implementation must impose a deadline even if the diagnostic UART or another
sink no longer makes progress.

The central implementation provides deliberately small platform hooks for
architecture-specific fault-register capture, board fail-safe entry and final
pre-reboot bookkeeping. These hooks must not select the terminal policy and
must not allocate, sleep, lock, wait for communication or call ordinary
services. An image without physical process outputs may keep its board
fail-safe hook empty; stopping cyclic execution is then the only software
action available at that layer.

Where a hardware watchdog is available, its timeout should exceed the chosen
diagnostic cooldown. Normal cyclic execution feeds it; the FATAL path does
not. The controlled reboot therefore gets the first opportunity, while a
stalled fatal handler retains an independent reset fallback. Pausing the
watchdog while halted by a debugger is recommended for development images.

For the N947 0.1.3 proof of concept, the permanent-halt normal policy stops the
inherited boot watchdog only after accepted setup. Boot trials and SAFE firmware
maintenance deliberately retain reset-based recovery to restore the prior set.
This is a target policy boundary, not a service choosing a new FATAL terminal
action. Selecting automatic normal recovery retains the regular watchdog.
The MCU adapter must stop the functional watchdog clock: the current MCUX
`wdt_disable()` only gates the register interface on N947 and did not prevent
a measured reset at the watchdog deadline. See the
[component-set policy](monitor/firmware-set-update.md).

On Cortex-M the cooldown deadline uses the DWT cycle counter. The normal
SysTick-based Zephyr cycle accumulator is unsuitable here because its interrupt
cannot extend the accumulated time after Zephyr has locked interrupts for the
fatal policy. This fatal-only clock choice does not alter normal scheduling or
timekeeping.

When automatic restart is enabled:

- fail-safe is entered before any cooldown or restart;
- normal SPS cycles and ordinary services do not continue during cooldown;
- no allocation, network acknowledgement or application callback is required;
- a minimal retained FATAL/reset record should distinguish this controlled
  recovery attempt from an unexplained reset where the platform supports it;
- startup performs complete initialization and must not restore untrusted
  runtime state merely because the reset was deliberate;
- repeated FATAL events may cause repeated controlled restarts; loop detection,
  escalation or external supervision may be added by project policy, but must
  not silently bypass fail-safe.

Watchdogs, brownout detection and external supervisors remain independent
fallback layers. Enabling automatic FATAL recovery neither replaces them nor
changes their configuration or fault semantics.

---

## 8. Restart Does Not Automatically Restore Trust

A reset does not prove that the cause of a previous failure has disappeared.

Therefore, for the recommended default and for an unclassified reset:

> **An unclassified unexpected restart must not automatically return the PLC to normal control operation.**

Luna shall evaluate the available reset cause and persistent fault state as early as reasonably possible during boot.

Reset causes may include:

- power-on reset;
- external reset;
- watchdog reset;
- brownout;
- CPU lockup;
- software reset;
- platform-specific fault reset;
- unknown or ambiguous reset cause.

If Luna determines that the previous execution ended unexpectedly, or if the
reset reason cannot be classified with sufficient confidence, normal
application operation shall not automatically resume.

A reset deliberately initiated by the centrally configured automatic FATAL
recovery policy is a distinct, explicit case. Such an image may resume normal
operation only after a complete new initialization and all required setup and
admission checks succeed. It does not resume the failed execution context and
does not restore outputs or process state merely from their pre-FATAL values.

The default rule is:

> **Unknown reset history is not trusted reset history.**

---

## 9. Fail-Safe Recovery State

After an untrusted restart Luna should enter a defined recovery or fail-safe state.

In this state:

- the Luna operational output remains LOW;
- normal PLC control execution is not automatically resumed;
- previous runtime state is not assumed to remain valid;
- outputs are not restored merely from their previous software state;
- diagnostic and recovery services may be initialized where they can be trusted;
- an explicit recovery policy may determine how normal operation can later be authorized.

Within Luna, **fail-safe** means that Luna refuses to claim normal control operation.

It does **not** mean that Luna guarantees the physical machine has reached a process-safe state.

The latter is a property of the complete machine and safety architecture.

---

## 10. Expected Restart

Some resets are intentional, for example:

- firmware update;
- explicitly requested reboot;
- controlled configuration change.
- a controlled restart selected by the image-wide automatic FATAL recovery
  policy.

Platforms may provide a retained marker allowing Luna to distinguish an intentionally requested restart from an unexpected software reset.

Such a marker must be written before the controlled reset and validated during the following boot.

A normal software-reset reason alone shall not necessarily be sufficient evidence that the restart was intentional.

The implementation of retained restart information is platform-specific and must itself fail conservatively.

---

## 11. Setup Shall Be Transactional Where Practical

Initialization and setup code should avoid leaving partially established configurations behind after failure.

Where reasonably practical:

> **An operation either establishes its documented valid state or reports failure without presenting the incomplete result as operational.**

A failed setup must not be converted into normal runtime merely because some components initialized successfully.

Required components must explicitly complete setup before Luna may assert normal operational status.

Optional components may fail independently only where the system configuration explicitly permits continued operation without them.

---

## 12. Diagnostics Must Not Become a Dependency of Failure Handling

Diagnostics are important, but preserving diagnostics is secondary to preserving defined failure behaviour.

Error reporting should therefore be proportional to the remaining level of trust.

For ordinary errors, the normal logging infrastructure may be used.

For serious invariant violations, only infrastructure known to remain valid should be used.

For execution-integrity failures, diagnostic collection shall be minimal and best effort.

A fatal path must not depend on successful logging. A configured diagnostic
cooldown is permitted only when it is bounded and the terminal halt or restart
still occurs if the diagnostic sink is full, unavailable or defective.

In particular, Luna shall never continue operating in an untrusted state merely to produce better diagnostics.

The common monotonic-counter, provider and streaming-report direction is
defined in [System Diagnostics](system-diagnostics.md). Diagnostic collection
must be bounded and must never allocate or assemble an unbounded report in a
realtime path.

---

## 13. Application Safety Is Separate From Luna Integrity

Luna can determine that it no longer trusts its own ability to execute normal PLC control.

Luna generally cannot determine the universally correct physical safe state of a machine.

For example, depending on the application:

- switching an output OFF may be safe;
- keeping that output ON may be safer;
- an actuator may require controlled braking;
- a valve may need to remain energized;
- another independent controller may need to perform the shutdown.

Therefore Luna Core shall not define a universal machine-safe output state.

Applications with safety requirements must implement these requirements using appropriate system architecture, which may include:

- external interlocks;
- safety relays;
- hardware enable paths;
- independent watchdog circuitry;
- supervisory controllers;
- redundant controllers;
- dedicated or certified safety PLCs.

---

## 14. Design Principle

All LunaPLC subsystems should follow the same hierarchy:

**Valid operation → continue normally.**

**Expected error → reject or handle it explicitly.**

**Local failure → contain it where possible.**

**Broken system invariant → escalate instead of hiding it.**

**Execution environment no longer trustworthy → stop relying on complex software and fail with the smallest available trusted path.**

The objective is not to make failure impossible.

The objective is to ensure that every failure Luna can detect moves the system toward a more defined state rather than a less defined one.
