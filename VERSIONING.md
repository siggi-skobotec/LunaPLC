# Versionierung und Zephyr-Basis

Dieses Projekt verwendet Zephyr als technische Basis für LunaOS.

LunaOS ist Teil des Luna-Projektes und soll als Open-Source-SPS langfristig wartbar bleiben. Ziel ist es, Kunden eine Plattform bereitzustellen, die über Firmware-Updates stabil, sicher und funktionsfähig gehalten werden kann, solange die verwendete Hardware dies sinnvoll zulässt.

Das wichtigste Kompatibilitätsversprechen betrifft nicht die interne Zephyr-Version, sondern die LunaOS-Schnittstellen nach außen.

Ein gültiges SPS-Programm soll auch nach einem LunaOS-Update weiter lauffähig bleiben, solange:

- die verwendete Hardware weiterhin unterstützt wird
- die verwendeten LunaOS-APIs nicht ausdrücklich als veraltet oder experimentell markiert wurden
- das SPS-Programm keine dokumentierten Sicherheits- oder Kompatibilitätsregeln verletzt

## Grundsatz

Die Zephyr-Basis wird regelmäßig gepflegt.

Updates innerhalb der aktuell verwendeten Zephyr-Serie sollen möglichst zeitnah eingespielt werden, damit LunaOS von Fehlerkorrekturen, Sicherheitsupdates und relevanten Verbesserungen profitiert.

Ein Wechsel auf eine neue Zephyr-Serie ist kein normales Wartungsupdate, sondern eine geplante LunaOS-Migration.

Beispiele:

    LunaOS v0.1  → Zephyr 4.4.x
    LunaOS v0.2  → Zephyr 4.5.x
    LunaOS v0.3  → Zephyr 4.6.x

Die genaue Zuordnung wird pro LunaOS-Version dokumentiert.

## Kompatibilitätsversprechen

LunaOS soll nach Möglichkeit abwärtskompatibel bleiben.

Ein SPS-Programm, das auf einer freigegebenen LunaOS-Version läuft, soll auch nach einem Update auf eine neuere LunaOS-Version weiter funktionieren, sofern die verwendete Zielhardware weiterhin unterstützt wird.

Dieses Versprechen gilt für die öffentlichen LunaOS-Schnittstellen, nicht für interne Implementierungsdetails.

Öffentliche Schnittstellen sind zum Beispiel:

- SPS-Programmiermodell
- LunaOS-Gerätemodelle
- Prozessabbilder
- definierte Kommunikationsschnittstellen
- stabile Konfigurationsformate
- dokumentierte Firmware-Update-Mechanismen

Interne Schnittstellen können sich ändern, solange die öffentlichen Schnittstellen kompatibel bleiben.

## Zephyr ist interne Plattform, LunaOS ist die stabile Kundenschnittstelle

Zephyr wird als interne technische Plattform betrachtet.

Direkte Abhängigkeiten von SPS-Anwendungsprogrammen zu Zephyr sollen vermieden oder stark begrenzt werden.

SPS-Programme sollen möglichst gegen LunaOS-Abstraktionen entwickelt werden, nicht direkt gegen Zephyr-APIs.

Dadurch kann LunaOS intern auf neue Zephyr-Versionen migriert werden, ohne dass bestehende SPS-Programme angepasst werden müssen.

Die Abstraktionsebenen von LunaOS dienen ausdrücklich dazu, Änderungen in Zephyr, Treibern, HALs, Devicetree oder Kconfig von der SPS-Anwendungslogik fernzuhalten.

## Update-Strategie innerhalb einer Zephyr-Serie

Innerhalb der aktuellen Zephyr-Serie werden Updates regelmäßig und zeitnah eingespielt.

Beispiel für LunaOS v0.1:

    Zephyr 4.4.x wird aktiv verfolgt.

Nach erfolgreichen Updates wird der bekannte funktionierende Stand dokumentiert.

Dafür wird `west-lock.yml` verwendet.

## Migration auf eine neue Zephyr-Serie

Ein Wechsel auf eine neue Zephyr-Serie wird als neue LunaOS-Migrationsstufe behandelt.

Beispiel:

    Zephyr 4.4.x → Zephyr 4.5.x

Eine solche Migration kann zu einer neuen LunaOS-Version führen, zum Beispiel:

    LunaOS v0.1 → LunaOS v0.2

Ziel einer Migration ist nicht, bestehende SPS-Programme zu brechen, sondern die interne Zephyr-Basis zu aktualisieren und gleichzeitig die öffentlichen LunaOS-Schnittstellen stabil zu halten.

Für jede Migration müssen mindestens geprüft werden:

- Buildsystem
- Devicetree-Struktur
- Kconfig-Optionen
- Board-Beschreibungen
- SoC- und HAL-Unterstützung
- Treiber-APIs
- Bootloader- und Firmware-Update-Mechanismen
- LunaOS-Schnittstellen zu Zephyr
- Ressourcenverbrauch auf den Zielplattformen
- Kompatibilität bestehender SPS-Programme

## Legacy-Mechanismus

Wenn alte Hardware, alte Module oder alte Schnittstellen nicht mehr sinnvoll mit der aktuellen LunaOS-Version gepflegt werden können, werden sie nicht kommentarlos entfernt.

Stattdessen sollen sie nach Möglichkeit in einen Legacy-Bereich verschoben werden.

Mögliche Gründe für Legacy-Einstufung:

- zu wenig Flash
- zu wenig RAM
- fehlende Hardwarefunktionen
- nicht mehr wartbare Treiberbasis
- unverhältnismäßiger Testaufwand
- Sicherheitsanforderungen können nicht mehr erfüllt werden
- neue Zephyr-Versionen unterstützen die Zielplattform nicht mehr sinnvoll

Legacy-Komponenten können weiterhin verfügbar bleiben, erhalten aber möglicherweise nicht mehr alle neuen Funktionen.

## Alte Hardware

LunaOS soll Hardware möglichst lange unterstützen, solange dies technisch sinnvoll ist.

Gleichzeitig kann der Ressourcenbedarf von Zephyr, Treibern, Netzwerkfunktionen, Sicherheitsmechanismen, Dateisystemen oder Diagnosefunktionen mit der Zeit steigen.

Wenn eine Zielplattform die aktuelle LunaOS-Version nicht mehr sinnvoll tragen kann, muss entschieden werden:

- Wird die Plattform weiter aktiv unterstützt?
- Wird sie als Legacy-Plattform weitergeführt?
- Wird sie auf eine ältere LunaOS-Serie eingefroren?
- Müssen einzelne neue Funktionen für diese Plattform deaktiviert werden?

Diese Entscheidung soll bewusst und dokumentiert erfolgen.

## SPS-Programme und Langzeitkompatibilität

Ein zentrales Ziel von LunaOS ist, dass ein SPS-Programm nicht bei jedem LunaOS-Update neu geschrieben werden muss.

Ein heute erstelltes SPS-Programm soll auch Jahre später nach einem Firmware-Update weiter lauffähig sein, solange die verwendeten APIs und die Zielhardware weiterhin unterstützt werden.

Das gilt insbesondere für Programme, die von Anwendern, Technikern oder externen Dienstleistern erstellt wurden.

Die Verantwortung für diese Kompatibilität liegt bei LunaOS.

Deshalb sollen Änderungen an öffentlichen Schnittstellen nur kontrolliert erfolgen.

## Deprecation-Regel

Wenn eine öffentliche Schnittstelle ersetzt werden muss, soll sie zunächst als veraltet markiert werden.

Eine veraltete Schnittstelle soll nach Möglichkeit über einen Übergangszeitraum weiter funktionieren.

Empfohlener Ablauf:

1. Neue Schnittstelle einführen.
2. Alte Schnittstelle als deprecated markieren.
3. Migrationshinweise dokumentieren.
4. Kompatibilitätsschicht bereitstellen, sofern technisch vertretbar.
5. Alte Schnittstelle erst in einer späteren Version entfernen.

Entfernungen ohne Übergangszeit sollen nur erfolgen, wenn technische, sicherheitsrelevante oder rechtliche Gründe dies erforderlich machen.

## west.yml

Die Datei `west.yml` beschreibt die gewünschte Entwicklungsbasis und die verwendeten west-Projekte.

Sie ist die handgepflegte Arbeitsgrundlage.

Sie beschreibt unter anderem:

    Welche Zephyr-Serie wird verwendet?
    Welche externen Module werden eingebunden?
    Welche Projekte gehören zum west-Workspace?

## west-lock.yml

Die Datei `west-lock.yml` enthält den exakt eingefrorenen Stand aller aufgelösten west-Projekte.

Sie wird nach einem erfolgreichen Update erzeugt mit:

    west manifest --freeze > west-lock.yml

Diese Datei enthält konkrete Commit-Stände aller eingebundenen west-Projekte und dient als Rücksprungpunkt.

`west-lock.yml` wird nicht von Hand gepflegt, sondern generiert.

## Empfohlener Update-Ablauf

Updates sollen regelmäßig, aber bewusst durchgeführt werden.

Empfohlener Ablauf für Updates innerhalb einer Zephyr-Serie:

1. Eigenen Branch für das Update anlegen.
2. `west update` ausführen.
3. Alle relevanten Firmware-Instanzen bauen.
4. Auffälligkeiten in Buildsystem, Devicetree, Kconfig und Treibern prüfen.
5. Wenn möglich, auf Zielhardware testen.
6. Bei erfolgreichem Test eine neue `west-lock.yml` erzeugen.
7. Änderung dokumentieren und übernehmen.

Beispiel:

    git checkout -b update/zephyr-4.4-YYYY-MM-DD
    west update
    ./scripts/build_all.sh
    west manifest --freeze > west-lock.yml

## Umgang mit fehlerhaften Updates

Wenn ein Update Probleme verursacht, wird nicht automatisch weiter migriert.

Stattdessen wird entschieden:

    Ist die Änderung sinnvoll und der Fehler im LunaOS-Projekt korrigierbar?
    Soll ein Workaround eingebaut werden?
    Oder soll auf den letzten bekannten funktionierenden Stand zurückgegangen werden?

Bei Rücksprung auf den letzten funktionierenden Stand dient `west-lock.yml` als Referenz.

## Teststrategie

Die größte Herausforderung langfristiger Wartung ist nicht das Einspielen eines Updates, sondern dessen Prüfung.

Daher sollen Updates grundsätzlich mit einer reproduzierbaren Teststrategie verbunden werden.

Mindestens geprüft werden sollten:

- Build aller relevanten Firmware-Instanzen
- Bootverhalten auf Zielhardware
- grundlegende Kommunikation
- relevante Peripherie
- Bootloader- und Firmware-Update-Pfade
- kritische LunaOS-Subsysteme
- Speicherverbrauch
- Timing-relevante Funktionen
- Kompatibilität bestehender SPS-Programme

Langfristig sollen automatisierte Build- und Funktionstests helfen, Updates regelmäßig und mit vertretbarem Aufwand einzuspielen.

## Langfristige Regel

LunaOS soll aktiv gepflegt werden.

Zephyr-Updates innerhalb der aktuellen Serie sollen zeitnah übernommen werden.

Neue Zephyr-Serien werden als geplante LunaOS-Migration behandelt.

Bestehende SPS-Programme sollen über LunaOS-Updates hinweg lauffähig bleiben, solange die verwendeten APIs und die Zielhardware weiterhin unterstützt werden.

Alte Hardware und alte Module werden bei Bedarf in Legacy-Bereiche verschoben, aber nicht ohne dokumentierte Entscheidung entfernt.
