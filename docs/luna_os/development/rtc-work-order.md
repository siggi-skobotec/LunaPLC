# Arbeitsauftrag: RTC, Kalenderzeit und Batterieprüfung

Stand: 2026-09-22. Status: **Arbeitsauftrag freigegeben; V1 umgesetzt, Hardwarequalifikation ausstehend.**

Dieser Auftrag hält die Entwurfs- und Planungsphase fest. Für die implementierte
V1 gilt jetzt der [RTC-Vertrag](../rtc.md); der [Umsetzungsnachweis](rtc-implementation.md)
trennt erfolgreiche Tests von ausstehender Hardwarequalifikation. Der Eigentümer
hat Implementierung, Flashen und Debugging über MCU-Link, USB, UART und LAN
ausdrücklich freigegeben. Die unten als Vorschläge/offen bezeichneten technischen
Details wurden für V1 im RTC-Vertrag konkretisiert; Temperatur- und Driftqualifikation
sowie persistente Loghistorie bleiben spätere Produktaufgaben.

## 1. Ziel und bestätigte Anforderungen

Luna-PLC erhält einen zentralen LunaOS-Zeitdienst mit austauschbaren Zeitquellen
und einer separaten, austauschbaren Batterieprüfschnittstelle.

- `cLuna::ms()` bleibt die unveränderte, allein vom bestehenden Systemtimer
  fortgeschriebene monotone Laufzeit für Scheduler, Abläufe und Deadlines.
- Die absolute Uhrzeit ist ein separates, korrigierbares Zeitsystem für HMI,
  Dateisysteme und absolute Zeitangaben; öffentlicher Timestamp: `int64_t`.
- **Verbindliche Präzisierung vom 2026-09-22:** RTC-Datum ist unverbindliche
  Visualisierungs-/Orientierungszeit. Sekundenabweichungen bis etwa 3 s, bei
  Bedarf auch darüber, sind akzeptabel; es gibt keine Zusage einer maximalen
  UTC-Abweichung. Präzise Ereigniszuordnung, Reihenfolge innerhalb eines Boots,
  Laufzeiten und SPS-Deadlines verwenden ausschließlich `cLuna::ms()`.
  RTC-Zeit darf keine zeitkritische oder verbindliche SPS-Entscheidung steuern.
  Logeinträge verwenden Boot-ID/Ereignisfolge und Kernel-ms als maßgebliche
  Zuordnung; ein RTC-Datum ist nur ergänzende, korrigierbare Anzeigeinformation.
- Der Software-RTC-Dienst gehört auf **alle Luna-Geräte**, auch ohne Hardware-RTC.
  Er bleibt bis zur ersten akzeptierten zuverlässigen Zeitquelle **nicht
  initialisiert**. Davor wird kein gültiger Unix-Timestamp ausgegeben.
- Ohne nutzbaren Sekundeninterrupt erfolgt die Fortschreibung aus der Differenz
  von `cLuna::ms()`, mit Erhalt der Millisekundenreste. Kein zusätzlicher Timer
  und kein Kalenderlaufwerk pro Tick; normale zyklische Verarbeitung genügt.
- Eine gültige, bereits initialisierte Hardware-RTC ist eine zuverlässige
  Startquelle, auch ohne Masterkontakt. Aktuell ist dies die autonome
  Startmöglichkeit; manueller PC-Abgleich bleibt zur Erststellung verfügbar.
- Die Monitor-Systemseite zeigt den RTC-Block **nur bei vorhandener Hardware-RTC**:
  Modell, Anbindung/Bus, Unix-Timestamp und **auf der MCU daraus konvertierte**
  Kalenderwerte. Ein reiner Software-RTC erzeugt keinen sichtbaren RTC-Block.
  Bei starker Abweichung zur Uhr des Monitor-PCs erscheint eine Update-Aktion.
  **Entschieden:** Vergleich und manuelles Stellen verwenden immer Monitor-PC-Zeit,
  auch auf Teilnehmergeräten; erst der bewusste Klick übernimmt diese Quelle.
- Eine vorhandene Batterieprüf-HAL wird unabhängig von RTC-Initialisierung auf
  der Monitor-Systemseite angezeigt: Status immer, Spannung nur falls messbar.
- Für den späteren DeSAB-Ausbau liefert die konfigurierte Master-SPS die
  maßgebliche **Kalenderreferenz** bei initialer Verbindung und danach in
  zeitlich verteilten Abständen. Dies verleiht RTC-Zeit keine Verbindlichkeit
  für SPS-Deadlines oder präzise Ereignisprotokollierung.
- Auf N947 dient der RTC mit zusätzlichem 32,768-kHz-Uhrenquarz als Taktgeber
  für die Sekundenfortschreibung. Der RTC-Kalender wird beim Start eingelesen;
  gewöhnliche Zeitabfragen lesen keine RTC-Register.
- Ein ungefähr stündlicher Kalendervergleich dient dem Erkennen verlorener
  RTC-Sekundenereignisse. Er ist keine Messung der Quarzdrift gegenüber UTC.
- Die ursprüngliche Korrekturschwelle lautet **Betrag größer als 3 Sekunden**.
  Korrekturen erfolgen über einen separaten vorzeichenbehafteten Offset und
  werden gesondert protokolliert; eine solche Korrektur erzeugt ein Systemwarning.
- Grobe Quarzabweichungen werden später in einer separaten Qualitätskontrolle
  untersucht. Keine laufende Temperaturkompensation oder NTP-Pflicht in V1.
- Kalenderkonversion in beide Richtungen mit explizitem Zeitzonenindex; keine
  PHP-ähnliche Formatierungssprache erforderlich.
- Eine `ec`-Enumeration der unterstützten Zeitzonen liegt im RTC-C++-Namespace.
  V1 umfasst nach Eigentümerentscheidung **Europa und UTC**; weitere Regionen
  bleiben eine Erweiterung.
- Zeitquelle und Batterietreiber werden im App-Setup gebunden. Erweiterbarkeit
  für MCU-RTC, I²C-RTC und weitere Quellen wie NTP ist vorzusehen.
- Batterieprüfung beim Einschalten und täglich; Lastprüfung etwa alle 14 Tage.
  Ergebnisse: `BAT_NOT_PRESENT`, `BAT_FINE`, `BAT_LOW`, `BAT_FAILING`, `UNKNOWN`.
  Der ursprünglich genannte Bezeichner `BAT_NOT_PRASENT` wird vor Einführung
  einer öffentlichen API auf `BAT_NOT_PRESENT` korrigiert.
- Status und Fehler erscheinen im Luna-Log und werden für das HMI bereitgestellt.
- Vom Eigentümer bestätigte Bestückungsangaben: Batteriehalter **C2979167**,
  Uhrenquarz **C6554955**, handelsübliche **CR2032-Primärzelle, 3 V**, ohne
  Herstellervorgabe. Konservative Prüfwerte sind ausdrücklich gewünscht.
- V1 implementiert **N947 und den vorhandenen Board-Batterietest vollständig**.
  Zusätzlich wird der allgemeine Softwaredienst mit ms-Fortschreibung auf die
  übrigen Luna-Geräte ausgerollt. I²C-RTC und NTP erhalten zunächst vorbereitete
  Schnittstellen, keine konkreten Produktionsimplementierungen. Automatische
  DeSAB-Masterverteilung bleibt ein ausdrücklich späteres Arbeitspaket.

## 2. Verbindlicher Projektkontext

Vor Implementierung aktuelle Fassungen lesen:

- [README](../../../README.md), [AGENTS](../../../AGENTS.md)
- [Echtzeitausführung](../realtime-execution.md), insbesondere ISR und `ms()`
- [Multicore](../multicore.md), [User-Memory](../user-memory.md)
- [Hardwaregrenze](../application-hardware-architecture.md),
  [Registry](../devices/device-registry.md), [Booking](../devices/device-booking.md)
- [Namespace](../namespace/namespace-architecture.md)
- [Diagnostik](../system-diagnostics.md), [Fehlerbehandlung](../error-handling.md)
- [Temporäre Workspace-Daten](temporary-workspace-data.md)

Luna-PLC bezeichnet das Gesamtprojekt, LunaOS den Runtime-Dienst. Eine neue
globale Klasse namens `LunaPLC` ist nicht erforderlich. Vorschlag: `cLunaRtc`
als durch `cLuna` verwalteter Dienst in `nsLunaPLC::nsRTC`.
Der C++-Namespace ist nicht mit dem Laufzeit-Namensbaum zu verwechseln.

Ein Hardwarebesitzer pro Ressource, keine RTC-Neukonfiguration durch Core1.
PLC-Objekte und dauerhafter Prozesszustand folgen User-Memory, auf Multicore
mit gemeinsamem Backing. Fremde Vtables und Zephyr-Zeiger werden nicht zwischen
Firmware-Images ausgeführt. Bestehende Migrationslücken sind sichtbar zu halten;
dieser Auftrag darf sie nicht durch einen privaten Heap-Sonderweg umgehen.

## 3. Geprüfter Ausgangszustand und Implementierungslücken

### 3.1 Zeitkonversion und N947-RTC

Der lokal untersuchte Zephyr-Stand ist 4.4.1. `timeutil_timegm64()` liefert
UTC-Kalender nach 64-Bit-Unix-Sekunden; `gmtime_r()` liefert die Gegenrichtung
über die gewählte C-Bibliothek. Luna verwendet in der Basiskonfiguration
Picolibc. Eingaben und Wertebereiche müssen davor geprüft werden. Die tatsächlich
gelinkte Rückkonversion und `time_t`-Breite sind auf den Zielbuilds zu verifizieren.
Diese Funktionen ersetzen keine regionale Zeitzonendatenbank.

Der N947 besitzt Kalenderregister `YEARMON`, `DAYS`, `HOURMIN`, `SECONDS`, einen
Untersekundenzähler und einen periodischen 1-Hz-Interrupt. Der NXP-Treiber heißt
für diesen Block **IRTC** (`drivers/irtc/fsl_irtc.*`), nicht beliebiges `fsl_rtc`.
Das dokumentierte Treiber-Jahresfenster ist 1984–2239, mit signiertem
8-Bit-Jahresoffset um 2112. Nicht als Jahrhundert- oder BCD-Format interpretieren.

**Konkrete Lücken im lokal geprüften Code:**

1. Zephyrs `drivers/rtc/rtc_nxp_irtc.c` liefert für
   `nxp_irtc_update_set_callback()` derzeit `-ENOTSUP`. `CONFIG_RTC_UPDATE`
   allein aktiviert deshalb keinen nutzbaren Sekundentakt. Der untersuchte
   Zweig enthält außerdem `ARG_UNUSED(calibration)` ohne passenden Parameter;
   Compileprüfung gehört zum ersten Integrationsschritt.
2. Zephyrs Register-Entsperrpfad enthält unbeschränkte `while`-Schleifen und
   wird auch aus dem Alarm-ISR benutzt. Nicht unverändert als Luna-ISR übernehmen.
3. NXP `IRTC_GetDatetime()` wartet unbeschränkt auf `STATUS[INVAL_BIT]` und
   maskiert anschließend Interrupts für Registerlesevorgänge. Die erforderliche
   Registerstabilität muss begrenzt und nach Referenzhandbuch umgesetzt werden.
4. `INVAL_BIT` signalisiert unter anderem den kurzen Kalenderübergang an der
   Sekundengrenze. Es ist **kein alleiniger Nachweis**, dass die Uhr zuvor
   korrekt gestellt wurde oder über einen Batterieverlust hinweg gültig blieb.
5. Vorhandene N947-Clock-Konfiguration enthält 32,768-kHz-/VBAT-Konfiguration,
   aber dies beweist noch keinen qualifizierten RTC-Dienst und keinen korrekt
   erhaltenen Kalender über Warmstart, Bootloader und Firmwareupdate.

**Vorschlag:** zunächst ein schmaler, exklusiver N947-Adapter im Repository,
der die vorhandenen Registerdefinitionen und nachweislich begrenzte SDK-Helfer
nutzt. Kein konkurrierender aktiver Zephyr-RTC-Treiber für denselben Block.
Alternativ ist eine gepflegte Zephyr-Treiberergänzung möglich, aber nur über
den reproduzierbaren Projekt-/Patchmechanismus; keine dauerhaften Änderungen
im externen `../zephyr` oder `../modules` als versteckte Voraussetzung.
Die Einbindung muss Registry-/Booking-Eigentum auch beim nativen HAL-Zugriff
explizit abbilden und die Ausnahme von einer Zephyr-`struct device` dokumentieren.

### 3.2 Schaltplanbefund: Blatt 6 und 7

Geprüft wurden gerenderte Blätter und die aus dem Hauptschaltplan exportierte
Netzliste. Hardware wurde nicht betätigt oder vermessen.

Quellprojekt außerhalb des Software-Repositories:

```text
/srv/data/nextcloud/cloud.cat-luna.de/!_Dev_Hardware/- Projekte/- Luna/Luna_V1R1/Spezialmodule/KWK-CAN-MOD-Plattform/2026-03-06_KWK_CanBUS_Plattform/
```

| Blatt | Quelldatei unter `subcircuit/verwaltungs_mcu/` | SHA-256 zum Prüfzeitpunkt |
|---|---|---|
| 6: Power Managment | `2026-04-13_V1R0_N94_power.kicad_sch` | `591035a1653108ac19eecbfaca2f2aedf5bf7bed22ca2894a35a6b88b57e20e5` |
| 7: Core Setup | `2026-04-13_V1R0_N94_core_setup.kicad_sch` | `5c7341e7575af840efbfe7d0c989aea55ca945e0ac2ad63df5d26b0d22dd7881` |

| Funktion | Bestätigtes Netz / Bauteil | Zuordnung laut Plan |
|---|---|---|
| Messpfad einschalten | `OUT_BAT_MEASURE_high_activ`, `BAT_MESS` | U1 A8; Plan: GPIO0:21; Q6 steuert P-MOS Q1 |
| Belastung einschalten | `OUT_BAT_POWER_high_activ`, `BAT_MESS_LAST` | U1 D7; Plan: GPIO0:31; Q5 schaltet R14 |
| Spannungsmessung | `IN_ADC_BAT_VOLTAGE`, `MESS_VBAT` | U1 B8; **NXP: P0_22 / ADC0_A14**, CAD-Beschriftung abweichend |
| Spannungsteiler | R5 = 100 kΩ, R12 = 100 kΩ | ADC misst ungefähr halbe Batteriespannung |
| Filter | C29 = 100 nF am ADC-Knoten | Nominales Einschwing-τ bei eingeschaltetem Q1: 5 ms |
| Prüflast | R14 = 1,5 kΩ, Q5 = AO3400A | Etwa 2 mA bei 3 V, zusätzlich zum Messpfad |
| Messschalter | Q1 = AO3401A, Q6 = AO3400A | Aktiv high über Q6; im Ruhezustand aus |
| Puffer-Versorgung | D6/D7, R4 = 120 Ω, `V_BAT_MANAGED` | N947 U1 T17 **und Verdin U11 Pin 249** |
| Quarz | Y1, U1 U17/U16 (`XTAL32`/`EXTAL32`) | Bestückung C6554955 laut Eigentümer |

Die Messung liegt auf der Zellenseite, nicht einfach auf dem durch 3V3 gespeisten
`V_BAT_MANAGED`. R4 liegt im Batterie-Versorgungspfad, nicht in Reihe mit R14
als Prüflast. Q1 muss für Messung und Lasttest eingeschaltet sein.
Der hochohmige Test zieht ebenfalls Strom: ungefähr 15 µA im Teiler bei 3 V
plus ungefähr 30 µA über R13 bei eingeschaltetem Q6; daher kein idealer Leerlauf.

Die Netzliste bestätigt die Verbindung der drei Testsignale mit A8/D7/B8.
**ADC-Konflikt aufgelöst (2026-09-22):** Das CAD-Symbol enthält falsche
Port-/ADC-Beschriftungen für B8. Das NXP-Datenblatt MCXNP184M150F70 ordnet
B8 eindeutig **P0_22 / ADC0_A14** zu; P0_28 / ADC0_B20 liegt auf E8.
Die Implementation verwendet das NXP-Pinout; elektrische Boardprüfung bleibt
Teil der Hardwarequalifikation.
Die Blatttitel enthalten zudem ältere E31B/N946-Bezeichnungen; maßgeblich ist
der bestätigte N947 und sein tatsächliches Gehäuse.

BT1 ist im Plan noch `CR2024` beschriftet. C2979167 bezeichnet den Halter
MYOUNG BS-07-A1BJ001. Der Eigentümer legt für diesen Auftrag CR2032 fest;
die abweichende Planbeschriftung ist als Dokumentationsabweichung zu führen.
C6554955 ist bei LCSC als Epson FC-135R 32.7680KA-A3, 32,768 kHz und 12,5 pF
geführt; die Planaufschrift `32,567 kHz` widerspricht dieser Bestückungsangabe.
Die aktuelle Clock-Konfiguration nennt interne XTAL-/EXTAL-Kapazitäten von 6 pF.
Die effektive Last einschließlich beider Pin-Kapazitäten und Leiterbahnparasiten
ist gegen das konkrete Quarzmodell zu prüfen. Die 12,5-pF-Lastangabe darf nicht
einfach als identischer Wert für jeden Pin übernommen werden.
Das ist eine Grundkonfigurationsprüfung; eine laufende Driftregelung ist kein Ziel.

## 4. Vorgeschlagenes Softwaredesign

### 4.1 Zuständigkeiten und Schnittstellen

Alle Namen sind Vorschläge, bis AP0 abgeschlossen ist:

| Baustein in `nsLunaPLC::nsRTC` | Aufgabe |
|---|---|
| `cLunaRtc` | Ein gültiger Kalenderzustand, Quellenbindung, Korrekturen, Prüfplanung, Diagnose |
| `cDateTime` | Wertobjekt für Jahr, Monat, Tag, Stunde, Minute, Sekunde und Konversionsmetadaten |
| `vTimeSource` | Begrenzte/asynchrone Zeitprobe, Quellenfähigkeiten, optionales Stellen und Sekundentakt |
| `vBatteryTest` | Fähigkeiten, Start/Poll/Abbruch eines Tests und konsistenter Ergebnisbericht |
| `ecTimeZone : uint16_t` | Stabile numerische Zeitzonen-IDs; keine pro Build neu durchnummerierte Liste |
| `ecBatteryState : uint8_t` | Die fünf geforderten Batterieergebnisse |

Zeitquelle und Tick-Fähigkeit werden getrennt beschrieben: Eine NTP-Quelle kann
Zeitproben liefern, aber keinen lokalen RTC-IRQ. Ein I²C-Chip kann abhängig von
seiner Verdrahtung nur Kalenderproben oder zusätzlich Sekundenflanken liefern.
Die Konfiguration wählt genau einen Fortschrittsmodus: `rtc_seconds` oder
`system_ms`. Keine gleichzeitige Addition beider Zeitbasen.

Schnittstellen liefern explizit `ok`, `busy`, `unsupported`, `invalid`,
`timeout`, `io_error` beziehungsweise spezialisierte Konversionsfehler.
`0` oder `-1` sind keine universellen ungültigen Timestamps.
Ein Zeitprobenbericht enthält UTC, Gültigkeit, Quellenkennung und Erfassungszeit
in `ms()` zur Frischebewertung. Exakte Flankenzeitstempel, Phasenzuordnung und
ein Unsicherheitsmodell sind für V1 nicht erforderlich.
Callbacks/Buffers besitzen Systemlebensdauer; keine flüchtigen Setup-Referenzen.

`cDateTime` nutzt `uint16_t year` und Bytefelder für die übrigen Kalenderwerte.
Optional: Wochentag (explizit Montag=1 bis Sonntag=7), signierter UTC-Offset
in Sekunden, Sommerzeitmerkmal und Auswahl der ersten/zweiten lokalen Uhrzeit.
Keine BCD-Werte im öffentlichen API, keine lokalen Zeiten in der RTC speichern.

### 4.2 Sekundenfortschreibung, Start und konsistente Veröffentlichung

Die Zeitbasis des Dienstes ist immer der Unix-Timestamp; es gibt keinen
parallel fortgeschriebenen Softwarekalender. Kalenderfelder entstehen nur bei
Konversion für eine Ausgabe oder beim Einlesen einer Hardwarequelle.

Modell für N947, in Sekunden:

```text
unix_now = unix_anchor + (serviced_ticks - anchor_ticks) + correction_seconds
```

Ohne Sekundeninterrupt, nach erfolgreicher Initialisierung:

```text
unix_now = unix_anchor + floor((ms_now - ms_anchor) / 1000) + correction_seconds
```

Der unveränderte Millisekundenanker erhält automatisch den Sekundenrest.
Alternativ ist ein Restakkumulator möglich; keine verlorenen Rest-ms durch
jeweiliges Abrunden einzelner Main-Intervalle. Die Klasse verarbeitet aktuelle
Differenzen in einem normalen Zyklus; keine neue ISR und keine Nachholschleife
je verpasster Millisekunde. Initialisierung und Korrektur laufen über denselben
Owner, bevor ein konsistenter Snapshot publiziert wird.

- `serviced_ticks` ist die Zahl tatsächlich quittierter 1-Hz-Ereignisse,
  nicht die Zahl von Main-Aufrufen. ISR veröffentlicht nur festen Zählerzustand;
  ein 32-Bit-Zähler mit wohldefinierter Differenz und 64-Bit-Erweiterung im Owner
  ist eine mögliche Implementierung. Wrap und maximales Abtastintervall beweisen.
- Keine virtuelle Dispatch-Kette, Kalenderkonversion, Logs oder unbeschränkte
  Unlock-/Statusschleifen im IRQ. Zugriffe auf geschützte IRQ-Register müssen
  laut RM qualifiziert und mit fester Laufzeit implementiert werden.
- Epoch, Tickanker, Korrektur und Qualität werden als zusammengehöriger Snapshot
  veröffentlicht. Leser sehen nie gemischte Generationen. Genau ein Dienst-Owner
  verändert diese Daten; andere Kerne erhalten feste Reports/lokale Fassaden.
- Start liest einen gültigen, zusammengehörigen Kalenderwert, setzt den
  Softwareanker und startet die Sekundenfortschreibung. Keine Synchronisation
  auf eine bestimmte RTC-Flanke und kein Untersekundenabgleich. Ein einmaliger
  Versatz um eine Sekunde beim Start ist akzeptabel. Wiederholtes Doppelzählen
  durch fehlerhafte IRQ-Verarbeitung bleibt ein Implementierungsfehler.
  Hardware-Stabilitätsprüfung bleibt nötig: ein gemischter Kalender am
  Tages-/Monats-/Jahreswechsel kann um Tage oder Jahre statt Sekunden abweichen.
  Kurze begrenzte Prüfung, bei instabiler Probe später erneut versuchen;
  kein Warten auf eine Sekundengrenze und keine aufwendige Phasenrekonstruktion.
- Initialisierung erhält eine vorhandene gültige RTC, auch nach Software-Reset
  und Update. Nicht bei jedem Boot auf Compilezeit oder Werkseinstellung stellen.
- Hardware-DST und automatische lokale Zeitverschiebung bleiben ausgeschaltet.
- Erstmaliges Stellen muss UTC-Kalender und Softwareanker koordiniert ändern.
  Quellen-Writeback-Fehler separat melden; keinen erfolgreichen Gesamtvorgang
  behaupten, wenn nur der RAM-Zustand geändert wurde.

Vorschlag für Initialisierungs-/Qualitätsstatus: `UNINITIALIZED`, `VALID`,
`HOLDOVER`, `FAULT`; Quellenherkunft separat (`hardware_rtc`, `master`,
`manual_monitor`, später `ntp`). `VALID` bedeutet akzeptierte Herkunft,
nicht zugesicherte UTC-Genauigkeit. Vor der ersten akzeptierten Quelle bleibt
`initialized=false`; vorbereitete IRQ-Zähler dürfen laufen, erzeugen aber
keine veröffentlichte Kalenderzeit. Bei Erstübernahme werden Zeitanker und
Tick-/ms-Anker gemeinsam gesetzt; vergangene Bootzeit nicht zusätzlich addieren.
Ein Speicher-/Initialisierungsmarker samt Version und Reset-/Powerloss-Information
ist zu untersuchen; allein plausible Kalenderfelder beweisen keine Gültigkeit.
Bei ungesetzter Zeit funktionieren `ms()` und Luna-Abläufe weiter.

### 4.3 Stündliche Prüfung und Korrekturen

Diese lokale Hardwarekontrolle ist nur bei vorhandener Hardware-RTC sinnvoll.
Ohne Hardwarequelle erfolgt später der Vergleich mit der Master-Kalenderreferenz.
Nach einer Master- oder manuellen PC-Korrektur darf eine ältere lokale RTC den neuen Zeitstand nicht
wieder zurücksetzen: Hardware-Writeback oder ein gesonderter lokaler Vergleichsanker
sind erforderlich (siehe 4.8). Vor Initialisierung kein Vergleich gegen Epoch null.

Prüffälligkeit aus `ms()` ableiten, damit ausgefallene RTC-IRQs die Prüfung
nicht selbst verhindern. Vorschlag: 3.600.000 ms. Nach Verzögerung genau eine
aktuelle Prüfung nachholen, keine Serie alter Stundenprüfungen abarbeiten.

1. Einen gültigen zusammengehörigen RTC-Kalenderwert erfassen.
2. Zeitnah aktuelle Softwarezeit lesen und vergleichen. Keine exakte Zuordnung
   zu derselben Sekundenflanke; eine durch den Lesezeitpunkt entstehende
   Sekundenabweichung ist zulässig. Deutlich veraltete Proben verwerfen.
3. Ungültige/instabile Probe: nicht korrigieren, begrenzt wiederholen und melden.
4. Abweichung einschließlich Vorzeichen diagnostisch erfassen.
5. Bei `abs(delta) > 3 s` gültige Differenz additiv in `correction_seconds`
   übernehmen und Warning samt Korrekturdatensatz veröffentlichen.
6. Fehler beim Logging darf die Zeitkorrektur nicht blockieren; verlorene
   Diagnoseeinträge sind über einen eigenen Zähler sichtbar.

**Präzisierung:** Kleine Abweichungen bis 3 s werden toleriert, nicht nachgeregelt
und nicht als einzeln nachgewiesene verlorene Interrupts ausgegeben. Die bisherige
Korrekturschwelle >3 s bleibt Ausgangswert, keine Genauigkeitsgarantie. Eine
spätere größere Toleranz ist konfigurierbar; ein neuer Wert wurde nicht festgelegt.

RTC-Kalender und IRQ haben denselben Quarz. Differenzen weisen auf verlorene
Ereignisse, doppelte Verarbeitung, unkoordiniertes Stellen oder Messfehler hin,
nicht automatisch auf verlorene Hardware-Interrupts mit exakt bewiesener Anzahl.
Negative Differenzen sind daher ebenfalls relevant und werden nicht unterdrückt.

**Vereinfachter Vorschlag für V1:** kein automatischer Wechsel auf `ms()` bereits
nach 3 s ohne RTC-Ereignis. Der stündliche Vergleich erkennt einen stehenden
Softwarezähler und korrigiert die Anzeige. Das Alter des letzten Ereignisses
kann im Report sichtbar bleiben. Ein automatischer HOLDOVER-Wechsel ist eine
optionale spätere Erweiterung gemäß D3, kein notwendiger Teil dieser Anzeigeuhr.
Damit kann die Anzeige bei komplettem IRQ-Ausfall bis zur Prüfung stehen;
SPS-Zeitabläufe bleiben davon unberührt.

Große Sprünge nicht pauschal bei wenigen Minuten ablehnen: ein ganzer ausgefallener
Stundenabschnitt ist gerade ein gewünschter Reparaturfall. Plausibilitätsgrenzen
aus vergangener Prüfzeit und Quellenzustand ableiten; unerklärliche Zukunfts-
oder Rückwärtssprünge wiederholt prüfen und getrennt diagnostizieren.

Ein Korrekturdatensatz enthält Schema-Version, Boot-ID, Ereignisnummer,
monotones `ms()`, Zeit vorher/nachher, Differenz, Gesamt-Korrektur, Quellen-ID,
Grund und Qualitätsstatus. 64-Bit-Werte nicht in vorhandene 32-Bit-Logparameter
abschneiden. Warning-Code und ausführlicher Datensatz bleiben verknüpft.
Die Kalenderfelder dieses Datensatzes sind nur Orientierungswerte. Es wird kein
exaktes externes Ereignisdatum und keine phasengenaue UTC-Rekonstruktion zugesagt.
Gesamtkorrektur startet nach einem neuen RTC-Bootanker bei null; persistierte
alte Offsets niemals ein zweites Mal auf eine neu gelesene RTC addieren.

### 4.4 Zeitzonenliste und Konversionsregeln

`nsLunaPLC::nsRTC::ecTimeZone` mit expliziten stabilen `uint16_t`-IDs;
`UTC = 0`, reservierter ungültiger Wert, übrige Werte werden in AP0 festgelegt.
Unbekannte IDs schlagen fehl, kein stiller UTC-Fallback. Nicht bloß `CET`,
`EST` oder UTC-Offsets als Regionalzonen verwenden. Regionen mit gegenwärtig
gleichen Offsets können unterschiedliche Regeln haben.

**Beschlossener regionaler Umfang: Europa und UTC.** Vorgeschlagene konkrete
Mitglieder, bevor in AP0 die stabilen Nummern vergeben werden:

| Region | Enum-Mitglieder; IANA-Zuordnung mit `/` statt erstem `_` |
|---|---|
| UTC | `UTC` → `Etc/UTC` |
| West-/Mitteleuropa | `Europe_Berlin`, `Europe_Paris`, `Europe_Rome`, `Europe_Madrid`, `Europe_Lisbon`, `Europe_London`, `Europe_Dublin`, `Europe_Amsterdam`, `Europe_Brussels`, `Europe_Luxembourg`, `Europe_Zurich`, `Europe_Vienna`, `Europe_Prague`, `Europe_Warsaw`, `Europe_Budapest` |
| Nord-/Osteuropa | `Europe_Copenhagen`, `Europe_Oslo`, `Europe_Stockholm`, `Europe_Helsinki`, `Europe_Tallinn`, `Europe_Riga`, `Europe_Vilnius`, `Europe_Kyiv`, `Europe_Bucharest`, `Europe_Sofia`, `Europe_Athens`, `Europe_Belgrade`, `Europe_Istanbul`, `Europe_Minsk`, `Europe_Moscow` |
| Europäische Atlantikregionen | `Atlantic_Reykjavik`, `Atlantic_Canary`, `Atlantic_Azores` |

Es gibt keine verbindliche Definition von „alle industrieüblichen Zeitzonen“.
Die Liste ist ein Vorschlag innerhalb Europas, keine weltweite Vollständigkeitszusage.
Nichteuropäische Gebiete europäischer Staaten sind nicht automatisch eingeschlossen.
Eine zentrale Manifestdatei sollte IDs, Enum-Namen, IANA-Namen und HMI-Bezeichnungen
enthalten. Generator erzeugt Enum/Tabellen daraus, keine konkurrierenden Listen.
IDs bleiben bei Firmwareupdates erhalten, entfernte Werte werden nicht neu belegt.

**Empfehlung zur Regelbasis:** versionierte IANA-Auswahl offline in Flash,
als generierte Transitionstabellen mit definiertem Gültigkeitsfenster, beispielsweise
2000–2099. Keine Laufzeitdownloads, Dateisystempflicht, Heap-Parser oder globale
`TZ`-Umschaltung pro Konversion. Tabellen sind hier fachlich angemessen:
politische Regeln sind Daten, keine reine Kalenderformel.
Die konkreten Regeln sind Vorhersagen gemäß ausgeliefertem Datenstand und können
sich politisch ändern; Firmware-/Datenupdate korrigiert sie. Außerhalb des
Regelfensters explizit `out_of_range`, keine erfundene Regelverlängerung.
Speicherbedarf messen; gemeinsame identische Tabellen dürfen intern geteilt werden.

UTC → lokal ist eindeutig. Lokal → UTC liefert `ok`, `invalid_date`,
`invalid_zone`, `nonexistent_local_time`, `ambiguous_local_time` oder `out_of_range`.
Bei doppelter Zeit muss der Aufrufer `earlier` oder `later` wählen können;
Standard ist Ablehnung. Vor-/Rücksprünge nicht auf 60 Minuten fest verdrahten.
POSIX-Sekunden ohne separat darstellbare Schaltsekunde, keine Hardware-DST.
Vorschlag: UTC-Konversion 1970–9999, regionale Regeln 2000–2099 und N947-Hardware
1984–2239 als getrennte Grenzen. Der endgültige Umfang ist D6.

### 4.5 Batterieprüfvertrag und konkrete Board-Sequenz

`vBatteryTest` meldet Fähigkeiten wie Spannungsmessung, belastete Messung,
integrierte Unterspannungsflag-Prüfung und echte Anwesenheitserkennung.
Ein integriertes RTC-Low-Battery-Flag darf nicht als bestandener Lasttest gelten.

Bericht: Gesamtstatus, Einzelstatus je Test, Messzeitpunkte, Frische, Fehlergrund,
gültige Messfelder, Spannung vor/unter/nach Last, nominaler Lastwert und Testversion.
`UNKNOWN` umfasst nicht durchgeführt, veraltet oder technisch nicht auswertbar;
der Grund unterscheidet diese Fälle. Ein technischer Fehler ist kein Beweis
für eine schlechte oder fehlende Batterie.

Board-Prüfung als begrenzte Zustandsmaschine:

1. Setup: GPIO-Ausgangslatches zuerst low, dann Ausgänge aktivieren; beide
   Schalter im Ruhe-, Reset- und Abbruchzustand aus. Ressourcen exklusiv buchen.
2. Nur bei vorhandener stabiler Hauptversorgung testen. D6 übernimmt dann die
   gemeinsame Puffer-Versorgung. Kein absichtlicher VDD-/VBAT-Ausfall im Feldtest.
3. Last aus lassen, Messpfad einschalten. Nach konfigurierbarer Einschwingzeit
   ADC-Stichproben mit begrenzter Anzahl erfassen und in mV umrechnen.
4. Anwesenheit/Spannung bewerten. Bei ungültiger oder sehr niedriger Spannung
   keinen zusätzlichen Lasttest starten.
5. Wenn Lasttest fällig: Q5 einschalten, definierten Lastpuls abwarten, unter
   Last messen; Q5 unbedingt zuerst ausschalten, auch auf jedem Fehlerpfad.
6. Optional nach Erholung erneut messen. Q1/Messpfad abschalten, Bericht publizieren.

Rechenmodell: `U_bat ≈ 2 × U_adc`, `I_load ≈ U_loaded / 1500 Ω`.
Eine Abschätzung `R ≈ (U_unloaded - U_loaded) / I_load` ist höchstens ein
indikatives Batterie-/Kontakt-/Schalter-Ergebnis; keine präzise Innenwiderstands-
messung. Primär Spannungseinbruch und minimale Lastspannung bewerten.
Der vorgeschaltete Filter verlangt Einschwingzeit; eine sehr frühe ADC-Messung
würde einen Spannungseinbruch verschleiern. ADC-Referenz, Samplingzeit,
Teiler-/Referenztoleranzen und MOSFET-Verhalten einbeziehen.

**Konservative Ausgangskonfiguration für generische CR2032:** 50 ms Einschwingen,
100 ms Lastpuls, mehrere feste ADC-Samples, maximal 200 ms Lastzeit.
Die elektrische Berechnung ergibt nominal 5 ms Filter-τ; reale Erholung und
Zellenverhalten müssen gemessen werden. Die Lastabschaltung darf nicht allein
von einem späteren Main-Aufruf abhängen. Einen begrenzten unabhängigen
Abschaltmechanismus beziehungsweise nachgewiesenen Worst Case bis Reset
entwerfen; normale Echtzeit-/FATAL-Verträge nicht für den Test aufweichen.

Anwesenheit ist elektrisch nicht eindeutig: eine vollständig leere Zelle kann
wie eine fehlende aussehen; Leckstrom bei fehlender Zelle kann umgekehrt eine
kleine scheinbare Spannung erzeugen. Vorschlag für diese Hardware:
`BAT_NOT_PRESENT` bedeutet „keine nutzbare Zellenspannung erkannt“, mit Grund
`absent_or_depleted`. Das HMI muss „fehlt oder vollständig entladen“ anzeigen.
Eine buchstäbliche mechanische Erkennung erfordert zusätzliche Hardware.

Statusaggregation: schlechte Lastbewertung bleibt erhalten, bis ein neuer
vergleichbarer Lasttest sie entkräftet. Ein täglicher Leerlauftest setzt
`BAT_FAILING` nicht auf `BAT_FINE`. Spannungsgrenzen und Hysterese sind
batteriespezifische Board-Konfiguration, keine globalen Luna-Konstanten.
Ergebnisse altern; Teilprüfung/fehlende Fähigkeit wird sichtbar, statt eine
ungetestete Belastbarkeit vorzutäuschen. Batteriezustand und Uhrzeitgültigkeit
bleiben getrennt.

#### Konservatives CR2032-Profil für die erste Implementierung

Eigentümerentscheidung: normale im Handel erhältliche CR2032, keine bestimmte
Marke. Damit wird eine nicht wiederaufladbare 3-V-Lithium-Mangandioxid-Zelle
angenommen. Keine Restkapazität in Prozent oder Restlaufzeit aus Spannung ableiten.
Das Profil setzt bewusst früh an und darf eine noch nutzbare Zelle bereits
zum Austausch empfehlen. Es verspricht keine bestimmte Restlebensdauer.

| Bewertung / Parameter | Ausgangswert | Interpretation |
|---|---|---|
| Keine nutzbare Zellenspannung | stabil gemessen <0,5 V | `BAT_NOT_PRESENT` mit `absent_or_depleted`, sofern D5 angenommen |
| Niedrige Spannung ohne zusätzliche Last | 0,5 V ≤ U0 <2,9 V | `BAT_LOW`; frühe Austauschmeldung |
| Keine weitere Belastung | U0 <2,7 V | Lasttest überspringen; `BAT_LOW` bzw. fehlend, nicht allein deshalb Lastfehler erfinden |
| Lasttest fehlgeschlagen | UL <2,7 V **oder** U0−UL >0,20 V | `BAT_FAILING`, nach technisch gültiger Lastmessung |
| Gesund bezüglich durchgeführter Tests | U0 ≥2,9 V und gültiger Lasttest ohne obige Fehler | `BAT_FINE`; Frische/Abdeckung weiterhin separat anzeigen |
| Erholung aus `BAT_LOW` | U0 ≥3,0 V | 100-mV-Hysterese; keine Aufhebung eines alten Lastfehlers |
| Erholung aus `BAT_FAILING` | neuer Lasttest: UL ≥2,8 V und Einbruch ≤0,15 V | alte Lastfehlermeldung aufheben; danach LOW/FINE aus Gesamtbewertung |
| Offensichtlich unpassende Messung | U0 >3,5 V oder ADC außerhalb plausibler Grenzen | `UNKNOWN`/Mess- oder Bestückungsfehler, kein „besonders gut“ |

Grenzwerte beziehen sich auf rückgerechnete Zellenspannung, nicht auf die halbe
ADC-Spannung. Einbruch größer als 0,20 V entspricht bei etwa 2 mA grob 100 Ω
im wirksamen Zellen-/Kontaktpfad; dies ist eine Designwahl, keine Herstellergrenze.
Bei fehlender gültiger Lastmessung bleibt deren Teilstatus `UNKNOWN`; die erste
Spannungsprüfung allein erteilt noch keine vollständige `BAT_FINE`-Freigabe.
Hysterese wird mit klarer Zustandspriorität implementiert: fehlend, bestätigter
Lastfehler, LOW, vollständig geprüft FINE, sonst UNKNOWN; technische Messfehler
erhalten letzte Ergebnisse als veraltet und überschreiben sie nicht als Messung.

Diese Schwellen sind **vorgeschlagene konservative Projektwerte**, keine von
allen CR2032-Herstellern garantierten Zustandsgrenzen. Herstellerbeispiele
beschreiben 3 V Nennspannung und Spannungsverhalten abhängig von Last und
Temperatur. Das Energizer-Datenblatt zeigt sogar 2-s-Pulse mit höherem Strom;
unser etwa 2-mA-/100-ms-Puls ist deutlich kürzer und schwächer, ersetzt aber
nicht die Qualifikation generischer Zellen und der realen Schaltung.
Siehe [Energizer CR2032](https://data.energizer.com/pdfs/cr2032.pdf) und
[Panasonic CR-2032](https://industry.panasonic.eu/pd-33053/batteries/primary-batteries/lithium-batteries/coin-type-lithium-batteries-cr-series/cr-2032).

Für die erste Grenzwertbewertung 0–40 °C am Halter vorschlagen. Das ist kein
behaupteter maximaler Betriebsbereich der Zelle oder des Boards. Ein weiterer
Temperaturbereich erfordert gesonderte Grenzwertprüfung; ein vorhandener
Board-Temperatursensor ist nicht automatisch die genaue Zelltemperatur.
Schwellennähe, ADC-Fehler und Filter-/Widerstandstoleranzen durch feste mehrere
Samples und kontrollierten Bestätigungstest berücksichtigen. Bestätigung
eines Lastfehlers frühestens nach Erholung, maximal ein Zusatzpuls je Testlauf;
Lasttests nicht als schnelle Dauerschleife wiederholen.

### 4.6 Intervalle, Neustarts, Persistenz und HMI

- Präsenz-/Spannungsprüfung: nach stabiler Startversorgung, danach 86.400.000 ms.
- Lastprüfung: nach 14 Tagen; Intervalle innerhalb eines Boots über `ms()`.
- Über Neustarts: letzter erfolgreicher Lasttest plus Schema/Integrität
  persistent speichern. Ein unbekannter oder unplausibel zukünftiger Termin
  darf den Test nicht auf unbestimmte Zeit verschieben.
- Vorschlag: bei fehlendem Termin ein Lasttest nach stabilisiertem Start;
  nur dessen Ergebnis persistent schreiben. Speicherfehler melden und
  Bootschleifen-/Testwiederholungen als gesonderten Fall qualifizieren.
- Speicherplatz im vorhandenen EEPROM/Storage nur nach Bestandsaufnahme buchen;
  U27/andere vorhandene Speicher sind keine frei verfügbare Annahme.
  Stromausfallfeste kleine Datensätze, keine Flash-Schreiboperation je Sekunde.
- Log-Speicherziel und Aufbewahrung sind D9. Persistenzfehler stoppen weder
  Zeitfortschreibung noch die zentrale FATAL-Reaktion.
- HMI-Report: UTC-Zeit, lokal konvertierte Werte, Zone/Regelversion, Zeitqualität,
  letzte Kontrolle, Gesamtkorrektur, letztes Korrekturereignis, Batterieergebnisse,
  Messwerte, Testalter und technische Fehler. Kein Formatierungszwang im Kern.
- Zustandswechsel, Korrekturen, Testergebnisse und Wiederherstellung loggen;
  identische wiederholte Kommunikationsfehler begrenzen/aggregieren.
- Der Dienst entscheidet keine maschinenspezifische Abschaltung bei leerer
  Batterie. Diese Policy bleibt bei der App und zentraler Fehlerbehandlung.

### 4.7 Generische Monitor-Erweiterung: RTC und Batterie

**Designentscheidung:** Integration auf der Systemseite, kein projektspezifischer
RTC-Tab. Sichtbarkeit setzt eine vom Target ausgewiesene, tatsächlich vorhandene
und konfigurierte Hardware-RTC voraus. Software-RTC ohne Hardware bleibt im
Hintergrund; weder Zeitblock noch PC-Updateknopf erscheinen dafür auf der
Systemseite. Alte Firmware ohne Hardware-Capability erhält keinen erfundenen Block.
Eine vorhandene Hardware-RTC bleibt auch vor Initialisierung oder bei einem
Treiberfehler sichtbar, mit „Nicht initialisiert“ bzw. dem Fehlerstatus.
„Vorhanden“ darf nicht mit „aktuell erfolgreich lesbar“ verwechselt werden.
Die Batterieanzeige wird unabhängig davon durch ihre eigene Test-HAL eingeblendet.

Ein versionierter MCU-Snapshot enthält mindestens:

| Feldgruppe | Inhalt |
|---|---|
| Fähigkeiten | Software-RTC, Hardware-RTC, Sekundentakt, Stellen, Batterieprüfung, Spannungsmessung |
| Hardwareidentität | RTC-Modell/Hersteller, Anbindungsart, physische Instanz; optional Buskennung und Geräteadresse |
| Identität/Frische | Target-Session/Generation, Snapshotfolge, Erfassungs-ms |
| Zeitstatus | initialisiert, Qualität, Quellenart, Referenz verfügbar/Alter |
| Kalenderzeit | `int64_t unix_seconds`, dazu MCU-konvertierte Jahr/Monat/Tag/Stunde/Minute/Sekunde |
| Darstellung | Zeitzonen-Enum und angewendeter Offset; vorzugsweise UTC und konfigurierte Lokalzeit |
| Diagnose | Gesamtkorrektur, letzte Synchronisation, Tickquelle; Konversionsfehler separat |
| Batterie | normierter Status, Testart/-alter, optional Leerlauf-/Lastspannung in mV, technischer Fehlergrund |

Hardwaremetadaten stammen aus dem gebundenen HAL-Objekt/der Boardkonfiguration,
nicht aus Browserannahmen. Modell als begrenzter Text oder stabile Modellkennung
mit begrenzter Anzeigezeichenfolge; fehlende Angaben ausdrücklich unbekannt.
Anbindungsart beispielsweise `internal`, `i2c`, `spi`; Businstanz/Adresse nur
bei entsprechender Verbindung übermitteln. Für N947 anzeigen:
**„NXP MCXN947 – integrierte RTC (RTC0)“**, Anbindung **„MCU-intern“**.
Keinen erfundenen I²C-Bus für den internen Block angeben. Bei späteren externen
Chips reales Modell und konfigurierte Businstanz, wenn verfügbar auch Adresse,
anzeigen. Die Bezeichnung des Softwaretreibers allein ersetzt kein Hardwaremodell.
Bei Target-/Sessionwechsel Metadaten ebenso wie Messwerte verwerfen.

Timestamp genau einmal aus dem Dienst lesen und daraus auf der MCU die
Kalenderfelder bilden. Beide Werte stammen aus demselben Snapshot. Der Monitor
zeigt genau diese Werte; `Date(timestamp)` im Browser darf diese Anzeige nicht
ersetzen. Ein Konversionsfehler lässt den Roh-Timestamp sichtbar und kennzeichnet
nur die Kalenderausgabe als fehlerhaft. Damit wird der Konverter prüfbar; eine
fehlende unabhängige Referenz erlaubt allerdings keine automatische Behauptung,
dass ein angezeigtes Kalenderdatum korrekt sei.

Die MCU berechnet Kalenderwerte nur für die begrenzte Reportkadenz, z.B. 1 Hz,
nicht im Systemtimer-ISR oder je Browser-GET. Python-Bridge und Browser verwenden
den bestehenden Cache; weitere Clients erhöhen die UART-Abfragerate nicht.
Stale/Disconnect zeigt letzten Stand ausdrücklich als veraltet; im Browser
nicht heimlich weiterzählen und dies als MCU-Ausgabe darstellen.
`int64_t` auf Wire explizit serialisieren; für JSON einen Dezimalstring oder
nachgewiesen sicheren Wertebereich verwenden, keine stillen JS-Rundungsverluste.

**Update-Aktion:** „Zeit von <Referenz> übernehmen“, Quelle und Differenz sichtbar.
Vergleich nur bei frischem Target und frischer, akzeptierter Referenz. Vorschlag
für die reine UI-Schwelle: >10 s; getrennt von >3 s für lokale IRQ-Kontrolle.
Keine große Abweichung aus verschiedenen Zeitzonen ableiten, UTC-Sekunden vergleichen.
PC-Referenz und MCU-Snapshot zeitnah vergleichen; das Alter des zwischengespeicherten
Reports berücksichtigen oder bei zu altem Report die Bewertung aussetzen.
Keine Präzisionsmessung der Übertragungszeit erforderlich. Optional kann die
Bridge die MCU-Kalenderfelder zusätzlich gegen eine unabhängige Konversion
prüfen und Abweichungen als Konversionsfehler melden; Anzeige bleibt MCU-original.
Ein Konversionsfehler allein ist kein Anlass, die korrekte Epoche neu zu stellen.
Bei fehlender Referenz „Referenz nicht verfügbar“, kein aktiver Blind-Updateknopf.
Bei `UNINITIALIZED` statt Differenz eine Aktion „Zeit initialisieren“ anbieten,
sofern eine zugelassene Referenz verfügbar ist.

**D13 entschieden:** Vergleich und Update verwenden immer die Uhr des
Monitor-PCs, auf Master, Standalone und Teilnehmern gleichermaßen. Die bloße
Monitorverbindung stellt keine Uhr automatisch. Der bewusste Klick akzeptiert
PC-Zeit als manuelle Quelle und kann auch einen uninitialisierten RTC starten.
PC-Zeit ist dadurch nicht automatisch nachgewiesen exakt. Bei Teilnehmern darf
die nächste gültige Masterprobe wieder korrigieren; keine dauerhaft gesperrte
Masterversorgung durch einen Monitor-Klick. Quelle und letzte Änderung anzeigen.
Beim Klick neuen PC-Referenzwert erfassen; nicht den alten UI-Snapshot senden.
Bei späterem Remote-Browserzugriff die Bedeutung „Monitor-PC“ eindeutig halten:
Vorschlag ist die Uhr des Rechners mit der Python-Monitor-Bridge; bei lokalem
Browser ist dies derselbe Rechner. Das Frontend soll die Serverreferenz nutzen,
statt unbemerkt die Uhr eines anderen Browsergeräts als Bridge-PC auszugeben.

Befehl über normalen Monitor-Service und feste Mailbox in den RTC-Owner leiten:
Capability/Session, Quelle, Schema, Wertebereich und Befehlskennung prüfen.
Antwort meldet `applied`, `rejected`, `pending` oder Fehler, erst danach UI-Erfolg.
Doppelte Befehle dürfen keine additive Korrektur erneut anwenden; Zielzeit als
Zustandsauftrag mit Duplikaterkennung benutzen. Quellenalter/Session bei
verzögerten Befehlen erneut prüfen. Kein direkter Registerzugriff aus dem Monitor.
Eine geplante Hardware-Rückschreibung bekommt einen eigenen Erfolgsstatus.

**Batterieanzeige unabhängig:** nur bei vorhandener Test-HAL einblenden, auch
wenn Zeit uninitialisiert ist. Status-/Testalter basiert daher auf Kernel-ms.
Vorgeschlagene öffentliche Namen: `UNKNOWN`, `NOT_PRESENT`, `GOOD`, `LOW`,
`PREFAIL`; Anzeige „Unbekannt“, „Fehlt/leer“, „Gut“, „Schwach“, „Austausch empfohlen“.
Vorherige Entwurfsnamen abbilden: `BAT_FINE`→`GOOD`, `BAT_LOW`→`LOW`,
`BAT_FAILING`→`PREFAIL`; es existiert noch keine kompatibilitätskritische RTC-API.
Ein zusätzlicher `FAILED`-Zustand ist nur sinnvoll, wenn ein Treiber einen
vollständigen Batterieausfall von Vorwarnung/fehlender Zelle unterscheiden kann.
ADC-/Busfehler separat als Testfehler behandeln, nicht als `FAILED` der Batterie.
Spannung nur mit Gültigkeitsflag anzeigen; „nicht messbar“ ist nicht 0 V.
Keine Spannung aus einem bloßen Low-Battery-Bit erfinden.

**Integration und Kompatibilität:** neue Fähigkeiten und Reports in der generischen
Monitor-Schicht; vorhandene Core-Layouts nicht still erweitern. Sub-IDs und
Capability-Bits erst nach Bestandsaufnahme vergeben, neue Payloads versionieren.
Unbekannte Projekte mit kompatiblem generischem RTC-Service unterstützen;
kein Zwang zum L260009-Projektadapter. Alte Firmware bekommt keine neuen
Requests/Befehle; alte Bridge ignoriert unbekannte optionale Fähigkeiten.

Relevante Umsetzungspfade: `src/luna_os/monitor/cLunaMonitorServices.*`,
`scripts/luna/` (bestehende Bridge-/API-Module), `scripts/luna/web/monitor.html`
und zugehörige Systemseiten-Skripte; Tests in `tests/scripts/test_monitor_*.py`.
Verbindliche Vorgaben: [Monitor-Systemseite](../monitor/generic-system-page.md),
[Monitor-Services](../monitor/service-architecture.md). Diese Dokumente erst bei
konkreter Protokollfestlegung/Implementierung um die neuen gültigen Layouts erweitern.

### 4.8 Späterer DeSAB-Zeitdienst und Quellenhierarchie

**Bestätigtes Ziel, noch nicht implementiert:** eine konfigurierte Master-SPS
liefert nach initialer Verbindung eine Zeitprobe und später verteilt weitere
Proben. Sie ist maßgebliche Kalenderreferenz; `ms()` der Teilnehmer bleibt lokal
und unverändert. Genau eine Zeitautorität pro MCU konfigurieren. Bei mehreren
DeSAB-Domänen nicht implizit deren Master-Zeiten vermischen oder weiterleiten.
Keine Masterwahl oder dynamische Migration durch den Zeitdienst.

„Bei DeSAB-Initialisierung“ bedeutet: Servicebindung erfolgt im Setup, die
Zeitübertragung erst, wenn Kommunikation ONLINE und die konfigurierte
Master-Verbindung verwendbar ist. Auf Zeit warten blockiert weder Setup
unbegrenzt noch den lokalen SPS-Betrieb. Bis zur Quelle bleibt die Anzeige
nicht initialisiert. Der Master muss selbst zunächst eine akzeptierte Zeit
haben; ein uninitialisierter Master verteilt ausdrücklich keinen Epoch-Nullwert.

**D14 entschieden: Gültige initialisierte Hardware-RTC ist zuverlässige Startquelle.**

- Master/Standalone: erhaltener und als gültig gekennzeichneter Hardware-RTC
  oder bewusst akzeptierte Monitorzeit; später konfigurierte NTP-Quelle.
- Teilnehmer: Eine vorhandene, gültige und initialisierte Hardware-RTC darf den
  Software-RTC sofort initialisieren; nicht auf einen Master warten. Spätere
  Master-Zeit hat Vorrang. Ein bloß plausibles Resetdatum genügt nicht.
- Im aktuellen Stand ohne Masterhandling arbeiten Hardware-RTC-Geräte somit
  autonom. Ohne gültige Hardwarezeit bleibt der Softwaredienst uninitialisiert,
  bis eine andere akzeptierte Quelle verfügbar ist. PC-Erststellung bleibt
  für Geräte mit Hardware-RTC über den Monitor möglich.
- Ein laufender Tick oder `ms()` liefert Fortschritt, aber keine initiale Epoche
  und ist deshalb allein keine „zuverlässige Quelle“ für das Datum.
- Nach Quellenverlust weiterzählen und Herkunft/Alter anzeigen (`HOLDOVER`),
  nicht auf `UNINITIALIZED` zurücksetzen. Kaltstart ohne erhaltene Epoche bleibt
  dagegen uninitialisiert. Ein exakter Alterungsgrenzwert ist keine SPS-Deadline.

**Verteilungsplan:** Master schiebt Zeitproben gezielt an bekannte Teilnehmer,
keine gemeinsame stündliche Nachfrage aller Knoten. Vorschlag: pro Teilnehmer
nächster Termin in einem konfigurierbaren Fenster von 45–75 min; stabile
Startverteilung nach Teilnehmeridentität plus wechselnde begrenzte Streuung.
Ein solches Fenster ist ein Schedulingvorschlag, kein bereits beschlossener Wert.
Bei Start/Reconnect eines ganzen Netzes begrenzte Anzahl Sendungen pro Zyklus
und faire Abarbeitung; Erstversorgung bevorzugen, ohne SPS-Verkehr zu verdrängen.
Bei Poolmangel später mit **frischem** Timestamp erneut senden, keine alte
Stundenprobe als Nachholserie. Der Empfang braucht keine genaue Laufzeitkompensation.
Fälligkeiten ausschließlich aus `ms()` berechnen, nicht aus korrigierbarer RTC-Zeit.

Eine Probe ist eine absolute Zustandsinformation, niemals „addiere N Sekunden“.
Payloadschema, Zeitgeneration/Sequenz, Quellenstatus, Frische-/Duplikatregeln und
anwendungsseitige Bestätigung werden vor Umsetzung festgelegt. Ein altes Retry
mit demselben Zustand darf den laufenden Timestamp nicht wiederholt zurücksetzen.
Master-Neustarts und unerwartete alte Generationen brauchen eindeutige Annahmeregeln.
Bekannte Peer-ID/CRC sind im aktuellen statisch vertrauten DeSAB-Modell keine
kryptographische Authentisierung; „zuverlässig“ beschreibt hier die konfigurierte
Herkunft und Zeitgültigkeit. Keine automatische Annahme beliebiger Peer-Zeit.

**Lokale Hardware und übernommene Referenz nicht gegeneinander regeln:** Nach
akzeptierter Master- oder manueller PC-Zeit schreibbare lokale RTC kontrolliert
auf denselben Wert stellen.
Schlägt dies fehl oder ist sie read-only, einen gesonderten RTC-Vergleichsanker
setzen und nur deren Fortschritt zur Erkennung verlorener lokaler Ticks prüfen.
Einfacher Vergleich gegen den alten absoluten Hardwarekalender würde sonst die
Masterkorrektur bei der nächsten Stundenprüfung wieder rückgängig machen.
Nach Reset ist eine nicht erfolgreich nachgeführte Hardwarequelle nicht ohne
zusätzlichen Gültigkeitsnachweis die erhaltene Masterzeit.

**Abhängigkeit:** Der jetzige DeSAB-Stand implementiert statische Peers und
Unicast, aber keine dynamische Anmeldung/Masterprotokolle. Eine erste spätere
Zeit-Service-Version kann über konfigurierte bekannte Peers und normale
Anwendungsports arbeiten. Automatische neue Teilnehmer benötigen zuvor die
kanonische Commissioning-/Master-Erweiterung. Keine neuen Paketheader,
reservierten System-/Busflags oder Broadcast-Funktionen nebenbei einführen.
Siehe [Topologie](../DeSAB/network-topology.md), [Protokolle](../DeSAB/protocols.md),
[Stack](../DeSAB/stack-architecture.md), [Paketformat](../DeSAB/packet-structure.md).

## 5. Gegliederte Umsetzung mit Abnahmekriterien

### AP0 — Entscheidungen und Bestandsaufnahme

1. Offene Entscheidungen aus Abschnitt 6 beantworten oder ausdrücklich vertagen.
2. Quarzbestückung, Zellchemie, Gehäuse-/Pinmux-Konflikt und ADC-Referenz klären.
3. N947-Owner, Registry-/Booking-Anbindung, User-Memory-Kapazität und bestehende
   HMI-/Log-/Persistenzschnittstellen erfassen. Vorhandene Migration beachten.
4. Öffentliche Header und eine kanonische RTC-Designdokumentation aus dem
   beschlossenen Auftrag ableiten; unentschiedene Punkte nicht festschreiben.

**Abnahme:** Entscheidungsliste mit Verantwortlichen, geklärte Hardwarezuordnung,
keine stillen Architekturabweichungen. Testspezifikation vor Treiberimplementierung.

### AP1 — Reiner Kalenderkern und Zeitzonen

1. Werttypen, Ergebnisfehler und Bereiche definieren; Eingaben strikt validieren.
2. Zephyr-/libc-Konversion kapseln; `time_t` und Zielbibliothek prüfen.
3. Stabile Enum-IDs/Manifest, reproduzierbaren IANA-Generator und eingefrorenen
   Quelldatenstand implementieren. Normale Offline-Builds benötigen keinen Download.
4. Regionalkonversion mit Gap-/Fold-Behandlung und Bereichsprüfung implementieren.

**Abnahme:** Referenzvergleich und Roundtrip für alle Tage eines 400-Jahre-Zyklus
im UTC-Bereich; separat 1900/2000/2100/2400-Regeltests, Jahres-/Monatswechsel,
2038-Grenze, ungültige IDs/Daten und Bereichsgrenzen. Alle generierten
Zonenübergänge beidseitig gegen unabhängige Referenz prüfen, einschließlich
der europäischen Sommerzeitlücken/-doppelzeiten und Zonen ohne Sommerzeit.
Der generische Algorithmus bekommt synthetische Tests für nicht einstündige
Übergänge, ohne weitere Produktzonen in V1 aufzunehmen.
Keine Host-`TZ`-Abhängigkeit des Luna-Konverters; ROM/RAM-Größe berichten.

### AP2 — Zeitdienst ohne Hardware, mit simulierten Quellen

1. Anker/Tick/Korrektur/Snapshot, Status und Setup-Bindung implementieren.
2. Stündliche Prüflogik, Schwellwert, Warning-/Datensatzkopplung implementieren.
3. Quellenstillstand und stündliche Reparatur umsetzen; automatischen Fallback
   nur bei gesonderter Entscheidung D3 ergänzen.
4. Stellen/Quellenwechsel mit neuer Generation und ohne doppelte Sekunden.

**Abnahme:** einzelne/doppelte/verlorene Ticks, verzögerter Main, Tickwrap,
Abweichungen ±1/±3/±4 s, kompletter Stundenverlust, negative Korrektur,
Probe am Kalenderwechsel ohne grob gemischtes Datum, tolerierten Startversatz,
Logüberlauf, ungültige Quelle und wiederholte Korrektur
testen. Lesen verändert keine Zeitquelle. `ms()` wird nie geschrieben.

### AP3 — N947-RTC-Adapter und erhaltene Batteriezeit

1. Board-Kconfig/Devicetree/Clock-Pfad auf exklusiven RTC0-Besitzer ausrichten.
2. Externen Quarz und zugehörige Last-/Startparameter korrekt initialisieren;
   VBAT-Kalender bei Warmstart erhalten. Hardware-DST ausschalten.
3. Begrenzte Registerlese-/Schreib-/Unlock-Pfade und 1-Hz-ISR entwickeln.
4. Einfachen Start mit toleriertem Sekundenversatz, Gültigkeitsmarker und
   explizites Stellen implementieren; keine Phasensynchronisation entwickeln.
5. Native RTC-Adaptergrenze und mögliche spätere Zephyr-Upstream-Ergänzung dokumentieren.

**Abnahme:** beide N947-Core-Images bauen; ISR-Worst-Case und IRQ-Prioritäten
belegen. Nach gesonderter Hardwarefreigabe: Sekundentakt, Kalenderwechsel,
Warmreset/Update/Powercycle mit Batterie, leere/ungesetzte RTC und fehlenden
Oszillatortakt prüfen. Kein unbeschränktes Warten bei Hardwarefehlern.

### AP4 — Batterie-HAL und Board-Treiber

1. Fähigkeits-/Ergebnisvertrag, Statusaggregation und Testplanung implementieren.
2. Verifizierte GPIO-/ADC-Ressourcen buchen, Filter-/Referenzskalierung umsetzen.
3. Zustandsmaschine mit Abbruch, Lastzeitbegrenzung und Recovery entwickeln.
4. Letzten Lasttest gemäß D8 dauerhaft speichern; Technikfehler getrennt melden.

**Abnahme:** Hosttests mit gesunden/schwachen/fehlenden/uneindeutigen Zellen,
ADC-Fehlern, Stalls, Neustarts und überfälligen Tests. Nach Hardwarefreigabe
Messpunkte gegen Multimeter prüfen, Laststrom und maximale Lastdauer messen,
Hauptversorgungsausfall während des Tests und Auswirkungen auf beide
VBAT-Verbraucher qualifizieren. Grenzwerte erst danach als Serienwerte freigeben.

### AP5 — Luna-Integration, Multicore, Log und HMI

1. Setup-API und App-Beispiel erstellen; Quellen und Batterietreiber explizit wählen.
2. User-Memory, Owner-Report, Reader-Rechte und konsistente Snapshots integrieren.
3. Existierende Zeit-Diagnosecodes semantisch abstimmen, Batteriecodes ergänzen;
   neue IDs nach Repositorykonvention vergeben, nicht hier vorab erfinden.
4. Generische Monitor-Systemseite gemäß 4.7 mit RTC-/Batterie-Capabilities,
   MCU-Kalenderwerten und Update-Befehl ergänzen; Persistenz gemäß D9.
5. Software-RTC und ms-Fortschreibung in gemeinsame `cLuna`-Initialisierung aller
   Geräte integrieren; keinen zusätzlichen Owner je Core erzeugen.

**Abnahme:** Core1 liest konsistente Werte ohne Hardwarezugriff; ISR wartet nie
auf Reader. Warning und Korrekturdatensatz sind korrelierbar, 64-Bit-Werte bleiben
erhalten. RTC-Zeitqualität ist nur bei vorhandener Hardware-RTC auf der Systemseite
sichtbar, dann auch vor Erststellung; Batteriequalität unabhängig bei vorhandener
Test-HAL. Tests: alte Firmware ohne Capability, Software-RTC ohne Hardware
(Block ausgeblendet, Dienst läuft), Hardware-RTC uninitialisiert/fehlerhaft
(Block sichtbar), Modell/Busanzeige und unbekannte Metadaten, gültige
Hardware-Startquelle ohne Master, gültiger Timestamp mit absichtlich fehlerhafter
MCU-Konversion, Batterie ohne Spannungsmessung, veralteter Snapshot, mehrere
Monitorclients sowie manuelles PC-Update einschließlich Initialisierung,
Sessionwechsel, abgelehntem/dupliziertem Befehl und späterer Masterübernahme.
MCU-Anzeige darf nicht durch Browserkonversion kaschiert werden.
Für alle unterstützten Firmware-Rollen bauen bzw. nicht überprüfte Targets
explizit nennen; N947-Multicore behält nur einen Zeitdienst-Owner.

### AP6 — Gesamtabnahme und spätere Qualitätskontrolle

1. Relevante Tests und beide N947-Core-Builds über Projekttooling ausführen.
   Zielnamen mit `luna.py list` ermitteln, keine unbestätigten Targetnamen erfinden.
2. Testweise nur RTC-Sekundenereignisse ausfallen lassen; Hardwarekalender und
   Luna-Systemtimer müssen für diesen Nachweis weiterlaufen.
3. Zeitkorrektur nachweisen; Prüflogik in Hosttests beschleunigen, mindestens
   einen realen Stundenvergleich am Ziel nach gesonderter Freigabe aufzeichnen.
4. Unter Last Scheduler-/FastRun-Verhalten unverändert nachweisen. Lange
   globale IRQ-Sperren nicht als normalen Testmechanismus verwenden.
5. Geänderte Dateien, Testgrenzen und weiterhin offene Punkte dokumentieren.

**Separater späterer QC-Auftrag:** Frequenzmessung über geeigneten gepufferten
Ausgang oder Vergleich gegen Referenz, Temperatur/Startverhalten, tatsächliche
Quarzlast und VBAT-Ruhestrom. Kein direkter belastender Tastkopf am Quarz als
unreflektierte Frequenzmessung. Akzeptanzgrenze „über Jahre plausibel“ vor QC
quantifizieren. Keine Mehrjahresgenauigkeit aus einem Kurztest behaupten.

### AP7 — Spätere DeSAB-Masterversorgung (separater Ausbauschritt)

1. Quellenannahme D14, statische Masterbindung und readiness-/Reconnect-Hooks
   definieren; dynamische Anmeldung nur nach separater Topologieerweiterung.
2. Zeit-Service-Payload in den kanonischen DeSAB-Dokumenten festlegen, mit
   absoluten Proben, Versions-/Duplikat-/Frischeregeln und begrenzten Puffern.
3. Masterverteilung gemäß 4.8 implementieren, keine synchronen Stundenrequests.
4. Teilnehmerinitialisierung, lokale Fortschreibung, Hardware-Writeback bzw.
   Vergleichsanker und Monitor-Referenzanzeige verbinden.

**Abnahme:** uninitialisierter Master, spätes Beitreten, gleichzeitiger Neustart
vieler Teilnehmer, Poolmangel, Duplikate, verzögerte Proben, Master-Neustart,
mehrere Domänen, Offline-Holdover und Wiederkehr. Keine Netzwerkabhängigkeit
für Kernelzeit; keine Rücknahme der Masterkorrektur durch lokale Stundenprüfung.

## 6. Offene Entscheidungen und konkrete Fragen

Technisch ableitbare Pin-/Treiberfragen sind Arbeitsaufgaben, keine unnötigen
Freigabefragen an den Eigentümer. Folgende Produktentscheidungen bleiben offen:

| ID / Priorität | Frage | Vorschlag und Auswirkung |
|---|---|---|
| D1 / **erweitert entschieden** | N947-Hardware zuerst, Software-RTC auf allen Geräten. | Gemeinsamer Dienst mit ms-Fortschreibung ohne RTC-IRQ; I²C/NTP zunächst Schnittstellen; Masterverteilung später in AP7. |
| D2 / **Toleranz entschieden** | Sekundenabweichungen sind zulässig, Anzeigezeit ist unverbindlich. | Keine Nachregelung kleiner Differenzen. >3 s bleibt bisheriger konfigurierbarer Korrekturwert, kein garantierter Fehlerkorridor. |
| D3 / optionale Erweiterung | Wird trotz unverbindlicher Anzeigezeit ein automatischer Ersatzbetrieb gewünscht? | Für V1 weglassen; stündliche Prüfung/Korrektur und Ereignisalter im Report genügen als einfacher Ausgangspunkt. |
| D4 / **Zelle entschieden**, Temperatur offen | Handelsübliche CR2032, konservative Werte. Welcher Temperaturbereich gilt am Batteriehalter? | Profil aus 4.5 verwenden; für erste Bewertung 0–40 °C vorschlagen, außerhalb Ergebnis mit Temperaturvorbehalt statt falscher Gesundheitszusage. Grenzwerte im Labor qualifizieren. |
| D5 / vor öffentlicher Statusdefinition | Darf `BAT_NOT_PRESENT` bei dieser Schaltung „fehlt oder vollständig entladen“ bedeuten? | Ja, mit explizitem Diagnosegrund/HMI-Text. Mechanische Anwesenheit ist sonst mit dieser Schaltung nicht sicher unterscheidbar. |
| D6 / vor Konversionsvertrag | Genügen UTC 1970–9999 und regionale Regeln 2000–2099, bei N947-Stellen 1984–2239? | Getrennte Grenzen, außerhalb expliziter Fehler. Größere regionale Fenster kosten zusätzlichen Flash und bleiben politisch aktualisierungsbedürftig. |
| D7 / **Region entschieden**, Default offen | Europa und UTC. Ist `Europe_Berlin` als Default der Beispiel-App gewünscht? | Liste aus 4.4, Default `UTC` im Dienst und explizit `Europe_Berlin` im deutschen Beispiel. |
| D8 / vor Persistenz | Soll bei fehlendem gespeicherten Lasttesttermin nach stabilisiertem Start einmal unter Last getestet werden? | Ja; anschließend nur alle 14 Tage. Neustarts dürfen Lastprüfung weder verhindern noch dauernd wiederholen. |
| D9 / vor Log-Integration | Müssen Korrektur-/Batterielogs Stromausfälle überstehen, und welches Speicherziel/Retention ist gewünscht? | Fester Eventvertrag und bestehender Logpfad; kleine persistente Testmetadaten getrennt. Dauerhafte Historie nur mit explizit gebuchtem Speicher/Sink. |
| D10 / **entschieden** | RTC-Block nur bei Hardware-RTC, mit Modell und Anbindung/Bus; Batterieblock unabhängig bei Test-HAL. | MCU liefert Timestamp und Kalender aus einem Snapshot; PC-Update für sichtbare Hardware-RTC; Softwaredienst läuft ohne Anzeige weiter. |
| D11 / **Initialisierung entschieden**, Hardwarequelle D14 bestätigt | RTC-Zeit startet erst mit akzeptierter zuverlässiger Quelle. | Bis dahin `UNINITIALIZED`, Timestamp/Kalender ungültig, SPS läuft mit `ms()` weiter. Später Master bei initialer DeSAB-Verbindung; keine Compilezeit oder Epoch null als echte Uhrzeit. |
| D12 / vor QC, nicht vor Kernentwicklung | Welche absolute Abweichung nach welchem Zeitraum/Temperaturbereich gilt noch als plausibel? | Für spätere QC konkrete Minuten-/Jahresgrenze wählen; V1 führt keine Driftregelung ein. |

Zusätzliche Entscheidungen zu dieser Erweiterung:

| ID | Frage | Vorschlag |
|---|---|---|
| D13 / **Referenz entschieden** | Immer Monitor-PC-Zeit; konkrete UI-Schwelle noch Vorschlag. | Vergleich und Klickübernahme auf allen Geräten aus PC-Zeit. UI-Schwelle >10 s, unabhängig von lokaler 3-s-Prüfung. Kein automatisches Stellen beim Verbinden. |
| D14 / **entschieden** | Gültige und initialisierte Hardware-RTC ist zuverlässige Startquelle, auch ohne Masterhandling. | Sofortiger autonomer Start aus Hardwarezeit; spätere Masterreferenz hat Vorrang. |
| D15 | Sind 45–75 min mit verteilter Erstversorgung ein geeigneter Startwert für spätere Masterupdates? | Ja; konfigurierbar, feste Sendebudgets statt garantierter Gleichzeitigkeit. |

Noch fachlich zu bearbeiten: Qualifikation der vorgeschlagenen
Batterieschwellen/Hysterese, ADC-Referenz/Samplingzeit, Testpulsdauer,
maximale Quellenzahl/Queuekapazität, RTC-Startup-Timeout, Persistenzlayout und
IRTC-Gültigkeitsnachweis. Diese Werte dürfen nicht als bereits beschlossen
aus diesem Entwurf übernommen werden.

## 7. Aufwand und Reihenfolge

Die Konversion ist der kleinste Anteil. Die wesentlichen Risiken liegen bei
erhaltenem RTC-Zustand/IRQ-Anbindung, Zephyr-Treiberlücken, vorhandener
Multicore-/User-Memory-Migration sowie Batteriequalifikation und Persistenz.

Grobe Planung für eine mit Luna vertraute Entwicklungskraft, nach Klärung der
Entscheidungen; keine verbindliche Terminzusage:

| Arbeit | Größenordnung |
|---|---|
| AP0 und öffentliche Verträge | 1–2 Arbeitstage |
| AP1 Konversion und Zeitzonengenerator mit Tests | 2–4 Arbeitstage |
| AP2/AP3 Zeitdienst und N947-Integration | 3–5 Arbeitstage |
| AP4 Batterietest einschließlich erster Laborauswertung | 2–4 Arbeitstage |
| AP5/AP6 Integration und Gesamtabnahme | 2–4 Arbeitstage |

Die bisherige Schätzung von etwa 10–19 Arbeitstagen bezieht sich auf den
ursprünglichen N947-Schwerpunkt. Der nun zusätzliche Rollout auf alle Geräte
und die konkrete Monitor-Mutation müssen nach Target-/API-Bestandsaufnahme
neu geschätzt werden; AP7 (Master-Zeitverteilung) ist darin nicht enthalten.
Zusätzlich zu berücksichtigen sind Aufwände für
größere Infrastrukturmigrationen, neue Persistenz-/HMI-Backends, weitere
Hardwaretreiber und langfristige QC. Die Infrastruktur-Bestandsaufnahme AP0
kann diese Schätzung wesentlich verändern. Zuerst Kalender-/Hosttests, dann
N947-Zeitpfad, danach Lasttest und HMI; Hardwaretestzeiten nicht mit Laufzeiten
der 14-Tage-Intervalle verwechseln, diese werden zusätzlich simuliert.

## 8. Quellen und Nachweisgrenzen

- Lokal: Zephyr `include/zephyr/sys/timeutil.h`, `lib/utils/timeutil.c`,
  `drivers/rtc/rtc_nxp_irtc.c`; NXP `drivers/irtc/fsl_irtc.*` und
  `devices/MCX/MCXN/periph/PERI_RTC.h`.
- Lokales NXP-Referenzhandbuch `- datasheet/MCXNX4XRM.pdf`, Rev. 6, 2025-03-05,
  Kapitel 57, insbesondere Takt/Interrupts und `STATUS.INVAL_BIT`.
- [Zephyr Time Utilities](https://docs.zephyrproject.org/latest/kernel/timeutil.html)
- [NXP MCX RTC-Beispiel](https://github.com/nxp-appcodehub/an-mcx-rtc-example)
- [IANA-Zeitzonen und Änderungsmodell](https://www.iana.org/time-zones/tz-link)
- [Epson FC-135R](https://www.epsondevice.com/crystal/en/products/crystal-unit/fc135r.html)
  und [Herstellerdatenblatt](https://download.epsondevice.com/td/pdf/app/FC-135R_en.pdf)
- [C6554955: Bestellnummerzuordnung](https://www.lcsc.com/product-detail/C6554955.html)
- [C2979167: Halterzuordnung](https://www.lcsc.com/product-detail/C2979167.html)

Dieser Auftrag beruht auf Quellcode-, Register-, Schaltplan- und Netzlistenprüfung.
Die ursprüngliche Entwurfsphase enthielt keine Hardwareversuche. Der aktuelle
Build-/Flash-/Teststand steht im [Umsetzungsnachweis](rtc-implementation.md).
Eine Langzeitgenauigkeit oder Batteriequalifikation ist weiterhin nicht nachgewiesen.
