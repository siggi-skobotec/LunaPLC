# Shared memory — Dokumentationswegweiser

Stand: 2026-09-21. Die bisherigen Designregeln und der Multicore-Arbeitsauftrag
wurden in zwei verbindliche Richtlinien überführt:

- [Multicore](multicore.md): Kernrollen, Zeit, Start, Überwachung, Geräte und Nachrichten.
- [User-Memory](user-memory.md): alle PLC-Objekte, Ablage, Zugriff und Änderungswünsche.

Neu gilt: Alle PLC-Objekte liegen im User-Memory; auf Multicore liegt dieser
vollständig im Shared Memory. Die vorher geplante selektive Heap-/Shared-Ablage
ist damit ersetzt. Diese Datei ist nur ein Wegweiser; normative Regeln stehen
in den beiden verlinkten Dateien. Der [Bring-up-Bericht](development/n947-multicore-bringup.md)
dokumentiert den tatsächlich geprüften Implementierungsstand.

Die folgenden Sprungmarken bleiben für ältere Verweise erhalten.

## 0. Revision and first implementation scope

Siehe [Core identity, startup and supervision](multicore.md#0-core-identity-startup-and-supervision).

## 1. Scope and authority

Siehe [Scope and authority](user-memory.md#1-scope-and-authority).

## 2. Allocation and delegated ownership

Siehe [Allocation and delegated ownership](user-memory.md#2-allocation-and-delegated-ownership).

## 3. Merker process data

Siehe [Merker process data](user-memory.md#3-merker-process-data).

## 4. Process-data requests and EVA

Siehe [Process-data requests and EVA](user-memory.md#4-process-data-requests-and-eva).

## 5. One global time and a Luna cycle on every core

Siehe [One global time and a Luna cycle on every core](multicore.md#5-one-global-time-and-a-luna-cycle-on-every-core).

## 6. MCU-wide namespace, devices and booking

Siehe [MCU-wide namespace, devices and booking](multicore.md#6-mcu-wide-namespace-devices-and-booking).

## 7. Ethernet scope and reports

Siehe [Ethernet scope and reports](multicore.md#7-ethernet-scope-and-reports).

## 8. Minimal device management and setup ownership transfer

Siehe [Minimal device management and setup ownership transfer](multicore.md#8-minimal-device-management-and-setup-ownership-transfer).

## 9. Central DeSAB with remote transports

Siehe [Central DeSAB with remote transports](multicore.md#9-central-desab-with-remote-transports).

## 10. Reserved system messages

Siehe [Reserved system messages](multicore.md#10-reserved-system-messages).

## 11. Initial N947 placement and deferred work

Siehe [Initial N947 placement and deferred work](multicore.md#11-initial-n947-placement-and-deferred-work).

