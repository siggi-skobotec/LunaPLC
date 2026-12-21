# L260009_V10 / MCXN947: Blink-App und Ausbaupfad

Stand: 14. September 2026. Zielversion neuer Luna-PLC-Arbeiten: **0.1.3**.

Dieser Bericht bewertet den vorliegenden Code und die feste Boardkonfiguration.
Er ist ein Entscheidungsbericht, keine Freigabe einer bereits getesteten Firmware.
Als „gesetzt“ gekennzeichnete Punkte folgen den Vorgaben des Projektverantwortlichen;
Empfehlungen und offene Entscheidungen sind ausdrücklich davon getrennt.

## Nachtrag: anschließend getroffene Entscheidungen

Dieser Nachtrag hat Vorrang vor den ursprünglichen Empfehlungen und offenen
Entscheidungen weiter unten. Er dokumentiert Vorgaben, noch keine Implementierung.

- B1/U1: Bootloader von Anfang an integrieren; zwei Images und eine laufende
  minimale Core1-App von Anfang an vorsehen. Der ursprünglich empfohlene reine
  Core0-Direktstart ist damit nicht mehr das angestrebte Ergebnis.
- B2: Kanonische Inventar-/Apppfade verwenden; die vorläufige Ablage der
  Clockdateien ist keine neue Namenskonvention.
- B3: Hardwaretimerfrequenz über MCU-Konfiguration bekanntgeben. Sie muss ein
  ganzzahliges Vielfaches von 1 kHz sein. Aktuell 10 kHz, später unter anderem
  25 kHz. Zusätzlich einen minimalen HF-Pfad für vorbereitete atomare
  Hardwareaktionen wie GPIO-Schalten und ADC-Trigger schaffen. Keine aufwendige
  Berechnung, Policy, Protokollverarbeitung oder gewöhnliches Logging dort.
  Die bisher ausschließlich auf Ereigniserhaltung eingeschränkte ISR-Regel
  muss dafür ausdrücklich erweitert werden; Laufzeit- und Ressourcenbegrenzung
  bleiben bestehen. Die konkrete HF-API ist noch zu spezifizieren.
- B4/B7: Vorgeschlagene minimale Clockinitialisierung und Apppflichten akzeptiert.
  B5: LED soll über den Luna-Scheduler und Ausgabepfad laufen.
- B6: Debuggerdiagnose/FATAL-Halt für Bring-up akzeptiert; automatischer Reboot
  muss später konfigurierbar aktivierbar sein. Die bestehende zentrale
  FATAL-Recovery-Policy ist dafür Ausgangspunkt.
- Logging: `printk` im System durch den Luna-Loggingpfad ersetzen. Auch bestehende
  stdout-/printk-Hooks und die frühe Diagnose ohne betriebsbereiten Logtransport
  gehören zur Umstellung; kein gewöhnliches Logging im HF-/FATAL-Pfad erzwingen.
- U2: Zunächst gleiche Nutzbudgets für beide Images; jeweils Primary/Secondary
  mit den notwendigen Offset-/Trailerreserven. Layoutänderungen erzeugen eine
  neue Provisionierungsanforderung, sofern kein eigener Migrationsweg besteht:
  Neukompilieren allein ändert einen bereits installierten Bootloader nicht.
- U3/U4: Begrenztes versioniertes Komponentenpaket und gebundene
  Hardware-/Layout-/Imageidentität als Richtung akzeptiert; exaktes Format und
  Vertrauenskonfiguration sind noch zu implementieren.
- U5/U6/U13: Ausschließlich zueinander passende Images starten. Fehlgeschlagene
  Updates führen zum alten Verbund zurück; kein automatischer erneuter
  Updateversuch. Ein weiterer Versuch wird manuell ausgelöst.
- U7: Dauerhafte Annahme erst nach erfolgreicher Rückmeldung beider Images.
  Ein vorgeschalteter unbestätigter Testlauf ist dafür notwendig. Die Frist
  bzw. Abbruchbedingung für einen nie erfolgreichen Testlauf bleibt offen.
- U8/U9: Versions-/Reinstallationsregeln wie vorgeschlagen weiter ausarbeiten;
  bisheriger Recoveryweg ohne Bootloader-USB bleibt Ausgangspunkt.
- Core0 besitzt sämtliche Wartungs- und SPS-Kernaufgaben und überwacht Core1.
  Core1 ist Hilfskern. Hardwarewatchdog und weitere Aufsicht überwachen Core0.
  Daraus folgt für den Ausbau ein Core0-Updatekoordinator; ein Webfrontend auf
  Core1 erhält keine eigenständige Flash-/Bestätigungs-/Resetpolitik.

Noch konkret festzulegen sind insbesondere: Teststart-Abbruchfrist,
HF-Aktionsvertrag einschließlich Überlast-/SAFE-Verhalten und die Bedeutung des
Reboot-Schalters (bestehende MCU-Buildkonfiguration oder spätere Laufzeitoption).
Ethernetprotokolle und Webserverausgestaltung können folgen; Speicherreserven,
gemeinsamer Clockbesitz und die Trennung der Corezuständigkeiten gelten bereits.

## Ergebnis

**Eine LunaOS-Blink-App auf Core0 mit CTIMER0 bei 10 kHz ist realisierbar.**
Core1 kann dabei deaktiviert bleiben. Die hierfür benötigten Zephyr-/NXP-Bausteine
sind im Workspace vorhanden. Es fehlt die Integration als konkretes Luna-Board
und als Anwendung; die beiden Clockdateien allein bilden noch kein Buildziel.

Der wesentliche Runtime-Umbau ist eine Trennung zwischen **100-µs-Hardwareinterrupt**
und **1-ms-Luna-Tick**. Ohne diese Änderung würde der generische Scheduler bei
10 kHz Lunas Uhr zehnmal zu schnell fortschreiben. Eine schnelle Blinkfolge wäre
dann kein belastbarer Funktionsnachweis.

Das A156-Updateverfahren ist eine geeignete Grundlage. Seine Erweiterung auf eine
konfigurierbare Anzahl von Images ist machbar, aber eine separate Integrations-
und Qualifikationsaufgabe. Besonders aufwendig ist die Wiederherstellung eines
konsistenten Firmwareverbunds nach Stromausfall oder fehlgeschlagenem Teststart.
**Dieser Umbau ist keine technische Voraussetzung für den ersten Blinktest.**
Wenn schon dessen erstes Image über den endgültigen Bootloader laufen soll,
müssen Flashlayout, Imageanzahl und Signier-/Startregeln vorher feststehen.

## 1. Feststehender Umfang und geprüfter Istzustand

### Bereits gesetzt

- Die vorhandene Hardware bleibt unverändert. Maßgeblich ist die tatsächliche
  Beschaltung des Unterprojekts Verwaltungs_MCU, nicht dessen überholte Rollenbeschreibung.
- Jetzt: ausschließlich Status-LED auf Core0. Core1 wird nicht gestartet.
- Später: Core1 mit Webserver/Ethernet, Core0 zunächst mit kleiner Testanwendung.
- CTIMER0 soll Luna mit 10.000 Interrupts pro Sekunde versorgen.
- Updates dürfen alle beteiligten Images gemeinsam ersetzen; getrennte Updates
  einzelner Cores werden nicht benötigt.
- Grundlage ist das A156-Verfahren mit MCUboot und Kopieren/Swap. Die diskutierte
  EEPROM-Auswahl zwischen Ausführungsadressen wird nicht weiterverfolgt.
- Protokolle, Paketformate und Mechanismen dürfen sich ändern. Alte Firmware muss
  nicht kompatibel bleiben. Neu gebaute Pakete müssen mit der neu provisionierten
  Firmware-/Bootloadergeneration zuverlässig funktionieren.
- Neue Arbeiten gehören zu Luna-PLC 0.1.3; 0.1.2 ist bereits veröffentlicht.

### Konkrete Befunde vor Beginn der Implementierung

| Bereich | Befund und Bedeutung |
| --- | --- |
| MCU | MCXN947VDFT, BGA184. Separate Zephyr-Ziele für CPU0 und CPU1 sind vorhanden. Dies ist ein Aufbau mit getrennten Firmwareinstanzen, keine automatische SMP-Erweiterung einer Luna-Instanz. |
| Status-LED | D10, Netz STATUS, PIO3_19 / Ball K17, über R35 zur LED, Kathode nach GND: aktiv High. Damit ist ein konkreter Blinkausgang verfügbar. |
| Clockdateien | Vorhanden unter `src/apps/L260009_V10/MCXN947/C0_M33/board/` und `C1_M33/board/`. Eine vollständige neue App und Zephyr-Boardbeschreibung fehlen. |
| Inventar | `luna_board.xml` enthält bereits `N947a`, `C0_M33F` und `C1_M33`. Die Verzeichnisse `MCXN947/C0_M33` passen dazu derzeit nicht. Das Buildtool leitet Apppfade aus den Inventar-IDs ab. |
| Core0-Clock | PLL150M aus 24 MHz, AHB-Teiler 1, Anpassungen für Regler/SRAM/Flash vorhanden. CTIMER0 erhält PLL0 / 1, also 150 MHz Eingangstakt. Das stellt noch keine Interruptperiode ein. |
| OSTIMER | CLK_1M ist ausgewählt und der 1-MHz-Pfad wird explizit freigegeben. Die frühere fehlende Freigabe ist damit im aktuellen Quellstand behoben. |
| USB0 | Aktueller Quellstand: CLK_48M / 1. Ein früher diskutierter 37,5-MHz-Pfad liegt hier nicht mehr vor. PHY, Pins, Controller und USB-Stack sind damit noch nicht qualifiziert. |
| Core1 | Darf vorerst keine gemeinsame Clockinitialisierung ausführen. Seine abgelegte PLL150M-Routine ist kein geprüfter späterer Startpfad; insbesondere MAIN-Clock-Umschaltung und `SystemCoreClock` müssen bei Aktivierung zusammenpassen. |
| Luna-Version | `src/config/luna_version.hpp` steht noch auf 0.1.1. Vor der nächsten Firmwareerstellung auf die beauftragte 0.1.3 bringen und mit Signier-/Paketmetadaten abgleichen. Historische Testberichte behalten ihre alten Versionsstände. |

Die feste Hardware wurde anhand der bereitgestellten KiCad-Daten/Netze betrachtet.
Es wurde keine elektrische Messung am Board vorgenommen. Der passive 32-kHz-Quarz,
seine tatsächliche Bestückung und Lastkapazität sind damit nicht qualifiziert.
Die CAD-Beschriftung „32,567kHz“ ist vor einer RTC-Nutzung gegen die Stückliste zu
prüfen. Das verhindert keinen Blinktest ohne RTC-Abhängigkeit.

## 2. Minimaler, aber realistischer Start

### Boardinitialisierung und Ports

Zephyr unterstützt den N947 über seine SoC- und Boardinitialisierung. Das lokale
FRDM-Board enthält einen `board_early_init_hook` mit NXP-SDK-Clockaufrufen. Das
ConfigTool kann die Werte liefern; eine zusätzliche, unabhängig arbeitende
Initialisierungsschicht ist nicht erforderlich. Die vorhandenen generierten
Dateien müssen passend zum lokalen SDK eingebunden werden. Die verwendete
`osc_32k_config_t`-API existiert dort; ein erfolgreicher Build ist noch nachzuweisen.

Clock-/Pin-/Boardkonfiguration gehört nach den Platzierungsregeln nach
`src/boards/`, der Blinkablauf nach `src/apps/`. Die Vendor-Dateien behalten ihre
BSD-Lizenzhinweise. Versionskennzeichnung neuer Luna-Dateien darf diese nicht
ersetzen. Ein Board-Hook und die generierte Clockroutine dürfen dieselben Quellen
nicht unkoordiniert mehrfach konfigurieren.

Die gesuchten Port-Enables sind nicht vollständig im Clockbaum enthalten:

- PORT3/`portd` bedient die Pin-Konfiguration; der lokale NXP-PORT-Pinctrl-Treiber
  hat dafür einen Clock-Control-Initialisierungspfad.
- GPIO3 besitzt ein eigenes Clockgate. Das FRDM-Board aktiviert dieses mit
  `CLOCK_EnableClock(kCLOCK_Gpio3)`. Dieser Boardanteil ist für das neue Ziel zu übernehmen.
- Devicetree muss GPIO3 aktivieren und D10 korrekt beschreiben; Pinmux und
  Ausgangszustand sind festzulegen. Ein laufender GPIO-Treiber allein beweist
  weder die richtige Pinfunktion noch ein freigegebenes GPIO-Clockgate.

Empfohlen: D10 in Setup zunächst inaktiv konfigurieren, danach alle 500 ms im
regulären Luna-Ausgabepfad umschalten. Das ergibt eine vollständige Blinkperiode
von einer Sekunde. Keine LED-Umschaltung in der 10-kHz-ISR und keine blockierende
Warteschleife: So zeigt die LED tatsächlich den Fortschritt von Luna.

Für die obligatorischen Programme Shutdown, EmergencyStop und MaintainSafe reicht
bei dieser App eine definierte LED-Policy ohne weitere Aktoren. D10 aus ist ein
sinnvoller Default; es werden daraus keine alten Verwaltungsaufgaben rekonstruiert.

### Umfang der Clocks

Die generierte Core0-Routine initialisiert zusätzlich RTC/32-kHz-Zweig, USB-HS-PHY
und zahlreiche derzeit unbenutzte Peripheriepfade. Das ist für D10 unnötig und
vergrößert die Zahl möglicher Startfehler. Die 8-s-Einstellung am 32-kHz-Oszillator
ist insbesondere keine notwendige Voraussetzung für einen Lebensnachweis.

Empfehlung: Für den ersten Luna-Test den gewählten 150-MHz-Hauptpfad, CTIMER0,
notwendige Systemclocks und GPIO freigeben; ungenutzte Initialisierungsschritte
gezielt aus dem ausgeführten Pfad nehmen. Den korrigierten CLK_1M-Pfad beibehalten,
soweit der gewählte System-/OSTIMER-Pfad ihn benötigt. OSTIMER ist ein weiterer
Timer mit wählbarer langsamer Clockquelle, nicht automatisch die Kalender-RTC
und nicht der hier gewählte Luna-Taktgeber.

Ein zusätzlicher Diagnosebuild mit internem FRO wäre hilfreich, falls der externe
24-MHz-/PLL-Pfad beim Erststart ausfällt. Das ist eine Fehlersuchoption, keine
Anforderung an die normale Blink-App. Regler-/Flashkonfiguration und tatsächliche
Bestückung müssen für 150 MHz zusammenpassen; Quellcodeprüfung ersetzt das nicht.

## 3. CTIMER0: 10 kHz ohne Änderung der Luna-Zeitsemantik

Im vorhandenen `cTaskManager.cpp` wählt die periodische Top-Konfiguration nur mit
`LUNA_E31B_PIT_UART` 100 µs, sonst 1.000 µs. Der generische Interruptpfad erhöht
`cLuna::ms()` bei jedem Callback. Ausschließlich der E31B-Pfad enthält bereits
den Teiler durch zehn, zusammen mit PIT-/UART-/Panic-spezifischem Verhalten.

**Das E31B-Makro darf nicht als Abkürzung auf dem N947 aktiviert werden.**
Es bedeutet wesentlich mehr als „10 kHz“ und bindet an fremde Hardware.

Die erforderliche generische Lösung ist klein und klar abgrenzbar:

1. Hardwareinterruptperiode bzw. Interrupts pro Luna-Millisekunde explizit und
   begrenzt konfigurieren. Bestehende 1-kHz-Ziele behalten ihren bisherigen Default.
2. CTIMER0 mit Hardware-Reset am Match als `PERIODIC_RELOAD` betreiben. Im lokalen
   Zephyr-Treiber wird dafür ein Matchkanal mit
   `CONFIG_COUNTER_MCUX_CTIMER_RESERVE_CHANNEL_FOR_SETTOP` reserviert. CTIMER0
   insgesamt exklusiv Luna zuordnen, keine konkurrierende PWM-/Capture-Nutzung.
3. Bei 150 MHz ohne Prescaler entsprechen 100 µs rechnerisch 15.000 Counterticks.
   Den Wert über die tatsächliche Counterfrequenz berechnen, Rückgabewerte prüfen
   und Match-/Reset-Periodik messen. Nicht ungeprüft eine PIT-„minus eins“-Formel übertragen.
4. Jeder zehnte **bediente** Callback erhöht Lunas Millisekunden genau einmal,
   bevor der Scheduler geweckt wird. Zwischenliegende Callbacks wecken kein
   zusätzliches FastRun und führen keine Main-Verarbeitung aus.
5. Unterbrechungen und ISR-Laufzeiten begrenzt erfassen. Keine Logs, Allokationen,
   Protokollparser oder virtuellen MCU-Aufrufe in diesem Interruptpfad ergänzen.

Unverändert bleiben FastRun mit 1 kHz, die 10-ms-Main-Aufteilung 2/4/2/2 und die
FATAL-Regel nach fünf aufeinanderfolgenden verfehlten vollständigen Main-Deadlines.
Die dort genannten 50 Ticks sind **50 logische Millisekunden**, keine 50 der neuen
100-µs-Interrupts. Sonst würde aus der 50-ms-Regel fälschlich eine 5-ms-Regel.

Verpasste Hardwareereignisse werden entsprechend der bestehenden Regeln nicht
nachgespielt oder in `ms()` hineingeschätzt. Insbesondere können Flashoperationen
Interrupts verzögern; ein gesetztes Matchflag zählt nicht beliebig viele verpasste
Perioden. Hardware-Reload verhindert den beim A156 bereits behandelten Fehler
eines überholten absoluten Folgetermins, garantiert aber keine lückenlose Zeitbasis.
Luna-Zeit, Zephyr-Uptime und gemessene Echtzeit sind bei der Qualifikation getrennt
zu betrachten. Ein periodisch zurückgesetzter Counter darf auch nicht unbemerkt
als frei laufende Zeitbasis für Lücken-/Laufzeitmessung verwendet werden.

## 4. Bootloader und generisches Update

### Übernehmbarer A156-Kern

Das vorhandene A156-System verwendet einen getrennten MCUboot-Sysbuild,
`swap using offset`, signierte Images mit Hardware-/Layoutidentität und einen
USB-CDC/SMP-Updater in der Anwendung. Erst nach Shutdown/SAFE werden Sekundärslots
beschrieben. MCUboot übernimmt Prüfung, Swap und Teststart. Upload im Bootloader
ist ausdrücklich nicht Bestandteil des bisherigen Designs; Recovery erfolgt über
MCU-Link. Der A156-Revisionsbericht belegt einen Hardware-Smoke-Test, keine
vollständige N947- oder Mehrkernqualifikation.

Für zwei unabhängig gelinkte Images sind Bootloader plus zwei Primary/Secondary-
Paare sinnvoll, also die ursprünglich genannten **fünf großen Flashbereiche**.
Bei Offset-Swap liegt der Arbeitssektor im jeweiligen Sekundärslot; zusätzlich
sind Trailer und Status zu reservieren. Eine gemeinsame Scratch-Partition ist
für diesen Modus nicht erforderlich. Weitere persistente Daten oder ein später
als notwendig erkanntes Transaktionsjournal können zusätzliche Bereiche benötigen.
Das entspricht auch dem beschriebenen [MCUboot-Offset-Swap](https://docs.mcuboot.com/design.html#swap-using-offset-without-using-scratch).

Das lokale FRDM-N947-Layout darf nicht unverändert benutzt werden: Es reserviert
80 KiB Boot und zwei Bereiche von jeweils 984 KiB; Core1 verwendet dort
`slot1_partition`. In einer gewöhnlichen Ein-Image-Updatekonfiguration ist das
aber der Sekundärslot von Image0. Dual-Core-Beispiel und Dual-Image-Updates sind
damit unterschiedliche Integrationsstände. Die offizielle
[FRDM-MCXN947-Dokumentation](https://docs.zephyrproject.org/latest/boards/nxp/frdm_mcxn947/doc/index.html)
ist eine Referenz für den Board-/Mehrkernstart, keine Abnahme unseres Updatepfads.

Die endgültigen Größen müssen aus realen Builds, Flash-Erasegeometrie, Offset-
Reserve, Trailer, Signaturmetadaten und Wachstum abgeleitet werden. Eine gleichmäßige
Viertelung ist nicht zwingend sinnvoll, weil der spätere Webserver andere
Speicheranforderungen als die Core0-Testapp haben kann. Jetzt erfundene feste
Adressen würden nur eine ungeprüfte zweite Layoutquelle schaffen.

### Anzahl der Images statt Anzahl der Cores

Ein allgemeiner Mechanismus sollte über eine statisch begrenzte Liste von
**Updatekomponenten/Images** arbeiten. Ein Core ist nicht zwingend ein Image:
ein Image kann beispielsweise zusätzlichen Code mitliefern, während andere
Komponenten gar keine CPU starten. Für diesen N947 sind zwei Images der naheliegende
Ausbaupfad, für den A156 eines.

Eine targetseitige Beschreibung liefert je Image seine ID/Rolle, zulässige
Identität, Primary-/Secondary-Zuordnung, Größenlimit und Start-/Bestätigungsregeln.
Flashadressen stammen aus der Boardkonfiguration, niemals ungeprüft aus einem
Upload. Ein gemeinsames Paket enthält alle erforderlichen Komponenten. Anzahl,
Paketgröße und Parserressourcen bleiben begrenzt.

Der lokale MCUboot-Zephyr-Adapter enthält Slotzuordnungen für bis zu acht Images.
Das zeigt, dass der Ansatz nicht auf zwei begrenzt ist; es verspricht weder
beliebig viele Cores noch automatische Unterstützung fremder Startmechanismen.
Bootloader-Imagezahl, MCUmgr-Imagezahl, Devicetree und Hostmanifest müssen konsistent
generiert oder beim Build gegengeprüft werden.

Der größte vorhandene Anpassungsbedarf liegt außerhalb des Swapalgorithmus:

- `cFirmwareUpdate.cpp` des A156 erlaubt explizit nur Image0 und Slot1; Prepare,
  Größenprüfung, Hashprüfung und Aktivierung behandeln genau eine Datei.
- Imageinspektor, Export, CLI, Update-Actor und Weboberfläche erwarten einen
  signierten BIN. Sie benötigen ein gemeinsam spezifiziertes Mehr-Image-Paket.
- Die bestehende App bestätigt beim ersten Processing-Durchlauf ihr eigenes
  Image. Das beweist nicht den erfolgreichen Start anderer Cores.
- Das Full-Buildtool nimmt alle als verwaltet markierten Cores des Prozessors
  auf. Mit dem jetzigen Inventar würde es auch die noch fehlende Core1-App erwarten.

### Die kritische Frage: gemeinsamer Teststart und Rückfall

„Alle Dateien hochladen, dann neu starten“ reicht nicht als Konsistenznachweis.
Eine Unterbrechung kann zwischen zwei Pending-Markierungen, zwischen einzelnen
Swaps oder zwischen zwei Bestätigungen eintreten. Ein Core kann erfolgreich
starten, während der andere hängt. Einzelimage-Swapfestigkeit allein löst diese
Fälle nicht.

Vor der Umsetzung ist festzulegen, ob ausschließlich Images desselben Releases
zusammen laufen dürfen oder ausdrücklich kompatible Mischstände erlaubt sind.
Empfohlen wird für diesen PoC ein gemeinsam gebauter Verbund und eine gemeinsame
Annahmeentscheidung. Die erlaubte Kombination muss im Bootpfad überprüfbar sein,
bevor inkompatible Anwendungen starten. MCUboot-Abhängigkeiten auf Mindestversionen
sind nicht automatisch eine exakte Releasebindung für Reinstallationen, Downgrades
und unterschiedlich weit abgeschlossene Transaktionen.

Zuerst ist zu prüfen, was die konkret verwendete MCUboot-Version bereits sicher
abbildet. Erst eine nachgewiesene Lücke rechtfertigt zusätzliche Hooks oder
persistenten Transaktionsstatus. Ein eigenes Swapverfahren ist hierfür nicht die
Empfehlung. Ebenso wenig darf man zwei getrennte Confirm-Aufrufe ohne Analyse als
atomare Gruppenbestätigung bezeichnen. Stromausfall an jeder persistierenden
Schrittgrenze muss einen nachvollziehbaren Weg zum erlaubten alten oder neuen
Verbund haben; notfalls darf ein unzulässiger Mischstand nur in Recovery enden.

Authentische Image-ID, Hardware-/Layoutklasse und Verbundzugehörigkeit müssen
kryptografisch gebunden sein. Ein ungeschütztes Paketmanifest oder die Dateinamen
reichen dafür nicht. Das Paketformat darf neu sein; der Schlüssel zur Prüfung
darf nicht einfach aus dem zu prüfenden Paket als vertrauenswürdig übernommen werden.

### Core1-Start und Zuständigkeiten

Der lokale N947-SoC-Code setzt bei `CONFIG_SECOND_CORE_MCUX` den CPU1-Zugriffsschutz
und schreibt die Adresse aus `zephyr,code-cpu1-partition` unmittelbar nach CPBOOT.
Ein signiertes Core1-Image enthält jedoch einen Header vor seiner Vektortabelle.
Linkadresse, Headergröße, CPBOOT-Ausrichtung und Übergabe müssen deshalb ausdrücklich
zusammenpassen. Ein Zeiger auf den Anfang eines signierten Slots ist nicht
automatisch der richtige CPU1-Startvektor.

Auch die Startreihenfolge ist zu prüfen: der vorhandene automatische Start erfolgt
bereits in PRE_KERNEL_2. Ein später gewünschter App-Handshake kann diesen Zeitpunkt
nicht rückwirkend absichern. Bootprüfung, gemeinsame Clockinitialisierung,
Speicher-/Security-Freigabe und CPU1-Freigabe brauchen eine eindeutige Reihenfolge.
Core1 darf die gemeinsamen Clocks von Core0 nicht nochmals umstellen.

Der Bootloader bleibt eine eigenständige Firmware. `vLunaMcu` enthält derzeit
Watchdog-/Hardwarediagnose-Methoden, aber keine generische Image- oder Corestart-API.
Eine gemeinsame kleine, LunaOS-unabhängige Hardwarehilfe wäre bei tatsächlicher
Wiederverwendung möglich. Den Bootloader an LunaOS oder dessen Laufzeitobjekte zu
koppeln würde dagegen die Architekturgrenze verletzen.

## 5. Welche Regeln angepasst werden müssen – und welche bleiben

| Vorhandene Regel/Annahme | Bewertung und notwendige Anpassung |
| --- | --- |
| Ein Hardwarecallback entspricht außerhalb E31B einer Millisekunde | Für N947/10 kHz falsch. Öffentlichen Timervertrag und Implementierung um Rohinterruptperiode und logischen Tick ergänzen. |
| `timer_1khz_device`, `lunaplc-1khztimer`, entsprechende Kommentare | Als Bezeichnung einer logischen Luna-Zeitbasis noch erklärbar, als Hardwarefrequenz irreführend. Terminologie/API konsistent festlegen; keine globale Umbenennung ohne Prüfung bestehender Boards. |
| 10-kHz-UART-/PIT-/Panic-Vertrag | Bleibt E31B-spezifisch. Ein neuer allgemeiner Teiler darf diese Funktion nicht unabsichtlich auf N947 übertragen oder E31B verändern. |
| App bestätigt ihr eigenes Image nach eigenem Startkriterium | Für einen gemeinsam aktualisierten Verbund zu eng. Targetdienst koordiniert Annahme aller erforderlichen Komponenten; generischer Luna-Kern bleibt ohne MCUboot-Abhängigkeit. |
| Upload ist ein BIN, nur Image0/Slot1 | Bisheriger A156-Vertrag; für neues Paketformat und eine erlaubte Menge von Sekundärslots erweitern. Schutz aktiver Slots und Bootloader bleibt bestehen. |
| Flashdetails und Bootloader getrennt von LunaOS | Passt weiterhin. Wiederverwendbare Updateprotokolllogik ist möglich, konkrete Flash-/Reset-/Startpolitik bleibt im passenden Target-/Bootbereich. |
| Hardwarebeschreibung im App-Unterordner | Für dauerhaft verwendete Board-/Clockdaten nicht passend. Nach `src/boards/` integrieren und die App darauf aufbauen. |
| Gemeinsame Basiskonfiguration aktiviert UART-Konsole/Printk/Logging | Kein guter impliziter Default für diesen Blinktest. Zielkonfiguration bewusst überschreiben; `conf_zephyr.cmake` setzt `CONF_FILE` auf die gemeinsame Basis, eine beliebige `prj.conf` wird daher nicht automatisch wirksam. |
| Alte Rollenbeschreibung „PLC Manager“ | Keine Grundlage mehr für verpflichtende Dienste. Inventar/Boardinfo entsprechend PoC und tatsächlicher Hardware abgleichen. |
| Versionen in neuen bearbeiteten Luna-Dateien | Neue Firmware konsistent 0.1.3 kennzeichnen. Herstellerdateien und historische Belege nicht pauschal umetikettieren. |
| Begrenzte ISR, genau ein Schreiber von `ms()`, kein Replay, 1-kHz-FastRun, Main-/FATAL-Regeln | Bleiben gültig. Die höhere Interruptfrequenz ändert weder Budgets noch Sicherheitssemantik. |
| Shutdown/SAFE vor Flashschreiben, Wartung weiterführen, kein automatisches Resume | Bleibt gültig. Später auf alle beteiligten Cores und deren Hardwarebesitz ausdehnen. |

## 6. Entscheidungen vor der ersten Blink-App

Die folgenden Punkte sind tatsächlich vor Umsetzung zu schließen. Viele können
mit den angegebenen Defaults umgesetzt werden; sie benötigen keine neue
Grundsatzarchitektur.

| ID | Entscheidung | Empfohlener Default / offene Konsequenz |
| --- | --- | --- |
| B1 | Erster Test direkt oder schon mit MCUboot? | Direkter Debugger-Start von Core0 für den ersten Lebensnachweis; danach eigener Bootloader-Meilenstein. Wenn bereits die Blink-App updatefähig sein soll, zusätzlich U1–U10 vorher schließen. |
| B2 | Kanonische MCU-/Core-IDs | Bestehendes Inventar `N947a/C0_M33F` und `C1_M33` beibehalten und Apppfade daran angleichen. Alternativ IDs bewusst an allen Verbrauchern ändern. Core1 vorerst nicht als zu bauende App voraussetzen. |
| B3 | Luna-Timervertrag | CTIMER0 exklusiv, periodischer Hardware-Reload, 10 kHz, Teiler 10, ein logischer Luna-Tick pro Millisekunde. E31B- und 1-kHz-Defaults erhalten. |
| B4 | Ausgeführte Clockinitialisierung | Core0 besitzt die gemeinsamen Clocks; 150-MHz-Pfad verwenden, unnötige RTC-/USB-/Peripherieinitialisierung für den Ersttest aussetzen. Core1-Init nicht aufrufen. |
| B5 | Lebenszeichen | D10/PIO3_19, aktiv High, initial aus, alle 500 Luna-ms umschalten; Ausgang im regulären Ausgabepfad aktualisieren. Stillstehender Scheduler soll nicht durch einen separaten Blinkthread verdeckt werden. |
| B6 | Diagnose und FATAL/Watchdog beim Erststart | SWD/Debugger als Diagnoseweg. Keine ungeprüften FRDM-UART-Pins übernehmen. Definierter FATAL-Halt; Watchdog für den ersten Debugbuild explizit behandeln, anschließend getrennt qualifizieren. Keine unbemerkte Rebootschleife. |
| B7 | Minimale Luna-Appverträge | Setupfehler deterministisch behandeln, Pflichtprogramme implementieren, keine alten Verwaltungsdienste starten. Festlegen, ob D10 bei Shutdown/FATAL ausgeschaltet wird; das Abschalten im FATAL-Halt muss technisch tatsächlich möglich sein. |

Bei B6 ist eine konkrete Integrationsprüfung nötig: Die Basiskonfiguration und
einzelne Schedulerpfade enthalten `printk`; benötigte Diagnose-/FATAL-Pfade dürfen
nicht an einer fehlenden UART-Console scheitern. Ein generischer N947-MCU-Adapter
ohne ausgefüllte Hardware-ID kann für Blink genügen, nicht für spätere verlässliche
Updateziel-Identifizierung.

## 7. Entscheidungen vor Bootloader und USB-Update

| ID | Offene Entscheidung / kritische Systemfrage | Empfehlung oder erforderlicher Nachweis |
| --- | --- | --- |
| U1 | Ein Image jetzt, zwei später – oder von Anfang an zwei? | Für den frühen PoC ein Image und später bewusste Neu-Provisionierung ist am einfachsten. Zwei konfigurierte Images verlangen einen tragfähigen Umgang mit dem noch inaktiven Core1-Image; leere Pflichtslots nicht als automatisch zulässig annehmen. Ein gültiges ruhendes Zweitimage wäre eine Alternative, ohne Core1 zu starten. |
| U2 | Flashlayout und Wachstumsreserve | Bootgröße und ungleiche Imagebudgets aus Builds ermitteln. Erase-/Writegeometrie, Header, Offset-Arbeitssektor, Trailer, maximale Sektoranzahl und mögliche Datenspeicherung berücksichtigen. Eine kanonische Quelle für alle Builds. |
| U3 | Paketformat und Ressourcenlimit | Versioniertes, begrenztes Manifest plus signierte Komponenten; Format, maximale Imageanzahl, Gesamtgröße, Reihenfolge, Duplikat-/Lückenbehandlung und Zielzuordnung spezifizieren. Bestehendes 2-MiB-Hostlimit neu bewerten. |
| U4 | Identität und Vertrauensmodell | CID/Layoutgeneration, Image-ID, MCU-UID, Paket-/Releasebindung und Schlüsselzuordnung definieren. N947-UID-Unterstützung und Verhalten bei fehlender ID implementieren. Neue Baseline gemeinsam provisionieren. |
| U5 | Zulässige Imagekombinationen | Gemeinsamer Releaseverbund empfohlen. Verbindlich klären, ob kompatible Mischstände jemals starten dürfen. Entscheidung im Bootpfad erzwingen, nicht erst im Webserver. |
| U6 | Transaktion und Stromausfall | Zustandsmodell für Empfang, vollständige Prüfung, Pending, Swap, Teststart, Confirm und Revert entwerfen. Verhalten nach Unterbrechung zwischen zwei Imageaktionen beweisen; erst dann Bedarf zusätzlicher Metadaten/Hooks bestimmen. |
| U7 | Gemeinsame Bestätigung | Koordinator und Erfolgskriterium benennen: Core0-Scheduler läuft, erforderliche Core1-Dienste/Handshake laufen, begrenzte Frist. Umgang mit nur teilweise persistent gewordener Bestätigung und Reset festlegen. |
| U8 | Downgrade, gleiche Version, Neuinstallation | Bestehende Reinstallation darf nicht versehentlich am Versionsvergleich scheitern. Sicherheitszähler, Releasekennung, Mindestversionsabhängigkeiten und Rückfall zusammen entwerfen. |
| U9 | Recovery und Bootloaderwechsel | Bestehenden Weg ohne Bootloader-USB zunächst beibehalten: Defekte App per Debugger reparieren. Ist USB-Recovery auch ohne funktionsfähige App nötig, ist das eine gesonderte Erweiterung. Bootloaderupdate ist kein gewöhnliches Komponentenupdate. |
| U10 | USB-Controller und physischer Zugang | Tatsächlich angeschlossene USB-Instanz, PHY/VBUS, Pins, Versorgung und Hostzugang aus Hardware abgleichen. USB-Clock korrekt allein reicht nicht. Deskriptoren, Labor-VID/PID und Wiedererkennung nach Reset festlegen. |
| U11 | SAFE und Flashzugriffe | N947-Flashstall-/IRQ-Verhalten, Read-while-write, Bankgrenzen und ROM-Treiber qualifizieren. Wer hält welche Wartungsaufgaben am Leben? Ein aktiver zweiter Core darf nicht aus gerade unzugänglichem Flash weiterarbeiten. |
| U12 | Zeitlimits und Watchdog während Update | Flashlaufzeit und Maskierungen messen; unabhängige Zeitquelle für Uploadstillstand und Gesamtaufsicht wählen. Weder pausierende Luna-Zeit noch blockierter Kernel darf eine garantierte Frist vortäuschen. Watchdog-Resetumfang und Fütterungszuständigkeit klären. |
| U13 | Host-/Firmwareprotokoll und Fehlermeldungen | Gemeinsame Status-/Fehlerdefinitionen, Wiederverbindung, Sitzungsbindung, Timeout, Abbruch und Wiederaufnahme festlegen. Default: erneute saubere Übertragung statt stillschweigendem Resume. Erfolg erst nach Prüfung aller aktiven und bestätigten Images melden. |
| U14 | Generische Softwaregrenze | Gemeinsamen begrenzten Transfer-/Manifestvertrag von MCUboot-/Flashadapter trennen. Keine neue Bootpolicy im generischen Luna-Kern; keine dynamische Kernsuche als Voraussetzung für Updates. |
| U15 | Qualifikationsumfang | N=1 und N=2 praktisch testen; N=3 mindestens in Konfiguration/Parser/Zustandsmodellen prüfen. Daraus keine Freigabe einer unbekannten Dreikern-MCU ableiten. |

## 8. Entscheidungen vor Aktivierung von Core1/Ethernet

| ID | Frage | Erforderliche Festlegung |
| --- | --- | --- |
| C1 | Wer besitzt gemeinsame Clocks, Reset und Power? | Core0 initialisiert die gemeinsame Basis. Core1 aktiviert nur eindeutig zugewiesene Funktionen; keine zweite globale Clockroutine. |
| C2 | Wann und wohin startet Core1? | Signierten Header, Vektoradresse, CPBOOT-Ausrichtung, Securityzugriffe und Zeitpunkt der Freigabe anhand der tatsächlich erzeugten Images prüfen. |
| C3 | RAM-/Flashbesitz und IPC | Getrennte Linkerbereiche, geteilte Puffer, Mailbox/Handshake, Speichersichtbarkeit, Interruptbesitz und feste Puffergrenzen festlegen. Keine überlappenden Heaps/Stacks durch unabhängige Defaultlayouts. |
| C4 | Luna auf Core1 oder reine Zephyr-Webapp? | Nicht voraussetzen, dass jeder Core eine Luna-Instanz braucht. Bei zwei Instanzen sind deren Uhren und Scheduler getrennt; ein globaler `ms()`-Schreiber über beide Cores wäre ein neues, bisher nicht definiertes Modell. |
| C5 | Ethernetbesitz | Peripherie-/IRQ-/DMA-Zugriff Core1 zuweisen; PHY-Clock, RMII, MDC/MDIO, Reset und Straps einschließlich vorhandener Schaltplanhinweise prüfen. Core0 muss gegebenenfalls gemeinsame Ressourcen bereitstellen, aber nicht den Ethernetstack besitzen. |
| C6 | Webserver-Speicher und gemeinsame Last | RAM/Flashbudgets mit realem Netzwerkbuild bestimmen. Daten-/Steuergrenze zu Core0 und Einfluss von Flash-/Bus-/DMA-Last messen. Webservererreichbarkeit ist nicht automatisch ein Luna-Echtzeitnachweis. |
| C7 | Ausfall und Updatekoordination | Core1 hängt, IPC bricht ab, Update wird auf einer Seite angefordert: gemeinsames Shutdown-/SAFE-/Resetverhalten bestimmen. Wartungsaufgaben nicht durch frühzeitiges Anhalten ihres Besitzers abschneiden. |

Diese Punkte blockieren die Core0-Blink-App nicht, sofern Core1 tatsächlich im
deaktivierten Zustand bleibt und sein Speicher nicht unbemerkt als frei verfügbar
für den späteren Ausbau versprochen wird.

## 9. Umsetzung in überprüfbaren Schritten

1. **Entscheidungen B1–B7 festhalten.** Neue Luna-Version 0.1.3 als Firmwareversion
   setzen; Inventar, Apppfade und aktiven Buildumfang konsistent machen.
2. **N947-Board integrieren.** CPU0-Ziel, Devicetree, Speicher für den gewählten
   ersten Bootweg, GPIO3/PORT3, D10, CTIMER0, Clock-Hook und Zielkonfiguration
   ergänzen. Vendor-Clocks unter Boardverantwortung einbinden. Core1-Start aus.
3. **Timervertrag verallgemeinern.** 10-kHz-Rohinterrupt mit 1-kHz-Luna-Tick,
   periodischer Reload, Fehlerprüfung und begrenzte Diagnose; öffentliche
   Kommentare und Echtzeitdokumentation synchron ändern.
4. **Luna-Blink-App erstellen.** Minimales Setup, Pflichtprogramme und D10 im
   Ausgabepfad; keine USB-/Ethernet-/Verwaltungsfunktion voraussetzen.
5. **Build und zielgerichtete Regression.** Neues Ziel bauen; Linkermap,
   Devicetree und finale Kconfig prüfen. A156 und E31B nach dem gemeinsamen
   Timerumbau bauen und deren 1-kHz-/PIT-Verhalten testen. Sinnvolle neue Tests:
   10 Callbacks ergeben genau 1 ms und ein Wakeup, 9 noch keines; bestehender
   1-kHz-Modus; kein Replay; richtige Main-/FATAL-Zählbasis.
6. **Hardware-Lebensnachweis nach gesonderter Flashfreigabe.** Versorgung/Reset/SWD
   prüfen, Core0 laden, tatsächlichen Core1-Zustand kontrollieren. IRQ-Frequenz,
   Luna-ms, Blinkperiode und wiederholte Kaltstarts messen. Debug-/Watchdog-
   Verhalten und Fehler bei Setup/fehlender Clock testen. SWD-Steckerbelegung
   prüfen: Der bereitgestellte Anschluss hat ein ISP-Signal; keine ungeprüfte
   Standardadapterbelegung voraussetzen.
7. **Bootbaseline festlegen und bauen.** U1–U10 schließen, MCUboot/Signierung/Layout
   integrieren, zunächst Factory-/Debuggerstart und Einzelimage-Test/Revert
   nachweisen. Bei verändertem Layout Bootloader und passende Apps zusammen
   provisionieren; kein Upgradeversprechen über die alte Baseline hinweg.
8. **Generisches Paket und USB-Adapter umsetzen.** Vorhandenes A156-Protokoll,
   Inspektor, Export, Actor, CLI/Web und Targetadapter gemeinsam auf den neuen
   Vertrag umstellen. A156 weiterhin als N=1-Referenz testen.
9. **Zweites Image und Core1 einführen.** Speicher, Header/Startvektor, Clockbesitz
   und Handshake umsetzen; erst danach Netzwerk-/Webserverfunktion. Gemeinsamen
   Teststart, Bestätigung und Rückfall mit U5–U7 absichern.
10. **Fehlerqualifikation abschließen.** Falsche Klasse/ID/Signatur, zu große und
    fehlende Komponenten, gleiche Version, Downgrade, Abbruch, Stromausfall an
    jeder Transaktionsgrenze und Ausfall eines Cores prüfen. Flashstallzeiten,
    SAFE-Wartung, Watchdog und unveränderte persistente Daten nachweisen.

Aufwandseinordnung: Board plus Blink ist eine überschaubare Portierung; die
10-kHz-Anpassung ist klein, betrifft aber eine zentrale Laufzeitgarantie und
braucht Regression. USB-Portierung und Mehr-Image-Paket sind mittlere Arbeiten.
Die gemeinsame ausfallsichere Aktivierung/Bestätigung einschließlich Core1-Start
ist der risikoreichste Teil. Eine belastbare Stundenangabe wäre vor Layout-,
Bootpfad- und Flashstallprüfung nicht seriös.

## 10. Quellen und Verifikationsgrenzen

Die folgenden Repository-Dateien sind die wesentliche Grundlage:

- [Projektidentität](../../../README.md), [Bootarchitektur](../boot-architecture.md),
  [Echtzeitvertrag](../realtime-execution.md), [Fehlerpolitik](../error-handling.md),
  [Betriebsprogramme](../operating-programs.md),
  [E31B-PIT/UART-Vertrag](e31b-pit-uart.md).
- [A156-USB-Vertrag und Implementierungsstand](../monitor/usb-firmware-update.md),
  [Revision-14-Hardwarebericht](../monitor/l260007-rev14-usb-test.md).
- [TaskManager-Implementierung](../../../src/luna_os/core/cTaskManager.cpp),
  [öffentlicher Timervertrag](../../../src/luna_os/core/cTaskManager.hpp),
  [MCU-Abstraktion](../../../src/luna_os/driver/mcu/vLunaMcu.hpp).
- [Boardinventar](../../../src/apps/L260009_V10/luna_board.xml),
  [Core0-Clocks](../../../src/boards/luna/L260009_V10/mcxn947/core0/clock_config.c),
  [Core1-Clocks](../../../src/boards/luna/L260009_V10/mcxn947/core1/clock_config.c).
- [A156-Updateadapter](../../../src/apps/L260007_V40/MCXA156_0/C0_M33F/cFirmwareUpdate.cpp),
  [A156-Anwendung](../../../src/apps/L260007_V40/MCXA156_0/C0_M33F/app.cpp),
  [Buildtool](../../../scripts/luna/commands/build_firmware.py),
  [Imageinspektor](../../../scripts/luna/firmware_image.py),
  [Versionsdefinition](../../../src/config/luna_version.hpp).

Zusätzlich wurden im lokalen Zephyr-4.4.1-Workspace das FRDM-MCXN947-Board,
`soc/nxp/mcx/mcxn/soc.c`, `drivers/counter/counter_mcux_ctimer.c`, GPIO-/Pinctrl-
Treiber, NXP-SDK-Clock-API und die MCUboot-Slotzuordnung betrachtet. Diese
externen Workspacebestandteile wurden nicht verändert. Aktuelle Online-
Referenzen sind ergänzend verlinkt; maßgeblich für die Umsetzung ist der
tatsächlich im Workspace gebaute Quellstand.

**In dieser Bewertung wurden keine N947-Firmware gebaut, keine Funktionstests
ausgeführt und keine Hardware geflasht.** Es wurden Code, Konfiguration,
Designregeln und bereitgestellte Hardwaredaten geprüft. Angelegt wurde nur
dieser Bericht; die genannten Defaults sind noch keine implementierten Änderungen.
Die Machbarkeit ist damit technisch begründet, eine erfolgreiche Inbetriebnahme
oder ausfallsichere Mehrkernaktualisierung aber noch nicht nachgewiesen.
