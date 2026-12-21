# Bootloader und Firmware-Updates von Luna-PLC

Technischer Stand: **Luna-PLC 0.1.3**, 2026-09-15.
Dieses Handbuch beschreibt die implementierte MCUboot-Integration für
L260009_V10/N947a und L260007_V40/MCXA156_0: vom Reset über den normalen Start
bis zur Erstprogrammierung und zum gemeinsamen Update mehrerer Images.
Andere Luna-Targets können direkt starten oder andere Bootkonfigurationen haben.
Die hier beschriebene USB-Transaktion gilt nicht automatisch für jedes Target.

Die verbindlichen englischen [Designrichtlinien](../docs/luna_os/bootloader/design-guidelines.md)
stehen bei den Architekturunterlagen. Dieses Handbuch beschreibt deren Bedienung
und Umsetzung auf Deutsch.

## Inhalt

1. [Allgemeine Funktionsweise und Begriffe](#1-allgemeine-funktionsweise-und-begriffe)
2. [Partitionen und Speicheraufteilung](#2-partitionen-und-speicheraufteilung)
3. [Ablauf eines Bootvorgangs](#3-ablauf-eines-bootvorgangs)
4. [Ablauf eines Flash- und Updatevorgangs](#4-ablauf-eines-flash--und-updatevorgangs)
5. [Aufbau und Implementierung](#5-aufbau-und-implementierung)
6. [Kommunikation mit dem Runtime-Empfänger](#6-kommunikation-mit-dem-runtime-empfänger)
7. [Luna-Werkzeuge: Build, CLI und Webinterface](#7-luna-werkzeuge-build-cli-und-webinterface)
8. [Sicherheit, Fehlerbehandlung und Wiederherstellung](#8-sicherheit-fehlerbehandlung-und-wiederherstellung)
9. [Portierung, Wartung und Qualifikation](#9-portierung-wartung-und-qualifikation)

## 1. Allgemeine Funktionsweise und Begriffe

### 1.1 Aufgabe und Verantwortlichkeiten

Der Bootloader prüft und startet die installierte Firmware. Wenn ein vollständiger
neuer Updatesatz bereitsteht, installiert er ihn zunächst zur Probe. Erst wenn
die Anwendung die gemeinsame Startfähigkeit bestätigt, wird dieser Satz dauerhaft
angenommen. Bei einer fehlgeschlagenen Probe stellt MCUboot den alten Satz wieder her.

Die Zuständigkeiten sind getrennt:

| Ebene | Verantwortung |
|---|---|
| MCU-Boot-ROM und Resetlogik | Herstellerspezifischer Einstieg nach Reset, Start des konfigurierten Flashprogramms |
| MCUboot als eigenes Zephyr-Image | Imageprüfung, native Slotzustände, Kopieren/Rücktausch, Übergabe an die Anwendung |
| Luna-Bootadapter | Gemeinsame Transaktion und Build-Zusammengehörigkeit aller Komponenten |
| Runtime-Updatedienst | Empfang in sekundäre Slots, kontrollierte Wartung, gemeinsame Annahmeentscheidung |
| Konkrete Anwendung | Sichere Anlagenzustände, Startkriterien und Überwachung weiterer Kerne |
| Generisches LunaOS | Shutdown-/SAFE-Mechanismus, Scheduler und MCU-Abstraktion; keine Partitions- oder MCUboot-Policy |
| Luna-Pythonwerkzeuge | Build, Paketprüfung, Übertragung, Bedienoberfläche und Prüfung des Ergebnisses |

Der Bootloader läuft vor LunaOS und ist kein LunaOS-Service. Die generische
Runtime bestätigt keine Images selbst und bindet keine MCUboot-Header ein.
Board- und Projektkonfiguration bestimmen Speicher, Signierung und Bootmodus.

### 1.2 Komponente, Core, Slot und Updatesatz

Eine **Komponente** ist ein separat signiertes Image. Sie muss nicht genau einem
CPU-Kern entsprechen. Die gemeinsame Implementierung unterstützt 1 bis 8
Komponenten; N947 verwendet derzeit zwei, A156 eine.

Jede Komponente besitzt einen **Primary-Slot** und einen **Secondary-Slot**.
Aus dem Primary startet die Anwendung. Der Secondary nimmt das neue Image auf
und bewahrt beim Tausch das bisherige Image für den Rückfall. Ein **Updatesatz**
umfasst alle konfigurierten Komponenten in fester Reihenfolge.

Die **Cohort** ist eine gemeinsame Build-Kennung: 32 kleingeschriebene ASCII-Hexzeichen,
signiert als geschütztes Imagefeld. Gleiche Versionsnummern allein reichen nicht,
um Images als zusammengehörig zu erkennen. Ein neuer vollständiger Build erzeugt
eine neue Cohort, auch wenn die Versionsnummer unverändert bleibt.

### 1.3 Warum kopiert der Bootloader?

Die aktuellen Anwendungen sind für feste Flashadressen gelinkt und führen Code
im Flash aus. Ein Image im Secondary lässt sich deshalb nicht einfach durch
Umschalten eines EEPROM-Zeigers wie ein beliebig verschiebbares Programm starten.
MCUboot bringt es per **swap using offset** an seine vorgesehene Primary-Adresse.
Dabei hält der native Swap-Status fest, welche Schritte bereits abgeschlossen sind.

Dieses Verfahren benötigt keine zusätzliche Scratch-Partition. Der erste Sektor
im Secondary und die Slot-Endbereiche dienen dem Verfahren bzw. seinen Metadaten.
Das gemeinsame Luna-Journal enthält Entscheidungen und Hashes, keine Imagekopien.
Es ersetzt weder die Secondary-Slots noch den nativen Swap-Status.

## 2. Partitionen und Speicheraufteilung

### 2.1 N947: zwei Komponenten

Quelle: [memory.dtsi](../src/boards/luna/L260009_V10/mcxn947/memory.dtsi).
Die Adressen sind Offsets innerhalb des internen Flashs; eine vom Debugger
verwendete Secure-Aliasadresse ist davon zu unterscheiden. Größen in KiB.

| Bereich | DT-Label | Start | Größe | Ende exklusiv |
|---|---|---:|---:|---:|
| Bootloader | `boot_partition` | `0x000000` | 128 | `0x020000` |
| Core0 Primary | `slot0_partition` | `0x020000` | 472 | `0x096000` |
| Core0 Secondary | `slot1_partition` | `0x096000` | 472 | `0x10C000` |
| Core1 Primary | `slot2_partition` | `0x10C000` | 472 | `0x182000` |
| Core1 Secondary | `slot3_partition` | `0x182000` | 472 | `0x1F8000` |
| Gemeinsames Journal | `boot_transaction` | `0x1F8000` | 32 | `0x200000` |

Damit sind die gesamten 2 MiB belegt. Das Journal besteht aus zwei unabhängig
löschbaren Bänken zu 16 KiB. Es gibt keine zusätzliche gemeinsame Kopierpartition.

### 2.2 A156: eine Komponente

Quelle: [L260007_V40.dts](../src/boards/luna/L260007_V40/L260007_V40.dts).

| Bereich | DT-Label | Start | Größe in KiB | Ende exklusiv |
|---|---|---:|---:|---:|
| Bootloader | `boot_partition` | `0x000000` | 64 | `0x010000` |
| Primary | `slot0_partition` | `0x010000` | 472 | `0x086000` |
| Secondary | `slot1_partition` | `0x086000` | 472 | `0x0FC000` |
| Journal | `boot_transaction` | `0x0FC000` | 16 | `0x100000` |

Die A156-Aufteilung wurde für 0.1.3 geändert und besitzt eine neue Komponenten-UUID.
Das alte Layout lässt sich nicht mit einem reinen Anwendungsupdate migrieren.
Der passende Bootloader muss zusammen mit der Anwendung neu provisioniert werden.

### 2.3 Nutzbare Imagegröße und RAM

472 KiB Slotgröße bedeuten nicht 472 KiB Nutzcode. Der Runtime-Empfänger reserviert
bei der aktuellen gleichmäßigen Sektorgeometrie zwei Sektoren pro Secondary:
`capacity = slot_size - 2 * sector_size`. Bei 8-KiB-Sektoren meldet er
466.944 Byte bzw. 456 KiB als maximale **signierte Dateigröße**. Davon gehen noch
Imageheader und Signatur-/Metadaten ab. Linker und Signierwerkzeug haben zusätzlich
ihre konfigurierten Reserven zu beachten.

Der Upload-Dateioffset 0 wird beim Offset-Swap hinter dem ersten Secondary-Sektor
abgelegt. Ein Host darf keine Flashadresse aus diesem Offset ableiten; diese
Zuordnung gehört dem Gerät und Zephyrs `flash_img`-Adapter.

N947 teilt außerdem RAM zwischen Core0, Core1 und IPC auf. Core0 besitzt aktuell
320 KiB ab `0x20000000`, Core1 64 KiB ab `0x20050000`, IPC 32 KiB ab `0x20060000`.
Diese RAM-Bereiche sind keine Firmware-Updatepartitionen. Ihr Layout muss zu
beiden Apps passen.

Änderungen der Slotgrößen verlangen konsistente Devicetree-, Linker-,
Bootloader- und Identitätsdaten. Ein gemeinsamer Neubau ist notwendig; ein bereits
installiertes anderes Layout benötigt außerdem einen passenden Migrations-/
Erstprogrammierungsweg. Ungleiche Komponentengrößen sind grundsätzlich möglich,
aber nicht durch Änderung nur einer App-Datei erledigt.

## 3. Ablauf eines Bootvorgangs

### 3.1 Normaler Start eines akzeptierten Satzes

1. Die MCU-Reset-/ROM-Kette startet MCUboot aus `boot_partition`.
2. Zephyr initialisiert die benötigte Boot-Hardware. MCUboot richtet den
   Bootwatchdog ein; dessen Fehler dürfen nicht unbemerkt bleiben.
3. `boot_go_hook()` liest das gemeinsame Journal. Bei ACCEPTED müssen die
   Primary-Dateien den dort gespeicherten neuen Hashes entsprechen.
4. Der Hook vervollständigt gegebenenfalls unterbrochene native Einzelbestätigungen.
5. MCUboots `boot_go()` prüft die Images einschließlich Signatur und Komponentenklasse
   und verarbeitet erforderliche native Slotoperationen.
6. Der Luna-Hook prüft die gemeinsame Cohort aller Primaries und den erwarteten Satz.
   Erst bei Erfolg wird die Anwendung freigegeben.
7. MCUboot führt die ARM-Übergabe an Core0 aus. Stack-/Vektortabellenübergabe und
   CPU-Bereinigung verbleiben im nativen Bootloader.
8. Core0 initialisiert LunaOS und startet auf N947 Core1 aus dessen Primary-Vektortabelle.
   MCUboot startet Core1 nicht selbst.

N947 Core0 setzt `CPBOOT` auf Core1-Primary plus konfigurierten Imageheader-Offset,
richtet die erforderlichen Zugriffsrechte ein und gibt Clock/Reset von Core1 frei.
Core1 verwendet die von Core0 eingerichteten gemeinsamen Clocks. Über den
reservierten IPC-Bereich meldet es Session und Heartbeat zurück.

### 3.2 Erststart und Baseline

Bei vollständig neu provisioniertem Flash existiert noch kein gültiger Journalrecord.
Der Hook erlaubt die Baseline-Erzeugung nur, wenn kein nativer Swap ansteht.
Anschließend müssen MCUboot alle Primaries authentifizieren und der Luna-Hook
zusammengehörige Cohorts feststellen. Erst dann werden Größen und tatsächliche
Dateihashes als ACCEPTED-Baseline gespeichert.

Auch eine unterbrochene erste Journalinitialisierung kann über diesen kontrollierten
Pfad wiederhergestellt werden. Der Journalparser selbst meldet ein beschriebenes,
aber nicht gültig committed Journal als Fehler. Er erfindet keine Baseline.
Der Bootadapter entscheidet unter den genannten Bedingungen über deren Neuanlage.
Bei widersprüchlichem Journal-/Swapzustand wird kein beliebiger Satz gestartet.

### 3.3 Start eines neuen Satzes zur Probe

Das Runtime-Update hinterlässt PREPARED. Der Hook prüft zuerst, dass die alten
Primaries noch den gespeicherten alten Hashes entsprechen. Dann markiert er
alle Komponenten nativ als Testupdate und schreibt SWAPPING dauerhaft.
MCUboot tauscht die Images mit seinem Offset-Swap-Verfahren.

Nach erfolgreicher Signatur-/Klassenprüfung, gemeinsamer Cohort und Übereinstimmung
aller neuen Primary-Hashes schreibt der Hook TESTING. Die neue Anwendung startet
zur Probe. Sie ist damit bereits ausführbar, aber noch nicht dauerhaft angenommen.

Auf N947 meldet Core0 Gesundheit erst aus dem regulären Schedulerbetrieb:
Core1 muss in derselben Session einen aktuellen Heartbeat liefern, und mindestens
zehn Output-Aufrufe müssen erfolgt sein. Core0 besitzt die gemeinsame Entscheidung;
Core1 bestätigt kein eigenes Image.

Der Updatedienst nimmt die Gesundheitsmeldung entgegen, fordert Shutdown an,
wartet auf SAFE und hält die anderen Flash ausführenden Kerne an. Er schreibt
ACCEPTED und löst erneut Reset aus. Der folgende Boot vervollständigt alle
nativen Bestätigungen. Dieser zusätzliche Start ist Teil des Annahmeverfahrens.

### 3.4 Rückfall und unterbrochener Tausch

Der native Swap-Fortschritt erlaubt MCUboot, einen unterbrochenen Kopiervorgang
fortzusetzen. Ein Reset während der Installation bedeutet deshalb nicht zwingend,
dass das Update verworfen wird: Es kann vollständig beendet und anschließend
zur Probe gestartet werden.

Ein Reset eines noch unbestätigten Probelaufs führt dagegen zum nativen Revert.
Der Luna-Hook verwendet ROLLING_BACK zur Koordination. Sobald alle alten Primaries
wieder ihren gespeicherten Hashes entsprechen, schreibt er FAILED und gibt den
alten zusammengehörigen Satz frei. FAILED bezeichnet ein fehlgeschlagenes Update,
nicht zwingend eine defekte laufende Anlage. Neue Pending-Markierungen werden
nur aus PREPARED erzeugt; ein fehlgeschlagener Satz wird nicht automatisch erneut versucht.

## 4. Ablauf eines Flash- und Updatevorgangs

### 4.1 Direkte Erstprogrammierung über SWD

```mermaid
flowchart LR
    B[Vollständiger Sysbuild] --> H[luna_full.hex]
    H --> L[LinkServer / SWD]
    L --> F[Bootloader und Primaries im Flash]
    F --> R[Reset]
    R --> V[Authentifizierung und Baseline]
    V --> A[Regulärer App-Start]
```

Der vollständige Build vereinigt die Bootloader- und Anwendungs-HEX-Daten.
Für die aktuellen integrierten Targets wird der definierte Flashbereich außerhalb
der enthaltenen Daten mit `0xff` gefüllt. Damit werden auch alte Secondary-Daten,
Trailer und Journalzustände durch die vollständige Provisionierung zurückgesetzt.
Der Bereich stammt aus dem Devicetree; besondere Konfigurationsbereiche wie PFR
sind kein Bestandteil dieses Factory-Flashbereichs.

Die direkte Programmierung umgeht den Runtime-Empfänger, Shutdown und die
transaktionale Rollback-Sicherung. Ein Abbruch kann ein unvollständig programmiertes
Gerät hinterlassen. Der Wiederherstellungsweg ist dann die erneute vollständige
Programmierung über den Debugzugang.

### 4.2 USB-Update im laufenden System

```mermaid
sequenceDiagram
    participant H as Luna-Host
    participant A as Core0 / Runtime-Dienst
    participant J as Journal / Slots
    participant B as MCUboot
    H->>A: Inventar und Session lesen
    H->>H: Signaturen und vollständigen Satz prüfen
    H->>A: Vorbereitung für diese Session
    A->>A: Shutdown, SAFE, Core1 anhalten
    H->>A: Geordnete Imageblöcke
    A->>J: Secondary schreiben und prüfen
    H->>A: Aktivieren
    A->>J: PREPARED committen
    A->>B: Reset
    B->>J: SWAPPING, nativer Tausch, TESTING
    B->>A: Neuen Satz zur Probe starten
    A->>A: Gemeinsame Gesundheit, Shutdown, SAFE
    A->>J: ACCEPTED committen
    A->>B: Reset zur endgültigen Bestätigung
    B->>A: Akzeptierten Satz starten
    H->>A: Neue Session und alle Hashes prüfen
```

Die Vorbereitung ist zunächst nur RAM-Zustand. Sie aktiviert keinen Slot.
Erst wenn alle Dateien vollständig empfangen und erneut geprüft sind, darf der
Empfänger PREPARED dauerhaft schreiben. Ein abgebrochener Upload lässt den alten
Primary-Satz unverändert; nach der Wartungsfrist wird er wieder gestartet.

Das Gerät empfängt die Images nacheinander, jeweils in steigender Offsetreihenfolge.
Es schreibt sie mittels Zephyrs gepuffertem `flash_img` und progressivem Löschen.
Nach jeder Datei prüft es Größe, vollständigen SHA256, Komponenten-UUID und Cohort;
vor Aktivierung werden diese Prüfungen für alle Dateien wiederholt.
Die maßgebliche RSA-Signaturprüfung auf dem Gerät erfolgt anschließend in MCUboot.

### 4.3 Was wird bestätigt?

Drei Ereignisse sind auseinanderzuhalten:

| Ereignis | Bedeutung |
|---|---|
| Block bestätigt | Der Empfänger hat diesen Teil verarbeitet; noch kein erfolgreicher Firmwarewechsel |
| Aktivierung bestätigt | PREPARED wurde geschrieben; Installation/Probe können noch scheitern |
| Gemeinsamer Satz akzeptiert | Alle Startkriterien erfüllt, ACCEPTED dauerhaft, native Bestätigungen beim Folgeboot abgeschlossen |

Der Host meldet Erfolg erst nach einer neuen Bootsession mit ACCEPTED sowie den
exakt erwarteten Hashes und Cohorts aller Komponenten. Ein Versionsvergleich
oder ein abgeschlossener Fortschrittsbalken allein reicht nicht.

## 5. Aufbau und Implementierung

### 5.1 Quellcode und Schichtengrenzen

Alle Pfade dieser Tabelle beziehen sich auf das Git-Repository.

| Datei/Bereich | Implementierte Aufgabe |
|---|---|
| `src/boards/common/mcuboot/boot_cohort.c` | Hook vor/nach nativem `boot_go`, gemeinsame Zustände, Baseline, Kohärenz und Rückfall |
| `src/boards/common/mcuboot/boot_watchdog.c` | Strenger Ersatz der schwachen nativen Setup-/Feedadapter; Fehler führen zu FIH-PANIC |
| `src/boards/common/mcuboot/transaction_storage.c/.h` | Zuordnung der DT-Slots, Flash-I/O, Journalgeometrie, Größen-/SHA256-Ermittlung |
| `src/common/firmware/journal.c/.h` | Plattformunabhängiges Journalformat, Lesen und Anhängen ohne dynamische Allokation |
| `src/common/firmware/image_set.c/.h` | Begrenzter Parser für geschützte Imagefelder; keine eigenständige Authentifizierung |
| `src/boards/common/mcuboot/update_service.cpp/.hpp` | Anwendungseitiger SMP-Dienst und gemeinsame Gesundheitsannahme außerhalb des Echtzeitpfads |
| `src/boards/common/mcuboot/integration.cmake` | Bindet gemeinsame Bootquellen ein und exportiert Factory-Flashgrenzen |
| `src/boards/luna/L260009_V10/mcxn947/boot_identity.c` | Native N947-Komponentenklassenprüfung |
| `src/boards/luna/L260007_V40/mcuboot_identity.c` | Entsprechende A156-Klassenprüfung |
| `src/apps/.../sysbuild.conf`, `sysbuild.cmake`, `sysbuild/mcuboot.conf` | Bootmodus, Schlüssel, Komponentenzahl, Signiermetadaten und Bootoptionen |
| `scripts/luna/sysbuild/CMakeLists.txt` | Gemeinsame Cohort und Signierargumente eines vollständigen Builds |

Der eigentliche MCUboot-Quellcode liegt als externe Workspace-Abhängigkeit unter
`bootloader/mcuboot/`. Zephyr liegt unter `zephyr/`. Beide gehören nicht zum
Git-Quellbestand `luna-plc/`; die Luna-Erweiterungen bleiben im Repository.
Der geprüfte Workspace verwendet MCUboot 2.4.0 und Zephyr 4.4.1.

### 5.2 Journalformat und Zustandsautomat

Das Journal besteht aus zwei gleich großen, unabhängig löschbaren Bänken.
Ein Record umfasst 1024 Byte. Zahlen sind little-endian.

| Offset | Länge | Inhalt |
|---:|---:|---|
| 0 | 4 | Magic `LUJT` |
| 4 | 4 | Formatversion 1 |
| 8 | 4 | Sequenznummer |
| 12 | 4 | Transaktionszustand |
| 16 | 4 | Komponentenanzahl |
| 32 | bis 8 × 72 | Je Komponente: alte Größe, neue Größe, alter SHA256, neuer SHA256 |
| 1004 | 4 | CRC32/IEEE über Bytes 0 bis 1003 |
| 1008 | 16 | Commit: `LUJC`, Sequenz, invertierte Sequenz, gleiche CRC |

Unbenutzte Recordbytes sind null. Der Commit wird zuletzt in einer ausgerichteten
16-Byte-Einheit geschrieben. Ein erfolgreicher Append verlangt verifizierten
Readback. Der neueste gültige Record bestimmt den Zustand; zerrissene uncommittete
Records werden bei vorhandenem gültigem Vorgänger übersprungen. Beim Bankwechsel
bleibt die Bank mit dem letzten gültigen Record erhalten, während die andere
gelöscht wird. Zulässige Bankgrößen sind integral durch 1024 teilbar und höchstens
64 KiB; die Flashschreibausrichtung muss 16 Byte unterstützen.

| Wert | Zustand | Bedeutung |
|---:|---|---|
| 1 | PREPARED | Vollständiger neuer Satz geprüft und zur Installation freigegeben |
| 2 | SWAPPING | Gemeinsamer Installationsvorgang läuft |
| 3 | TESTING | Neuer Satz gestartet, gemeinsame Annahme steht aus |
| 4 | ACCEPTED | Gemeinsame dauerhafte Annahme; Einzelbestätigungen dürfen vervollständigt werden |
| 5 | ROLLING_BACK | Rückfall wird koordiniert |
| 6 | FAILED | Alter Satz wieder vollständig verfügbar, letzter Updateversuch fehlgeschlagen |

Normale Folge: `ACCEPTED → PREPARED → SWAPPING → TESTING → ACCEPTED`.
Fehler können über `ROLLING_BACK → FAILED` führen; ein bereits vollständig alter
Satz kann unmittelbar als FAILED festgestellt werden. `prepared` im USB-Status
ist dagegen ein flüchtiges RAM-Flag und nicht gleichbedeutend mit Journal-PREPARED.

### 5.3 Imageaufbau, Identität und Paketformat

Ein signiertes MCUboot-Image enthält Header, ausführbaren Payload, geschützte
TLVs und weitere native Hash-/Signatur-TLVs. Die aktuellen Builds verwenden
RSA-2048/PSS. Die geschützten Luna-relevanten Felder sind:

| Tag | Inhalt |
|---|---|
| `0x75` | Native Komponentenklasse als UUID |
| `0xa0` | Luna-Identität als JSON, unter anderem Hardware, MCU, Core, Layout und Anwendung |
| `0xa1` | Gemeinsame Cohort, genau 32 kleingeschriebene ASCII-Hexzeichen |

Die native UUID bindet das Image an die vom Bootloader konfigurierte Rolle und
Hardware-/Layoutklasse. Der Host prüft zusätzlich die ausführliche Identität.

`.lunafw` ist ein unkomprimiertes ZIP mit `manifest.json` und `image-0.bin` bis
`image-(N-1).bin`. Das Manifest enthält `format="luna-firmware-set"`, `schema=1`,
`cohort` und geordnete Einträge mit `id`, `file`, `size`, `sha256`.
Es ist ein Index, keine zusätzliche Signatur oder Vertrauensquelle.
Alle enthaltenen Images sind einzeln signiert und an dieselbe Cohort gebunden.

Der Parser erlaubt maximal acht Images, 2 MiB je Datei, 4096 Byte Manifest und
insgesamt 16 MiB plus 8192 Byte. Komprimierte/verschlüsselte, doppelte, zusätzliche
oder widersprüchliche Mitglieder werden abgewiesen. Gerätekapazitäten können
wesentlich kleiner sein und werden separat geprüft. Der Host entpackt nicht in
ein Dateisystem und akzeptiert keine Manifestüberschreibung signierter Identität.

HEX und BIN werden vom Build getrennt signiert. Wegen zufälliger RSA-PSS-Signaturbytes
können ihre vollständigen Dateihashes bei gleichem Payload verschieden sein.
Für einen Rückfallvergleich zählt deshalb der vor dem Update tatsächlich vom
Gerät gemeldete Hash. Der native Imagehash und der Hash der vollständigen
signierten Datei sind ebenfalls unterschiedliche Größen.

## 6. Kommunikation mit dem Runtime-Empfänger

### 6.1 Transport und Trennung vom Debug-UART

Der USB-Updateempfänger läuft in der Anwendung auf Core0. Der Bootloader selbst
hat im aktuellen N947-Profil weder seriellen MCUboot-Recoveryempfang noch USB-DFU
aktiviert. Während Reset und Boot kann der USB-Serviceport verschwinden.
Ohne startfähige Serviceanwendung ist SWD der hier verfügbare Wiederherstellungsweg.

Der Pfad lautet:

```text
CLI oder Browser → Python-Updater → USB CDC / SMP → Zephyr mcumgr
→ gemeinsamer Runtime-Dienst → Secondary-Slots und Journal
→ Reset → MCUboot
```

Debug-UART und USB-SMP-Port sind unterschiedliche Schnittstellen. Der Pythonhost
öffnet den Serviceport exklusiv. CLI und Web-Updater dürfen ihn nicht gleichzeitig
besitzen. Die CDC-Verbindung verwendet serielles SMP-Framing mit Base64,
Längenfeld und CRC16; SMP-Header sind big-endian, Nutzdaten CBOR. Das Luna-
Deskriptorfeld enthält ausdrücklich little-endian Dateigrößen.

### 6.2 Befehle und Status

Die verbindlichen Nutzdatenfelder beschreibt die
[SMP-v2-Protokollreferenz](../docs/luna_os/monitor/firmware-set-update.md).
Luna verwendet Gruppe 64 und folgende Befehle:

| ID | Richtung | Zweck |
|---:|---|---|
| 0 | Read | Protokollversion, Gerät, Session, Betriebs-/Journalzustand und Fortschritt |
| 1 | Write | Satz für die gelesene Seriennummer/Session vorbereiten und Shutdown anfordern |
| 2 | Write | Vollständigen Satz nochmals prüfen und PREPARED committen |
| 3 | Read | Inventar einer Komponente: Identität, Version, Kapazität, Hash, Cohort |
| 4 | Write | Block mit Komponentenindex, Dateioffset und 1 bis 512 Datenbytes |

Andere Kommandos werden durch den Command-Gate abgewiesen, auch native einzelne
Bestätigung, natives Upload/Erase und allgemeiner Reset. Damit kann der normale
mcumgr-Einzelimagepfad die Satzentscheidung nicht umgehen.

`state` beschreibt das Luna-Betriebsprogramm, beispielsweise Main=1 und SAFE=4.
`transaction` beschreibt die Journalzustände aus Kapitel 5.2. `completed` ist eine
Bitmaske vollständig empfangener Komponenten; `received` zählt Bytes der aktuellen
Komponente. `reset_cause` enthält die von Zephyr gelesene Resetursache, oder null
bei fehlender Verfügbarkeit. Seriennummer und Bootsession binden eine Vorschau
an das konkrete laufende Gerät.

### 6.3 Echtzeitgrenze und Synchronisierung

Die Anwendung ruft beim Setup `luna::update::setup(luna, session, trial_ms, quiesce)`
auf. Die Session muss frisch und ungleich null sein, die Probedauer positiv.
Ein Setupfehler wird von der App als Setup-FATAL behandelt.
`reportHealthy()` publiziert nur einen atomaren Gesundheitswert aus dem normalen
App-Pfad. Es schreibt keine Flashdaten und bestätigt keinen Slot direkt.

Ein fester SMP-Worker bearbeitet Kommandos; ein verzögerter Systemworker prüft
alle 100 ms Fristen und Annahmebedingungen. Ein gemeinsames Atomic-Flag
serialisiert beide. Flash-I/O läuft weder im Timer-ISR noch in zyklischen
Scheduler-Callbacks. Der Empfang verwendet feste Zustände, einen Streamkontext
und einen 512-Byte-Puffer für den letzten Block.

Die tatsächliche Übertragung wartet auf SAFE. Auf N947 beendet Shutdown die
HF-Aktionen, setzt die LED sicher und fordert Core1 zum Stoppen auf. Nach dessen
Bestätigung hält der Quiesce-Callback Core1 in Reset. Nur ein Heartbeat-Warteprogramm
im Flash wäre während Flashprogrammierung keine ausreichende Stilllegung.

### 6.4 Fristen, Wiederholung und Verbindungsausfall

- Shutdown bleibt Anwendungspolitik. Der Host erfindet keine allgemeine Frist für
  einen physisch erforderlichen Anlagenstopp; die MCU-Watchdogpolicy gilt weiterhin.
- SAFE-Inaktivität ist aktuell auf 60 s konfiguriert. Fortschritt durch empfangene
  Daten aktualisiert die Frist, bloßes Statuspolling nicht.
- Nach PREPARED wird ein Reset mit etwa 1 s Verzögerung angesetzt.
- Der Software-Probelauf hat aktuell 30 s ab Servicesetup; ein Hardwarewatchdog
  deckt zusätzlich festhängende Start-/Worker-/Bootpfade ab.
- Nach Aktivierung beobachtet der Host bis zu 90 s lang neue Sessions und Annahme.
  Ein Beobachtungstimeout allein beweist nicht, welcher Satz tatsächlich aktiv ist.

Der letzte identische Block kann idempotent bestätigt werden. Das ist kein
allgemeiner Wiederaufnahme- oder automatischer Retrymechanismus. Der Host startet
bei Transportfehlern keinen neuen Uploadversuch. Flash-/Hashfehler sperren den
laufenden Transfer bis Reset.

Geht nur die Antwort auf Aktivieren verloren, kann PREPARED schon dauerhaft sein.
Der Host sendet Aktivieren dann nicht erneut, sondern beobachtet ausschließlich
den Folgestart. Bei Rollback muss ein Techniker einen neuen Versuch auslösen.

## 7. Luna-Werkzeuge: Build, CLI und Webinterface

### 7.1 Vollständige Artefakte bauen

Alle folgenden Befehle werden im **Workspace-Verzeichnis neben `luna-plc/`**
ausgeführt. Relative Eingabe-/Ausgabepfade beziehen sich auf diesen Workspace.

```bash
./luna.py --offline build L260009_V10 N947a full
```

Für A156:

```bash
./luna.py --offline build L260007_V40 MCXA156_0 full
```

Der vollständige Luna-Sysbuild erzeugt die konfigurierte Bootdomäne und alle
Appdomänen, setzt gemeinsame Cohort/Identitätsfelder und signiert mit dem
konfigurierten Schlüssel. `build/luna_full.hex` dient der Erstprogrammierung,
`build/luna-update.lunafw` dem Runtime-Update. `zephyr.elf` enthält Symbole für
Diagnose; ein ELF ist kein Uploadpaket. Vor einem weiteren Build benötigte
Artefakte sichern, da das Buildverzeichnis neu erzeugt werden kann.

Die momentanen Laborbuilds von N947 und A156 verwenden den projektlokalen
A156-Entwicklungsschlüssel. Er ist kein Produktionsschlüssel. Die öffentliche
Prüfdatei lautet relativ zum Workspace:

```text
luna-plc/src/apps/L260007_V40/MCXA156_0/C0_M33F/keys/l260007_v40-dev-rsa-2048-public.pem
```

### 7.2 Direkter CLI-Flashweg

Der Standardbefehl nutzt die letzte erfolgreiche Buildauswahl und den
konfigurierten West-Runner:

```bash
./luna.py --offline flash
```

Eine explizite Zielauswahl veranlasst vorher die Buildvorbereitung:

```bash
./luna.py --offline flash L260009_V10 N947a full
```

Für die reproduzierbare Programmierung einer bereits fertigen Factory-HEX-Datei:

```bash
./luna.py --offline --no-update-check flash-file build/luna_full.hex --device MCXN947 --dry-run
./luna.py --offline --no-update-check flash-file build/luna_full.hex --device MCXN947
```

Bei mehreren Probes `--probe SERIENNUMMER` ergänzen; für einen eigenen Installationsort
`--linkserver /pfad/zu/LinkServer`. Auf dem vorliegenden Board wird das generische
`MCXN947`-Geräteprofil verwendet. Für A156 lautet das Gerät `MCXA156`.

`commands/flash_file.py` prüft Dateityp, Größenlimit und Intel-HEX-Records einschließlich
Prüfsummen und EOF. Es zeigt SHA256 und den exakten Aufruf an und startet
`LinkServer flash --update-mode none ... load DATEI`. Es baut nicht neu, verwendet
kein West und fordert weder Mass-Erase noch Probe-Firmwareupdate an. Es prüft
keine Projektkompatibilität und keine Firmware-Signatur vor dem Schreiben.
Die HEX-Adressen bestimmen den Schreibumfang. MCUboot prüft beim späteren Start
separat; das macht den direkten Schreibvorgang nicht transaktional.

`--dry-run` prüft nur und zeigt den Befehl an. Ein erfolgreiches LinkServer-Ende
bestätigt die Programmierung, nicht bereits Heartbeat, LED oder Laufzeitgesundheit.

### 7.3 USB-Update per CLI

Platzhalter `UPDATE_PORT` durch den stabilen Gerätepfad des USB-Serviceports
ersetzen. `PUBLIC_KEY.pem` bezeichnet die oben genannte oder eine bewusst
konfigurierte passende öffentliche Prüfdatei.

```bash
./luna.py --offline update UPDATE_PORT build/luna-update.lunafw --public-key PUBLIC_KEY.pem
```

Ohne `--apply` führt das Werkzeug nur Paket-/Signaturprüfung und Geräteinventarisierung
aus und zeigt die Vorschau als JSON. Es startet keinen Shutdown und schreibt nicht.
Zum tatsächlichen Update:

```bash
./luna.py --offline update UPDATE_PORT build/luna-update.lunafw --public-key PUBLIC_KEY.pem --apply
```

Vor Beginn liest der Host Gerät, Session und vollständiges Inventar erneut.
Veränderte Vorschau-/Gerätedaten verhindern den Start. Im Normalmodus sind
Anwendungswechsel und Downgrades gesperrt. `--expert` erlaubt diese beiden Fälle,
umgeht aber weder Signatur, Hardware/Core/Layout/UUID, Kapazitätsprüfung noch
Zusammengehörigkeit des Satzes. Dies ist Hostpolitik, kein hardwaregesicherter
Anti-Rollback-Zähler.

`firmware_update.py` wählt anhand des Paketinhalts den Adapter. `.lunafw` verwendet
`firmware_set_update.py` mit dem gemeinsamen v2-Verfahren. Der alte BIN/v1-Adapter
bleibt für ältere Firmware vorhanden; daraus folgt keine zugesicherte
Abwärtskompatibilität des neuen Geräteservices.

### 7.4 Paket exportieren

```bash
./luna.py --offline export-update build/luna-update.lunafw --output temp/n947-0.1.3.lunafw --public-key PUBLIC_KEY.pem
```

Das Zielverzeichnis muss existieren. Der Export prüft das bereits signierte Paket,
verändert dessen Bytes nicht, signiert nicht neu und greift nicht auf Hardware zu.
Bestehende Zieldateien werden nicht überschrieben. Für neue Firmware `.lunafw`
verwenden; der Export unterstützt außerdem historische Einzel-BINs mit `.bin`.
Die CLI-Hilfetexte des Exports nennen teilweise noch ausschließlich BIN, obwohl
die Implementierung bereits beide Formate behandelt.

### 7.5 Webinterface: Bedienung

```bash
./luna.py --offline monitor DEBUG_UART --update-port UPDATE_PORT --open-browser
```

Der Pythonprozess betreibt das lokale Webinterface standardmäßig unter
`http://127.0.0.1:8080/`. Der Browser kommuniziert mit diesem Hostprozess, nicht
mit einem Webserver auf N947 Core1. `DEBUG_UART` und `UPDATE_PORT` müssen auf
unterschiedliche Geräte zeigen. Ohne `--update-port` ist die Updatefunktion deaktiviert.

1. Im Bereich **System / Firmware update** das vollständige `.lunafw` auswählen.
2. Die Vorschau anfordern. Sie prüft Signaturen und liest das aktuelle Geräteinventar.
3. Ziel, Version, Komponentendaten und Kompatibilität vergleichen.
4. Update starten und den kontrollierten Anlagenstopp bestätigen.
5. Shutdown, Übertragung, Neustart und abschließende Annahme abwarten.
6. Nach einem Fehler Ursache beheben und eine neue Vorschau bzw. einen manuellen
   Versuch starten. Ein Uploadende allein ist keine Erfolgsbestätigung.

Eine andere Dateiauswahl oder eine Änderung des Expertenmodus verwirft die
vorherige Freigabe in der Oberfläche. Es gibt aktuell keinen separaten
Browserknopf zur Wiederaufnahme eines unterbrochenen Uploads.

### 7.6 Webinterface: Implementierung

`commands/monitor.py` stellt die HTTP-Endpunkte bereit, `web/firmware-update.js`
die Bedienung, `firmware_update_actor.py` einen eigenen seriellen Worker. Dieser
verwendet dieselben `preview()`-/`transfer()`-Funktionen wie die CLI. Flashlogik
wird nicht im Browser nachimplementiert.

| Endpoint | Funktion |
|---|---|
| `GET /api/v1/update` | Gecachten Workerzustand, Fortschritt und Vorschau lesen |
| `POST /api/v1/update/preview` | Paketbytes zur Prüfung übergeben; Expertenwahl über `X-Luna-Expert` |
| `POST /api/v1/update/start` | Geprüfte Vorschau mit einmaligem Token starten |

Der Worker hält Paketbytes und erwartetes Inventar für diesen Vorgang fest.
Ein zufälliges Vorschautoken bindet den Start daran und wird beim Start verbraucht.
Der Transfer prüft das Gerät nochmals. HTTP behandelt Größenbegrenzungen und
weist erkannte Cross-Origin-Anfragen zurück; die Oberfläche wird nur auf Loopback
bereitgestellt. Diese Maßnahmen sind keine MCU-Benutzerauthentifizierung.

Der Monitor lädt aktuell fest den oben genannten öffentlichen Entwicklungsschlüssel;
eine CLI-Option zum Austausch dieses Web-Prüfschlüssels existiert noch nicht.
Eine Produktionsschlüsselumstellung muss deshalb Bootloader, Signierung und
Host-/Web-Prüfkonfiguration gemeinsam berücksichtigen.

## 8. Sicherheit, Fehlerbehandlung und Wiederherstellung

### 8.1 Prüfungen an den jeweiligen Grenzen

Der Host prüft alle Signaturen und die vollständige Zielkompatibilität vor
Shutdown. Der Runtime-Dienst prüft Übertragungsintegrität und passende Komponenten-
UUID/Cohort. MCUboot prüft die Signatur unabhängig vom Host, bevor Code startet.
Der gemeinsame Hook verhindert die Freigabe eines inkohärenten Satzes.

CRC im Journal erkennt Beschädigung und unvollständige Records; sie ist keine
kryptografische Authentifizierung des Journals. Die Bootsession verhindert die
versehentliche Nutzung einer veralteten Vorschau; sie ist kein Passwort.
N947 erzeugt sie aus Hardwarezufall, A156 verwendet derzeit seinen bisherigen
Zykluszähler-/retained-Bootzählerpfad. Dessen Kaltstart-Frische ist noch zu prüfen.

Die Images sind signiert, aber hier nicht als vertraulich verschlüsselte Payloads
behandelt. Produktionsschlüssel, Debugsperren, Geräteberechtigung und ein gegen
Angreifer abgesicherter Anti-Rollback-Mechanismus sind gesonderte Produktentscheidungen.

### 8.2 Watchdog und Neustartpolicy

MCUboot verwendet aktuell 60 s Hardwaretimeout und native Fortschrittspunkte
zum Füttern. Der gemeinsame Adapter führt bei Setup-/Feedfehlern FIH-PANIC aus.
Ein vom Scheduler unabhängiger Dauerfütterer würde die Hängererkennung unterlaufen
und ist nicht vorgesehen.

N947 behält während TESTING den geerbten Bootwatchdog. Bei akzeptierter/erfolgreich
zurückgefallener Bring-up-Firmware mit normaler Haltpolicy wird er beim Setup
über den MCU-Adapter gestoppt. Dazu muss zusätzlich zum Treiber-Disable der
funktionale WWDT-Clockdivider angehalten werden. Bei SAFE-Wartung wird erneut
ein 60-s-Watchdog eingerichtet.

`LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART` steht für N947 derzeit auf 0. Wert 1 nutzt
den konfigurierten normalen 6-s-Watchdog und 3-s-FATAL-Cooldown. A156 verwendet
seine automatische Neustartpolicy. Boot-/Updateüberwachung und das normale
FATAL-Verhalten sind getrennte Zuständigkeiten; siehe
[Fehlerbehandlung](../docs/luna_os/error-handling.md).

### 8.3 Fehlerfälle und Bedienreaktion

| Beobachtung | Bedeutung und nächster Schritt |
|---|---|
| Vorschau inkompatibel / Signatur ungültig | Nichts aktivieren; passendes vollständig signiertes Paket/Prüfschlüssel wählen |
| Gerät/Session seit Vorschau geändert | Neue Vorschau erstellen |
| Upload unterbrochen | Kein automatischer Retry; alten Satz nach Wartungsreset prüfen, Verbindung reparieren |
| Aktivierungsantwort fehlt | Ergebnis unbekannt; Folgestart beobachten statt Aktivierung wiederholen |
| Journal FAILED, alte Hashes stimmen | Rollback nachgewiesen; Fehlerursache untersuchen, neuen Versuch manuell starten |
| ACCEPTED, aber andere Hashes als erwartet | Kein Updateerfolg melden; tatsächlichen Gerätestand untersuchen |
| Kein startfähiger USB-Service | SWD-Diagnose bzw. vollständige passende Factory-HEX programmieren |
| Ungültiges Journal und widersprüchlicher Swapzustand | Keine manuelle Byte-/Zeigeränderung; Flash sichern und Bootzustand diagnostizieren |

Das Verfahren garantiert nicht die Wiederherstellung bereits unabhängig beschädigter
alter Images. Es setzt gültige ursprüngliche Firmware und die spezifizierte
Flashfunktion voraus. Ein nach ACCEPTED später auftretender normaler Appfehler
löst nicht automatisch einen Rollback auf die vorherige Version aus.

## 9. Portierung, Wartung und Qualifikation

### 9.1 Weiteres Target oder weitere Komponenten

Für eine Erweiterung sind die folgenden zusammenhängenden Schritte erforderlich:

1. Komponentenanzahl, Rollen, Primary-/Secondary-Slotpaare und Journal festlegen.
   Der Adapter ordnet Komponente i den Slots `2*i` und `2*i+1` zu.
2. Lösch-/Schreibgeometrie, Slotreserven und native MCUboot-Unterstützung prüfen.
   Die aktuelle Empfängerkapazitätsberechnung setzt die passende gleichmäßige
   Sektorgeometrie voraus; sie ist keine allgemeine Lösung für jeden Flashcontroller.
3. Jede App für ihren Primary und eigenen RAM-Bereich linken, Rollen-UUID und
   Layoutidentität festlegen. Start und Stilllegung weiterer Kerne implementieren.
4. `CONFIG_UPDATEABLE_IMAGE_NUMBER`, Bootprüfung, Signierung und Sysbuild-Metadaten
   konsistent konfigurieren; gemeinsamen Bootadapter einbinden.
5. Einen Wartungseigentümer bestimmen, `setup()` aufrufen, sichere Shutdown-/SAFE-
   Aktionen sowie gemeinsame Gesundheitskriterien und Watchdogpolicy implementieren.
6. Vollständiges Paket erzeugen, erstprogrammieren und Erfolgs-/Unterbrechungs-/
   Rollbackfälle auf Hardware prüfen.

Eine dritte Komponente braucht kein neues Paketformat. Sie verlangt aber reale
Speicher-, Start- und Gesundheitsintegration. Auch eine Bootloaderänderung selbst
ist aktuell kein `.lunafw`-Anwendungsupdate; dafür ist ein gesonderter sicherer
Migrationsweg oder die vollständige SWD-Provisionierung erforderlich.

### 9.2 Verifikation und bekannte Grenzen

Der [N947-Implementierungsbericht](../docs/luna_os/development/l260009-n947-implementation-log.md)
enthält die konkreten Testläufe und Artefakte. Nachgewiesen sind reguläre Updates
beider Komponenten, Uploadabbruch, Signaturfehler, fehlende gemeinsame Bestätigung,
Watchdog-Rollback und Reset zwischen nativen Swap-Kopierschritten.

Hosttests prüfen Journalunterbrechungen, Image-/Paketparser und den Updateablauf.
Sie ersetzen keine Prüfung der Flash-ECC bei Spannungsverlust innerhalb eines
physischen Schreibvorgangs. Echte Brownout-/Power-Cut-Tests, A156-Hardwaremigration
und Produktionsschlüssel-/USB-Qualifikation bleiben offen. Die Webbedienung wurde
im letzten Bring-up nicht interaktiv im Browser qualifiziert.

Temporäre Messdaten, Fehlerpakete und Symbole liegen gemäß
[Temp-Richtlinie](../docs/luna_os/development/temporary-workspace-data.md) unter `../temp/`.
Quelltests und dieses Handbuch bleiben im Git-Repository. Bei Änderungen müssen
insbesondere Implementierung, Partitionsbeschreibung, Identitäten, Protokoll und
Bedienbefehle gemeinsam auf Konsistenz geprüft werden.

Die [SMP-v2-Referenz](../docs/luna_os/monitor/firmware-set-update.md) bleibt die kompakte Referenz
für die Kommunikation. Die [historische USB-Dokumentation](../docs/luna_os/monitor/usb-firmware-update.md)
beschreibt die Vorgeschichte des Einzelimagepfads und ist keine alternative
Designvorgabe für die neuen Komponentensätze.
