# LunaPLC Device Registry

Status: canonical device-registration guideline

Accepted multicore extension (not yet implemented):
[shared device identity](../multicore.md#6-mcu-wide-namespace-devices-and-booking)
adds one hardware owner core and setup-defined permitted client cores. Registry
representatives on clients bind to the same device identity without acquiring
hardware ownership. The existing exact-object rules apply to each local binding;
a shared namespace identity need not have the same C++ pointer on every core.
This is an explicit qualification of the local-only representation model below,
not authorization for independently configured duplicate hardware owners.

## Purpose

This document defines how hardware and virtual resources become stable,
type-safe Luna device representations. Operational use is a separate booking
step defined in [Device Booking](device-booking.md). The generic namespace
contract is defined in
[Namespace Architecture](../namespace/namespace-architecture.md), and the
cross-layer hardware ownership boundary in
[Application and Hardware Ownership](../application-hardware-architecture.md).

> **The application exposes a resource, the Device Registry owns its Luna
> representation, and the namespace publishes that representation
> non-owningly.**

---

## 1. Responsibility boundary

```text
Zephyr
    owns low-level device instances
        |
        | non-owning handle or copied DT specification
        v
Luna Device Registry
    owns Luna device representations
        |
        | typed non-owning reference
        v
Luna Namespace leaf
```

Zephyr remains responsible for low-level drivers, Devicetree discovery and
`struct device` lifetime. The concrete firmware/App explicitly selects which
resources Luna may use. The Registry creates and owns the corresponding Luna
objects. The namespace owns only its entries and copied path segments.

The Registry does not own Zephyr objects. Depending on device type, a Luna
representation may contain:

- a non-owning `const struct device*`;
- a copied `gpio_dt_spec`;
- a copied `adc_dt_spec`;
- another suitable Zephyr handle/specification;
- no Zephyr resource for a virtual device.

Only explicitly registered resources become visible to Luna subsystems or
future scripts. Registration is a whitelist, not an automatic mirror of the
Zephyr Devicetree.

---

## 2. Registration contract

Registration means:

> **This resource exists and Luna is permitted to resolve and book it.**

It does not promise suitability for any future operational use.

A generic public operation is conceptually:

```cpp
auto device = luna->register_device(resource, "/dev/...");
```

Registration performs only the work required to create and publish a safe Luna
representation:

- validate that the supplied reference/specification can be stored safely;
- select explicit Luna type information from its supported C++ type;
- allocate and construct the Luna object with checked setup allocation;
- add it to Registry-owned bounded lifetime management;
- publish exactly that object under a valid, collision-free namespace path.

Registration may establish a minimally safe hardware state when required to
prevent undefined output, spurious interrupts or an invalid driver state. It
does not configure a later protocol or use case.

Checks such as baud-rate support, protocol mode, buffer capacity or a GPIO's
eventual direction belong to the booking component because their requirements
are not known here.

Failure must not leave a published leaf pointing at a nonexistent, partially
constructed or unowned object. Allocation and publication failures prevent the
registration result from being presented as usable.

---

## 3. Supported resource types

The Registry is generic at the public boundary while allowing heterogeneous
representations. Registration sources may include:

- `const struct device*`;
- Zephyr DT-spec values such as `gpio_dt_spec` or `adc_dt_spec`;
- Luna-specific adapter/resource values;
- Luna-native virtual-device construction data.

Templates, overloads or narrow adapters may select type-specific construction.
A new device type must not require a new type-specific Namespace API.

The Device Registry must not force UART, GPIO, ADC, CAN, storage, timers and
virtual devices into a universal operational base class with unrelated methods
such as `read()`, `write()`, `configure()`, `start()` or `stop()`.

Common infrastructure is limited to actual shared semantics, including:

- Registry lifetime;
- Luna type identity;
- namespace publication;
- generic diagnostics identity where applicable;
- a booking-state mechanism where its semantics genuinely apply.

Type-specific objects may use separate bounded internal registries or
intrusive structures. Those structures manage device objects; the global
namespace remains only a typed name index.

---

## 4. Type safety and stable handles

Every Registry object has explicit RTTI-free Luna type information compatible
with the namespace type system.

The successful registration result is a stable non-owning pointer or handle to
the exact Registry-owned object. It:

- remains valid until orderly shutdown/restart;
- does not transfer ownership;
- can be passed directly to a booking component;
- resolves to the same object as its namespace path;
- never creates a parallel hardware representation.

A lookup for an incompatible expected type fails with a controlled mismatch.
Unchecked casts from type-erased namespace results are prohibited.

---

## 5. Namespace publication

A device leaf contains a non-owning typed reference to a Registry object:

```text
/dev/uart/7
        |
        v
Registry-owned Luna UART representation
```

The leaf contains no duplicate device, Zephyr handle, booking state, buffers or
operational configuration.

The Registry retains ownership even if future aliases publish the same object
under more than one leaf. An alias is another direct object reference, not an
alias-to-alias chain and not another device instance.

Logical networks are not device entries. The central DeSAB network container is
published at `/net` and resolves `/net/<name>` through subpath delegation as
defined in
[DeSAB Stack and Network Architecture](../DeSAB/stack-architecture.md).

---

## 6. Device paths

Device paths are stable Luna names, not a second hardware-description language.
Preferred forms are compact and lowercase:

```text
/dev/uart/7
/dev/can/2
/dev/timer/3
/dev/gpio/e/13
/dev/adc/2/17
/dev/i2c/1/47
```

Avoid redundant forms such as `/dev/uart/uart7` or
`/dev/gpio/porte/pin13`. Non-numeric instance names such as
`/dev/uart/usb0` remain valid where useful.

The board developer assigns the path explicitly. The Registry validates its
syntax and collision rules but does not guess a path from vendor-specific
Devicetree data or cosmetically renumber physical hardware. A physical UART7
remains identifiable as UART7 in its Luna object and diagnostics.

---

## 7. Hardware subresources

A Luna-visible resource need not correspond one-to-one to a Zephyr
`struct device`. A copied `gpio_dt_spec`, for example, can describe a specific
pin as one Registry object:

```text
Zephyr GPIO controller + pin + flags
    -> Registry-owned Luna GPIO resource
    -> /dev/gpio/e/13
```

The same applies to ADC channels and other controller subresources. The Luna
object represents the usable resource while preserving its canonical physical
identity.

---

## 8. Virtual devices

A virtual Luna device may have no Zephyr resource. It still:

- has explicit Luna type information;
- is owned by the Device Registry;
- obeys setup-only registration and stable runtime lifetime;
- follows the same namespace publication and type-checking rules;
- follows whatever booking policy its actual semantics require.

Virtual devices do not make the namespace aware of their behaviour.

---

## 9. Lifetime and sealing

Registry objects are created during setup and retained until shutdown/restart.
Checked setup allocation is permitted for storage needed throughout RUN.

The ownership order is:

```text
cLuna / Device Registry
    outlives Registry-owned device objects
        outlive namespace references and booking references
```

The underlying Zephyr handle referenced by a Luna object must remain valid for
the Luna object's complete lifetime. Copied DT specifications must not retain
setup-local borrowed storage.

After Registry sealing:

- no devices are registered or removed;
- no Registry container is resized;
- no namespace device entry is added;
- existing objects and typed handles remain valid;
- no runtime hotplug topology is introduced.

Runtime code normally retains setup-resolved handles rather than repeatedly
performing string lookup.

---

## 10. Error handling

Registration follows [Error Handling](../error-handling.md) and handles at least:

- invalid or unstorable low-level resource;
- unsupported registration type;
- device allocation failure;
- invalid namespace path or path collision;
- publication failure;
- duplicate registration where the API forbids it;
- registration after sealing;
- incompatible typed lookup.

These conditions never cause unchecked pointer conversion, silent replacement,
double ownership or publication of an invalid object. Operational suitability
and booking conflicts are defined in [Device Booking](device-booking.md).

---

## 11. Source documentation requirements

Device representations and Registry helpers document:

- ownership of Zephyr references/specifications;
- ownership and lifetime of the Luna object;
- which data is copied and which is borrowed;
- type identity and namespace publication;
- setup/sealed validity;
- construction/publication failure side effects;
- any non-obvious safety state established during registration.

Private APIs document meaningful invariants and side effects rather than
repeating visible statements.

---

## 12. Testing requirements

Tests cover at least:

- valid registration from representative heterogeneous resource types;
- invalid and unsupported resource rejection;
- allocation/publication failure without a dangling leaf;
- canonical path publication and collision rejection;
- copied caller-owned path lifetime;
- correct type lookup and safe mismatch rejection;
- exact object identity between registration result and namespace resolution;
- Registry ownership independent from the namespace leaf;
- stable handle lifetime;
- virtual-device registration;
- rejection after sealing.

Test-local dummy types are preferred over speculative production UART/GPIO/ADC
classes when testing generic infrastructure.

---

## 13. Explicit non-goals

The Registry does not:

- operationally configure a future user;
- book devices on behalf of unknown users;
- interpret DeSAB packets or manage networks;
- automatically expose all Zephyr hardware;
- implement POSIX device files;
- support runtime driver loading or hotplug;
- guess semantic device names;
- force heterogeneous devices into a universal operational vClass.

---

## 14. Core invariants

1. Zephyr owns low-level device instances.
2. The App explicitly selects resources exposed to Luna.
3. The Device Registry owns Luna device representations.
4. Namespace leaves refer to Registry objects nonowningly and type-safely.
5. Registration establishes identity, lifetime and publication, not eventual
   operational suitability.
6. Registration returns a stable handle to the exact Registry object.
7. Device representations remain heterogeneous.
8. Hardware subresources may be first-class Luna objects.
9. Device names and canonical physical identities are not guessed or
   cosmetically remapped.
10. Registry topology is fixed before RUN.
