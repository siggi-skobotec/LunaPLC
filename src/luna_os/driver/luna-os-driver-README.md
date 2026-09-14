# Luna OS Driver Structure

The `luna-os/driver` directory contains all **hardware-dependent driver implementations** used by Luna OS.

The purpose of this directory is to keep hardware access clearly separated from the hardware-independent components located in `luna-os/core`.

A central design goal of Luna OS is that higher-level components should depend on **abstract interfaces**, not on a particular MCU, peripheral implementation, or operating-system HAL.

## General Rule

Code belongs in `luna-os/core` if it can operate without knowing how the underlying hardware is implemented.

Code belongs in `luna-os/driver` if it interacts with actual hardware, directly or through a hardware abstraction layer.

For example:

```text
luna-os/core/DeSAB/
    abstract packet handling
    routing
    packet pool
    abstract bus interface

luna-os/driver/...
    UART transport
    Ethernet transport
    CAN transport
    MCU-specific hardware access
```

`DeSAB` therefore belongs to `core`, while a DeSAB-over-UART implementation belongs to `driver`.

---

# Directory Structure

Drivers are grouped according to **how they access the hardware**, rather than only by the type of hardware they control.

The intended structure is:

```text
luna-os/
├── core/
│   └── ...
│
└── driver/
    ├── zephyr/
    │   └── ...
    │
    ├── device/
    │   └── ...
    │
    └── mcu/
        └── ...
```

The three main driver categories are described below.

---

## `driver/zephyr/`

This directory contains drivers that access MCU peripherals through the **generic Zephyr driver APIs**.

These drivers should avoid direct register access whenever possible.

Typical examples are:

```text
driver/zephyr/
├── uart/
├── can/
├── ethernet/
├── gpio/
└── ...
```

A driver located here may use interfaces such as:

```cpp
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/can.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/net/socket.h>
```

For example, a DeSAB UART transport could be implemented here:

```text
driver/zephyr/DeSAB/UART/
```

The DeSAB router itself does not know that UART is being used.

The dependency is intentionally one-way:

```text
luna-os/core/DeSAB
        ▲
        │ implements abstract interface
        │
driver/zephyr/DeSAB/UART
        │
        ▼
   Zephyr UART API
```

The core implementation must never require Zephyr UART headers.

---

## `driver/device/`

This directory contains drivers for **external devices or ICs**.

These drivers may themselves use generic Zephyr APIs to communicate with the external hardware.

Examples include:

```text
driver/device/
├── audio_codec/
├── adc/
├── sensor/
├── display_controller/
└── ...
```

An external I²S audio codec, for example, may internally use:

```text
Zephyr I2C
Zephyr I2S
Zephyr GPIO
```

but it is still conceptually a driver for the **external codec**, not a generic I²S driver.

The distinction is therefore:

```text
driver/zephyr/i2s/
    abstraction or implementation of an MCU I²S interface

driver/device/example_codec/
    implementation of a particular external audio codec
    which happens to use I²S
```

External-device drivers should use generic interfaces whenever practical so that they remain portable between different MCUs.

The implemented BTT6030-2ERA high-side-switch driver follows this placement and
is documented in
[`docs/luna_os/devices/btt6030-2era.md`](../../../docs/luna_os/devices/btt6030-2era.md).

The immutable L260007 V6 thermocouple compatibility receiver is likewise an
external-device driver. Its raw UART protocol, validation boundary and
non-owning lifetime are documented in
[`docs/luna_os/devices/l260007-v6-thermocouple-link.md`](../../../docs/luna_os/devices/l260007-v6-thermocouple-link.md).

The bounded MOTORTECH NOx device and its two-sensor Zephyr CAN endpoint are
documented in
[`docs/luna_os/devices/motortech-nox-56-03-003.md`](../../../docs/luna_os/devices/motortech-nox-56-03-003.md).

---

## `driver/mcu/`

This directory contains drivers that access MCU- or SoC-specific hardware **directly**, bypassing the normal Zephyr HAL where necessary.

Typical reasons include:

- no suitable Zephyr driver exists,
- the Zephyr abstraction does not expose a required hardware feature,
- special initialization is required,
- direct access is required for performance or timing reasons,
- vendor-specific hardware has no useful generic equivalent.

These drivers should be organized by manufacturer and MCU or SoC family.

For example:

```text
driver/mcu/
├── nxp/
│   ├── mcxe31b/
│   ├── mcxn947/
│   └── imx8mm/
│
└── ...
```

Code in this directory may use:

```text
memory-mapped registers
vendor SDK definitions
SoC-specific registers
interrupt-controller details
special DMA engines
inter-core communication hardware
```

Such drivers are intentionally platform-specific.

Their hardware dependency should therefore be obvious from their directory location.

---

# Choosing the Correct Directory

When adding a new driver, use the following rule of thumb:

```text
Is it hardware independent?
    YES → luna-os/core

Does it control an external component?
    YES → luna-os/driver/device

Does it use a generic Zephyr API to access MCU hardware?
    YES → luna-os/driver/zephyr

Does it directly access MCU/SoC-specific hardware?
    YES → luna-os/driver/mcu
```

Examples:

```text
DeSAB routing engine
→ core/DeSAB

DeSAB UART transport using Zephyr UART API
→ driver/zephyr/DeSAB/UART

LAN interface using Zephyr Ethernet API
→ driver/zephyr/Ethernet

External I²S codec using Zephyr I²C + I²S APIs
→ driver/device/<codec-name>

Direct i.MX8M MU register access
→ driver/mcu/nxp/imx8mm

Direct MCX E31B peripheral workaround
→ driver/mcu/nxp/mcxe31b
```

---

# Dependency Direction

A lower-level hardware implementation may depend on an abstract core interface.

The reverse dependency should be avoided.

Good:

```text
driver → core
driver → Zephyr
device driver → generic driver API
```

Bad:

```text
core → specific UART implementation
core → specific MCU
core → specific Zephyr peripheral driver
```

For example, the abstract DeSAB bus interface may be defined in:

```text
core/DeSAB/Bus.hpp
```

while implementations may exist in:

```text
driver/zephyr/DeSAB/UART/
driver/zephyr/DeSAB/Ethernet/
driver/zephyr/DeSAB/CAN/
```

The DeSAB router communicates only through the abstract bus interface and must not care which implementation is behind it.

---

# Portability

The directory structure also gives an indication of how portable a driver is expected to be.

Roughly:

```text
core/
    highest portability

driver/device/
    usually portable if generic interfaces are used

driver/zephyr/
    portable between hardware supported by equivalent Zephyr APIs

driver/mcu/
    explicitly MCU/SoC specific
```

Direct hardware access is not forbidden.

However, it should be a deliberate decision and clearly visible in the source tree.

---

# Design Principle

The goal is not to eliminate hardware-specific code.

The goal is to **contain it**.

Higher-level Luna OS components should remain independent of:

- the selected MCU,
- the selected transport medium,
- the selected peripheral implementation,
- and, wherever practical, the selected HAL.

This allows abstract subsystems such as DeSAB to remain stable while the underlying implementation can change from UART to CAN, Ethernet, or another transport without modifying the networking core.
