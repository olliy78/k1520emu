"""HTTP-Dienst und Konfiguration von DiskKatalog (Entwurf 54a, Paket A5)."""

from __future__ import annotations

import http.client
import json
import logging
import os
import socket
import subprocess
import sys
import threading
import time
import uuid
from pathlib import Path
from urllib.parse import urlsplit

import pytest
import yaml

from app import paths
from app.diskkatalog import konfig as K
from app.diskkatalog.ereignisse import Ereignisse
from app.diskkatalog.http.router import Antwort, HttpFehler, Router
from app.diskkatalog.http.server import HttpDienst
from app.diskkatalog.modelle import SammlungFehler

WURZEL = Path(__file__).resolve().parents[2]
JSON = "application/json"


# --- Konfiguration ----------------------------------------------------------

def test_erstes_laden_erzeugt_sammler_id_und_speichert(tmp_path):
    datei = tmp_path / "u" / "k.yaml"
    k = K.laden(datei)
    assert uuid.UUID(k.sammler_id).version == 4
    assert K.laden(datei).sammler_id == k.sammler_id
    assert k.laufwerk == {"drive": "a", "cyls": 80, "heads": 2}
    assert (k.unterordner, k.intervall, k.volltext, k.port) == (True, 10.0, True, 0)


def test_umgebung_biegt_den_pfad_um(tmp_path, monkeypatch):
    monkeypatch.setenv(K.UMGEBUNG, str(tmp_path / "x.yaml"))
    K.laden()
    assert (tmp_path / "x.yaml").is_file()
    monkeypatch.delenv(K.UMGEBUNG)
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "cfg"))
    assert K.konfig_pfad() == paths.config_dir() / "diskkatalog.yaml"


def test_unbekanntes_bleibt_erhalten(tmp_path):
    datei = tmp_path / "k.yaml"
    datei.write_text("neu_spaeter: {a: 1}\nsammler_id: s\nlaufwerk: {drive: b, extra: 7}\n",
                     encoding="utf-8")
    k = K.laden(datei)
    k.sammler_name = "Jemand"
    K.schreiben(k, datei)
    d = yaml.safe_load(datei.read_text(encoding="utf-8"))
    assert d["neu_spaeter"] == {"a": 1}
    assert d["laufwerk"] == {"drive": "b", "extra": 7, "cyls": 80, "heads": 2}
    assert d["sammler_name"] == "Jemand"
    assert "unbekannt" not in d and "gesperrt" not in d
    assert list(tmp_path.iterdir()) == [datei]


def test_falsche_typen_werden_zur_vorgabe(tmp_path):
    datei = tmp_path / "k.yaml"
    datei.write_text(
        "archiv_ordner: 5\nunterordner: 'ja'\nintervall: -1\nport: true\nvolltext: 0\n"
        "sammler_id: [1]\nfenster: []\nlaufwerk: {drive: 3, cyls: x, heads: 9}\n",
        encoding="utf-8")
    k = K.laden(datei)
    assert (k.archiv_ordner, k.unterordner, k.intervall, k.port, k.volltext) == \
        ("", True, 10.0, 0, True)
    assert k.fenster == {} and k.laufwerk == K.LAUFWERK_VORGABE
    assert uuid.UUID(k.sammler_id)


@pytest.mark.parametrize("zahl,erwartet", [("3", 3.0), (".nan", 10.0), (".inf", 10.0)])
def test_intervall(tmp_path, zahl, erwartet):
    datei = tmp_path / "k.yaml"
    datei.write_text(f"intervall: {zahl}\n", encoding="utf-8")
    assert K.laden(datei).intervall == erwartet


@pytest.mark.parametrize("inhalt", [b"a: [1\n", b"- 1\n- 2\n", b"\xff\xfe\x00"])
def test_defekte_datei_wird_beiseitegelegt(tmp_path, inhalt):
    datei = tmp_path / "k.yaml"
    datei.write_bytes(inhalt)
    k = K.laden(datei)
    assert (tmp_path / "k.yaml.defekt").read_bytes() == inhalt
    assert yaml.safe_load(datei.read_text(encoding="utf-8"))["sammler_id"] == k.sammler_id
    datei.write_bytes(inhalt)
    K.laden(datei)
    assert (tmp_path / "k.yaml.defekt2").read_bytes() == inhalt


def test_unlesbare_datei_wird_nie_ueberschrieben(tmp_path):
    datei = tmp_path / "k.yaml"
    datei.mkdir()
    k = K.laden(datei)
    assert k.gesperrt and k.sammler_id
    K.schreiben(k, datei)
    assert datei.is_dir()


def test_schreiben_ist_unteilbar(tmp_path, monkeypatch):
    datei = tmp_path / "k.yaml"
    k = K.laden(datei)
    vorher = datei.read_bytes()

    def kaputt(*a, **kw):
        raise OSError("voll")
    monkeypatch.setattr(os, "replace", kaputt)
    with pytest.raises(OSError):
        K.schreiben(k, datei)
    assert datei.read_bytes() == vorher and list(tmp_path.iterdir()) == [datei]


def test_datenbank_pfad(tmp_path, monkeypatch):
    monkeypatch.setenv("K1520_DATA", str(tmp_path))
    assert K.datenbank_pfad(K.Konfig()) == tmp_path / "diskkatalog" / "diskkatalog.sqlite"
    assert K.datenbank_pfad(K.Konfig(datenbank=str(tmp_path / "d"))) == tmp_path / "d"


# --- Dienst -----------------------------------------------------------------

class _Db:
    def __init__(self):
        self.beendet = 0

    def faden_beenden(self):
        self.beendet += 1


def _router(tmp_path):
    r = Router()

    @r.route("GET", "/api/v1/dinge/{id:int}", kurz="eins")
    def eins(a):
        return Antwort.json({"id": a.werte["id"], "l": a.ql("x"), "q": a.q("q", "-"),
                             "n": a.qn("n", 5, 1, 10)})

    @r.route("GET", "/api/v1/namen/{name}")
    def name(a):
        return Antwort.json({"name": a.werte["name"]})

    @r.route("POST", "/api/v1/echo")
    def echo(a):
        return Antwort.json(a.json(), 201)

    @r.route("POST", "/api/v1/roh")
    def roh(a):
        return Antwort.json({"n": len(a.strom.read())})

    @r.route("DELETE", "/api/v1/dinge/{id:int}")
    def weg(a):
        return Antwort.leer()

    @r.route("GET", "/api/v1/fehler/{art}")
    def fehler(a):
        art = a.werte["art"]
        if art == "http":
            raise HttpFehler(409, "veraltet", "alt")
        if art == "boese":
            raise RuntimeError("geheim /home/x")
        if art == "platte":
            raise OSError("geheim")
        if art == "nichts":
            return None
        raise SammlungFehler(art, "Text")

    @r.route("GET", "/api/v1/laden")
    def laden(a):
        return Antwort.bytes_(b"abc", "application/octet-stream", name=a.q("name"),
                              anhang=a.q("inline") != "1")

    @r.route("GET", "/api/v1/datei")
    def datei(a):
        return Antwort.datei(tmp_path / a.q("p"), "application/zip", "ä.zip")

    return r


@pytest.fixture
def web(tmp_path):
    w = tmp_path / "web"
    (w / "js").mkdir(parents=True)
    (w / "index.html").write_text("<p>Start</p>", encoding="utf-8")
    (w / "js" / "a.js").write_text("1;", encoding="utf-8")
    (w / ".versteckt").write_text("x", encoding="utf-8")
    (tmp_path / "geheim.txt").write_text("GEHEIM", encoding="utf-8")
    return w


@pytest.fixture
def dienst(tmp_path, web):
    d = HttpDienst(_router(tmp_path), web=web, ereignisse=Ereignisse(), db=_Db())
    d.start()
    yield d
    d.stop()


def frage(d, methode, pfad, koerper=None, *, cookie=True, kopf=None, verbindung=None):
    c = verbindung or http.client.HTTPConnection("127.0.0.1", d.port, timeout=10)
    k = dict(kopf or {})
    if cookie:
        k.setdefault("Cookie", f"{d.cookie_name}={d.sitzung}")
    c.request(methode, pfad, body=koerper, headers=k)
    a = c.getresponse()
    daten = a.read()
    if verbindung is None:
        c.close()
    return a, daten


def kennung(daten):
    return json.loads(daten)["fehler"]["kennung"]


def roh(d, bytes_):
    """Rohe Anfrage; liefert alles bis zum Ende der Verbindung."""
    with socket.create_connection(("127.0.0.1", d.port), timeout=10) as s:
        s.sendall(bytes_)
        stuecke = []
        while True:
            x = s.recv(65536)
            if not x:
                return b"".join(stuecke)
            stuecke.append(x)


def test_keep_alive_werte_und_sicherheitskopf(dienst):
    c = http.client.HTTPConnection("127.0.0.1", dienst.port, timeout=10)
    a, daten = frage(dienst, "GET", "/api/v1/dinge/7?x=a,b&x=c&q=%C3%A4&n=99", verbindung=c)
    assert a.status == 200 and a.version == 11
    assert json.loads(daten) == {"id": "7", "l": ["a", "b", "c"], "q": "ä", "n": 10}
    assert int(a.headers["Content-Length"]) == len(daten)
    sock = c.sock
    a, daten = frage(dienst, "HEAD", "/api/v1/dinge/7", verbindung=c)
    assert a.status == 200 and daten == b"" and int(a.headers["Content-Length"]) > 0
    a, daten = frage(dienst, "GET", "/api/v1/dinge/8", verbindung=c)
    assert json.loads(daten)["q"] == "-" and json.loads(daten)["n"] == 5
    assert c.sock is sock
    assert "default-src 'none'" in a.headers["Content-Security-Policy"]
    assert "frame-ancestors 'none'" in a.headers["Content-Security-Policy"]
    assert a.headers["X-Content-Type-Options"] == "nosniff"
    assert a.headers["Referrer-Policy"] == "no-referrer"
    assert a.headers["Cache-Control"] == "no-store"
    assert "Access-Control-Allow-Origin" not in a.headers
    assert a.headers["Server"] == "DiskKatalog"
    c.close()
    assert dienst.db.beendet >= 3


def test_qn_keine_zahl(dienst):
    a, daten = frage(dienst, "GET", "/api/v1/dinge/7?n=x")
    assert a.status == 400 and kennung(daten) == "anfrage_ungueltig"


def test_nur_schleife(dienst):
    assert dienst._server.server_address[0] == "127.0.0.1"


@pytest.mark.parametrize("host", ["boese.example", "127.0.0.1", "127.0.0.1:1", "localhost", ""])
def test_fremder_host(dienst, host):
    for pfad in ("/api/v1/dinge/1", "/"):
        a, daten = frage(dienst, "GET", pfad, kopf={"Host": host})
        assert a.status == 403 and kennung(daten) == "herkunft"


def test_localhost_und_fehlender_oder_doppelter_host(dienst):
    a, _ = frage(dienst, "GET", "/", kopf={"Host": f"LocalHost:{dienst.port}"})
    assert a.status == 200
    assert roh(dienst, b"GET / HTTP/1.1\r\nConnection: close\r\n\r\n").startswith(b"HTTP/1.1 403")
    h = f"Host: 127.0.0.1:{dienst.port}\r\n".encode()
    assert roh(dienst, b"GET / HTTP/1.1\r\n" + h + b"Host: x\r\nConnection: close\r\n\r\n"
               ).startswith(b"HTTP/1.1 403")


@pytest.mark.parametrize("kopf", [{"Origin": "http://boese.example"}, {"Origin": "null"},
                                  {"Origin": "http://127.0.0.1:1"},
                                  {"Sec-Fetch-Site": "cross-site"}])
def test_fremde_herkunft_schreibend(dienst, kopf):
    a, daten = frage(dienst, "POST", "/api/v1/echo", b"{}",
                     kopf={"Content-Type": JSON, **kopf})
    assert a.status == 403 and kennung(daten) == "herkunft"
    a, _ = frage(dienst, "DELETE", "/api/v1/dinge/1", kopf={"Content-Type": JSON, **kopf})
    assert a.status == 403


def test_eigene_herkunft_schreibend(dienst):
    for ursprung in (f"http://127.0.0.1:{dienst.port}", f"http://localhost:{dienst.port}"):
        a, daten = frage(dienst, "POST", "/api/v1/echo", '{"a":"ü"}'.encode(),
                         kopf={"Content-Type": JSON + "; charset=utf-8", "Origin": ursprung,
                               "Sec-Fetch-Site": "same-origin"})
        assert a.status == 201 and json.loads(daten) == {"a": "ü"}


def test_ohne_und_falsches_cookie(dienst):
    for kopf in ({}, {"Cookie": f"{dienst.cookie_name}=falsch"},
                 {"Cookie": f"diskkatalog_1={dienst.sitzung}"},
                 {"Cookie": f"{dienst.cookie_name}=\xe4"}):
        for pfad in ("/api/v1/dinge/1", "/api/v1/ereignisse", "/api/v1/gibtsnicht"):
            a, daten = frage(dienst, "GET", pfad, cookie=False, kopf=kopf)
            assert a.status == 401 and kennung(daten) == "anmeldung"
    a, _ = frage(dienst, "GET", "/api/v1/dinge/1", cookie=False,
                 kopf={"Cookie": f"fremd=a b; x; {dienst.cookie_name}={dienst.sitzung}"})
    assert a.status == 200


def _pfad(link):
    t = urlsplit(link)
    return f"{t.path}?{t.query}"


def test_startlink_einmalig_und_cookie(dienst):
    link = dienst.startlink()
    assert link.startswith(f"http://127.0.0.1:{dienst.port}/?schluessel=")
    assert len(link.split("=", 1)[1]) >= 43
    # Von ausserhalb geoeffnet (fremde Navigation) ist erlaubt.
    a, daten = frage(dienst, "GET", _pfad(link), cookie=False,
                     kopf={"Sec-Fetch-Site": "cross-site"})
    assert a.status == 200
    cookie = a.headers["Set-Cookie"]
    for teil in ("HttpOnly", "SameSite=Strict", "Path=/", f"diskkatalog_{dienst.port}="):
        assert teil in cookie
    # Zwischenseite statt 302; der Schluessel steht nicht darin.
    assert b'http-equiv="refresh" content="0; url=/"' in daten
    assert b"schluessel" not in daten
    a, _ = frage(dienst, "GET", "/api/v1/dinge/1", cookie=False,
                 kopf={"Cookie": cookie.split(";")[0]})
    assert a.status == 200
    a, _ = frage(dienst, "GET", _pfad(link), cookie=False)
    assert a.status == 401 and "Set-Cookie" not in a.headers
    # Mit gueltigem Cookie (Zurueck-Taste) geht es einfach weiter.
    a, _ = frage(dienst, "GET", _pfad(link))
    assert a.status == 200 and "Set-Cookie" not in a.headers


def test_head_verbraucht_den_schluessel_nicht(dienst):
    link = dienst.startlink()
    frage(dienst, "HEAD", _pfad(link), cookie=False)
    a, _ = frage(dienst, "GET", _pfad(link), cookie=False)
    assert "Set-Cookie" in a.headers


def test_startlink_abgelaufen_und_falsch(dienst):
    jetzt = [100.0]
    dienst.uhr = lambda: jetzt[0]
    link = dienst.startlink()
    jetzt[0] += 301
    assert frage(dienst, "GET", _pfad(link), cookie=False)[0].status == 401
    assert frage(dienst, "GET", "/?schluessel=falsch", cookie=False)[0].status == 401
    assert frage(dienst, "GET", "/?schluessel=%C3%A4", cookie=False)[0].status == 401
    assert frage(dienst, "GET", "/?schluessel=", cookie=False)[0].status == 401


def test_startlink_ueber_zugang(dienst):
    kopf = {"Content-Type": JSON, "X-DiskKatalog-Zugang": dienst.zugang}
    a, daten = frage(dienst, "POST", "/api/v1/startlink", cookie=False, kopf=kopf)
    assert a.status == 200
    link = json.loads(daten)["adresse"]
    assert "Set-Cookie" in frage(dienst, "GET", _pfad(link), cookie=False)[0].headers
    for k, cookie in (({"Content-Type": JSON}, True), ({**kopf, "X-DiskKatalog-Zugang": "x"}, False)):
        assert frage(dienst, "POST", "/api/v1/startlink", cookie=cookie, kopf=k)[0].status == 401
    a, _ = frage(dienst, "POST", "/api/v1/startlink", cookie=False,
                 kopf={**kopf, "Origin": "http://boese.example"})
    assert a.status == 403
    # Der Zugang oeffnet nichts anderes.
    assert frage(dienst, "GET", "/api/v1/dinge/1", cookie=False, kopf=kopf)[0].status == 401


def test_eigene_routen_in_der_tabelle(dienst, tmp_path, web):
    tabelle = {(r.methode, r.muster) for r in dienst.router.routen}
    assert {("POST", "/api/v1/startlink"), ("GET", "/api/v1/ereignisse")} <= tabelle
    with pytest.raises(ValueError):
        HttpDienst(dienst.router, web=web, ereignisse=Ereignisse())


def test_router_regeln():
    r = Router()
    with pytest.raises(ValueError):
        r.route("GET", "/x")
    r.route("GET", "/api/a")(lambda a: None)
    with pytest.raises(ValueError):
        r.route("GET", "/api/a")(lambda a: None)


def test_statisch(dienst):
    for pfad, typ in (("/", "text/html; charset=utf-8"),
                      ("/index.html", "text/html; charset=utf-8"),
                      ("/js/a.js", "text/javascript; charset=utf-8")):
        a, daten = frage(dienst, "GET", pfad, cookie=False)
        assert a.status == 200 and a.headers["Content-Type"] == typ and daten
        assert a.headers["Cache-Control"] == "no-cache"
        assert a.headers["Content-Security-Policy"]
    etag = a.headers["ETag"]
    a, daten = frage(dienst, "GET", "/js/a.js", kopf={"If-None-Match": etag})
    assert a.status == 304 and daten == b""
    (dienst.web / "js" / "a.js").write_text("22;", encoding="utf-8")
    a, daten = frage(dienst, "GET", "/js/a.js", kopf={"If-None-Match": etag})
    assert a.status == 200 and daten == b"22;"
    a, daten = frage(dienst, "HEAD", "/js/a.js")
    assert a.headers["Content-Length"] == "3" and daten == b""
    assert frage(dienst, "POST", "/", b"", kopf={"Content-Type": JSON})[0].status == 405


@pytest.mark.parametrize("pfad", [
    "/../geheim.txt", "/%2e%2e/geheim.txt", "/%2E%2E%2Fgeheim.txt", "/..%5cgeheim.txt",
    "/js/../../geheim.txt", "/js/%2e%2e/%2e%2e/geheim.txt", "//etc/passwd",
    "/%2fetc%2fpasswd", "/index.html%00", "/C:/x", "/c%3a%5cx", "/.versteckt", "/js",
    "/js/", "/nul", "/index.html.", "/%ff", "/fehlt.html"])
def test_pfadausbruch(dienst, pfad):
    a, daten = frage(dienst, "GET", pfad)
    assert a.status == 404 and b"GEHEIM" not in daten and b"root:" not in daten


def test_verknuepfung_hinaus(dienst, tmp_path):
    try:
        (dienst.web / "raus.txt").symlink_to(tmp_path / "geheim.txt")
        (dienst.web / "drin.js").symlink_to(dienst.web / "js" / "a.js")
    except (OSError, NotImplementedError):
        pytest.skip("keine symbolischen Links")
    assert frage(dienst, "GET", "/raus.txt")[0].status == 404
    assert frage(dienst, "GET", "/drin.js")[0].status == 200


def test_routen_404_405_und_kodierte_namen(dienst):
    assert frage(dienst, "GET", "/api/v1/nix")[0].status == 404
    assert frage(dienst, "GET", "/api/v1/dinge/x")[0].status == 404
    assert frage(dienst, "GET", "/api/v1/echo")[0].status == 405
    a, daten = frage(dienst, "GET", "/api/v1/namen/a%20%C3%A4")
    assert json.loads(daten) == {"name": "a ä"}
    for boese in ("..%2Fx", "%2e%2e", "a%5Cb", "a%00", "%ff"):
        assert frage(dienst, "GET", f"/api/v1/namen/{boese}")[0].status == 404
    a, daten = frage(dienst, "DELETE", "/api/v1/dinge/1", kopf={"Content-Type": JSON})
    assert a.status == 204 and daten == b""
    a, daten = frage(dienst, "OPTIONS", "/api/v1/echo", cookie=False)
    assert a.status == 401 and "Access-Control-Allow-Origin" not in a.headers
    a, daten = frage(dienst, "TRACE", "/")
    assert a.status == 501 and kennung(daten) == "anfrage_ungueltig"
    assert a.headers["X-Content-Type-Options"] == "nosniff"


@pytest.mark.parametrize("art,status,kenn", [
    ("http", 409, "veraltet"), ("veraltet", 409, "veraltet"),
    ("nicht_gefunden", 404, "nicht_gefunden"), ("zu_gross", 413, "zu_gross"),
    ("angaben_ungueltig", 400, "angaben_ungueltig"), ("archiv_defekt", 400, "archiv_defekt")])
def test_fehlerzuordnung(dienst, art, status, kenn):
    a, daten = frage(dienst, "GET", f"/api/v1/fehler/{art}")
    assert a.status == status and kennung(daten) == kenn


@pytest.mark.parametrize("art", ["boese", "platte", "nichts"])
def test_interner_fehler_ohne_rueckverfolgung(dienst, art, caplog, capfd):
    with caplog.at_level(logging.ERROR):
        a, daten = frage(dienst, "GET", f"/api/v1/fehler/{art}")
    assert a.status == 500 and kennung(daten) == "intern"
    assert b"geheim" not in daten and b"Traceback" not in daten
    assert any(r.exc_info for r in caplog.records)


def test_ruhig_auf_stderr(dienst, capfd):
    frage(dienst, "GET", "/")
    frage(dienst, "GET", "/fehlt")
    roh(dienst, b"MUELL\r\n\r\n")
    assert capfd.readouterr() == ("", "")


@pytest.mark.parametrize("koerper", [b"{", b"[1]", b"\xff", b"[" * 100_000])
def test_kaputtes_json(dienst, koerper):
    a, daten = frage(dienst, "POST", "/api/v1/echo", koerper, kopf={"Content-Type": JSON})
    assert a.status == 400 and kennung(daten) == "anfrage_ungueltig"


def test_content_type(dienst):
    for kopf in ({}, {"Content-Type": "text/plain"},
                 {"Content-Type": "application/x-www-form-urlencoded"}):
        a, daten = frage(dienst, "POST", "/api/v1/echo", b"{}", kopf=kopf)
        assert a.status == 400 and kennung(daten) == "anfrage_ungueltig"
    a, _ = frage(dienst, "POST", "/api/v1/echo", b"{}",
                 kopf={"Content-Type": "application/octet-stream"})
    assert a.status == 400
    a, daten = frage(dienst, "POST", "/api/v1/echo", b"", kopf={"Content-Type": JSON})
    assert json.loads(daten) == {}


def test_grosser_koerper_roh(dienst):
    a, daten = frage(dienst, "POST", "/api/v1/roh", bytes(2 << 20),
                     kopf={"Content-Type": "application/octet-stream"})
    assert json.loads(daten) == {"n": 2 << 20}


def test_zu_grosses_json(dienst):
    a, daten = frage(dienst, "POST", "/api/v1/echo", b" " * ((1 << 20) + 1),
                     kopf={"Content-Type": JSON})
    assert a.status == 413 and kennung(daten) == "zu_gross"
    assert a.headers["Connection"] == "close"


def _kopf(dienst, *zeilen, methode="POST", pfad="/api/v1/echo"):
    z = [f"{methode} {pfad} HTTP/1.1", f"Host: 127.0.0.1:{dienst.port}",
         f"Cookie: {dienst.cookie_name}={dienst.sitzung}", *zeilen, "", ""]
    return "\r\n".join(z).encode()


def test_zu_grosse_ankuendigung_roh(dienst):
    dienst.zeitgrenze = 1
    with socket.create_connection(("127.0.0.1", dienst.port), timeout=10) as s:
        s.sendall(_kopf(dienst, "Content-Type: application/octet-stream",
                        f"Content-Length: {(64 << 20) + 1}", pfad="/api/v1/roh"))
        antwort = s.recv(65536)
        assert antwort.startswith(b"HTTP/1.1 413") and b"Connection: close" in antwort


@pytest.mark.parametrize("zeilen,status", [
    ((), 411),
    (("Content-Length: -1",), 400),
    (("Content-Length: zwei",), 400),
    (("Content-Length: 2", "Content-Length: 3"), 400),
    (("Transfer-Encoding: chunked",), 400),
    (("Transfer-Encoding: chunked", "Content-Length: 2"), 400)])
def test_falsche_laenge(dienst, zeilen, status):
    antwort = roh(dienst, _kopf(dienst, f"Content-Type: {JSON}", *zeilen))
    assert antwort.startswith(f"HTTP/1.1 {status}".encode())
    assert b"Connection: close" in antwort and b"anfrage_ungueltig" in antwort


def test_kuerzer_als_angekuendigt(dienst):
    with socket.create_connection(("127.0.0.1", dienst.port), timeout=10) as s:
        s.sendall(_kopf(dienst, f"Content-Type: {JSON}", "Content-Length: 10") + b"{}")
        s.shutdown(socket.SHUT_WR)
        assert s.recv(65536).startswith(b"HTTP/1.1 400")


def test_ungelesener_koerper_bricht_keep_alive_nicht(dienst):
    c = http.client.HTTPConnection("127.0.0.1", dienst.port, timeout=10)
    a, _ = frage(dienst, "POST", "/api/v1/echo", b'{"a":1}', cookie=False,
                 kopf={"Content-Type": JSON}, verbindung=c)
    assert a.status == 401
    a, _ = frage(dienst, "GET", "/api/v1/dinge/1", verbindung=c)
    assert a.status == 200
    c.close()


def test_haengender_leser_wird_getrennt(dienst):
    dienst.zeitgrenze = 0.2
    assert roh(dienst, b"GET / HTTP/1.1\r\n") == b""
    antwort = roh(dienst, _kopf(dienst, f"Content-Type: {JSON}", "Content-Length: 10"))
    assert antwort == b""


def test_content_disposition(dienst):
    boese = 'ä"\r\nSet-Cookie: x=1\\/%.bin'
    from urllib.parse import quote
    a, daten = frage(dienst, "GET", "/api/v1/laden?name=" + quote(boese))
    wert = a.headers["Content-Disposition"]
    assert daten == b"abc" and "Set-Cookie" not in a.headers
    assert wert.startswith('attachment; filename="__Set-Cookie: x=1___.bin"')
    assert "filename*=UTF-8''%C3%A4%22Set-Cookie" in wert and "%0D" not in wert
    a, _ = frage(dienst, "GET", "/api/v1/laden?name=a&inline=1")
    assert a.headers["Content-Disposition"].startswith("inline;")


def test_surrogate_im_namen(dienst):
    a = Antwort.json({"n": "a\udce4"})
    assert json.loads(a.daten) == {"n": "a?"}
    from app.diskkatalog.http.server import _disposition
    _disposition("a\udce4", True).encode("latin-1")


def test_datei_antwort(dienst, tmp_path):
    (tmp_path / "d.zip").write_bytes(bytes(200_000))
    a, daten = frage(dienst, "GET", "/api/v1/datei?p=d.zip")
    assert a.status == 200 and len(daten) == 200_000
    assert "filename*=UTF-8''%C3%A4.zip" in a.headers["Content-Disposition"]
    a, daten = frage(dienst, "HEAD", "/api/v1/datei?p=d.zip")
    assert a.headers["Content-Length"] == "200000" and daten == b""
    a, daten = frage(dienst, "GET", "/api/v1/datei?p=fehlt")
    assert a.status == 404 and kennung(daten) == "nicht_gefunden"


# --- Ereignisse und Ende ----------------------------------------------------

def _strom(dienst):
    s = socket.create_connection(("127.0.0.1", dienst.port), timeout=10)
    s.sendall(_kopf(dienst, methode="GET", pfad="/api/v1/ereignisse"))
    f = s.makefile("rb")
    kopf = []
    while (zeile := f.readline()) not in (b"\r\n", b""):
        kopf.append(zeile)
    assert kopf[0].startswith(b"HTTP/1.1 200")
    assert any(b"text/event-stream" in z for z in kopf)
    assert f.readline() == b": bereit\n" and f.readline() == b"\n"
    return s, f


def _warte(bedingung):
    ende = time.monotonic() + 5
    takt = threading.Event()
    while not bedingung():
        assert time.monotonic() < ende
        takt.wait(0.01)


def test_ereignisse_und_trennung(dienst):
    s, f = _strom(dienst)
    dienst.ereignisse.melden("archiv", {"id": 1, "t": "a\nb"})
    assert f.readline() == b"event: archiv\n"
    assert json.loads(f.readline()[6:]) == {"id": 1, "t": "a\nb"}
    f.close()
    s.close()
    _warte(lambda: not dienst.ereignisse._leser and not dienst.stroeme)


def test_herzschlag(dienst):
    dienst.herzschlag = 0.05
    s, f = _strom(dienst)
    assert f.readline() == b": herzschlag\n"
    f.close()
    s.close()


@pytest.mark.parametrize("shutdown_weckt", [True, False])
def test_stop_beendet_stroeme_und_ruhende_verbindungen(dienst, monkeypatch, shutdown_weckt):
    if not shutdown_weckt:                    # wie unter Windows: ein wartender Leser merkt nichts
        monkeypatch.setattr(socket.socket, "shutdown", lambda s, richtung: None)
    s, f = _strom(dienst)
    c = http.client.HTTPConnection("127.0.0.1", dienst.port, timeout=10)
    frage(dienst, "GET", "/", verbindung=c)
    server = dienst._server
    faeden = list(server.offen.values())
    assert len(faeden) >= 2
    beginn = time.monotonic()
    dienst.stop()
    assert time.monotonic() - beginn < 3
    assert not any(t.is_alive() for t in faeden)
    assert f.read() == b"" and not dienst.ereignisse._leser
    f.close()
    s.close()
    c.close()
    dienst.stop()
    with pytest.raises(RuntimeError):
        dienst.startlink()


def test_belegter_port(dienst, web):
    zweiter = HttpDienst(Router(), web=web, ereignisse=Ereignisse(), port=dienst.port)
    with pytest.raises(OSError):
        zweiter.start()


def test_zwei_instanzen_eigene_cookies(dienst, web):
    d2 = HttpDienst(Router(), web=web, ereignisse=Ereignisse())
    d2.start()
    try:
        assert d2.cookie_name != dienst.cookie_name and d2.zugang != dienst.zugang
    finally:
        d2.stop()


def test_ohne_ssl_und_hashlib(tmp_path, web):
    skript = """
import sys
for n in ("ssl", "_ssl", "_hashlib"):
    sys.modules[n] = None
import http.client
from app.diskkatalog import konfig
from app.diskkatalog.ereignisse import Ereignisse
from app.diskkatalog.http.router import Router
from app.diskkatalog.http.server import HttpDienst
konfig.laden(sys.argv[1])
d = HttpDienst(Router(), web=sys.argv[2], ereignisse=Ereignisse())
d.start()
c = http.client.HTTPConnection("127.0.0.1", d.port, timeout=10)
c.request("GET", "/?" + d.startlink().split("?")[1])
a = c.getresponse(); a.read()
c.request("GET", "/api/v1/nix", headers={"Cookie": a.headers["Set-Cookie"].split(";")[0]})
assert c.getresponse().status == 404
d.stop()
assert sys.modules["ssl"] is None and sys.modules["_hashlib"] is None
print("gut")
"""
    lauf = subprocess.run([sys.executable, "-c", skript, str(tmp_path / "k.yaml"), str(web)],
                          cwd=WURZEL, capture_output=True, text=True, timeout=30)
    assert lauf.returncode == 0, lauf.stderr
    assert lauf.stdout.strip() == "gut"
