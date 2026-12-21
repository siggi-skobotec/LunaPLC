# Luna Application and Hardware Ownership Architecture

Status: canonical cross-subsystem guideline

Accepted follow-on: [multicore shared ownership](multicore.md) extends this
local model with one physical owner core and setup-bound client representatives.
The Registry retains logical device ownership; `cSharedMemory` supplies backing
storage, while each driver owns its delegated communication protocol. Owner/client
endpoints are one device relationship, not competing hardware owners. Common
namespace topology uses shared-safe identities with local executable bindings.
[User-Memory](user-memory.md) mandates the backing of all PLC objects; local
method bindings do not authorize separate authoritative heap-backed PLC data.
Scope: boundary between concrete firmware hardware description, Zephyr,
Luna Device Registry, booking subsystems and runtime lifetime.

Device registration details are defined in the
[Device Registry guideline](devices/device-registry.md), and operational
acquisition in [Device Booking](devices/device-booking.md). Namespace behaviour
is defined in the [Namespace Architecture](namespace/namespace-architecture.md).
This document states only the cross-layer ownership boundary; those referenced
documents remain authoritative for their detailed APIs and failure rules.

---

## 1. Core boundary

The concrete App describes which physical resources of one PCB/SoC are exposed
to Luna during setup. It does not create a second owner for Zephyr devices.

```text
Zephyr
    owns low-level struct device instances
        |
        | non-owning handle/specification
        v
Luna Device Registry
    owns Luna device representations
        |
        | non-owning booking reference
        v
Luna subsystem/runtime driver
```

Depending on device type, a Luna representation may hold:

- a non-owning `const struct device*`;
- a copied `gpio_dt_spec`;
- a copied `adc_dt_spec`;
- another suitable Zephyr handle/specification;
- no Zephyr resource for a virtual device.

The App owns its firmware configuration and the lifetime of App-local values it
passes by reference. Zephyr retains ownership of Zephyr device instances. The
Device Registry owns the Luna hardware representation created during setup.

---

## 2. App responsibility

Each concrete firmware provides one long-lived App derived from `cLuna`. The
App is hardware-specific and determines:

- which physical resources are exposed to Luna;
- which resources remain reserved for board/debug/safety functions;
- which Luna setup APIs are invoked;
- which project/MCU configuration is used;
- which setup failures are intolerable.

Only explicitly registered resources become available to higher Luna layers.
The App does not automatically mirror every Zephyr Devicetree object into the
Luna namespace.

---

## 3. Device registration

Registration makes one resource structurally known to Luna:

```text
Zephyr handle/spec
    -> Luna Device Registry object
    -> typed non-owning namespace leaf
```

The Registry-owned object remains stable until shutdown/restart. Registration
does not promise suitability for a later operational role; the detailed
registration contract is defined only in the Device Registry guideline.

---

## 4. Device booking

The component that knows the intended use books, validates and configures the
registered device during setup. Operational resources belong to that booking
layer. A generic UART therefore does not own DeSAB framing buffers, and a
DeSAB transport does not own the Registry or Zephyr UART object. Detailed
policies and failure behaviour are defined only in Device Booking.

---

## 5. DeSAB UART example

```text
Zephyr
└── owns UART7 struct device
        |
        | App exposes handle during setup
        v
Luna Device Registry
└── owns cUART representation for physical UART7
        |
        | booked non-owningly
        v
cLunaNet
└── owns cDeSAB_UART_Device
        ├── owns DeSAB UART parser/encoder state
        └── owns DeSAB transport RX buffer
```

The App neither owns `cUART` after successful Registry creation nor owns the
DeSAB transport. The canonical physical instance remains UART7 for diagnostics;
it is not cosmetically renamed UART0.

The exact UART transport rules are defined in the
[DeSAB UART Transport guideline](DeSAB/uart-transport.md).

---

## 6. Other hardware representations

The same ownership boundary applies without forcing every type into a common
operational base class:

Examples:

```text
copied gpio_dt_spec -> Registry-owned Luna GPIO representation
copied adc_dt_spec  -> Registry-owned Luna ADC-channel representation
const device*       -> Registry-owned Luna CAN/UART representation
no Zephyr object    -> Registry-owned virtual Luna device
```

UART, GPIO, ADC and CAN remain heterogeneous. Only genuinely shared identity,
publication and lifetime semantics belong in generic infrastructure.

---

## 7. Lifetime

The normal lifetime is:

```text
Zephyr hardware/device lifetime
|--------------------------------------------------|

cLuna and Device Registry lifetime
|--------------------------------------------------|

Registry-owned Luna device
    |----------------------------------------------|
    created during setup

booking subsystem object
        |------------------------------------------|
        created/configured during setup
```

Rules:

- Zephyr handles referenced by a Luna device remain valid for its lifetime;
- Registry-owned objects outlive namespace leaves and booking references;
- booking objects never own their registered hardware representation;
- destructors/shutdown order must release higher-level users before Registry
  devices;
- no setup-local borrowed buffer may become a runtime dependency.

Registered receive services, scheduler callbacks and other non-owning runtime
targets likewise have system lifetime. They are directly or indirectly owned by
the static/superglobal `cApp`, `cLuna` or another object with the same lifetime.
The embedded RUN/FATAL model does not perform ordinary C++ teardown. Host tests
that destroy fixtures must first stop all scheduler and callback activity.

---

## 8. Setup-time allocation and sealing

Registry and subsystem objects may use checked setup allocation for long-lived
runtime storage. Before RUN, Registry, Namespace and structural bookings are
sealed. Runtime introduces no devices, booking relationships or hotplug
topology and performs no structural allocation or resizing.

An intolerable setup error immediately uses the central Luna fatal/fail-safe
path and prevents RUN. Aggregated setup reporting is deferred as documented in
[DeSAB Stack and Network Architecture](DeSAB/stack-architecture.md).

---

## 9. Script Interpreter boundary

Today the C++ App drives setup APIs. A future Script Interpreter may drive the
same APIs from generated project configuration.

The interpreter can select only resources that the concrete firmware has
explicitly exposed. It cannot create physical hardware absent from the PCB,
Devicetree or firmware configuration.

```text
firmware/App
    declares allowed hardware resources

setup C++ or future script
    registers/books supported Luna roles
```

---

## 10. Architecture invariants

1. Zephyr owns its low-level device objects.
2. The App explicitly selects which hardware is exposed to Luna.
3. The Luna Device Registry owns Luna hardware representations.
4. Namespace leaves reference these representations non-owningly.
5. Registration and operational booking are separate setup operations.
6. The booking subsystem validates/configures its required use.
7. Protocol-specific buffers belong to the protocol/transport layer.
8. Device classes are heterogeneous and do not require a universal operational
   vClass.
9. Physical hardware identifiers are preserved for diagnostics.
10. All lifetime dependencies remain valid until runtime ends.
11. Registry, namespace and structural booking are sealed before RUN.
12. Current runtime provides no general-purpose hotplug/reconfiguration model.
