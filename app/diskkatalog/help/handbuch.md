# DiskKatalog — Handbuch

Version {{VERSION}}

DiskKatalog verzeichnet die Diskettenarchive (`.zip`) des k1520DiskTool und macht sie durchsuchbar: nach Dateinamen,
nach Text in den Dateien und nach Ihren Angaben zur Diskette.  Es pflegt diese Angaben, archiviert neue Disketten,
findet Dubletten und schreibt einen Export zum Weitergeben.  Bedient wird es im Browser; das kleine Programmfenster
startet und beendet den Dienst dahinter.

Die Archive sind das Original.  DiskKatalogs Datenbank ist nur ein Verzeichnis davon und lässt sich jederzeit neu
aufbauen.

## Erster Start

Starten Sie **DiskKatalog** aus dem Startmenü (Kommandozeile: `diskkatalog`).  Das Fenster zeigt:

- **Archivordner** — der Ordner mit Ihren `.zip`-Archiven, oder der Ordner, in den sie künftig kommen.  Ohne ihn
  bleibt die Liste leer.  Mit **Wählen…** (oder *Datei ▸ Archivordner wählen…*) festlegen.
- **Eingangsordner** — hier legen Sie Abbilder ab, die noch archiviert werden sollen.
- **Zustand**, **Bestand**, **Abgleich** und **Offene Aufträge**.
- **Im Browser öffnen** — die eigentliche Oberfläche.
- **Jetzt abgleichen**, **Dienst beenden/starten**, **Einstellungen…** und **Handbuch**.
- Darunter die **Meldungen**.

Lässt sich kein Browser öffnen, zeigt das Fenster die Adresse zum Kopieren.  Die Adresse gilt nur einmal und nur
wenige Minuten; holen Sie sich sonst mit **Im Browser öffnen** eine neue.  Meldet der Browser „Bitte über das Programm
öffnen" oder „Dieser Startlink ist verbraucht oder abgelaufen", tun Sie genau das.

Das Schließen des Fensters beendet den Dienst.  Sind noch Aufträge offen, fragt das Programm vorher nach.  Läuft
schon ein DiskKatalog, öffnet ein zweiter Start nur dessen Oberfläche im Browser.

**Einstellungen:** Name des Sammlers (steht im Export), Port (0 = automatisch), Abstand des Abgleichs, Unterordner
durchsuchen, Volltextsuche, sowie Laufwerk, Zylinder und Köpfe für das Greaseweazle.

## Die Oberfläche im Browser

Oben stehen **Suche**, **Dubletten**, **Pflege**, **Aufträge** und **Export**, dazu **Jetzt abgleichen** und der
Stand (Zahl der Disketten und Dateien, laufender Abgleich).  Die Taste `/` setzt den Cursor ins Suchfeld.

## Suche

Schreiben Sie die Wörter ins Suchfeld.  Die Haken **Dateiname**, **Text in Dateien** und **Angaben zur Diskette**
bestimmen, wo gesucht wird.

| Eingabe | Bedeutung |
|---|---|
| `dbase rechnung` | beide Wörter müssen vorkommen |
| `"wichtige daten"` | die Wortfolge genau so |
| `*.COM`, `BIOS?.MAC` | Muster auf den ganzen Dateinamen (`*` beliebig viele Zeichen, `?` eines) |
| `-test` | Treffer mit diesem Wort ausschließen |

Alle Wörter müssen im selben Bereich stehen: bei Dateiname und Text in derselben Datei, bei den Angaben im selben
Archiv.  In Dateinamen wird ab drei Zeichen auch mitten im Namen gefunden (`pip` findet `copypipes.c`); in Texten und Angaben
darf das letzte Wort ein Wortanfang sein.  Mehr als 32 Wörter werden nicht ausgewertet.  Je Diskette
stehen höchstens zehn Dateien in der Trefferliste, darunter „und N weitere Dateien auf dieser Diskette".

Die **Sortierung** ist wählbar: Beste Treffer, Name, Neueste zuerst, Meiste Dateien, Am vollsten.  Die **Filter**
grenzen nach Dateisystem, Format, Rechner, Schlagwort, Art des Dateisystems und dem Zeitraum der Archivierung ein;
**Filter zurücksetzen** hebt sie auf.  Suche und Filter stehen in der Adresszeile — ein Lesezeichen merkt sie sich
(die Anmeldung aber nicht).

Umlaute aus den alten 7-Bit-Zeichensätzen (ISO 646-DE: `{` `|` `}` `~` …) werden innerhalb von Wörtern als ä, ö, ü,
ß gefunden.  Von jedem Dateiinhalt wird höchstens 1 MiB Text verzeichnet.

## Diskette, Datei und Vorschau

Die Seite einer **Diskette** zeigt die Angaben, die Dateiliste (mit eigenem Filterfeld), das Verzeichnis als Text
(**Verzeichnis (.txt)**, speicherbar) und **Gleiche Disketten**.  Außerdem:

- **Archiv (.zip)** und **Abbild** herunterladen (bei einem tar-Satz je Diskette ein Abbild).
- **Im DiskTool öffnen** — öffnet eine **Kopie** des Abbilds; das Archiv bleibt unberührt.
- **Neu auslesen** und **Neu auslesen (Probelauf)**, siehe unten.

Die Seite einer **Datei** zeigt eine Vorschau als Text oder hexadezimal (lange Dateien gekürzt, mit dem verwendeten
Zeichensatz), bietet **Herunterladen**, nennt unter **Liegt auch auf** die anderen Disketten mit demselben Inhalt und
findet andere Fassungen gleichen Namens.  Bei beschädigten Dateien steht ein Hinweis dabei.

## Angaben pflegen

**Angaben bearbeiten** ändert Titel, Beschriftung (Aufkleber), Betriebssystem, Aufbewahrungsort, Rechner und
Schlagworte (durch Komma getrennt), Beschreibung, den Haken **Privat – diese Diskette nie exportieren** und die
Angaben zur Herkunft (Name und Wert).  **Speichern** schreibt die Angaben **in die `.zip`** — sie bleiben damit auch
ohne DiskKatalog erhalten.

Hat inzwischen jemand anderes das Archiv geändert (etwa das DiskTool), meldet das Speichern dies; laden Sie die Seite
neu und tragen Sie die Änderung nochmals ein.  Während ein „Neu auslesen" läuft oder das Archiv fehlerhaft ist, lässt
sich nicht speichern.

## Archivieren

Unter **Aufträge** entstehen neue Archive.  Vorhandene Dateien werden nie überschrieben: ist der Name belegt, bekommt
das neue Archiv `_2`, `_3` …  Das Abbild bleibt im Eingangsordner liegen.

**Aus einem Abbild:** Wählen Sie ein Abbild aus dem Eingangsordner oder laden Sie eines hoch (`.hfe`, `.dmk`, `.img`,
`.cqm`, `.td0`, `.imd`, höchstens 64 MiB; eine vorhandene Datei wird nicht überschrieben).  **Mehrere** ausgewählte
Abbilder ergeben **einen tar-Satz**, sortiert nach den Nummern im Namen.  Ausfüllen: Beschriftung, Ziel im
Archivordner (wahlfrei; sonst aus der Beschriftung), Titel, Rechner, Schlagworte, Aufbewahrungsort.  Dann
**Archivieren**.

**Vom Laufwerk (Greaseweazle):** nur, wenn das Greaseweazle-Paket installiert ist.  Mit **Reihe mit fortlaufender
Nummer** lesen Sie viele Disketten nacheinander (höchstens 1000); `{nr}` in Beschriftung oder Ziel wird durch die
Nummer ersetzt.  Der Auftrag hält an und fragt:

- „Bitte Diskette N einlegen." — **Weiter**, **Überspringen** oder **Reihe beenden**.
- „Lesefehler bei Diskette N." — **Wiederholen**, **Überspringen** oder **Reihe beenden**.

Laufwerk, Zylinder und Köpfe stehen in den Einstellungen des Programmfensters.  Es läuft immer nur ein
Laufwerksauftrag; Abbildaufträge laufen bis zu zwei zugleich.

Die Liste der Aufträge zeigt den Zustand (wartet, läuft, braucht eine Antwort, fertig, fertig mit Fehlern, Fehler,
abgebrochen), ein **Protokoll** und **Abbrechen**.  Wird DiskKatalog beendet, steht ein laufender Auftrag beim nächsten
Start als „durch Neustart unterbrochen"; wartende bleiben.

## Neu auslesen und Probelauf

**Neu auslesen** wertet die Abbilder **aus dem Archiv** mit dem heutigen DiskTool neu aus: Formatname, Dateien,
Verzeichnisse.  Ihre Angaben, die Herkunft und Beilagen bleiben.  Verworfen wird nichts stillschweigend: fehlt danach
eine Datei, ändert sich ihr Inhalt oder wird kein Dateisystem mehr erkannt, hält der Auftrag an („Neu auslesen würde
etwas verwerfen") und fragt **Altes Archiv behalten** oder **Trotzdem übernehmen**.

Der **Probelauf** zeigt, was sich ändern würde, und schreibt nichts.  Vor einem Lauf über viele Archive (Pflege,
Auswahl) empfiehlt er sich.

## Dubletten

**Disketten** nennt, warum zwei Archive als gleich gelten: „Abbild bitgleich", „gleiche Dateien, Abbild abweichend"
oder „gleiche Kennung (kopiertes Archiv)".  **Dateien** listet Inhalte, die mehrfach vorkommen.  Gelöscht wird dort
nichts; räumen Sie im Dateimanager auf.

## Pflege

Drei Listen: **Unbeschriftet** (weder Titel noch Beschriftung), **Fehlerhaft** und **Veraltet** (ältere
Archive ohne Formatangaben, deren Abbild sich neu auslesen lässt).  Wählen Sie Einträge aus (**Alle auf dieser Seite**, **Auswahl aufheben**) und lesen
Sie sie neu aus oder ändern Sie **Gemeinsame Angaben**.  Dabei werden nur ausgefüllte Felder geschrieben: Rechner,
Betriebssystem, Aufbewahrungsort, Privat und Beschreibung ersetzen den Wert, Schlagworte kommen hinzu.

## Export und Datenschutz

Der **Export** ist eine `.zip` mit dem Verzeichnis Ihrer Sammlung zum Weitergeben.  Die Vorschau nennt Zahlen,
Größe und unter **Nicht dabei**, was fehlt.

- Der **Aufbewahrungsort** wird **nie** exportiert, auch keine Pfade, `.txt`-Verzeichnisse, Volltexte oder
  Dateiinhalte.
- **Privat** markierte Disketten (samt Kopien mit gleicher Kennung) werden **nie** exportiert.
- Lokale Pfade werden aus Beschreibungen entfernt.
- **Abbilder** sind nur dabei, wenn Sie den Haken setzen.  Tun Sie das nur, wenn Sie die Software weitergeben dürfen.

Danach **Export erzeugen** und **Herunterladen**.  Fehlerhafte und doppelte Archive bleiben außen vor.  Das Format
beschreibt `app/diskkatalog/austausch/README.md`.

## Wenn etwas fehlt

- **Der Archivordner ist nicht erreichbar** (Netzlaufwerk aus, Stick abgezogen): Ein Hinweis erscheint, der Index
  bleibt unverändert.  Sobald der Ordner wieder da ist, geht es weiter.
- **Auffällig viele Archive fehlen** (mindestens fünf und mehr als die Hälfte): Sie bleiben im Index, bis Sie das
  Entfernen bestätigen — im Browser mit **Aus dem Index entfernen** oder im Programmfenster.  Bejahen Sie nur, wenn
  sie wirklich gelöscht sind.
- **Einzelne gelöschte** Archive verschwinden beim nächsten Abgleich aus dem Index; verschobene werden wiedererkannt.

Beim Abgleich zählen Größe und Änderungszeit; unveränderte Archive werden nicht neu geöffnet.  Eine eben geschriebene
Datei wird erst gelesen, wenn sie zur Ruhe gekommen ist.  `.part`- und versteckte Dateien zählen nicht.  Ein `.zip`
ohne `diskarchive.yaml` ist kein Diskettenarchiv.

## Die Datenbank ist wegwerfbar

Sie liegt im Datenordner unter `diskkatalog/diskkatalog.sqlite` (Vorgabe: `Dokumente/K1520emu`).  Ist sie kaputt oder
unpassend, beenden Sie DiskKatalog und löschen Sie die Datei samt ihren `-wal`/`-shm`-Begleitern: der nächste Abgleich
baut sie aus den Archiven neu auf.  Verloren geht dabei nur die Liste der Aufträge.  Ein Wechsel des Archivordners
baut den Index ebenfalls neu auf.

Die Konfiguration steht in `diskkatalog.yaml` (Linux `~/.config/k1520emu`, Windows `%APPDATA%\K1520emu`); eine
beschädigte Datei wird als `.defekt` beiseitegelegt.

Die Deinstallation entfernt das Programm, nicht Ihre Archive und nicht die Datenbank.  Die Konfiguration bleibt unter
Linux erhalten (es sei denn, Sie verlangen mit `--purge` ausdrücklich, Disketten und Konfiguration zu löschen — dabei
verschwindet der Datenordner samt allem darin).  Unter Windows entfernt das Deinstallieren auch die Konfiguration.

## Sicherheit

DiskKatalog ist nur von **diesem Rechner** aus erreichbar (`127.0.0.1`); es öffnet keinen Zugang ins Netz.  Anmelden
kann man sich nur über den Startlink des Programms (ein Einmalschlüssel).  Zum gemeinsamen Arbeiten über das Netz ist
es nicht gedacht; die Archive dürfen aber auf einem Netzlaufwerk liegen.

## Kommandozeile

```
diskkatalog                          Fenster
diskkatalog dienst [--port N] [--browser]
                                     Dienst ohne Fenster; gibt den Startlink aus,
                                     Ende mit Strg+C
diskkatalog index [ORDNER]           einmal abgleichen und beenden
diskkatalog suche WORT... [--json]   im Index suchen
diskkatalog --konfig DATEI ...       andere Konfigurationsdatei
```

`--port 0` nimmt einen beliebigen freien Port.  `index` läuft nicht, während ein Dienst läuft (der gleicht selbst ab).
Unter Windows geben die Unterbefehle ihre Meldungen in der Konsole aus; die *K1520-Werkzeuge
(Eingabeaufforderung)* kennen `diskkatalog` ohne Pfadangabe.

## Fehlersuche

- **Nichts wird gefunden:** Ist ein Archivordner gewählt und erreichbar?  **Jetzt abgleichen**.  Stehen Archive unter
  **Pflege ▸ Fehlerhaft**?  Ist die Volltextsuche eingeschaltet?
- **„Bitte über das Programm öffnen":** Im Fenster **Im Browser öffnen** wählen.
- **Port belegt:** DiskKatalog nimmt den nächsten freien.  Mit „automatisch" (0) gibt es das Problem nicht.
- **Der Dienst lässt sich nicht starten:** Die Meldung im Fenster nennt den Grund.  Läuft bereits eine zweite Instanz?
- **Archivieren oder Neu auslesen scheitern:** Das **Protokoll** des Auftrags nennt die Ausgabe des DiskTools.
- **Greaseweazle nicht angeboten:** Das Paket `greaseweazle` ist nicht installiert.
