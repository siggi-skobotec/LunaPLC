# LunaPLC Device Booking

Status: canonical device-booking guideline

Accepted multicore extension (initial N947 endpoint implementation; complete generic integration remains TODO): see
[shared booking](../multicore.md#6-mcu-wide-namespace-devices-and-booking) and
[device management](../multicore.md#8-minimal-device-management-and-setup-ownership-transfer).
Booking fixes the owner/client relationship and reserves its driver-owned shared
region during setup. Local endpoint representatives share one authoritative
booking identity; they cannot independently reconfigure the hardware. Namespace
visibility is not permission to use a device. General Ethernet socket forwarding
is excluded; Ethernet exposes remote status and bounded management only.

All device representatives will support the minimal management handshake, with
device-specific supported commands. This deliberately extends the non-goal of
universal operational methods: it does not introduce a universal data-plane
read/write API. ILLEGAL is reported to the SPS for contextual policy, not made
an automatic driver FATAL. Enabling/disabling an already booked device does not
create a runtime rebooking or hotplug contract.

## Purpose

This document defines how a Luna subsystem acquires and configures a
Registry-owned device for an operational role. Device creation and publication
are defined in [Device Registry](device-registry.md); the global hardware
boundary is defined in
[Application and Hardware Ownership](../application-hardware-architecture.md).

> **Registration makes a resource known. Booking validates and establishes one
> concrete operational use.**

---

## 1. Responsibility

The booking component is the first layer that knows what it needs from the
device. It is therefore responsible for:

- validating availability and the relevant exclusive/shared-use policy;
- validating capabilities required by this use;
- selecting operating mode and transfer parameters;
- applying supported runtime configuration;
- installing use-specific callbacks;
- allocating and owning use-specific buffers, timers and helper state;
- making failure prevent an invalid setup from entering RUN.

The Registry remains owner of the Luna device representation. Booking stores a
non-owning stable pointer/handle and never creates a parallel representation of
the same hardware.

The namespace is not involved after it has resolved a typed device. It stores
neither booking state nor operational configuration.

---

## 2. Booking policies

Different device types may legitimately require different policies, including:

- exclusive use;
- explicitly supported shared use;
- system reservation;
- script reservation;
- ownership by one subsystem for the remaining runtime.

There is no universal operational device vClass and no assumption that every
device supports sharing. A type-specific device implementation or its narrow
management layer owns the applicable booking state.

An incompatible second booking is a setup error. Silent takeover, last-writer
wins and implicit reconfiguration of an existing user are prohibited.

---

## 3. Operational validation

Booking validates only requirements relevant to the requested role. Examples
include:

- UART mode, baud rate and asynchronous transfer support;
- required callback/IRQ behaviour;
- GPIO direction, pull and event capability;
- controller role and supported I2C frequency;
- protocol-specific storage capacity;
- successful hardware reconfiguration;
- compatibility with any explicitly supported shared users.

Failure may be detected later than registration because the use-specific
requirements do not exist earlier. This is acceptable during setup provided
the error is explicit and Luna cannot enter normal RUN with an incomplete
required configuration.

The booking component does not revalidate generic namespace syntax or create a
second Registry object.

---

## 4. Zephyr initial state

The Zephyr Devicetree and driver initialization provide the low-level resource
and a safe initial state. They do not necessarily define its final Luna
operational configuration.

Where the hardware and Zephyr API permit it, the booking component may apply
the required runtime configuration during setup. It must not assume that every
Devicetree value is mutable; unsupported reconfiguration is a controlled setup
failure.

---

## 5. Resource ownership

Buffers and helpers belong to the layer that understands why they are retained.

For example:

```text
Device Registry
    owns generic cUART and its small IRQ/HW byte buffers

cLunaNet
    owns cDeSAB_UART_Device booked against that cUART

cDeSAB_UART_Device
    owns DeSAB framing/parser/encoder state and transport RX storage
```

The generic `cUART` does not acquire DeSAB packet buffers, and the DeSAB
transport does not own the Registry object or Zephyr UART device. Exact DeSAB
ownership is defined in
[DeSAB Stack and Network Architecture](../DeSAB/stack-architecture.md) and
[DeSAB UART Transport](../DeSAB/uart-transport.md).

The same rule applies to protocol timers, script buffers, filesystem state and
other helpers: they remain at the layer whose contract requires them.

---

## 6. Setup and runtime lifetime

Registration and booking are setup operations:

```text
SETUP
    symbolic path or registration handle
        -> typed Registry object
        -> book and configure
        -> create long-lived operational driver/state
        -> retain direct handle

RUN
    use retained bounded state
```

Checked dynamic allocation is permitted during setup for objects and storage
needed throughout RUN. Once setup is complete:

- booking relationships remain fixed;
- no arbitrary user takeover or topology change occurs;
- runtime paths do not allocate, deallocate or resize booking resources;
- higher-level users are destroyed/released before Registry objects during an
  orderly shutdown.

Version 1 provides no general runtime unregister, hotplug or booking teardown
contract. The orderly-shutdown rule primarily constrains host tests; normal
embedded FATAL/shutdown leaves the system-lifetime object graph intact while
RUN is no longer permitted.

No setup-local callback context or buffer may become a runtime dependency.

---

## 7. Error handling

Booking follows [Error Handling](../error-handling.md) and handles at least:

- incompatible existing booking;
- unsupported operating mode or parameter;
- unavailable required capability;
- hardware/driver readiness failure for the requested role;
- runtime-configuration failure;
- callback or helper construction failure;
- allocation failure during setup;
- booking attempted after the subsystem's setup lock.

An intolerable setup failure enters the central Luna FATAL/fail-safe path and
prevents RUN. Optional-device policy belongs to the concrete project; booking
must not silently decide that a required resource is optional.

---

## 8. Source documentation requirements

Each concrete booking API documents:

- accepted Luna device type;
- whether the reference is owning or non-owning;
- exclusive/shared policy;
- configuration applied and assumptions about Zephyr state;
- buffers, callbacks and helpers created and their owner;
- setup-only validity and runtime lifetime;
- rollback or retained side effects on failure;
- shutdown ordering where relevant.

These contracts are type-specific. They do not justify a universal
`read/write/configure/start/stop` device interface.

---

## 9. Testing requirements

Tests for a concrete booking component cover where applicable:

- successful booking from a registration handle;
- successful booking of the same object resolved by namespace path;
- exact object identity across both access forms;
- rejection of incompatible duplicate/exclusive booking;
- capability and configuration failures;
- checked allocation failure;
- correct buffer/helper ownership;
- booking state residing outside the namespace leaf;
- setup lock after finalization;
- stable runtime handles and correct destruction order.

Generic tests use dummy devices. Hardware-specific policies belong to the
corresponding device/driver tests rather than this guideline.

---

## 10. Explicit non-goals

The booking foundation does not define:

- one sharing policy for all hardware classes;
- final UART/GPIO/ADC/CAN operational APIs;
- runtime hotplug or arbitrary rebooking;
- automatic capability negotiation;
- a universal hardware base class;
- subsystem-specific protocols such as DeSAB.

---

## 11. Core invariants

1. Registration and booking are separate setup operations.
2. The booking layer performs use-specific validation and configuration.
3. The Registry retains ownership of the Luna device object.
4. Booking references are non-owning and stable for their documented lifetime.
5. Namespace leaves contain no booking state.
6. Use-specific buffers and helpers belong to the layer that understands them.
7. Incompatible multiple bookings are rejected explicitly.
8. Structural booking state is fixed before RUN.
9. Device classes remain heterogeneous and type-specific.
