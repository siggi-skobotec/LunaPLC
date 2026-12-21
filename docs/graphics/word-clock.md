# Embedded 2D-Grafik der Wortuhr L260010

## Einstieg

Die [Anwendung](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/) liest die
lokale Uhrzeit und wählt die Wörter. Der [Grafikkern](../../src/common/graphics/)
kennt nur Objekte, Abtastpositionen, Farben und Zeit. Er enthält keine
Zephyr-Header. Der [NeoPixel-Treiber](../luna_os/devices/neopixel.md) hat
einen eigenen Thread für die Ausgabe. Die Simulation der Uhrzeit und der
LED-Test schließen sich weiterhin aus.

Der Auslieferungsbuild startet nach dem Schwarzbild des Treibers mit der Uhr.
Ohne gültige Uhrzeit bleibt die Zeitdarstellung dunkel. Der Schalter
`WORD_CLOCK_COMMISSIONING_START` ist standardmäßig aus. Für die
Inbetriebnahme einen eigenen Build-Ordner verwenden, da CMake den Schalter
speichert. Der frühere Schalter `WORD_CLOCK_RAINBOW` entfällt.

### Start mit angeschlossener Matrix

Beim Buchen der LED-Kette sendet der Treiber zuerst ein Schwarzbild an alle
450 LEDs. Die Anwendung wartet auf den Abschluss der Übertragung inklusive
Resetpause. Im Inbetriebnahmebuild beginnt die folgende Zeitachse mit dem
ersten vollständigen Grafikfenster danach. Die Zeiten beziehen sich auf die
Szenenzeit. Bis zur sichtbaren Ausgabe kommen die Veröffentlichung bei Tick
20 und die Übertragung hinzu.

| Szenenzeit | Phase im Monitor | Ausgabe |
| --- | --- | --- |
| 0 bis unter 500 ms | 6 | Der Rasterizer überträgt bei 50 Hz 25 leere, schwarze Bilder. |
| 500 bis unter 2.000 ms | 7 | Die erste LED oben links leuchtet gelb. Alle 50 ms folgt eine weitere, pro Feld erst oben, dann unten. |
| 2.000 bis unter 14.000 ms | 8 | Rainbow Wave startet unten rechts und wischt die gelbe Zeile wie ein altes Wort weg. Dahinter erscheint die aktuelle Uhrzeit. |
| Ab 14.000 ms | 0 | Die Uhr setzt die Farbphase im Hintergrund fort. Der mittlere Schriftzug beginnt dunkel zu pulsieren. |

Bei 50 Bildern pro Sekunde wechseln sich Abstände von 60 und 40 ms
zwischen den LEDs ab. Die letzte LED leuchtet im Bild bei 1.960 ms.
Die gelbe Zeile bleibt beim Wechsel in die Welle auf RGB (32, 32, 0)
begrenzt. Der Shader berücksichtigt den Wechsel des globalen Limits
von 32 auf 64. Auch bei einer Fünfminutengrenze während des Starts
aktualisiert die Uhr die Zielmaske im laufenden Übergang. Der Monitor
und die Firmware sperren Moduswechsel bis zum Ende der Startwelle.

Die Software begrenzt die angeforderte Helligkeit. Vor dem ersten gültigen
Datenrahmen hat sie keine Kontrolle über den Zustand der LEDs. Einschaltstrom
der Kondensatoren, Wandleranlauf und Rückspeisung sind getrennt am realen
Versorgungspfad zu prüfen. Das Ende der SPI-Übertragung bestätigt keine
einzelnen LED-Zustände.

Der manuelle LED-Test startet in beiden Varianten direkt den diagonalen
Regenbogen (Phase 5) ohne Farbbänder. Die Helligkeit steigt in zwei Sekunden
bis zum Grafiklimit von 64/255. Stoppen führt zurück zur Uhr. Die alten
Phasen 1 bis 4 bleiben im Monitor für frühere Firmware lesbar.

Aus dem Workspace mit aktivierter Luna-Umgebung bauen und testen

```sh
./luna.py --offline --no-update-check build L260010_V10 MCXA346_0 C0_M33F
.venv/bin/python -m west build -b L260010_V10/mcxa346 \
  -d temp/word-graphics/commissioning luna-plc/src/apps/L260010_V10/MCXA346_0/C0_M33F \
  -- -DBOARD_ROOT="$PWD/luna-plc/src" -DWORD_CLOCK_COMMISSIONING_START=ON
luna-plc/tests/common/graphics/run.sh
```

Der PC-Test erzeugt dieselben Tabellen aus `display_layout.json` wie CMake.
Er prüft unter anderem die 1.440 Tagesminuten, das Wechseln des Besitzers
eines gemeinsamen Felds, reproduzierbare Tropfen, Kollisionen, die Zahl der
Spritzer, beide Leitungscodierungen und verspätete Pufferfreigabe. Ein
zusätzliches Muster codiert Spalte, Zeile und LED-Rolle in Rot, Grün und
Blau. Ein unabhängiger Decoder prüft alle 450 Adressen.

## Übergänge im Luna-Monitor testen

Im Reiter **Lüttgens Geschenk** beendet **Zum Regelbetrieb** den LED-Test
oder die Simulation und zeigt wieder die aktuelle Uhrzeit. Der Taster
verwirft auch einen noch ausstehenden Übergang.

1. **Sommerregen**, **Feuer**, **Blockfall – Game Over**, **Digital Rain**,
   **Battle for Time**, **Rainbow Wave** oder **Sanftes Überblenden** im Auswahlmenü wählen.
   Ein Wechsel der Auswahl startet die Vorschau sofort. Für die bereits
   ausgewählte Animation **Übergang vorziehen** drücken.
2. Die Platine beendet gegebenenfalls den Regenbogen und wählt für die
   Simulation einen Fünfminutenblock. Die Anzeige beginnt beispielsweise
   bei 03:44:55. Um 03:45:00 startet der gewählte Übergang. Der Vorlauf
   beginnt mit dem ersten Grafikfenster nach Freigabe des LED-Streifens.
3. Nach dem Übergang läuft die simulierte Uhr weiter. Sommerregen und Feuer
   dauern zehn Sekunden, Rainbow Wave zwölf Sekunden, Blockfall rund 21 Sekunden, Digital Rain
   20 Sekunden, Battle for Time 18,6 bis 20 Sekunden und das Überblenden
   zwei Sekunden. Eine neue Auswahl
   zieht den nächsten Wechsel wieder auf fünf Sekunden vor, im Beispiel
   auf 03:49:55. Ohne Eingriff wählt die Uhr ab dem nächsten regulären
   Wechsel das Thema wieder automatisch.
4. **Simulation beenden** oder **Zum Regelbetrieb** gibt die
   RTC-Synchronisierung wieder frei. Die Vorschau stellt die RTC nicht um.

Der Monitor zeigt die simulierte Uhrzeit und die von der Platine gemeldete
Phase. Durch die sekündliche Abfrage kann die erste sichtbare Zahl des
Countdowns kleiner als fünf sein.

Der mittlere Schriftzug pulsiert bei gültiger Uhrzeit sowohl im Regelbetrieb
als auch in der Simulation. Nach jedem Übergang startet der Puls im ersten
Haltebild bei null Helligkeit. Die Mitte erreicht nach zwei Sekunden ihr
erstes Maximum. Alle 380 ms folgt das nächste symmetrische Paar, bis die
Lichtspitze nach weiteren 2,66 Sekunden beide Ränder erreicht. Die Welle
wiederholt sich mit 0,15 Hz. Nach der ersten Sekunde bleibt ein Grundlicht
von rund 20 Prozent in der Mitte und 12 Prozent an den Rändern erhalten.
Ein reiner Wechsel zwischen Simulation und Regelbetrieb lässt einen
bereits sichtbaren Puls weiterlaufen.

In der letzten Sekunde vor der Fünfminutengrenze hält die Welle ihre
Position und blendet über 680 ms vollständig aus. Die bisherige Anzeige
bleibt so lange stehen. Bei einem unangekündigten Zeitsprung wartet der
Übergang ebenfalls auf ein dunkles Bild der mittleren Reihe. Bei regulären
Wechseln und in der Vorschau bleibt die Dauer des Übergangs unverändert.

Beim Sommerregen pulsiert der Schriftzug auf beiden LEDs pro Feld gelb.
Die grünen Uhrwörter und die blauen Tropfen behalten ihre Farben.
Nach Digital Rain pulsiert er auf beiden LEDs in leuchtendem Grün.
Nach Battle for Time pulsiert er auf beiden LEDs in Cyan.
Nach Rainbow Wave entspricht der Puls dem Grün in der Mitte des Spektrums.
Nach Blockfall leuchtet der Schriftzug oben hellgrün und unten dunkelgrün. Beim Feuer
gilt die Glühfarbe von Zeile 8 für beide LEDs. Auch nach dem Überblenden
bestimmt die Zielpalette die Farbe. Während des gesamten Übergangs stehen
alle 30 LEDs der Zeile dem Effekt zur Verfügung. Der Monitor zeigt die
statische obere Wortfarbe und lässt die Zeile während des Übergangs frei.

Nach dem Update einen bereits geöffneten Monitor einmal mit **Strg+F5**
neu laden. Bei späteren Neustarts des Python-Dienstes lädt der Monitor
das Bedienmodul der Wortuhr anhand der neuen `bridge_id` erneut.
Bleibt eine Statusabfrage länger als 3,5 Sekunden aus, bricht der Monitor
sie ab und versucht es beim nächsten Abfrageintervall erneut.

## Ein neues Thema anlegen

1. In der Anwendung `vTheme` aus [theme.hpp](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/theme.hpp)
   implementieren. Das Objekt und seine Pools leben wie `summer_` im
   User-Memory. Der Manager hält nur eine Referenz. In seinem Konstruktor
   `registerTheme(meinThema_, farben, true)` aufrufen. Bei zehn Einträgen
   schlägt die Registrierung kontrolliert fehl.
2. `reset(seed)` leert alle zeitabhängigen Zustände. `advance(frame)` verändert
   sie in Tick 1. `old` und `current` enthalten die jeweiligen Zellbesitzer
   und Paletten. `elapsed` zählt seit dem Wechsel, `ms` seit Systemstart.
   Nach der Übergangszeit zeigt `ambient`, ob sich die Anzeige bewegen darf.
3. `plan(frame, scene)` erzeugt die Objekte. Zum Beispiel für einen Tropfen
   `scene.add(particle.object(3))` verwenden. Für ein Wort ein dauerhaftes
   `sWordObject` mit Sicht und Wortindex belegen, `object()` aufrufen und
   dem Ergebnis ein Material zuweisen. Bei einem fehlgeschlagenen `add`
   gibt der Planer `false` zurück. Die Pipeline verwirft den Frame.
4. Material- und Maskendaten müssen bis zur letzten Zeile unverändert
   existieren. Lokale Variablen aus `plan` eignen sich dafür nicht. Die
   Objektkopie in der Szene enthält geliehene Zeiger. Fragmentfunktionen
   sind rein und verwenden keine veränderlichen Zufallsquellen.

`cAnimations::config` steuert Master, Übergang, Ambient, Dauer, Helligkeit,
Phasengrenzen und Seed. `theme(i).enabled` schaltet einzelne Themen frei.
Änderungen im Eigentümerthread vor Tick 1 vornehmen. Der Manager wählt
beim Wechsel reihum das nächste freigegebene Thema. Die Palette wird beim
Wechsel übernommen und bleibt auch ohne Effekt verwendbar. Bei Abschaltung
während des Wegwaschens wird unmittelbar die gültige Zielzeit dargestellt.
Für folgende Wechsel bleibt der zweisekündige Standardübergang aktiv.
Die Konfiguration ist eine Firmware-Schnittstelle. Die Vorschau ergänzt
die vorhandenen Monitorbefehle für Uhrensimulation und LED-Test.

## Koordinaten, Masken und Licht

Der Ursprung liegt links oben, X wächst nach rechts und Y nach unten.
Ein Feld ist eine Einheit breit und hoch. Feld (1,1) wird an (0.5,0.25)
und (0.5,0.75) abgetastet. Zeile 8 bleibt grafisch nutzbar. Der Matrixtreiber
berechnet die Leitungstabelle aus Spalte, Zeile und LED-Rolle. `sSelection` friert
die letzte Zuordnung aus `cWordDisplay::select` ein. Aktionen haben Vorrang.
Die aus JSON erzeugten Zellindizes definieren die Wortgrenzen. Beim Fading
zeichnet die ausgehende Maske ausschließlich wegfallende Felder. Für jedes
Zielfeld interpoliert ein Shader beide Farben direkt mit Smoothstep.
Dadurch gibt es für jede gemeinsame LED genau einen Beitrag.

`sObject` kombiniert Mittelpunkt, Skalierung, Winkel im Uhrzeigersinn in
Radiant, Geometrie, Material, Opazität, Ebene und Sichtbarkeit. In der
Vorbereitung läuft zuerst der optionale Object Shader. Der Kern berechnet
inverse Transformation und umschließende achsenparallele Box einmal,
verwirft unsichtbare und singuläre Objekte und sortiert stabil nach Ebene.
Bei reiner Verschiebung entfallen Sinus, Kosinus und Skalierungsdivisionen.
Die Scanline prüft zuerst das Y-Intervall. Bei aufsteigenden X-Koordinaten
findet eine binäre Suche den ersten möglichen Treffer. Die Schleife endet
am rechten Rand der Box. Mehrere Abtastpunkte mit demselben X bleiben
erhalten. Unsortierte Positionen durchlaufen weiter die vollständige Prüfung.
Im lokalen Raum gilt die rechteckige Grundfläche. Eine optionale Funktion
liefert die zusätzliche Abdeckung zwischen null und eins. Beim Tropfen ist
das das Produkt zweier linearer Zeltfunktionen mit den Radien 1 und 0.5.
Am LED-Zentrum leuchtet eine LED, zwischen den Zentren wird das Licht verteilt.

Ein Fragment liefert ungewichtetes RGB und Alpha als Float32 in [0,1].
Die Farbwerte sind normierte LED-Ansteuerwerte. Die aktuelle Hardwarekorrektur
ist linear, Gamma ist identisch eins. Die Anwendung hat ein globales
Helligkeitslimit von 64/255 als Ausgangswert für die Grafik. Die gelbe
Startzeile ist zusätzlich auf 32/255 begrenzt. Der Kern multipliziert Alpha, Deckung
und Objektopazität zu a. Auf dem opaken Hintergrund gilt für Source Over
`src*a + dst*(1-a)`, für Addition `src*a + dst`. Die Kanäle werden begrenzt.
Der Backend-Schritt quantisiert einmal auf acht Bit. Eine spätere kalibrierte
Kennlinie gehört nur an diese Stelle.

Ein Bitmap kann als lokale Coverage-Funktion mit einer unveränderlichen
Grauwerttabelle realisiert werden. Glyphen können diese Geometrie und ein
gemeinsames Material teilen. Texte lassen sich durch relativ positionierte
Glyphen in derselben Szene aufbauen. Für ein größeres Display kann ein
Backend eigene Abtastpunkte, Kacheln und RGB565-Konvertierung bereitstellen.
Die Zahl der Zeilen, das Format und der Ausgabetakt gehören dem Aufrufer.

## Sommerregen

Der deterministische Xorshift-Generator steuert den Emissionszeitpunkt,
die Spalte und die Geschwindigkeit. Ein versetzter zusätzlicher Durchlauf
pro belegter Spalte sichert auch die untersten Wörter. Erst der geometrische
Treffer startet die 320-ms-Ausblendung des jeweiligen Feldes. Tropfen
durchlaufen weitere Zeilen. Die neue Wortmaske wird ab 35 Prozent der
Übergangsdauer sichtbar. Ein diagonaler, durch interpoliertes Value Noise
modulierter Schwellwert lässt die unteren und oberen LEDs zeitversetzt
wachsen. Ab 90 Prozent endet die Emission, Resttropfen verblassen bis
Sekunde zehn. Die Vorgaben stehen in `sConfiguration` und `sPalette`.

Zwei langsam wandernde Rauschfelder verändern das Licht. Eine einzelne
weiche Hüllkurve beleuchtet für 2,6 s höchstens ein freies Nachbarfeld
mit maximal 18 Prozent. So können sich Leuchthöfe nicht aufsummieren.
Alle 20 bis 40 s löst sich ein Tropfen. Die Bewegung folgt dem
semi-impliziten Euler-Verfahren mit 20 ms Schrittweite. Pro Aufruf werden
höchstens drei Schritte gerechnet. Bei größeren Lücken springt die
Phasenzeit vor. Die Kollisionsprüfung schneidet die Bewegungsstrecke mit
den Feldern unterhalb des Startfelds. Am ersten Treffer oder am Boden
bei Y=15.05 entstehen genau drei beschleunigte, ausblendende Partikel.
Der dichte Pool ersetzt ein gelöschtes Element durch das letzte. Iteration
erfolgt rückwärts, und die Renderreferenzen entstehen erst danach.

## Feuer

Im Regelbetrieb folgen Sommerregen, Feuer, Blockfall, Digital Rain,
bei freiem Fahrweg Battle for Time und danach Rainbow Wave aufeinander. Zum Prüfen des
Feuers die Simulation beispielsweise auf 15:55 stellen und **Feuer**
auswählen. Die Vorschau springt auf 15:59:55. Um 16:00 werden neben den
Uhrwörtern auch die Aktionswörter ausgetauscht.

Die [Feueranimation](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/fire.cpp)
berechnet zwei aufwärts wandernde Rauschfelder pro LED. Das langsamere
Feld lenkt die Flammen seitlich ab, das schnellere zerlegt die Spitzen.
Die Zeiten beziehen sich auf einen Übergang von zehn Sekunden.

| Zeit ab Start | Bild |
| --- | --- |
| 0–3,8 s | Feuer wächst von unten. Die alten Wörter glühen von unten nach oben hellgelb auf. |
| 3,8–5,75 s | Aus wegfallenden Buchstaben steigen einzelne Flammen auf. Gemeinsame Felder bleiben stehen. |
| 4,1–6,95 s | Kühlgraue Metallstücke gleiten zeitversetzt von links oder rechts in ihrer Zielzeile ein. |
| 6,3–8,35 s | Jedes Stück glüht erst nach dem Anhalten über Orange bis Hellgelb auf. |
| 6,2–10 s | Das Feuer sinkt ab. Die Schrift nimmt ihre endgültige Glühfarbe an. |

Die oberste Zeile glüht kräftig rot. Nach unten folgen Orange, Gelb
und warmes Weiß. Die Funktion `cFire::iron` bestimmt die stabilen Farben
für die Uhr, die Aktionswörter, den Monitor und das Überblenden.
In der Haltephase liegt die Intensität der Flammen bei höchstens
27 Prozent vor der globalen Helligkeitsbegrenzung. Nur die unteren drei
Zeilen tragen Feuer. Ein einzelner Funke steigt aus der Glut oder aus
einem Buchstaben auf. Nach dem ersten Funken beträgt der Abstand zwischen
zwei Starts 6,5 bis 15 Sekunden.

### Platinentest am 17. Dezember 2026

Auf dem MCXA346 mit 180 MHz und V6-Profil liefen drei Vorschauen,
darunter die Wechsel auf 15:00 und 16:00. Die erste Fassung benötigte
bis zu 1,27 ms für die Planung. Die endgültige Fassung fasst stationäre
Buchstaben in Wortmasken zusammen. Der Vergleich von 1.100 Bildern des
PC-Renderers vor und nach dieser Änderung ergab identische RGB-Bytes für
alle 450 LEDs.

Im 60-s-Messfenster der optimierten Fassung meldete die Grafikpipeline
keine verpassten Bilder, verspäteten Schritte, verspäteten DMA-Freigaben
oder ersetzten Ausgaben. Die Spitzenwerte lagen bei 0,767 ms für die
Planung, 0,593 ms für eine Zeile und 6,39 ms für die gesamte Grafikarbeit
eines Bildes. Die Ausgabe erreichte 500 Transfers pro 10 s bei laufender
Animation. In beiden Intervallen mit manuellem Wechsel der Simulationszeit
waren es jeweils 498. Beim Moduswechsel beginnt die Pipeline im nächsten
vollständigen Zeitfenster. Der Spitzenbedarf lag bei 38 von 96 Objekten
und einem Funken. Die Firmware mit Regenbogenstart belegt 153.852 Byte
Flash und 88.416 Byte statisches RAM. Die optische Prüfung auf der
vollständigen Leinwand steht aus.

## Blockfall – Game Over

Die Buchstaben der Zielzeit stehen schon vor dem Game Over als farbige
Steine im Feld. Beim Aufräumen behalten sie ihre Position. Ein Beispiel
ist der Wechsel von 08:55 auf 09:00 mit Variante 1. In der ersten Zeile
zerfallen die alten Wörter in ein gelbes Quadrat, eine grüne Treppe,
einen cyanfarbenen Balken und eine rote Treppe. Die neuen Wörter bleiben
beim Aufräumen in ihren Steinfarben sichtbar, bis die zweite Welle sie
in die reguläre Uhrpalette überführt.

### Aufbau und Ablauf

[Der Agent](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/block_fall.cpp)
implementiert `vTheme`. Der Manager fragt über `duration()` zunächst das
Zeitlimit und nach dem gescheiterten Einsetzen die tatsächliche Dauer ab.
Die anderen Themen verwenden weiterhin ihre eingestellte Übergangsdauer.
[Die Szenenplanung](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/block_scene.cpp)
nutzt die vorhandenen Objekte, Materialien und Mischfunktionen. Der
allgemeine Rasterizer, das Matrixmapping, die Helligkeitsbegrenzung und
die DMA-Ausgabe bleiben unverändert.

| Abschnitt | Verhalten |
| --- | --- |
| Bildung, etwa 2,5 s | Pro Schritt wird ein freier Buchstabe als Anker geprüft. Die 19 unterschiedlichen Ausrichtungen der sieben Formen konkurrieren um die beste Abdeckung desselben Wortes. Direkt wiederholte Farben erhalten einen Abzug. Neue Felder blenden ein, vereinzelte Restbuchstaben aus. |
| Beginn, etwa 3,8 s | Bis zu zwölf Wortfragmente starten zeitversetzt, driften seitlich und fallen. Die Aktualisierung läuft in umgekehrter Erzeugungsreihenfolge. Danach kommt je ein Stein von oben. |
| Erfolgsphase, etwa 5,1 s | Der Agent bewertet bis zu fünf Steinarten über mehrere Schritte. Ganze Zeilen blitzen weiß auf, verblassen und rutschen gemeinsam nach. |
| Kontrollverlust, etwa 5 bis 7 s | Höhere Geschwindigkeit und größere Zufallsanteile führen zu Lücken und hohen Stapeln. Die Platzierung belohnt Zielbuchstaben und hält den Fallweg zu noch fehlenden Buchstaben frei. Volle Reihen werden hier vermieden, damit die Zielsteine stehen bleiben. |
| Game Over, 1,6 s | Ein realer Einsetzversuch scheitert. Nach einer kurzen Pause dimmt eine Welle von unten alle übrigen Zellen und füllt freie Felder optisch. Die Zielzellen behalten die Farbe der eingerasteten Steine. |
| Aufräumen, 2,5 s | Von oben verschwinden die Fremdzellen. Die Zielsteine wechseln ohne Dunkelbild in die statische Wortfarbe. Erst nach dem Aufräumen blendet die Uhr den Schriftzug ein. |

Die Spiellogik trennt 225 Farbindizes von den Zeilenmasken für ruhende und
bewegte Steine. Jede Drehung und jeder einzelne Schritt eines schnellen
Falls prüft die Belegung. Ein anderer beweglicher Stein ist nur ein
vorübergehendes Hindernis. Die Strategie ermittelt die Landeposition aus
den Spaltenhöhen und prüft den Weg zur Startposition rückwärts. Ihre
Bewertung kombiniert vollständige Reihen, neue Hohlräume, summierte und
maximale Höhe, Differenzen der Nachbarspalten und Zufall. Eine späte
Folge senkrechter Balken auf dem höchsten Stapel begrenzt die Spielzeit.

Eine Simulationseinheit dauert 20 ms. Pro Aufruf werden höchstens zwei
Schritte ausgeführt. Pro Suchschritt wird eine Steinart geprüft. Die
grafische Interpolation verteilt die Abdeckung der gesamten Vierermaske
zwischen ihren zulässigen Positionen. Beide LEDs eines Buchstabens
verwenden dieselbe Abdeckung. Beim Zusammenrücken entsteht pro verbleibender
Zeile ein Objekt. Die Spielregeln laufen ausschließlich in der Simulation.

### Varianten und Parameter

[`blocks::Config`](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/block_fall.hpp)
ist über `animations.blocks().config` erreichbar. Zeitwerte sind in
Millisekunden, Geschwindigkeiten in Zellen pro Sekunde angegeben.

- `transform`, `opening`, `success`, `losing`, `gameOver`, `reveal` und
  `maximum` steuern die sechs Abschnitte und die harte Grenze von 25 s.
- `initialSpeed`, `maximumSpeed`, `horizontalSpeed`, `dropSpeed`, `spawn`,
  `minimumSpawn`, `activeLimit` und `rotation` bestimmen den Bewegungsablauf.
  `panicLead`, `ceilingLead` und `rushLead` beziehen sich auf das geplante Spielende.
- `skilled` und `reckless` legen die Bewertungsgewichte fest.
  `colors`, `overColor`, `overBrightness`, `interpolate`, `trail`, `flash`,
  `landingFlash`, `lineFlash`, `lineFade` und `collapse` steuern die Darstellung.
- `fixedSeed` von 1 bis 8 wählt je Zielzeit dieselbe geprüfte Variante.
  Bei 0 wählt die Uhr anhand der Laufzeit und des konfigurierten Seeds.

Der [Offline-Generator](../../tests/common/graphics/variants.cpp) simuliert
pro Zeitwechsel Kandidaten, bis acht mit mindestens einer erfolgreichen
Reihe und vollständig besetzter Zielmaske vorliegen. Die Firmware enthält
nur die 2.304 Startschlüssel (4.608 Byte). Alle Bewegungen und Kollisionen
werden auf der MCU berechnet. Nach Änderungen an Wortlayout, Strategie
oder spielrelevanten Parametern die Schlüssel neu erzeugen und prüfen.
Die Befehle laufen im Repository-Verzeichnis.

```sh
tests/common/graphics/variants.sh
tests/common/graphics/run.sh
```

Die geprüften Schlüssel gelten für den Wechsel aus dem unmittelbar
vorhergehenden Fünfminutenblock, auch über Mitternacht. Bei einem
manuellen Sprung über mehrere Blöcke verwendet der Manager für diesen
Wechsel das sanfte Überblenden. Der Vorschau-Befehl `blocks` startet
immer mit dem passenden Vorgänger. Bei sehr großen Ausführungslücken
bleibt das Zeitlimit wirksam, auch wenn die Simulation Schritte verliert.

### PC-Abnahme am 21. Dezember 2026

Alle 288 Wechsel mit je acht Varianten endeten durch einen blockierten
Start. Jede Zielzelle war im logischen Feld belegt und behielt während
der ersten Welle ihre Steinfarbe. Der letzte Frame stimmte an allen
450 Abtastpunkten mit der Zielanzeige überein. Laufzeit 20,40 bis
22,42 Sekunden. 192 Partien enthielten Mehrfachreihen, davon 56 durch
einen senkrechten I-Stein. Ein Beispiel für eine Doppelreihe ist der
Wechsel 15:15 auf 15:20 mit Variante 1.

Die [Tests](../../tests/common/graphics/blocks.cpp) prüfen zusätzlich
Geometrie, Kollisionen, belegte Zellzahl, Abbruch, Neustart, reproduzierbare
Wiederholung und Vorschau mit 20 bzw. 33 ms zwischen den Bildern.
AddressSanitizer und UndefinedBehaviorSanitizer meldeten keine Fehler.
Alle 29 Monitortests bestanden.

Auf dem MCXA346 belegt der Agent 1.964 Byte innerhalb der reservierten
32 KiB User-Memory. Pipeline und Wortauswahl belegen einschließlich
Battle for Time, Patrouillen, fallenden Hintergrundobjekten und Rainbow
Wave zusammen 30.328 Byte.
Die Laufzeit verwendet feste Felder und den vorhandenen Szenenpool.
Die V6-Builds benötigen 192.244 Byte Flash mit Startsequenz und 192.220
Byte ohne Startsequenz. Beide belegen 88.368 Byte statisches RAM.
Die PC-Videos sind mit 50 Bildern pro Sekunde gerendert.

### Test auf dem MCXA346 am 21. Dezember 2026

LinkServer bestätigte den Flash-Inhalt der V6-Inbetriebnahmeversion.
Nach dem Reset meldete die Platine eine gültige RTC-Zeit und nach
20,6 Sekunden den Regelbetrieb. Die Auswahl im Monitor startete die
Vorschau bei 09:49:55. Der Übergang begann um 09:50:00, die Halteanimation
war um 09:50:21 aktiv. **Zum Regelbetrieb** beendete die Simulation.

In diesem Durchlauf lagen die gemeldeten CPU-Mittelwerte während des
Übergangs bei 14,1 bis 16,6 Prozent. Die Zähler für verpasste Ticks,
Budgetüberschreitungen und verworfene Hauptframes blieben bei null.
Stromaufnahme und Farbwiedergabe der LEDs wurden dabei nicht gemessen.

## Digital Rain

Der [Animationsagent](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/digital_rain.cpp)
zeichnet die Wortebene als ein Objekt und jede Spur als ein weiteres Objekt
im vorhandenen Szenenpool. Der Shader nutzt die lokale Position und
`pointCoverage` für den hellen Kopf. Der Schweif verläuft über drei Grüntöne
ins Transparente. Die Abtastung der beiden LEDs pro Buchstabe, die
Helligkeitsbegrenzung und der DMA-Pfad bleiben unverändert.

Die [Einstellungen](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/digital_rain.hpp)
liegen in `animations.digitalRain().config`. Vor dem Wechsel setzen.

| Parameter | Standard | Wirkung |
| --- | --- | --- |
| `durationMs`, `finalFrameMs` | 20.000, 40 ms | Gesamtdauer einschließlich des abschließenden Zielbildes, beim Übersetzen festgelegt |
| `whiteMs`, `colorMs` | 500, 600 ms | Alte Wörter nach Weiß, neue Wörter zurück in die Uhrpalette |
| `staggerMs` | 2.000 ms | Maximaler Startversatz ab Ende der Weißphase |
| `speedMin`, `speedMax` | 5, 10 Felder/s | Zufällige Fallgeschwindigkeit, zum Ende hin bevorzugt schnellere Spuren |
| `tailMin`, `tailMax` | 3, 7 Felder | Länge des zusammenhängenden Schweifs |
| `gapMinMs`, `gapMaxMs` | 1.350, 2.600 ms | Startabstand je Spalte, längere Pausen bei Vorsprung |
| `dimmest` | 205 von 255 | Untergrenze der zufälligen Helligkeit |
| `passes`, `changeMs` | 5, 160 ms | Wirksame Treffer pro Zelle und Dauer jedes Helligkeitsschritts |
| `taperMs` | 480 ms | Zeitfenster für zunehmend seltene Starts nach vollständiger Abdeckung |

Der Kopf beginnt bei Y = −0,5. Beim Durchqueren jeder Zellmitte speichert
der Agent den logischen Trefferzeitpunkt. Jede Spur merkt sich die nächste
offene Zeile. So bleiben auch beim Überspringen mehrerer Felder alle Treffer
erhalten. Jede Zelle hält die fünf frühesten Zeiten sortiert, auch wenn
schnelle Köpfe langsamere überholen. Die Summe der fünf geglätteten
Helligkeitsschritte ergibt den Fortschritt. Gemeinsame Buchstaben bleiben
auf der Wortebene weiß. Die übrigen werden je nach alter und neuer Maske
aus- oder eingeblendet. Der Hintergrund bleibt auf dieser Ebene schwarz.

Erst der Austritt des Kopfes bei Y = 15 zählt für die Spalte. Der Agent
begrenzt die Startabstände so, dass auch in der zuletzt gestarteten Spalte
fünf vollständige Durchläufe Platz haben. Weitere Spuren starten nur, wenn
ihr Schweif und die letzte Helligkeitsänderung vor dem Farbwechsel fertig
sind. Nach fünf Durchläufen in allen Spalten sinkt die Wahrscheinlichkeit
für Starts nahe dieser Grenze. Bei 19.360 ms beginnt der 600 ms lange
Farbwechsel. Die letzten 40 ms zeigen das exakte Zielbild. Danach beginnt
der Schriftzug dunkel zu pulsieren. Die fünf Sekunden Vorlauf im Monitor
kommen zur Übergangsdauer hinzu.

Der Agent reserviert 4.052 Byte auf dem MCXA346. Maximal sechs Spuren je
Spalte belegen zusammen mit der Wortebene höchstens 91 der 96 Objekte.
Der Wert `passes` bestimmt die Größe der Trefferhistorie beim Übersetzen.
Pro Aktualisierung werden maximal zwölf Starttermine nachgeholt. Bei
größeren Lücken folgen ausstehende Termine in den nächsten Grafikzyklen.
Abbruch und Themenwechsel leeren den Spurenpool.

Die [PC-Tests](../../tests/common/graphics/digital_rain.cpp) ergaben für
alle 288 Wechsel mit Standardparametern genau 20 s, sechs bis neun
vollständige Durchläufe je Spalte und maximal 31 gleichzeitig aktive
Spuren. Das letzte Übergangsbild und das erste Haltebild stimmen an allen
450 LED-Positionen mit der Zielanzeige überein. Ein Vergleich bei 5 und
50 Hz sowie ein Test mit 100 Feldern/s prüfen die Zähler unabhängig vom
Zeichentakt.

### Hardwaretest der 20-Sekunden-Version am 21. Dezember 2026

LinkServer bestätigte den Flash-Inhalt der Inbetriebnahmeversion. Beim
Wechsel auf 04:55 meldete die Uhr bis zu 31 gleichzeitige Spuren und ab
Sekunde 20 die Halteanimation. In Sekunde 21 leuchteten alle 30 LEDs des
Schriftzugs im Monitor grün. Anschließend lief die Uhr wieder mit der RTC.

Der höchste CPU-Mittelwert eines Messfensters betrug 20,0 %, die
Scheduler-Spitze 86,9 %. Bei 180 MHz benötigte die Szenenplanung maximal
151 µs, eine Zeile 236 µs und die gesamte Grafikarbeit eines Bildes
3,23 ms. Die Zähler für verpasste Ticks, Budgetüberschreitungen,
ausgelassene Bilder, verspätete Zeilen und DMA-Verzögerungen blieben null.

### Lastvergleich der ursprünglichen, dichteren Version am 21. Dezember 2026

Im Monitor startete die Auswahl bei 03:24:55 und wechselte um 03:25:00
in den Regen. Für den Lastvergleich lief vor und nach der Optimierung
derselbe Wechsel auf 13:20 mit 57 gleichzeitigen Spuren. Die Prozentwerte
sind die jeweils höchsten gemeldeten Messfenster des Testlaufs. Die
Grafikzeiten sind Maxima der kumulierten Zähler bei 180 MHz.

| Messgröße | Vorher | Nachher |
| --- | ---: | ---: |
| Höchster CPU-Mittelwert | 41,1 % | 25,1 % |
| Scheduler-Spitze | 110,3 % | 80,9 % |
| Szenenplanung | 799 µs | 309 µs |
| Einzelne Zeile | 602 µs | 324 µs |
| Grafikarbeit je 20-ms-Bild | 8,09 ms | 4,39 ms |

Die optimierte Firmware meldete keine verpassten Ticks, Budgetverletzungen,
verspäteten Zeilen oder DMA-Verzögerungen. Die beiden PC-Läufe von 08:55
auf 09:00 ergaben für 600 Bilder identische RGB-Daten. Die Messung erfasst
die Firmware und die Ausgabetermine. Die optische Wirkung auf der realen
Matrix wurde nicht vermessen.

## Gemeinsame Halteanimation für Digital Rain und Blockfall

Nach dem Übergang wartet die Uhr 10 bis 20 Sekunden. Anschließend fallen
ein bis vier Objekte hinter den Wörtern von oben nach unten. Der Abstand
zwischen zwei Gruppenstarts wird jedes Mal neu zwischen 10 und 20 Sekunden
ausgelost. Bei Digital Rain zieht jeder grüne Buchstabe einen zwei Zeilen
langen Schweif hinter sich her. Der Kopf behält sein Grün. Die beiden
nachlaufenden Buchstaben wechseln weich über die dunkleren Grüntöne der
Übergangsanimation bis zum vollständigen Verlöschen. Der Schweif läuft
auch nach Austritt des Kopfes am unteren Rand weiter. Blockfall verwendet
die sieben vorhandenen Viererformen mit zufälliger Drehung und der jeweiligen
Steinfarbe. Die Objekte verlassen die Matrix unten vollständig.

Der [Hintergrund](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/falling_background.cpp)
belegt 184 Byte auf dem MCXA346 und höchstens vier Szenenobjekte. Die
Fallspuren überlappen sich nicht. Die Objekte einer Gruppe starten um bis
zu 600 ms versetzt und brauchen je Zeile 160 bis 240 ms. Die Bewegung
läuft in absoluten Zeitkoordinaten über alle 15 Zeilen. Nur beim Zeichnen
blendet der Shader Zeile 8 aus. Die normale Wortebene verdeckt den
Hintergrund. Die Farben werden vor der globalen Helligkeits- und
Strombegrenzung mit 0,60 multipliziert.

In den letzten sieben Sekunden vor dem Wortwechsel startet keine Gruppe
mehr. Damit können die letzten Steine aus dem Bild fallen, bevor die
Pulswelle abblendet. Ein Moduswechsel verwirft die aktuelle Gruppe.
Bei aktiven Grafikmessungen meldet der Monitor mit `falling` den
Startzeitpunkt, das Thema und die Anzahl. Null markiert das Ende.

Die [PC-Tests](../../tests/common/graphics/falling.cpp) vergleichen
Uhrwörter, Aktionswörter und beide LED-Reihen des Logos mit der ruhigen
Anzeige. Sie prüfen alle vier Gruppengrößen, die Abstände, die maximale
Helligkeit, die Durchlaufzeit über die verdeckte Zeile, die beiden
Helligkeitsstufen des Schweifs in der letzten Zeile und den Abbruch.

Beim Test auf dem MCXA346 am 21. Dezember 2026 meldete der Monitor für
Digital Rain zwei und vier Buchstaben im Abstand von 10,66 Sekunden.
Bei Blockfall starteten zwei Gruppen mit je vier Steinen im Abstand von
13,04 Sekunden. In beiden Haltephasen lag die gemeldete CPU-Last im Mittel
bei rund 12,1 %. Die Zähler für verpasste Ticks und Budgetüberschreitungen
blieben bei null. Danach lief die Uhr wieder mit der RTC. Die optische
Prüfung erfolgte anhand der PC-Vorschauen.

Beim anschließenden Test mit kurzem Schweif meldete die Uhr zwei und vier
Matrixbuchstaben im Abstand von 13,14 Sekunden. Die CPU-Last der Haltephase
betrug im Mittel 12,0 %. Der Monitor meldete keine verpassten Ticks oder
Budgetüberschreitungen. Die Uhr kehrte in den RTC-Regelbetrieb zurück.
Am PC blieben alle 30 LEDs der mittleren Zeile über 4.500 Bilder identisch
zur vorherigen Version. Auch der Vergleich der Blockfall-Vorschau ergab
identische RGB-Werte.

## Battle for Time

Im Luna-Monitor **Battle for Time** wählen (Modus 6, `battle`). Zum
Beispiel zeigt die Vorschau bei einer Ausgangszeit von 09:20 zunächst
09:24:55. Der Wechsel auf 09:25 umfasst 30 alte und 32 neue Buchstaben.
Bei belegten Zeilen 14 oder 15 springt die Vorschau zum nächsten geeigneten
Fünfminutenblock. Die dafür generierte Tabelle berücksichtigt auch die
Aktionswörter. Im Regelbetrieb bleibt die echte Zeit maßgeblich. Sind die
Fahrspuren im alten oder neuen Bild belegt, überspringt die Uhr das Thema.

Der [Planer](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/battle.cpp)
beginnt fünf Sekunden vor dem Wechsel. Pro Grafikbild verarbeitet er einen
Abschnitt oder prüft bis zu drei Geschosse. Er reserviert zuerst alle
Zielzellen. In zwei Abschnitten zerstört der Verteidiger die alten Wörter
einschließlich der gemeinsamen Buchstaben. In den bereits freien Bereich
fliegt die erste Staffel ein. Sie wechselt gemeinsam die Richtung und
sinkt stufenweise ab. Der Verteidiger weicht dem Beschuss aus und schießt
aus einer Nachbarspur zurück.

Die bleibenden Schiffe besetzen die oberen Ziele zuerst. Wenn ein Anflug
von oben durch ein schwebendes Schiff versperrt ist, fliegt die nächste
Reihe von den Seiten ein. Der Planer prüft die Schusslinien über die
gesamte Flugzeit und kontrolliert abschließend beide Wortmasken. Gewinnt
die Flotte, feuert das letzte aktive Schiff aus der untersten Zielreihe
auf das Fahrzeug. Andernfalls fährt das Fahrzeug nach dem letzten Treffer
seitlich hinaus. Die weißen Schiffe nehmen die Zielfarben an.

Die [Einstellungen](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/battle.hpp)
stehen in `animations.battle().config`. Vor der Planung setzen.
`victoryPercent` gibt die Siegchance des Fahrzeugs an (Standard 50).
`fixedSeed` ungleich null ermöglicht die Wiederholung. Die Vorgaben sind
18.600 ms Zieldauer, höchstens 20.000 ms, drei Versuche und insgesamt
200 Planungsschritte. Ein vereinfachter Versuch reduziert die Zahl der
Begleitschiffe und verzichtet auf den Fehlschuss. Ohne rechtzeitig
geprüften Plan wählt der Regelbetrieb ein anderes Thema. Eine erzwungene
Vorschau wechselt in diesem Fall zum sanften Überblenden.

Die [Wiedergabe](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/battle_scene.cpp)
wertet Bewegungen und Treffer zur absoluten Animationszeit aus. Der
Agent belegt auf dem MCXA346 3.056 Byte für Zustand, Konfiguration und
Plan mit bis zu 84 Buchstaben und Schiffen, 96 Schussereignissen und
180 Wegpunkten. Die Darstellung nutzt den vorhandenen Szenenpool,
Rasterizer und Ausgabepfad. Beim Wechsel in die Halteanimation und beim
Abbruch werden die Planlisten freigegeben.

Die [PC-Tests](../../tests/common/graphics/battle.cpp) prüfen alle 288
Wechsel. Für 212 geeignete Paare wurden je 32 Pläne mit abwechselnd
erzwungenem Sieger geprüft. Alle 6.784 Pläne waren gültig und brauchten
höchstens 57 Planungsschritte. Weitere Tests prüfen acht Ziele in einer
Spalte, beide LED-Hälften aller Felder zu Beginn und Ende, ausgelassene
Bilder, feste Seeds, Abbruch, Zeitlimit und Ausweichanimation.

### Platinentest am 21. Dezember 2026

LinkServer bestätigte den Flash-Inhalt der V6-Inbetriebnahmeversion.
Der aktualisierte Monitor startete die Vorschau bei 09:24:55. Um 09:25:00
begann die Schlacht. In Sekunde 19 meldete die Uhr die Halteanimation
mit der Schriftzugfarbe Cyan. Anschließend wurde der RTC-Regelbetrieb
wiederhergestellt.

Während des sichtbaren Übergangs meldete der Monitor 10,3 bis 13,9 %
CPU-Mittelwert je Messfenster und eine Scheduler-Spitze von 79,2 %.
Einschließlich Vorlauf lag der höchste CPU-Mittelwert bei 14,0 %.
Die Grafikstatistik erfasste bis zu 34 Objekte und seit dem Start
höchstens 26.490 Takte für einen Simulationsschritt (147 µs bei 180 MHz).
Keine verpassten Ticks, Budgetverletzungen, verlorenen Bilder, verspäteten
Zeilen oder DMA-Verzögerungen. Die optische Prüfung beider Ausgänge
erfolgte an den mit dem PC-Rasterizer erzeugten Vorschauen.

### Patrouillen nach der Schlacht

Nach beiden Spielausgängen bleibt die Wortanzeige stehen. Bei aktivierter
Halteanimation und zwei freien unteren Zeilen plant der
[Patrouillenplaner](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/battle_patrol.cpp)
die gesamte verbleibende Zeit bis zum nächsten Wortwechsel. Die Uhr
ermittelt diese Zeit beim ersten Haltebild aus der RTC oder der Simulation
und berücksichtigt die tatsächlich verstrichene Übergangszeit. Bei einem
18,6 Sekunden langen Übergang ab der Minutengrenze bleiben 281,4 Sekunden.

Die Vorgaben in `animations.battle().holdConfig` gelten pro Haltephase.

| Ereignis | Anzahl | Gewichte in Prozent | Dauer |
|---|---|---|---|
| Bodenfahrt | 3, 4, 5 oder 6 | 5, 20, 55, 20 | 4–7 s |
| Schiffsbesuch | 1, 2 oder 3 | 20, 60, 20 | 4–7 s |
| Begegnung | 0 oder 1 | 50, 50 | 6–10 s |

Eine Begegnung zählt als eine Fahrt und ein Besuch. Die Fahrten liegen
in gleich großen Zeitfenstern mit bis zu 7,6 Sekunden zufälliger
Abweichung von der Mitte. Einzelne Besuche nutzen freie Lücken. Zwischen
zwei Ereignissen bleiben mindestens zehn Sekunden Ruhe, vor und nach
der gesamten Folge jeweils mindestens fünf Sekunden. Für reproduzierbare
Tests kann `holdConfig.fixedSeed` auf einen Wert ungleich null gesetzt werden.

Die Haltephase verwendet die Wegpunkte, Schiffs- und Schusslisten der
beendeten Schlacht erneut. Die Planung prüft achsenparallele Wege zwischen
Zellmitten, freie Schusskorridore, bis zu drei Fehlschüsse und den Treffer.
Die Shader schützen zusätzlich die Wortmaske samt mittlerem Schriftzug.
Nur während eines Ereignisses belegt die Patrouille Szenenobjekte.
Ein Moduswechsel oder der nächste Übergang verwirft den Plan.

Der Monitor meldet mit `patrol` den fertigen Plan und jeden Aktivitätswechsel.
`current` bezeichnet die laufende Aktivität. `next` ist der Start des
aktuellen oder nächsten Ereignisses in Millisekunden ab dem ersten
Haltebild und danach null. Ein neuer Versuch behält die ausgelosten
Anzahlen bei. Bei belegten Fahrspuren, ungeeigneten Zeitfenstern, fehlendem
sicherem Weg oder ausgeschöpftem Budget meldet die Uhr den Grund und
zeigt die ruhige Uhr. Voreingestellt sind acht Versuche und insgesamt
100 Planungsschritte, höchstens einer pro Bild.

Die [PC-Tests](../../tests/common/graphics/patrol.cpp) ergaben für 54.272
reguläre Haltephasen keinen Planungsfehler. 27.047 Phasen (49,84 %)
enthielten eine Begegnung. Im Mittel blieben 87,00 % der Zeit ruhig.
Der aufwendigste Plan benötigte 27 Schritte. Weitere Tests prüfen
unzulässige Masken, zu kurze Zeitfenster, Budgetgrenzen, Abbruch während
eines Schusses und bei 50 Bildern pro Sekunde die geschützten LEDs für
beide Spielausgänge. Bei gleichem Seed stimmen auch nach ausgelassenen
Bildern alle 450 LED-Werte überein. AddressSanitizer, LeakSanitizer und
UndefinedBehaviorSanitizer meldeten keine Fehler.

### Patrouillentest auf dem MCXA346 am 21. Dezember 2026

LinkServer bestätigte den Flash-Inhalt der Inbetriebnahmeversion. Für
09:25 erstellte die Uhr in acht Schritten einen Plan über 281,4 Sekunden.
Der Monitor meldete vier einzelne Fahrten, einen einzelnen Besuch und
zuletzt eine Begegnung von rund 7,2 Sekunden. Damit waren alle fünf
Fahrten und beide Besuche abgeschlossen. Die letzten rund 30 Sekunden
blieben frei.

Die ab 09:25:40 abgefragten CPU-Mittelwerte lagen im Schnitt bei 11,9 %
in Ruhe und 12,3 % während der Begegnung. Die Zuordnung zu den einzelnen
Ereignissen ist wegen der Messfenster näherungsweise. In der Ruhephase
vor der ersten Fahrt erreichte ein Scheduler-Tick 1,16 ms. Der Monitor
erlaubt keine eindeutige Zuordnung dieser Spitze zu einer Aufgabe.
Bis nach der Rückkehr zum RTC-Regelbetrieb blieben die Zähler für
verpasste Ticks, Budgetüberschreitungen, verlorene Bilder, verspätete
Zeilen und DMA-Verzögerungen bei null. Die Simulation erreichte 09:30
und wurde anschließend beendet. Die optische Prüfung erfolgte am PC.

## Rainbow Wave

Im Luna-Monitor **Rainbow Wave** wählen (Modus 7, `rainbow-wave`).
Jeder Fünfminutenwechsel ist zulässig. Der separate LED-Test mit
vollflächigem Regenbogen bleibt unverändert.

Der [Shader](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/rainbow_wave.cpp)
verwendet ein bildfüllendes Objekt und die vorhandenen Wortmasken. Er teilt
sich mit dem übrigen Bild die zeilenweise Rasterung und die globale
Helligkeitsbegrenzung. Der Kreisbogen zieht in zwölf Sekunden von unten
rechts nach oben links. Seine Spitze überquert die Diagonale in acht
Sekunden. Auf der Bewegungsachse dauert der lokale Wechsel vier Sekunden.

Die Koordinaten `u = 28 - x - y` und `v = y - x` drehen das Raster und
skalieren die Abstände mit √2. Die gesamte Diagonale einschließlich der
Feldränder misst in diesen Koordinaten 30 Einheiten. Der Innenradius
beträgt 30, der mittlere Radius 37 und der Außenradius 44 Einheiten.
Keine sichtbare Sehne ist länger als der Innenradius. Damit ist der
sichtbare Winkel jeder Farbe höchstens 60°. Der Kreismittelpunkt bleibt
außerhalb der Matrix. Nur die Matrixränder begrenzen den Bogen.

Beide LED-Hälften jedes Wortes erhalten ihre Farbe aus der jeweiligen
Höhe auf einer Skala mit 30 Positionen. Der Verlauf reicht von Rot oben
über Gelb, Grün und Cyan bis Violett unten und schließt die Aktionswörter
ein. Die mittlere Zeile steht während des Wechsels vollständig der Welle
zur Verfügung. Auch gemeinsame Buchstaben werden neu aufgebaut.

Alle 220 ms löst sich am Innenrand ein Glitzerpunkt. Die bis zu drei
gleichzeitig aktiven Punkte fliegen nach hinten und erlöschen innerhalb
von 600 ms. Sie sparen die Zielwörter aus. Die Position ergibt sich aus
dem Emissionszeitpunkt und einer festen Folge von Winkeln. Zufallswerte,
zusätzliche Szenenobjekte und zwischengespeicherte Bilder entfallen.

Hinter der Welle beginnt auf freien Feldern bereits das Hintergrundlicht.
Seine Farbphase läuft beim Wechsel in die Haltephase weiter und wiederholt
sich nach 20 Sekunden. Von Zeile 11 bis 15 liegen die Spitzen bei 1,5 %,
3,75 %, 6 %, 9 % und 15 % vor der gemeinsamen Ausgabe. Bei maximal 64
pro Kanal entspricht das gerundet 1, 2, 4, 6 und 10 Helligkeitsstufen.
Zeit- und Aktionswörter behalten ihre regulären Farben auf beiden LEDs.

Die [Einstellungen](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/rainbow_wave.hpp)
liegen in `animations.rainbowWave().config`. Vor dem Wechsel setzen.

| Parameter | Bedeutung |
| --- | --- |
| `transitionMs`, `localMs`, `holdPeriodMs` | Gesamtdauer, lokale Dauer auf der Bewegungsachse und Farbzyklus in Millisekunden |
| `direction` | Ziel der Bewegung für beide Phasen, standardmäßig oben links |
| `bandWidth`, `palette`, `intensity` | Anteil des lokalen Zeitfensters für den Farbverlauf, sieben RGB-Stützfarben und Helligkeit der Welle |
| `fadeOut`, `fadeIn` | Beginn und Ende der beiden Smoothstep-Kurven im Bereich 0 bis 1 |
| `glitter` | Intensität der Glitzerpunkte von 0 bis 1, bei 0 ausgeschaltet |
| `holdRows`, `holdMax`, `holdCurve` | Zeilenzahl, maximale Helligkeit und relative Faktoren von unten nach oben |

Die [PC-Tests](../../tests/common/graphics/rainbow_wave.cpp) prüfen alle
288 Zeitwechsel einschließlich Mitternacht, beide LED-Rollen, die
Geometrie des Kreisbogens, alle 225 Felder, den Schutz der Zielwörter vor
Glitzer, den Übergang in die Haltephase und die Periodengrenze.
Das Thema belegt 648 Byte auf dem MCXA346.

### Start und Kreisbogen auf dem MCXA346 am 21. Dezember 2026

LinkServer verifizierte das Inbetriebnahme-Image. Der Monitor meldete
die Phasen 6, 7, 8 und 0. Die ersten Meldungen der Welle und der
RTC-Haltephase trugen MCU-Laufzeiten von 2.003 und 14.003 ms.
Beim Start betrug die höchste gemeldete Scheduler-Last 58,1 %.

Die anschließende Simulation wechselte um 09:25:00 zur Welle und um
09:25:12 zur Haltephase. Die RGB565-Werte des Monitors stimmten auf
allen sechs belegten Zeilen mit dem vertikalen Spektrum überein.
Nach dem vollständigen Farbzyklus kehrte die Uhr zur RTC zurück.

| Phase | CPU-Mittel | Scheduler-Mittel | Scheduler-Spitze |
| --- | ---: | ---: | ---: |
| Übergang | 19,0 % | 14,8 % | 97,4 % |
| Haltephase | 16,3 % | 12,2 % | 78,7 % |

Die sechs bzw. zehn Messfenster von rund zwei Sekunden können
Phasengrenzen überschneiden. Im Bereich zwischen Countdown und Welle
erreichte der Scheduler kurz 97,5 %, der CPU-Spitzenwert 100 %.
Die längste Rasterzeile seit dem Reset benötigte 61.502 Takte
(342 µs bei 180 MHz). Die Messwerte erlauben keine eindeutige
Zuordnung der Systemspitze zu einer einzelnen Aufgabe.

Zwischen 30 und 60 Sekunden Laufzeit wurden 1.500 Ausgaben abgeschlossen.
Die Zähler für verpasste Ticks, Budgetüberschreitungen, verspätete Zeilen,
DMA-Verzögerungen und ersetzte Bilder blieben bei null. Die optische
Prüfung erfolgte an der PC-Vorschau.

### Messung der früheren Halbkreisversion mit Glitzer am 21. Dezember 2026

LinkServer verifizierte das Inbetriebnahme-Image auf dem MCXA346.
Die Vorschau wechselte um 09:25:00 vom Countdown zum Halbkreis und um
09:25:12 zur Haltephase. Nach einem vollständigen Farbzyklus kehrte die
Uhr um 09:25:33 zur gültigen Hardware-RTC zurück.

| Phase | CPU-Mittel | Scheduler-Mittel | Scheduler-Spitze |
| --- | ---: | ---: | ---: |
| Halbkreis mit Glitzer | 18,55 % | 14,63 % | 78,9 % |
| Haltephase | 15,65 % | 11,69 % | 73,1 % |

Die sechs bzw. zehn Messfenster von rund zwei Sekunden erfassen das
gesamte System und können Phasengrenzen überschneiden. Der Grafikzähler
stieg in 30 Sekunden um 1.500 abgeschlossene Ausgaben. Es gab keine
verpassten Ticks, Budgetüberschreitungen, verspäteten Zeilen oder
DMA-Freigaben und keine ersetzten Bilder. Die optische Prüfung erfolgte
an der PC-Vorschau.

### Messung der ersten, geraden Welle am 21. Dezember 2026

LinkServer bestätigte den Flash-Inhalt der Inbetriebnahmeversion.
Die Simulation startete um 09:24:55. Der Monitor meldete um 09:25:00
den Übergang und um 09:25:10 die Haltephase. Der Test lief bis 09:25:33
und schaltete anschließend zurück zur gültigen Hardware-RTC.

| Phase | CPU-Mittel | Scheduler-Mittel | Scheduler-Spitze |
| --- | ---: | ---: | ---: |
| Übergang | 14,9 % | 10,8 % | 71,8 % |
| Haltephase | 15,8 % | 11,7 % | 73,1 % |

Die Angaben betreffen das gesamte System. Jede neue Monitorprobe zählt
einmal. Die Zuordnung zu den Phasen ist wegen der rund zwei Sekunden
langen Messfenster näherungsweise. In drei aufeinanderfolgenden Intervallen
von je zehn Sekunden schloss die Uhr jeweils 500 Ausgaben ab. Es gab
keine verpassten Ticks, Budgetüberschreitungen, verspäteten Zeilen oder
DMA-Freigaben und keine ersetzten Bilder. Die optische Prüfung erfolgte
an der PC-Vorschau.

## Ablauf und Pufferbesitz

Die RTC läuft im bisherigen Luna-Programm. Der 1-kHz-Timer aktualisiert die
monotone Systemzeit. Der FastRun-Callback im Schedulerthread macht höchstens
einen Arbeitsschritt je aktuellem Tick. Nach einem Moduswechsel beginnt die
Pipeline am nächsten vollständigen Zeitfenster.

| Tick | Arbeit |
| --- | --- |
| 1 | Backbuffer reservieren, Wortauswahl einfrieren, Simulation |
| 2 | Object Shader, Geometrie, Sichtbarkeit und Ebenen vorbereiten |
| 3–17 | Je eine logische Zeile mit 30 Abtastpunkten berechnen und codieren |
| 18–19 | Reserve für bis zu zwei verzögerte Schritte |
| 20 | Vollständigen Frame veröffentlichen oder unfertigen verwerfen |

Die drei Drahtpuffer wechseln zwischen FREE, RENDERING, READY und
TRANSMITTING. Die kurze Sperre schützt nur die Übergaben. Beim Veröffentlichen
ersetzt der jüngste vollständige Frame einen noch wartenden. Der Worker
behält seinen Puffer bis nach dem synchronen Zephyr-Aufruf `spi_write_dt`
und der Resetpause. NXP eDMA bedient TX und RX parallel zur nächsten
Bildberechnung. Nach einem fehlgeschlagenen Drahttransfer bleiben Bus
und Frontpuffer bis zum Reset gesperrt. Der Treiber kann bei einem Timeout
nicht garantieren, dass beide Kanäle sicher angehalten haben.

Die Wortauswahl liefert ausschließlich Zellzuordnungen und Wortmasken.
Startsequenz, Regenbogen und Uhr verwenden dieselbe Grafikpipeline. Der
Regenbogen berechnet die 29 Diagonalfarben und die Zeitanteile des
Feuer-Shaders einmal pro Bild. Die individuelle Flammenfarbe entsteht in
der jeweiligen Scanline. Beim Moduswechsel verwirft die Pipeline einen
angefangenen Backbuffer und beginnt im nächsten vollständigen Fenster.
Ein laufender Transfer wird niemals überschrieben. Beim Shutdown ersetzt ein
Schwarzbild einen eventuell wartenden Frame. Der Drahtpfad wird nur gebucht,
wenn die bestehende Stromgrenze alle 450 Pixel zulässt (9 A bei 20 mA).

## Messungen und Abnahme am 16. Dezember 2026

MCXA346, 180 MHz, Float32 mit Hardware-FPU und Zephyr 4.4.1.
Die Werte stammen aus dem Build mit Regenbogenstart und V6-Profil.
Der Linker und der MCU-Monitor weisen 245.760 Byte nutzbares SRAM aus
(240 KiB). Die Konfiguration des 1-kHz-Timers und die RTC-Treiber blieben
unverändert.

| Speicher | Byte |
| --- | ---: |
| Flash / statisches RAM, normale Uhr | 149.188 / 88.392 |
| Flash / statisches RAM, Regenbogenstart | 149.236 / 88.400 |
| Reserviertes User-Memory, im statischen RAM enthalten | 32.768 |
| Davon Display / Pipeline einschließlich Szene | 7.976 / 18.840 |
| Backend einschließlich drei Drahtpuffern | 18.792 |
| Davon drei Drahtpuffer à 5.400 Byte | 16.200 |
| Freier Heap laut Monitor während der Grafikmessung | 150.108 |

Die Anzeige wechselte vom Regenbogen zur Uhr, dann von simulierter Zeit
15:55 auf 16:00 und nach der Messung zurück zur Uhr und zum Regenbogen.
Die Zähler stammen aus dem lokalen Monitor unter `/api/v1/logs`. Der
erste und letzte Datensatz der 60-s-Messung zeigen 7 bzw. 3.007 berechnete
und 6 bzw. 3.006 abgeschlossene Ausgaben. Ein Frame befand sich jeweils
in Übertragung. In jedem der sechs 10-s-Intervalle wurden 500 Transfers
abgeschlossen. Es gab keine verpasste Grafik-Deadline, verspätete Phase,
verspätete DMA-Freigabe oder ersetzte READY-Ausgabe. Die höchsten
Poolbelegungen betrugen 35 von 96 Objekten und 27 von 48 Partikeln.
Der erste Probelauf hatte beim Moduswechsel ein angebrochenes Fenster
mitgezählt. Seit der Synchronisierung auf Tick 1 tritt das nicht mehr auf.

| Abschnitt | Mittel | Maximum |
| --- | ---: | ---: |
| Simulation | 22,3 µs | 126,3 µs |
| Planung | 129,4 µs | 474,7 µs |
| Eine Zeile mit Codierung | 73,3 µs | 313,8 µs |
| Summe der Grafikarbeit je Frame | 1,257 ms | 2,490 ms |
| SPI-Aufruf einschließlich DMA, ohne Resetpause | 13,913 ms | 14,065 ms |

`WORD_CLOCK_METRICS` ist standardmäßig aktiv. Mit
`-DWORD_CLOCK_METRICS=OFF` entfallen die Zyklusmessung und Logausgabe.
Der Monitor erhält alle zehn Sekunden kumulierte Werte. Die Zeitwerte
beruhen auf Differenzen von `k_cycle_get_32()` um die jeweiligen
Arbeitsschritte. Sie schließen darin auftretende Unterbrechungen ein.
Wartezeit zwischen den Ticks und DMA sind von der Frame-Arbeit getrennt.
Bei 90 MHz / 29 ergeben 43.200 Leitungsbits rechnerisch 13,92 ms,
anschließend wartet der Worker mindestens 300 µs. Die Softwaremessung
ersetzt keine Oszilloskopmessung der Signalform.

Die CPU-Gesamtlast laut Health-Snapshots lag im Übergang bei 15,1 Prozent,
anschließend bei 11,5 bis 11,8 Prozent. Der unabhängige Regenbogentest
erzeugte bei der damaligen Ganzbildberechnung Überschreitungen
im Scheduler. Beim Übergang zur Grafik standen die globalen Zähler bei
46 verpassten Ticks und 491 Budgetüberschreitungen. Während der
Grafikmessung stiegen beide nicht an. Diese Beobachtung ist kein Nachweis
eines fehlerfreien Dauertests des alten LED-Pfads.

Die PC-Tests liefen mit AddressSanitizer, UndefinedBehaviorSanitizer und
LeakSanitizer. Der vorhandene Zephyr-native Test bestätigte den unveränderten
LED-Test, die Strombegrenzung, den Fehlerfall und die Schwarzbildausgabe.
V6 und Legacy wurden gebaut. Auf der Platine lief V6. Der Anwender bestätigte
den stabilen Regenbogen auf allen LEDs des angeschlossenen überarbeiteten
Streifens. Die Grafikmessung erfolgte ohne angeschlossene LED-Last.

### Nachtest der Übergangsvorschau

Mit Vorschau belegt die normale Firmware 149.844 Byte Flash und 88.408 Byte
statisches RAM, die Version mit Regenbogenstart 149.892 und 88.416 Byte.
Die Messwerte im vorigen Abschnitt stammen vom Stand vor dieser Erweiterung.
Der Platinentest bestätigte beide Vorlaufzeiten, die Übergangsdauern,
die anschließende Haltephase und die Rückkehr zur gültigen Uhrzeit über
beide Taster. Nach einem Abbruch im Vorlauf blieb die Uhr im Regelbetrieb.
Der PC-Test prüft zusätzlich Mitternacht, erneute Auswahl im laufenden
Übergang und die Rückkehr zur automatischen Themenwahl.

### RTC und Pufferbatterie

#### Gangkorrektur der vermessenen Platine am 21. Dezember 2026

Die Startprotokolle der MCU mit der Endung `732AB298` zeigten am
18. Dezember um 12:00:20 MEZ eine Differenz von −1 s zur PC-Zeit, am
21. Dezember um 19:58:28 MEZ waren es −26 s. Beide Proben stammen aus
dem ersten Hardwareabgleich nach dem Start. Die Differenz von −25 s über
287.888 s entspricht etwa −7,50 s/Tag. Sekundenauflösung und Abfragezeit
begrenzen die Genauigkeit dieser Schätzung.

Die [Anwendung](../../src/apps/L260010_V10/MCXA346_0/C0_M33F/app.cpp)
wählt für diese MCU die [Hardwarekalibrierung](../luna_os/rtc.md#bq32000-hal)
mit S=1 und CAL=21. Das entspricht einem Gangfaktor von rund 1,00008545
oder +7,383 s/Tag. Einmaliges Stellen über den Monitor beseitigt zusätzlich
den aufgelaufenen Rückstand. Die Trimmung betrifft weder den 1-kHz-Timer
noch Animationen. Der LunaOS-Zeitdienst vergleicht seine fortgeschriebene
Zeit stündlich mit dem Chip und korrigiert erst bei mehr als 3 s Differenz.

Am 21. Dezember um 20:18:31 MEZ wurde die Uhr einmal mit dem
NTP-synchronisierten PC gestellt (+27 s). Nach dem MCU-Reset meldete
der Treiber `CAL_CFG1 before=0xB5 after=0xB5 result=0`. Die erste
Vergleichsprobe um 20:19:12 MEZ hatte `pc_timestamp=1797880752`,
`difference_seconds=0`, Quelle `hardware_rtc` und keine Softwarekorrektur.
Das bestätigt die Übernahme beim Start. Der Restgang ist noch offen.

Zur Nachmessung nach mehreren Tagen zwei frische Startproben derselben
Uhr bei synchronisierter PC-Zeit vergleichen. Dazwischen die Uhr nicht
stellen. Die Differenz der beiden Werte `difference_seconds` durch den
Abstand der `pc_timestamp`-Werte teilen und mit 86.400 multiplizieren.
Das Ergebnis ist der verbleibende Gang in Sekunden pro Tag.

#### Frühere Inbetriebnahme

Die BQ32000 meldete anfangs den gespeicherten Oszillatorfehler. Nach
Quittierung und Setzen der Rechnerzeit über den Monitor war die Zeit gültig.
Der Anwender hat die Hauptversorgung für 30 Sekunden vollständig getrennt.
Vor und nach dem Ausfall betrug die Differenz zum PC jeweils −1 s.
Nach dem Kaltstart kam die Zeit automatisch von `hardware_rtc`, ohne
erneutes Stellen und ohne Oszillatorfehler. Damit ist die Überbrückung
dieses Ausfalls nachgewiesen. Das Board meldet keine Spannung oder
Restkapazität der Zelle. Der Monitorwert `battery_report=not_available`
gibt daher keine Auskunft über den Ladezustand.

### Offene Abnahme

- Die Abfolge an der kompletten 15×15-Matrix optisch prüfen, einschließlich
  oberer und unterer LEDs, Farbabstimmung, Lesbarkeit und Spritzern.
- Strom, Temperatur und Signalform bei Vollbestückung messen.
- Einen verspäteten DMA-Abschluss und einen echten DMA-Fehler gezielt an
  der Hardware prüfen. Die Verzögerung wurde bislang nur im Puffertest
  erzwungen. Auf der Platine gab es im Messfenster keine Verspätung.
- Die Dauerstabilität über längere Zeit und die Batterielaufzeit sind offen.

## Inbetriebnahme am 18. Dezember 2026

Nach dem MCU-Tausch wurde die V6-Firmware geschrieben und durch Rücklesen
mit der HEX-Datei verglichen. Nach Quittierung eines RTC-Oszillatorfehlers
und Zeitsynchronisation lieferte die BQ32000 nach einem MCU-Reset wieder
gültige Zeit. Der Monitor meldete nacheinander die Phasen 6, 7, 8 und 0.
Die optische Prüfung auf der vollständigen Matrix bestätigte den Ablauf.
Die Versorgung erfolgte über das Labornetzteil. Dieser Test erfasst weder
den Kaltstart am PD-Controller noch die Pufferdauer der RTC-Batterie.

| Messwert | Alter Regenbogen | Regenbogen über den Rasterizer |
| --- | ---: | ---: |
| CPU gesamt | ca. 37 % | 18,1 % |
| Anteil im Scheduler an der gesamten CPU-Kapazität | 10,7 bis 10,8 % | 14,1 % |
| Budgetüberschreitungen pro Sekunde | ca. 50 | 0 |
| Verlorene FastRun-Aufrufe pro Sekunde | ca. 4 | 0 |

Die Vergleichswerte stammen aus getrennten Kurztests. Im neuen Test lief
der Regenbogen ungefähr 18 Sekunden einschließlich Anstieg. Zwischen
60 und 70 Sekunden Laufzeit entstanden 500 Bilder. Die längste gemessene
Zeile seit dem Reset benötigte 34.214 Takte (190 µs bei 180 MHz). Die
maximale aufsummierte Grafikarbeit pro Bild betrug 502.704 Takte (2,79 ms).
Es gab keine verspäteten Zeilen oder DMA-Übertragungen. Nach Rückkehr
zur Uhr betrug die CPU-Last 11,0 %. Im PC-Vergleich stimmten vor der
Helligkeitsskalierung alle 405.000 LED-Farbwerte von 900 Bildern mit der
bisherigen Regenbogenberechnung überein.
