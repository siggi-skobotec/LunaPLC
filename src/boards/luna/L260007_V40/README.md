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

## Bootmodell

Das Board verwendet MCUboot als separates Zephyr-Sysbuild-Image. Der Resetvektor
des MCXA156 liegt in der Bootpartition ab Adresse `0x00000000`. MCUboot prüft
das signierte Image in Slot 0 und übergibt danach mit seinem standardmäßigen
Cortex-M-Chainload an dessen Vektortabelle.

Flashlayout des 1-MiB-Flash:

```text
0x00000000..0x0000FFFF  MCUboot       64 KiB
0x00010000..0x00087FFF  image-0      480 KiB
0x00088000..0x000FFFFF  image-1      480 KiB
```

Alle Grenzen sind am 8-KiB-Löschsektor des MCXA156 ausgerichtet. Der aktuelle
Zephyr-Standardmodus `swap using offset` benötigt keine Scratchpartition. Slot
0 und Slot 1 sind bewusst gleich groß; diese von MCUboot unterstützte Variante
hält das Layout einfach und lässt für beide Images dieselbe Nutzkapazität.

Die Anwendung wird mit MCUboot-Header signiert. Im kombinierten Image liegt der
Header am Beginn von Slot 0; die Anwendungsvektortabelle folgt am durch
`CONFIG_ROM_START_OFFSET` festgelegten Offset. Die Anwendung bestätigt ein
Testimage in ihrem ersten zyklischen Verarbeitungslauf. Diese Projektpolicy ist
in `app.cpp` implementiert und nicht im generischen Luna-Core.

### Bootdiagnose und Status

UART0 ist im Bootloader die normale Zephyr-Konsole und das unmittelbare
Zephyr-Log-Backend mit 115200 Baud. MCUboot verwendet seine regulären
Debug-Logs. Damit sind unter anderem Zephyr-/MCUboot-Banner, Start,
Imageprüfung, Swap-Entscheidung, Imageversion, Chainload-Adresse und Fehler über
den Standardpfad sichtbar. Der vollständige LPUART-Treiber einschließlich
Interruptunterstützung ist vorhanden; Shell, USB und MCUboot Serial Recovery
sind nicht aktiviert. Serial Recovery wird nicht parallel auf denselben UART
gelegt, weil dieses Protokoll und die Textkonsole den Eingang sonst gleichzeitig
besitzen würden. Diese Aussage betrifft den Bootloader: Ab Anwendungsrevision
14 stellt die laufende Firmware zwei USB-CDC-Schnittstellen für Debug und
SMP-Update bereit. Empfang und Schreiben erfolgen nach zyklischem Shutdown in
SAFE; der Bootloader prüft und aktiviert ausschließlich beim Neustart. Siehe
[USB-Implementierung und Tests](../../../../docs/luna_os/monitor/usb-firmware-update.md).

Der Statusausgang P3_0 wird über MCUBoots vorgesehenen Action-Hook gesteuert:

```text
Reset bis MCUboot-Startup       LOW (GPIO noch nicht übernommen)
Imageprüfung oder Update        HIGH
gültiges Image / vor Chainload  LOW
kein Image oder Bootfehler      HIGH, dauerhaft
```

Nach dem Standard-Chainload besitzt der Bootloader weder UART0 noch den
Statusausgang weiter; beide können von der Anwendung neu initialisiert werden.

Die Anwendung und MCUboot verwenden gemeinsam den projektlokalen RSA-2048-
Development-Key unter `src/apps/L260007_V40/MCXA156_0/C0_M33F/keys/`.
Sysbuild übergibt den privaten Schlüssel an Zephyrs regulären imgtool-Schritt;
MCUboot erzeugt daraus `autogen-pubkey.c` und bettet ausschließlich die
öffentlichen Verifikationsdaten ein. Der private Schlüssel liegt für dieses
Labor-/Entwicklungsprojekt lokal am dokumentierten Pfad und wird von Git ignoriert. Ein späterer
Produktionsschlüssel kann ohne Änderung des Bootlayouts ersetzt werden.

## Verifikation

Nach Änderungen an Bootloader, Layout oder Signing sind ein vollständiger
Sysbuild-Flash und ein Reset ab Adresse `0x00000000` zu prüfen. Ein Debugger-
Start direkt an der Anwendung verifiziert den Bootpfad nicht. Der aktuelle Pfad
wurde auf dem Board über Resetvektor, MCUboot-`main`, Anwendungs-`main`, Setup
und ersten SPS-Zyklus verfolgt.

## TODO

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

Das vollständige, ab Reset bootfähige Image wird aus dem Workspace gebaut:

```text
./luna.py build L260007_V40 MCXA156_0 full
./luna.py flash
```

Ein Build des einzelnen Cores erzeugt nur das signierte Anwendungsimage für
Slot 0; er enthält nicht die Bootpartition und ist deshalb kein vollständiges
Factory-/Erstflash-Image.

## Status

Aktueller Stand:

- Board wird von Zephyr erkannt
- Konfiguration wird verarbeitet
- Build läuft durch
- UART0 ist in MCUboot und Anwendung jeweils über deren eigene Zephyr-
  Konfiguration beschrieben und wird beim Chainload vollständig übergeben
- Status-LED ist beschrieben
- zusätzliche UART-Nodes sind vorbereitet
- MCUboot wird als separates Sysbuild-Image mit normaler UART0-Konsole und
  Zephyr-/MCUboot-Logging erzeugt
