-- DiskKatalog: Index ueber die Archive (doc/design/54_diskkatalog.md §4.2).
-- Nur ein Index: passt PRAGMA user_version nicht, wird die Datei neu aufgebaut.
-- Zeiten: ISO 8601 UTC.  Pruefsummen: 64 Hexzeichen, klein.

CREATE TABLE archiv (
    id                 INTEGER PRIMARY KEY,
    pfad               TEXT NOT NULL UNIQUE,      -- relativ zum Archivordner, Trenner '/'
    groesse            INTEGER NOT NULL,
    mtime_ns           INTEGER NOT NULL,
    sha256             TEXT NOT NULL DEFAULT '',  -- der .zip-Datei
    zustand            TEXT NOT NULL,             -- ok | fehler | kein_archiv
    fehler             TEXT NOT NULL DEFAULT '',
    indiziert          TEXT NOT NULL,
    kennung            TEXT NOT NULL DEFAULT '',
    kennung_abgeleitet INTEGER NOT NULL DEFAULT 1,
    anzeige            TEXT NOT NULL DEFAULT '',
    titel              TEXT NOT NULL DEFAULT '',
    beschriftung       TEXT NOT NULL DEFAULT '',
    quelle             TEXT NOT NULL DEFAULT '',
    erstellt           TEXT NOT NULL DEFAULT '',
    transfer           TEXT NOT NULL DEFAULT '',
    generator          TEXT NOT NULL DEFAULT '',
    format             TEXT NOT NULL DEFAULT '',
    dateisystem        TEXT NOT NULL DEFAULT '',
    fs_typ             TEXT NOT NULL DEFAULT '',
    gesamt             INTEGER,
    belegt             INTEGER,
    frei               INTEGER,
    inhalt_sha256      TEXT NOT NULL DEFAULT '',
    verzeichnis_pfad   TEXT NOT NULL DEFAULT '',
    beschreibung       TEXT NOT NULL DEFAULT '',
    betriebssystem     TEXT NOT NULL DEFAULT '',
    ort                TEXT NOT NULL DEFAULT '',
    privat             INTEGER NOT NULL DEFAULT 0,
    hat_disk           INTEGER NOT NULL DEFAULT 0,
    dateizahl          INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX archiv_kennung ON archiv(kennung);
CREATE INDEX archiv_inhalt  ON archiv(inhalt_sha256);
CREATE INDEX archiv_sha     ON archiv(sha256);

CREATE TABLE abbild (
    archiv_id INTEGER NOT NULL REFERENCES archiv(id) ON DELETE CASCADE,
    nr        INTEGER NOT NULL,
    pfad      TEXT NOT NULL,
    groesse   INTEGER NOT NULL,
    sha256    TEXT NOT NULL,
    PRIMARY KEY (archiv_id, nr)
);
CREATE INDEX abbild_sha ON abbild(sha256);

CREATE TABLE inhalt (
    id        INTEGER PRIMARY KEY,
    sha256    TEXT NOT NULL UNIQUE,
    groesse   INTEGER NOT NULL,
    art       TEXT NOT NULL,                      -- text | binaer
    kodierung TEXT NOT NULL DEFAULT ''
);

CREATE TABLE datei (
    id          INTEGER PRIMARY KEY,
    archiv_id   INTEGER NOT NULL REFERENCES archiv(id) ON DELETE CASCADE,
    inhalt_id   INTEGER NOT NULL REFERENCES inhalt(id),
    pfad        TEXT NOT NULL,
    ordner      TEXT NOT NULL DEFAULT '',
    name        TEXT NOT NULL,
    disk_name   TEXT NOT NULL DEFAULT '',
    typ         TEXT NOT NULL DEFAULT '',
    attribute   TEXT NOT NULL DEFAULT '',
    datum       TEXT NOT NULL DEFAULT '',
    beschaedigt INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX datei_archiv ON datei(archiv_id);
CREATE INDEX datei_inhalt ON datei(inhalt_id);
CREATE INDEX datei_name   ON datei(name COLLATE NOCASE);

CREATE TABLE archiv_schlagwort (
    archiv_id  INTEGER NOT NULL REFERENCES archiv(id) ON DELETE CASCADE,
    schlagwort TEXT NOT NULL,
    PRIMARY KEY (archiv_id, schlagwort)
);
CREATE TABLE archiv_rechner (
    archiv_id INTEGER NOT NULL REFERENCES archiv(id) ON DELETE CASCADE,
    rechner   TEXT NOT NULL,
    PRIMARY KEY (archiv_id, rechner)
);
CREATE TABLE herkunft (
    archiv_id  INTEGER NOT NULL REFERENCES archiv(id) ON DELETE CASCADE,
    schluessel TEXT NOT NULL,
    wert       TEXT NOT NULL,                     -- JSON (Text, Zahl, Liste, Tabelle)
    PRIMARY KEY (archiv_id, schluessel)
);

CREATE TABLE auftrag (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    art         TEXT NOT NULL,
    angaben     TEXT NOT NULL,                    -- JSON
    zustand     TEXT NOT NULL,                    -- wartet|laeuft|rueckfrage|fertig|fehler|abgebrochen
    anteil      REAL NOT NULL DEFAULT 0,          -- 0..1
    meldung     TEXT NOT NULL DEFAULT '',
    frage       TEXT NOT NULL DEFAULT '',         -- JSON, nur bei rueckfrage
    ergebnis    TEXT NOT NULL DEFAULT '',         -- JSON
    protokoll   TEXT NOT NULL DEFAULT '',
    erstellt    TEXT NOT NULL,
    begonnen    TEXT NOT NULL DEFAULT '',
    beendet     TEXT NOT NULL DEFAULT ''
);

-- Suchindizes; rowid = id der jeweiligen Tabelle.  Eigene Texte, daher DELETE per rowid erlaubt.
CREATE VIRTUAL TABLE fts_name   USING fts5(name, ordner, tokenize='trigram');
CREATE VIRTUAL TABLE fts_text   USING fts5(text, text_um, tokenize="unicode61 remove_diacritics 2");
CREATE VIRTUAL TABLE fts_archiv USING fts5(anzeige, angaben, tokenize="unicode61 remove_diacritics 2");
