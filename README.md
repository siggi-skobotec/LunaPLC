# LunaOS Source Tree

> **Development status: Pre-Alpha**
>
> LunaOS is under active development. Its software architecture, APIs, supported hardware platforms and repository structure may change without notice.
>
> This repository is published to support collaborative development, technical documentation and early evaluation. It is not currently recommended for production use or safety-critical applications. No long-term API or compatibility guarantees have been defined yet.

## License status

Apache License 2.0 is the intended license for LunaOS.

Final approval by all project stakeholders is still pending. The project has not yet been formally released. Once the license decision has been approved, this section will be replaced by a definitive license statement.

## Repository scope

This directory contains the version-controlled source tree of the LunaOS project.

Only this `src/` directory is intended to be maintained as a Git repository. Local working data, build artifacts, datasheets, measurement data, pin matrices, external spreadsheets and machine-specific helper scripts do not belong in this repository. They should instead be stored in the local development environment or in an appropriate shared storage system such as Nextcloud.

Reusable scripts that are part of the project workflow may be stored in the `scripts/` directory. Scripts containing local paths, credentials or machine-specific configuration must remain outside the repository.

## Design concept

LunaOS is not a single firmware image for a single circuit board. The project contains multiple firmware instances for different assemblies, microcontrollers, system-on-chips and processor cores.

The directory structure deliberately represents the following technical hierarchy:

```
Assembly / board
    → Microcontroller / SoC
        → Processor core
            → Firmware instance
```

Example:

```
apps/L290013/MCX_N947/M33_0/
```

This path describes the following firmware instance:

```
Assembly:        L290013
Microcontroller: MCX_N947
Processor core:  M33_0
```

The deep directory structure is intentional. It prevents different hardware views, board revisions, microcontrollers and processor cores from being mixed together under short or ambiguous names.

## Directory structure

```
src/
├── apps/
├── boards/
├── boards_common/
├── luna_os/
├── common/
├── scripts/
├── tests/
├── west.yml
├── CMakeLists.txt
├── README.md
└── .gitignore
```

## apps/

Dieses Verzeichnis enthält die konkreten Firmware-Instanzen.

Struktur:

    apps/<BOARD>/<MCU>/<CORE>/

Beispiele:

    apps/L290013/MCX_N947/M33_0/
    apps/L290013/MCX_N947/M33_1/
    apps/L290013/MCX_E31B/M7_0/
    apps/L290013/iMX8MP/M7F_0/
    apps/L290015/MCX_A156/M33_0/

Eine App beschreibt nur die konkrete Firmware-Rolle für eine bestimmte Hardware-Sicht. Gemeinsame Laufzeitlogik gehört nicht in die App, sondern nach `luna_os/`.

Typische Dateien:

    app.cpp
    app.h
    prj.conf
    app.overlay
    CMakeLists.txt

Typische LunaOS-Einstiegspunkte:

    void lunaos_core_setup();
    void lunaos_sps_setup();
    void lunaos_hf_loop();
    void lunaos_loop();

## boards/

Dieses Verzeichnis enthält die Zephyr-Board-Beschreibungen für die einzelnen Hardware-Sichten.

Struktur:

    boards/<BOARD>/<MCU>/<CORE>/

Beispiele:

    boards/L290013/MCX_N947/M33_0/
    boards/L290013/MCX_N947/M33_1/
    boards/L290013/MCX_E31B/M7_0/
    boards/L290013/iMX8MP/M7F_0/
    boards/L290015/MCX_A156/M33_0/

Auch wenn mehrere Einträge dieselbe physische Baugruppe betreffen, können sie unterschiedliche Zephyr-Buildziele darstellen.

Das ist besonders bei Mehrkern-Mikrocontrollern wichtig, da jeder Core eine eigene Sicht auf RAM, Peripherie, Interrupts, Debug-Schnittstellen und Kommunikationskanäle besitzen kann.

Typische Dateien:

    board.yml
    board.dts
    board_defconfig
    pinctrl.dtsi
    Kconfig.board
    board.cmake

## boards_common/

Dieses Verzeichnis enthält gemeinsame Devicetree-Fragmente und Hardwarebeschreibungen, die von mehreren Board-Beschreibungen verwendet werden.

Beispiele:

    boards_common/L290013/L290013_common.dtsi
    boards_common/L290013/MCX_N947_common.dtsi
    boards_common/L290013/MCX_N947_memory.dtsi
    boards_common/L290015/L290015_common.dtsi

Gemeinsame Hardwareinformationen sollen hier abgelegt werden, damit sie nicht mehrfach gepflegt werden müssen.

Core-spezifische Festlegungen gehören dagegen in das jeweilige Verzeichnis unter `boards/`.

## luna_os/

Dieses Verzeichnis enthält den eigentlichen LunaOS-Kern.

LunaOS ist keine optionale Bibliothek, sondern die zentrale Laufzeitumgebung dieses Projektes. Die Apps werden um LunaOS herum aufgebaut und stellen nur die konkrete Firmware-Rolle bereit.

Mögliche Struktur:

    luna_os/
    ├── main.cpp
    ├── luna_os.cpp
    ├── luna_os.h
    ├── core/
    ├── subsystems/
    └── devices/

### luna_os/core/

Zentrale Laufzeitfunktionen von LunaOS.

Typische Inhalte:

- Initialisierung
- Zyklussteuerung
- Scheduler-nahe Funktionen
- Fehlerzustände
- interne Systemmechanismen

### luna_os/subsystems/

Tief in LunaOS integrierte Subsysteme.

Beispiel:

    luna_os/subsystems/desab/

DeSAB ist kein einfacher Gerätetreiber, sondern Teil der Kommunikations-, Routing- und Systemebene von LunaOS.

### luna_os/devices/

LunaOS-Gerätemodelle und abstrahierte Prozessabbilder.

Beispiele:

    luna_os/devices/analog/
    luna_os/devices/portmap/
    luna_os/devices/power/

Diese Komponenten stellen keine losgelösten externen Treiber dar, sondern sind Teil der LunaOS-Sicht auf die Hardware.

## common/

Dieses Verzeichnis enthält allgemeine Hilfsfunktionen, die keine direkte Abhängigkeit zum LunaOS-Kern besitzen.

Beispiele:

    common/luna_math.cpp
    common/luna_math.h
    common/misc.cpp
    common/misc.h
    common/dict.cpp
    common/dict.h

Code in `common/` soll möglichst klein, allgemein und wiederverwendbar bleiben.

Falls eine Funktion nur innerhalb von LunaOS sinnvoll ist, gehört sie nach `luna_os/`.

## scripts/

Dieses Verzeichnis enthält Skripte, die zum Repository gehören und reproduzierbare Arbeitsschritte unterstützen.

Beispiele:

    scripts/build_all.sh
    scripts/build_L290013_MCX_N947_M33_0.sh
    scripts/build_L290013_MCX_N947_M33_1.sh
    scripts/check_format.sh

In dieses Verzeichnis gehören nur Skripte, die auch auf anderen Entwicklungsrechnern sinnvoll ausgeführt werden können oder zumindest als Teil des Projektes nachvollziehbar sind.

Nicht hierher gehören:

- lokale Pfaddefinitionen
- persönliche Shell-Konfigurationen
- rechnerabhängige venv-Aktivierung
- lokale Adapter- oder Programmer-Pfade
- temporäre Testscripte ohne Projektbezug

Solche Skripte gehören in das lokale Arbeitsverzeichnis außerhalb dieses Repositories.

## tests/

Dieses Verzeichnis enthält Tests für einzelne Komponenten, Protokolle, Parser, Hilfsklassen und LunaOS-Mechanismen.

Mögliche Inhalte:

    tests/desab_packet_test/
    tests/portmap_test/
    tests/analog_test/
    tests/luna_math_test/

Tests sollen nach Möglichkeit so aufgebaut werden, dass einzelne Komponenten unabhängig von der Zielhardware überprüft werden können.

## Namenskonvention

Für Zielpfade wird nach Möglichkeit folgendes Schema verwendet:

    <BOARD>/<MCU>/<CORE>

Beispiele:

    L290013/MCX_N947/M33_0
    L290013/MCX_N947/M33_1
    L290013/MCX_E31B/M7_0
    L290013/iMX8MP/M7F_0
    L290015/MCX_A156/M33_0

### BOARD

`BOARD` beschreibt die Baugruppe, Leiterplatte oder Systemeinheit.

Beispiele:

    L290013
    L290015

### MCU

`MCU` beschreibt den Mikrocontroller, SoC oder Prozessorbaustein innerhalb der Baugruppe.

Beispiele:

    MCX_N947
    MCX_E31B
    MCX_A156
    iMX8MP

### CORE

`CORE` beschreibt den Zielkern der Firmware.

Beispiele:

    M33_0
    M33_1
    M7_0
    M7F_0

Die Nummerierung der Cores soll sich nach Möglichkeit an der Bezeichnung des Herstellers oder der verwendeten Zephyr-/SoC-Beschreibung orientieren.

## Lokale Arbeitsumgebung

Dieses Repository enthält bewusst nicht alle Daten, die während der Entwicklung verwendet werden.

Eine typische lokale Arbeitsumgebung kann zum Beispiel so aussehen:

    project/
    ├── workspace/      # lokale oder synchronisierte Arbeitsdaten
    ├── build/          # Build-Artefakte
    ├── scripts/        # lokale, rechnerabhängige Hilfsskripte
    └── src/            # dieses Git-Repository

Nur `src/` ist als Git-Repository vorgesehen.

## Nicht versionierte Daten

Folgende Daten sollen nicht Bestandteil dieses Repositories sein:

- Build-Verzeichnisse
- Compiler-Zwischendaten
- erzeugte Binärdateien
- lokale virtuelle Umgebungen
- lokale Toolchain-Pfade
- lokale Programmer-Konfigurationen
- Datenblätter
- Messdaten
- externe Tabellen
- Pinmatrizen
- persönliche Notizen
- temporäre Exportdateien

Diese Daten werden außerhalb des Repositories gepflegt.

## Pflegehinweise

Die Struktur dieses Projektes wird sich während der Entwicklung voraussichtlich weiter verändern.

Wenn Verzeichnisse verschoben, umbenannt oder in ihrer Bedeutung geändert werden, soll diese Datei entsprechend angepasst werden.

Diese README soll nicht jede einzelne Datei erklären. Sie soll erklären, warum die Struktur existiert und welche Art von Inhalt an welcher Stelle erwartet wird.

Detailinformationen gehören nach Möglichkeit in lokale `README.md`-Dateien der jeweiligen Unterverzeichnisse.
