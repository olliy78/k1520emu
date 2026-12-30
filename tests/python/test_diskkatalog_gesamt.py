"""Gesamtprobe von DiskKatalog (Entwurf 54a, AP A13).

Nichts ist ersetzt: ``main.py dienst`` laeuft als Unterprozess, die Auftraege rufen die echten
DiskTool-Programme, die Abbilder kommen aus ``tests/fixtures/disks`` und die Web-Oberflaeche
laeuft im Chromium gegen genau diesen Dienst.  Alles liegt unter einem eigenen HOME.
"""

from __future__ import annotations

import base64
import hashlib
import http.client
import json
import os
import shutil
import signal
import subprocess
import sys
import threading
import time
import urllib.request
import zipfile
from pathlib import Path
from urllib.parse import quote, urlsplit

import pytest

from conftest import requires_disk
from test_diskkatalog_export import SCHEMA, pruefe
from test_diskkatalog_web import Browser, WebSocket
from test_diskkatalog_web import chrom  # noqa: F401  (Fixture; nimmt unser ``dienst``)

pytestmark = [requires_disk,
              pytest.mark.skipif(os.name == "nt",
                                 reason="prueft das Ende ueber SIGTERM und /proc")]

WURZEL = Path(__file__).resolve().parents[2]
MAIN = WURZEL / "app" / "diskkatalog" / "main.py"
DISKS = Path(__file__).resolve().parents[1] / "fixtures" / "disks"
CPM = DISKS / "cpa_cpa780_k5601_noclock.hfe"
UDOS = DISKS / "udos_boot_scp.hfe"
SATZ = [DISKS / "mutos8000_tar_satz1.dmk", DISKS / "mutos8000_tar_satz2.dmk"]
ENDE = ("fertig", "fehler", "abgebrochen", "rueckfrage")


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def abbild_mit_text(vorlage, ziel: Path, text: str, name="WORT.TXT") -> Path:
    """Kopie (bzw. neue Diskette fuer ein Dateisystem) mit einer bekannten Textdatei."""
    from app.core_binding.k1520disk import DiskTool

    quelle = ziel.parent / name
    quelle.write_bytes(text.encode("ascii"))
    if isinstance(vorlage, Path):
        shutil.copy(vorlage, ziel)
        oeffnen = lambda: DiskTool.open(ziel, read_only=False)  # noqa: E731
    else:
        oeffnen = lambda: DiskTool.create(ziel, vorlage)  # noqa: E731
    with oeffnen() as d:
        d.insert(quelle, name)
        d.flush() if hasattr(d, "flush") else d.save()
    quelle.unlink()
    return ziel


def auszug(abbild: Path, name: str, ordner: Path) -> bytes:
    """Die Datei so, wie das DiskTool sie herausholt."""
    from app.core_binding.k1520disk import DiskTool

    ziel = ordner / "auszug.bin"
    with DiskTool.open(abbild) as d:
        d.extract(name, ziel)
    return ziel.read_bytes()


def kinder(pid: int) -> list:
    aus = []
    for p in Path("/proc").glob("[0-9]*/stat"):
        try:
            rest = p.read_text().rsplit(")", 1)[1].split()
        except OSError:
            continue
        if int(rest[1]) == pid and rest[0] != "Z":
            aus.append(int(p.parent.name))
    return aus


def lebt(pid: int) -> bool:
    try:
        return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0] != "Z"
    except OSError:
        return False


class Dienst:
    """``main.py dienst`` als Unterprozess; Anmeldung ueber den ausgegebenen Startlink."""

    def __init__(self, basis: Path):
        self.basis = Path(basis)
        self.ablage, self.eingang = self.basis / "archive", self.basis / "eingang"
        for o in (self.ablage, self.eingang, self.basis / "home"):
            o.mkdir(parents=True, exist_ok=True)
        self.db = self.basis / "db" / "index.sqlite"
        self.konfig = self.basis / "diskkatalog.yaml"
        if not self.konfig.exists():
            self.konfig.write_text(json.dumps({
                "archiv_ordner": str(self.ablage), "eingang_ordner": str(self.eingang),
                "intervall": 3600, "sammler_id": "11111111-2222-4333-8444-555555555555",
                "sammler_name": "Probe", "datenbank": str(self.db)}), encoding="utf-8")
        self.p = None

    def _umgebung(self) -> dict:
        env = {k: v for k, v in os.environ.items()
               if not k.startswith(("XDG_", "DISKKATALOG", "K1520_DATA"))}
        home = self.basis / "home"
        env.update(HOME=str(home), USERPROFILE=str(home), APPDATA=str(home / "appdata"),
                   XDG_CONFIG_HOME=str(home / "cfg"), XDG_DOCUMENTS_DIR=str(home / "dok"),
                   K1520_DATA=str(self.basis / "daten"), PYTHONDONTWRITEBYTECODE="1",
                   PYTHONIOENCODING="utf-8")
        return env

    def start(self):
        with open(self.basis / "dienst.log", "ab") as log:
            self.p = subprocess.Popen(
                [sys.executable, str(MAIN), "--konfig", str(self.konfig), "dienst"],
                stdout=subprocess.PIPE, stderr=log, env=self._umgebung(), text=True,
                encoding="utf-8")
        frist = threading.Timer(30, self.p.kill)
        frist.start()
        self.link = self.p.stdout.readline().strip()
        frist.cancel()
        assert self.link, self.protokoll()
        u = urlsplit(self.link)
        self.port = u.port
        status, kopf, _ = self.roh("GET", f"{u.path}?{u.query}", {}, None)
        assert status in (200, 302, 303), status
        self.cookie = kopf["Set-Cookie"].split(";")[0]
        return self

    def protokoll(self) -> str:
        return (self.basis / "dienst.log").read_text(encoding="utf-8", errors="replace")

    def stop(self) -> int:
        if self.p is None:
            return 0
        self.p.terminate()
        try:
            return self.p.wait(30)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()
            raise AssertionError("Dienst endet nach SIGTERM nicht:\n" + self.protokoll())
        finally:
            self.p.stdout.close()
            self.p = None

    def roh(self, methode, ziel, kopf, koerper):
        con = http.client.HTTPConnection("127.0.0.1", self.port, timeout=30)
        try:
            con.request(methode, ziel, body=koerper, headers=kopf)
            r = con.getresponse()
            return r.status, dict(r.getheaders()), r.read()
        finally:
            con.close()

    def api(self, methode, pfad, daten=None, *, roh=None, status=200):
        kopf, koerper = {"Cookie": self.cookie}, roh
        if roh is not None:
            kopf["Content-Type"] = "application/octet-stream"
        elif methode != "GET":
            kopf["Content-Type"] = "application/json"
            koerper = json.dumps(daten or {}).encode("utf-8")
        code, felder, inhalt = self.roh(methode, "/api/v1" + pfad, kopf, koerper)
        assert code == status, (methode, pfad, code, inhalt[:400])
        if "json" in felder.get("Content-Type", "") and "Content-Disposition" not in felder:
            return json.loads(inhalt)
        return inhalt

    def hochladen(self, quelle: Path, name: str = ""):
        name = name or quelle.name
        self.api("POST", f"/eingang?name={quote(name)}", roh=quelle.read_bytes())

    def warte(self, bedingung, frist=60):
        ende = time.monotonic() + frist
        while True:
            wert = bedingung()
            if wert:
                return wert
            assert time.monotonic() < ende, "Zeit abgelaufen\n" + self.protokoll()
            time.sleep(0.05)     # Abfrageabstand, keine Synchronisation

    def auftrag(self, art, angaben, erwartet="fertig"):
        nr = self.api("POST", "/auftraege", {"art": art, "angaben": angaben})["id"]

        def fertig():
            a = self.api("GET", f"/auftraege/{nr}")
            return a if a["zustand"] in ENDE else None

        a = self.warte(fertig, 90)
        assert a["zustand"] == erwartet, a
        return a

    def archive(self) -> dict:
        return {a["pfad"]: a for a in self.api("GET", "/archive?je_seite=200")["treffer"]}

    def dateien(self, pfad: str) -> dict:
        nr = self.archive()[pfad]["id"]
        return {(d["ordner"] + "/" if d["ordner"] else "") + d["name"]: d
                for d in self.api("GET", f"/archive/{nr}/dateien")}

    def voll(self, pfad: str) -> dict:
        return self.api("GET", f"/archive/{self.archive()[pfad]['id']}")

    def aendern(self, pfad: str, aenderung: dict) -> dict:
        a = self.voll(pfad)
        return self.api("PATCH", f"/archive/{a['id']}/angaben",
                        {"aenderung": aenderung, "erwartet_sha256": a["sha256"]})

    def reste(self) -> list:
        return [str(p) for o in (self.ablage, self.eingang, self.db.parent, self.basis / "daten")
                if o.exists() for p in o.rglob("*")
                if p.name.endswith((".part", ".instanz"))]


class Ereignisstrom(threading.Thread):
    """Liest ``/ereignisse``, bis ein Auftrag beendet ist."""

    def __init__(self, dienst):
        super().__init__(daemon=True)
        self.con = http.client.HTTPConnection("127.0.0.1", dienst.port, timeout=60)
        self.con.request("GET", "/api/v1/ereignisse", headers={"Cookie": dienst.cookie})
        self.antwort = self.con.getresponse()
        assert self.antwort.status == 200
        self.auftraege, self.namen = [], set()
        self.start()

    def run(self):
        name = ""
        try:
            for zeile in self.antwort:
                if zeile.startswith(b"event:"):
                    name = zeile[6:].strip().decode()
                    self.namen.add(name)
                elif zeile.startswith(b"data:") and name == "auftrag":
                    self.auftraege.append(json.loads(zeile[5:]))
                    if self.auftraege[-1]["zustand"] in ENDE:
                        return
        finally:
            self.con.close()


@pytest.fixture
def dienst_neu(tmp_path):
    d = Dienst(tmp_path)
    d.start()
    yield d
    d.stop()


# ─── a) Voller Weg ───────────────────────────────────────────────────────────

def test_voller_weg(dienst_neu, tmp_path):
    d = dienst_neu
    vorlage = abbild_mit_text(CPM, tmp_path / "brief.hfe",
                              "Ein Brief mit dem Wort Zauberstab.\r\n" * 3)
    d.hochladen(vorlage)
    assert (d.eingang / "brief.hfe").read_bytes() == vorlage.read_bytes()

    strom = Ereignisstrom(d)
    nr = d.api("POST", "/auftraege", {"art": "abbild_archivieren", "angaben": {
        "dateien": ["brief.hfe"], "beschriftung": "Briefdiskette",
        "angaben": {"titel": "Erste Probe", "rechner": ["a5120"]}}})["id"]
    strom.join(90)
    assert not strom.is_alive(), d.protokoll()
    ende = strom.auftraege[-1]
    assert (ende["id"], ende["zustand"], ende["anteil"]) == (nr, "fertig", 1.0), ende
    pfad = "Briefdiskette.zip"
    assert ende["ergebnis"]["archive"][0]["pfad"] == pfad
    d.warte(lambda: pfad in d.archive())
    assert (d.eingang / "brief.hfe").is_file()

    a = d.archive()[pfad]
    assert (a["titel"], a["zustand"], a["rechner"]) == ("Erste Probe", "ok", ["a5120"])
    for q, bereich in (("WORT.TXT", "name"), ("zauberstab", "text"), ("Erste Probe", "angaben")):
        t = d.api("GET", f"/suche?q={quote(q)}&in={bereich}")["treffer"]
        assert [x["archiv"]["pfad"] for x in t] == [pfad], (q, bereich)

    # Datei: Vorschau und Download gegen den Auszug des DiskTools
    for name in ("WORT.TXT", "PIP.COM"):
        datei = d.dateien(pfad)[name]
        soll = auszug(vorlage, name, tmp_path)
        assert d.api("GET", f"/dateien/{datei['id']}/inhalt") == soll, name
        assert datei["sha256"] == sha(soll)
    wort = d.dateien(pfad)["WORT.TXT"]
    assert "Zauberstab" in d.api("GET", f"/dateien/{wort['id']}/vorschau")["text"]

    # Angaben: PATCH, veralteter Stand, Sammelaenderung
    alt = d.voll(pfad)
    neu = d.aendern(pfad, {"titel": "Zweiter Titel", "ort": "Geheimkasten-7",
                           "herkunft": {"nachlass": "Sammlung X",
                                        "quelle_pfad": "/home/jemand/geheim"}})
    assert neu["sha256"] != alt["sha256"] and neu["ort"] == "Geheimkasten-7"
    e = d.api("PATCH", f"/archive/{alt['id']}/angaben",
              {"aenderung": {"titel": "x"}, "erwartet_sha256": alt["sha256"]}, status=409)
    assert e["fehler"]["kennung"] == "veraltet"
    assert d.voll(pfad)["titel"] == "Zweiter Titel"
    r = d.api("POST", "/archive/angaben", {"archive": [alt["id"], 99999], "aenderung": {
        "schlagworte_dazu": ["probe"], "beschreibung": "Zeile Aal"}})["ergebnisse"]
    assert [x["ok"] for x in r] == [True, False]

    # Neu auslesen: Probelauf schreibt nichts, der echte Lauf behaelt die Angaben
    datei = d.ablage / pfad
    stand = datei.read_bytes()
    probe = d.auftrag("neu_auslesen", {"archive": [alt["id"]], "probelauf": True})
    v = probe["ergebnis"]["vergleiche"][0]["vergleich"]
    assert not v["verlust"] and v["dateien"] == {"neu": [], "fehlt": [], "anders": []}, v
    assert datei.read_bytes() == stand
    echt = d.auftrag("neu_auslesen", {"archive": [alt["id"]], "probelauf": False})
    assert echt["ergebnis"]["vergleiche"][0]["vergleich"]["uebernommen"]
    assert datei.read_bytes() != stand
    v = d.voll(pfad)
    assert (v["titel"], v["ort"], v["schlagworte"]) == ("Zweiter Titel", "Geheimkasten-7", ["probe"])
    assert d.api("GET", f"/dateien/{d.dateien(pfad)['WORT.TXT']['id']}/inhalt") \
        == auszug(vorlage, "WORT.TXT", tmp_path)

    # Dublette durch Kopie, private Diskette, Export
    shutil.copy(datei, d.ablage / "kopie.zip")
    geheim = abbild_mit_text(CPM, tmp_path / "geheim.hfe",
                             "Vertraulicher Inhalt Nebelhorn\r\n", "NEBEL.TXT")
    d.hochladen(geheim)
    d.auftrag("abbild_archivieren", {"dateien": ["geheim.hfe"], "beschriftung": "Nebelbank",
                                     "angaben": {"privat": True}})
    d.api("POST", "/index/abgleich", {"loeschen_bestaetigt": False})
    os.utime(d.ablage / "kopie.zip", (time.time() - 3600,) * 2)
    d.api("POST", "/index/abgleich", {"loeschen_bestaetigt": False})
    d.warte(lambda: {"kopie.zip", "Nebelbank.zip"} <= set(d.archive()))
    gruppen = d.api("GET", "/dubletten?art=diskette")["treffer"]
    assert any({pfad, "kopie.zip"} <= {x["pfad"] for x in g["archive"]} for g in gruppen), gruppen

    antwort = d.api("POST", "/export", {"abbilder": False})
    zdatei = tmp_path / "export.zip"
    zdatei.write_bytes(d.api("GET", f"/export/{antwort['datei']}"))
    with zipfile.ZipFile(zdatei) as z:
        roh = {n: z.read(n) for n in z.namelist()}
    pruefe(json.loads(roh["manifest.json"]), SCHEMA["$defs"]["manifest"])
    for name, art in (("disketten.jsonl", "diskette"), ("dateien.jsonl", "datei"),
                      ("inhalte.jsonl", "inhalt")):
        for zeile in roh[name].decode("utf-8").split("\n"):
            if zeile:
                pruefe(json.loads(zeile), SCHEMA["$defs"][art])
    alles = b"".join(roh.values())
    assert "Zweiter Titel".encode() in alles and b"Sammlung X" in alles
    privat = d.voll("Nebelbank.zip")
    nebel = d.dateien("Nebelbank.zip")["NEBEL.TXT"]
    for nadel in ("Geheimkasten-7", "/home/jemand", str(tmp_path), "Nebelbank", "NEBEL.TXT",
                  nebel["sha256"], privat["kennung"], "Zauberstab"):
        assert nadel.encode() not in alles, nadel

    assert d.stop() == 0, d.protokoll()
    assert d.reste() == []
    assert "Traceback" not in d.protokoll()


# ─── b) und c) Dateisysteme, Neuaufbau, Abbruch ──────────────────────────────

def _bestand(d) -> dict:
    felder = ("kennung", "anzeige", "titel", "beschriftung", "schlagworte", "rechner",
              "dateisystem", "fs_typ", "format", "dateizahl", "belegt", "zustand", "privat")
    return {pfad: ({k: a[k] for k in felder}, d.voll(pfad)["ort"],
                   sorted((n, f["sha256"], f["groesse"]) for n, f in d.dateien(pfad).items()))
            for pfad, a in d.archive().items()}


def test_dateisysteme_neuaufbau_und_abbruch(dienst_neu, tmp_path):
    d = dienst_neu
    udos = tmp_path / "udos.hfe"
    shutil.copy(UDOS, udos)
    wega = abbild_mit_text("wega_ds80_9x512", tmp_path / "wega.hfe", "Wegaquitte\n", "quitte.txt")
    cpm = abbild_mit_text(CPM, tmp_path / "cpm.hfe", "Apfelmus\r\n")
    for q in (udos, wega, cpm, *SATZ):
        d.hochladen(q)
    for namen, label in ((["udos.hfe"], "Udos"), (["wega.hfe"], "Wega"), (["cpm.hfe"], "Cpm"),
                         ([p.name for p in SATZ], "Satz")):
        d.auftrag("abbild_archivieren", {"dateien": namen, "beschriftung": label})
    d.warte(lambda: len(d.archive()) == 4)
    a = d.archive()
    assert {p: x["fs_typ"] for p, x in a.items()} == {
        "Udos.zip": "udos", "Wega.zip": "wega", "Cpm.zip": "cpm", "Satz.zip": "tar"}
    assert all(x["zustand"] == "ok" and x["dateizahl"] for x in a.values()), a
    assert [x["nr"] for x in d.voll("Satz.zip")["abbilder"]] == [1, 2]
    for pfad, quelle, name in (("Udos.zip", udos, "Side0/CAT"), ("Wega.zip", wega, "quitte.txt")):
        f = d.dateien(pfad)[name]
        assert d.api("GET", f"/dateien/{f['id']}/inhalt") == auszug(quelle, name, tmp_path)
    t = d.api("GET", "/suche?q=wegaquitte&in=text")["treffer"]
    assert [x["archiv"]["pfad"] for x in t] == ["Wega.zip"]
    d.aendern("Satz.zip", {"titel": "Werkzeugsatz", "ort": "Regal", "schlagworte": ["tar"]})
    vorher = _bestand(d)

    assert d.stop() == 0, d.protokoll()
    shutil.rmtree(d.db.parent)
    for p in d.ablage.glob("*.zip"):   # aelter als die Ruhefrist: schon der erste Lauf nimmt sie
        os.utime(p, (time.time() - 3600,) * 2)
    d.start()
    d.warte(lambda: len(d.archive()) == 4)
    assert _bestand(d) == vorher

    # Beenden mitten im Auftrag
    ids = [x["id"] for x in d.archive().values()]
    nr = d.api("POST", "/auftraege", {"art": "neu_auslesen",
                                      "angaben": {"archive": ids, "probelauf": False}})["id"]
    pid = d.p.pid
    if os.path.isdir("/proc"):
        prozess = d.warte(lambda: kinder(pid))
    else:
        prozess = []
        d.warte(lambda: d.api("GET", f"/auftraege/{nr}")["zustand"] == "laeuft")
    assert d.stop() == 0, d.protokoll()
    assert [p for p in prozess if lebt(p)] == [], "Kindprozess lebt weiter"
    assert d.reste() == []
    d.start()
    a = d.api("GET", f"/auftraege/{nr}")
    assert a["zustand"] == "fehler" and "unterbrochen" in a["meldung"], a
    d.api("POST", "/index/abgleich", {"loeschen_bestaetigt": False})
    jetzt = _bestand(d)
    assert set(jetzt) == set(vorher)
    assert {p: (w[0]["zustand"], w[1], w[2]) for p, w in jetzt.items()} \
        == {p: (w[0]["zustand"], w[1], w[2]) for p, w in vorher.items()}
    for p in d.ablage.glob("*.zip"):
        with zipfile.ZipFile(p) as z:
            assert z.testzip() is None, p.name


def test_umbenannt_im_archiv_ist_kein_verlust():
    """Ein aelteres Archiv fuehrt ``wega`` neben ``WEGA``; heute heisst es ``wega~1``."""
    from types import SimpleNamespace as N

    from app.disktool.archiv_aendern import _vergleich

    def satz(*dateien):
        return N(format="f", dateisystem="s", dateien=[
            N(ordner="", name=n, disk_name=dn, sha256=x, beschaedigt=False) for n, dn, x in dateien])

    disk = {"format": "f", "filesystem": "s"}
    alt = satz(("WEGA", "", "1"), ("wega", "", "2"))
    v = _vergleich(alt, satz(("WEGA", "", "1"), ("wega~1", "wega", "2")), disk, disk, False)
    assert not v["verlust"] and v["dateien"] == {"neu": [], "fehlt": [], "anders": []}
    assert any("wega~1" in h for h in v["hinweise"])
    v = _vergleich(alt, satz(("WEGA", "", "1"), ("wega~1", "wega", "3")), disk, disk, False)
    assert v["verlust"] and v["dateien"]["fehlt"] == ["wega"]


#: Kein Textknoten darf aus einem nicht gezeigten Zweig stammen.
KEINE_UNWERTE = ("[...(function*(w){let n; while (n = w.nextNode()) yield n.textContent;})"
                 "(document.createTreeWalker(document.querySelector('main'), 4))]"
                 ".every(t => !['false', 'null', 'undefined'].includes(t))")


# ─── d) Die echte Oberflaeche gegen den echten Dienst ────────────────────────

@pytest.fixture(scope="module")
def dienst(tmp_path_factory):
    """Name und Form wie in test_diskkatalog_web: daran haengt dessen Fixture ``chrom``."""
    tmp = tmp_path_factory.mktemp("web")
    d = Dienst(tmp)
    d.start()
    try:
        for name, inhalt in (("Alpha", "Zauberstab Alpha\r\n"), ("Beta", "Nur Beta\r\n"),
                             ("Gamma", "Nur Gamma\r\n")):
            d.hochladen(abbild_mit_text(CPM, tmp / f"{name}.hfe", inhalt))
            d.auftrag("abbild_archivieren", {  # ohne Beschriftung: erscheint in der Pflege
                "dateien": [f"{name}.hfe"], "beschriftung": name if name == "Alpha" else ""})
        d.hochladen(SATZ[0], "neu.dmk")
        d.warte(lambda: len(d.archive()) == 3)
        yield d, f"http://127.0.0.1:{d.port}"
    finally:
        d.stop()


def test_oberflaeche_gegen_den_echten_dienst(dienst, chrom, tmp_path):  # noqa: F811
    d, basis = dienst
    b = chrom
    # Anmeldung mit dem Cookie, das der Startlink gesetzt hat (er gilt nur einmal).
    b.befehl("Network.setCookie", name=d.cookie.split("=", 1)[0],
             value=d.cookie.split("=", 1)[1], url=basis, httpOnly=True, sameSite="Strict")
    alpha = d.archive()["Alpha.zip"]

    # Suche mit Treffer und Filter
    b.oeffnen("#/suche")
    b.tippe("#suchfeld", "zauberstab")
    b.warte("document.querySelector('#trefferzahl').textContent === '1 Diskette'")
    b.da("ul.treffer a.titel", "Alpha")
    b.klick("input[name=fs]")
    b.warte("location.hash.includes('fs=')")
    b.warte("document.querySelector('#trefferzahl').textContent === '1 Diskette'")
    b.da("details.filter summary", "Filter (aktiv)")

    # Diskettenseite, Angaben speichern
    b.klick("ul.treffer a.titel", "Alpha")
    b.da("#bearbeiten summary")
    assert b.js(KEINE_UNWERTE), "Diskettenseite zeigt false/null"
    b.klick("main tbody a.dateiname", "PIP.COM")
    b.da("#vorschau pre")
    assert b.js(KEINE_UNWERTE), "Dateiseite zeigt false/null"
    b.klick("#zur-diskette")
    b.da("#bearbeiten summary")
    b.klick("#bearbeiten summary")
    b.tippe("#bearbeiten input[name=titel]", "Titel aus dem Browser")
    b.klick("#bearbeiten button[type=submit]")
    b.da("main h1", "Titel aus dem Browser")    # Ueberschrift folgt dem Speichern
    assert d.voll("Alpha.zip")["titel"] == "Titel aus dem Browser"
    assert d.voll("Alpha.zip")["id"] == alpha["id"]

    # Archivieren aus dem Eingang mit Fortschritt
    b.oeffnen("#/auftraege")
    b.klick("#eingang input[value='neu.dmk']")
    b.tippe("#abbild-beschriftung", "Aus dem Browser")
    b.klick("#abbild-form button[type=submit]")
    b.warte("[...document.querySelectorAll('#auftragsliste article')].some(a => "
            "a.textContent.includes('Aus dem Browser') && "
            "a.querySelector('.marke-klein').textContent === 'fertig' && "
            "a.querySelector('progress').hidden)")
    d.warte(lambda: any(p.startswith("Aus") for p in d.archive()))

    # Sammelaenderung: eines der beiden Archive scheitert absichtlich
    b.oeffnen("#/pflege?art=unbeschriftet")
    b.da("ul.treffer a.titel", "Gamma")
    kaputt = d.ablage / "Beta.zip"
    heil = kaputt.read_bytes()
    kaputt.write_bytes(b"kaputt")
    try:
        b.klick("#alle")
        b.warte("!document.querySelector('#sammel-speichern').disabled")
        b.klick("#sammel summary")
        b.tippe("#sammel input[name=ort]", "Schrank")
        b.klick("#sammel-speichern")
        b.da("#sammel-ergebnis [role=alert] li")
        meldung = b.text("#sammel-ergebnis")
        assert meldung.startswith("1 Diskette geändert.") and "Beta:" in meldung, meldung
    finally:
        kaputt.write_bytes(heil)
    assert d.voll("Gamma.zip")["ort"] == "Schrank"

    # Export herunterladen
    laden = tmp_path / "laden"
    laden.mkdir()
    b.befehl("Page.setDownloadBehavior", behavior="allow", downloadPath=str(laden))
    b.oeffnen("#/export")
    b.da("#export-vorschau dt", "Disketten")
    b.klick("#export-erzeugen")
    b.klick("#export-ergebnis a", "Herunterladen")
    datei = d.warte(lambda: list(laden.glob("diskkatalog_*.zip")))[0]
    d.warte(lambda: zipfile.is_zipfile(datei))

    assert b.js("window.__csp") == []
    assert b.stoerungen() == []
    b.foto("gesamt_export")
    b.befehl("Network.clearBrowserCookies")


def test_viele_offene_reiter_bleiben_bedienbar(dienst, chrom):  # noqa: F811
    """Jede Seite haelt den Ereignisstrom offen, HTTP/1.1 erlaubt je Rechner sechs
    Verbindungen: ohne Freigabe in verdeckten Reitern stand ab dem siebten alles."""
    d, basis = dienst
    name, wert = d.cookie.split("=", 1)
    chrom.befehl("Network.setCookie", name=name, value=wert, url=basis)
    port = chrom.ws.s.getpeername()[1]     # der DevTools-Port
    oeffner = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def devtools(pfad, methode="GET"):
        anfrage = urllib.request.Request(f"http://127.0.0.1:{port}{pfad}", method=methode)
        with oeffner.open(anfrage, timeout=20) as r:
            return r.read()

    reiter = []
    try:
        for _ in range(8):
            ziel = json.loads(devtools("/json/new?about:blank", "PUT"))
            tab = Browser(WebSocket(ziel["webSocketDebuggerUrl"]), basis)
            reiter.append((ziel["id"], tab))
            tab.oeffnen("#/suche")
            tab.warte("document.querySelector('#stand').textContent.includes('Disketten')")
    finally:
        for nr, tab in reiter:
            tab.ws.zu()
            devtools(f"/json/close/{nr}")
        chrom.befehl("Network.clearBrowserCookies")
