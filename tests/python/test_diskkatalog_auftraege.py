"""Auftragswarteschlange von DiskKatalog (A6) - mit Ersatzprozessen, ohne native Bibliothek.

Synchronisiert wird ueber Ereignisse und ueber eine "Schleuse": der Ersatzprozess
verbindet sich mit 127.0.0.1 und wartet, bis der Test ihn laufen laesst; endet er,
sieht der Test das Verbindungsende.
"""

import json
import os
import queue
import socket
import sys
import time
import types
from pathlib import Path

import pytest

from app.diskkatalog import auftraege as A
from app.diskkatalog.datenbank import Datenbank
from app.diskkatalog.ereignisse import Ereignisse
from app.diskkatalog.modelle import SammlungFehler

FRIST = 15.0

#: Der Ersatzprozess: argv[1] ist die Datei mit seinem Drehbuch (JSON).
SKRIPT = r'''
import json, os, signal, socket, sys
d = json.loads(open(sys.argv[1], encoding="utf-8").read())

def raus(x):
    print(x if isinstance(x, str) else json.dumps(x), flush=True)

if d.get("taub"):
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
if d.get("part"):
    open(d["part"], "w").write("halb")
if d.get("err"):
    sys.stderr.write("F" * 200000 + "\n" + d["err"])
    sys.stderr.flush()
for z in d.get("vor", []):
    raus(z)
if d.get("tor"):
    s = socket.create_connection(("127.0.0.1", d["tor"]))
    s.sendall((str(os.getpid()) + "\n").encode())
    s.recv(1)
if d.get("schreiben"):
    open(d["schreiben"], "wb").write(b"PK")
for z in d.get("nach", []):
    raus(z)
sys.exit(d.get("aus", 0))
'''


class Schleuse:
    def __init__(self):
        self.s = socket.socket()
        self.s.bind(("127.0.0.1", 0))
        self.s.listen(8)
        self.s.settimeout(FRIST)
        self.port = self.s.getsockname()[1]
        self.offen = []

    def ankunft(self):
        c, _ = self.s.accept()
        c.settimeout(FRIST)
        c.recv(64)
        self.offen.append(c)
        return c

    def niemand_wartet(self):
        self.s.setblocking(False)
        try:
            self.s.accept()[0].close()
            return False
        except BlockingIOError:
            return True
        finally:
            self.s.settimeout(FRIST)

    @staticmethod
    def weiter(c):
        c.sendall(b"w")

    @staticmethod
    def ist_beendet(c):
        try:
            return c.recv(1) == b""
        except ConnectionResetError:
            return True

    def schliessen(self):
        for c in self.offen:
            c.close()
        self.s.close()


FERTIG = {"art": "fertig", "archiv": "x", "sha256": "ab" * 32}


class Welt:
    def __init__(self, tmp: Path):
        self.tmp = tmp
        self.archiv = tmp / "archiv"
        self.eingang = tmp / "eingang"
        self.archiv.mkdir()
        self.eingang.mkdir()
        self.skript = tmp / "ersatz.py"
        self.skript.write_text(SKRIPT, encoding="utf-8")
        self.db = Datenbank(tmp / "db" / "s.sqlite")
        self.ereignisse = Ereignisse()
        self.leser = self.ereignisse.abonnieren()
        self.gesehen = []
        self.indiziert = []
        self.aufrufe = []
        self.drehbuecher = 0
        self.schleuse = Schleuse()
        self.alle = []
        self.a = self.neu()

    def neu(self, **kw):
        kw.setdefault("nach_archiv", self.indiziert.append)
        a = A.Auftraege(self.db, self.ereignisse, archiv_ordner=self.archiv,
                        eingang_ordner=self.eingang, **kw)
        a.kill_frist = 0.5
        self.alle.append(a)
        self.abbild()
        self.diskette()
        return a

    def befehl(self, **drehbuch):
        # Als Datei: Windows erlaubt nur 32767 Zeichen je Kommandozeile.
        self.drehbuecher += 1
        datei = self.tmp / f"drehbuch{self.drehbuecher}.json"
        datei.write_text(json.dumps(drehbuch), encoding="utf-8")
        return [sys.executable, str(self.skript), str(datei)]

    def abbild(self, a=None, **drehbuch):
        def bauen(abbilder, ziel, beschriftung):
            self.aufrufe.append((list(abbilder), ziel, beschriftung))
            d = {"schreiben": str(ziel), "nach": [FERTIG], **drehbuch}
            if d.get("part"):
                d["part"] = str(ziel) + ".part"
            return self.befehl(**d)
        (a or self.alle[-1]).argv_abbild = bauen

    def diskette(self, *drehbuecher, a=None):
        """Je Aufruf das naechste Drehbuch, danach das letzte."""
        folge = list(drehbuecher) or [{}]

        def bauen(ziel, beschriftung, laufwerk):
            self.aufrufe.append((ziel, beschriftung, dict(laufwerk)))
            d = dict(folge.pop(0) if len(folge) > 1 else folge[0])
            d = {"schreiben": str(ziel), "nach": [FERTIG], **d}
            if d["schreiben"] == "":
                del d["schreiben"]
            return self.befehl(**d)
        (a or self.alle[-1]).argv_diskette = bauen

    def datei(self, name, inhalt=b"x"):
        (self.eingang / name).write_bytes(inhalt)
        return name

    def archivzeile(self, rel):
        (self.archiv / rel).parent.mkdir(parents=True, exist_ok=True)
        (self.archiv / rel).write_bytes(b"alt")
        with self.db.schreiben() as con:
            return con.execute(
                "INSERT INTO archiv(pfad,groesse,mtime_ns,zustand,indiziert) "
                "VALUES(?,3,0,'ok','')", (rel,)).lastrowid

    def bis(self, nr, bedingung):
        ende = time.monotonic() + FRIST
        while True:
            name, d = self.leser.get(timeout=max(0.01, ende - time.monotonic()))
            if name != "auftrag":
                continue
            self.gesehen.append(d)
            if d["id"] == nr and bedingung(d):
                return d

    def zustand(self, nr, *z):
        return self.bis(nr, lambda d: d["zustand"] in z)

    def ende(self, nr):
        return self.zustand(nr, "fertig", "fehler", "abgebrochen")

    def abwarten(self, nr):
        """Ende eines Auftrags, dessen Ereignis schon ueberlesen sein darf."""
        d = self.a.auftrag(nr)
        return d if d["zustand"] in ("fertig", "fehler", "abgebrochen") else self.ende(nr)

    def frage(self, nr, art):
        d = self.zustand(nr, "rueckfrage", "fertig", "fehler", "abgebrochen")
        assert d["zustand"] == "rueckfrage", d
        assert d["frage"]["art"] == art, d
        return d["frage"]

    def schliessen(self):
        for a in self.alle:
            a.stop()
        self.schleuse.schliessen()
        self.db.schliessen()


@pytest.fixture
def welt(tmp_path):
    w = Welt(tmp_path)
    yield w
    w.schliessen()


def archivieren(w, datei="a.hfe", **mehr):
    w.datei(datei)
    return w.a.anlegen("abbild_archivieren", {"dateien": [datei], **mehr})["id"]


# ─── Erfolg und Fehler ───────────────────────────────────────────────────────

def test_erfolg(welt):
    welt.abbild(vor=[{"art": "fortschritt", "anteil": 0.5, "text": "halb"},
                     {"art": "meldung", "text": "Spur 3"}])
    welt.a.start()
    nr = archivieren(welt, beschriftung="Nr 7")
    d = welt.ende(nr)
    assert d["zustand"] == "fertig" and d["anteil"] == 1.0
    assert d["ergebnis"]["archive"] == [{"pfad": "Nr_7.zip", "sha256": "ab" * 32}]
    assert d["begonnen"] and d["beendet"] and "Spur 3" in d["protokoll"]
    assert welt.indiziert == ["Nr_7.zip"]
    assert welt.a.auftrag(nr) == d
    zustaende = [e["zustand"] for e in welt.gesehen if e["id"] == nr]
    assert zustaende[:2] == ["wartet", "laeuft"]
    assert (welt.eingang / "a.hfe").exists()


@pytest.mark.parametrize("drehbuch,text", [
    ({"nach": [{"art": "fehler", "kennung": "x", "text": "Diskette kaputt"}], "aus": 1,
      "schreiben": None}, "Diskette kaputt"),
    ({"nach": [], "aus": 0}, "ohne Erfolgsmeldung"),
    ({"nach": [], "aus": 3}, "Fehler 3"),
    ({"schreiben": None}, "kein Archiv"),
])
def test_fehler(welt, drehbuch, text):
    welt.abbild(**drehbuch)
    welt.a.start()
    d = welt.ende(archivieren(welt))
    assert d["zustand"] == "fehler" and text in d["meldung"]
    assert welt.indiziert == []


def test_fehlschlag_entfernt_die_eigene_teildatei(welt):
    welt.abbild(part=True, schreiben=None, nach=[], aus=1)
    fremd = welt.archiv / "fremd.zip.part"
    fremd.write_bytes(b"f")
    welt.a.start()
    welt.ende(archivieren(welt))
    assert sorted(p.name for p in welt.archiv.iterdir()) == ["fremd.zip.part"]


def test_startfehler(welt):
    welt.a.argv_abbild = lambda *x: [str(welt.tmp / "gibt_es_nicht")]
    welt.a.start()
    d = welt.ende(archivieren(welt))
    assert d["zustand"] == "fehler" and "starten" in d["meldung"]


def test_kein_json_und_viel_stderr(welt):
    welt.abbild(vor=["kein json", "[1,2]", "{\"ohne\": 1}", "17",
                     {"art": "fortschritt", "anteil": "viel", "text": 3},
                     {"art": "unbekannt"}],
                err="ENDE-ERR \u00e4\n")
    welt.a.start()
    d = welt.ende(archivieren(welt))
    assert d["zustand"] == "fertig"
    assert "ENDE-ERR \u00e4" in d["protokoll"]
    assert len(d["protokoll"].encode("utf-8")) <= A.PROTOKOLL_GRENZE


def test_nach_archiv_ausnahme_macht_keinen_fehler(welt):
    def kaputt(rel):
        raise RuntimeError("Index klemmt")
    welt.a.nach_archiv = kaputt
    welt.a.start()
    d = welt.ende(archivieren(welt))
    assert d["zustand"] == "fertig" and "Index klemmt" in d["protokoll"]


def test_fortschritt_gedrosselt_und_letzter_stand_bleibt(welt):
    zeilen = [{"art": "fortschritt", "anteil": i / 1000, "text": f"s{i}"} for i in range(500)]
    welt.abbild(vor=zeilen, tor=welt.schleuse.port)
    welt.a.start()
    start = time.monotonic()
    nr = archivieren(welt)
    c = welt.schleuse.ankunft()
    d = welt.bis(nr, lambda d: d["meldung"] == "s499")     # Prozess laeuft noch
    dauer = time.monotonic() - start
    assert d["zustand"] == "laeuft" and d["anteil"] == 0.499
    meldungen = [e for e in welt.gesehen if e["id"] == nr and e["meldung"]]
    assert len(meldungen) <= dauer / A.ABSTAND + 2
    welt.schleuse.weiter(c)
    assert welt.ende(nr)["zustand"] == "fertig"


# ─── Abbruch, Stop, Neustart ─────────────────────────────────────────────────

@pytest.mark.parametrize("taub", [False, True])
def test_abbruch_beendet_den_prozess(welt, taub):
    welt.abbild(tor=welt.schleuse.port, part=True, taub=taub)
    welt.a.start()
    nr = archivieren(welt)
    c = welt.schleuse.ankunft()
    assert list(welt.archiv.glob("*.part"))
    welt.a.abbrechen(nr)
    d = welt.ende(nr)
    assert d["zustand"] == "abgebrochen"
    assert welt.schleuse.ist_beendet(c)
    assert list(welt.archiv.iterdir()) == []
    with pytest.raises(SammlungFehler) as e:
        welt.a.abbrechen(nr)
    assert e.value.kennung == "auftrag_beendet"


def test_abbruch_wartend_und_unbekannt(welt):
    nr = archivieren(welt)
    assert welt.a.abbrechen(nr)["zustand"] == "abgebrochen"
    welt.a.start()
    zweiter = archivieren(welt, "b.hfe")
    assert welt.ende(zweiter)["zustand"] == "fertig"
    assert welt.a.auftrag(nr)["zustand"] == "abgebrochen"
    with pytest.raises(SammlungFehler) as e:
        welt.a.abbrechen(999)
    assert e.value.kennung == "nicht_gefunden"


def test_stop_beendet_prozesse_wartende_bleiben(welt):
    welt.abbild(tor=welt.schleuse.port)
    welt.a.start()
    nummern = [archivieren(welt, f"{i}.hfe") for i in range(3)]
    verbindungen = [welt.schleuse.ankunft(), welt.schleuse.ankunft()]
    start = time.monotonic()
    welt.a.stop()
    assert time.monotonic() - start < 5
    assert all(welt.schleuse.ist_beendet(c) for c in verbindungen)
    assert [welt.a.auftrag(n)["zustand"] for n in nummern] == ["fehler", "fehler", "wartet"]
    assert "Beenden" in welt.a.auftrag(nummern[0])["meldung"]
    spaet = archivieren(welt, "spaet.hfe")
    assert welt.schleuse.niemand_wartet()
    assert welt.a.auftrag(spaet)["zustand"] == "wartet"


def test_neustart(welt):
    welt.datei("a.hfe")
    wartend = welt.a.anlegen("abbild_archivieren", {"dateien": ["a.hfe"]})["id"]
    with welt.db.schreiben() as con:
        alte = [con.execute("INSERT INTO auftrag(art,angaben,zustand,frage,erstellt) "
                            "VALUES('abbild_archivieren','{}',?,?,'')", (z, f)).lastrowid
                for z, f in (("laeuft", ""), ("rueckfrage", '{"art":"einlegen"}'))]
    neu = welt.neu()
    neu.start()
    assert welt.ende(wartend)["zustand"] == "fertig"
    for nr in alte:
        d = neu.auftrag(nr)
        assert d["zustand"] == "fehler" and d["frage"] is None
        assert d["meldung"] == "durch Neustart unterbrochen" and d["beendet"]


def test_liste(welt):
    a, b = archivieren(welt), archivieren(welt, "b.hfe")
    welt.a.abbrechen(a)
    assert [d["id"] for d in welt.a.liste()] == [b, a]
    assert [d["id"] for d in welt.a.liste(offen=True)] == [b]
    assert [d["id"] for d in welt.a.liste(offen=False)] == [a]
    assert len(welt.a.liste(grenze=1)) == 1
    assert welt.a.auftrag(12345) is None


# ─── Bahnen ──────────────────────────────────────────────────────────────────

def test_hoechstens_zwei_abbilder_und_eindeutige_ziele(welt):
    welt.abbild(tor=welt.schleuse.port)
    welt.a.start()
    nummern = []
    for i in range(3):
        nummern.append(archivieren(welt, f"{i}.hfe", ziel="gleich.zip"))
    erste = [welt.schleuse.ankunft(), welt.schleuse.ankunft()]
    assert welt.a.auftrag(nummern[2])["zustand"] == "wartet"
    assert welt.schleuse.niemand_wartet()
    # Beide laufen noch, keine Datei da - trotzdem verschiedene Ziele.
    assert sorted(z.name for _, z, _ in welt.aufrufe) == ["gleich.zip", "gleich_2.zip"]
    welt.schleuse.weiter(erste[0])
    dritte = welt.schleuse.ankunft()
    for c in (erste[1], dritte):
        welt.schleuse.weiter(c)
    assert [welt.abwarten(n)["zustand"] for n in nummern] == ["fertig"] * 3
    assert sorted(p.name for p in welt.archiv.iterdir()) == [
        "gleich.zip", "gleich_2.zip", "gleich_3.zip"]


def test_hoechstens_ein_laufwerksauftrag(welt):
    welt.diskette({"tor": welt.schleuse.port})
    welt.a.start()
    a = welt.a.anlegen("diskette_archivieren", {})["id"]
    welt.frage(a, "einlegen")
    b = welt.a.anlegen("diskette_archivieren", {})["id"]
    assert welt.a.auftrag(b)["zustand"] == "wartet"
    # Die Abbildbahn laeuft unabhaengig davon.
    assert welt.ende(archivieren(welt))["zustand"] == "fertig"
    assert welt.a.auftrag(b)["zustand"] == "wartet"
    welt.a.antworten(a, {"weiter": True})
    welt.schleuse.weiter(welt.schleuse.ankunft())
    assert welt.ende(a)["zustand"] == "fertig"
    welt.frage(b, "einlegen")


# ─── Diskette und Reihe ──────────────────────────────────────────────────────

def test_einzelne_diskette(welt):
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren", {"beschriftung": "-Alt"})["id"]
    f = welt.frage(nr, "einlegen")
    assert f == {"art": "einlegen", "nr": 1, "beschriftung": "-Alt"}
    assert welt.aufrufe == []
    welt.a.antworten(nr, {"weiter": True})
    d = welt.ende(nr)
    assert d["zustand"] == "fertig" and d["ergebnis"]["archive"][0]["pfad"] == "-Alt.zip"
    assert welt.aufrufe[0][1:] == ("-Alt", {"drive": "a", "cyls": 80, "heads": 2})


def test_reihe_mit_ueberspringen_und_ende(welt):
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren",
                        {"beschriftung": "Kasten", "reihe": {"anzahl": 5, "start": 4}})["id"]
    assert welt.frage(nr, "einlegen")["beschriftung"] == "Kasten 4"
    welt.a.antworten(nr, {"weiter": True})
    assert welt.frage(nr, "einlegen")["nr"] == 5
    welt.a.antworten(nr, {"ueberspringen": True})
    assert welt.frage(nr, "einlegen")["nr"] == 6
    welt.a.antworten(nr, {"weiter": True, "beschriftung": "Sonder {nr}"})
    assert welt.frage(nr, "einlegen")["nr"] == 7
    welt.a.antworten(nr, {"ende": True})
    d = welt.ende(nr)
    assert d["zustand"] == "fertig"
    assert [a["pfad"] for a in d["ergebnis"]["archive"]] == ["Kasten_4.zip", "Sonder_6.zip"]
    assert d["ergebnis"]["uebersprungen"] == [5] and d["ergebnis"]["fehlschlaege"] == []
    assert welt.indiziert == ["Kasten_4.zip", "Sonder_6.zip"]


@pytest.mark.parametrize("ziel,namen", [
    ("box/d{nr}.zip", ["box/d1.zip", "box/d2.zip"]),
    ("box/d.zip", ["box/d_1.zip", "box/d_2.zip"]),
])
def test_reihe_ziel(welt, ziel, namen):
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren",
                        {"beschriftung": "n{nr}", "ziel": ziel, "reihe": {"anzahl": 2}})["id"]
    for i in (1, 2):
        assert welt.frage(nr, "einlegen")["beschriftung"] == f"n{i}"
        welt.a.antworten(nr, {"weiter": True})
    d = welt.ende(nr)
    assert [a["pfad"] for a in d["ergebnis"]["archive"]] == namen


def test_lesefehler_wiederholen_ueberspringen_ende(welt):
    schlecht = {"schreiben": "", "aus": 1,
                "nach": [{"art": "fehler", "kennung": "lese", "text": "Spur 3 defekt"}]}
    welt.diskette(schlecht, {}, schlecht, schlecht)
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren",
                        {"beschriftung": "d", "reihe": {"anzahl": 4}})["id"]
    welt.frage(nr, "einlegen")
    welt.a.antworten(nr, {"weiter": True})
    f = welt.frage(nr, "lesefehler")
    assert f == {"art": "lesefehler", "nr": 1, "text": "Spur 3 defekt"}
    welt.a.antworten(nr, {"wiederholen": True})
    welt.frage(nr, "einlegen")                        # Diskette 2
    welt.a.antworten(nr, {"weiter": True})
    welt.frage(nr, "lesefehler")
    welt.a.antworten(nr, {"ueberspringen": True})
    welt.frage(nr, "einlegen")                        # Diskette 3
    welt.a.antworten(nr, {"weiter": True})
    welt.frage(nr, "lesefehler")
    welt.a.antworten(nr, {"ende": True})
    d = welt.ende(nr)
    assert d["zustand"] == "fertig"
    assert [a["pfad"] for a in d["ergebnis"]["archive"]] == ["d_1.zip"]
    assert [x["nr"] for x in d["ergebnis"]["fehlschlaege"]] == [2, 3]


def test_einzige_diskette_gescheitert_ist_fehler(welt):
    welt.diskette({"schreiben": "", "aus": 1, "nach": []})
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren", {})["id"]
    welt.frage(nr, "einlegen")
    welt.a.antworten(nr, {"weiter": True})
    welt.frage(nr, "lesefehler")
    welt.a.antworten(nr, {"ueberspringen": True})
    assert welt.ende(nr)["zustand"] == "fehler"


def test_unpassende_antworten(welt):
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren", {})["id"]
    welt.frage(nr, "einlegen")
    for falsch in ({}, {"weiter": False}, {"weiter": True, "ende": True}, {"wiederholen": True},
                   {"ende": True, "beschriftung": "x"}, {"weiter": True, "beschriftung": 3},
                   {"uebernehmen": True}, "weiter"):
        with pytest.raises(SammlungFehler) as e:
            welt.a.antworten(nr, falsch)
        assert e.value.kennung == "antwort_ungueltig", falsch
    welt.a.antworten(nr, {"ende": True})
    welt.ende(nr)
    for kennung in (nr, 999):
        with pytest.raises(SammlungFehler) as e:
            welt.a.antworten(kennung, {"ende": True})
        assert e.value.kennung == "keine_frage"


def test_abbruch_waehrend_rueckfrage(welt):
    welt.a.start()
    nr = welt.a.anlegen("diskette_archivieren", {})["id"]
    welt.frage(nr, "einlegen")
    welt.a.abbrechen(nr)
    d = welt.ende(nr)
    assert d["zustand"] == "abgebrochen" and d["frage"] is None and welt.aufrufe == []


# ─── Angaben ─────────────────────────────────────────────────────────────────

def test_angaben_werden_nach_dem_archivieren_angewandt(welt, monkeypatch):
    gerufen = []

    def aendern(pfad, aenderung):
        assert Path(pfad).is_file() and welt.indiziert == []
        gerufen.append((Path(pfad).name, aenderung))
        return "cd" * 32

    monkeypatch.setitem(sys.modules, "app.disktool.archiv_aendern",
                        types.SimpleNamespace(angaben_aendern=aendern))
    welt.a.start()
    d = welt.ende(archivieren(welt, angaben={"titel": "T", "beschriftung": "aus Angaben"}))
    assert gerufen == [("aus_Angaben.zip", {"titel": "T"})]
    assert welt.aufrufe[0][2] == "aus Angaben"
    assert d["ergebnis"]["archive"][0]["sha256"] == "cd" * 32


def test_angaben_scheitern(welt):
    def kaputt(pfad, aenderung):
        raise SammlungFehler("veraltet", "geht nicht")
    welt.a.angaben_anwenden = kaputt
    welt.a.start()
    d = welt.ende(archivieren(welt, angaben={"titel": "T"}))
    assert d["zustand"] == "fehler" and "geht nicht" in d["meldung"]
    assert d["ergebnis"]["archive"][0]["pfad"] == "a.zip" and welt.indiziert == ["a.zip"]


@pytest.mark.parametrize("art,angaben", [
    ("unsinn", {}),
    ("abbild_archivieren", []),
    ("abbild_archivieren", {}),
    ("abbild_archivieren", {"dateien": []}),
    ("abbild_archivieren", {"dateien": ["fehlt.hfe"]}),
    ("abbild_archivieren", {"dateien": ["../a.hfe"]}),
    ("abbild_archivieren", {"dateien": ["sub/a.hfe"]}),
    ("abbild_archivieren", {"dateien": [".."]}),
    ("abbild_archivieren", {"dateien": [7]}),
    ("abbild_archivieren", {"dateien": ["a.txt"]}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "ziel": "../x.zip"}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "ziel": "/tmp/x.zip"}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "ziel": "a\\b.zip"}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "ziel": "x.hfe"}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "beschriftung": "a\x00b"}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "angaben": {"farbe": 1}}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "angaben": {"schlagworte": "x"}}),
    ("abbild_archivieren", {"dateien": ["a.hfe"], "mehr": 1}),
    ("diskette_archivieren", {"reihe": {"anzahl": 0}}),
    ("diskette_archivieren", {"reihe": {"anzahl": 2, "start": -1}}),
    ("diskette_archivieren", {"reihe": {"zahl": 2}}),
    ("neu_auslesen", {"archive": []}),
    ("neu_auslesen", {"archive": [99]}),
    ("neu_auslesen", {"archive": ["1"]}),
])
def test_ungueltige_angaben(welt, art, angaben):
    welt.datei("a.hfe")
    welt.datei("a.txt")
    with pytest.raises(SammlungFehler) as e:
        welt.a.anlegen(art, angaben)
    assert e.value.kennung == "angaben_ungueltig"
    assert welt.a.liste() == []


@pytest.mark.skipif(os.name == "nt", reason="Symlinks brauchen Rechte")
def test_links_fuehren_nicht_hinaus(welt):
    (welt.tmp / "aussen.hfe").write_bytes(b"x")
    (welt.eingang / "l.hfe").symlink_to(welt.tmp / "aussen.hfe")
    (welt.archiv / "raus").symlink_to(welt.tmp)
    for angaben in ({"dateien": ["l.hfe"]},
                    {"dateien": [welt.datei("a.hfe")], "ziel": "raus/x.zip"}):
        with pytest.raises(SammlungFehler):
            welt.a.anlegen("abbild_archivieren", angaben)


def test_ohne_eingangsordner(welt):
    welt.a.eingang_ordner = None
    with pytest.raises(SammlungFehler):
        welt.a.anlegen("abbild_archivieren", {"dateien": ["a.hfe"]})


def test_datei_verschwindet_vor_dem_lauf(welt):
    nr = archivieren(welt)
    (welt.eingang / "a.hfe").unlink()
    welt.a.start()
    assert welt.ende(nr)["zustand"] == "fehler"


def test_tar_satz_und_vorhandenes_ziel(welt):
    (welt.archiv / "a.zip").write_bytes(b"alt")
    namen = [welt.datei("a.hfe"), welt.datei("-b.IMG")]
    welt.a.start()
    d = welt.ende(welt.a.anlegen("abbild_archivieren", {"dateien": namen})["id"])
    assert d["ergebnis"]["archive"][0]["pfad"] == "a_2.zip"
    assert (welt.archiv / "a.zip").read_bytes() == b"alt"
    assert [p.name for p in welt.aufrufe[0][0]] == ["a.hfe", "-b.IMG"]


# ─── Neu auslesen ────────────────────────────────────────────────────────────

def vergleich(**k):
    v = {"geaendert": True, "uebernommen": True, "verlust": False}
    v.update(k)
    return {"nach": [{"art": "fertig", "vergleich": v}], "schreiben": None}


def auslesen(welt, drehbuch):
    """``drehbuch(pfad, probelauf, erlaubt)`` -> Drehbuch des Ersatzprozesses."""
    def bauen(pfad, probelauf, erlaubt):
        welt.aufrufe.append((pfad.name, probelauf, erlaubt))
        d = dict(drehbuch(pfad, probelauf, erlaubt))
        if d.get("part"):
            d["part"] = str(pfad) + ".part"
        return welt.befehl(**{k: v for k, v in d.items() if v is not None})
    welt.a.argv_neu_auslesen = bauen


def test_neu_auslesen_fehler_haelt_die_uebrigen_nicht_auf(welt):
    ids = [welt.archivzeile(n) for n in ("a.zip", "b.zip", "sub/c.zip", "d.zip")]
    (welt.archiv / "d.zip").unlink()
    auslesen(welt, lambda p, *_: {"nach": [], "aus": 1, "part": True} if p.name == "b.zip"
             else vergleich())
    welt.a.start()
    d = welt.ende(welt.a.anlegen("neu_auslesen", {"archive": ids})["id"])
    assert d["zustand"] == "fertig"
    assert [v["pfad"] for v in d["ergebnis"]["vergleiche"]] == ["a.zip", "sub/c.zip"]
    assert [f["id"] for f in d["ergebnis"]["fehlschlaege"]] == [ids[1], ids[3]]
    assert welt.indiziert == ["a.zip", "sub/c.zip"]
    assert not list(welt.archiv.glob("*.part"))
    assert all(a[1:] == (False, False) for a in welt.aufrufe)


def test_neu_auslesen_alle_gescheitert(welt):
    nr = welt.archivzeile("a.zip")
    auslesen(welt, lambda *a: {"nach": [{"art": "fertig"}]})
    welt.a.start()
    d = welt.ende(welt.a.anlegen("neu_auslesen", {"archive": [nr]})["id"])
    assert d["zustand"] == "fehler"
    assert "Vergleich" in d["ergebnis"]["fehlschlaege"][0]["text"]


@pytest.mark.parametrize("uebernehmen", [True, False])
def test_neu_auslesen_verlust(welt, uebernehmen):
    nr = welt.archivzeile("a.zip")
    auslesen(welt, lambda p, probe, erlaubt: vergleich(verlust=True, uebernommen=erlaubt))
    welt.a.start()
    job = welt.a.anlegen("neu_auslesen", {"archive": [nr]})["id"]
    f = welt.frage(job, "verlust")
    assert f["archiv"] == nr and f["vergleich"]["verlust"]
    welt.a.antworten(job, {"uebernehmen": uebernehmen})
    d = welt.ende(job)
    assert d["zustand"] == "fertig"
    assert d["ergebnis"]["vergleiche"][0]["vergleich"]["uebernommen"] is uebernehmen
    assert [a[2] for a in welt.aufrufe] == ([False, True] if uebernehmen else [False])
    assert welt.indiziert == (["a.zip"] if uebernehmen else [])


def test_probelauf_fragt_nie(welt):
    ids = [welt.archivzeile(n) for n in ("a.zip", "b.zip")]
    auslesen(welt, lambda *a: vergleich(verlust=True, uebernommen=False))
    welt.a.start()
    job = welt.a.anlegen("neu_auslesen", {"archive": ids, "probelauf": True})["id"]
    d = welt.ende(job)
    assert d["zustand"] == "fertig" and len(d["ergebnis"]["vergleiche"]) == 2
    assert not any(e["zustand"] == "rueckfrage" for e in welt.gesehen)
    assert welt.indiziert == [] and [a[1] for a in welt.aufrufe] == [True, True]


def test_abbruch_beim_neu_auslesen(welt):
    ids = [welt.archivzeile(n) for n in ("a.zip", "b.zip")]
    auslesen(welt, lambda *a: {"tor": welt.schleuse.port, "part": True})
    welt.a.start()
    job = welt.a.anlegen("neu_auslesen", {"archive": ids})["id"]
    c = welt.schleuse.ankunft()
    welt.a.abbrechen(job)
    assert welt.ende(job)["zustand"] == "abgebrochen"
    assert welt.schleuse.ist_beendet(c) and len(welt.aufrufe) == 1
    assert sorted(p.name for p in welt.archiv.iterdir()) == ["a.zip", "b.zip"]
    assert (welt.archiv / "a.zip").read_bytes() == b"alt"


def test_dasselbe_archiv_nie_zweimal_zugleich(welt):
    nr = welt.archivzeile("a.zip")
    fertig = vergleich()["nach"]
    auslesen(welt, lambda *a: {"tor": welt.schleuse.port, "nach": fertig})
    welt.a.start()
    a, b = (welt.a.anlegen("neu_auslesen", {"archive": [nr]})["id"] for _ in range(2))
    c = welt.schleuse.ankunft()
    welt.zustand(b, "laeuft")
    assert len(welt.aufrufe) == 1
    welt.schleuse.weiter(c)
    welt.schleuse.weiter(welt.schleuse.ankunft())
    assert [welt.abwarten(j)["zustand"] for j in (a, b)] == ["fertig"] * 2
    assert len(welt.aufrufe) == 2


# ─── Befehlszeilen ───────────────────────────────────────────────────────────

def test_befehlszeile_abbild():
    b = A.argv_abbild([Path("/e/a.hfe"), Path("/e/b.hfe")], Path("/z/x.zip"), "-rf")
    assert b[1:3] == ["-m", "app.disktool.archive"]
    assert b[3:] == [str(Path("/e/a.hfe")), str(Path("/z/x.zip")), f"--satz={Path('/e/b.hfe')}",
                     "--bezeichnung=-rf", "--progress=json"]
    assert "--force" not in b


def test_befehlszeile_diskette_versteht_die_kommandozeile():
    from app.disktool.physical_cli import _parser

    b = A.argv_diskette(Path("/z/x.zip"), "-Nr. 1", {"drive": "b", "cyls": 40, "heads": 1,
                                                     "drive_rpm": 300, "double_step": True})
    assert Path(b[1]).name == "main.py" and b[2] == "--physical"
    o = _parser().parse_args(b[2:])
    assert (o.befehl, o.rest) == ("archive", [str(Path("/z/x.zip"))])
    assert (o.label, o.drive, o.cyls, o.heads, o.drive_rpm, o.double_step, o.write) == (
        "-Nr. 1", "b", 40, 1, 300, True, False)
    assert o.progress == "json"


def test_befehlszeile_neu_auslesen():
    b = A.argv_neu_auslesen(Path("/z/x.zip"), True, False)
    assert b[1:5] == ["-m", "app.disktool.archiv_aendern", "neu-auslesen",
                      str(Path("/z/x.zip"))]
    assert b[5:] == ["--probelauf", "--progress=json"]
    assert "--verlust-erlaubt" in A.argv_neu_auslesen(Path("x"), False, True)


def test_python_statt_pythonw(monkeypatch, tmp_path):
    (tmp_path / "python.exe").write_bytes(b"")
    monkeypatch.setattr(sys, "executable", str(tmp_path / "pythonw.exe"))
    assert A.python_programm() == str(tmp_path / "python.exe")
