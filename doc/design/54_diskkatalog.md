# 54 — DiskKatalog: Diskettenarchive verwalten und durchsuchen

Stand 2026-12-29, Zweig `sammlung` (von `main`): **A1–A13 umgesetzt** (Pakete: 54a §5), offen: Greaseweazle-Probe, Windows, MySQL 8.  Name des Programms:
**DiskKatalog** (`diskkatalog`).  Es indiziert die `.zip`-Archive des DiskTools in eine lokale Datenbank, macht
sie über eine Web-Oberfläche im Browser durchsuchbar, stößt neue Archivierungen an und pflegt die Angaben vorhandener
Archive.  Ausgelegt auf rund 1000 Disketten.

## 1. Befund (2026-12-29, gemessen)

**Was es schon gibt**

| Baustein | Stand |
|---|---|
| Archiv aus einem Abbild | `python3 -m app.disktool.archive abbild archiv.zip [--bezeichnung …] [--herkunft k=v] [--beilage …] [--force]` |
| Archiv vom echten Laufwerk | `k1520disktool --physical archive archiv.zip --label …` (`app/disktool/physical_cli.py`) |
| Python-API | `create_archive()` (`app/disktool/archive.py`), Angabenprüfung `app/disktool/archiv_meta.py`, `DiskTool` (`app/core_binding/k1520disk.py`) |
| Maschinenlesbares Verzeichnis | `diskarchive.yaml`: je Datei Pfad, Größe, SHA-256; dazu `provenance:` (freie Schlüssel), `tar_satz:`, `source_container:` |

Das C++-Werkzeug `k1520disktool` selbst hat für Abbilddateien keinen `archive`-Befehl; der Weg ist das Python-Modul.

**Messung am vorhandenen Bestand** (176 echte Archive, 9735 Dateien, 95 MB) mit einem Wegwerf-Prototyp
(Python 3.13, SQLite 3.46, FTS5).  Für die Zielgröße wurde der Bestand sechsfach eingelesen, mit teils künstlich
verschiedenen Prüfsummen:

| | 176 Archive | 1056 Archive / 58 410 Dateien |
|---|---|---|
| Einlesen samt Textinhalten | 18 s | 57 s |
| Datenbank samt Volltext | 34 MB | 103 MB |
| Dateiname enthält „basic“ (Trigramm) | – | 0,8 ms |
| Volltext „drucker UND schnittstelle“ mit Auszug | – | 150 ms |
| Dateien mit den meisten Fundorten | – | 98 ms |

**Lücken, die der Plan schließen muss**

1. **Format, Dateisystem und Belegung stehen nicht in `diskarchive.yaml`**, nur im `.txt`.  Der Kopf des `.txt` war in
   allen 176 Archiven auswertbar; in zwei Fällen steht dort zu Recht kein Dateisystem.  Ältere Archive nennen alte
   Profilnamen (`tar720`, `scpx640`), die über `fs_resolve()`/`format_resolve()` aufzulösen sind.
2. **Die meisten Archive sind unbeschriftet**: 293 von 327 (mit der älteren Fassung `archive_vorher_…`) haben ein leeres
   `label`.  Anzeige und Suche brauchen Ersatznamen (Satz, Webetikett, Dateiname), und Nachpflegen muss leicht gehen.
3. **`create_archive` schreibt direkt in die Zieldatei.**  Ein Abbruch hinterlässt ein halbes Archiv, mit `--force` ist
   dabei das alte verloren, und ein Überwacher sieht unfertige Dateien.
4. **Ein Archiv lässt sich nicht nachträglich ändern**, nur neu erzeugen.
5. **`image.sha256` erkennt eine zweimal eingelesene Diskette nicht sicher**: Im Bestand gibt es Archive mit gleichem
   Dateiinhalt und verschiedenem Abbild.  Nötig ist zusätzlich ein Fingerabdruck des Inhalts (§4.2).

## 2. Entscheidungen

| Nr. | Entscheidung | Grund |
|---|---|---|
| E1 | **Das Archiv ist die Wahrheit, die Datenbank nur ein Index.** Jede Angabe des Anwenders wird ins `.zip` geschrieben. | Die Datenbank darf jederzeit gelöscht und neu aufgebaut werden; Archive bleiben für sich vollständig und weitergebbar. |
| E2 | **SQLite mit FTS5** | Kein Server, eine Datei, in Python enthalten; die Messung liegt weit unter spürbaren Zeiten.  MySQL lokal brächte nur Installationsaufwand. |
| E3 | **HTTP-Dienst aus der Standardbibliothek** (`ThreadingHTTPServer` + kleiner eigener Router) | Ein Anwender auf der Schleife, etwa 20 Endpunkte.  Keine neue Paketabhängigkeit; `http.server` lädt auch ohne OpenSSL, das `slim.py` unter Windows entfernt (mit 3.13 geprüft, mit dem ausgelieferten 3.14 in S3 nachzuholen). |
| E4 | **Oberfläche in reinem HTML5/CSS/JS** (ES-Module), ohne Framework, Bauschritt oder CDN | Läuft ohne Netz; kein Node in Entwicklung, CI oder Paket. |
| E5 | **Überwachung durch regelmäßigen Abgleich** (Vorgabe 10 s, Größe + Änderungszeit); `QFileSystemWatcher` nur als Beschleuniger | Dateisystem-Ereignisse kommen auf Netzlaufwerken nicht verlässlich an; 1000 `stat`-Aufrufe sind billig. |
| E6 | **Archivieren und Neu-Auslesen laufen als Unterprozess** | Ein Absturz der nativen Bibliothek oder ein hängender USB-Zugriff trifft den Dienst nicht; Abbruch heißt Prozess beenden. |
| E7 | **Export als neutrales, versioniertes Austauschformat**, nicht als SQL-Auszug oder SQLite-Datei | Der spätere Server darf sein Schema frei wählen und muss nur das Format lesen. |
| E8 | **Der Dienst ist frei von Qt** und auch ohne Fenster startbar | Testbar ohne Oberfläche, später auf einem NAS denkbar. |

Verworfen: Flask/FastAPI (zusätzliche gepinnte Pakete ohne Gegenwert bei dieser Größe), QtWebEngine (rund 170 MB; der
Browser des Anwenders genügt), Schreiben von Angaben nur in die Datenbank (verstößt gegen E1).

## 3. Aufbau

```
 Browser (HTML/JS)                 Launcher (PySide6)
      │ REST + SSE, nur 127.0.0.1       │ Start/Stopp, Ordner, Status, native Dialoge
      ▼                                 ▼
 ┌──────────────── Dienst (ohne Qt) ─────────────────┐
 │ http/     Router, Anmeldung, statische Dateien    │
 │ abfrage   Suche, Filter, Dubletten                │
 │ index     Abgleich → Archivleser → Datenbank      │
 │ auftraege Warteschlange ──► Unterprozess DiskTool │
 │ export    Austauschformat                         │
 └──────┬──────────────────────┬─────────────────────┘
        ▼                      ▼
  diskkatalog.sqlite        Archivordner *.zip  ◄── einzige Wahrheit
  (Benutzerdaten)
```

```
app/diskkatalog/
  main.py  konfig.py            Einstieg (Fenster bzw. dienst|index|suche|export), diskkatalog.yaml
  archivleser.py                .zip → Datensatz (nur lesen, ohne native Bibliothek)
  textinhalt.py                 Texterkennung und Normalisierung
  datenbank.py  schema.sql      Verbindung, Schemafassung, Schreibwege
  index.py  abfrage.py  auftraege.py  export.py  dienst.py
  http/                         router.py  server.py  api.py
  web/                          index.html  css/  js/
  ui/fenster.py                 Launcher
  help/handbuch.md
app/disktool/archive.py         + unteilbares Schreiben, + Abschnitt `disk:`
app/disktool/archiv_aendern.py  neu: Angaben ändern, neu auslesen (auch für das DiskTool nutzbar)
```

## 4. Daten

### 4.1 Erweiterung von `diskarchive.yaml` (additiv, Fassung bleibt 1)

```yaml
disk:                      # schreibt create_archive kuenftig immer
  format: ds80_5x1024
  filesystem: cpa_auto
  fs_type: cpm
  volumes: [{dir: '', label: '', total: 794624, used: 479232, free: 315392}]
collection:                # pflegt der Anwender; fehlt, solange nichts eingetragen ist
  id: 6f0c…                # UUID der Diskette, bleibt ueber alle Aenderungen gleich
  title: K8915 Grundsoftware
  description: |
    Systemdiskette, vom Originalgeraet.
  tags: [system, textverarbeitung]
  machines: [k8915]
  os: SCPX 8915
  location: Kasten 3, Fach 12     # wird nie exportiert
  private: false                  # true = Diskette nie exportieren
```

- **`disk:` ändert eine frühere Festlegung.**  Entwurf 13 §24.1 hielt Formatangaben bewusst aus der Datei heraus, damit
  es keine zweite Quelle gibt.  Für Filter über eine Sammlung ist das Zerlegen eines Textes für Menschen aber die
  schlechtere Lösung.  Beide Stellen werden aus **demselben** Datensatz erzeugt, ein Wächter vergleicht sie; Entwurf 13
  und `INVENTAR_KOPF` werden mitgezogen.  Dateiattribute bleiben, wo sie sind (`.fileinfo`, Beiblätter).
- **`collection:` steht neben `provenance:`**: Herkunft sagt, woher das Abbild kam, `collection` ordnet es ein.
- **Alte Archive bleiben gültig.**  Der Leser nimmt `disk:`, sonst den Kopf des `.txt`.  Ohne `collection.id` gilt eine
  aus dem Inhalt abgeleitete Kennung, die beim ersten Bearbeiten festgeschrieben wird.  Zwei Archive mit derselben
  Kennung (kopierte `.zip`) werden gemeldet, nicht verschmolzen.

### 4.2 Datenbank

| Tabelle | Inhalt |
|---|---|
| `archiv` | Kennung, Pfad relativ zum Ordner, Größe, Änderungszeit, SHA-256, Zustand, Titel, Beschriftung, Quelle, Zeitpunkte, Format, Dateisystem, Belegung, `abbild_sha256`, `inhalt_sha256`, Fehlertext |
| `inhalt` | je SHA-256 **einmal**: Größe, Art (Text/binär), Kodierung |
| `datei` | Archiv, Ordner, Name, Name auf der Diskette, Inhalt, Typ, Attribute, Datum, `beschaedigt` |
| `schlagwort`, `archiv_schlagwort`, `archiv_rechner` | Einordnung |
| `herkunft` | freie Schlüssel aus `provenance` (Archiv, Schlüssel, Wert) |
| `auftrag` | Art, Angaben, Zustand, Protokoll |
| `fts_name`, `fts_text`, `fts_archiv` | Suchindizes; abgeleitet, nie exportiert |

- `inhalt_sha256` = SHA-256 über die sortierte Liste (Ordner, Name, Datei-SHA-256).  Gleich bei zweimal gelesenen
  Disketten, auch wenn die Bitzellen abweichen.  Leere Disketten bekommen keinen; beschädigte Dateien schließen das
  Archiv vom Dublettenvergleich aus.
- **Fassung über `PRAGMA user_version`.**  Passt sie nicht, wird der Index neu aufgebaut statt migriert (Folge von E1).
- WAL-Betrieb, ein schreibender Faden, je Anfrage eine lesende Verbindung.  Die Datei liegt in den Benutzerdaten, nie im
  Archivordner: SQLite im WAL-Betrieb ist auf Netzlaufwerken nicht zulässig.
- **Übertragbar halten:** Kerntabellen ohne SQLite-Eigenheiten, Zeiten in UTC (ISO 8601), Prüfsummen als 64 Hexzeichen.

### 4.3 Textinhalte

Durchsuchbar sind auch die Texte **in** den Dateien: ein Dokument sucht man selten nach dem Dateinamen.

- Text ist, was nach Abschneiden am Textende (`1AH`) und Löschen von Bit 7 (WordStar/TP) zu über 95 % druckbar ist.
- Zeilenenden CR, LF und CR LF werden vereinheitlicht.
- **Umlaute nach ISO 646-DE** (`{|}~[\]`): Der Index führt neben der Rohfassung eine umgesetzte, aber nur, wenn die
  Zeichen innerhalb von Wörtern stehen.  Sonst würde aus jedem C-Quelltext Unsinn.
- Höchstens 1 MiB Text je Inhalt; die Volltextsuche ist abschaltbar.

## 5. Überwachung und Index

1. Abgleich beim Start, alle 10 s und auf Knopfdruck, wahlweise mit Unterordnern.
2. **Unverändert** heißt gleiche Größe und Änderungszeit; dann wird nichts geöffnet.
3. **Neu oder geändert** wird erst gelesen, wenn zwei Abgleiche dieselben Werte liefern und das ZIP-Verzeichnis lesbar
   ist (Kopiervorgang läuft noch).
4. **Verschoben** heißt: Pfad fehlt, dieselbe Prüfsumme taucht anderswo auf.  Der Datensatz behält seine Kennung.
5. **Gelöscht** verschwindet aus dem Index.  **Ausnahme:** Ist der Ordner nicht erreichbar oder fehlen auf einmal mehr
   als die Hälfte der Archive (NAS aus, USB-Platte ab), wird nichts gelöscht, sondern gemeldet und nachgefragt.
6. Je Archiv eine Transaktion.  Ein defektes Archiv bekommt den Zustand „Fehler“ mit Grund und hält die übrigen nicht auf.
7. Eine `.zip` ohne `diskarchive.yaml` wird als „kein Archiv“ vermerkt und übergangen.
8. **Archive sind fremde Eingaben:** Grenzen für Anzahl und entpackte Größe, `yaml.CSafeLoader`, nie auf die Platte
   entpacken, jede Prüfsumme beim Lesen gegenrechnen.

## 6. Aufträge

Eine Warteschlange, ein Auftrag zur Zeit am Laufwerk, Abbild-Aufträge mit höchstens zwei Prozessen.  Zustände `wartet`,
`laeuft`, `fertig`, `fehler`, `abgebrochen`; der Verlauf übersteht einen Neustart, ein unterbrochener Auftrag wird `fehler`.

| Auftrag | Ablauf |
|---|---|
| **Abbild archivieren** | Datei(en) aus dem *Eingangsordner*, per Hochladen im Browser oder über den Dateidialog des Launchers → `app.disktool.archive` |
| **Diskette archivieren** | Greaseweazle: Beschriftung eingeben → Diskette einlegen → lesen → nächste.  Als **Reihe** mit fortlaufender Nummer, damit ein Kasten Disketten ohne Umwege durchläuft |
| **Angaben ändern** | Titel, Beschreibung, Schlagwörter, Rechner, Ort, Herkunft; auch für mehrere Archive zugleich |
| **Neu auslesen** | Abbild **aus dem Archiv** mit dem heutigen DiskTool erneut auswerten: aktueller Formatname, `disk:`, Dateien, Verzeichnisse |

**Regeln für jedes Schreiben in ein Archiv**

- **Nie an Ort und Stelle:** Teildatei im selben Ordner (Endung `.part`, vom Überwacher übergangen) → vollständig
  gegenprüfen → `os.replace`.  Bei jedem Fehler bleibt das alte Archiv unberührt.
- **Das Abbild bleibt bytegleich** (Prüfsumme vorher = nachher).  Beim Ändern von Angaben gilt das für alle Dateien der
  Diskette; neu geschrieben werden nur `diskarchive.yaml` und das `.txt`.
- **Neu auslesen verwirft nichts stillschweigend.**  Fehlt danach eine Datei, ändert sich ihr Inhalt oder wird kein
  Dateisystem mehr erkannt, hält der Auftrag mit einer Gegenüberstellung an.  `label`, `created`, `provenance`,
  `collection`, `transfer` und Beilagen bleiben; hinzu kommt `refreshed`.
- **Gleichzeitige Änderung:** Die Oberfläche schickt die Prüfsumme des gelesenen Standes mit; passt sie nicht, gibt es
  409 statt Überschreiben.
- Vor Massenläufen über „Neu auslesen“ zeigt ein Probelauf, was sich ändern würde.

## 7. REST-Schnittstelle (`/api/v1`, JSON)

| Methode und Pfad | Zweck |
|---|---|
| `GET /status` | Fassung, Ordner, Zähler, Stand des Abgleichs |
| `GET /suche?q=&in=name,text,angaben&fs=&format=&rechner=&schlagwort=&typ=&von=&bis=&sort=&seite=` | Treffer nach Diskette gruppiert, mit Auszug und Filterzählern |
| `GET /archive` · `GET /archive/{id}` | Liste · eine Diskette mit allen Angaben |
| `GET /archive/{id}/dateien` · `/verzeichnis` | Dateiliste · das `.txt` |
| `GET /archive/{id}/download` · `/abbild` | `.zip` · `.hfe` (beim tar-Satz mit Nummer) |
| `GET /dateien/{id}/vorschau?als=text\|hex` · `/inhalt` | Vorschau · Herunterladen |
| `GET /inhalte/{sha256}` | alle Disketten mit genau dieser Datei |
| `GET /dubletten?art=diskette\|datei` · `GET /filterwerte` | Dubletten · Werte der Auswahlfelder |
| `PATCH /archive/{id}/angaben` · `POST /archive/angaben` | Angaben ändern, einzeln · für mehrere |
| `POST /archive/{id}/neu-auslesen` | Auftrag, wahlweise als Probelauf |
| `GET /eingang` · `POST /eingang` | Eingangsordner · Abbild hochladen |
| `GET\|POST /auftraege` · `GET /auftraege/{id}` · `POST …/abbrechen` · `POST …/antwort` | Warteschlange, Rückfragen („Diskette eingelegt“) |
| `GET /ereignisse` | SSE: Fortschritt, neue und geänderte Archive |
| `POST /index/abgleich` · `POST /export` | sofort abgleichen · Export erzeugen |
| `POST /archive/{id}/oeffnen` | Abbild im DiskTool öffnen, als Kopie über `app/programme.py` |

Fehler einheitlich als `{"fehler": {"kennung": "…", "text": "…"}}`.  Die Beschreibung liegt als `openapi.yaml` bei; ein
Wächter gleicht sie mit der Routentabelle ab.

**Schutz**, denn jede Webseite im Browser kann Anfragen an `127.0.0.1` schicken: Bindung nur an die Schleife, Prüfung von
`Host` (DNS-Rebinding) und `Origin`, Sitzungscookie (`HttpOnly`, `SameSite=Strict`) aus einem Einmalschlüssel im Startlink,
kein CORS.  Adressiert wird nur über Kennungen, nie über Pfade vom Browser.  Disketteninhalte sind fremde Daten: Ausgabe
nur über `textContent`, Herunterladen als Anhang mit `nosniff`, dazu eine strenge CSP.

## 8. Oberflächen

**Browser**

- **Suche** (Startseite): ein Suchfeld, Filter links, Treffer nach Diskette mit den passenden Dateien darunter.  `*.COM`
  sucht nach Muster, `"…"` nach genauem Wortlaut.  Suche und Filter stehen in der Adresse.
- **Diskette:** Angaben (bearbeitbar), Dateiliste, Vorschau, Verzeichnis, Herunterladen, „im DiskTool öffnen“.
- **Datei:** Vorschau als Text oder Hex, „liegt auch auf …“, andere Fassungen gleichen Namens.
- **Dubletten**, **Aufträge** (archivieren, Reihe, Fortschritt), **Pflege** (unbeschriftet, fehlerhaft, veraltet).
- Hell/dunkel nach System, bedienbar mit der Tastatur.

**Launcher:** Archiv- und Eingangsordner wählen, Dienst starten und beenden, *Im Browser öffnen*, Stand des Index,
Meldungen, native Dateidialoge, Einstellungen (Port, Abgleich, Volltext, Laufwerk).  Export und Archivieren stehen nur im Browser.  Eine
zweite Instanz auf derselben Datenbank öffnet nur den Browser der ersten.  Aufruf auch aus *Werkzeuge* der anderen Programme.

## 9. Export und spätere Webanwendung

`diskkatalog_<sammler>_<datum>.zip`: `manifest.json` (Fassung, Sammler, Zeitpunkt, Zähler, Prüfsummen), `disketten.jsonl`,
`dateien.jsonl`, `inhalte.jsonl` (UTF-8, je Zeile ein Datensatz).

- **Sammler** = einmal erzeugte UUID plus Anzeigename.  Schlüssel auf dem Server ist (Sammler, Diskettenkennung).
- **Immer der vollständige Stand** eines Sammlers: Der Server ersetzt dessen Teil in einer Transaktion.  Das ist
  wiederholbar und braucht keine Löschlisten.
- **Zusammenführen über Sammler hinweg** geht über `inhalt_sha256` und die Prüfsummen der Dateien.
- **Datenschutz und Rechte:** `location`, lokale Pfade und Disketten mit `private: true` gehen nie hinaus.  Textinhalte,
  Dateien und Abbilder sind in der Vorgabe **nicht** enthalten, weil die Rechte an der Software ungeklärt sind; Abbilder
  nur auf ausdrückliche Wahl.  Vor dem Schreiben zeigt eine Vorschau, was hinausgeht.
- **Mitgeliefert:** JSON-Schema, Vorschlag `schema_mysql.sql` und ein Beispielexport.  Für MySQL festgehalten: `utf8mb4`,
  Dateinamen mit `utf8mb4_bin` (UNIX unterscheidet Groß und klein), Volltextsuche dort über den eigenen `FULLTEXT`-Index.

Die PHP-Anwendung selbst ist **nicht** Teil dieses Pakets.

## 10. Arbeitspakete

Jedes Paket endet mit Tests, Doku und Commit im Zweig `sammlung`.

| AP | Inhalt | braucht | Umfang | Abnahme |
|---|---|---|---|---|
| **S0** | `create_archive`: unteilbar schreiben; Abschnitt `disk:` in `.yaml` und `.txt` aus einem Datensatz | – | klein | Abbruch mitten im Schreiben lässt das alte Archiv heil; bestehende Archivtests grün |
| **S1** | `archivleser`, `textinhalt`, `datenbank`, Befehl `index` | S0 | mittel | alle 176 Archive ohne Absturz; Neuaufbau ergibt denselben Datenbestand |
| **S2** | Abgleich (§5) und `abfrage`, Befehl `suche` | S1 | mittel | neu, geändert, verschoben, gelöscht, halb kopiert, Ordner weg – je ein Test |
| **S3** | HTTP-Dienst, lesende Endpunkte, Schutz, `openapi.yaml` | S2 | mittel | fremder `Host`/`Origin` und fehlende Anmeldung abgewiesen; läuft mit Python 3.14 ohne OpenSSL |
| **S4** | Web-Oberfläche lesend: Suche, Diskette, Datei, Dubletten | S3 | groß | Suche im echten Browser; Dateiname mit HTML-Inhalt bleibt Text |
| **S5** | Launcher, Konfiguration, eine Instanz, Menü *Werkzeuge* | S3 | mittel | Start, Ordnerwahl, Beenden ohne verwaisten Prozess |
| — | **Meilenstein 1: Sammlung durchsuchbar** | S0–S5 | | Probe des Anwenders am eigenen Bestand |
| **S6** | `archiv_aendern`: Angaben ändern; Endpunkte und Formulare, auch für mehrere | S4 | mittel | Abbild und Dateien bytegleich; 409 bei veraltetem Stand |
| **S7** | Warteschlange, Abbild archivieren, Eingangsordner, Hochladen, SSE | S4 | mittel | Abbruch hinterlässt nichts; Neustart mit laufendem Auftrag |
| **S8** | Neu auslesen mit Probelauf und Gegenüberstellung | S6, S7 | mittel | altes Archiv erhält neue Formatnamen; Dateiverlust hält an |
| **S9** | Diskette vom Laufwerk, Reihe; `--progress=json` in `physical_cli` | S7 | mittel | mit Ersatzgerät ohne `greaseweazle` getestet; **Geräteprobe durch den Anwender** |
| — | **Meilenstein 2: Sammlung pflegbar** | S6–S9 | | |
| **S10** | Export, JSON-Schema, MySQL-Vorschlag, Beispiel | S6 | mittel | Export prüft gegen das Schema; Einspielen in MariaDB, zweimal mit gleichem Ergebnis; nichts Privates enthalten |
| **S11** | Paket: Starter, Startmenü, `slim.py`, Rauchtest, Handbuch, `CLAUDE.md`, Merkposten | S5–S10 | mittel | `py_packaging`, MSVC-/Paketprobe der CI |

S4 und S5 sowie S6 und S7 sind voneinander unabhängig.  Zusammengeführt werden kann schon nach Meilenstein 1.

## 11. Prüfung

- Testebene `tests/python/` (`py_diskkatalog_*`), Fachlabel `fach_diskkatalog` samt Eintrag in `tools/test_auswahl.py`.
- Testarchive entstehen im Test über `create_archive` aus Fixtures: je eines für CP/M, UDOS, WEGA, FAT und tar-Satz, dazu
  ein nachgestelltes altes Archiv ohne `disk:`.  Die 176 echten Archive bleiben lokal; der Lauf darüber überspringt sich.
- HTTP-Tests nur auf der Schleife mit Port 0.  Der Mengentest (1000 erzeugte Archive) läuft als `slow`.
- Oberfläche: Rauchtest mit Chromium ohne Fenster, übersprungen, wenn keiner da ist.
- Die Regel „keine Umlaute im Code“ gilt auch für JS und CSS; Oberflächentexte sind ausgenommen (S4 ergänzt
  `tools/umlaute_ersetzen.py`, falls es diese Endungen nicht richtig trennt).

## 12. Risiken

| Risiko | Vorkehrung |
|---|---|
| Schreiben beschädigt ein Archiv | Teildatei, Gegenprüfung, `os.replace`; S0 und S6 vor jeder Massenfunktion |
| NAS aus → Index leer | Schwelle in §5 Nr. 5 |
| Zeichensätze machen die Volltextsuche unscharf | Rohfassung bleibt immer mit im Index; Regeln am echten Bestand prüfen |
| Greaseweazle ist von DiskTool oder Emulator belegt | Auftrag meldet den Grund und bietet Wiederholen an |
| Port belegt | nächster freier; der Launcher kennt die Adresse |

## 13. Offene Fragen an den Anwender

Bis zu einer anderen Entscheidung gilt die Annahme.

| Nr. | Frage | Annahme |
|---|---|---|
| F1 | Name des Programms | **entschieden 2026-12-29:** DiskKatalog / `diskkatalog` |
| F2 | Dürfen gepflegte Angaben **in die Archivdateien** geschrieben werden? | ja (E1); die `.zip` ändern sich dabei |
| F3 | Ein Archivordner oder mehrere? | einer mit Unterordnern; das Schema lässt mehrere zu |
| F4 | Volltextsuche in den Dateien ab Werk an? | ja |
| F5 | Zugriff von anderen Geräten im Heimnetz? | nein, nur dieser Rechner |
| F6 | Fehlen Felder in `collection:` (Zustand, Hersteller, Bild des Aufklebers)? | wie §4.1; Weiteres geht additiv |
