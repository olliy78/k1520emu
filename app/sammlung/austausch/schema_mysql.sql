-- K1520 Sammlung: Vorschlag fuer die Datenbank des Webservers (MySQL 8 / MariaDB 10.5+).
-- Der Server darf frei abweichen; verbindlich ist nur das Austauschformat (README.md).
-- utf8mb4_bin, weil UNIX-Disketten Gross- und Kleinschreibung unterscheiden.
-- Zeiten in UTC.  Wiederholt ausfuehrbar.

CREATE TABLE IF NOT EXISTS sammler (
    sammler_id  VARCHAR(64)  NOT NULL,
    name        VARCHAR(191) NOT NULL DEFAULT '',
    stand       DATETIME     NULL,                  -- manifest.erstellt
    PRIMARY KEY (sammler_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

-- ueber alle Sammler hinweg: gleicher Inhalt = eine Zeile
CREATE TABLE IF NOT EXISTS inhalt (
    sha256      CHAR(64)        NOT NULL,
    groesse     BIGINT UNSIGNED NOT NULL,
    art         VARCHAR(16)     NOT NULL,
    kodierung   VARCHAR(16)     NOT NULL DEFAULT '',
    PRIMARY KEY (sha256)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS diskette (
    sammler_id         VARCHAR(64)     NOT NULL,
    kennung            VARCHAR(191)    NOT NULL,
    kennung_abgeleitet BOOLEAN         NOT NULL,
    anzeige            VARCHAR(512)    NOT NULL,
    titel              VARCHAR(512)    NOT NULL DEFAULT '',
    beschriftung       VARCHAR(512)    NOT NULL DEFAULT '',
    quelle             VARCHAR(512)    NOT NULL DEFAULT '',
    erstellt           DATETIME        NULL,
    transfer           VARCHAR(16)     NOT NULL DEFAULT '',
    generator          VARCHAR(191)    NOT NULL DEFAULT '',
    format             VARCHAR(64)     NOT NULL DEFAULT '',
    dateisystem        VARCHAR(64)     NOT NULL DEFAULT '',
    fs_typ             VARCHAR(16)     NOT NULL DEFAULT '',
    gesamt             BIGINT UNSIGNED NULL,
    belegt             BIGINT UNSIGNED NULL,
    frei               BIGINT UNSIGNED NULL,
    inhalt_sha256      VARCHAR(64)     NOT NULL DEFAULT '',
    beschreibung       MEDIUMTEXT      NOT NULL,
    betriebssystem     VARCHAR(191)    NOT NULL DEFAULT '',
    herkunft           JSON            NOT NULL,
    dateizahl          INT UNSIGNED    NOT NULL,
    PRIMARY KEY (sammler_id, kennung),
    KEY diskette_inhalt (inhalt_sha256),
    FULLTEXT KEY diskette_suche (anzeige, titel, beschriftung, beschreibung),
    CONSTRAINT diskette_sammler FOREIGN KEY (sammler_id)
        REFERENCES sammler (sammler_id) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS diskette_schlagwort (
    sammler_id  VARCHAR(64)  NOT NULL,
    kennung     VARCHAR(191) NOT NULL,
    schlagwort  VARCHAR(191) NOT NULL,
    PRIMARY KEY (sammler_id, kennung, schlagwort),
    CONSTRAINT schlagwort_diskette FOREIGN KEY (sammler_id, kennung)
        REFERENCES diskette (sammler_id, kennung) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS diskette_rechner (
    sammler_id  VARCHAR(64)  NOT NULL,
    kennung     VARCHAR(191) NOT NULL,
    rechner     VARCHAR(191) NOT NULL,
    PRIMARY KEY (sammler_id, kennung, rechner),
    CONSTRAINT rechner_diskette FOREIGN KEY (sammler_id, kennung)
        REFERENCES diskette (sammler_id, kennung) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS abbild (
    sammler_id  VARCHAR(64)     NOT NULL,
    kennung     VARCHAR(191)    NOT NULL,
    nr          INT UNSIGNED    NOT NULL,
    groesse     BIGINT UNSIGNED NOT NULL,
    sha256      CHAR(64)        NOT NULL,
    datei       VARCHAR(128)    NOT NULL DEFAULT '',
    PRIMARY KEY (sammler_id, kennung, nr),
    KEY abbild_sha (sha256),
    CONSTRAINT abbild_diskette FOREIGN KEY (sammler_id, kennung)
        REFERENCES diskette (sammler_id, kennung) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;

CREATE TABLE IF NOT EXISTS datei (
    sammler_id  VARCHAR(64)     NOT NULL,
    kennung     VARCHAR(191)    NOT NULL,
    pfad        VARCHAR(500)    NOT NULL,          -- 64+191+500 Zeichen: Grenze des Schluessels
    ordner      VARCHAR(500)    NOT NULL DEFAULT '',
    name        VARCHAR(255)    NOT NULL,
    disk_name   VARCHAR(255)    NOT NULL DEFAULT '',
    sha256      CHAR(64)        NOT NULL,
    groesse     BIGINT UNSIGNED NOT NULL,
    typ         VARCHAR(32)     NOT NULL DEFAULT '',
    attribute   VARCHAR(64)     NOT NULL DEFAULT '',
    datum       VARCHAR(64)     NOT NULL DEFAULT '',
    beschaedigt BOOLEAN         NOT NULL DEFAULT 0,
    PRIMARY KEY (sammler_id, kennung, pfad),
    KEY datei_sha (sha256),
    KEY datei_name (name),
    FULLTEXT KEY datei_suche (name),
    CONSTRAINT datei_diskette FOREIGN KEY (sammler_id, kennung)
        REFERENCES diskette (sammler_id, kennung) ON DELETE CASCADE,
    CONSTRAINT datei_inhalt FOREIGN KEY (sha256) REFERENCES inhalt (sha256)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_bin;
