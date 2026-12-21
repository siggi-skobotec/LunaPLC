# Luna-PLC

> **Open. Transparent. Modern.**
>
> **Development status: Pre-Alpha** — Luna-PLC is under active development. Interfaces, architecture and supported hardware may still change.

**Luna-PLC** is an open-source PLC and embedded automation platform built around modern microcontrollers, SoCs and Zephyr. It combines distributed control, open hardware, deterministic local execution and modern engineering tools with one central goal: industrial control should remain understandable, adaptable and fully usable without proprietary cloud services or license servers.

## What Luna-PLC stands for

- **Open source from software to hardware** — source code, protocols, tools, documentation and the hardware designs of publicly sold Luna-PLC components are intended to be inspectable and reusable.
- **Low-cost hardware with modern performance** — current high-performance MCUs and SoCs are used instead of relying on expensive proprietary PLC hardware.
- **Distributed intelligence** — Luna nodes are autonomous controllers. Time-critical tasks stay close to the sensors and actuators they belong to.
- **Modern operation with a low entry threshold** — technicians with solid basic technical knowledge should be able to operate, diagnose and commission a system without mastering a vendor-specific PLC ecosystem first.
- **Programs that describe the machine** — control applications should focus on physical functions and understandable plant roles instead of exposing communication and implementation details unnecessarily.
- **Modern programming concepts** — Luna-PLC is designed for current and future engineering workflows, including intelligent and AI-assisted tools where they provide real value.
- **Offline-first and vendor-independent** — full functionality must not depend on an external cloud, activation service, proprietary server infrastructure or license server.
- **Two deployment models, one platform** — Luna-PLC can be used as a conventional PLC or embedded directly into a device that needs its own local controller.

---

## Getting started with `luna.py`

`luna.py` is the central workspace, build and flashing tool for Luna-PLC.

### Bootstrap

Start with:

**[`scripts/bootstrap/luna.py`](scripts/bootstrap/luna.py)**

Create an **empty directory with at least 10 GB of free space**, place the bootstrap script there and run it:

```bash
mkdir luna-workspace
cd luna-workspace

# Copy scripts/bootstrap/luna.py into this directory
python3 luna.py
```

The bootstrap script creates and prepares the remaining workspace automatically, including the Luna-PLC repository, Zephyr and the required dependencies.

After bootstrap, use the workspace `luna.py` launcher.

### Find available targets

```bash
./luna.py list
```

Additional information and available commands:

```bash
./luna.py info
./luna.py --help
```

### Build firmware

```bash
./luna.py build <BOARD> <MCU> <CORE>
```

For a complete multi-core build where supported:

```bash
./luna.py build <BOARD> <MCU> full
```

### Flash firmware

After a successful build:

```bash
./luna.py flash
```

For repeated programming of a prepared Intel HEX, bypass West and the build:

```bash
./luna.py --offline --no-update-check flash-file firmware.full.hex --device MCXA156 --probe I3O0AJVK1NDQQ
```

This invokes LinkServer directly, validates HEX record checksums, and does not
load the board database or rebuild firmware. `--dry-run` prints the command
without accessing hardware. Omit `--probe` when only one probe is connected;
use `--linkserver /path/to/LinkServer` for a custom installation. The selected
HEX determines programmed addresses: use a full image including MCUboot for a
fresh MCU. This raw programming path does not check project compatibility or
firmware signatures and does not request a mass erase or probe firmware update.

### Open the local monitor

For firmware exposing the Luna Monitor UART, start the loopback-only web
interface with:

```bash
./luna.py monitor /dev/ttyUSB0 --open-browser
```

Prefer a stable `/dev/serial/by-id/...` path for permanent installations. The
generic System page displays firmware identity, a timing indicator and CPU/RAM
status. Supported projects add a separate tab; L260009 provides sensor/CAN state
and explicit power/dewpoint controls there. See the
[generic monitor guide](docs/luna_os/monitor/generic-system-page.md).

L260007 and L260009/N947 expose a separate application-side firmware-update
channel. Add `--update-port /dev/serial/by-id/UPDATE_INTERFACE` to enable the
monitor's signed-image preview and update page. New 0.1.3 full builds produce
`build/luna-update.lunafw` containing the complete signed component set. Updates
run after cyclic Shutdown reaches SAFE; MCUboot verifies the set after reset,
and all required components must pass startup before joint acceptance. See
[USB firmware sets](docs/luna_os/monitor/firmware-set-update.md).

For parallel read-only testing, keep the monitor running and use
`./luna.py monitor-test --duration 600`. Other programs can read the same
cached JSON data without opening the UART. See the
[Luna.py Monitor API reference](docs/luna_os/monitor/luna-py-api.md) for endpoints,
freshness rules, event cursors and machine-readable test output.

---

## Documentation

This README describes the identity and direction of Luna-PLC. Detailed technical decisions belong in the [`docs/`](docs/) directory.

Important areas include:

- [`docs/luna_os/`](docs/luna_os/) — LunaOS architecture, runtime concepts and integrated subsystems
- [German bootloader handbook](Dokumente/Bootloader-Handbuch.md) — partitions, boot/update sequences, implementation, CLI and web operation
- [Bootloader design guidelines](docs/luna_os/bootloader/design-guidelines.md) — canonical English architecture and implementation contracts
- [`docs/luna_os/monitor/`](docs/luna_os/monitor/) — compact Luna monitor services, UART protocol, Python bridge and portable web frontend
- [`docs/hardware/`](docs/hardware/) — hardware-related documentation
- [`AGENTS.md`](AGENTS.md) — concise repository and architecture guidance for Codex and other development agents

The README is the canonical high-level description of the project. More specialized documents should extend it rather than redefine its philosophy.

---

## Open software and open hardware

Open source is a core design principle of Luna-PLC, not only a software license choice.

The project aims to keep the technologies required to understand, build, operate and maintain a Luna system transparent and documented. This includes software, protocols, development tools, configuration formats and the hardware that forms the platform.

Hardware products that are publicly sold as Luna-PLC components are published in [`hardware/`](hardware/). The repository contains the corresponding **KiCad design files** together with **PDF exports of schematics and board layouts**.

The intention is simple: a user should not need privileged vendor-only information to understand how a Luna-PLC system works.

---

## Distributed control

Luna-PLC is built around decentralized controllers rather than one central CPU surrounded by passive remote I/O.

Individual nodes should handle suitable control tasks locally and communicate higher-level state and commands across the system. This keeps fast control close to the physical process, reduces unnecessary dependencies between devices and allows parts of a machine to retain useful autonomy.

The network coordinates the controllers; it should not become an unnecessary requirement for every local control decision.

---

## Designed to be understandable

A control program should primarily describe the machine and its process.

Where possible, users should work with understandable functions, physical values and plant roles rather than low-level implementation details. Technical detail must remain available for diagnosis and development, but it should appear where it is useful rather than dominate normal operation.

The same principle applies to commissioning: Luna-PLC should automate what can be determined reliably and ask the operator only where a real decision is required.

---

## Modern engineering without external dependency

Luna-PLC is intended to support modern development methods instead of reproducing traditional PLC workflows unchanged.

Future tooling may include graphical interfaces, higher-level programming methods, conversational assistance and AI-assisted development — including workflows that today might be described as *vibe coding*.

These tools are optional layers above the control system.

A generated control application must remain local, inspectable, versionable and executable without depending on the cloud service, AI model or engineering interface that helped create it.

A Luna-PLC installation should therefore remain fully usable offline.

---

## One platform, two roles

Luna-PLC is intended for both classic automation and deeply integrated embedded control.

### Conventional PLC

A Luna controller can act as the central or distributed controller of a small or medium automation system.

### Embedded controller

The same architecture can be integrated directly into a sensor, actuator, laboratory device, machine subsystem or other product that requires local control.

This makes the boundary between a PLC and an intelligent device a deployment choice rather than a completely different software architecture.

---

## LunaOS

**Luna-PLC** is the overall project.

**LunaOS** is its embedded runtime environment. It is built on Zephyr and provides the common runtime, scheduling, device abstraction and system services used by Luna firmware.

The [RTC service](docs/luna_os/rtc.md) is a fixed LunaOS component on every device. It provides optional, correctable calendar time independently of the authoritative kernel millisecond clock.

Board- and application-specific firmware lives around this common runtime rather than duplicating it.

---

## Workspace and repository layout

The bootstrap script creates a complete development workspace. Only **`luna-plc/`** is the Luna-PLC Git repository; the surrounding directories are generated or obtained from other sources.

A typical workspace looks like this:

```text
workspace/
├── bootloader/
├── build/
├── luna-plc/       # Luna-PLC Git repository
├── modules/
├── temp/           # Local test outputs and intermediate files (not Git source)
└── zephyr/
```

The repository itself is intentionally compact:

```text
luna-plc/
├── Dokumente/     # German user and implementation handbooks
├── docs/
│   ├── hardware/
│   └── luna_os/
├── hardware/
├── scripts/
│   ├── bootstrap/
│   └── luna/
├── src/
│   ├── apps/
│   ├── boards/
│   ├── common/
│   ├── config/
│   └── luna_os/
└── zephyr/
```

### `docs/`

Human-readable design and architecture documentation.

### `hardware/`

Open hardware design data for publicly available Luna-PLC hardware, including KiCad sources and PDF exports.

### `scripts/`

Project tooling. `bootstrap/` prepares a new workspace; `luna/` contains the development tooling used inside it.

### `src/`

The actual firmware source tree:

- `apps/` — application-specific firmware roles
- `boards/` — target hardware definitions
- `common/` — reusable general-purpose code
- `config/` — shared project configuration
- `luna_os/` — the LunaOS runtime and integrated subsystems

The generated workspace outside `luna-plc/` is not part of the repository and should not be treated as project source.

---

## Development principles

Luna-PLC should remain easy to understand not only for its original developers, but also for future contributors and automated development tools.

Changes should therefore preserve a few basic rules:

- keep architecture and responsibility boundaries clear
- prefer reusable solutions over board-specific shortcuts
- keep runtime behavior bounded and predictable
- document important design decisions
- keep public interfaces and formats understandable
- avoid dependencies that compromise offline operation or vendor independence

Implementation details belong in the corresponding source files and technical documents. The README should remain the concise statement of what Luna-PLC is and what the project is trying to achieve.

---

## License

Luna-PLC software is licensed under the **Apache License 2.0**.

This licensing statement applies to the software components of the project. Hardware design files are treated separately under their applicable licensing terms.
