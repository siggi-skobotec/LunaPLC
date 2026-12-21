# User-Memory — verbindliche Designrichtlinie

Status: **verbindliche Designrichtlinie**, Projektentscheidung vom 2026-09-21.
„Muss“, „darf nicht“ und die entsprechenden englischen Formulierungen bezeichnen
verbindliche Anforderungen. Ausdrücklich als TODO bezeichnete Erweiterungen
sind keine bereits implementierten Funktionen.

Diese Richtlinie ersetzt den [Arbeitsauftrag vom 2026-09-17](development/shared-memory-work-order.md)
als normative Quelle in ihrem Themenbereich. Der [N947-Bring-up-Bericht](development/n947-multicore-bringup.md)
ist Implementierungs- und Testnachweis, keine konkurrierende Designautorität.

## Geltung und Begriffe

**User-Memory** ist der von Luna verwaltete, während des Setups reservierte
Speicher für **alle PLC-Objekte** einschließlich ihres dauerhaften Objekt- und
Prozessdatenzustands. Die Regel gilt auch für Objekte, die logisch nur ein Kern
verwendet; sie beschränkt sich nicht auf Merker oder tatsächlich kernübergreifend
benutzte Objekte. Temporäre lokale Variablen, Aufrufstacks, Zephyr-interne
Netzwerkobjekte und Hardwaretreiber-Interna sind dadurch keine PLC-Objekte.

**Shared Memory** bezeichnet die physische, von den beteiligten Kernen gemeinsam
zugreifbare Speicherregion. Auf einem Multicore-System muss der gesamte
User-Memory dort liegen. Auf einem Singlecore-System liegt er in geeignetem
lokalem RAM. Die PLC verwendet dieselbe Speicherabstraktion in beiden Fällen.
Die physische Ablage erteilt keine zusätzlichen Lese- oder Schreibrechte.

`cSharedMemory` bleibt die gemeinsame MCU-Speicherverwaltung; der Begriff
User-Memory führt weder eine zweite konkurrierende Arena-Verwaltung noch eine
bereits implementierte neue Klasse ein. [Multicore](multicore.md) regelt die
Kernrollen und Kommunikation. Systemnachrichten, Kernliste, Zeit und delegierte
Gerätepuffer sind gesonderte Reservierungen derselben Speicherinfrastruktur;
sie werden nicht automatisch zu Merkern.

## Verbindliche Ablageentscheidung

1. `cLuna` muss die dauerhafte Anlage aller PLC-Objekte über den User-Memory
   veranlassen. Direkte gewöhnliche Heap-Allokation solcher Objekte außerhalb
   des User-Memory ist keine zulässige alternative Ablage.
2. Auf Multicore muss auch ein logisch kernlokales PLC-Objekt im gemeinsamen
   User-Memory liegen. Die bisher vorgesehene automatische Auswahl
   „kernlokal → Heap, MCU-weit → Shared“ gilt zunächst **nicht**.
3. Auf Singlecore darf die Verwaltung den User-Memory während des Setups aus
   einer lokalen Arena oder einer geprüften Heap-Reservierung bereitstellen.
   Der PLC-Objektvertrag bleibt derselbe; es gibt keinen heimlichen Heap-Fallback
   für fehlenden Shared Memory auf Multicore.
4. Umfang, Alignment und Metadaten sind vor RUN zu budgetieren. Fehlt Platz,
   muss Setup deterministisch scheitern. Im Echtzeitbetrieb werden diese
   Reservierungen weder dynamisch erweitert noch freigegeben.
5. Gemeinsam abgelegte Daten müssen für die beteiligten Images ein definiertes
   Layout besitzen. C++-Vtables, Funktionszeiger und Zephyr-Zeiger eines Images
   dürfen vom anderen nicht als ausführbare Objekte verwendet werden. Lokale
   Fassaden/Methodenbindungen sind erlaubt; sie ersetzen nicht die maßgebliche
   PLC-Objektablage im User-Memory und erzeugen keine zweite Datenwahrheit.
6. Eine spätere optimierte Aufteilung in lokale und gemeinsame PLC-Speicher ist
   ausdrücklich zurückgestellt. Sie benötigt eine Revision dieser Richtlinie;
   ein Scope-Flag allein autorisiert diese Optimierung heute nicht.

## 1. Scope and authority


`cSharedMemory` is the MCU-managed allocation and shared-storage foundation for
all PLC objects under the User-Memory allocation rule above and selected
system-lifetime reservations. It does not manage every temporary variable or
every internal allocation of Zephyr. It is available on single-core and multicore targets. Common policy
belongs in the common MCU abstraction; physical RAM selection, inter-core
publication primitives and interrupt delivery belong in the target HAL.

Related contracts remain authoritative in their scopes:

- [Namespace](namespace/namespace-architecture.md): names, type checks, lookup,
  sealing and non-owning publication.
- [Device Registry](devices/device-registry.md) and
  [booking](devices/device-booking.md): device identity, lifetime and use.
- [MCU memory arenas](development/mcu-platform-and-watchdogs.md): physical
  accounting, reservations and allocator reuse.
- [Realtime execution](realtime-execution.md): ISR bounds, clock and deadlines.
- [DeSAB](DeSAB/stack-architecture.md): network and packet ownership.
- [Diagnostics](system-diagnostics.md) and [errors](error-handling.md): event
  ownership and central failure policy.

This is the required target architecture. Existing firmware gaps must be tracked
as migration work, not used as exceptions to the User-Memory rule.

## 2. Allocation and delegated ownership

During setup, callers declare capacity, alignment, logical visibility and access
rights. All PLC-object reservations follow the User-Memory placement rule above.
Visibility affects access and distribution, not the initial local/shared choice.
The manager records the actual backing; a future Marker may expose this metadata,
but applications must not choose an ordinary heap to bypass the rule.
System-wide visibility additionally requires the DeSAB Marker service;
shared RAM is not an inter-MCU transport.

All long-lived allocation is checked setup work. Runtime does not allocate,
resize or free these resources. Reuse/harden `cMemArena` as specified by the MCU
arena design, rather than adding a competing allocator. Linker/DT reservations,
alignment, overflow checks and physical accounting must prevent overlap.

There are two distinct access contracts:

1. Managed Merker storage: copy access, writer authorization and change tracking.
2. Delegated device/transport storage: an exclusive region is assigned to a
   device relationship. Its driver owns the layout, synchronization and buffer
   protocol. `cSharedMemory` retains reservation/accounting metadata but does
   not inspect, compare or copy each payload on the driver's behalf.

Exclusive delegation does not authorize two participants to write the same
field concurrently. Each driver defines producer/consumer ownership and full,
empty, completion and failure behaviour. Hardware-enforced memory protection is
not implied by the word protected; the initial protection is API/ownership based.

## 3. Merker process data


`cMerker` is a future fixed typed process-data abstraction. The first work
package uses size-defined dummy storage (`sizeof` a fixed test type), not a
production Merker API. The remainder of this section records future requirements. Initial types include
`int32`, `int64`, `float`, `char[20]` and `raw[20]`; exact type tags and MID width
remain to be specified. A MID is explicitly unique project-wide across all PLCs.
There is no guessed or auto-numbered diagnostic MID scheme.

A Merker describes its type, core/MCU/system scope, authorized writer,
persistence policy and applicable distribution destinations. The creator may
assign another core as sole writer and then loses write permission itself.
Initially writer identity is the core number; process-level identities are
future work. The manager owns backing storage; the caller owns every snapshot
buffer it supplies, on its stack or in previously allocated storage.

Readers receive consistent copies, never mutable raw access to managed data.
Only the authorized writer publishes. Compare defined value fields, not arbitrary
C++ object bytes/padding; unchanged values do not constitute a new publication.
A change generation is the per-entry update indication, with each reader
retaining its last observed generation. It is not a shared flag cleared by one
reader for all others. Exact width/wrap handling remains implementation design.

Single-writer ownership removes the general multi-writer read/modify/write
conflict protocol. Local threads on the writer core must still be serialized.
No potentially blocking Merker lock may be acquired by the timebase ISR.

Persistence and wear management belong to the Merker/persistence service;
EEPROM I/O is not performed by a generic shared-memory copy. Likewise the
DeSAB Merker service handles proactive distribution and request/reply access.
Detailed persistence algorithms and Merker network protocol are separate work.
Documented system Merkers are possible case by case, not an obligation to mirror
all system state or represent every statistic as an individual Merker.

## 4. Process-data requests and EVA


Ordinary publication follows Input/Processing/Output (EVA). Input snapshots
provide the data used by Processing; Output publishes the resulting state.
Related fields requiring a consistent snapshot belong to one publication unit.

There is no automatically allocated second desired-value copy per Merker.
Applications can explicitly define two one-way symbols, for example:

- main core writes the effective maximum temperature.
- auxiliary core writes a requested maximum temperature, even if main core created it.

The target program determines how this explicit request symbol affects its
working variables. For rare internal requests against another writer's Merker,
a separate bounded request arena must be reserved, initially **200 bytes** including entry metadata.
Requests identify a MID and a type-correct value. These program-defined internal
requests are considered authorized by construction and are applied in Input,
valid for the following Processing phase. Unknown IDs, invalid sizes and full
storage remain explicit technical errors. External inputs must be validated
before conversion into an authorized internal request.

The agreed normal schedule is:

1. Output publishes requests; Processing may prepare them locally.
2. The following Input handles requests with priority, intended in its first tick.
3. At the beginning of tick 3, after Input, request storage is reset/released.
4. Processing operates on the adopted values; Output publishes results.

Reset concerns request-buffer metadata, not the whole shared arena, and need
not zero payload bytes. Capacity includes entry metadata. Full storage must not
silently overwrite accepted requests. The initial MCU-wide request budget is 200 bytes including entry metadata.
For the same target, the last published desired value wins. This is a process
state policy, not a universal command policy.

### Retained overrun policy and per-cycle request expiry

The existing continuation/drop and five-complete-frame (50 logical tick) FATAL
rules remain in effect. No strict 10-ms completion policy is introduced now.
Request storage is logically cleared every cycle at the planned release point
(beginning of tick 3); unconsumed requests may expire. No late request is carried
forward implicitly. This reset applies only to the request arena, not reports,
system messages or all shared storage.

The requesting service checks in its next execution cycle whether its desired
update took effect. If not, it resubmits, counts attempts and measures elapsed
time from the original request using global `ms`. Repeated submission must not
reset the original deadline. Persistent failure reaches the central FATAL policy
with requester, target and intended value context. Full buffers, expired requests
and conflicting desired states are handled through this verification/retry path.
The deadline must be configured centrally; the N947 dummy uses 1 s. Requests for the same
target use last-published-value-wins; no conflict history or dominance monitor.

State verification does not guarantee that every competing request is detected:
two writers could each briefly observe their own value. No stronger conflict
detection is promised. This model is for desired states, not replayable commands
with non-idempotent side effects. The first implementation tests it with dummy
values; the production Merker contract is deferred to its own session.

Logical expiry does not permit a data race: reset/reuse must not expose a torn
request to a delayed reader or accept a late publication into a new cycle by
accident. The HAL/arena uses a bounded epoch/ownership protocol; stale work is
rejected/expired and retried, rather than adding a global completion barrier.

## Umsetzungsstand und Abnahmekriterien

Der vorhandene `cMarker` ist weiterhin ausschließlich ein nichtfunktionaler
24-Byte-Dummy. Produktive Typ-/MID-, Persistenz-, EEPROM- und Dienstschnittstellen
werden separat festgelegt. Die vorliegende Richtlinie definiert sie nicht nebenbei.

Die N947-Implementierung besitzt bereits Shared-Arena, geprüfte Reservierungen,
Kopierzugriff und Dummy-Requests. Die durch diese Revision verlangte vollständige
Ablage aller PLC-Objekte im User-Memory und die einheitliche Singlecore-Anbindung
sind **noch umzusetzen**. Vorhandene lokale Heap-Pfade gelten als Migrationsbedarf.
Die 32-KiB-RAMX-Reservierung bzw. 16-KiB-Payload-Arena des Bring-ups ist kein
Nachweis, dass alle späteren PLC-Objekte hineinpassen; vor Migration neu bilanzieren.

Abnahme muss mindestens vollständige PLC-Objektzuordnung, Singlecore-/Multicore-
Backing, erschöpfte Kapazität, Alignment/Überlauf, fehlende Runtime-Allokation,
Schreibrechte, konsistente Snapshots sowie Request-Expiry/Retry/Fristfehler prüfen.
Bei verspäteter Verarbeitung dürfen weder halbe Datensätze noch bereits
abgelaufene Wünsche als neue Wahrheit übernommen werden.

## RTC implementation status (2026-09-22)

The fixed [RTC service](rtc.md) reserves owner state, facade and N947 HAL objects
in User-Memory. Peers receive only a copied report. `registerUserDevice()` uses
registry-owned placement construction in that storage; `allocateUserStorage()`
uses the existing shared manager on multicore and a bounded local arena on
singlecore. Setup seals these reservations. This closes the RTC placement scope,
not the broader legacy namespace/registry allocation migration. Registry
administration still uses its existing checked setup allocations.
