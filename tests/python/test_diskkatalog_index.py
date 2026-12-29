"""Abgleich des Archivordners mit dem Index (app/diskkatalog/index.py, Paket A3).

Alle Faelle laufen mit einem Ersatzleser; liegt der echte ``archivleser`` vor, auch mit ihm.
"""

import hashlib
import json
import os
import shutil
import threading
import time
import unicodedata
import zipfile
from pathlib import Path

import pytest
import yaml

from app.diskkatalog import index
from app.diskkatalog.datenbank import Datenbank
from app.diskkatalog.ereignisse import Ereignisse
from app.diskkatalog.modelle import (AbbildSatz, ArchivDefekt, ArchivSatz, DateiSatz, InhaltSatz,
                                  KeinArchiv, SammlungFehler)
from diskkatalog_hilfe import baue_archiv

try:
    from app.diskkatalog.archivleser import lies_archiv as echter_leser
except ImportError:
    echter_leser = None


def ersatzleser(pfad, *, bekannt=frozenset(), mit_text=True):
    try:
        with zipfile.ZipFile(pfad) as z:
            if "diskarchive.yaml" not in z.namelist():
                raise KeinArchiv()
            d = yaml.safe_load(z.read("diskarchive.yaml"))
            c = d.get("collection") or {}
            s = ArchivSatz(
                kennung=c.get("id") or "abgeleitet:" + Path(pfad).name,
                kennung_abgeleitet="id" not in c,
                anzeige=c.get("title") or d.get("label") or Path(pfad).stem,
                titel=c.get("title", ""), beschriftung=d.get("label", ""),
                quelle=d.get("source", ""), beschreibung=c.get("description", ""),
                ort=c.get("location", ""), betriebssystem=c.get("os", ""),
                schlagworte=c.get("tags", []), rechner=c.get("machines", []),
                herkunft=d.get("provenance", {}))
            if "image" in d:
                s.abbilder.append(AbbildSatz(1, d["image"]["path"], d["image"]["size"],
                                             d["image"]["sha256"]))
            for e in d["files"]:
                roh = z.read(e["path"])
                sha = hashlib.sha256(roh).hexdigest()
                if sha != e["sha256"]:
                    raise ArchivDefekt("Pruefsumme falsch")
                s.dateien.append(DateiSatz(e["path"], e["dir"], e["name"], len(roh), sha))
                if sha not in bekannt:
                    text = all(32 <= b < 127 or b in (10, 13) for b in roh)
                    s.inhalte[sha] = InhaltSatz(
                        sha, len(roh), "text" if text else "binaer", "ascii" if text else "",
                        roh.decode() if text and mit_text else "")
            return s
    except (zipfile.BadZipFile, KeyError) as e:
        raise ArchivDefekt(f"beschaedigt: {e}") from e


LESER = [pytest.param(ersatzleser, id="ersatz"),
         pytest.param(echter_leser, id="echt", marks=pytest.mark.skipif(
             echter_leser is None, reason="archivleser fehlt"))]


class Umgebung:
    def __init__(self, tmp_path, leser, monkeypatch):
        self.ordner = tmp_path / "archive"
        self.ordner.mkdir()
        self.tmp = tmp_path
        self.gelesen = []
        self.leser = leser

        def zaehlen(pfad, **kw):
            self.gelesen.append(Path(pfad).name)
            return self.leser(pfad, **kw)

        monkeypatch.setattr(index, "lies_archiv", zaehlen)
        self.db = Datenbank(tmp_path / "index.sqlite")
        self.ereignisse = Ereignisse()
        self.q = self.ereignisse.abonnieren()
        self.a = index.Abgleich(self.db, self.ordner, self.ereignisse)

    def bau(self, rel, *args, alt=True, **kw):
        p = baue_archiv(self.ordner / rel, *args, **kw)
        if alt:
            altern(p)
        return p

    def viele(self, n):
        return [self.bau(f"a{i:02}.zip", {f"F{i}.TXT": f"inhalt {i}".encode()}) for i in range(n)]

    def sql(self, anweisung, *werte):
        return [tuple(r) for r in self.db.lesen().execute(anweisung, werte)]

    def zeile(self, pfad):
        return self.db.lesen().execute("SELECT * FROM archiv WHERE pfad=?", (pfad,)).fetchone()

    def pfade(self):
        return [r[0] for r in self.sql("SELECT pfad FROM archiv ORDER BY pfad")]

    def meldungen(self, name=None):
        aus = []
        while not self.q.empty():
            n, d = self.q.get()
            if name is None or n == name:
                aus.append((n, d) if name is None else d)
        return aus

    def pruefen(self):
        """Keine verwaisten Inhalte oder Suchzeilen, nichts fehlt."""
        def ids(anweisung):
            return sorted(r[0] for r in self.db.lesen().execute(anweisung))
        assert ids("SELECT id FROM inhalt") == ids("SELECT DISTINCT inhalt_id FROM datei")
        assert ids("SELECT rowid FROM fts_name") == ids("SELECT id FROM datei")
        assert ids("SELECT rowid FROM fts_archiv") == ids("SELECT id FROM archiv WHERE zustand='ok'")
        if self.a.volltext:
            assert ids("SELECT rowid FROM fts_text") == ids("SELECT id FROM inhalt WHERE art='text'")
        assert not self.sql("PRAGMA foreign_key_check")


def altern(pfad, sekunden=3600):
    t = time.time() - sekunden
    os.utime(pfad, (t, t))


def nur(erg, **erwartet):
    """Alle Zaehler ausser den genannten sind 0."""
    zaehler = {k: v for k, v in erg.items() if k not in ("dauer", "ordner_fehlt", "unveraendert")}
    assert zaehler == dict({k: 0 for k in zaehler}, **erwartet)


@pytest.fixture(params=LESER)
def u(request, tmp_path, monkeypatch):
    umgebung = Umgebung(tmp_path, request.param, monkeypatch)
    yield umgebung
    umgebung.db.schliessen()


# --------------------------------------------------------------------- neu / geaendert

def test_neu_fuellt_alle_tabellen_und_suchindizes(u):
    u.bau("sub/eins.zip", {"LIESMICH.TXT": b"Druckertreiber fuer den Plotter", "X.COM": b"\x00\x01"},
          label="Kasten3",
          collection={"id": "k-1", "title": "Grundsoftware", "description": "vom Original",
                      "tags": ["system", "system"], "machines": ["k8915"], "os": "SCPX",
                      "location": "Fach12"},
          provenance={"set_name": "Nachlass", "disks": [1, 2]})
    erg = u.a.lauf()
    nur(erg, neu=1)
    assert erg["ordner_fehlt"] is False
    z = u.zeile("sub/eins.zip")
    assert (z["zustand"], z["kennung"], z["dateizahl"], z["titel"]) == ("ok", "k-1", 2,
                                                                       "Grundsoftware")
    assert z["sha256"] == hashlib.sha256((u.ordner / "sub/eins.zip").read_bytes()).hexdigest()
    assert z["indiziert"].endswith("Z")
    assert u.sql("SELECT nr FROM abbild") == [(1,)]
    assert u.sql("SELECT schlagwort FROM archiv_schlagwort") == [("system",)]
    assert u.sql("SELECT rechner FROM archiv_rechner") == [("k8915",)]
    assert json.loads(u.sql("SELECT wert FROM herkunft WHERE schluessel='disks'")[0][0]) == [1, 2]
    assert u.sql("SELECT name FROM fts_name WHERE fts_name MATCH 'MICH'") == [("LIESMICH.TXT",)]
    assert u.sql("SELECT count(*) FROM fts_text WHERE fts_text MATCH 'plotter'") == [(1,)]
    for wort in ("Grundsoftware", "Kasten3", "original", "system", "k8915", "SCPX", "Fach12",
                 "quelle", "sub", "Nachlass", "2"):
        assert u.sql("SELECT rowid FROM fts_archiv WHERE fts_archiv MATCH ?", f'"{wort}"'), wort
    ereignisse = u.meldungen()
    assert ("archiv", {"id": z["id"], "art": "neu"}) in ereignisse
    assert ("abgleich_fortschritt", {"erledigt": 1, "gesamt": 1}) in ereignisse
    assert ereignisse[-1] == ("abgleich", erg)
    u.pruefen()


def test_ohne_aenderung_wird_keine_zip_geoeffnet(u, monkeypatch):
    u.viele(3)
    u.a.lauf()
    u.gelesen.clear()
    echt = open

    def kein_oeffnen(pfad, *a, **kw):
        assert not str(pfad).endswith(".zip"), pfad
        return echt(pfad, *a, **kw)

    monkeypatch.setattr("builtins.open", kein_oeffnen)
    monkeypatch.setattr(zipfile, "ZipFile", None)
    erg = u.a.lauf()
    nur(erg)
    assert erg["unveraendert"] == 3 and u.gelesen == []


def test_geaendert_behaelt_id_und_raeumt_alte_inhalte_ab(u):
    u.bau("a.zip", {"ALT.TXT": b"altertext", "BLEIBT.TXT": b"bleibt"}, collection={"tags": ["x"]})
    u.a.lauf()
    alt_id = u.zeile("a.zip")["id"]
    u.bau("a.zip", {"NEU.TXT": b"neuertext", "BLEIBT.TXT": b"bleibt"})
    altern(u.ordner / "a.zip", 1000)
    nur(u.a.lauf(), geaendert=1)
    assert u.zeile("a.zip")["id"] == alt_id
    assert sorted(u.sql("SELECT name FROM datei")) == [("BLEIBT.TXT",), ("NEU.TXT",)]
    assert u.sql("SELECT count(*) FROM fts_text WHERE fts_text MATCH 'altertext'") == [(0,)]
    assert u.sql("SELECT * FROM archiv_schlagwort") == []
    u.pruefen()


def test_inhalt_wandert_im_selben_lauf_zwischen_archiven(u):
    u.bau("a.zip", {"X.TXT": b"wanderer"})
    u.bau("b.zip", {"Y.TXT": b"anderes"})
    u.a.lauf()
    u.bau("a.zip", {"Z.TXT": b"ersatz"})
    u.bau("b.zip", {"X.TXT": b"wanderer"})
    for p in ("a.zip", "b.zip"):
        altern(u.ordner / p, 500)
    nur(u.a.lauf(), geaendert=2)
    assert u.sql("SELECT count(*) FROM fts_text WHERE fts_text MATCH 'wanderer'") == [(1,)]
    u.pruefen()


def test_gemeinsamer_inhalt_steht_einmal_und_ueberlebt_das_loeschen_des_anderen(u):
    u.bau("a.zip", {"A.TXT": b"gleich", "B.TXT": b"gleich"})
    b = u.bau("b.zip", {"C.TXT": b"gleich"})
    u.a.lauf()
    assert u.sql("SELECT count(*) FROM inhalt") == [(1,)]
    b.unlink()
    nur(u.a.lauf(), geloescht=1)
    assert u.sql("SELECT count(*) FROM inhalt") == [(1,)]
    u.pruefen()


# --------------------------------------------------------------------- Ruhefrist

def test_waechst_noch_wird_erst_bei_ruhe_aufgenommen(u):
    p = u.ordner / "a.zip"
    p.write_bytes(b"PK halb")
    nur(u.a.lauf(), wartend=1)
    p.write_bytes(b"PK etwas mehr")
    nur(u.a.lauf(), wartend=1)
    assert u.gelesen == [] and u.pfade() == []
    u.bau("a.zip", alt=False)
    nur(u.a.lauf(), wartend=1)
    nur(u.a.lauf(), neu=1)
    u.pruefen()


def test_aenderung_wartet_auch_und_der_alte_stand_bleibt(u):
    u.bau("a.zip", {"A.TXT": b"eins"})
    u.a.lauf()
    u.bau("a.zip", {"B.TXT": b"zwei"}, alt=False)
    nur(u.a.lauf(), wartend=1)
    assert u.sql("SELECT name FROM datei") == [("A.TXT",)]
    nur(u.a.lauf(), geaendert=1)
    assert u.sql("SELECT name FROM datei") == [("B.TXT",)]


# --------------------------------------------------------------------- verschoben / kopiert

def test_verschoben_behaelt_die_id(u):
    u.bau("a.zip")
    u.a.lauf()
    alt_id = u.zeile("a.zip")["id"]
    (u.ordner / "kiste").mkdir()
    (u.ordner / "a.zip").rename(u.ordner / "kiste" / "umbenannt.zip")
    u.meldungen()
    nur(u.a.lauf(), verschoben=1)
    assert u.zeile("kiste/umbenannt.zip")["id"] == alt_id
    assert u.pfade() == ["kiste/umbenannt.zip"]
    assert u.meldungen("archiv") == [{"id": alt_id, "art": "verschoben"}]
    assert u.sql("SELECT rowid FROM fts_archiv WHERE fts_archiv MATCH 'kiste'") == [(alt_id,)]
    u.pruefen()


def test_verschoben_und_noch_frisch_wird_nicht_vorher_geloescht(u):
    u.bau("a.zip")
    u.a.lauf()
    alt_id = u.zeile("a.zip")["id"]
    (u.ordner / "a.zip").rename(u.ordner / "b.zip")
    os.utime(u.ordner / "b.zip")
    nur(u.a.lauf(), wartend=1)
    assert u.pfade() == ["a.zip"]
    nur(u.a.lauf(), verschoben=1)
    assert u.zeile("b.zip")["id"] == alt_id


def test_kopie_ist_ein_neues_archiv(u):
    u.bau("a.zip")
    u.a.lauf()
    shutil.copy2(u.ordner / "a.zip", u.ordner / "kopie.zip")
    nur(u.a.lauf(), neu=1)
    assert len(u.pfade()) == 2
    assert u.sql("SELECT count(DISTINCT sha256), count(DISTINCT id) FROM archiv") == [(1, 2)]
    u.pruefen()


def test_alle_in_einen_unterordner_ist_keine_rueckfrage(u):
    dateien = u.viele(8)
    u.a.lauf()
    ids = sorted(u.sql("SELECT id FROM archiv"))
    (u.ordner / "neu").mkdir()
    for p in dateien:
        p.rename(u.ordner / "neu" / p.name)
    nur(u.a.lauf(), verschoben=8)
    assert sorted(u.sql("SELECT id FROM archiv")) == ids
    u.pruefen()


# --------------------------------------------------------------------- geloescht, Schutz

def test_geloescht_nimmt_alles_mit(u):
    u.viele(2)
    u.a.lauf()
    weg = u.zeile("a00.zip")["id"]
    (u.ordner / "a00.zip").unlink()
    u.meldungen()
    nur(u.a.lauf(), geloescht=1)
    assert u.pfade() == ["a01.zip"]
    assert u.meldungen("archiv") == [{"id": weg, "art": "geloescht"}]
    u.pruefen()


def test_ordner_weg_fasst_nichts_an(u):
    u.viele(2)
    u.a.lauf()
    u.ordner.rename(u.tmp / "abgezogen")
    erg = u.a.lauf()
    assert erg["ordner_fehlt"] is True
    nur(erg)
    assert len(u.pfade()) == 2
    (u.tmp / "abgezogen").rename(u.ordner)
    erg = u.a.lauf()
    assert erg["unveraendert"] == 2 and not erg["ordner_fehlt"]


@pytest.mark.parametrize("gesamt,weg,rueckfrage", [
    (8, 5, 5), (6, 6, 6), (10, 5, 0), (11, 6, 6), (6, 4, 0), (4, 4, 0)])
def test_ueber_die_haelfte_fragt_nach(u, gesamt, weg, rueckfrage):
    dateien = u.viele(gesamt)
    u.a.lauf()
    for p in dateien[:weg]:
        p.unlink()
    for _ in range(2):   # die Rueckfrage bleibt, bis bestaetigt ist
        erg = u.a.lauf()
        if not rueckfrage:
            break
        nur(erg, rueckfrage=rueckfrage)
        assert len(u.pfade()) == gesamt
    if rueckfrage:
        nur(u.a.lauf(loeschen_bestaetigt=True), geloescht=weg)
    assert len(u.pfade()) == gesamt - weg
    u.pruefen()


def _scandir_sperren(monkeypatch, verboten):
    echt = os.scandir

    def scandir(pfad):
        if Path(pfad) == verboten:
            raise PermissionError(13, "gesperrt", str(pfad))
        return echt(pfad)

    monkeypatch.setattr(index.os, "scandir", scandir)


def test_unlesbarer_unterordner_loescht_nichts(u, monkeypatch):
    for i in range(6):
        u.bau(f"nas/tief/n{i}.zip", {f"N{i}": b"%d" % i})
    u.bau("da.zip")
    u.a.lauf()
    with monkeypatch.context() as m:
        _scandir_sperren(m, u.ordner / "nas")
        erg = u.a.lauf(loeschen_bestaetigt=True)
        nur(erg)
    assert len(u.pfade()) == 7


def test_unlesbarer_archivordner_gilt_als_fehlend(u, monkeypatch):
    u.viele(1)
    u.a.lauf()
    _scandir_sperren(monkeypatch, u.ordner)
    erg = u.a.lauf()
    assert erg["ordner_fehlt"] and len(u.pfade()) == 1


# --------------------------------------------------------------------- defekt, kein Archiv

def test_defekt_wird_vermerkt_erst_bei_aenderung_neu_gelesen_und_wird_wieder_heil(u):
    u.bau("gut.zip")
    u.bau("krank.zip", {"A.TXT": b"a"})
    u.a.lauf()
    kid = u.zeile("krank.zip")["id"]
    (u.ordner / "krank.zip").write_bytes(b"das ist kein zip")
    altern(u.ordner / "krank.zip", 500)
    nur(u.a.lauf(), geaendert=1, fehler=1)
    z = u.zeile("krank.zip")
    assert (z["id"], z["zustand"], z["anzeige"], z["dateizahl"], z["kennung"]) == (
        kid, "fehler", "krank", 0, "")
    assert z["fehler"]
    assert u.sql("SELECT * FROM datei WHERE archiv_id=?", kid) == []
    u.pruefen()

    u.gelesen.clear()
    nur(u.a.lauf())
    assert u.gelesen == []

    u.bau("krank.zip", {"B.TXT": b"b"})
    altern(u.ordner / "krank.zip", 100)
    nur(u.a.lauf(), geaendert=1)
    z = u.zeile("krank.zip")
    assert (z["id"], z["zustand"], z["fehler"], z["dateizahl"]) == (kid, "ok", "", 1)
    u.pruefen()


def test_zip_ohne_yaml_ist_kein_archiv(u):
    with zipfile.ZipFile(u.ordner / "fotos.zip", "w") as z:
        z.writestr("bild.jpg", b"x")
    altern(u.ordner / "fotos.zip")
    nur(u.a.lauf(), neu=1)
    assert u.zeile("fotos.zip")["zustand"] == "kein_archiv"
    u.pruefen()


def test_unerwartete_ausnahme_haelt_die_uebrigen_nicht_auf(u):
    u.viele(3)
    echt = u.leser

    def bockig(pfad, **kw):
        if Path(pfad).name == "a01.zip":
            raise RuntimeError("bumm")
        return echt(pfad, **kw)

    u.leser = bockig
    nur(u.a.lauf(), neu=3, fehler=1)
    assert u.zeile("a01.zip")["zustand"] == "fehler" and "bumm" in u.zeile("a01.zip")["fehler"]
    u.pruefen()


def test_leserfehler_oserror_merkt_nichts_und_versucht_es_wieder(u):
    u.viele(1)
    echt = u.leser

    def weg(pfad, **kw):
        raise PermissionError(13, "gesperrt")

    u.leser = weg
    nur(u.a.lauf(), fehler=1)
    assert u.pfade() == []
    u.leser = echt
    nur(u.a.lauf(), neu=1)


def test_fehler_beim_speichern_hinterlaesst_keinen_halben_zustand(u):
    u.bau("a.zip", {"A.TXT": b"a"})
    u.a.lauf()
    u.bau("a.zip", {"B.TXT": b"b", "C.TXT": b"c"})
    altern(u.ordner / "a.zip", 500)
    echt = u.leser

    def unvollstaendig(pfad, **kw):
        s = echt(pfad, **kw)
        s.inhalte.pop(s.dateien[-1].sha256)
        return s

    u.leser = unvollstaendig
    nur(u.a.lauf(), geaendert=1, fehler=1)
    assert u.zeile("a.zip")["zustand"] == "fehler"
    assert u.sql("SELECT * FROM datei") == []
    u.pruefen()


def test_gesperrte_datenbank_rollt_zurueck_und_vermerkt_keinen_archivfehler(u, monkeypatch):
    u.bau("a.zip", {"A.TXT": b"a"})
    u.a.lauf()
    u.bau("a.zip", {"B.TXT": b"b"})
    altern(u.ordner / "a.zip", 500)

    def voll(*a):
        raise index.sqlite3.OperationalError("database or disk is full")

    with monkeypatch.context() as m:
        m.setattr(u.a, "_anhang_schreiben", voll)
        with pytest.raises(index.sqlite3.OperationalError):
            u.a.lauf()
    assert u.zeile("a.zip")["zustand"] == "ok"
    assert u.sql("SELECT name FROM datei") == [("A.TXT",)]
    u.pruefen()
    nur(u.a.lauf(), geaendert=1)
    u.pruefen()


# --------------------------------------------------------------------- was uebergangen wird

def test_part_versteckte_fremde_und_links_hinaus(u):
    u.bau("da.zip")
    u.bau("halb.zip.part")
    u.bau(".versteckt.zip")
    u.bau(".git/x.zip")
    (u.ordner / "notiz.txt").write_bytes(b"x")
    draussen = baue_archiv(u.tmp / "draussen" / "fremd.zip")
    altern(draussen)
    try:
        (u.ordner / "link.zip").symlink_to(draussen)
        (u.ordner / "ordnerlink").symlink_to(draussen.parent, target_is_directory=True)
        (u.ordner / "innen.zip").symlink_to(u.ordner / "da.zip")
        (u.ordner / "kreis").symlink_to(u.ordner, target_is_directory=True)
    except OSError:
        pytest.skip("keine symbolischen Links")
    nur(u.a.lauf(), neu=2)
    assert u.pfade() == ["da.zip", "innen.zip"]


def test_ohne_unterordner(u):
    u.bau("oben.zip")
    u.bau("sub/unten.zip")
    u.a.unterordner = False
    nur(u.a.lauf(), neu=1)
    assert u.pfade() == ["oben.zip"]


def test_nfd_name_steht_als_nfc_und_bleibt_unveraendert(u):
    u.bau(unicodedata.normalize("NFD", "K\u00e4sten/\u00fcbung.zip"))
    nur(u.a.lauf(), neu=1)
    assert u.pfade() == ["K\u00e4sten/\u00fcbung.zip"]
    erg = u.a.lauf()
    nur(erg)
    assert erg["unveraendert"] == 1
    assert u.a.aufnehmen("K\u00e4sten/\u00fcbung.zip") == u.zeile(u.pfade()[0])["id"]


# --------------------------------------------------------------------- Volltext, Neuaufbau

def test_volltext_aus_und_spaeter_an(u):
    u.a.volltext = False
    u.bau("a.zip", {"A.TXT": b"geheimwort"})
    u.a.lauf()
    assert u.sql("SELECT count(*) FROM fts_text") == [(0,)]
    u.pruefen()
    u.a.volltext = True
    u.a.aufnehmen("a.zip")
    assert u.sql("SELECT count(*) FROM fts_text WHERE fts_text MATCH 'geheimwort'") == [(1,)]
    u.pruefen()


def _abbild(u):
    """Der Datenbestand ohne laufende Nummern und Zeitpunkte."""
    aus = [u.sql("SELECT pfad, sha256, zustand, fehler, anzeige, kennung, dateizahl "
                 "FROM archiv ORDER BY pfad"),
           u.sql("SELECT a.pfad, d.pfad, d.name, i.sha256, i.art FROM datei d "
                 "JOIN archiv a ON a.id=d.archiv_id JOIN inhalt i ON i.id=d.inhalt_id "
                 "ORDER BY 1, 2"),
           u.sql("SELECT sha256, groesse, art, kodierung FROM inhalt ORDER BY sha256"),
           u.sql("SELECT text FROM fts_text ORDER BY text"),
           u.sql("SELECT anzeige, angaben FROM fts_archiv ORDER BY angaben")]
    return aus


def test_neuaufbau_ergibt_denselben_bestand(u):
    u.bau("a.zip", {"A.TXT": b"alpha", "G": b"gemeinsam"}, collection={"tags": ["t"]})
    u.bau("s/b.zip", {"G": b"gemeinsam"}, label="zwei")
    (u.ordner / "kaputt.zip").write_bytes(b"nein")
    altern(u.ordner / "kaputt.zip")
    u.a.lauf()
    u.bau("a.zip", {"A.TXT": b"beta", "G": b"gemeinsam"})
    altern(u.ordner / "a.zip", 500)
    u.a.lauf()
    vorher = _abbild(u)
    u.db.schliessen()
    for p in u.tmp.glob("index.sqlite*"):
        p.unlink()
    u.db = u.a.db = Datenbank(u.tmp / "index.sqlite")
    u.a.lauf()
    assert _abbild(u) == vorher
    u.pruefen()


# --------------------------------------------------------------------- aufnehmen

def test_aufnehmen_ohne_ruhefrist(u):
    u.bau("s/a.zip", alt=False)
    i = u.a.aufnehmen("s/a.zip")
    assert u.zeile("s/a.zip")["id"] == i
    assert u.meldungen("archiv") == [{"id": i, "art": "neu"}]
    u.bau("s/a.zip", {"N.TXT": b"n"}, alt=False)
    assert u.a.aufnehmen("s/a.zip") == i
    assert u.sql("SELECT name FROM datei") == [("N.TXT",)]
    erg = u.a.lauf()
    assert erg["unveraendert"] == 1
    u.pruefen()


def test_aufnehmen_erkennt_das_umbenennen(u):
    u.bau("a.zip")
    i = u.a.aufnehmen("a.zip")
    (u.ordner / "a.zip").rename(u.ordner / "b.zip")
    assert u.a.aufnehmen("b.zip") == i
    assert u.pfade() == ["b.zip"]


def test_aufnehmen_defekt_liefert_die_id(u):
    (u.ordner / "x.zip").write_bytes(b"nein")
    i = u.a.aufnehmen("x.zip")
    assert u.zeile("x.zip")["id"] == i and u.zeile("x.zip")["zustand"] == "fehler"


@pytest.mark.parametrize("rel", ["../draussen.zip", "a/../../draussen.zip", "", "x.txt",
                                 "a.zip.part", ".x.zip", "fehlt.zip"])
def test_aufnehmen_lehnt_ab(u, rel):
    baue_archiv(u.tmp / "draussen.zip")
    (u.ordner / "x.txt").write_bytes(b"x")
    with pytest.raises(SammlungFehler):
        u.a.aufnehmen(rel)
    assert u.pfade() == []


def test_aufnehmen_lehnt_absolute_pfade_und_links_hinaus_ab(u):
    p = u.bau("a.zip")
    with pytest.raises(SammlungFehler):
        u.a.aufnehmen(str(p))
    baue_archiv(u.tmp / "w" / "fremd.zip")
    try:
        (u.ordner / "l").symlink_to(u.tmp / "w", target_is_directory=True)
    except OSError:
        pytest.skip("keine symbolischen Links")
    with pytest.raises(SammlungFehler):
        u.a.aufnehmen("l/fremd.zip")
    assert u.pfade() == []


# --------------------------------------------------------------------- Faeden

class Bremse:
    """Ein Leser, der im ersten Aufruf stehen bleibt, bis er freigegeben wird."""

    def __init__(self, u):
        self.drin, self.frei = threading.Event(), threading.Event()
        echt = u.leser

        def langsam(pfad, **kw):
            self.drin.set()
            assert self.frei.wait(10)
            return echt(pfad, **kw)

        u.leser = langsam


def test_lauf_und_aufnehmen_schliessen_sich_aus(u):
    u.viele(1)
    b = Bremse(u)
    fertig = threading.Event()
    eins = threading.Thread(target=u.a.lauf)
    eins.start()
    assert b.drin.wait(10)
    zwei = threading.Thread(target=lambda: (u.a.aufnehmen("a00.zip"), fertig.set()))
    zwei.start()
    assert not fertig.wait(0.2) and len(u.gelesen) == 1
    b.frei.set()
    eins.join(10)
    assert fertig.wait(10)
    zwei.join(10)
    assert len(u.pfade()) == 1
    u.pruefen()


def _naechster_abgleich(q):
    while True:
        name, daten = q.get(timeout=10)
        if name == "abgleich":
            return daten


def test_ueberwacher_laeuft_sofort_und_auf_anstoss(u):
    dateien = u.viele(6)
    w = index.Ueberwacher(u.a, intervall=3600)
    assert w.letzter == {} and not w.laeuft
    w.start()
    try:
        assert _naechster_abgleich(u.q)["neu"] == 6
        for p in dateien:
            p.unlink()
        w.anstossen()
        assert _naechster_abgleich(u.q)["rueckfrage"] == 6
        w.anstossen(loeschen_bestaetigt=True)
        assert _naechster_abgleich(u.q)["geloescht"] == 6
        w.anstossen()   # die Bestaetigung gilt nur fuer den einen Lauf
        assert _naechster_abgleich(u.q)["rueckfrage"] == 0
    finally:
        w.stop()
    assert w.letzter["geloescht"] == 0 and not w.laeuft
    assert not any(t.name == "diskkatalog-abgleich" for t in threading.enumerate())
    w.start()
    w.stop()


def test_ueberwacher_stop_mitten_im_lauf(u):
    weg = u.bau("weg.zip", {"W": b"w"})
    u.a.lauf()
    weg.unlink()
    u.viele(3)
    b = Bremse(u)
    u.gelesen.clear()
    w = index.Ueberwacher(u.a, intervall=3600)
    w.start()
    assert b.drin.wait(10) and w.laeuft
    halt = threading.Thread(target=w.stop)
    halt.start()
    assert w._ende.wait(10)
    b.frei.set()
    halt.join(10)
    assert not halt.is_alive()
    assert len(u.gelesen) == 1          # nach dem laufenden Archiv ist Schluss
    assert "weg.zip" in u.pfade()       # abgebrochen heisst: nichts loeschen
    u.pruefen()


def test_ueberwacher_ueberlebt_eine_ausnahme(u, monkeypatch):
    gerufen = threading.Semaphore(0)

    def kaputt(**kw):
        gerufen.release()
        raise RuntimeError("bumm")

    monkeypatch.setattr(u.a, "lauf", kaputt)
    w = index.Ueberwacher(u.a, intervall=3600)
    w.start()
    try:
        assert gerufen.acquire(timeout=10)
        w.anstossen()
        assert gerufen.acquire(timeout=10)
    finally:
        w.stop()
