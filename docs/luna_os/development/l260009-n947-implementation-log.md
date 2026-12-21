# L260009 N947 – Implementierung und Prüfung von Luna-PLC 0.1.3

Stand: 2026-09-15. Der beauftragte Bring-up einschließlich zweier Apps und des
USB-Updatepfads ist umgesetzt. Die folgenden Prüfungen sind POC-Nachweise,
keine vollständige Produktionsqualifikation.

Aktuelle Ethernet-Erweiterung und geänderter UART-/RAM-Besitz: siehe
[N947 Ethernet](l260009-n947-ethernet.md). Die folgenden Nachweise beschreiben
den ursprünglichen Bring-up vor dieser Erweiterung.

## Ergebnis und Umfang

MCUboot startet Core0; Core0 startet und überwacht die zweite App. D10 an
PIO3_19 wird alle 500 Luna-Millisekunden im Output-Scheduler umgeschaltet.
Das sichtbare Blinken wurde vom Projektverantwortlichen bestätigt. Core1
publiziert einen Heartbeat im 10-ms-Abstand und führt noch keine Ethernetaufgaben aus.

CTIMER0 liefert 10 kHz. Die MCU-Konfiguration bestimmt die Frequenz; sie muss
positiv und ganzzahlig durch 1 kHz teilbar sein. Daraus entstehen die autoritative
1-kHz-Luna-Zeit und unverändert die 10-ms-Main-Frames. Der neue HF-Pfad erlaubt
vorbereitete, begrenzte atomare Aktionen. Aufwendige Berechnungen, Parsing,
Speicherverwaltung und Logging gehören nicht in diesen Interruptpfad.
Hosttests decken 1, 10 und 25 kHz sowie ungültige Konfigurationen ab.
25 kHz wurden noch nicht auf dem Board betrieben oder messtechnisch qualifiziert.

Die Apps liegen unter `src/apps/L260009_V10/N947a/C0_M33F` und `C1_M33`.
Board, Partitionen und Clocks liegen kanonisch unter
`src/boards/luna/L260009_V10/mcxn947`. Core0 initialisiert die gemeinsamen
Clocks mit 150 MHz; Core1 aktualisiert nur seine lokale SystemCoreClock-Angabe.
GPIO0/3 und PORT0/3 sind freigegeben. FLEXCOMM0 bedient den Debug-UART mit
115200 Baud an PIO0_4/5. USB1 HS ist der tatsächlich verdrahtete Serviceanschluss.
Die Hardwareunterlagen und das Layout wurden nicht verändert.

Eigene aktive C/C++-Quellen enthalten keine `printk`-Aufrufe mehr. Reguläre
Anwendungslogs laufen über das verzögerte Luna-Logging. Bootbanner und
UART/STDOUT-Konsolenausgaben sind deaktiviert. `CONFIG_CONSOLE=y` bleibt dort,
wo das SMP-Kconfig-Menü es voraussetzt; es aktiviert hier keine UART-Konsole.

## Bootloader und vollständige Updatesätze

Die gemeinsame Implementierung unter `src/boards/common/mcuboot` erweitert
den bewährten MCUboot-Offset-Swap auf 1 bis 8 Komponenten, unabhängig von der
Kernanzahl. N947 verwendet zwei Komponenten, A156 eine. Zusätzliche Kerne
benötigen weiterhin passende Start-, Speicher- und Gesundheitsprüfungen;
der Paket- und Transaktionsmechanismus muss dafür nicht neu entworfen werden.

Ein vollständiger Luna-Sysbuild erzeugt signierte Images mit gemeinsamer
Build-Kennung und das Paket `build/luna-update.lunafw`. USB überträgt nur die
Anwendungsimages. `build/luna_full.hex` enthält auch den Bootloader und dient
der vollständigen Erstprogrammierung; es setzt Journal und Slotzustände zurück.
Es ist kein Runtime-Updatepaket. Einzelne Core-Builds bilden keinen Updatesatz.

N947 reserviert 128 KiB Bootloader, vier Slots zu jeweils 472 KiB und 32 KiB
Transaktionsjournal. Die beiden Journalbänke enthalten CRC-geschützte Records
mit abschließendem Commit. Das Journal koordiniert die native MCUboot-Kopie
und gemeinsame Bestätigung. Kein gemischter alter/neuer Satz wird freigegeben.
Die App meldet gemeinsame Gesundheit; erst in SAFE, bei angehaltenem Core1,
wird ACCEPTED dauerhaft geschrieben. MCUboot vollendet danach die einzelnen
Bestätigungen. Eine fehlgeschlagene Übertragung oder Probe führt zum alten Satz;
ein neuer Versuch muss manuell ausgelöst werden.

Hostprüfung, USB-Service, Update-Aktor, Monitor-Paketannahme und Export sind auf
`.lunafw` erweitert. Verlorene Aktivierungsantworten führen nur zur Beobachtung
des Neustarts, niemals zur automatischen erneuten Aktivierung. Details und
Kompatibilitätsgrenzen stehen im [Protokolldokument](../monitor/firmware-set-update.md).

A156 nutzt ebenfalls diesen Dienst. Seine neue Flashaufteilung ist 64 KiB Boot,
zweimal 472 KiB und 16 KiB Journal, mit neuer Komponenten-UUID. Der Wechsel
vom alten Layout erfordert vollständige Erstprogrammierung einschließlich
Bootloader. A156 wurde gebaut und signaturgeprüft, hier aber nicht geflasht.

## Watchdog und behobene Bring-up-Probleme

- Die fehlende Auswahl von `BOARD_EARLY_INIT_HOOK` verursachte den frühen
  SWD-/Startfehler. Die Board-Kconfig aktiviert den Hook jetzt.
- Der Flashcontroller benötigt eine unabhängige FRO12M-Freigabe. Ohne diese
  blieb der erste Journal-Erase hängen; die Freigabe folgt dem NXP-Referenzboard.
- Nach Flashoperationen blieben Cache-Clear-Steuerbits gesetzt. Core0 nimmt
  diese beim frühen Start zurück. Die Referenz beschreibt einen Clear-Puls
  (MCXNX4XRM Rev.6, Abschnitt 5.5.2). Danach verschwanden die beobachteten
  Timing-Überläufe; die gemessene CPU-Last lag wieder bei ungefähr 7,2 %.
- MCUboot richtet einen 60-s-Hardwarewatchdog ein und bedient ihn an den nativen
  Fortschrittspunkten. Setup-/Feedfehler verhindern den App-Start. Ein unabhängiger
  Hardwaretest mit festhängender Main-App bestätigte den Rückfall auf den alten Satz.
- Beim N947 stoppte `wdt_disable()` allein den funktionalen Watchdogtakt nicht.
  Der MCU-Adapter hält daher zusätzlich dessen Clockdivider an. Ein anschließender
  80-s-Lauf blieb in derselben Bootsession; die erneute Aktivierung für Wartung
  wurde mit einem weiteren erfolgreichen USB-Update geprüft.

Die normale N947-FATAL-Policy steht vorerst weiterhin auf permanentem Halt:
`LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART=0` in `C0_M33F/mcu_parameter.h`.
Mit Wert 1 wird der normale 6-s-Watchdog samt 3-s-FATAL-Abkühlzeit genutzt.
Boot, unbestätigter Probelauf und SAFE-Wartung behalten unabhängig davon ihre
begrenzte Watchdogabsicherung. Der Software-Probelauf hat aktuell 30 s Timeout.
Die endgültige normale Betriebsentscheidung bleibt beim Projektverantwortlichen;
sie blockiert den Bring-up nicht. A156 behält seine automatische Neustartpolicy.

## Durchgeführte Prüfungen

Alle folgenden lokalen Nachweise liegen unter `../temp/` außerhalb des Git-Repos.

| Prüfung | Ergebnis und Nachweis |
|---|---|
| Regulärer N947-Sysbuild, beide Apps und MCUboot | Erfolgreich, `n947-build-release-candidate.log`; Version 0.1.3+1 |
| Vollständiges USB-Update beider Komponenten | Erfolgreich, `n947-usb-A-to-B.log` und `n947-usb-final-candidate.log`; aktive Hashes und gemeinsame Annahme geprüft |
| Abbruch nach erstem 512-Byte-Block | Alter Satz unverändert nach Wartungstimeout, `n947-usb-abort-test.log` |
| Ausbleibende gemeinsame Gesundheitsbestätigung | Beide alten Images wiederhergestellt, `n947-usb-missing-confirmation.log` |
| Manipulierte Core1-Signatur | Host lehnt ab; gesonderter Rohtransport-Fehlertest bestätigt MCUboot-Rollback, `n947-usb-bad-core1-signature.log` |
| Festhängende Main-App ohne Softwarebestätigung | Hardwarewatchdog-Rollback; Resetursache enthält Watchdog, beide tatsächlichen alten Hashes gleich, `n947-hardware-watchdog-qualified.json/.log` |
| Reset während nativer Swap-Kopie | Am vierten `boot_copy_region`-Aufruf angehalten, unmittelbar per GDB zurückgesetzt; vor/nach Reset gültiges SWAPPING-Journal. Nach getrenntem Hardware-Reset beide erwarteten neuen Images gemeinsam ACCEPTED; `n947-reset-during-swap/gdb-immediate-reset.log`, Journalabbilder und `after-immediate-reset.json` |
| Unerlaubte native Einzelbestätigung / falsche Komponentenzahl | Abgewiesen, Dienst anschließend weiter nutzbar |
| UART-Stabilität nach Watchdogkorrektur | 80 s, eine Session, kein FATAL, keine verlorenen Ticks oder Budgetüberschreitungen; `n947-watchdog-stop-corrected.json` |
| Abschließender regulärer UART-Lauf | 20 s, eine Session, kein FATAL, keine verlorenen Ticks/Budgetüberschreitungen/UART-RX-Überläufe; CPU im Mittel 7,19 %, `n947-final-regular.json` |
| Journal und Protected-TLV-Parser | CTest erfolgreich; 13.410 simulierte Unterbrechungspunkte einschließlich Unterbrechungen innerhalb von Schreib-/Löschschritten |
| HF-Zeitbasis | CTest erfolgreich, 1/10/25 kHz und Fehlerfälle |
| Python Firmware-/Paket-/Updateprüfungen | 28 Tests erfolgreich; Export-Testlauf zusätzlich 9 Tests erfolgreich |
| A156 mit neuem gemeinsamen Dienst/Bootwatchdog | Build erfolgreich, signierte Paketprüfung erfolgreich; `a156-build-watchdog-component-set.log`, Artefakte `a156-component-set/` |
| E31B und M4 Regression | Builds erfolgreich, `e31b-final-regression.log`, `m4-final-regression.log`; nicht geflasht |

Die UART-Prüfsoftware enthält auch CAN-/Sensorprüfungen einer anderen App.
Diese sind für die minimale N947-App nicht anwendbar; ihr Gesamt-Exitcode ist
hier deshalb kein ausreichender Stabilitätsindikator. Bewertet werden die
entsprechenden Timing-, Session-, UART- und FATAL-Einzelprüfungen.

RSA-PSS erzeugt unterschiedliche Signaturbytes bei getrennten HEX-/BIN-Signierungen.
Rollbackvergleiche verwenden deshalb die tatsächlich vor dem Update gelesenen
Gerätehashes, nicht die BIN-Datei neben einem erstprogrammierten HEX.

## Offene Qualifikation und spätere Arbeit

1. Reale Spannungsunterbrechungen/Brownouts innerhalb physischer Flashoperationen,
   ECC-Verhalten bei unvollständig geschriebenen Flash-Phrasen und Kaltstartfolgen
   sind noch nicht geprüft. Der Bytearray-Journaltest simuliert keine Hardware-ECC.
   Der bestandene SWD-Reset zwischen Kopierschritten ersetzt diese Prüfung nicht.
2. A156 benötigt Hardwareprüfung des neuen Layouts, USB-Updates und Rollbacks.
   Seine bestehende Boot-Nonce benötigt außerdem eine Kaltstart-Frischeprüfung.
3. 25-kHz-Betrieb, HF-Ausgangspulse, ADC-Trigger und Worst-Case-Latenzen sind
   spätere Messaufgaben. Die jetzigen Last-/Jitterwerte sind Beobachtungen,
   keine garantierten oberen Schranken.
4. USB-PHY-Trims folgen dem Referenzboard; elektrische Qualifikation der konkreten
   Platine, reguläre VID/PID und Produktionsschlüssel bleiben offen.
5. Die Monitoroberfläche wurde in diesem Lauf nicht interaktiv im Browser geprüft.
   Paketprüfung und der tatsächlich verwendete USB-Hostpfad sind getestet.
6. Die derzeitigen Boardadapter verwenden gleichmäßige Flashsektoren und
   Offset-Swap. Neue MCUs benötigen geprüfte Slotgeometrie und Trailerreserven;
   generische Komponentenanzahl bedeutet keine automatische Portierung beliebiger
   Flashcontroller.
7. Ethernet/Webserver auf Core1 kann später ergänzt werden. Dann sind PHY/Clock-/
   Pinbesitz, DMA-/RAM-/Cachezuständigkeit und die Kommunikation mit Core0 zu
   konkretisieren. Der Wartungsbesitz und die gemeinsame Updatebestätigung bleiben
   bei Core0. Für die laufende Blink-App ist keine zusätzliche Ethernetentscheidung nötig.

Die ursprüngliche Flashsicherung `n947-before-first-flash.bin`, Hardware-Snapshots,
Fehlerinjektionspakete und zugehörige Symbole bleiben erhalten. Teständerungen
zum Auslassen der Bestätigung bzw. Festhängen der Main-App sind im Quellcode
zurückgenommen. Der Abschlussstand auf dem Board ist die reguläre Firmware.
