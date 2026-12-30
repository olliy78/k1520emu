# 54a — DiskKatalog: Arbeitspakete und Schnittstellen

Ergänzt `54_diskkatalog.md` (dort: Was und Warum; hier: wer schreibt welche Datei, und wie passen die Teile zusammen).
Die Annahmen F1–F6 aus §13 gelten.  Jedes Paket ist einzeln an einen Agenten übergebbar.

## 1. Regeln für jedes Paket

1. Arbeitsbaum `~/projects/a5120emu-sammlung`, Zweig `sammlung`.  **Nur die eigenen Dateien ändern** (Spalte „Dateien“);
   andere Agenten arbeiten gleichzeitig im selben Baum.  Fehlt etwas im Vertrag oder ist er falsch: nicht umgehen, sondern melden.
2. **Nicht committen, kein `git stash/checkout/reset`, kein `tools/dev.sh`, kein cmake.**  Das macht die Koordination.
3. Testen: `QT_QPA_PLATFORM=offscreen venv/bin/python3 -m pytest -q -p no:cacheprovider tests/python/test_<modul>.py`.
   Prozesse nur über ihre eigene PID beenden, nie `pgrep -f`/`pkill -f`.
4. **Keine Umlaute** in Quelltext, Kommentaren, Tests, JS- und CSS-Kommentaren (ae/oe/ue/ss).  Umlaute nur in Texten, die
   der Anwender in der Oberfläche liest, und in `.md`.  Prüfen: `python3 tools/umlaute_ersetzen.py --trocken <dateien>`.
5. Deutsch; Kommentare nur für das Warum.  Keine neue Paketabhängigkeit (Standardbibliothek, PyYAML, PySide6).
   Lauffähig unter Python 3.10–3.14, Linux und Windows (`os.replace`, `pathlib`, Kodierung immer angeben).
6. Tests: jede Zusage des Pakets und jeder Fehlerweg hat einen Fall.  Kein `sleep` als Synchronisation, keine festen Ports
   (Port 0, nur 127.0.0.1), nichts außerhalb von `tmp_path`, ein Modul unter 30 s.  Native Bibliothek nur mit
   `@requires_disk` (aus `conftest`).  Ein Test darf nie gelockert werden, um grün zu werden.
7. Rückmeldung: geänderte Dateien, Testergebnis (Zahl), Abweichungen vom Vertrag, offene Punkte.

## 2. Feststehender Vertragscode (nicht ändern)

`app/diskkatalog/modelle.py` · `schema.sql` · `datenbank.py` (`Datenbank`, `jetzt()`) · `ereignisse.py` ·
`tests/python/diskkatalog_hilfe.py` (`baue_archiv`).

## 3. Schnittstellen der Module

### 3.1 Archivleser, Text, Katalog (A2)

```python
# katalog.py - liest data/formats.yaml ueber app.paths.formats_file(), ohne native Bibliothek, einmal je Prozess
format_aufloesen(name) -> str          # Alias -> heutiger Name; Unbekanntes unveraendert
dateisystem_aufloesen(name) -> str
fs_typ(profil) -> str                  # 'cpm', 'udos', 'wega', 'tar', ...; '' unbekannt
anzeige(name) -> str                   # Kapazitaet · Rechner · Titel (app.katalog_anzeige); Rueckfall: Name
# textinhalt.py
analysiere(roh: bytes, sha256: str) -> InhaltSatz      # §4.3; Text hoechstens 1 MiB
vorschau_text(roh: bytes) -> tuple[str, str]           # (Text mit \n, Kodierung), auch fuer Binaeres nie Fehler
# archivleser.py
lies_archiv(pfad, *, bekannt=frozenset(), mit_text=True) -> ArchivSatz   # KeinArchiv, ArchivDefekt
      # bekannt: sha256, deren InhaltSatz der Aufrufer schon hat (geprueft wird trotzdem, analysiert nicht)
lies_eintrag(pfad, eintrag, sha256=None, grenze=64 MiB) -> bytes         # Vorschau/Download; ArchivDefekt
GRENZE_EINTRAEGE = 100_000; GRENZE_ENTPACKT = 512 MiB
```

`fs_typ` „unerkannt“ ist `''`; fehlt `disk:`, kommen Format, Dateisystem und Belegung aus dem Kopf des `.txt` (nur, wenn
dort wirklich ein Name steht).  Abgeleitete Kennung: `uuid5(NAMENSRAUM, "abbild:"+sha)` des einzigen Abbilds, sonst
`"satz:"+` aller Abbilder, sonst `"inhalt:"+inhalt_sha256`, sonst `"zip:"+sha` der Datei.  `anzeige`: Titel → Beschriftung →
`provenance.set_name` (mit Disk-Nummer, wenn vorhanden) → `provenance.web_label` → Dateiname ohne `.zip`.

### 3.2 Index (A3)

```python
class Abgleich:
    __init__(self, db, ordner, ereignisse, *, unterordner=True, volltext=True)
    lauf(self, *, loeschen_bestaetigt=False) -> dict
        # {neu, geaendert, verschoben, geloescht, unveraendert, fehler, wartend, rueckfrage: int, ordner_fehlt: bool, dauer}
    aufnehmen(self, rel_pfad) -> int       # eine Datei sofort, ohne Ruhefrist (nach eigenem Schreiben); archiv.id
class Ueberwacher:                         # Faden; ruft lauf() alle `intervall` s
    __init__(self, abgleich, intervall=10.0); start(); stop(); anstossen(loeschen_bestaetigt=False)
    letzter: dict; laeuft: bool
```

Ereignisse: `abgleich` (Ergebnis), `archiv` `{id, art: neu|geaendert|verschoben|geloescht}`, `abgleich_fortschritt` `{erledigt, gesamt}`.
Pfad vergleichen in Unicode-NFC.  `archiv.id` bleibt bei Änderung und Verschieben gleich.

### 3.3 Abfrage (A4) — liefert genau das JSON der Schnittstelle (§4)

```python
suche(con, q='', bereiche=('name','text','angaben'), filter=None, sort='relevanz', seite=1, je_seite=50) -> dict
archiv_liste(con, filter=None, sort='anzeige', seite=1, je_seite=50, zustand=None) -> dict
archiv(con, id) -> dict | None;  dateien(con, id) -> list;  datei(con, id) -> dict | None
inhalt(con, sha256) -> dict | None;  fassungen(con, name) -> list
dubletten(con, art, seite=1, je_seite=50) -> dict;  filterwerte(con) -> dict
pflege(con, art, seite=1, je_seite=50) -> dict;  zaehler(con) -> dict
```

`filter`: `fs, format, rechner, schlagwort, typ` (Listen: innerhalb ODER, untereinander UND), `von`, `bis` (Datum von `erstellt`).

### 3.4 Archive ändern (A1, A7)

```python
# app/disktool/archive.py (A1)
disk_angaben(tool) -> dict                 # Abschnitt disk:
zip_schreiben(ziel, fuellen)               # fuellen(ZipFile) in <ziel>.part im selben Ordner, testzip, fsync, os.replace
# app/disktool/archiv_aendern.py (A7)
angaben_aendern(pfad, aenderung: dict, *, kennung=None, erwartet_sha256=None) -> str        # neue sha256 der .zip
      # Schluessel: modelle.ANGABEN; ArchivGeaendert (kennung 'veraltet') bei anderer sha256
neu_auslesen(pfad, *, probelauf=False, verlust_erlaubt=False, erwartet_sha256=None) -> dict   # Vergleich, s. u.
```

Vergleich: `{geaendert: bool, uebernommen: bool, verlust: bool, format: [alt, neu], dateisystem: [alt, neu], dateien:
{neu: [...], fehlt: [...], anders: [...]}, hinweise: [...]}`.  `verlust` = fehlende oder andere Datei oder kein Dateisystem mehr.

### 3.5 Zeilenprotokoll der Unterprozesse (A1, A7 schreiben; A6 liest)

Mit `--progress=json` steht auf stdout je Zeile ein JSON-Objekt (UTF-8, sofort geleert), sonst nichts; Ausgang wie bisher.

| `art` | weitere Schlüssel |
|---|---|
| `fortschritt` | `anteil` 0..1, `text` |
| `meldung` | `text` |
| `fertig` | `archiv` (Pfad), `sha256` der `.zip`; bei Neu auslesen `vergleich` |
| `fehler` | `kennung`, `text` |

Aufrufe: `python -m app.disktool.archive ABBILD ZIEL [--satz …] [--bezeichnung …] [--force] --progress=json` ·
`python app/disktool/main.py --physical archive ZIEL --label … --drive a … --progress=json` ·
`python -m app.disktool.archiv_aendern neu-auslesen ARCHIV [--probelauf] [--verlust-erlaubt] --progress=json`.

### 3.6 Aufträge (A6)

```python
class Auftraege:
    __init__(self, db, ereignisse, *, archiv_ordner: Path, eingang_ordner: Path | None, nach_archiv=None, laufwerk=None)
        # nach_archiv(rel_pfad) nach jedem geschriebenen Archiv; laufwerk: dict der Laufwerkseinstellungen
    start(); stop()
    anlegen(art, angaben) -> dict          # prueft Angaben, SammlungFehler('angaben_ungueltig', …)
    abbrechen(id); antworten(id, antwort: dict); auftrag(id) -> dict | None; liste(offen=None, grenze=100) -> list
```

| `art` | `angaben` | Rückfrage → `antwort` |
|---|---|---|
| `abbild_archivieren` | `dateien: [Name im Eingang]` (mehrere = tar-Satz), `beschriftung`, `ziel` (rel., wahlfrei), `angaben` (wie PATCH) | – |
| `diskette_archivieren` | `beschriftung`, `reihe: {anzahl, start}` wahlfrei, `ziel`, `angaben` | `{art: einlegen, nr, beschriftung}` → `{weiter: true, beschriftung?}`, `{ueberspringen: true}` oder `{ende: true}` |
| `neu_auslesen` | `archive: [id]`, `probelauf` | `{art: verlust, archiv, vergleich}` → `{uebernehmen: bool}` |

Ziel vorhanden → freier Name mit `_2`, `_3`; nie überschreiben.  Ereignis `auftrag` = Auftrag wie in §4, höchstens 5 je Sekunde.
Ein archiviertes Abbild bleibt im Eingangsordner liegen.

### 3.7 HTTP-Grundlage und Konfiguration (A5)

```python
# konfig.py: diskkatalog.yaml in app.paths.config_dir(); Umgebung DISKKATALOG_KONFIG biegt um
@dataclass Konfig: archiv_ordner='', eingang_ordner='', unterordner=True, intervall=10.0, volltext=True, port=0,
                   sammler_id='', sammler_name='', datenbank='', laufwerk={'drive':'a','cyls':80,'heads':2}, fenster={}
laden(pfad=None) -> Konfig;  schreiben(konfig, pfad=None)      # unteilbar; Unbekanntes bleibt erhalten
datenbank_pfad(konfig) -> Path                                 # Vorgabe: Benutzerdaten/diskkatalog/diskkatalog.sqlite
# http/router.py
class HttpFehler(Exception): status, kennung, text
class Anfrage: methode, pfad, werte: dict[str,str], query: dict[str, list[str]], kopf; json() -> dict; strom, laenge
      # q(name, vorgabe='') · qn(name, vorgabe, min, max) ganze Zahl · ql(name) Liste (mehrfach oder mit Komma)
class Antwort: json(daten, status=200) · bytes_(daten, typ, name=None, anhang=True) · datei(pfad, typ, name) · leer()
class Router: route(methode, '/api/v1/archive/{id:int}', kurz='…') als Dekorator; routen -> Liste
# http/server.py
class HttpDienst(router, *, web: Path, ereignisse, port=0, db=None): start(); stop(); port; startlink() -> str; zugang -> str
```

`/api/…` verlangt das Cookie; `/?schluessel=…` tauscht den Einmalschlüssel gegen das Cookie und leitet auf `/` um.
`POST /api/v1/startlink` geht mit Kopf `X-DiskKatalog-Zugang: <zugang>` statt Cookie (zweite Instanz).  Schreibende Methoden brauchen
`Content-Type: application/json` (Hochladen: `application/octet-stream`) und, wenn vorhanden, einen eigenen `Origin`.

### 3.8 Dienst (A8), Export (A9)

```python
# dienst.py
class Dienst: __init__(self, konfig, *, web=None); start(); stop(); adresse; startlink(); status() -> dict
              ereignisse, db, abgleich, ueberwacher, auftraege; konfig_uebernehmen(konfig)
laufende_instanz(konfig) -> str | None      # Startlink der schon laufenden, sonst None (Datei <datenbank>.instanz, 0600)
# export.py
vorschau(con, *, abbilder=False) -> dict;  exportiere(con, ziel, *, sammler_id, sammler_name, archiv_ordner, abbilder=False) -> dict
```

## 4. JSON der Schnittstelle

Seitenweise Antworten: `{treffer: […], gesamt, seite, je_seite}`.  Leeres ist `""`, `[]` oder `null` (Zahlen), nie weggelassen.

| Name | Felder |
|---|---|
| **ArchivKurz** | `id, kennung, anzeige, titel, beschriftung, pfad, zustand, fehler, format, format_anzeige, dateisystem, dateisystem_anzeige, fs_typ, rechner[], schlagworte[], betriebssystem, erstellt, dateizahl, belegt, frei, gesamt, privat` |
| **Archiv** | ArchivKurz + `quelle, transfer, generator, indiziert, sha256, groesse, inhalt_sha256, beschreibung, ort, hat_disk, kennung_abgeleitet, herkunft{}, abbilder[{nr, pfad, groesse, sha256}], gleiche[ArchivKurz]` |
| **Datei** | `id, archiv_id, ordner, name, disk_name, pfad, groesse, sha256, typ, attribute, datum, beschaedigt, art, kodierung, vorkommen` |
| **Treffer** (suche) | `{archiv: ArchivKurz, gruende: ["name","text","angaben"], dateien: [Datei + auszug, grund], dateien_gesamt}`, höchstens 10 Dateien; Antwort dazu `filter: Filterwerte` der Treffer |
| **Auszug** | Liste von `{t: Text, m: bool}` (m = Fundstelle); nie HTML |
| **Filterwerte** | `{fs[], format[], rechner[], schlagwort[], typ[]}`, je `{wert, anzeige, anzahl}` |
| **Inhalt** | `{sha256, groesse, art, kodierung, vorkommen: [Datei + archiv: ArchivKurz]}` |
| **Dublette** | `diskette`: `{grund: abbild\|inhalt\|kennung, schluessel, archive: [ArchivKurz]}` · `datei`: `{sha256, name, groesse, anzahl}` |
| **pflege** | `art=unbeschriftet\|fehler\|veraltet` → Seite von ArchivKurz |
| **Auftrag** | `id, art, angaben{}, zustand, anteil, meldung, frage\|null, ergebnis\|null, protokoll, erstellt, begonnen, beendet` |
| **Status** | `fassung, archiv_ordner, eingang_ordner, zaehler{archive, dateien, inhalte, fehler, kein_archiv}, abgleich{laeuft, letzter}, greaseweazle: bool, sammler_name` |
| **Vorschau** | `als=text`: `{text, kodierung, gekuerzt}` · `als=hex`: `{zeilen: [{adresse, hex, zeichen}], gekuerzt}` |

Zusätzlich zu §7: `GET /pflege?art=` · `GET /fassungen?name=` · `GET /dateien/{id}` · `GET /archive/{id}/abbild?nr=1` ·
`GET /export/vorschau` · `POST /index/abgleich {loeschen_bestaetigt}` · `POST /archive/angaben {archive: [id], aenderung}` ·
`PATCH /archive/{id}/angaben {aenderung, erwartet_sha256}` · `POST /eingang?name=` (Rohbytes) · `GET /export/{name}` (Herunterladen).
Fehler: 400 `anfrage_ungueltig`, 401 `anmeldung`, 403 `herkunft`, 404 `nicht_gefunden`, 409 `veraltet`, 413 `zu_gross`, 500 `intern`.

## 5. Pakete

| Paket | deckt | Dateien (nur diese) | Welle |
|---|---|---|---|
| **A1** Archiv schreiben | S0, Teil S9 | `app/disktool/archive.py`, `app/disktool/physical_cli.py`, `app/disktool/main.py` (nur falls für `--progress` nötig), `tools/k1520disktool.md`, `doc/design/13_k1520disktool.md` §24, `tests/python/test_archiv_schreiben.py` | 1 |
| **A2** Archiv lesen | S1 | `app/diskkatalog/{archivleser,textinhalt,katalog}.py`, `tests/python/test_diskkatalog_leser.py` | 1 |
| **A3** Index | S1, S2 | `app/diskkatalog/index.py`, `tests/python/test_diskkatalog_index.py` | 1 |
| **A4** Abfrage | S2 | `app/diskkatalog/abfrage.py`, `tests/python/test_diskkatalog_abfrage.py` | 1 |
| **A5** HTTP, Konfiguration | S3 | `app/diskkatalog/konfig.py`, `app/diskkatalog/http/{router,server}.py`, `tests/python/test_diskkatalog_http.py` | 1 |
| **A6** Aufträge | S7, S9 | `app/diskkatalog/auftraege.py`, `tests/python/test_diskkatalog_auftraege.py` | 1 |
| **A7** Archiv ändern | S6, S8 | `app/disktool/archiv_aendern.py`, `tests/python/test_archiv_aendern.py` | 2 (nach A1) |
| **A8** Dienst, Endpunkte | S3, S6 | `app/diskkatalog/{dienst,main}.py`, `app/diskkatalog/http/{api.py,openapi.yaml}`, `tests/python/test_diskkatalog_dienst.py` | 2 |
| **A9** Export | S10 | `app/diskkatalog/export.py`, `app/diskkatalog/austausch/*`, `tests/python/test_diskkatalog_export.py` | 2 |
| **A10** Web-Oberfläche | S4, S6, S7, S8 | `app/diskkatalog/web/**`, `tests/python/test_diskkatalog_web.py` | 2 |
| **A11** Launcher | S5 | `app/diskkatalog/ui/**`, `run_diskkatalog.sh`, `app/programme.py`, Werkzeugmenüs (`actions.py` u. a.), `tests/python/{test_diskkatalog_gui,test_programme}.py` | 3 |
| **A12** Paket, Handbuch | S11 | `packaging/**`, `.github/workflows/*`, `app/diskkatalog/help/handbuch.md`, `tests/python/{test_packaging,test_help}.py`, `tools/test_auswahl.py`, `tests/python/CMakeLists.txt` | 3 |
| **A13** Gesamtprobe | alle | `tests/python/test_diskkatalog_gesamt.py`; Fehlerbehebung nach Absprache | 4 |

### Abnahme je Paket

- **A1:** Abbruch beim Schreiben (Ausnahme mitten in `fuellen`) lässt das alte Archiv bytegleich und keine `.part` zurück;
  `disk:` und `.txt` nennen dasselbe; tar-Satz, UDOS (zwei Seiten) und Diskette ohne Dateisystem; Protokollzeilen sind einzeln
  gültiges JSON, auch im Fehlerfall; alle bestehenden Archivtests grün.
- **A2:** altes und neues Archiv; alle Fehlerfälle (kein ZIP, abgeschnitten, falsche Prüfsumme, `..`-Pfad, fehlender Eintrag,
  Bombe über der Grenze, falsche YAML-Typen, unbekannte höhere Fassung); Umlautregel an deutschem Text und an C-Quelltext;
  Lauf über den echten Bestand, sofern vorhanden (`DISKKATALOG_BESTAND`).
- **A3:** neu, geändert, verschoben, gelöscht, wächst noch, Ordner weg, über die Hälfte weg, defekt, wieder heil, kopiert;
  Neuaufbau ergibt denselben Datenbestand; Abgleich ohne Änderung öffnet keine `.zip`; keine verwaisten Inhalte oder Suchzeilen.
- **A4:** jede Suchform, jeder Filter, Sortierung, Seiten; Sonderzeichen in `q` (`"`, `*`, `-`, `(`, `NEAR`, `%`, `_`) nie ein
  SQL-Fehler; 1000 Archive mit 60 000 Dateien: jede Suche unter 1 s.
- **A5:** fremder `Host`, fremder `Origin`, ohne/mit falschem Cookie, verbrauchter Schlüssel, Pfadausbruch bei statischen
  Dateien, zu großer Körper, SSE mit Trennung des Lesers, sauberes Ende ohne hängenden Faden; läuft ohne `ssl`/`_hashlib`.
- **A6:** Erfolg, Fehler, Abbruch (Prozess wirklich beendet, keine Reste), Neustart mit laufendem Auftrag, Reihe mit
  Überspringen und Ende, höchstens ein Laufwerksauftrag; Zeilen, die kein JSON sind, brechen nichts ab.
- **A7:** Abbild und Dateien bytegleich; jede Angabe setzen, ändern, löschen; `veraltet`; altes Archiv ohne `disk:`; Beilagen,
  `label`, `created`, `provenance`, `collection` überleben das Neu-Auslesen; Verlust hält an; Satzarchiv.
- **A8:** jeder Endpunkt mit Gut- und Fehlerfall; `openapi.yaml` = Routentabelle; kein absoluter Pfad in Antworten außer
  den Ordnern im Status; Kommandozeile `index`, `suche`, `dienst`.
- **A9:** gültig gegen das Schema; nichts Privates, kein `ort`, keine lokalen Pfade; gleicher Bestand → gleiche Datenzeilen;
  Einspielprobe in MariaDB, sofern vorhanden.
- **A10:** Browserprobe (Chromium ohne Fenster) für Suche, Diskette, Datei, Bearbeiten, Aufträge; feindliche Namen und
  Inhalte bleiben Text; kein `innerHTML`; keine fremde Adresse.
- **A11:** Start, Ordnerwahl, Beenden ohne Rest, zweite Instanz, Menüeinträge ohne Tastenkürzel.
- **A12:** `py_packaging`, `py_help`, `py_testauswahl`; Rauchtest in `install.sh`; Webdateien und `schema.sql` im Paket.
- **A13:** voller Weg: Abbild → Auftrag → Index → Suche → Angaben ändern → neu auslesen → Export; echter Bestand.
