# LunaPLC Namespace Architecture

Status: canonical namespace guideline

Accepted multicore extension (initial N947 endpoint implementation; complete generic integration remains TODO): see
[Shared memory and multicore ownership](../multicore.md#6-mcu-wide-namespace-devices-and-booking).
The MCU-wide namespace keeps one logical structure in shared backing, with
stable object/type identities resolved through local per-core bindings. Current
raw object/type pointers must not simply be relocated across firmware images.
The local heap implementation is pending migration.
[User-Memory](../user-memory.md) now requires all PLC-object backing to use
the managed User-Memory, shared on multicore targets. Lookup remains typed,
non-owning and allocation-free, and the tree is sealed before RUN. Core ownership
and access/booking policy remain outside the generic namespace.

## Purpose

This document defines the global LunaPLC namespace. Device registration and
booking are defined separately in
[Device Registry](../devices/device-registry.md) and
[Device Booking](../devices/device-booking.md).

The namespace is a generic hierarchical name resolver. It knows paths, entries,
object references and Luna type information, but not the semantics of the
objects it publishes.

It is not a replacement for the Zephyr Devicetree, a POSIX VFS, a device owner
or a general runtime application registry.

> **The namespace resolves names to known Luna objects. It does not understand,
> own, configure or emulate those objects.**

---

## 1. Structure

The namespace may contain structures such as:

```text
/
├── dev
│   ├── uart
│   │   └── 7
│   └── gpio
│       └── e
│           └── 13
├── net
└── mnt
```

Names such as `dev`, `uart`, `gpio`, `net` and `mnt` are ordinary path
segments. Registering subsystems assign their meaning. The namespace contains
no special-case logic for hardware classes, DeSAB, networks, filesystems or
mountpoints.

The namespace distinguishes exactly two entry roles.

### 1.1 Structural node

A structural node:

- owns a stable segment name;
- participates in the global tree;
- may contain child entries;
- contains no Luna object;
- contains no device, ownership, booking or operational state.

It exists only to represent hierarchy.

### 1.2 Object leaf

An object leaf:

- owns a stable segment name;
- occupies one position in the global tree;
- stores a non-owning reference to exactly one separately managed Luna object;
- stores or references immutable Luna type information for that object;
- contains no object ownership, booking or operational configuration;
- has no global child entries.

A leaf terminates resolution in the global namespace. A leaf can never also be
a structural node, and neither entry role is converted into the other.

---

## 2. Subpath delegation

A path may continue beyond a global leaf. The namespace resolves the leaf and
delegates the remaining path to the referenced object.

For example, the global tree may publish only `/net`:

```text
full path   = "/net/hauptnetz"
global leaf = "/net"
subpath     = "/hauptnetz"
```

The object behind `/net` resolves `hauptnetz` internally. The same mechanism
allows a mountpoint such as `/mnt/sdcard_0` to resolve its own contents without
adding files to the global tree.

An ordinary object without a subordinate namespace:

- resolves itself when the subpath is empty;
- rejects a non-empty subpath with a controlled error.

Delegation receives both the original full path and the exact remaining
subpath. It may return another known Luna object type. This does not permit the
global leaf to acquire global child entries.

---

## 3. RTTI-free type safety

The namespace may erase the concrete C++ type internally, but an object must
never become type-unknown. A representation conceptually equivalent to this is
suitable:

```cpp
void* object;
const sObjectTypeInfo* type;
```

A bare `void*` is insufficient. The associated immutable type information must:

- uniquely identify every supported Luna object type;
- permit checked runtime comparison without C++ RTTI;
- support ordinary lookup and subpath delegation;
- prevent an arbitrary unchecked cast from a namespace result.

Requesting the wrong type, for example a UART type at a GPIO path, fails with a
controlled type mismatch. It must never reinterpret the object pointer.

---

## 4. Generic registration and lookup API

The public API remains independent of the supported object types. It uses a
small template or trait layer conceptually similar to:

```cpp
template<typename T>
Result append_path(const char* path, T* object);

template<typename T>
T* get_path(const char* path);
```

Exact result and method names follow the repository conventions. The following
rules are mandatory:

- the C++ type selects explicit Luna type information;
- unsupported types preferably fail at compile time;
- adding an object type requires only a small trait/type-info registration;
- adding an object type never requires a type-specific namespace method;
- templates perform only type selection and forward common work to shared
  non-template code where practical;
- lookup preserves the object pointer, type identity and error status until the
  requested type has been checked.

APIs such as `append_uart()`, `get_gpio()` or `get_desab()` do not belong to the
generic namespace.

---

## 5. Path syntax

Global paths are absolute and already normalized:

```text
/
/dev/uart/7
/dev/gpio/e/13
/net/hauptnetz
```

The namespace rejects:

```text
dev/uart/7
/dev//uart/7
/dev/uart/./7
/dev/foo/../uart/7
```

Rules:

- a leading `/` is mandatory;
- relative paths are unsupported;
- `.` and `..` are not resolved;
- malformed paths are not silently normalized;
- lookup parses path segments without allocating memory;
- registering subsystems may define additional name restrictions, but the
  namespace does not infer subsystem semantics from a segment.

---

## 6. Path construction and collisions

During setup, inserting `/dev/gpio/e/13` may create missing intermediate
structural nodes. Construction obeys these invariants:

- existing compatible intermediate nodes are reused;
- encountering a leaf before the final segment is an error;
- an existing leaf is never overwritten;
- an existing structural node is never replaced by a leaf;
- a leaf cannot receive global children;
- no implicit alias or link is followed during insertion;
- all stored segment names have namespace lifetime and never borrow temporary
  caller storage.

Failure either leaves a documented valid partial setup state or is rolled back
where the concrete operation promises transactional behaviour. It must never
publish an invalid or type-unknown leaf.

---

## 7. Ownership and lifetime

The namespace owns:

- its root;
- structural nodes;
- leaves;
- copied segment names;
- its structural allocation state.

It does not own objects referenced by leaves. Their owning subsystem must keep
them alive for every published leaf and delegated result that can reference
them.

For devices, the Device Registry owns the Luna device representation. For
networks, the central DeSAB network container owns its `cLunaNet` instances. The
namespace merely publishes non-owning typed references.

Multiple leaves or future aliases may refer directly to the same object. They
must not duplicate object, ownership or booking state. Alias chains and
symbolic-link traversal are not part of the initial namespace.

---

## 8. Memory model and sealing

The namespace is constructed during setup with checked, system-lifetime storage.
Its MCU-wide structural data uses shared-safe identities/offsets as required by
[Multicore](../multicore.md#6-mcu-wide-namespace-devices-and-booking); local C++
bindings remain per image. PLC objects published through the namespace must use
[User-Memory](../user-memory.md), including logically core-local PLC objects.
The existing heap-backed namespace is an implementation migration item, not
permission to bypass these placement rules. Entries are never individually
removed and remain valid until restart.

```text
Boot
    -> hardware/subsystem setup
    -> script setup
    -> namespace complete
    -> seal()
    -> RUN
```

After sealing:

- no global node or leaf is added;
- no entry is removed, moved or replaced;
- no structural namespace allocation occurs;
- lookup and subpath dispatch remain available;
- internal data managed behind a leaf may change only according to that
  subsystem's own bounded runtime contract.

The implementation enforces the sealed state. A structural modification after
sealing is an explicit error, not an undocumented convention.

---

## 9. Allocation-free lookup

Lookup and subpath dispatch allocate no heap memory. In particular, they avoid:

- temporary `std::string` values;
- allocated path components;
- temporary dynamic vectors or lists;
- dynamically constructed path objects.

Segments are processed directly as pointer/length ranges or an equivalent
bounded representation. Setup-time symbolic lookup may be retained as a stable
typed pointer/handle so deterministic runtime code need not repeatedly resolve
strings.

---

## 10. Top-level conventions

The current project conventions are:

```text
/dev    physical and device-oriented Luna resources
/net    logical communication networks
/mnt    mounted filesystem namespaces
```

These are conventions of the registering subsystems, not special namespace
syntax. The central DeSAB network container is published at `/net` and delegates
`/net/<name>` internally as defined by
[DeSAB Stack and Network Architecture](../DeSAB/stack-architecture.md).

A future mapper may publish a second direct leaf such as
`/dev/mapper/led_status` referring to the same object as `/dev/gpio/e/13`.
Mapper support is not required initially, but the namespace ownership model
must not prevent it.

---

## 11. Error handling

Namespace operations follow [Error Handling](../error-handling.md) and handle
at least:

- invalid or relative path;
- invalid path segment;
- node/leaf collision;
- leaf encountered before the final global segment;
- duplicate leaf;
- unsupported object type;
- requested-type mismatch;
- unsupported subpath;
- setup allocation failure;
- structural modification after sealing.

These inputs never cause undefined behaviour, unchecked pointer
reinterpretation, memory corruption or silent object replacement. Internal
invariant violations use the central Luna error policy.

---

## 12. Source documentation requirements

Public and meaningful internal Namespace APIs document:

- node/leaf responsibilities and invariants;
- ownership and lifetime of names, entries and object references;
- type erasure and validation;
- subpath delegation;
- setup/sealed validity;
- collision and failure side effects;
- allocation-free lookup requirements.

Comments explain non-obvious purpose and constraints rather than paraphrasing
individual statements.

---

## 13. Testing requirements

Tests cover at least:

### Construction

- root existence;
- simple and multisegment insertion;
- reuse of intermediate nodes;
- independent branches;
- rejection of relative/malformed paths;
- node/leaf collisions and construction below a leaf;
- copied name lifetime.

### Lookup and typing

- existing and missing paths;
- successful typed retrieval;
- safe mismatch rejection;
- unsupported registration types where compile-time testing is practical;
- allocation-free lookup.

### Delegation

- ordinary leaf with empty and unsupported non-empty subpaths;
- correct full path and subpath passed to a delegating object;
- delegated resolution returning a different registered Luna type.

### Lifecycle and ownership

- publication references the exact externally owned object;
- the namespace does not destroy the object;
- lookup remains valid after sealing;
- structural mutation after sealing is rejected;
- entries and references remain stable until restart.

Subpath tests use test-local generic objects and do not depend on DeSAB.

---

## 14. Explicit non-goals

The namespace does not implement:

- hardware or device booking;
- automatic Zephyr device discovery;
- DeSAB networking or UART framing;
- filesystems;
- POSIX VFS or symbolic links;
- runtime hotplug or application management;
- `.`/`..` normalization;
- runtime extension of the sealed tree.

---

## 15. Core invariants

1. The namespace is generic and structure-blind.
2. Structural nodes contain no object state.
3. Leaves contain typed, non-owning object references and terminate the global
   tree.
4. Remaining segments are delegated as a subpath.
5. Objects may be type-erased but are never type-unknown.
6. Registration and retrieval are generic and type-safe.
7. New object types require no new namespace API family.
8. Lookup performs no heap allocation.
9. Names and entries have namespace lifetime.
10. Structural mutation is restricted to setup and forbidden after sealing.
11. Ownership and operational state remain in the referenced subsystem.
12. The namespace contains no device-, network- or filesystem-specific logic.
