# Historischer Arbeitsauftrag: erste Multicore-Kommunikation

**Archiviert am 2026-09-21 — keine aktuelle Designautorität.**
Der Auftrag ist in die verbindlichen Richtlinien [Multicore](../multicore.md)
und [User-Memory](../user-memory.md) überführt. Die neue Ablage aller PLC-Objekte
im User-Memory ersetzt ausdrücklich die frühere selektive Heap-/Shared-Auswahl.
Offene Punkte und Quellenabgleich unten geben den damaligen Planungsstand wieder,
nicht den heutigen Implementierungsstand. Die erste Umsetzung und tatsächlich
ausgeführte Tests stehen im [Bring-up-Bericht](n947-multicore-bringup.md).

Stand: 2026-09-17, nach den neuen Festlegungen des Projektverantwortlichen.
Dieser Auftrag ersetzt die breitere erste Fassung. Ziel ist die erste belastbare
Multicore-Funktionsprüfung; keine vollständige Merker- oder LAN-Protokollentwicklung.
Normative Grundlage: [Shared Memory](../shared-memory.md).

Umsetzungsstand, konkrete Grenzen und Prüfverfahren: [N947-Bring-up](n947-multicore-bringup.md).

## 1. Verbindlicher Umfang

### A. Logische Kernidentität und gemeinsames Setup

- Bei cLuna-Initialisierung einen Namen, eine konfigurierte Nummer und einen
  enum-class-Kerntyp vergeben, zunächst mainCore und auxiliaryCore/Hilfskern.
- Hardware-CPU-Indizes ausschließlich im MCU-/Boardadapter zuordnen.
- Feste, debuggerlesbare gemeinsame Kernliste: Identität, Rolle, Firmware- und
  Layoutversion, Bereitschaft und nachgewiesener Arbeitsfortschritt.
- Registrierung als atomare/serialisierte Prüfen-und-Belegen-Operation:
  doppelte Kernnummer oder zweiter mainCore bedeutet globaler FATAL.
- MainCore koordiniert Setup, prüft erwartete Kerne und streng übereinstimmende
  Projekt-/Release-/Shared-Layout-Versionen; keine Kompatibilitätsliste.
  RUN ohne genau einen MainCore oder mit inkompatiblen Images ist unzulässig.
- Liste und strukturelle Buchungen vor RUN abschließen; keine dynamische
  Kernmigration und kein unabhängiger Hilfskern-Neustart.

### B. Speicher, Zeit und lokale Luna-Zyklen

- cSharedMemory als gemeinsame MCU-Abstraktion für ausgewählte lokale/shared
  Reservierungen; N947-spezifische Hardwareprimitiven im HAL-Adapter.
- cMemArena wiederverwenden/härten; Alignment, Kapazität, Reservierungen und
  tatsächliche Linkerbelegung prüfen. Kein stiller lokaler Shared-Fallback.
- Genau eine globale ms; nur MainCore erhöht sie im Timerpfad über cLuna.
- Konsistente 64-Bit-Lesezugriffe mit strikt begrenztem Timer-Schreiber; kein
  blockierender ISR-Lock und keine aus IRQ-Anzahl rekonstruierte zweite Uhr.
- Vollständiger Luna-Zyklus je Kern; Mailbox-Tick und lokale Semaphore über HAL.
- Alte Überlaufregeln ausdrücklich behalten: fortgesetzte Main-Arbeit, verworfene
  Folgeframes und FATAL nach fünf vollständigen verpassten Framefristen.
- Zephyr-Kerneltimer bleiben bestehen. Normale Nachrichten erhalten keine IRQs.

### C. Überwachung und Systemnachrichten

- Insgesamt zehn Systemnachrichten in fest reserviertem Speicher; priorisierte
  Fastlane-Abfrage, FATAL zuerst, Belegung/MaxStack/Ablehnungen erfassen.
- Vorgesehenes Format: Empfänger, Absender, Prio, uint32-Nachrichten-ID,
  acht Nutzlastbytes; Ausrichtung und Codes technisch festlegen.
- Tatsächlicher FATAL ist global: alle arbeitsfähigen Kerne beenden normalen
  Betrieb. Voller Nachrichtenpuffer darf FATAL nicht unterdrücken; begrenzter
  separater Fatal-Zustand ist ein möglicher technischer Mechanismus.
- MainCore überwacht echten Hilfskern-Fortschritt, nicht nur Timer-IRQs.
  Kein funktionaler Fortschritt für 100 ms (zehn nominelle Main-Zyklen) führt
  zu globalem FATAL (z.B. SubCoreNotWorking). Frühere lokale 50-Tick-FATAL-Regeln
  bleiben unverändert; die Überwachung gewährt keine zusätzliche Schonfrist.
- Nur MainCore besitzt/füttert den Hardware-Watchdog. Sein Ausfall wird durch
  Watchdog abgedeckt. Bisheriges Abschalten im N947-Bring-up ist zu ersetzen.
- Nach globalem FATAL: normaler Betrieb stoppt, begrenzte bestmögliche Diagnose
  und Fail-safe, dann gesamtes System neu starten. Watchdog darf FATAL zurücksetzen;
  keine Abhängigkeit von erfolgreicher Logspeicherung und kein Watchdogfüttern in FATAL.
- Hilfskern-Neustartanforderung oder unerwarteter Wiederanlauf führt zu globalem
  FATAL. Ein zulässiger Neustart betrifft immer das gesamte System. Ebenso werden immer
  sämtliche Kernimages gemeinsam geflasht/aktualisiert, keine Subkern-Updates.

### D. Einfache Update-Funktionsprüfung ohne produktive Merker

- Größen-/typdefinierte Dummywerte (`sizeof` einer festen Teststruktur) statt
  einer vollständigen cMerker-Klasse und deren automatisierten Schnittstellen.
- Kopierzugriff und ein Schreibberechtigter pro Objekt; explizite Wunschobjekte
  möglich, keine automatische Ist-/Wunsch-Doppelablage jedes Objekts.
- Kleine Auftragsarena, etwa 200 Byte; Output veröffentlicht, Input übernimmt.
  Jeder Zyklus löscht die Wünsche logisch am vorgesehenen Freigabepunkt Tick 3.
- Anfordernder Dienst prüft bei seiner nächsten Zyklusausführung den Istwert.
  Bei Misserfolg erneut anfordern, Wiederholungen zählen, ursprüngliche Frist
  nicht zurücksetzen. Nach konfigurierter Zeit zentraler FATAL mit Kontext.
- Bei mehreren Wünschen zählt der zuletzt veröffentlichte Wert; keine zusätzliche
  Konflikthistorie/Dominanzüberwachung. Voll/abgelaufen führt zum gleichen Retrypfad.
- Logisches Löschen darf trotzdem kein gleichzeitiges Lesen halber Daten erlauben:
  begrenzte Epoch-/Besitzsicherung implementieren, verspätete Arbeit verwerfen.
- Die Prüfung gilt für idempotente gewünschte Zustände. Keine Behauptung, dass
  zwei konkurrierende Dienste zwingend immer erkannt werden: beide könnten ihren
  eigenen Wert jeweils kurz beobachten. Dauerhafte Nichterfüllung ist FATAL.

### E. Namespace, Gerätekommunikation und Ethernet als Beispiel

- Gemeinsamer Namespace mit stabilen Kennungen/Offsets und lokalen Objektbindungen;
  keine C++-/Zephyr-Zeiger zwischen Images. Registry besitzt Geräteidentitäten.
- Besitzer, erlaubte Nutzer und exklusive Kommunikationsregionen beim Setup buchen.
  Region nach Zuweisung vom Treiber verwalten; cSharedMemory rechnet sie nur ab.
- Kleiner Kommandokanal mit IDLE/BUSY und SUCCESS/FAILED/ILLEGAL. Ein Auftrag
  gleichzeitig, korrekt geordnete Veröffentlichung und behaltenes SPS-Auftragswissen.
- SUCCESS bedeutet verstanden/angenommen, nicht physisch fertig. DHCP/IP-Zustand
  folgt im Report. BUSY hält nicht bis zum DHCP-Erfolg an.
- ILLEGAL entscheidet die SPS kontextbezogen; kein automatischer Treiber-FATAL.
- SPS schreibt frühe Setup-Vorgaben in den Reportspeicher, gibt Schreibrecht
  explizit ab; Treiber sichert Sollwerte und veröffentlicht danach Istzustände.
- Ethernetreport je Adapter mit Adresse/Präfix, IP-/Linkstatus, Gateway, DNS,
  Verkehrs-/Fehlerzählern und Aktualität. Mehrere Adapter sind möglich; unterschiedliche
  Ethernetadapter gehören nach Projektvertrag unterschiedlichen Netzen an.
- Ethernet und Zephyr-IP bleiben beim Hilfskern. Kein Remote-Socket-API.
  Bestehenden DHCP/DNS/Ping/TCP-Betrieb erhalten, keine neue Web-HMI implementieren.

## 2. Bewusst außerhalb des Auftrags: TODO

- Produktiver cMerker, MID-/Persistenz-/EEPROM-Verschleißvertrag, systemweite
  Verteilung und automatisierte Dienstschnittstellen: eigene Session.
- DeSAB-LAN-Protokoll, TCP/UDP-Auswahl, Ports und Framing.
- DeSAB-Paketbrücke: aktuell sämtliche DeSAB-Geräte auf MainCore. Später mögliche
  Brücke auf Routerebene gesondert entwerfen, keine jetzige Treiberbrücke bauen.
- Ethernet-Pufferoptimierung: Größenrichtung maximal fünf ausgehende, ein bis
  zwei eingehende Pakete. Zuordnung zu Zephyr-net_pkt/net_buf/DMA/TCP-Strukturen
  noch prüfen; bestehende Pools nicht blind auf diese Zahlen reduzieren.
- Web-HMI/JSON, zusätzliche Dienste, IPv6-Hardwarequalifikation, USB-Stabilisierung,
  Driftanalyse, unabhängiger Core-Neustart, RAMX-Batterieretention und Hardwareumbau.

TODOs in Design und späterem Quellcode klar benennen. Kein TODO darf die
Funktionsprüfung von Zeitkonsistenz, Registrierung, Überwachung oder globalem
Fehlerverhalten ersetzen. Netzwerkkommunikation darf langsam und über mehrere
Zyklen verteilt sein; lokale Luna-Echtzeitregeln gelten weiterhin.

## 3. Erledigung der bisherigen G-Fragen

| Frage | Neuer Stand |
|---|---|
| G1 | Geklärt: bisherige Überlauf-/50-Tick-Regeln bleiben. |
| G2 | Geklärt: Wünsche pro Zyklus löschen; Anforderer prüft und wiederholt. Technische Zugriffs-/Epochensicherung bleibt Pflicht. |
| G3 | Geklärt: globaler FATAL, Hilfskernüberwachung durch MainCore, MainCore durch Watchdog. Automatischer Gesamtsystemneustart nach begrenzter FATAL-Behandlung ist festgelegt. |
| G4 | Geklärt: kein unabhängiger Kernneustart; Anforderung/Wiederanlauf führt zu globalem FATAL, Neustart nur systemweit. |
| G5 | Geklärt: letzter veröffentlichter Wunsch gewinnt; Nichterfüllung über Dienst-Retry/Frist behandeln. |
| G6 | Geklärt: SUCCESS ist Annahme; tatsächliches Ergebnis im Adapterreport. |
| G7 | TODO außerhalb der Multicore-Funktionsprüfung. |
| G8 | TODO außerhalb: alle DeSAB-Geräte bleiben MainCore, bestehender TX-Vertrag unverändert. |
| G9 | Kommunikation ohne Echtzeit-Zustellgarantie; kleine Puffer und langsame Übertragung zulässig. Keine allgemeine LAN-Leistungsspezifikation als Voraussetzung. |
| G10 | Geklärt: zehn Systemnachrichten insgesamt. |
| G11 | MainCore koordiniert/prüft Firmware. Strikte Versionsgleichheit, keine Kompatibilitätsliste; konkrete Felder aus bestehender Buildautorität ableiten. Setupdeadline noch festzulegen. |
| G12 | Geklärt: nur sizeof-Dummy; produktive Merker separat. |

## 4. Noch offen

### Noch festzulegende Parameter

Die Grundsatzfragen sind entschieden: automatischer globaler Neustart nach FATAL,
100 ms ohne Hilfskern-Fortschritt, strenger Versionsvergleich und vollständige
Kernimage-Sätze bei jedem Flash/Update. Unterschiedliche Binärhashes verschiedener
Rollen sind kein Versionsfehler; vorhandene Projekt-/Release-/Layout-/Cohortdaten
verwenden, keine zweite Versionsverwaltung aufbauen.

Noch konkrete Werte auswählen: Frist für erfolglose Updatewünsche, Setup-/Kern-
registrierungsfrist, begrenzte FATAL-Diagnosezeit und Hauptkern-Watchdogtimeout.
Diese sind zentral konfigurierte Parameter, keine erneut offenen Grundsatzfragen.
Watchdogtimeout und Diagnosefrist passend ordnen. 100 ms Hilfskernüberwachung
ersetzt nicht den unverändert möglichen früheren lokalen Overrun-FATAL.

Spätere Plattformvorgabe: mindestens 8 KiB EEPROM pro Luna-Gerät, unter anderem
für dauerhafte FATAL-Aufzeichnungen. Hardwarekonformität, Datensatzformat,
Verschleißmanagement und ausfallsicheres Schreiben gesondert planen; kein
EEPROM-Logging als Voraussetzung dieser ersten Multicore-Funktionsprüfung.

### Technisch lokal entscheidbar

- Enum-/Namenslängen, Nummernbreite, feste maximale Kernzahl und Boardzuordnung.
- Genau-ein-MainCore-Prüfung auch bei gleichzeitigem Start; explizite erwartete
  Kerne aus Setupkonfiguration, nicht fehlende Kerne stillschweigend akzeptieren.
- Speicherlayout/Alignment/Barrieren, atomare Registrierung, begrenzte ms-Snapshots.
- Epochen gegen verspätete Requestzugriffe; keine vollständige Anfragequittungs-
  und Konflikthistorie einführen, wenn Istwertprüfung genügt.
- Queue-Reihenfolge bei gleicher Prio, Fatal-Latch und begrenzte Stopppropagation.
- Reportlayout/Setupübergabe, Nachrichten-/Kommandowerte, Diagnosezähler.
- Funktionale Fortschrittsmessung und Koordination bereits vorhandener
  Wartungsstopps: genehmigtes Flash-Parken darf nicht wie unerwarteter Kernverlust
  behandelt werden, RUN darf dabei aber nicht weiterlaufen.

## 5. Quellenabgleich und verbleibende Konflikte

| Gegenstand | Nachgelesene Quelle | Ergebnis |
|---|---|---|
| DeSAB-TX-Besitz | [Stack §13](../DeSAB/stack-architecture.md), [cLunaNet](../../../src/luna_os/core/DeSAB/cLunaNet.cpp), [UART-Transport](../../../src/luna_os/core/DeSAB/cDeSAB_UART_Device.cpp) | TX-Pool gehört cLunaNet; reserveApplicationTx meldet application_tx_exhausted. Treiber submit leiht Paket, meldet busy. Die Erinnerung „Sendegerät besitzt Pool“ stimmt so nicht mit Code überein. Keine Änderung nötig. |
| Überlauf | [Realtime](../realtime-execution.md), [AGENTS](../../../AGENTS.md) | Neuer Auftrag passt wieder zu bisherigen Regeln; früherer strenger EVA-Widerspruch entfällt. |
| Watchdog | [N947-App](../../../src/apps/L260009_V10/N947a/C0_M33F/app.cpp), [Fehlerpolicy](../error-handling.md) | App deaktiviert nach akzeptiertem Bring-up den Watchdog. Neue MainCore-Überwachung verlangt aktiven Watchdog; Umsetzung ändern: automatische Gesamtsystem-Recovery und aktiver Watchdog sind ausdrücklich gewählt. |
| SUCCESS | [Shared Memory §8](../shared-memory.md#8-minimal-device-management-and-setup-ownership-transfer) | Neu als Annahme festgelegt. Frühere Abschlussdeutung ersetzt; laufende Operation über Report beobachten. |
| Remote-DeSAB | [Stack-Erweiterung](../DeSAB/stack-architecture.md) | Frühere Treiberbrücke ausdrücklich zurückgestellt; derzeit keine Ausnahme vom zentralen TX-Pool nötig. |
| Namespace/Proxys | [Namespace](../namespace/namespace-architecture.md), [Registry](../devices/device-registry.md) | Bereits akzeptierte Multicore-Erweiterung bleibt nötig, keine konkurrierenden Hardwarebesitzer. |
| Zeit-/Rollenabstraktion | [MCU-Abstraktion](mcu-platform-and-watchdogs.md), [Shared Memory](../shared-memory.md) | Logische Rolle/Nummer statt physischer Index im gemeinsamen Code; Board-/Debugregisternamen bleiben physisch. |

## 6. Erste Funktionsprüfung und Reihenfolge

1. Restfragen festlegen, gemeinsame Header/ABI und Setup-Lebensdauer dokumentieren.
2. Reservierung, atomare Kernregistrierung und Versions-/Rollenprüfung implementieren.
3. Gemeinsame Zeit und Luna auf beiden Kernen; bestehende Überlaufregeln erhalten.
4. Zehner-Systemqueue, globale Fatal-Propagation und Watchdog-/Fortschrittsüberwachung.
5. Dummy-Updatearena mit Verlust, Wiederholung und Fristfehler testen.
6. Namespace-Bindung, Gerätehandshake und Ethernetreport als realen Kommunikationsfall.

Abnahme umfasst mindestens: doppelte Nummer/zweiter MainCore/fehlender erwarteter
Kern/falsche Firmware, konsistente ms bei Wortüberlauf, zusammengefasste Ticks,
keine Runtime-Allokation, verspäteter Leser beim Arenareset, voller Puffer,
Update gelingt nach Retry und läuft andernfalls in FATAL, Systemqueue voll bei
FATAL, Hilfskern hängt oder startet neu, MainCore hängt/Watchdog reagiert,
SUCCESS vor DHCP-Erfolg, toleriertes/unerwartetes ILLEGAL, mehrere logische
Adapterreports, geordneter Wartungsstopp, Ethernet ohne Internet und Singlecore-
Buildregression. Keine echte zweite Netzwerkkarte für den Strukturtest notwendig.

Firmware-Builds/Flash-/Hardwaretests sind in diesem Planungsdurchlauf nicht erfolgt.
