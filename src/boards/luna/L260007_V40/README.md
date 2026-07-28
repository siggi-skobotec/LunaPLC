# L260007 - DeSAB Thermoelement Sensor

Dieses Verzeichnis enthält die Zephyr-Board-Beschreibung für das Board `L260007`.

`L260007` ist ein auf einem NXP MCX-A156 basierender Thermoelement-Sensor. In der Revision 4.0, der sogenannten KWK-Verkaufsversion, wurde die Schaltung als sehr kompakte Baugruppe mit BGA-MCU umgesetzt. Die Platine ist ungefähr so groß wie eine 2-Euro-Münze und dient zum Auslesen eines Typ-J-Thermoelements.

Das Board ist Teil des Luna-Projektes und wird als DeSAB-fähige Sensorbaugruppe verwendet.

## Namensschema

Der Boardname folgt dem internen Luna-Projektschema:

    L260007

Bedeutung:

    L       Luna-Projekt
    26      Entwicklungsjahr 2026
    0007    siebtes Board dieser Reihe

Das führende `L` wird bewusst groß geschrieben, damit der Projektbezug im Dateibaum eindeutig erkennbar bleibt.

## Zielplattform

    Board:        L260007
    MCU:          NXP MCX-A156
    Package:      MCXA156VPJ
    Core:         Cortex-M33
    Funktion:     Typ-J Thermoelement-Sensor
    Systemrolle:  DeSAB-Sensorbaugruppe

## Verzeichnisstruktur

Das Board folgt der Zephyr-Board-Struktur:

    boards/luna/L260007/

Dabei steht:

    luna      Vendor-/Projektkennung
    L260007   Boardname

Weitere Unterverzeichnisse nach MCU oder Core werden hier bewusst nicht verwendet, da Zephyr Boards primär nach Vendor und Boardname strukturiert.

## Dateien

### board.yml

Beschreibt das Board für Zephyr.

Hier werden unter anderem der technische Boardname, der lesbare Boardname, der Vendor und der verwendete SoC angegeben.

### Kconfig.L260007

Enthält die board-spezifische Kconfig-Beschreibung.

Diese Datei macht das Board innerhalb der Zephyr-Konfiguration bekannt und verbindet es mit den passenden Board-/SoC-Optionen.

### Kconfig.defconfig

Enthält board-spezifische Default-Werte für Kconfig.

Hier werden Voreinstellungen gesetzt, die gelten sollen, wenn dieses Board ausgewählt wird.

### L260007_defconfig

Enthält die Standardkonfiguration des Boards.

Hier werden grundlegende Zephyr-Funktionen aktiviert, die für dieses Board grundsätzlich benötigt werden, zum Beispiel serielle Konsole oder GPIO-Unterstützung.

### L260007.dts

Zentrale Devicetree-Beschreibung des Boards.

Diese Datei beschreibt die konkrete Hardware-Sicht des Boards, zum Beispiel:

- verwendeter SoC
- gewählte Konsole
- aktivierte Peripherie
- GPIO-LEDs
- Chosen-Nodes
- board-spezifische Hardwarezuordnung

### L260007-pinctrl.dtsi

Enthält die Pinmux-/Pinctrl-Konfiguration des Boards.

Hier wird festgelegt, welche MCU-Pins für welche Peripheriefunktionen verwendet werden.

### L260007-extra-uarts.dtsi

Ergänzt zusätzliche LPUART-Instanzen des MCX-A156, die in der verwendeten Zephyr-/NXP-SoC-Beschreibung aktuell nicht vollständig enthalten sind.

Diese Datei ist ein lokaler Board-Workaround und soll langfristig entfallen, falls die fehlenden UART-Nodes upstream in Zephyr ergänzt werden.

## Aktueller Bring-up-Stand

Aktuell vorgesehen:

    UART0_RX = P0_20
    UART0_TX = P0_21
    Debug-Konsole über UART0

    Status-LED:
    GPIO3 / PIO0
    active high

Weitere Peripherie wird schrittweise ergänzt.

## TODO

### Hardwaretest

Die Board-Beschreibung kompiliert, muss aber noch auf echter Hardware geprüft werden.

Zu testen:

- UART0-Ausgabe
- UART0-Empfang
- GPIO-LED
- Taktkonfiguration
- Bootverhalten
- später: zusätzliche LPUARTs für DeSAB

### Zusätzliche UARTs

Die zusätzlichen LPUART-Instanzen wurden vorbereitet, aber noch nicht vollständig auf Hardware getestet.

Bei Verwendung eines zusätzlichen UARTs müssen geprüft werden:

- Pinmux
- Baudrate
- TX
- RX
- Interruptbetrieb
- Zusammenspiel mit LunaOS-/DeSAB-Kommunikation

DMA wird für den ersten Bring-up bewusst nicht verwendet.

### Upstream-Pull-Request prüfen

Die fehlenden LPUART-Nodes sind vermutlich kein LunaOS-spezifisches Problem, sondern eine unvollständige SoC-Beschreibung des MCX-A156 in Zephyr.

Wenn die zusätzlichen UARTs erfolgreich getestet wurden, sollte ein kleiner Pull Request für Zephyr geprüft werden.

Möglicher Inhalt:

    dts: arm: nxp: mcxa156: add missing LPUART2-4 nodes

Der Pull Request sollte nur die allgemeine SoC-Beschreibung ergänzen.

Nicht upstream gehören:

- LunaOS-spezifische Einstellungen
- board-spezifische Pinmux-Konfiguration
- projektinterne Kommentare
- L260007-spezifische Konfiguration

Die zusätzlichen UART-Nodes sollten im SoC-Devicetree standardmäßig `disabled` bleiben. Boards aktivieren nur die Instanzen, die sie tatsächlich verwenden.

## Build-Hinweis

Beispiel für einen Clean Build:

    west build \
      -p always \
      -b L260007 \
      src/apps/L260007/MCX_A156/M33_C0 \
      -d build/L260007_MCX_A156_M33_C0

## Status

Aktueller Stand:

- Board wird von Zephyr erkannt
- Konfiguration wird verarbeitet
- Build läuft durch
- UART0-Konsole ist beschrieben
- Status-LED ist beschrieben
- zusätzliche UART-Nodes sind vorbereitet

Die tatsächliche Funktion muss im nächsten Schritt auf echter Hardware geprüft werden.
