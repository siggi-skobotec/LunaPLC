# Luna-PLC — Agent Instructions

Purpose: coding-agent context. Do not duplicate the project overview from `README.md`.

## READ FIRST

For every non-trivial task:

1. `README.md` — canonical project identity, goals, offline/open-source/open-hardware philosophy, repository scope.
2. Public headers of the affected subsystem.
3. Relevant files under `docs/`.
4. Existing implementation and tests.

Authority by scope:

```text
README.md            high-level project direction
AGENTS.md            cross-cutting agent/code rules
docs/<subsystem>/    subsystem architecture and canonical design decisions
public headers       local API/ownership/timing contracts
implementation       current state, not automatically design authority
```

If these disagree: do not guess silently. Identify and resolve/report the conflict.

## REPOSITORY BOUNDARY

`luna-plc/` is the Git repository.

Sibling workspace directories such as `../bootloader`, `../build`, `../modules`, `../zephyr` are generated/external. Do not modify persistent state outside the repository unless explicitly requested.

Exception authorized by the project owner: use workspace `../temp/` for task-local
test outputs, intermediate exports and temporary analysis files. Do not recreate
`luna-plc/temp/`. Read [temporary workspace data](docs/luna_os/development/temporary-workspace-data.md)
for path resolution, retention and cleanup rules. This permission does not extend
to other sibling directories or override tool sandbox permissions.

```text
docs/               architecture/design documentation
hardware/           published hardware design sources/exports
scripts/bootstrap/  workspace bootstrap
scripts/luna/       Luna tooling
src/apps/           concrete firmware roles
src/boards/         Zephyr board/target descriptions
src/common/         generic code independent from LunaOS
src/config/         shared configuration
src/luna_os/        LunaOS runtime + integrated subsystems
zephyr/module.yml   Zephyr module metadata
```

`zephyr/module.yml` belongs there; it is not board data.

`docs/hardware/` = documentation.
`hardware/` = KiCad/PDF hardware design data.

## TERMINOLOGY

```text
Luna-PLC  complete project/platform
LunaOS    embedded runtime
DeSAB     native Luna inter-node communication
```

Do not introduce new `LunaRTOS` / `luna-rtos` naming. Existing occurrences are legacy; migrate only deliberately.

## HARD ARCHITECTURE RULES

- Local hardware owner performs time-critical control.
- DeSAB is coordination/communication, never a hard-real-time dependency.
- Luna nodes are intelligent controllers, not dumb remote I/O.
- Application APIs describe physical/process meaning, not routing/bus/register details.
- Third-party/native protocols terminate at the Luna node owning that interface.
- Generic code must not depend on one board/transport unless responsibility requires it.
- Runtime resource use must remain bounded and predictable.
- Interrupt handlers must be atomic, minimal and strictly bounded as defined in
  `docs/luna_os/realtime-execution.md`. They acknowledge/capture hardware and
  publish only consistent fixed-size state; preparation, parsing, policy,
  formatting and other post-processing belong outside interrupt context.
  The prepared HF hardware-event path may perform bounded atomic GPIO/ADC
  trigger actions as specified in `docs/luna_os/development/hf-system-events.md`.
  Its configurable interrupt frequency must derive an exact 1-kHz logical tick;
  Main/FastRun timing and FATAL deadlines refer to logical ticks, not HF IRQs.
- The 10 ms LunaOS Main frame reserves 2 ticks for Input, 4 for Processing,
  2 for Output and 2 as explicit recovery margin. Timing overruns are measured
  and classified according to `docs/luna_os/realtime-execution.md`. One
  incomplete Main work continues while later nominal Main work is dropped.
  FATAL occurs only after five consecutive complete 10 ms Main-frame
  deadlines (50 timer ticks) pass without completion. Separate overruns are
  never accumulated into FATAL. FastRun remains active on current 1 kHz ticks
  and stale invocations are never replayed.
- E31B UART/PIT and binary FATAL follow `docs/luna_os/development/e31b-pit-uart.md`.
  Zephyr configures UART hardware; Luna exclusively services its FIFOs at
  10 kHz after setup handoff. No UART IRQs or runtime console bypass remain.
- `cLuna::ms()` is advanced exclusively by the hardware-timer ISR before
  scheduler wakeup. Scheduler backlog must not stop, reconstruct or become a
  second writer of the authoritative LunaOS clock.
  E31B increments once per ten serviced PIT callbacks, at callback entry;
  detected service gaps are counted without estimating or replaying lost time.
- Dynamic allocation is permitted during setup/initialization for objects whose storage is required for the remaining runtime.
- Every such allocation must be checked for failure and setup must fail deterministically if the required memory cannot be obtained.
- Once normal real-time operation has started, real-time paths must not perform dynamic allocation, deallocation, or resizing.
- Prefer static storage, fixed buffers, bounded queues, pools, and explicit ownership where they are appropriate.
- Resource exhaustion is an expected state and must be handled deterministically.
- Offline/full operation must not require cloud, activation, license server, remote AI, or permanent Internet.
- Master is a configured runtime role; do not add dynamic master migration without explicit architecture revision.
- `DEGRADED` behavior is application policy; runtime provides mechanism, not machine-specific safety decisions.
- FATAL terminal behavior is one central MCU/SPS policy; individual services
  never choose it. The recommended fallback default is permanent fail-safe
  halt. Controlled automatic restart is permitted only when explicitly enabled
  for the target as defined in `docs/luna_os/error-handling.md`.

## MULTICORE AND USER-MEMORY WORK

Before changing core roles, inter-core communication, shared storage or PLC-object
allocation, read the binding [Multicore](docs/luna_os/multicore.md) and
[User-Memory](docs/luna_os/user-memory.md) guidelines. All PLC objects must use
User-Memory; on multicore its backing is shared even for logically core-local
objects. Physical placement does not grant access rights. The older work order
is historical; bring-up reports describe verified implementation, not exceptions
to the design. Remaining migration gaps must be stated explicitly.

## DeSAB WORK

Before changing packet/routing/discovery/commissioning/security or transport code, read the [DeSAB documentation index](docs/luna_os/DeSAB/README.md) and every document it identifies for the affected scope. The core documents are:

- [packet structure](docs/luna_os/DeSAB/packet-structure.md)
- [protocol behaviour](docs/luna_os/DeSAB/protocols.md)
- [network topology](docs/luna_os/DeSAB/network-topology.md)
- [stack and network architecture](docs/luna_os/DeSAB/stack-architecture.md)
- [UART transport](docs/luna_os/DeSAB/uart-transport.md), when UART transport is affected

Do not rely on old paths in comments/history.

Critical DeSAB invariants:

- raw packet is transport-independent
- packet carries final logical source/destination
- transport-native addressing stays outside the raw packet
- generic routing and transport endpoint resolution are separate
- router does not require application payload interpretation
- packet memory/ownership stays bounded
- wire-format changes are compatibility-sensitive

The design docs intentionally leave some decisions open. Do not make an unresolved detail canonical just because one implementation is convenient. If a task requires such a choice, make it explicit and update the relevant design document.

For identity, commissioning, placement protection, routing assistance, master topology, and `DEGRADED` behavior: read the [topology document](docs/luna_os/DeSAB/network-topology.md); do not reproduce those rules from memory.

Before changing the global namespace or device lifecycle, read the current:

- [namespace architecture](docs/luna_os/namespace/namespace-architecture.md)
- [Device Registry](docs/luna_os/devices/device-registry.md)
- [device booking](docs/luna_os/devices/device-booking.md)
- [application/hardware ownership boundary](docs/luna_os/application-hardware-architecture.md)

## CODE PLACEMENT

```text
src/apps/       role-specific application/firmware
src/boards/     board, SoC/core, Devicetree, board config
src/luna_os/    LunaOS/runtime-specific logic and subsystems
src/common/     genuinely generic helpers only
src/config/     shared project configuration
scripts/luna/   reusable development/build tooling
scripts/bootstrap/
                workspace bootstrap only
docs/           architecture/design explanation
hardware/       hardware design source/export
```

Rules:

- Shared runtime logic does not belong in an app.
- LunaOS-specific logic does not belong in `src/common/`.
- Transport-specific behavior stays below transport-independent APIs.
- Do not create a second source of truth for configuration or architecture.
- Do not treat generated workspace content as repository source.

## CHANGE RULES

- Understand the existing path before adding a parallel one.
- Prefer small coherent changes; avoid unrelated refactors.
- Preserve layer boundaries and explicit ownership/lifetime.
- Reuse existing abstractions where responsibilities match.
- Do not invent protocol constants, wire layouts, security behavior, hardware facts, or undocumented assumptions.
- Preserve compatibility unless the task explicitly changes it.
- Make compatibility breaks visible in code + docs.
- Update docs when architecture, public API, wire behavior, ownership/lifetime rules, or previously-open design decisions become canonical.
- Do not dump subsystem detail into `README.md`.
- Do not duplicate README philosophy into `AGENTS.md`; reference it.
- Public headers should document relevant responsibility, ownership, timing/ISR context, layer boundaries, and error/exhaustion behavior.
- Do not modify Git history/remotes, credentials, external systems, or physical hardware without explicit approval.

## VERIFICATION

Use the project tooling described in `README.md`.

Before completion, where practical:

```text
build affected target(s)
run relevant tests
check unintended/generated changes
update required docs
report exactly what was/was not verified
```

Never claim a build/test/flash succeeded unless it actually ran successfully.

## LICENSE

Software: **Apache-2.0**.

Do not assume the software license applies to `hardware/`; hardware files have separate licensing terms.

Follow existing repository header/SPDX conventions when adding new source files.
