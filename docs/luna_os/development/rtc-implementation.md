# RTC V1 — Umsetzung und Verifikation

Stand: 2026-09-22. Implementierungsvertrag: [RTC als LunaOS-Dienst](../rtc.md).
**Software implementiert; reale N947-Funktionsabnahme noch blockiert.**

Aktuelle Korrektur und erneute Abnahmeregeln: [N947 RTC-Taktpfad](n947-rtc-clock-recovery.md).

## Umsetzung

- Gemeinsamer `cLunaRtc` auf allen Firmwarezielen, Setup-Buchung der optionalen
  Quell-/Batterie-HAL, Unix-Anker, IRQ-/ms-Fortschreibung, Qualität und separater
  Korrekturoffset. Kernelzeit bleibt unverändert.
- Zephyr `timeutil_timegm64()` und libc `gmtime_r()`, strikte Eingabevalidierung,
  Europa/UTC-Enum und offline eingefrorene IANA-Übergänge mit Herkunftshashes.
- N947-RTC0-Adapter ohne zerstörendes SDK-Init oder unbegrenzte Wartepfade,
  UTC-Kalender, 1-Hz-IRQ, Initialisierungsmarker und erhaltene Lasttestmetadaten.
- Board-Batterie-HAL mit asynchronem ADC, täglicher Leerlaufprüfung, 14-Tage-
  Lastprüfung, separatem Abschalttimer, konservativen CR2032-Statusgrenzen.
- User-Memory für RTC-Zustand, Fassade und neue HAL-Objekte; nur kopierter Report
  für Hilfskerne. Bei Review gefundene falsche All-Kerne-Lesemaske korrigiert:
  `configuredCoreMask()` liefert auf N947 die tatsächlich konfigurierten Kerne
  0 und 1. Eine `UINT32_MAX`-Maske hätte die bestehende Seal-Prüfung verletzt.
- Generische Monitor-Capability, MCU-Kalenderfelder, Modell/Bus, eigenständiges
  Batteriepanel und manuelle PC-Zeitübernahme mit geprüfter MCU-Bestätigung.
- Korrekturdatensätze behalten vollständige 64-Bit-Werte; Korrektur- und
  Batterieprobleme nutzen zentrale Warnungen und den bestehenden Logpfad.

## Erfolgreich ausgeführte Prüfungen

| Prüfung | Ergebnis |
|---|---|
| C++ RTC-Hosttests | Bestanden: 400 Jahre tägliche UTC-Roundtrips; unabhängige Epoch-/Jahr-/Schaltjahr-/2038-/9999-Grenzwerte; DST-Lücke/Fold; IRQ-Ausfall/-Wrap; ±3/±4-s-Schwelle; negative Korrektur; Schreibfehler; Quellenverlust; Queueüberlauf; ms-Reste; Batterieplanung und erhaltene Vorwarnung |
| Tatsächliche Zephyr-Konversion | Hosttest kompiliert `../zephyr/lib/utils/timeutil.c`, keine nachgebaute Ersatzfunktion; Firmware enthält `timeutil_timegm64` und `gmtime_r` |
| Zeitzonenabgleich | 53.550 Werte an/um Übergänge gegen Python ZoneInfo mit den eingefrorenen TZif-Daten bestanden |
| Datenreproduktion | Regeneration von Enum, Tabellen und Provenance byte-identisch |
| Shared-Memory-Hosttest | Bestanden, einschließlich RTC-Privatzustand, Core1-Report-Leserecht, verweigertem Fremdschreiben und erfolgreichem Seal |
| Python RTC-Monitor | 6 Tests bestanden: Decoder, unveränderte MCU-Kalenderfelder, uninitialisiert, stale, falsches Ziel, doppelte Anfrage, Generation, fehlerhafte Eingabe, ACK-Erfolg/Fehler |
| Bestehende Monitor-Regressionen | 22 Tests bestanden, einschließlich lokaler HTTP-Tests |
| Browser mit expliziten Testdaten | Modell/Bus, MCU-Kalender, Spannungen, PC-Übernahme nach simuliertem ACK, uninitialisierter Zustand, stale-Sperre und ausgeblendeter Hardwareblock beim Software-RTC geprüft |
| N947 Full-Build | CPU0 + CPU1 + MCUboot + signiertes Firmware-Set erfolgreich; abschließend erneut mit korrigierter RTC-Lesemaske |
| Weitere Firmware-Builds | MCXA156 Full, E31B Full und i.MX8-M4 erfolgreich; Software-RTC/libc-Konversion kompiliert auf allen drei Zielen |
| Diff-Prüfung | `git diff --check` ohne Befund |

Buildwarnungen aus bestehenden UART-/Counter-Kconfig-Auswahlen bleiben sichtbar;
es wird kein generell warnungsfreier Gesamtbuild behauptet. Die weiteren
Targetbuilds erfolgten vor der letzten N947-Lesemaskenkorrektur, die den
Singlecore-Zeitpfad unverändert lässt.

Reproduktion ab Repositorywurzel:

```sh
cmake -S tests/luna_os/RTC -B /tmp/luna-rtc-tests
cmake --build /tmp/luna-rtc-tests
ctest --test-dir /tmp/luna-rtc-tests --output-on-failure
cmake -S tests/luna_os/SharedMemory -B /tmp/luna-rtc-shared-tests
cmake --build /tmp/luna-rtc-shared-tests
ctest --test-dir /tmp/luna-rtc-shared-tests --output-on-failure
python3 -m unittest discover -s tests/scripts -p 'test_rtc_monitor.py'
python3 -m unittest discover -s tests/scripts -p 'test_monitor*.py'
python3 ../luna.py --offline --no-update-check build L260009_V10 N947a full
```

Tasklokale Buildlogs und passende ELF-Dateien liegen in
`<workspace>/temp/rtc-2026-09-22/`. Die dortigen Hardwarelogs enthalten die
fehlgeschlagenen Laufversuche und dürfen nicht als Abnahmeprotokoll gelten.

## Tatsächliche Hardwareversuche und Blockade

MCU-Link `I3O0AJVK1NDQQ` wurde verwendet. Der erste Flash über den generischen
West-Domainpfad meldete Erfolg; GDB zeigte danach jedoch MCUboot `FIH_PANIC`
(„no bootable image“). Anschließend wurde das vollständige Produktionsimage
`luna_full.hex` über `flash-file` programmiert; LinkServer bestätigte Schreiben
und Verifizieren von 2 MiB. Das beweist ausschließlich den Flashvorgang.

Danach waren MCU-USB-Schnittstellen nicht stabil nutzbar, UART lieferte keine
verwertbare Laufzeitausgabe. Weitere Debugversuche scheiterten am DAP-Zugang;
`LinkServer probes` erkennt den Adapter, meldet aber einen Hardware-Transferfehler.
Die Ursache dieses Verbindungsfehlers ist nicht nachgewiesen. Der im Review
gefundene RTC-Report-Rechtefehler ist behoben, erklärt allein aber keinen
nachgewiesenen Ausfall des Debugports.

Der Benutzer hat den Neustart von Board und MCU-Link mit eingesetzter Batterie
bestätigt. Der erneute Versuch ist unten dokumentiert.
Das **abschließende korrigierte Build wurde deshalb noch nicht auf dem Board
laufend geprüft**. Keine erfolgreiche RTC-Initialisierung, ADC-Messung oder
Batterieretention am Ziel wird behauptet. Debugserver und Testbrowser wurden
beendet; kein bewusst angehaltener Debuglauf bleibt zurück.

## Nächste Hardwareabnahme

1. Board/MCU-Link-Verbindung wiederherstellen; korrigiertes vollständiges
   N947-Produktionsimage flashen und regulären Start beider Kerne nachweisen.
2. RTC uninitialisiert → bewusste PC-Zeitübernahme → Sekundenfortschreibung und
   MCU-Kalender prüfen; Kernel-ms muss beim Stellen unverändert bleiben.
3. Warmreset und Hauptversorgung aus/ein bei eingesetzter Batterie: Kalender,
   Initialisierungsmarker und Lasttesttermin/-status müssen erhalten bleiben.
4. Batterie-ADC gegen Multimeter messen; P0_21/P0_31 und Pulsdauer am Scope prüfen,
   einschließlich Verzögerung/Abbruch und Fehlerzuständen. Die Pinzuordnung ist
   anhand des NXP-Datenblatts korrigiert; dies ersetzt keinen elektrischen Test.
5. Verlorene Sekundenereignisse gezielt simulieren und einen realen Stundencheck
   beobachten; getrennten Korrekturlog und Warnung bestätigen.
6. Temperatur-/Zellenstreuung und Langzeitdrift separat qualifizieren. 3,3-V-
   Referenzannahme, konservative Schwellen und Software-Abschaltpfad sind noch
   kein Serienfreigabenachweis.

Automatische DeSAB-Masterverteilung, konkrete I²C-/NTP-Treiber und persistente
Loghistorie bleiben wie vereinbart spätere Erweiterungen.


## Wiederholter Hardwareversuch nach Powercycle (2026-09-22)

Der MCU-Link ließ sich zunächst ohne DAPInfo-Fehler erkennen. Der erneute Flash
brach **vor dem Schreiben** mit „Cannot find MEM-AP selected by core index“ ab;
SWD-DPID war `0x6BA02477`. Ein expliziter Versuch mit FRDM-Profil und entfernten
externen FlexSPI-Bereichen wurde auf Hinweis des Eigentümers durchgeführt:

```sh
/usr/local/LinkServer/LinkServer flash --update-mode none \
  --probe I3O0AJVK1NDQQ \
  -o /device/memory/9= -o /device/memory/8= \
  -o /debug/wirespeed=100000 MCXN947:FRDM-MCXN947 load ABSOLUTER_IMAGEPFAD
```

Die Löschung der Arrayelemente erfolgt absteigend. LinkServer 25.12.83 benötigt
hier das abschließende `=`; Weglassen löst einen Parserfehler aus. Das generische
Profil `MCXN947` besitzt bereits keine ExtFlash-Einträge, während das FRDM-Profil
welche bei `0x80000000` und `0x90000000` enthält. Beide Pfade scheiterten aktuell
bereits beim Kernzugang, nicht beim externen Flash-Treiber.

Ein gezielter USB-Reset des eindeutig identifizierten MCU-Link stellte dessen
Statusabfrage wieder her. Das installierte NXP-Preconnect-Skript erkannte danach
nur Debug-Mailbox-AP2 (`APID=0x002a0000`). Debug Session Request 7 scheiterte mit
`AHB_OR_ERR`, `DBG_OR_ERR` und `Wire Ack Wait Fault`. Auch Resynchronisation und
Chipreset über Mailbox-CSW `0x21`, gefolgt von Request 7, stellten keinen Core-Zugang
her. Dieses Verfahren folgt dem [NXP SPSDK-Mailbox-Code](https://github.com/nxp-mcuxpresso/spsdk/blob/master/spsdk/dat/debug_mailbox.py).
Es wurden kein Mass-Erase, keine Fuse-/PFR-Änderungen und kein Probe-Firmwareupdate
durchgeführt. Die RTC-Laufzeitabnahme bleibt offen. Ein ggf. abweichender, auf
diesem Board bereits erfolgreicher Override wurde beim Eigentümer angefragt.
