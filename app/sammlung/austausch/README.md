# Austauschformat der K1520 Sammlung, Fassung 1

Für den Entwickler der späteren Webanwendung.  Maschinenlesbar: `schema.json` (JSON Schema 2020-12),
Vorschlag für die Datenbank: `schema_mysql.sql`, Beispiel (entpackt): `beispiel/`.

## Aufbau

Ein ZIP (`sammlung_<sammler>_<datum>.zip`):

| Eintrag | Inhalt |
|---|---|
| `manifest.json` | Format, Fassung, Sammler, Zeitpunkt, Zähler, Prüfsummen der Datendateien |
| `disketten.jsonl` | je Zeile eine Diskette, sortiert nach `kennung` |
| `dateien.jsonl` | je Zeile eine Datei auf einer Diskette, sortiert nach `diskette`, `pfad` |
| `inhalte.jsonl` | je Zeile ein Dateiinhalt (einmal je `sha256`), sortiert nach `sha256` |
| `abbilder/<sha256>.<endung>` | nur wenn der Sammler es ausdrücklich gewählt hat |

UTF-8 ohne BOM; jede Zeile endet mit `\n` (nur daran trennen).  Gleicher Bestand ergibt bytegleiche Datenzeilen.
Leeres ist `""`, `[]`, `{}` oder `null` (Zahlen), nie weggelassen.  Ein Leser überliest unbekannte Felder;
eine andere `fassung` weist er ab.  `schema.json` beschreibt genau das, was Fassung 1 schreibt.

## Schlüssel

| Was | Schlüssel |
|---|---|
| Sammler | `manifest.sammler.id` (einmal erzeugte UUID; `name` ist nur Anzeige und darf sich ändern) |
| Diskette | (Sammler, `kennung`) – je Sammler kommt eine Kennung höchstens einmal vor |
| Datei | (Sammler, `diskette`, `pfad`) |
| Inhalt | `sha256`, über alle Sammler gemeinsam |

Über Sammler hinweg zusammengeführt wird über `inhalt_sha256` (gleicher Disketteninhalt, auch wenn die Abbilder
abweichen; leer = nicht vergleichbar) und über `sha256` der Dateien.

## Einspielregeln

1. Prüfen: `format`, `fassung`; Größe und SHA-256 jeder Datendatei gegen `manifest.dateien`; bei Abbildern der
   SHA-256 gegen den Namen.
2. Ein Export ist **immer der vollständige Stand** eines Sammlers.  In **einer Transaktion**: Sammler anlegen oder
   aktualisieren, alle seine Disketten löschen (Dateien, Schlagwörter, Rechner, Abbilder kaskadieren), neu einfügen.
   Inhalte vorher einfügen (`INSERT … ON DUPLICATE KEY UPDATE sha256 = sha256`).
   Damit ist das Einspielen wiederholbar und braucht keine Löschlisten.
3. Nicht mehr benutzte Inhalte darf der Server danach entfernen.
4. Alle Werte sind **fremde Eingaben** (Dateinamen und Texte stammen von alten Disketten): nur gebundene Parameter,
   bei der Ausgabe escapen; `pfad` und `name` nie als Pfad im Dateisystem des Servers benutzen.
5. `abbilder/`: nur Namen der Form `abbilder/<64 hex>.<endung>` annehmen.

## `manifest.json`

| Feld | Bedeutung |
|---|---|
| `format`, `fassung` | `k1520-sammlung-export`, `1` |
| `sammler.id`, `sammler.name` | s. o. |
| `erstellt` | Zeitpunkt des Exports, ISO 8601 UTC |
| `abbilder_enthalten` | ob `abbilder/` dabei ist |
| `zaehler` | `disketten`, `dateien`, `inhalte`, `abbilder`, `abbilder_bytes` |
| `uebergangen` | nur Anzahlen: `privat`, `fehler` (defekte Archive), `doppelt` (gleiche Kennung), `ausgelassene_herkunft` |
| `dateien.<name>` | `zeilen`, `groesse`, `sha256` |

## `disketten.jsonl`

| Feld | Bedeutung |
|---|---|
| `kennung` | bleibt über alle Änderungen gleich |
| `kennung_abgeleitet` | `true`: aus dem Inhalt abgeleitet, noch nicht im Archiv festgeschrieben |
| `anzeige` | Überschrift, nie leer (Titel, sonst Beschriftung, Satz, Etikett, Dateiname) |
| `titel`, `beschriftung`, `beschreibung`, `betriebssystem` | Angaben des Sammlers |
| `quelle` | Name der Quelldatei ohne Verzeichnis oder ein Vermerk („physisches Laufwerk“) |
| `erstellt` | Zeitpunkt des Archivierens, ISO 8601 UTC, auch `""` |
| `transfer` | `binary` oder `text` (Zeilenenden umgesetzt) |
| `generator` | schreibendes Programm |
| `format`, `dateisystem`, `fs_typ` | Katalognamen des DiskTools; `""` = nicht erkannt |
| `gesamt`, `belegt`, `frei` | Bytes oder `null` |
| `inhalt_sha256` | Fingerabdruck des Dateibestands, auch `""` |
| `schlagworte`, `rechner` | Listen, sortiert |
| `herkunft` | freie Schlüssel/Werte (z. B. `source_url`, `set_name`); Werte: Text, Zahl, Wahrheitswert, Liste, Tabelle |
| `abbilder` | `nr` (tar-Satz: Stromreihenfolge), `groesse`, `sha256`, `datei` (Eintrag im ZIP oder `""`) |
| `dateizahl` | Anzahl der Zeilen in `dateien.jsonl` |

## `dateien.jsonl`

| Feld | Bedeutung |
|---|---|
| `diskette` | `kennung` |
| `pfad` | Name innerhalb des Archivs (`dateien/...`); Schlüssel, kein Pfad eines Rechners |
| `ordner`, `name` | Seite/Verzeichnis und Dateiname |
| `disk_name` | Name auf der Diskette, nur wenn abweichend (z. B. `3:PIP.COM`) |
| `sha256`, `groesse` | Verweis auf `inhalte.jsonl` |
| `typ`, `attribute`, `datum` | wie auf der Diskette (UDOS, CP/M, UNIX, FAT) |
| `beschaedigt` | beim Lesen der Diskette fehlerhaft |

## `inhalte.jsonl`

`sha256`, `groesse`, `art` (`text`/`binaer`), `kodierung` (`ascii`, `iso646-de`, `latin-1`, `utf-8` oder `""`).
Die Inhalte selbst werden **nicht** exportiert (Rechte an der Software ungeklärt).

## Was nie hinausgeht

Standort (`ort`), Pfade der Archive und des Archivordners, Verzeichnis-`.txt`, Volltexte, Dateiinhalte; Disketten mit
`private: true` (auch keine Kopie mit derselben Kennung).  Herkunftsangaben, deren Schlüssel einen Pfad nennt oder
deren Wert wie ein lokaler Pfad aussieht, fehlen ganz; in `beschreibung` wird ab einem solchen Pfad der Rest der Zeile
durch `[lokaler Pfad entfernt]` ersetzt, einzeilige Felder werden auf den Dateinamen gekürzt.

## MySQL/MariaDB

`schema_mysql.sql`: `utf8mb4`, Dateinamen `utf8mb4_bin`, Fremdschlüssel mit Kaskade, `FULLTEXT` über Disketten- und
Dateinamen.  Zeiten als `DATETIME` in UTC (`T` durch Leerzeichen ersetzen, `Z` weglassen, `""` = `NULL`).
`utf8mb4_bin` ist eine *PAD SPACE*-Sortierung: Namen, die sich nur durch Leerzeichen am Ende unterscheiden, gelten im
Schlüssel als gleich.
