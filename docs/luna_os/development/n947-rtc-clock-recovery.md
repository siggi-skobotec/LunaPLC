# N947 RTC: FRO16K-Zugriffspfad und erneuter Bring-up

Stand: 2026-09-22. Noch keine erfolgreiche Hardwareabnahme dieser Korrektur.

## Befund und Ursache

NXP bestätigt für MCXN947: Auch bei OSC32K als Kalendertakt benötigt der
RTC-Registerzugriff den aktivierten FRO16K mit Ausgängen nach VBAT **und MAIN**.
Quelle: [NXP-Support, reproduzierter RTC-Initialisierungsfehler](https://community.nxp.com/t5/MCX-Microcontrollers/iRTC-failed-to-initialized-using-32k-osc-on-MCXN947/m-p/2260829).

Im geprüften Quellstand waren drei relevante Fehler vorhanden:

1. `cN947Rtc::book()` verwendete `CLOCK_SetupClk16KClocking(kCLOCK_Clk16KToVbat)`.
   MAIN fehlte. Der erste Zugriff auf `RTC0->STATUS` in `unlock()` ist damit ein
   konkreter Kandidat für den Busstillstand; auch `lastLoad()` las RTC-Marker
   ohne vorherige Buchungs-/Taktprüfung.
2. Der generierte Clock-Modulpfad stellte vorübergehend VBAT+MAIN her, löschte
   anschließend aber sämtliche `FROCLKE.CLKE`-Bits wieder. Wird dieser Pfad
   ausgeführt, ist der notwendige Registertakt danach erneut unterbrochen.
3. Der **installierte** NXP-SDK-Code von `CLOCK_SetupClk16KClocking()` schreibt
   intern `FROLCKA.LOCK` und `FROLCKB.LOCK`. Der scheinbar harmlose Setup-Aufruf
   enthält somit genau den unerwünschten dauerhaften Lock. Eine bloße Änderung
   seines Domain-Arguments genügt nicht.

SDK-Quelle im Workspace:
`modules/hal/nxp/mcux/mcux-sdk-ng/devices/MCX/MCXN/MCXN947/drivers/fsl_clock.c`,
Funktion `CLOCK_SetupClk16KClocking`; nicht lockende Einzeloperationen in
`drivers/mcx_vbat/fsl_vbat.h`.

Im jetzt geprüften Stand rief `BOARD_BootClockPLL150M()` die XTAL32K-/RTC-
Modulzweige gar nicht auf. Die Gate-Löschung ist daher ein latenter Fehler dieses
Pfads; ihr tatsächliches Ausführen im fehlgeschlagenen historischen Image ist
nicht belegt. Ein Locksatz beweist ebenfalls nicht allein die Ursache des
MEM-AP-/Mailbox-Ausfalls. Die fehlende Taktvoraussetzung passt zum von NXP
reproduzierten Registerhänger. Ein Trace des damaligen ersten Fehlzugriffs fehlt.
Der vom Nutzer berichtete Mailbox-Mass-Erase mit alter Firmware ist die
Wiederherstellungsevidenz, kein Beweis für einen erfolgreichen VBAT-POR.

## Korrektur

- Gemeinsame, C/C++-nutzbare N947-HAL-Vorbereitung:
  `VBAT_EnableFRO16k(VBAT0, true)` und
  `VBAT_UngateFRO16k(VBAT0, kVBAT_EnableClockToVddBat | kVBAT_EnableClockToVddMain)`.
- Readback und Barriere vor RTC-Gate und erstem RTC-Zugriff. Bestehende weitere
  FRO-Ausgänge bleiben erhalten. Keine Clock-/VBAT-Locks, kein Gating.
- Auch alternative generierte CPU0-Clockprofile verwenden nicht mehr den
  implizit lockenden SDK-Helper. Keine Änderung von PLL-, Core- oder LAN-Takten.
- Board-Setup startet XTAL32K erst nach RTC-Statusprobe mit korrektem Zugriffspfad.
  Ein bereits laufender Batterieoszillator wird nicht neu initialisiert.
- OSC32K startet weiterhin asynchron mit vorhandenen Board-Trims. Die vorhandene
  gepaarte Trim-/Control-Sequenz bleibt SDK-nah, weil
  `CLOCK_SetupOsc32KClockingConfig()` unbegrenzt auf OSC_RDY wartet. Die
  Outputfreigabe erfolgt über `VBAT_UngateOsc32k`; kein OSC-Lock.
- RTC-Mux wird erst bei OSC_RDY auf 32,768 kHz gestellt. FRO16K bleibt parallel
  aktiv. Kalender-/IRQ-/Lasttestzugriffe prüfen die Zugriffstaktvoraussetzung;
  bei fehlendem Takt kein RTC-MMIO. Der IRQ versucht keine Taktreparatur.
- Der normale reversible RTC-Kalender-Schreibschutz (`STATUS`) ist von
  batterieretentiven VBAT-/Oszillator-Locks zu unterscheiden und bleibt erhalten.

## Verbindliche Abnahmefolge

1. Nicht lockende FRO-Aktivierung; Enable/Gates und vorhandene FRO-/OSC-Locks
   per Debugger erfassen. Bestehende Locks weder setzen noch zu entsperren versuchen.
2. RTC-STATUS lesen, Debugger erneut verbinden.
3. OSC32K starten, OSC_RDY mit begrenzter Beobachtungsfrist prüfen.
4. RTC-CLK_SEL umschalten, VBAT+MAIN-FRO-Ausgänge weiterhin prüfen.
5. Bewusst Zeit schreiben, zurücklesen und Sekundenfortschritt nachweisen.
6. Mehrere normale MCU-Resets mit erneutem Debugzugriff und Kalenderprüfung.
7. Nutzer schaltet die tatsächliche Hauptversorgung aus/ein; Batterie bleibt
   angeschlossen. Rückspeisung über Debug/USB berücksichtigen. Danach Debug-
   Erreichbarkeit, RTC-Fortschritt und erhaltene Zeit prüfen.

Keine erfolgreiche Abnahme ohne alle sieben Schritte. Ein Firmware-Build oder
Probe-Listing ersetzt weder Registerzugriff noch Powercycle. Bei einem erneuten
Debugausfall zunächst Diagnose sichern; kein automatischer Mass-Erase oder
VBAT-/PFR-Eingriff als Bestandteil dieses Tests.

## Zwischenstand der Prüfung

- Vollständiger N947-Build (Bootloader und beide Kernimages): bestanden.
- RTC-/Zeitzonen-Hosttests: 2/2 bestanden; diese prüfen keine echten Taktregister.
- Bereits vor dem neuen Flash lieferte Debug-Attach einen Wire-ACK-Fehler.
  Bei reduziertem SWD-Takt konnte ein Kern-PC gelesen werden; die gewünschte
  VBAT-Registeraufnahme gelang nicht. Keine verlässliche Lock-Baseline.
- Neues vollständiges Image erfolgreich geflasht. Danach UART-Nachweis:
  beide Kerne ready, fortschreitende Main-Zähler, fatal=0, DHCP gebunden.
- Anschließender GDB-Run/Halt-Test bei 100 kHz scheiterte mit wiederholtem
  `Wire ACK Fault in DAP access`; danach keine verwertbare UART-Diagnose und
  der zuvor vorhandene USB-Port fehlte. RTC-Zeitlesen/-stellen noch nicht geprüft.
- Nutzer hat die Batterie für Recovery entfernt. Ein echter Hauptversorgungs-
  Powercycle ohne Batterie wurde zur weiteren Eingrenzung angefordert.

Die Schritte 1–7 sind damit **nicht abgenommen**. Insbesondere ist eine
kurzzeitig laufende SPS kein Beleg für RTC-Funktion oder Debug-Resetstabilität.

## Nach bestätigtem Powercycle ohne Batterie

Der Nutzer bestätigte vollständiges Aus-/Einschalten. Folgende Register konnten
anschließend über MEM-AP tatsächlich gelesen werden:

| Register | Wert | Befund |
|---|---|---|
| FROCTLA / FROCTLB | `1 / 0` | FRO16K eingeschaltet |
| FROLCKA / FROLCKB | `0 / 1` | FRO-Lock nicht gesetzt |
| FROCLKE | `0x9` | VBAT und MAIN freigegeben |
| OSCCTLA | `0x3381` | OSC32K eingeschaltet |
| OSCLCKA / OSCLCKB | `0 / 1` | OSC-Lock nicht gesetzt |
| STATUSA | `0x4fff1` | OSC_RDY gesetzt |
| OSCCLKE | `0x5` | VBAT und WAKE freigegeben |

RTC-Status und Kalender konnten trotzdem nicht zuverlässig gelesen werden.
Die Debugsitzungen lieferten teils leere Kernregister, teils RAM-/Flashzugriff,
teils Wire-ACK-Fehler. Eine neue Verbindung ohne Attach führte einen Flash-Treiber
im RAM aus; der anschließende Monitor-Softreset meldete fehlende Imageadresse.
Ein expliziter SYSRESETREQ und erneutes Flashen des korrigierten Satzes stellten
keine nachgewiesene UART-Laufdiagnose her. Diese Ergebnisse sind kein Beweis,
dass allein der RTC-Taktpfad den verbleibenden Fehler verursacht.

Zum Vergleich wurde der gesicherte Satz ohne RTC vom 2026-09-17 zurückgespielt.
LinkServer bestätigte das Schreiben, meldete beim abschließenden Reset jedoch
wieder DAP-/Wire-ACK-Fehler. Auch dessen normaler Start ist noch nicht bestätigt.
Ein weiterer manueller Powercycle wurde nun ausdrücklich **mit dieser Referenz**
angefordert. Auf dem Board liegt damit zuletzt der Stand ohne RTC, nicht der
korrigierte RTC-Teststand. Die korrigierten Quellen und Testimages bleiben erhalten.

Zeitstellen, Sekundenlauf, mehrere erfolgreiche Reset-/Debugzyklen und
Batterieretention bleiben offen. Batterie bis zum bestätigten Referenzlauf
weiterhin draußen lassen; keine neue Lock-Konfiguration, kein Mass-Erase.

## Referenz nach erneutem vollständigem Powercycle

Der Nutzer bestätigte den Powercycle ohne Batterie und eine gemessene
RTC-Versorgung von 0,18 V. Diese Messung allein wird nicht als Nachweis der
VBAT-POR-Schwelle gewertet. Danach antwortete die Referenz ohne RTC wieder über
CP2102: beide Kerne ready, fortschreitende Main-Zähler, fatal=0, DHCP
192.168.0.122. Die beiden USB-Service-Schnittstellen wurden wieder enumeriert.
Ein lesender Debug-Attach mit `--no-rtos`, 100 kHz SWD und freigegebenem
GDB-MMIO-Adressfilter konnte Flash sowie RAMX über den NS-Alias lesen.
Dies bestätigt den Referenzzugang, nicht die noch offene RTC-Abnahme.

Nach dem Debug-Attach antwortete die UART erneut, allerdings mit erhöhtem
Bootzähler (1 → 2), Resetflag 0x2 und vorherigem FATAL 9 auf dem Hauptkern.
Auch der Referenzstand ohne RTC wird durch diese Debugsequenz also nicht
unterbrechungsfrei beobachtet. Die Kerne liefen anschließend wieder normal.
Ein erfolgreicher Speicherlesezugriff ist daher noch keine Bestätigung eines
rückwirkungsfreien Debugablaufs; dies ist vor weiteren RTC-Debugtests zu klären.
