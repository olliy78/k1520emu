"""Dienst, Endpunkte, openapi.yaml und Kommandozeile von DiskKatalog (Entwurf 54a, Paket A8)."""

from __future__ import annotations

import hashlib
import http.client
import io
import json
import os
import queue
import re
import signal
import socket
import subprocess
import sys
import threading
import time
import types
import zipfile
from pathlib import Path
from urllib.parse import quote, urljoin, urlsplit

import pytest
import yaml

from app import programme
from app.disktool import archiv_aendern
from app.diskkatalog import dienst as D
from app.diskkatalog import main as haupt
from app.diskkatalog.http import api
from app.diskkatalog.http.router import Router
from app.diskkatalog.http.server import HttpDienst
from app.diskkatalog.konfig import Konfig
from app.diskkatalog.modelle import SammlungFehler
from conftest import requires_disk
from diskkatalog_hilfe import baue_archiv, sha

WURZEL = Path(__file__).resolve().parents[2]
MAIN = WURZEL / "app" / "diskkatalog" / "main.py"
BESCHREIBUNG = yaml.safe_load(
    (WURZEL / "app" / "diskkatalog" / "http" / "openapi.yaml").read_text(encoding="utf-8"))
TEXT = "Das ist ein Brief an die Kollegen mit dem Wort Zauberstab.\r\n"
BINAER = bytes(range(256)) * 100


# ─── Schemapruefung gegen openapi.yaml ──────────────────────────────────────

_TYPEN = {"string": str, "integer": int, "boolean": bool, "number": (int, float),
          "array": list, "object": dict, "null": type(None)}


def pruefe_schema(wert, schema, wo="$"):
    if "$ref" in schema:
        schema = BESCHREIBUNG["components"]["schemas"][schema["$ref"].rsplit("/", 1)[1]]
    if "anyOf" in schema:
        for s in schema["anyOf"]:
            try:
                return pruefe_schema(wert, s, wo)
            except AssertionError:
                pass
        raise AssertionError(f"{wo}: passt zu keiner Form")
    typen = schema.get("type")
    typen = [typen] if isinstance(typen, str) else typen
    assert any(isinstance(wert, _TYPEN[t]) and not (t != "boolean" and isinstance(wert, bool))
               for t in typen), f"{wo}: {type(wert).__name__} statt {typen}"
    if "enum" in schema:
        assert wert in schema["enum"], f"{wo}: {wert!r}"
    if isinstance(wert, list):
        for i, w in enumerate(wert):
            pruefe_schema(w, schema["items"], f"{wo}[{i}]")
    if isinstance(wert, dict):
        felder = schema.get("properties", {})
        for name in schema.get("required", []):
            assert name in wert, f"{wo}.{name} fehlt"
        for name, w in wert.items():
            if name in felder:
                pruefe_schema(w, felder[name], f"{wo}.{name}")
            else:
                assert schema.get("additionalProperties"), f"{wo}.{name} ist nicht beschrieben"


def _muster(pfad):
    return re.compile(re.sub(r"\\\{\w+\\\}", "[^/]+", re.escape(pfad)))


def beschrieben(methode, pfad):
    treffer = [p for p, o in BESCHREIBUNG["paths"].items()
               if methode in o and _muster(p).fullmatch(pfad)]
    treffer.sort(key=lambda p: p.count("{"))
    return BESCHREIBUNG["paths"][treffer[0]][methode]


# ─── Aufbau ─────────────────────────────────────────────────────────────────

def alt(pfad):
    """Aelter als die Ruhefrist: der erste Abgleich nimmt die Datei."""
    t = time.time() - 3600
    os.utime(pfad, (t, t))
    return pfad


def archiv(ordner, name, **kw):
    return alt(baue_archiv(ordner / name, **kw))


@pytest.fixture
def aufbau(tmp_path, monkeypatch):
    monkeypatch.setenv("K1520_DATA", str(tmp_path / "daten"))
    ablage, eingang = tmp_path / "archive", tmp_path / "eingang"
    ablage.mkdir()
    eingang.mkdir()
    archiv(ablage, "eins.zip", label="Grundsoftware", abbild=b"ABBILD-EINS",
           dateien={"PIP.COM": BINAER, "BRIEF.TXT": TEXT.encode("ascii")},
           provenance={"sammler": "jemand"})
    archiv(ablage, "unter/zwei.zip", label="Zweite", abbild=b"ABBILD-ZWEI",
           dateien={"BRIEF.TXT": TEXT.encode("ascii")})
    alt(ablage / "unter" / "zwei.zip")
    konfig = Konfig(archiv_ordner=str(ablage), eingang_ordner=str(eingang), intervall=3600.0,
                    sammler_id="1234567890", sammler_name="Test Sammler",
                    datenbank=str(tmp_path / "db" / "s.sqlite"))
    return types.SimpleNamespace(tmp=tmp_path, ablage=ablage, eingang=eingang, konfig=konfig)


class Klient:
    """HTTP gegen den Dienst; prueft jede Antwort gegen die Beschreibung und auf Pfade."""

    def __init__(self, dienst, tmp):
        self.dienst, self.tmp = dienst, tmp
        self.port = dienst.http.port
        teile = urlsplit(dienst.startlink())
        r = self._roh("GET", f"{teile.path}?{teile.query}", {}, None)
        self.cookie = r[1]["Set-Cookie"].split(";")[0]

    def _roh(self, methode, ziel, kopf, koerper):
        con = http.client.HTTPConnection("127.0.0.1", self.port, timeout=20)
        try:
            con.request(methode, ziel, body=koerper, headers=kopf)
            r = con.getresponse()
            return r.status, dict(r.getheaders()), r.read()
        finally:
            con.close()

    def rufe(self, methode, pfad, daten=None, roh=None, status=200, typ=None):
        kopf = {"Cookie": self.cookie}
        koerper = roh
        if roh is not None:
            kopf["Content-Type"] = typ or "application/octet-stream"
        elif methode != "GET":
            kopf["Content-Type"] = "application/json"
            koerper = json.dumps({} if daten is None else daten).encode("utf-8")
        ziel = "/api/v1" + pfad
        code, felder, inhalt = self._roh(methode, ziel, kopf, koerper)
        assert code == status, (methode, pfad, code, inhalt[:300])
        if "json" not in felder.get("Content-Type", "") or "Content-Disposition" in felder:
            return inhalt if status == 200 else None
        d = json.loads(inhalt)
        if status != 200:
            pruefe_schema(d, {"$ref": "#/components/schemas/Fehler"})
            assert str(self.tmp) not in d["fehler"]["text"]
            return d["fehler"]
        op = beschrieben(methode.lower(), urlsplit(ziel).path)
        pruefe_schema(d, op["responses"]["200"]["content"]["application/json"]["schema"])
        if not pfad.startswith("/status"):
            assert str(self.tmp) not in inhalt.decode("utf-8"), pfad
        return d

    def kopf(self, pfad):
        return self._roh("GET", "/api/v1" + pfad, {"Cookie": self.cookie}, None)[1]


def starte(aufbau, **kw):
    d = D.Dienst(aufbau.konfig, **kw)
    d.start()
    if d.abgleich is not None:
        d.abgleich.lauf()
    return d


@pytest.fixture
def dienst(aufbau):
    d = starte(aufbau)
    yield d
    d.stop()


@pytest.fixture
def klient(dienst, aufbau):
    return Klient(dienst, aufbau.tmp)


@pytest.fixture
def aendern(monkeypatch):
    """Das echte Modul; mitgeschrieben wird, was der Dienst ihm uebergibt."""
    protokoll, echt = [], archiv_aendern.angaben_aendern

    def mit(pfad, aenderung, **kw):
        protokoll.append((Path(pfad).name, dict(aenderung), kw.get("kennung")))
        return echt(pfad, aenderung, **kw)

    monkeypatch.setattr(archiv_aendern, "angaben_aendern", mit)
    return protokoll


def nach_name(klient, name="eins"):
    treffer = klient.rufe("GET", "/archive?sort=anzeige")["treffer"]
    return next(t for t in treffer if t["pfad"].endswith(name + ".zip"))


def datei_id(klient, name, archivname="eins"):
    a = nach_name(klient, archivname)
    return next(d["id"] for d in klient.rufe("GET", f"/archive/{a['id']}/dateien")
                if d["name"] == name)


def warte_auftrag(q, zustaende):
    while True:
        name, daten = q.get(timeout=20)
        if name == "auftrag" and daten["zustand"] in zustaende:
            return daten


# ─── openapi.yaml ───────────────────────────────────────────────────────────

def test_openapi_ist_die_routentabelle(dienst):
    routen = {(r.methode.lower(), r.muster.replace(":int}", "}")) for r in dienst.http.router.routen}
    beschr = {(m, p) for p, o in BESCHREIBUNG["paths"].items() for m in o}
    assert routen - beschr == set() and beschr - routen == set()
    assert BESCHREIBUNG["openapi"].startswith("3.1")
    for pfad, ops in BESCHREIBUNG["paths"].items():
        for op in ops.values():
            angegeben = {p["name"] for p in op.get("parameters", []) if p["in"] == "path"}
            assert angegeben == set(re.findall(r"\{(\w+)\}", pfad)), pfad


def test_openapi_verweise_loesen_sich_auf():
    for name in re.findall(r"#/components/schemas/(\w+)", json.dumps(BESCHREIBUNG)):
        assert name in BESCHREIBUNG["components"]["schemas"], name


def test_schemapruefung_findet_abweichungen():
    with pytest.raises(AssertionError):
        pruefe_schema({"adresse": 1}, {"$ref": "#/components/schemas/Adresse"})
    with pytest.raises(AssertionError):
        pruefe_schema({"adresse": "", "mehr": 1}, {"$ref": "#/components/schemas/Adresse"})


# ─── Lesende Endpunkte ──────────────────────────────────────────────────────

def test_status_und_anmeldung(klient, aufbau):
    s = klient.rufe("GET", "/status")
    assert s["archiv_ordner"] == str(aufbau.ablage) and s["eingang_ordner"] == str(aufbau.eingang)
    assert s["zaehler"]["archive"] == 2 and s["sammler_name"] == "Test Sammler"
    klient.cookie = "x=y"
    assert klient.rufe("GET", "/status", status=401)["kennung"] == "anmeldung"
    assert klient.rufe("POST", "/startlink", status=401)["kennung"] == "anmeldung"


def test_suche_und_listen(klient):
    d = klient.rufe("GET", "/suche?q=zauberstab&in=text")
    assert d["gesamt"] == 2 and d["treffer"][0]["dateien"][0]["name"] == "BRIEF.TXT"
    assert klient.rufe("GET", "/suche?q=zauberstab&in=name")["gesamt"] == 0
    assert klient.rufe("GET", "/suche?q=pip&fs=cpa_auto&typ=cpm&von=2026&sort=-anzeige")["gesamt"] == 1
    assert klient.rufe("GET", "/suche?in=quatsch", status=400)["kennung"] == "anfrage_ungueltig"
    assert klient.rufe("GET", "/suche?von=gestern", status=400)
    assert klient.rufe("GET", "/suche?seite=x", status=400)
    assert klient.rufe("GET", "/archive?je_seite=1&seite=2")["treffer"][0]["anzeige"] == "Zweite"
    assert klient.rufe("GET", "/archive?zustand=fehler")["gesamt"] == 0
    assert klient.rufe("GET", "/archive?sort=unsinn", status=400)
    w = klient.rufe("GET", "/filterwerte")
    assert w["typ"][0] == {"wert": "cpm", "anzeige": "CP/M", "anzahl": 2}


def test_filter_trennt_nicht_am_komma(klient, aendern):
    a = nach_name(klient)
    klient.rufe("PATCH", f"/archive/{a['id']}/angaben",
                {"aenderung": {"schlagworte": ["Text, alt"]},
                 "erwartet_sha256": klient.rufe("GET", f"/archive/{a['id']}")["sha256"]})
    assert klient.rufe("GET", "/archive?schlagwort=" + quote("Text, alt"))["gesamt"] == 1
    assert klient.rufe("GET", "/archive?rechner=a&rechner=b")["gesamt"] == 0


def test_archiv_dateien_verzeichnis(klient):
    a = nach_name(klient)
    voll = klient.rufe("GET", f"/archive/{a['id']}")
    assert voll["abbilder"][0]["nr"] == 1 and voll["herkunft"] == {"sammler": "jemand"}
    assert [d["name"] for d in klient.rufe("GET", f"/archive/{a['id']}/dateien")] == \
        ["BRIEF.TXT", "PIP.COM"]
    assert "Grundsoftware" in klient.rufe("GET", f"/archive/{a['id']}/verzeichnis").decode("utf-8")
    assert klient.kopf(f"/archive/{a['id']}/verzeichnis")["Content-Type"].startswith("text/plain")
    for p in ("", "/dateien", "/verzeichnis", "/download", "/abbild"):
        assert klient.rufe("GET", f"/archive/999{p}", status=404)["kennung"] == "nicht_gefunden"


def test_download_und_abbild(klient, aufbau):
    a = nach_name(klient)
    assert klient.rufe("GET", f"/archive/{a['id']}/download") == \
        (aufbau.ablage / "eins.zip").read_bytes()
    assert klient.kopf(f"/archive/{a['id']}/download")["Content-Disposition"].startswith("attachment")
    assert klient.rufe("GET", f"/archive/{a['id']}/abbild?nr=1") == b"ABBILD-EINS"
    assert klient.kopf(f"/archive/{a['id']}/abbild")["Content-Disposition"].startswith("attachment")
    assert klient.rufe("GET", f"/archive/{a['id']}/abbild?nr=2", status=404)


def test_datei_und_vorschau(klient):
    text, bin_ = datei_id(klient, "BRIEF.TXT"), datei_id(klient, "PIP.COM")
    assert klient.rufe("GET", f"/dateien/{text}")["vorkommen"] == 2
    v = klient.rufe("GET", f"/dateien/{text}/vorschau")
    assert "Zauberstab" in v["text"] and not v["gekuerzt"]
    h = klient.rufe("GET", f"/dateien/{bin_}/vorschau?als=hex")
    assert h["gekuerzt"] and len(h["zeilen"]) == 1024
    assert h["zeilen"][1] == {"adresse": 16, "hex": " ".join(f"{i:02x}" for i in range(16, 32)),
                              "zeichen": "." * 16}
    h = klient.rufe("GET", f"/dateien/{bin_}/vorschau?als=hex&ab=25590")
    assert not h["gekuerzt"] and h["zeilen"][0]["adresse"] == 25590
    assert klient.rufe("GET", f"/dateien/{bin_}/inhalt") == BINAER
    assert klient.kopf(f"/dateien/{bin_}/inhalt")["Content-Disposition"].startswith("attachment")
    assert klient.rufe("GET", f"/dateien/{bin_}/vorschau?als=bild", status=400)
    for p in ("", "/vorschau", "/inhalt"):
        assert klient.rufe("GET", f"/dateien/999{p}", status=404)


def test_vorschau_kuerzt_langen_text(aufbau):
    archiv(aufbau.ablage, "lang.zip", dateien={"LANG.TXT": b"Zeile mit Text.\r\n" * 30000},
           abbild=b"L")
    d = starte(aufbau)
    try:
        k = Klient(d, aufbau.tmp)
        v = k.rufe("GET", f"/dateien/{datei_id(k, 'LANG.TXT', 'lang')}/vorschau")
        assert v["gekuerzt"] and len(v["text"].encode("utf-8")) == api.VORSCHAU_TEXT
    finally:
        d.stop()


def test_inhalte_fassungen_dubletten_pflege(klient):
    s = sha(TEXT.encode("ascii"))
    assert len(klient.rufe("GET", f"/inhalte/{s}")["vorkommen"]) == 2
    assert klient.rufe("GET", "/inhalte/" + "0" * 64, status=404)
    assert klient.rufe("GET", "/inhalte/kurz", status=404)
    assert len(klient.rufe("GET", "/fassungen?name=brief.txt")) == 2
    assert klient.rufe("GET", "/fassungen", status=400)
    assert klient.rufe("GET", "/dubletten?art=datei")["treffer"][0]["anzahl"] == 2
    assert klient.rufe("GET", "/dubletten?art=diskette")["gesamt"] == 0
    assert klient.rufe("GET", "/dubletten?art=x", status=400)
    assert klient.rufe("GET", "/pflege?art=unbeschriftet")["gesamt"] == 0
    assert klient.rufe("GET", "/pflege?art=x", status=400)


def test_pfade_aus_der_datenbank_werden_geprueft(klient, dienst, aufbau):
    a = nach_name(klient)
    fremd = archiv(aufbau.tmp, "fremd.zip")
    for rel in ("../fremd.zip", str(fremd), "nicht/da.zip"):
        with dienst.db.schreiben() as con:
            con.execute("UPDATE archiv SET pfad=? WHERE id=?", (rel, a["id"]))
        assert klient.rufe("GET", f"/archive/{a['id']}/download", status=404)
    if os.name != "nt":
        (aufbau.ablage / "link.zip").symlink_to(fremd)
        with dienst.db.schreiben() as con:
            con.execute("UPDATE archiv SET pfad='link.zip' WHERE id=?", (a["id"],))
        assert klient.rufe("GET", f"/archive/{a['id']}/download", status=404)


def test_fehlertexte_ohne_pfade(klient, aufbau, monkeypatch):
    a = nach_name(klient)
    with dienst_fehler(klient, str(aufbau.ablage / "eins.zip")):
        t = klient.rufe("GET", "/archive", status=200)["treffer"]
    assert [x["fehler"] for x in t if x["id"] == a["id"]] == ["Datei eins.zip in eins.zip"]
    (aufbau.ablage / "eins.zip").write_bytes(b"kaputt")
    e = klient.rufe("GET", f"/archive/{a['id']}/abbild", status=400)
    assert e["kennung"] == "archiv_defekt" and str(aufbau.tmp) not in e["text"]


class dienst_fehler:
    """Ein Fehlertext mit Pfaden im Index, wie ihn ein OSError hinterliesse."""

    def __init__(self, klient, pfad):
        self.db, self.text = klient.dienst.db, f"Datei {pfad} in /irgend/wo/eins.zip"

    def __enter__(self):
        with self.db.schreiben() as con:
            con.execute("UPDATE archiv SET fehler=? WHERE pfad='eins.zip'", (self.text,))

    def __exit__(self, *a):
        return False


# ─── Angaben ────────────────────────────────────────────────────────────────

def test_angaben_aendern(klient, aendern):
    a = klient.rufe("GET", f"/archive/{nach_name(klient)['id']}")
    neu = klient.rufe("PATCH", f"/archive/{a['id']}/angaben",
                      {"aenderung": {"titel": "Neuer Titel", "privat": True, "rechner": ["a5120"],
                                     "herkunft": {"sammler": None, "nr": 3}},
                       "erwartet_sha256": a["sha256"]})
    assert neu["titel"] == "Neuer Titel" and neu["privat"] and neu["sha256"] != a["sha256"]
    assert neu["id"] == a["id"] and aendern[0][2] is None
    assert klient.rufe("GET", "/suche?q=Neuer&in=angaben")["gesamt"] == 1
    e = klient.rufe("PATCH", f"/archive/{a['id']}/angaben",
                    {"aenderung": {"titel": "x"}, "erwartet_sha256": a["sha256"]}, status=409)
    assert e["kennung"] == "veraltet"


@pytest.mark.parametrize("aenderung", [
    {}, {"unbekannt": 1}, {"titel": 1}, {"titel": None}, {"titel": "x" * 501}, {"titel": "a\x00"},
    {"titel": "\ud800"}, {"privat": "ja"}, {"rechner": "a5120"}, {"schlagworte": [1]},
    {"schlagworte": ["a"] * 101}, {"schlagworte_dazu": ["a"]}, {"herkunft": []},
    {"herkunft": {"": 1}}, {"herkunft": {"a": "x" * 30000}}, "text"])
def test_angaben_pruefen(klient, aendern, aenderung):
    a = klient.rufe("GET", f"/archive/{nach_name(klient)['id']}")
    e = klient.rufe("PATCH", f"/archive/{a['id']}/angaben",
                    {"aenderung": aenderung, "erwartet_sha256": a["sha256"]}, status=400)
    assert e["kennung"] == "anfrage_ungueltig" and not aendern


def test_angaben_grenzen_des_disktools(klient, aufbau):
    a = klient.rufe("GET", f"/archive/{nach_name(klient)['id']}")
    vorher = (aufbau.ablage / "eins.zip").read_bytes()
    e = klient.rufe("PATCH", f"/archive/{a['id']}/angaben",
                    {"aenderung": {"titel": "x" * 300}, "erwartet_sha256": a["sha256"]},
                    status=400)
    assert e["kennung"] == "angaben_ungueltig"
    assert (aufbau.ablage / "eins.zip").read_bytes() == vorher


def test_angaben_koerper_und_zustand(klient, dienst, aendern):
    i = nach_name(klient)["id"]
    ok = {"aenderung": {"titel": "x"}, "erwartet_sha256": "0" * 64}
    assert klient.rufe("PATCH", f"/archive/{i}/angaben", {"aenderung": {"titel": "x"}}, status=400)
    assert klient.rufe("PATCH", f"/archive/{i}/angaben", dict(ok, mehr=1), status=400)
    assert klient.rufe("PATCH", "/archive/999/angaben", ok, status=404)
    with dienst.db.schreiben() as con:
        con.execute("UPDATE archiv SET zustand='fehler' WHERE id=?", (i,))
    assert klient.rufe("PATCH", f"/archive/{i}/angaben", ok, status=400)
    assert not aendern


def test_sammelaenderung(klient, aendern):
    eins, zwei = nach_name(klient), nach_name(klient, "zwei")
    d = klient.rufe("POST", "/archive/angaben",
                    {"archive": [eins["id"], 999, zwei["id"]],
                     "aenderung": {"betriebssystem": "CP/A", "schlagworte_dazu": ["neu"]}})
    assert [(e["id"], e["ok"]) for e in d["ergebnisse"]] == \
        [(eins["id"], True), (999, False), (zwei["id"], True)]
    assert d["ergebnisse"][1]["kennung"] == "nicht_gefunden"
    assert d["ergebnisse"][2]["archiv"]["schlagworte"] == ["neu"]
    d = klient.rufe("POST", "/archive/angaben",
                    {"archive": [eins["id"]], "aenderung": {"schlagworte_dazu": ["alt", "neu"]}})
    assert d["ergebnisse"][0]["archiv"]["schlagworte"] == ["alt", "neu"]
    for falsch in ({"archive": [], "aenderung": {"ort": "a"}},
                   {"archive": ["1"], "aenderung": {"ort": "a"}},
                   {"archive": [1], "aenderung": {}}):
        assert klient.rufe("POST", "/archive/angaben", falsch, status=400)


def test_kopien_bekommen_eine_eigene_kennung(aufbau, aendern):
    (aufbau.ablage / "kopie.zip").write_bytes((aufbau.ablage / "eins.zip").read_bytes())
    alt(aufbau.ablage / "kopie.zip")
    d = starte(aufbau)
    try:
        k = Klient(d, aufbau.tmp)
        a = k.rufe("GET", f"/archive/{nach_name(k, 'kopie')['id']}")
        neu = k.rufe("PATCH", f"/archive/{a['id']}/angaben",
                     {"aenderung": {"titel": "Kopie"}, "erwartet_sha256": a["sha256"]})
        assert neu["kennung"] != a["kennung"] and not neu["kennung_abgeleitet"]
        assert re.fullmatch(r"[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}", aendern[0][2])
    finally:
        d.stop()


# ─── Auftraege ──────────────────────────────────────────────────────────────

SCHREIBER = """
import json, sys
sys.path[:0] = {pfade!r}
from diskkatalog_hilfe import baue_archiv
baue_archiv(sys.argv[1], label="Neu", abbild=b"NEU")
print(json.dumps({{"art": "meldung", "text": "liegt in " + sys.argv[1]}}))
print(json.dumps({{"art": "fertig", "archiv": sys.argv[1], "sha256": "ab" * 32}}))
"""


def test_eingang(klient, aufbau):
    assert klient.rufe("GET", "/eingang") == []
    assert klient.rufe("POST", "/eingang?name=a.hfe", roh=b"abc") == {"name": "a.hfe", "groesse": 3}
    (aufbau.eingang / "liesmich.txt").write_text("x")
    (aufbau.eingang / ".versteckt.hfe").write_text("x")
    liste = klient.rufe("GET", "/eingang")
    assert [(e["name"], e["groesse"]) for e in liste] == [("a.hfe", 3)]
    assert klient.rufe("POST", "/eingang?name=a.hfe", roh=b"neu", status=409)["kennung"] == "vorhanden"
    assert (aufbau.eingang / "a.hfe").read_bytes() == b"abc"
    for name in ("", "..", "x.exe", "../x.hfe", "a%5Cb.hfe", ".x.hfe", "x" * 300 + ".hfe"):
        assert klient.rufe("POST", "/eingang?name=" + name, roh=b"abc", status=400), name
    assert klient.rufe("POST", "/eingang?name=b.hfe", roh=b"", status=400)
    assert klient.rufe("POST", "/eingang?name=b.hfe", roh=b"{}", typ="application/json", status=400)
    assert sorted(p.name for p in aufbau.eingang.iterdir()) == \
        [".versteckt.hfe", "a.hfe", "liesmich.txt"]
    assert not (aufbau.tmp / "x.hfe").exists()


def test_abbild_archivieren_bis_in_den_index(klient, dienst, aufbau):
    (aufbau.eingang / "n.hfe").write_bytes(b"x")
    code = SCHREIBER.format(pfade=[str(WURZEL / "tests" / "python"), str(WURZEL)])
    dienst.auftraege.argv_abbild = lambda a, ziel, b: [sys.executable, "-c", code, str(ziel)]
    q = dienst.ereignisse.abonnieren()
    a = klient.rufe("POST", "/auftraege",
                    {"art": "abbild_archivieren", "angaben": {"dateien": ["n.hfe"]}})
    ende = warte_auftrag(q, ("fertig", "fehler"))
    assert ende["zustand"] == "fertig", ende
    assert str(aufbau.ablage) not in json.dumps(ende)          # auch der Ereignisstrom
    d = klient.rufe("GET", f"/auftraege/{a['id']}")
    assert "liegt in n.zip" in d["protokoll"]
    assert klient.rufe("GET", "/archive")["gesamt"] == 3
    assert [x["id"] for x in klient.rufe("GET", "/auftraege?offen=0")] == [a["id"]]
    assert klient.rufe("GET", "/auftraege?offen=1") == []
    assert klient.rufe("POST", f"/auftraege/{a['id']}/abbrechen", status=409)["kennung"] == \
        "auftrag_beendet"


def test_rueckfrage_und_abbrechen(klient, dienst):
    q = dienst.ereignisse.abonnieren()
    a = klient.rufe("POST", "/auftraege", {"art": "diskette_archivieren",
                                            "angaben": {"beschriftung": "CP/M 2.2"}})
    frage = warte_auftrag(q, ("rueckfrage",))["frage"]
    assert frage["beschriftung"] == "CP/M 2.2"
    assert klient.rufe("POST", f"/auftraege/{a['id']}/antwort", {"x": 1},
                       status=400)["kennung"] == "antwort_ungueltig"
    klient.rufe("POST", f"/auftraege/{a['id']}/antwort", {"ende": True})
    warte_auftrag(q, ("fertig",))
    assert klient.rufe("POST", f"/auftraege/{a['id']}/antwort", {"ende": True},
                       status=409)["kennung"] == "keine_frage"
    b = klient.rufe("POST", "/auftraege", {"art": "diskette_archivieren", "angaben": {}})
    warte_auftrag(q, ("rueckfrage",))
    klient.rufe("POST", f"/auftraege/{b['id']}/abbrechen")
    warte_auftrag(q, ("abgebrochen",))


def test_auftraege_fehlerfaelle(klient):
    for falsch in ({}, {"art": "x", "angaben": {}}, {"art": "neu_auslesen", "angaben": []},
                   {"art": "neu_auslesen", "angaben": {"archive": [999]}},
                   {"art": "neu_auslesen", "mehr": 1}):
        assert klient.rufe("POST", "/auftraege", falsch, status=400)
    assert klient.rufe("GET", "/auftraege?offen=2", status=400)
    assert klient.rufe("GET", "/auftraege/999", status=404)
    assert klient.rufe("POST", "/auftraege/999/abbrechen", status=404)
    assert klient.rufe("POST", "/auftraege/999/antwort", {"ende": True}, status=404)


def test_neu_auslesen_und_angaben_schliessen_sich_aus(klient, dienst, aendern, monkeypatch):
    monkeypatch.setattr(dienst, "auftraege_starten", lambda: None)
    dienst.auftraege.stop()                                     # Auftraege bleiben "wartet"
    a = klient.rufe("GET", f"/archive/{nach_name(klient)['id']}")
    auftrag = klient.rufe("POST", f"/archive/{a['id']}/neu-auslesen", {"probelauf": False})
    assert auftrag["angaben"] == {"archive": [a["id"]], "probelauf": False}
    aenderung = {"aenderung": {"titel": "x"}, "erwartet_sha256": a["sha256"]}
    assert klient.rufe("PATCH", f"/archive/{a['id']}/angaben", aenderung,
                       status=409)["kennung"] == "beschaeftigt"
    klient.rufe("POST", f"/auftraege/{auftrag['id']}/abbrechen")
    klient.rufe("POST", f"/archive/{a['id']}/neu-auslesen", {"probelauf": True})
    klient.rufe("PATCH", f"/archive/{a['id']}/angaben", aenderung)
    assert klient.rufe("POST", "/archive/999/neu-auslesen", status=404)
    assert klient.rufe("POST", f"/archive/{a['id']}/neu-auslesen", {"probelauf": 1}, status=400)


# ─── Index, Export, Oeffnen ─────────────────────────────────────────────────

def test_abgleich_anstossen(klient, dienst, aufbau):
    archiv(aufbau.ablage, "drei.zip", abbild=b"DREI")
    q = dienst.ereignisse.abonnieren()
    assert klient.rufe("POST", "/index/abgleich") == {"angestossen": True}
    while True:
        name, daten = q.get(timeout=20)
        if name == "abgleich" and daten["neu"]:
            break
    assert klient.rufe("POST", "/index/abgleich", {"loeschen_bestaetigt": "ja"}, status=400)


def test_export(klient, aufbau):
    v = klient.rufe("GET", "/export/vorschau?abbilder=1")
    assert v["disketten"] == 2 and v["abbilder"] == 2
    assert klient.rufe("GET", "/export/vorschau")["abbilder"] == 0
    erst = klient.rufe("POST", "/export", {"abbilder": True})
    zweit = klient.rufe("POST", "/export")
    assert erst["datei"].startswith("diskkatalog_Test_Sammler_") and erst["datei"] != zweit["datei"]
    roh = klient.rufe("GET", "/export/" + erst["datei"])
    with zipfile.ZipFile(io.BytesIO(roh)) as z:
        assert "manifest.json" in z.namelist()
    assert klient.kopf("/export/" + erst["datei"])["Content-Disposition"].startswith("attachment")
    for name in ("fehlt.zip", "diskkatalog_fehlt.zip", "..%2Fx.zip", "%2E%2E"):
        assert klient.rufe("GET", "/export/" + name, status=404), name
    assert klient.rufe("POST", "/export", {"abbilder": "ja"}, status=400)


def test_oeffnen_gibt_eine_kopie(klient, aufbau, monkeypatch):
    rufe = []
    monkeypatch.setattr(programme, "programm_starten", lambda k, a=(): rufe.append((k, a)))
    a = nach_name(klient)
    assert klient.rufe("POST", f"/archive/{a['id']}/oeffnen")["geoeffnet"]
    kennung, (pfad,) = rufe[0]
    assert kennung == programme.DISKTOOL and Path(pfad).read_bytes() == b"ABBILD-EINS"
    assert (aufbau.tmp / "daten") in Path(pfad).parents
    assert klient.rufe("POST", f"/archive/{a['id']}/oeffnen", {"nr": 9}, status=404)
    assert klient.rufe("POST", f"/archive/{a['id']}/oeffnen", {"nr": "1"}, status=400)
    assert klient.rufe("POST", "/archive/999/oeffnen", status=404)

    def scheitert(k, a=()):
        raise RuntimeError(f"nicht zu finden:\n{aufbau.tmp}/daten/x/main.py")

    monkeypatch.setattr(programme, "programm_starten", scheitert)
    e = klient.rufe("POST", f"/archive/{a['id']}/oeffnen", status=500)
    assert e["kennung"] == "start"


# ─── Ausgelieferte Oberflaeche und echter Weg ───────────────────────────────

def test_ausgelieferte_webdateien(klient):
    """Ohne Browser: alles, was index.html und die Module nachladen, liefert der Dienst."""
    offen, gesehen = ["/index.html"], set()
    while offen:
        pfad = offen.pop()
        if pfad in gesehen:
            continue
        gesehen.add(pfad)
        status, felder, inhalt = klient._roh("GET", pfad, {}, None)
        assert status == 200, pfad
        assert "script-src 'self'" in felder["Content-Security-Policy"]
        text = inhalt.decode("utf-8")
        if pfad.endswith(".html"):
            verweise = re.findall(r'(?:src|href)="([^"#]+)"', text)
        elif pfad.endswith(".js"):
            assert felder["Content-Type"].startswith("text/javascript")
            verweise = re.findall(r"from\s+'([^']+)'", text)
        else:
            verweise = []
        offen += [urljoin(pfad, v) for v in verweise]
    assert {"/js/main.js", "/js/api.js", "/css/stil.css", "/js/seiten/diskette.js"} <= gesehen
    assert klient._roh("GET", "/", {}, None)[0] == 200


@requires_disk
def test_echter_weg_vom_abbild_bis_zum_neu_auslesen(klient, dienst, aufbau, fixture_disks):
    """Nur echte Module: Unterprozesse des DiskTools, Archivleser, Index, Suche."""
    abbild = (fixture_disks / "cpa_cpa780_k5601_noclock.hfe").read_bytes()
    klient.rufe("POST", "/eingang?name=cpa.hfe", roh=abbild)
    q = dienst.ereignisse.abonnieren()
    klient.rufe("POST", "/auftraege", {"art": "abbild_archivieren", "angaben": {
        "dateien": ["cpa.hfe"], "beschriftung": "Echtes CPA",
        "angaben": {"rechner": ["a5120"]}}})
    ende = warte_auftrag(q, ("fertig", "fehler"))
    assert ende["zustand"] == "fertig", ende
    treffer = klient.rufe("GET", "/suche?q=Echtes&rechner=a5120")["treffer"]
    assert len(treffer) == 1
    a = klient.rufe("GET", f"/archive/{treffer[0]['archiv']['id']}")
    assert a["dateizahl"] and a["hat_disk"]
    abbild_im_archiv = a["abbilder"][0]["sha256"]                # beim Archivieren neu gesichert
    assert "Echtes" in klient.rufe("GET", f"/archive/{a['id']}/verzeichnis").decode("utf-8")
    for probelauf in (True, False):
        klient.rufe("POST", f"/archive/{a['id']}/neu-auslesen", {"probelauf": probelauf})
        ende = warte_auftrag(q, ("fertig", "fehler", "rueckfrage"))
        assert ende["zustand"] == "fertig", ende
        assert not ende["ergebnis"]["vergleiche"][0]["vergleich"]["verlust"]
    neu = klient.rufe("GET", f"/archive/{a['id']}")
    assert neu["abbilder"][0]["sha256"] == abbild_im_archiv and neu["rechner"] == ["a5120"]


# ─── Start, Ende, Instanz, Konfiguration ────────────────────────────────────

def test_ohne_archivordner(aufbau):
    aufbau.konfig.archiv_ordner = aufbau.konfig.eingang_ordner = ""
    d = starte(aufbau)
    try:
        k = Klient(d, aufbau.tmp)
        s = k.rufe("GET", "/status")
        assert s["archiv_ordner"] == "" and s["abgleich"]["letzter"]["ordner_fehlt"]
        assert k.rufe("GET", "/archive")["gesamt"] == 0 and k.rufe("GET", "/eingang") == []
        assert k.rufe("POST", "/index/abgleich", status=400)["kennung"] == "kein_archivordner"
        assert k.rufe("POST", "/auftraege", {"art": "diskette_archivieren", "angaben": {}},
                      status=400)["kennung"] == "kein_archivordner"
        assert k.rufe("POST", "/eingang?name=a.hfe", roh=b"x", status=400)
        assert k.rufe("POST", "/export")["disketten"] == 0
    finally:
        d.stop()


def test_instanzdatei_und_zweite_instanz(dienst, aufbau):
    datei = Path(aufbau.konfig.datenbank + ".instanz")
    daten = json.loads(datei.read_text(encoding="utf-8"))
    assert daten["port"] == dienst.http.port and daten["pid"] == os.getpid()
    if os.name != "nt":
        assert datei.stat().st_mode & 0o777 == 0o600
    adresse = D.laufende_instanz(aufbau.konfig)
    assert adresse.startswith(dienst.adresse + "?schluessel=")
    with pytest.raises(SammlungFehler) as e:
        D.Dienst(aufbau.konfig).start()
    assert e.value.kennung == "laeuft_schon"
    assert D.laufende_instanz(aufbau.konfig)                   # der erste lebt weiter
    dienst.stop()
    dienst.stop()
    assert not datei.exists() and D.laufende_instanz(aufbau.konfig) is None


@pytest.mark.parametrize("inhalt", [
    "kein json", "{}", '{"port": "x", "zugang": "a"}', '{"port": 99999999, "zugang": "a"}',
    '{"port": 1, "zugang": "a", "pid": 1}'])
def test_verwaiste_instanzdatei(aufbau, inhalt):
    Path(aufbau.konfig.datenbank).parent.mkdir()
    Path(aufbau.konfig.datenbank + ".instanz").write_text(inhalt, encoding="utf-8")
    assert D.laufende_instanz(aufbau.konfig) is None
    d = starte(aufbau)
    try:
        assert D.laufende_instanz(aufbau.konfig)
    finally:
        d.stop()


def test_fremder_zugang_zaehlt_nicht(dienst, aufbau):
    datei = Path(aufbau.konfig.datenbank + ".instanz")
    datei.write_text(json.dumps({"port": dienst.http.port, "zugang": "falsch"}), encoding="utf-8")
    assert D.laufende_instanz(aufbau.konfig) is None


def test_gleichzeitiger_start_ergibt_einen_dienst(aufbau):
    dienste = [D.Dienst(aufbau.konfig) for _ in range(4)]
    tor, fehler, gut = threading.Barrier(4), [], []

    def los(d):
        tor.wait()
        try:
            d.start()
            gut.append(d)
        except SammlungFehler as e:
            fehler.append(e.kennung)

    faeden = [threading.Thread(target=los, args=(d,)) for d in dienste]
    for f in faeden:
        f.start()
    for f in faeden:
        f.join(20)
    try:
        assert len(gut) == 1 and fehler == ["laeuft_schon"] * 3
    finally:
        for d in gut:
            d.stop()


def test_belegter_port(aufbau):
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        s.listen()
        aufbau.konfig.port = s.getsockname()[1]
        d = starte(aufbau)
        try:
            assert d.http.port != aufbau.konfig.port
            assert Klient(d, aufbau.tmp).rufe("GET", "/status")
        finally:
            d.stop()


def test_halb_gescheiterter_start_raeumt_auf(aufbau, monkeypatch):
    def kaputt(self):
        raise RuntimeError("kaputt")

    vorher = threading.active_count()
    with monkeypatch.context() as m:
        m.setattr(HttpDienst, "start", kaputt)
        d = D.Dienst(aufbau.konfig)
        with pytest.raises(RuntimeError):
            d.start()
    assert d.db is None and d.http is None and threading.active_count() <= vorher
    d.start()
    d.stop()


def test_ordnerwechsel_im_betrieb_und_beim_start(dienst, aufbau):
    neu = aufbau.tmp / "neu"
    archiv(neu, "eins.zip", label="Anderes", abbild=b"ANDERS")
    aufbau.konfig.archiv_ordner = str(neu)
    dienst.konfig_uebernehmen(aufbau.konfig)
    dienst.abgleich.lauf()
    k = Klient(dienst, aufbau.tmp)
    assert [t["anzeige"] for t in k.rufe("GET", "/archive")["treffer"]] == ["Anderes"]
    assert k.rufe("GET", "/suche?q=zauberstab")["gesamt"] == 0
    dienst.stop()
    aufbau.konfig.archiv_ordner = str(aufbau.ablage)           # im Stillstand zurueck
    dienst.konfig_uebernehmen(aufbau.konfig)                  # nimmt eine Kopie
    dienst.start()
    dienst.abgleich.lauf()
    assert Klient(dienst, aufbau.tmp).rufe("GET", "/archive")["gesamt"] == 2
    aufbau.konfig.archiv_ordner = ""
    dienst.konfig_uebernehmen(aufbau.konfig)
    assert dienst.abgleich is None and dienst.status()["archiv_ordner"] == ""


def test_portwechsel_nicht_bei_offenen_auftraegen(dienst, aufbau):
    q = dienst.ereignisse.abonnieren()
    a = dienst.auftraege.anlegen("diskette_archivieren", {})
    warte_auftrag(q, ("rueckfrage",))
    port = dienst.http.port
    aufbau.konfig.port = port + 1
    with pytest.raises(SammlungFehler) as e:
        dienst.konfig_uebernehmen(aufbau.konfig)
    assert e.value.kennung == "auftraege_laufen"
    assert dienst.http.port == port                            # laeuft unveraendert weiter
    assert dienst.auftraege.auftrag(a["id"])["zustand"] == "rueckfrage"


def test_ordnerwechsel_nicht_bei_offenen_auftraegen(dienst, aufbau):
    q = dienst.ereignisse.abonnieren()
    a = dienst.auftraege.anlegen("diskette_archivieren", {})
    warte_auftrag(q, ("rueckfrage",))
    aufbau.konfig.archiv_ordner = str(aufbau.tmp)
    with pytest.raises(SammlungFehler) as e:
        dienst.konfig_uebernehmen(aufbau.konfig)
    assert e.value.kennung == "auftraege_laufen"
    assert dienst.status()["archiv_ordner"] == str(aufbau.ablage)
    dienst.auftraege.abbrechen(a["id"])


def test_volltext_wird_nachgezogen(aufbau):
    aufbau.konfig.volltext = False
    d = starte(aufbau)
    try:
        k = Klient(d, aufbau.tmp)
        nummern = [t["id"] for t in k.rufe("GET", "/archive")["treffer"]]
        assert k.rufe("GET", "/suche?q=zauberstab")["gesamt"] == 0
        aufbau.konfig.volltext = True
        d.konfig_uebernehmen(aufbau.konfig)
        d._nachzieher.join(20)
        assert k.rufe("GET", "/suche?q=zauberstab")["gesamt"] == 2
        assert [t["id"] for t in k.rufe("GET", "/archive")["treffer"]] == nummern
    finally:
        d.stop()


def test_portwechsel_startet_neu(dienst, aufbau):
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        frei = s.getsockname()[1]
    aufbau.konfig.port = frei
    dienst.konfig_uebernehmen(aufbau.konfig)
    assert dienst.http.port == frei and D.laufende_instanz(aufbau.konfig)


# ─── Kommandozeile ──────────────────────────────────────────────────────────

@pytest.fixture
def konfigdatei(aufbau):
    datei = aufbau.tmp / "k.yaml"
    k = aufbau.konfig
    datei.write_text(yaml.safe_dump({"archiv_ordner": k.archiv_ordner, "datenbank": k.datenbank,
                                     "sammler_id": "x"}), encoding="utf-8")
    return str(datei)


def test_index_und_suche(konfigdatei, aufbau, capsys):
    assert haupt.main(["--konfig", konfigdatei, "index"]) == 0
    assert "neu 2" in capsys.readouterr().out
    assert haupt.main(["suche", "zauberstab", "--konfig", konfigdatei]) == 0
    aus = capsys.readouterr().out
    assert "BRIEF.TXT" in aus and "2 Treffer" in aus
    assert haupt.main(["suche", "pip", "--json", "--konfig", konfigdatei]) == 0
    assert json.loads(capsys.readouterr().out)["gesamt"] == 1
    andere = aufbau.tmp / "andere"
    archiv(andere, "a.zip")
    assert haupt.main(["index", str(andere), "--konfig", konfigdatei]) == 0
    assert "neu aufgebaut" in capsys.readouterr().out
    assert haupt.main(["index", str(aufbau.tmp / "fehlt"), "--konfig", konfigdatei]) == 1


def test_index_neben_laufendem_dienst(konfigdatei, dienst, capsys):
    assert haupt.main(["index", "--konfig", konfigdatei]) == 1
    assert "laeuft schon" in capsys.readouterr().err


def test_dienst_als_befehl(konfigdatei, aufbau, capsys):
    ende = threading.Event()
    ende.set()
    assert haupt.main(["dienst", "--konfig", konfigdatei, "--port", "0"], ende=ende) == 0
    assert "?schluessel=" in capsys.readouterr().out
    assert not Path(aufbau.konfig.datenbank + ".instanz").exists()
    assert haupt.main(["dienst", "--konfig", konfigdatei, "--port", "70000"], ende=ende) == 2


def test_zweiter_dienst_oeffnet_den_ersten(konfigdatei, dienst, monkeypatch, capsys):
    offen = []
    monkeypatch.setattr(haupt, "_browser", offen.append)
    assert haupt.main(["dienst", "--browser", "--konfig", konfigdatei]) == 0
    assert offen[0].startswith(dienst.adresse) and "laeuft schon" in capsys.readouterr().out


def test_fenster_fehlt(monkeypatch, capsys):
    monkeypatch.setattr(haupt, "FENSTER_MODUL", "app.diskkatalog.ui.gibt_es_nicht")
    assert haupt.main([]) == 1
    assert "dienst --browser" in capsys.readouterr().err


def test_unterbefehle_ohne_qt(konfigdatei, aufbau):
    code = ("import sys\nfrom app.diskkatalog import main\n"
            f"main.main(['index', '--konfig', {konfigdatei!r}])\n"
            f"main.main(['suche', 'pip', '--konfig', {konfigdatei!r}])\n"
            "import threading\ne = threading.Event(); e.set()\n"
            f"main.main(['dienst', '--konfig', {konfigdatei!r}], ende=e)\n"
            "assert 'PySide6' not in sys.modules\n")
    r = subprocess.run([sys.executable, "-c", code], cwd=WURZEL, capture_output=True, timeout=60)
    assert r.returncode == 0, r.stderr.decode("utf-8", "replace")


@pytest.mark.skipif(os.name == "nt", reason="SIGTERM beendet unter Windows hart")
def test_skript_aus_fremdem_verzeichnis_bis_sigterm(konfigdatei, aufbau):
    p = subprocess.Popen([sys.executable, str(MAIN), "dienst", "--konfig", konfigdatei],
                         cwd=aufbau.tmp, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        zeile = p.stdout.readline()
        assert zeile.startswith("http://127.0.0.1:"), p.stderr.read() if not zeile else zeile
        assert D.laufende_instanz(aufbau.konfig)
        p.send_signal(signal.SIGTERM)
        assert p.wait(20) == 0
    finally:
        if p.poll() is None:
            p.kill()
        p.communicate()
    assert not Path(aufbau.konfig.datenbank + ".instanz").exists()
