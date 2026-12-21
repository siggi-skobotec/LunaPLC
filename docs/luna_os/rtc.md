# RTC — fester LunaOS-Zeitdienst

Status: implementierter Vertrag, 2026-09-22. Hardwarequalifikation siehe
[Umsetzungsnachweis](development/rtc-implementation.md). Dieses Dokument ersetzt
für die implementierte V1 die Vorschläge im [Arbeitsauftrag](development/rtc-work-order.md).

## Verantwortung und Zeitvertrag

`cLuna` legt auf jedem Gerät `nsLunaPLC::nsRTC::cLunaRtc` an. Eine App bindet
optional genau eine `vTimeSource` und unabhängig davon eine `vBatteryTest` im
Setup. Ohne Bindung bleibt der Softwaredienst vorhanden. N947 RTC0 und der
BQ32000 implementieren `vTimeSource`. NTP und DeSAB-Masterverteilung sind offen.

`cLuna::ms()` bleibt alleinige verbindliche Laufzeit für Scheduler, Fristen und
Ereignisreihenfolge. Die RTC ist korrigierbare, unverbindliche Orientierungszeit
für HMI, Dateisysteme und Datumsangaben. Sekundenjitter ist zulässig. Weder ein
Zeitsprung noch Sommerzeit beeinflusst Kernel-ms. Es gibt keine garantierte
UTC-Genauigkeit. Eine gerätespezifische Hardwarekalibrierung ist beim
BQ32000 möglich und wirkt unabhängig von der Softwarezeit.

Eine Hardware-Zeitprobe kann trotz lesbarem Kalender einen Oszillatorfehler
melden. Luna übernimmt die lesbare Zeit und führt sie in Qualität `holdover`
weiter. Der Systemfehler wird einmal pro neu erkanntem Fehler protokolliert.
Die offene Quittierung bleibt bis zur Bedienerbestätigung erhalten, auch wenn
eine spätere Probe wieder gültig ist. Quittieren schreibt weder Uhr noch
Hardware-Fehlerflag. Erst eine fehlerfreie Zeitprobe stellt `valid` wieder her.

Die maßgebliche RTC-Darstellung ist ein vorzeichenbehafteter 64-Bit-Unix-Timestamp
in Sekunden seit 1970-01-01 UTC. POSIX-Sekunden zählen keine Schaltsekunden.
Kalenderwerte werden nur auf Anforderung berechnet; kein Kalender wird im Tick
fortgeschrieben. `timestamp = Startanker + vergangene Sekunden + Korrekturoffset`.
Bei Hardware-Sekundeninterrupt zählt die HAL nur bediente Ereignisse. Die
Verarbeitung übernimmt die Differenz ihres `uint32_t`-Zählers einschließlich
Überlauf. Ohne Sekundeninterrupt stammt die Differenz aus Kernel-ms; Bruchteile
von Sekunden bleiben durch den festen ms-Anker erhalten.

Vor einer akzeptierten Zeitprobe lautet die Qualität `uninitialized` und der
numerische Speicherwert 0 ist **keine gültige Uhrzeit**. Eine gültige, markierte
Hardware-RTC darf autonom initialisieren. Es gibt keine Initialisierung aus
Builddatum oder PC-Verbindung. Später sind explizit akzeptierte Master-/NTP-Proben
möglich. Die API ist kein Authentisierungsmechanismus für untrusted Netzwerkdaten.

Nach erfolgreichem Start wird der Hardwarekalender stündlich gelesen. Ein
Betrag der Abweichung **größer als 3 s** ändert den separaten signierten Offset;
kleinere Differenzen bleiben stehen. Fehler führen zu `holdover`, sofern eine
Zeit bereits bekannt war. Ungültige/fehlende Quellen werden nach 1 s erneut
geprüft, ein vorübergehend beschäftigter Treiber nach 10 ms. Alle Versuche sind
begrenzt und blockieren nicht. Bei verlorenen RTC-Interrupts gibt es keinen
zusätzlichen automatischen ms-Ersatzbetrieb; der Stundenvergleich kann den
aufgelaufenen Unterschied korrigieren. Er misst keine Quarzdrift gegen UTC.

Explizites Stellen schreibt eine vorhandene Hardwarequelle zuerst. Bei Fehler
wird der RAM-Anker nicht übernommen; ein Hardwarezugriff kann dennoch bereits
teilweise erfolgt sein. Die Antwort ist dann ausdrücklich kein Erfolg. Ein
späterer Vergleich erkennt die tatsächlich erhaltene Hardwarezeit. Erfolgreiches
Stellen setzt den nächsten Vergleich auf eine Stunde und verhindert, dass eine
alte lokale Hardwarezeit die manuelle PC-Zeit zurücknimmt.

## Kalender und Zeitzonen

Öffentliche Header liegen unter `src/luna_os/rtc/`. `cDateTime` enthält
`uint16_t year`, Bytefelder für Monat, Tag, Stunde, Minute, Sekunde und Wochentag
(Montag=1), signierten UTC-Offset und Sommerzeitkennzeichen. Das Jahr kann nicht
verlustfrei als einzelnes Byte dargestellt werden. Ungültige Eingaben verändern
den Ausgabeparameter nicht.

- `toTimestamp`: strikte Kalenderprüfung, dann Zephyr `timeutil_timegm64()`.
- `fromTimestamp`: `gmtime_r()` aus der von Zephyr eingebundenen libc, mit
  Compileprüfung auf 64-Bit-`time_t`.
- UTC: 1970–9999. Regionen: UTC-Instanzen in `[2000-01-01, 2100-01-01)`.
  Stellen des N947: zusätzlich Hardwaregrenze 1984–2239.
- Sommerzeitlücke: `nonexistent_local_time`. Doppelte Lokalzeit:
  `ambiguous_local_time`, sofern nicht ausdrücklich `ecFold::earlier/later`
  gewählt wurde. Sekundenwert 60 wird abgewiesen.

`ecTimeZone` gehört zum RTC-Namespace. Stabile IDs 0–33 umfassen UTC und die in
`scripts/luna/rtc/zones.json` aufgezählten europäischen Regionen einschließlich
Istanbul, Minsk, Moskau sowie Reykjavik, Kanaren und Azoren. IDs niemals umnummerieren.
Default im Dienst ist UTC, im N947-Beispiel explizit `Europe_Berlin`.

Zephyr liefert hier keine vollständige regionale IANA-Verwaltung. Dafür werden
kompakte, deduplizierte Übergangstabellen aus den eingecheckten TZif-Dateien
(tzdata 2026c) erzeugt. `provenance.json` enthält die Hashes; der normale Build
braucht weder Netzwerk noch die Zeitzonendaten des Build-PCs. Regeneration:
`python3 scripts/luna/rtc/generate_zones.py`. Politische Regeländerungen erfordern
ein bewusstes Datenupdate samt Tests; Regeln bis 2099 sind keine politische
Zukunftsgarantie. Eine solche Tabelle ist für regionale Zeitzonen beabsichtigt,
kein Ersatz für die gregorianische Schaltjahrberechnung.

## Ownership, Speicher und Echtzeit

Ein Eigentümerkern legt Zustand und Fassade über User-Memory an und verarbeitet
sie im serialisierten Luna-Processing. Auf Multicore liegen beide im gemeinsamen
Backing, mit Zugriffsrechten ausschließlich für den Eigentümer. Andere Kerne
lesen einen kopierten `sRtcSnapshot` aus `/system/rtc/report`; sie führen keine
fremden Vtables aus. N947 CPU0 bucht RTC0 und ADC-Test, CPU1 liest den Report.

Reservierungen: `/system/rtc/state` (Typ `0x52544302`), `/system/rtc/owner`
(`0x52544303`) und auf Multicore `/system/rtc/report` (`0x52544301`). HAL-Objekte
werden als Registry-Geräte in User-Memory angelegt (`registerUserDevice`).
Singlecore verwendet dafür eine feste lokale 4096-Byte-Arena. Reservierungen
werden nach Setup versiegelt; Speicherknappheit lässt Setup deterministisch
scheitern. Die bestehende allgemeine Registry-/Namespace-Objektmigration ist
hierdurch nicht vollständig erledigt; deren Verwaltungsstrukturen verwenden
weiterhin vorhandene geprüfte Setup-Allokationen.

Keine RTC-Runtime-Allokation, kein Warten auf Hardwarezustände im ISR. Der
Sekunden-ISR bestätigt höchstens ein Statusereignis und erhöht einen atomaren
Zähler. Kalender, Policy, Log und Protokoll bleiben außerhalb des ISR. Korrekturen
laufen über eine feste Queue mit acht Elementen; bei Überlauf wird ein sichtbarer
Verlustzähler erhöht. Ein Ereignis pro Processing wird an den bestehenden Logpfad
übergeben, mit Boot/Monitor-Session, Sequenz, Kernel-ms, vorher/nachher,
Delta und Gesamtoffset als vollständigen 64-Bit-Werten. Eine zentrale
Systemwarnung begleitet die Korrektur. Eine stromausfallsichere Loghistorie
braucht weiterhin einen gebuchten persistenten Log-Sink; RTC reserviert dafür
keinen heimlichen Flashbereich.

## N947-HAL

`cN947Rtc` verwendet NXP-CMSIS-Register und Clock-Helfer innerhalb der Luna-HAL.
Der Zephyr-RTC-Treiber bleibt deaktiviert, damit es nur einen Besitzer gibt.
NXP `IRTC_Init()` und unbeschränkte Wait-Schleifen werden nicht verwendet:
Initialisierung darf den erhaltenen Kalender nicht löschen oder bei fehlendem
Quarz die SPS festhalten. Die Board-Initialisierung startet den Quarz asynchron
und erhält einen bereits laufenden Oszillator. Bis `OSC_RDY` meldet die Quelle
einen Fehler; die SPS läuft weiter.

RTC0 läuft in UTC, Hardware-DST bleibt aus. Lesen prüft INVAL und einen
konsistenten Sekundenwert. Schreibschutz wird mit höchstens zwei Versuchen
geöffnet. Stellen schreibt den Kalender und prüft anschließend die Rücklesung;
IRQ-Entsperrfehler sperren den IRQ bis zu einem erfolgreichen Leseversuch.

Die batterieerhaltenen **DST-Register sind exklusiv reserviert**: `DST_HOUR=0x1513`,
`DST_MONTH=0x090b`, `DST_DAY=0x1710 | letzter Lastteststatus (0..4)` markieren ein
von Luna initialisiertes Format. Kein anderer Treiber darf diese Register für
Sommerzeit nutzen. Alarmregister speichern den letzten abgeschlossenen Lasttest
als UTC-Kalender; `ALM_DAYS=0` markiert einen unvollständigen Datensatz, der gültige
Tag wird zuletzt geschrieben. Alarmfunktionen sind damit ebenfalls reserviert.
Ein fehlender/ungültiger Marker ist keine vertrauenswürdige Startzeit. Kalender-
und Metadatenvalidierung sind keine kryptographische Integritätsgarantie.

## BQ32000-HAL

L260010 bucht den BQ32000 unter `/dev/rtc/0` auf LPI2C0 (`0x68`) und bindet
ihn mit `Europe_Berlin`. Die Register enthalten einen UTC-Kalender im Bereich
2000–2099. Lesen prüft BCD, Kalender und Sekundengrenze. Stellen prüft die
Rücklesung. I²C-Transfers laufen über eine Workqueue mit begrenzten
LPI2C-Timeouts. Die RTC liefert hier keinen Sekundentakt für Luna.

Der [BQ32000-Treiber](../../src/luna_os/driver/device/bq32000/cBq32000.cpp)
belässt die Trimmung ohne explizite Konfiguration unverändert. Bei
aktivierter `Calibration` prüft der Leseworker nach einer erfolgreichen
Kalenderabfrage das Register `CAL_CFG1` (0x07). Die Einstellung ist
absolut. Positive Schritte beschleunigen die RTC um je 1/245760, negative
verlangsamen sie um je 1/491520. Zulässig sind −31 bis +31, null löscht
die Trimmung. Der Treiber erhält OUT und FT, schreibt nur bei Abweichung
und prüft dann den vollständigen Registerwert durch Rücklesen. Die
Laderegler und der IRQ-Modus bleiben unverändert. Siehe
[TI SLUS900F, Abschnitte 7.2.8 und 8.2.2.4](https://www.ti.com/lit/ds/symlink/bq32000.pdf).

`calibration()` liefert im Eigentümerthread das Ergebnis der letzten
Prüfung. Bei einem I²C-Fehler bleibt eine gültige Kalenderprobe nutzbar.
Die nächste reguläre Hardwareabfrage prüft die Einstellung erneut.
Die Wortuhr protokolliert `rtc BQ32000 CAL_CFG1` mit altem und geprüftem
Wert sowie dem Ergebniscode. Nur bei `result=0` ist der Wert bestätigt.
Die Auswahl der vermessenen Platine erfolgt in der Anwendung anhand der
MCU-Kennung. Nach einem Tausch von MCU, Quarz oder RTC die Zuordnung und
den Gang erneut prüfen. Eine deaktivierte Zuordnung löscht keine bereits
im BQ32000 gespeicherte Kalibrierung.

## Batterieprüfung

`vBatteryTest` ist unabhängig vom RTC-Hardwaretyp. Sie liefert Zustand,
Diagnosegrund, optionale Leerlauf-/Lastspannung, Messzeit und technischen Fehler.
Optional hält sie Zeitpunkt **und Zustand** des letzten Lasttests über Neustarts.
Technische Fehler sind `unknown`, nicht „Batterie fehlt“.

Ein Gerät ohne Batterie-HAL meldet `not_available`. `failing` und `dead` stehen
für Tester mit differenzierter Diagnose zur Verfügung. Beim BQ32000 beschreibt
das Oszillatorfehler-Flag die Zeitquelle und liefert keine Batteriebewertung.

| Zustand | Bedeutung für die Anzeige |
|---|---|
| `unknown` | Noch nicht geprüft oder Messung technisch nicht auswertbar |
| `not_available` | Keine Batterieüberwachung vorhanden |
| `not_present` | Keine verwertbare Batteriespannung; fehlt **oder vollständig entladen** |
| `good` | Die ausgewerteten Prüfungen liegen innerhalb der konservativen Grenzwerte |
| `low` | Niedrige Leerlaufspannung, Austausch einplanen |
| `prefail` | Deutlich niedrige Spannung oder zu starker Einbruch unter Last |
| `failing` | Tester meldet ausfallende Batterie |
| `dead` | Tester meldet entladene Batterie |

Es gibt bewusst keinen behaupteten mechanischen Anwesenheitsnachweis und keine
Lebensdauerprognose. Ein erkannter schlechter Lasttest bleibt bei späteren guten
Leerlaufmessungen erhalten, auch nach Neustart, bis ein neuer Lasttest vorliegt.
Zustands-/Fehlerwechsel werden geloggt; problematische Zustände erzeugen eine
zentrale Batteriewarnung.

V1 für L260009 V10 / handelsübliche CR2032:

| Funktion | Pin / Wert |
|---|---|
| Messpfad einschalten | Ball A8, P0_21, aktiv high |
| Last einschalten | Ball D7, P0_31, aktiv high |
| ADC-Messung | **Ball B8, P0_22, ADC0_A14** |
| Spannungsteiler | 100 kΩ / 100 kΩ, 100 nF, 50 ms Einschwingzeit |
| Prüflast | 1,5 kΩ, etwa 2 mA, Sollpuls 100 ms |
| ADC | ADC0 exklusiv, 12 Bit, 131 Takte, VDD_ANA nominal 3,3 V |
| Fehlend/entladen | Leerlauf <500 mV |
| `prefail` | Leerlauf <2700 mV, oder Last <2700 mV, oder Einbruch >200 mV |
| `low` | Leerlauf <2900 mV bei ansonsten bestandener Prüfung |

Die frühere Zuordnung B8→P0_28/ADC0_A3 im Entwurf war falsch; maßgeblich ist das
[NXP-Datenblatt MCXNP184M150F70](https://www.nxp.com/docs/en/data-sheet/MCXNP184M150F70.pdf),
Pinbeschreibung P0_22/B8. Vor Serienfreigabe sind Boardrouting, ADC-Referenz,
absolute Spannung und Schwellen am realen Board zu qualifizieren.

Leerlauftest nach Start und täglich, technische Fehler erneut nach einer Minute.
Lasttest erstmals nach verfügbarer gültiger Zeit ohne erhaltenen Termin, danach
alle 14 Tage. Vor Erstinitialisierung erfolgen nur Leerlauftests, damit häufige
Resets nicht unkontrolliert Lastpulse erzeugen. Unter 2,7 V entfällt die zusätzliche
Belastung. Ein Zephyr-Kerneltimer schaltet spätestens nach nominell 200 ms den
Last- und Messpfad ab, auch bei verspätetem Luna-Processing. Dies ist **kein
hardwareunabhängiger Abschaltnachweis** bei CPU-/IRQ-Stillstand. SAFE/Shutdown
startet keine Tests und bricht aktive Tests ab. ADC ist asynchron; ein noch
laufender Auftrag behält seinen Buffer bis zur Fertigmeldung.

## Monitor und weiterer Ausbau

Die generische Systemseite zeigt RTC ausschließlich bei Hardware-Capability,
mit Modell, Bus, Unix-Timestamp und vom MCU-Algorithmus konvertiertem Datum aus
demselben Snapshot. Der Batterieteil folgt unabhängig der Test-HAL-Capability.
PC-Vergleich und bewusster Update-Klick verwenden immer die Uhr des
Monitor-Bridge-PCs, niemals automatisch die Masterzeit. Ab >10 s Abweichung oder
bei uninitialisierter RTC erscheint die Aktion. Stale/offline Daten deaktivieren
sie. Erfolg wird erst nach passender MCU-Antwort angezeigt.

Der [Monitorvertrag](monitor/generic-system-page.md#rtc-und-batterie) beschreibt
die additive Wire-Erweiterung. Noch ausstehend: NTP-Treiber,
Masterverteilung bei DeSAB-Initialisierung und später zeitlich verteilten Updates,
sowie physische Batterie-/Temperatur-/Langzeitdriftqualifikation. Diese Erweiterungen
ändern nicht die Rolle von `cLuna::ms()`.
