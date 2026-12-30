"""Web-Oberflaeche von DiskKatalog (app/diskkatalog/web, AP A10).

Zwei Haelften: statische Pruefungen ohne Browser und eine Probe in einem Chromium ohne Fenster,
gesteuert ueber das DevTools-Protokoll (eigener kleiner WebSocket-Klient, keine Pakete).  Die
Gegenstelle ist ein Ersatzdienst nach den JSON-Formen aus Entwurf 54a §4 mit derselben strengen
CSP.  Alle Daten darin sind absichtlich feindlich.  ``DISKKATALOG_FOTOS=<Ordner>`` legt
Bildschirmfotos ab.
"""

import base64
import copy
import json
import os
import queue
import re
import shutil
import socket
import struct
import subprocess
import threading
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

import pytest

WEB = Path(__file__).resolve().parents[2] / "app" / "diskkatalog" / "web"
CSP = ("default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; "
       "base-uri 'none'; form-action 'self'; frame-ancestors 'none'")
TYPEN = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
         ".js": "text/javascript; charset=utf-8", ".svg": "image/svg+xml"}

BOESE = '<img src=x onerror="window.__pwn=1">'
SKRIPT = "</script><script>window.__pwn=2</script>"
LANG = "SEHRLANGERDATEINAMEOHNELEERZEICHEN" * 6 + ".TXT"
SHA = "a" * 64


# --- ohne Browser ------------------------------------------------------------

def _quellen():
    return [p for p in WEB.rglob("*") if p.is_file()]


def test_kein_gefaehrliches_einsetzen():
    verboten = re.compile(r"innerHTML|outerHTML|insertAdjacentHTML|document\.write|\beval\(|new Function|"
                          r"DOMParser|createContextualFragment|srcdoc|javascript:")
    for p in _quellen():
        assert not verboten.search(p.read_text(encoding="utf-8")), p.name


def test_keine_fremde_adresse():
    for p in _quellen():
        text = p.read_text(encoding="utf-8").replace('xmlns="http://www.w3.org/2000/svg"', "")
        assert not re.search(r"https?://|(?:src|href)\s*=\s*[\"']//|@import|url\(\s*[\"']?//", text), p.name


def test_keine_inline_anteile_im_html():
    html = (WEB / "index.html").read_text(encoding="utf-8")
    assert not re.search(r"\sstyle\s*=|<style|\son[a-z]+\s*=", html)
    for m in re.finditer(r"<script([^>]*)>(.*?)</script>", html, re.S):
        assert "src=" in m.group(1) and not m.group(2).strip()
    for p in WEB.rglob("*.js"):
        js = p.read_text(encoding="utf-8")
        assert not re.search(r"['\"]style['\"]|\bstyle\s*:|\.cssText", js), p.name


def test_alle_verwiesenen_dateien_sind_da():
    html = (WEB / "index.html").read_text(encoding="utf-8")
    verweise = [v for v in re.findall(r"(?:src|href)=\"([^\"#]+)\"", html)]
    assert {"js/main.js", "css/stil.css", "symbol.svg"} <= set(verweise)
    for v in verweise:
        assert (WEB / v).is_file(), v
    for p in WEB.rglob("*.js"):
        for v in re.findall(r"from\s+'([^']+)'", p.read_text(encoding="utf-8")):
            assert v.startswith(".") and (p.parent / v).resolve().is_file(), f"{p.name}: {v}"


# --- Ersatzdienst ------------------------------------------------------------

def kurz(nr, anzeige, **anders):
    a = {"id": nr, "kennung": f"k-{nr}", "anzeige": anzeige, "titel": "", "beschriftung": "",
         "pfad": f"ordner/disk{nr}.zip", "zustand": "ok", "fehler": "", "format": "ds80_5x1024",
         "format_anzeige": "780 KB · A5120 · CP/A", "dateisystem": "cpa_auto",
         "dateisystem_anzeige": "CP/A", "fs_typ": "cpm", "rechner": ["a5120"], "schlagworte": [],
         "betriebssystem": "", "erstellt": "2026-10-02T13:11:02Z", "dateizahl": 2,
         "belegt": 479232, "frei": 315392, "gesamt": 794624, "privat": False}
    a.update(anders)
    return a


def voll(nr, anzeige, **anders):
    a = kurz(nr, anzeige)
    a.update({"quelle": "quelle.img", "transfer": "binary", "generator": "test",
              "indiziert": "2026-12-01T10:00:00Z", "sha256": "1" * 64, "groesse": 1000,
              "inhalt_sha256": "2" * 64, "beschreibung": f"Zeile eins {SKRIPT}\nZeile zwei äöü",
              "ort": "Kasten 3", "hat_disk": True, "kennung_abgeleitet": True,
              "herkunft": {"sammler": BOESE, "liste": [1, 2]},
              "abbilder": [{"nr": 1, "pfad": "x.hfe", "groesse": 5, "sha256": "3" * 64}],
              "gleiche": [kurz(2, "Zweite Scheibe")]})
    a.update(anders)
    return a


def datei(nr, name, **anders):
    d = {"id": nr, "archiv_id": 1, "ordner": "", "name": name, "disk_name": "", "pfad": f"dateien/{name}",
         "groesse": 1234, "sha256": SHA, "typ": "", "attribute": "R", "datum": "", "beschaedigt": False,
         "art": "text", "kodierung": "iso646-de", "vorkommen": 2}
    d.update(anders)
    return d


class Stand:
    def __init__(self):
        self.neu()

    def neu(self):
        self.anfragen = []
        self.archive = {1: voll(1, f"Grundsoftware {BOESE}", beschriftung="Etikett Ä"),
                        2: voll(2, "Zweite Scheibe")}
        self.dateien = [datei(11, BOESE), datei(12, LANG, art="binaer", beschaedigt=True, sha256="b" * 64)]
        self.angemeldet = True
        self.greaseweazle = True
        self.konflikt = 0
        self.letzter = {"rueckfrage": 0, "ordner_fehlt": False}
        self.sammelfehler = {}
        self.weitere = 0
        self.auftraege = []
        self.sse = []
        self.sse_verbindungen = 0

    def melden(self, name, daten):
        for q in list(self.sse):
            q.put((name, daten))

    def rufe(self, methode, muster):
        return [a for a in self.anfragen if a[0] == methode and re.fullmatch(muster, a[1])]


def seite(treffer, query):
    return {"treffer": treffer, "gesamt": len(treffer), "seite": int(query.get("seite", ["1"])[0]),
            "je_seite": 50}


class Behandler(BaseHTTPRequestHandler):
    stand: Stand

    def log_message(self, *a):
        pass

    def senden(self, daten, status=200, typ="application/json"):
        roh = daten if isinstance(daten, bytes) else json.dumps(daten).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", typ)
        self.send_header("Content-Length", str(len(roh)))
        self.send_header("Content-Security-Policy", CSP)
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(roh)

    def fehler(self, status, kennung, text):
        self.senden({"fehler": {"kennung": kennung, "text": text}}, status)

    def do_GET(self):
        self.verteilen("GET")

    def do_POST(self):
        self.verteilen("POST")

    def do_PATCH(self):
        self.verteilen("PATCH")

    def verteilen(self, methode):
        s = self.stand
        teile = urlsplit(self.path)
        query = parse_qs(teile.query)
        roh = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        if not teile.path.startswith("/api/v1/"):
            p = (WEB / (teile.path.lstrip("/") or "index.html")).resolve()
            if WEB.resolve() in p.parents and p.is_file():
                return self.senden(p.read_bytes(), typ=TYPEN[p.suffix])
            return self.fehler(404, "nicht_gefunden", "Nicht gefunden")
        pfad = teile.path[len("/api/v1"):]
        if pfad == "/ereignisse":
            return self.ereignisse() if s.angemeldet else self.fehler(401, "anmeldung", "Nicht angemeldet")
        daten = roh
        if roh and self.headers.get("Content-Type") == "application/json":
            daten = json.loads(roh)
        s.anfragen.append((methode, pfad, query, daten, self.headers.get("Content-Type")))
        if not s.angemeldet:
            return self.fehler(401, "anmeldung", "Nicht angemeldet")
        antwort = self.api(methode, pfad, query, daten)
        if antwort is not None:
            self.senden(antwort)

    def ereignisse(self):
        q = queue.Queue()
        self.stand.sse.append(q)
        self.stand.sse_verbindungen += 1
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()
        try:
            self.wfile.write(b"retry: 100\n\n")
            self.wfile.flush()
            while True:
                eintrag = q.get()
                if eintrag is None:
                    return
                self.wfile.write(f"event: {eintrag[0]}\ndata: {json.dumps(eintrag[1])}\n\n".encode())
                self.wfile.flush()
        except OSError:
            pass
        finally:
            self.stand.sse.remove(q)

    def api(self, methode, pfad, query, daten):
        s = self.stand
        teile = pfad.strip("/").split("/")
        if pfad == "/status":
            return {"fassung": "0.3", "archiv_ordner": "/sammlung", "eingang_ordner": "/eingang",
                    "zaehler": {"archive": 2, "dateien": 4, "inhalte": 3, "fehler": 0, "kein_archiv": 0},
                    "abgleich": {"laeuft": False, "letzter": s.letzter},
                    "greaseweazle": s.greaseweazle, "sammler_name": "Test"}
        if pfad == "/suche":
            q = query.get("q", [""])[0]
            if q == "nichts":
                treffer = []
            elif q == "kaputt":
                return self.fehler(500, "intern", f"Interner Fehler {BOESE}")
            else:
                fund = datei(11, BOESE, auszug=[{"t": "vor " + SKRIPT, "m": False},
                                                 {"t": q or "x", "m": True}, {"t": " nach", "m": False}],
                             grund="text")
                treffer = [{"archiv": s.archive[1], "gruende": ["name", "text"], "dateien": [fund],
                            "dateien_gesamt": 12},
                           {"archiv": s.archive[2], "gruende": ["angaben"], "dateien": [],
                            "dateien_gesamt": 0}]
            werte = [{"wert": "cpm", "anzeige": "CP/M", "anzahl": 2}, {"wert": "udos", "anzeige": "UDOS", "anzahl": 1}]
            return dict(seite(treffer, query), filter={
                "fs": werte, "format": [], "rechner": [{"wert": "a5120", "anzeige": "A5120", "anzahl": 2}],
                "schlagwort": [{"wert": BOESE, "anzeige": BOESE, "anzahl": 1}], "typ": []})
        if pfad == "/archive/angaben":
            return {"ergebnisse": [
                {"id": i, "ok": i not in s.sammelfehler, "kennung": "", "archiv": None,
                 "fehler": s.sammelfehler.get(i, "")} for i in daten["archive"]]}
        if teile[0] == "archive":
            a = s.archive.get(int(teile[1]))
            if a is None:
                return self.fehler(404, "nicht_gefunden", "Diese Diskette gibt es nicht.")
            rest = teile[2] if len(teile) > 2 else ""
            if rest == "":
                return a
            if rest == "dateien":
                return s.dateien
            if rest == "verzeichnis":
                self.senden(f"Inhaltsverzeichnis {BOESE}\nPIP COM".encode(), typ="text/plain; charset=utf-8")
                return None
            if rest == "angaben":
                if s.konflikt:
                    s.konflikt -= 1
                    a["sha256"] = "9" * 64
                    a["titel"] = "Von woanders"
                    a["betriebssystem"] = "SCPX 1526"
                    return self.fehler(409, "veraltet", "Veraltet")
                if daten["erwartet_sha256"] != a["sha256"]:
                    return self.fehler(409, "veraltet", "Veraltet")
                neu = dict(daten["aenderung"])
                for k, v in neu.pop("herkunft", {}).items():
                    if v is None:
                        a["herkunft"].pop(k, None)
                    else:
                        a["herkunft"][k] = v
                a.update(neu)
                a["sha256"] = "c" * 64
                return {"sha256": a["sha256"]}
            if rest in ("oeffnen", "neu-auslesen"):
                return {}
        if teile[0] == "dateien":
            d = next((d for d in s.dateien if d["id"] == int(teile[1])), None)
            if len(teile) == 2:
                return d
            if query["als"] == ["hex"]:
                return {"zeilen": [{"adresse": 0, "hex": "C3 00 01", "zeichen": "..." + BOESE}], "gekuerzt": True}
            return {"text": f"Erste Zeile {BOESE}\n{SKRIPT}\nÄÖÜ", "kodierung": "iso646-de", "gekuerzt": False}
        if teile[0] == "inhalte":
            andere = datei(21, "ANDERE.TXT", archiv_id=2)
            andere["archiv"] = s.archive[2]
            return {"sha256": teile[1], "groesse": 1234, "art": "text", "kodierung": "ascii",
                    "vorkommen": [s.dateien[0], andere]}
        if pfad == "/fassungen":
            orte = [datei(30 + i, query["name"][0], sha256="d" * 64, groesse=7, archiv_id=2) for i in range(3)]
            return [dict(o, archiv=s.archive[2]) for o in orte]
        if pfad == "/dubletten":
            if query["art"] == ["datei"]:
                return seite([{"sha256": SHA, "name": BOESE, "groesse": 5, "anzahl": 4}], query)
            return seite([{"grund": "inhalt", "schluessel": "x", "archive": [s.archive[1], s.archive[2]]}], query)
        if pfad == "/pflege":
            art = query["art"][0]
            if art == "fehler":
                return seite([kurz(3, BOESE, zustand="fehler", fehler="CRC " + SKRIPT)], query)
            return seite([kurz(1, "Grundsoftware"), kurz(2, "Zweite Scheibe")]
                         + [kurz(i, f"Weitere {i}") for i in range(10, 10 + s.weitere)]
                         if art == "unbeschriftet" else [], query)
        if pfad == "/eingang":
            if methode == "POST":
                return {"name": query["name"][0]}
            return [{"name": "alt.img", "groesse": 819200}, {"name": BOESE + ".hfe", "groesse": 5}]
        if teile[0] == "auftraege":
            if len(teile) == 1:
                if methode == "GET":
                    return s.auftraege
                a = auftrag(len(s.auftraege) + 1, daten["art"], daten["angaben"])
                s.auftraege.insert(0, a)
                return a
            a = next(a for a in s.auftraege if a["id"] == int(teile[1]))
            if len(teile) == 3:
                a["zustand"] = "abgebrochen" if teile[2] == "abbrechen" else "laeuft"
                a["frage"] = None
            return a
        if pfad == "/index/abgleich":
            if daten["loeschen_bestaetigt"]:
                s.letzter = {"rueckfrage": 0, "ordner_fehlt": False}
            return {}
        if pfad == "/export/vorschau":
            return {"disketten": 2, "dateien": 4, "inhalte": 3, "privat": 1, "fehler": 0, "doppelt": 0,
                    "ausgelassene_herkunft": 0, "abbilder": 0, "abbilder_bytes": 0,
                    "uebergangen": [{"id": 3, "anzeige": BOESE, "grund": "privat"}]}
        if pfad == "/export":
            return {"datei": "diskkatalog_test_2026-12-29.zip"}
        return self.fehler(404, "nicht_gefunden", "Nicht gefunden")


def auftrag(nr, art, angaben, **anders):
    a = {"id": nr, "art": art, "angaben": angaben, "zustand": "wartet", "anteil": 0.0, "meldung": "",
         "frage": None, "ergebnis": None, "protokoll": "", "erstellt": "2026-12-29T10:00:00Z",
         "begonnen": "", "beendet": ""}
    a.update(anders)
    return a


# --- DevTools-Klient ---------------------------------------------------------

class WebSocket:
    """Gerade genug RFC 6455 fuer die Textnachrichten des DevTools-Protokolls."""

    def __init__(self, url):
        u = urlsplit(url)
        self.s = socket.create_connection((u.hostname, u.port), timeout=20)
        self.f = self.s.makefile("rb")
        schluessel = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f"GET {u.path} HTTP/1.1\r\nHost: {u.netloc}\r\nUpgrade: websocket\r\n"
                        f"Connection: Upgrade\r\nSec-WebSocket-Key: {schluessel}\r\n"
                        "Sec-WebSocket-Version: 13\r\n\r\n").encode())
        assert b"101" in self.f.readline()
        while self.f.readline() not in (b"\r\n", b""):
            pass

    def senden(self, text, art=0x1):
        roh = text.encode() if isinstance(text, str) else text
        n = len(roh)
        kopf = bytes([0x80 | art])
        if n < 126:
            kopf += bytes([0x80 | n])
        elif n < 65536:
            kopf += bytes([0x80 | 126]) + struct.pack(">H", n)
        else:
            kopf += bytes([0x80 | 127]) + struct.pack(">Q", n)
        maske = os.urandom(4)
        self.s.sendall(kopf + maske + bytes(b ^ maske[i % 4] for i, b in enumerate(roh)))

    def lesen(self):
        ganz = b""
        while True:
            b0, b1 = self.f.read(2)
            n = b1 & 0x7F
            if n == 126:
                n = struct.unpack(">H", self.f.read(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self.f.read(8))[0]
            teil = self.f.read(n)
            if b0 & 0x0F == 0x9:
                self.senden(teil, 0xA)
                continue
            ganz += teil
            if b0 & 0x80:
                return ganz.decode()

    def zu(self):
        self.f.close()
        self.s.close()


WARTEN = """new Promise((fertig, fehl) => {
  const ende = Date.now() + 8000;
  const probe = () => {
    let w = false;
    try { w = (%s); } catch (e) {}
    if (w) return fertig(true);
    if (Date.now() > ende) return fehl(new Error('Zeit abgelaufen'));
    setTimeout(probe, 15);
  };
  probe();
})"""


class Browser:
    def __init__(self, ws, basis):
        self.ws, self.basis = ws, basis
        self.nr = 0
        self.ereignisse = []
        for bereich in ("Page", "Runtime", "Log", "Network"):
            self.befehl(f"{bereich}.enable")
        self.befehl("Page.addScriptToEvaluateOnNewDocument", source=(
            "window.__csp=[];addEventListener('securitypolicyviolation',"
            "e=>window.__csp.push(e.violatedDirective+' '+e.blockedURI));"))
        self.groesse(1200, 900)

    def befehl(self, methode, **werte):
        self.nr += 1
        nr = self.nr
        self.ws.senden(json.dumps({"id": nr, "method": methode, "params": werte}))
        while True:
            m = json.loads(self.ws.lesen())
            if m.get("id") == nr:
                assert "error" not in m, (methode, m["error"])
                return m["result"]
            if "method" in m:
                self.ereignisse.append(m)

    def js(self, ausdruck):
        r = self.befehl("Runtime.evaluate", expression=ausdruck, returnByValue=True, awaitPromise=True)
        assert "exceptionDetails" not in r, (ausdruck, r["exceptionDetails"])
        return r["result"].get("value")

    def warte(self, ausdruck):
        r = self.befehl("Runtime.evaluate", expression=WARTEN % ausdruck, awaitPromise=True, returnByValue=True)
        assert "exceptionDetails" not in r, (
            "Zeit abgelaufen: " + ausdruck + "\n" + str(self.js("document.body.innerText"))[:2000]
            + "\n" + str(self.stoerungen()))

    def da(self, selektor, text=None):
        bedingung = f"[...document.querySelectorAll({json.dumps(selektor)})]"
        if text is not None:
            bedingung += f".filter(e => e.textContent.includes({json.dumps(text)}))"
        self.warte(bedingung + ".length > 0")

    def text(self, selektor="main"):
        return self.js(f"document.querySelector({json.dumps(selektor)}).textContent")

    def klick(self, selektor, text=None):
        """Echter Mausklick in die Mitte des Elements."""
        self.da(selektor, text)
        x, y = self.js(f"""(() => {{
            const e = [...document.querySelectorAll({json.dumps(selektor)})]
              .find(e => {json.dumps(text)} === null || e.textContent.includes({json.dumps(text)}));
            e.scrollIntoView({{block: 'center', inline: 'center'}});
            const r = e.getClientRects()[0];
            return [r.x + Math.min(r.width / 2, 40), r.y + r.height / 2];
        }})()""")
        for art in ("mousePressed", "mouseReleased"):
            self.befehl("Input.dispatchMouseEvent", type=art, x=x, y=y, button="left", clickCount=1)

    def tippe(self, selektor, text, leeren=True):
        self.klick(selektor)
        if leeren:
            self.js("(() => { const e = document.activeElement; if (e.select) e.select(); })()")
        self.befehl("Input.insertText", text=text)

    def taste(self, taste, code, vk, text=""):
        for art in ("keyDown" if text else "rawKeyDown", "keyUp"):
            self.befehl("Input.dispatchKeyEvent", type=art, key=taste, code=code, windowsVirtualKeyCode=vk,
                        text=text if art == "keyDown" else "")

    def oeffnen(self, hash_):
        self.befehl("Page.navigate", url=self.basis + "/" + hash_)
        self.warte("document.readyState === 'complete' && document.querySelector('main').children.length > 0")

    def neu_laden(self, hash_):
        self.befehl("Page.navigate", url="about:blank")
        self.oeffnen(hash_)

    def groesse(self, breite, hoehe, dunkel=False):
        self.befehl("Emulation.setDeviceMetricsOverride", width=breite, height=hoehe,
                    deviceScaleFactor=1, mobile=False)
        self.befehl("Emulation.setEmulatedMedia", features=[
            {"name": "prefers-color-scheme", "value": "dark" if dunkel else "light"}])

    def foto(self, name):
        ordner = os.environ.get("DISKKATALOG_FOTOS")
        if ordner:
            bild = self.befehl("Page.captureScreenshot", format="png")["data"]
            (Path(ordner) / f"{name}.png").write_bytes(base64.b64decode(bild))

    def stoerungen(self):
        """Konsolenfehler, Ausnahmen, CSP-Verstoesse, fremde Adressen (HTTP-Status zaehlt nicht)."""
        schlecht = []
        for m in self.ereignisse:
            p = m["params"]
            if m["method"] == "Runtime.exceptionThrown":
                schlecht.append(p["exceptionDetails"])
            elif m["method"] == "Runtime.consoleAPICalled" and p["type"] in ("error", "warning", "assert"):
                schlecht.append(p["args"])
            elif m["method"] == "Log.entryAdded" and p["entry"]["level"] == "error" \
                    and p["entry"]["source"] != "network":
                schlecht.append(p["entry"]["text"])
            elif m["method"] == "Network.requestWillBeSent":
                url = p["request"]["url"]
                if not url.startswith((self.basis, "about:", "data:")):
                    schlecht.append(url)
        return schlecht


def _browser_pfad():
    for name in ("chromium", "chromium-browser", "google-chrome", "google-chrome-stable"):
        p = shutil.which(name)
        if p:
            return p
    return None


@pytest.fixture(scope="module")
def dienst():
    stand = Stand()
    srv = ThreadingHTTPServer(("127.0.0.1", 0), type("B", (Behandler,), {"stand": stand}))
    srv.daemon_threads = True
    faden = threading.Thread(target=srv.serve_forever, kwargs={"poll_interval": 0.05})
    faden.start()
    try:
        yield stand, f"http://127.0.0.1:{srv.server_address[1]}"
    finally:
        stand.melden_ende = [q.put(None) for q in list(stand.sse)]
        srv.shutdown()
        faden.join()
        srv.server_close()


@pytest.fixture(scope="module")
def chrom(dienst, tmp_path_factory):
    pfad = _browser_pfad()
    if not pfad:
        pytest.skip("kein Chromium/Chrome vorhanden")
    profil = tmp_path_factory.mktemp("chrom")
    args = [pfad, "--headless=new", "--remote-debugging-port=0", f"--user-data-dir={profil}",
            "--no-first-run", "--no-default-browser-check", "--disable-gpu", "--disable-extensions",
            "--disable-background-networking", "--disable-component-update", "--disable-sync",
            "--no-proxy-server", "--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1", "about:blank"]
    if hasattr(os, "geteuid") and os.geteuid() == 0:
        args.insert(1, "--no-sandbox")
    proc = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    frist = threading.Timer(30, proc.kill)  # haengt der Start, endet das Lesen unten
    frist.start()
    ws = None
    try:
        port = None
        for zeile in proc.stderr:
            m = re.search(rb"DevTools listening on ws://127\.0\.0\.1:(\d+)/", zeile)
            if m:
                port = int(m.group(1))
                break
        frist.cancel()
        if port is None:
            pytest.skip("Chromium startet hier nicht")
        leser = threading.Thread(target=lambda: proc.stderr.read(), daemon=True)
        leser.start()
        oeffner = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        ziele = json.load(oeffner.open(f"http://127.0.0.1:{port}/json/list", timeout=20))
        ws = WebSocket(next(z["webSocketDebuggerUrl"] for z in ziele if z["type"] == "page"))
        yield Browser(ws, dienst[1])
    finally:
        frist.cancel()
        if ws:
            ws.zu()
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()


@pytest.fixture
def b(chrom, dienst):
    stand = dienst[0]
    chrom.befehl("Page.navigate", url="about:blank")
    stand.neu()
    chrom.groesse(1200, 900)
    chrom.ereignisse.clear()
    yield chrom
    assert chrom.stoerungen() == []
    if chrom.js("location.href") != "about:blank":
        assert chrom.js("window.__csp") == []
        assert chrom.js("window.__pwn === undefined && document.querySelectorAll('img').length === 1")


@pytest.fixture
def stand(dienst):
    return dienst[0]


# --- Proben im Browser -------------------------------------------------------

def test_suche_tippen_und_fundstellen(b, stand):
    b.oeffnen("#/suche")
    b.da("#trefferzahl", "2 Disketten")
    stand.anfragen.clear()
    b.js("document.activeElement.blur()")
    b.taste("/", "Slash", 191, "/")
    assert b.js("document.activeElement.id") == "suchfeld"
    b.befehl("Input.insertText", text="dru")
    b.befehl("Input.insertText", text="cker")
    b.da("mark", "drucker")
    assert b.js("location.hash") == "#/suche?q=drucker"
    assert b.js("document.activeElement.value") == "drucker"
    # Verzoegert: fuer zwei Eingaben kurz nacheinander eine Anfrage.
    assert [a[2]["q"] for a in stand.rufe("GET", "/suche")] == [["drucker"]]
    assert stand.rufe("GET", "/suche")[0][2]["in"] == ["name,text,angaben"]
    text = b.text()
    assert BOESE in text and SKRIPT in text and "und 11 weitere Dateien" in text
    assert b.js("[...document.querySelectorAll('main a')].every(a => /^#\\/(diskette|datei)\\/\\d+$/.test(a.getAttribute('href')))")
    b.foto("suche_hell")
    b.groesse(1200, 900, dunkel=True)
    b.foto("suche_dunkel")
    b.groesse(360, 800)
    b.neu_laden("#/suche")
    b.da(".treffer")
    assert b.js("document.querySelector('.filter').open") is False  # erst die Treffer
    b.foto("suche_360")
    assert b.js("document.documentElement.scrollWidth <= 360")


def test_filter_bereiche_und_zurueck(b, stand):
    b.oeffnen("#/suche?q=pip")
    b.da("#f-fs-1")
    b.klick("#f-fs-1")
    b.warte("location.hash.includes('fs=udos')")
    b.da("#f-fs-1:checked")
    b.da(".filter summary", "Filter (aktiv)")
    assert stand.rufe("GET", "/suche")[-1][2]["fs"] == ["udos"]
    b.klick("input[value=text]")
    b.warte("location.hash.includes('in=name%2Cangaben')")
    b.js("history.back()")
    b.warte("location.hash === '#/suche?q=pip&fs=udos'")
    b.da("input[value=text]:checked")
    b.js("history.back()")
    b.warte("location.hash === '#/suche?q=pip' && !document.querySelector('#f-fs-1').checked")
    b.js("history.forward()")
    b.warte("document.querySelector('#f-fs-1').checked")
    # Lesezeichen: Zustand allein aus der Adresse.
    b.neu_laden("#/suche?q=abc&fs=cpm&sort=anzeige")
    b.da("#f-fs-0:checked")
    assert b.js("[suchfeld.value, sortierung.value]") == ["abc", "anzeige"]


def test_leer_und_fehler(b, stand):
    b.oeffnen("#/suche?q=nichts")
    b.da(".leer", "Nichts gefunden")
    b.tippe("#suchfeld", "kaputt")
    b.da(".fehler", "Interner Fehler")
    b.js("document.querySelector('.fehler').dataset.alt = '1'")
    vorher = len(stand.rufe("GET", "/suche"))
    b.klick(".fehler button")
    b.da(".fehler:not([data-alt])", "Interner Fehler")      # der neue Kasten, nicht der alte
    assert len(stand.rufe("GET", "/suche")) == vorher + 1
    b.oeffnen("#/diskette/99")
    b.da(".fehler", "gibt es nicht")


def test_diskette_und_bearbeiten(b, stand):
    b.oeffnen("#/suche?q=pip")
    b.klick(".treffer a.titel", "Zweite")
    b.da("h1", "Zweite Scheibe")
    b.js("history.back()")
    b.da("#suchfeld")
    assert b.js("suchfeld.value") == "pip"
    b.klick(".treffer a.titel", "Grundsoftware")
    b.da("h1", "Grundsoftware")
    assert b.js("document.querySelectorAll('main tbody tr').length") == 2
    b.tippe("#dateifilter", "sehrlang")
    b.warte("document.querySelectorAll('main tbody tr').length === 1")
    b.klick("#verzeichnis summary")
    b.da("#verzeichnis pre", "PIP COM")
    assert b.js("document.querySelector('a[download]').getAttribute('href')") == "/api/v1/archive/1/download"
    b.klick("#oeffnen")
    b.da("#meldung", "DiskTool")
    assert stand.rufe("POST", "/archive/1/oeffnen")[0][4] == "application/json"
    b.foto("diskette_hell")
    b.klick("#bearbeiten summary")
    b.tippe("input[name=titel]", "Neuer Titel ß")
    b.tippe("input[name=schlagworte]", "system, system , text")
    b.klick("input[name=privat]")
    b.klick("#bearbeiten button.haupt")
    b.da("#meldung", "gespeichert")
    patch = stand.rufe("PATCH", "/archive/1/angaben")[0][3]
    assert patch == {"erwartet_sha256": "1" * 64, "aenderung": {
        "titel": "Neuer Titel ß", "schlagworte": ["system", "text"], "privat": True}}
    b.da("main dd", "Neuer Titel ß")
    b.groesse(360, 800)
    b.foto("diskette_360")
    assert b.js("document.documentElement.scrollWidth <= 360")


def test_bearbeiten_bei_veraltetem_stand(b, stand):
    b.oeffnen("#/diskette/1")
    b.klick("#bearbeiten summary")
    b.tippe("input[name=titel]", "Meine Eingabe")
    b.tippe("textarea[name=beschreibung]", "Mein Text")
    stand.konflikt = 1
    b.klick("#bearbeiten button.haupt")
    b.da("#stand-hinweis .warn", "inzwischen an anderer Stelle")
    assert b.js("document.querySelector('input[name=titel]').value") == "Meine Eingabe"
    assert b.js("document.querySelector('textarea[name=beschreibung]').value") == "Mein Text"
    # Unberuehrtes Feld folgt dem neuen Stand, der fremde Titel wird genannt.
    assert b.js("document.querySelector('input[name=betriebssystem]').value") == "SCPX 1526"
    assert "Von woanders" in b.text("#stand-hinweis")
    assert stand.archive[1]["titel"] == "Von woanders"
    b.klick("#bearbeiten button.haupt")
    b.da("#meldung", "gespeichert")
    assert stand.rufe("PATCH", "/archive/1/angaben")[-1][3] == {
        "erwartet_sha256": "9" * 64, "aenderung": {"titel": "Meine Eingabe", "beschreibung": "Mein Text"}}


def test_datei_und_dubletten(b, stand):
    b.oeffnen("#/diskette/1")
    b.klick("main tbody a")
    b.da("#vorschau pre", "Erste Zeile")
    assert SKRIPT in b.text("#vorschau")
    b.da("main tbody", "ANDERE.TXT")
    b.foto("datei_hell")
    b.klick("#als-hex")
    b.da("#vorschau pre", "000000  C3 00 01")
    assert "gekürzt" in b.text("#vorschau")
    b.klick("#fassungen")
    b.da("main li", "3 Fundorte")
    b.da(".fundstellen a", "Zweite Scheibe")
    b.foto("fassungen_hell")
    b.js("history.back()")
    b.da("h1", "Grundsoftware")
    b.klick("nav a", "Dubletten")
    b.da("h3", "gleiche Dateien")
    b.klick("#art-datei")
    b.klick("main li a.dateiname")
    b.da("h1", "Gleicher Inhalt")
    assert b.js("location.hash") == "#/inhalt/" + SHA
    b.da("main tbody", "Zweite Scheibe")


def test_diskette_ohne_abbild(b, stand):
    stand.archive[2]["abbilder"] = []
    b.oeffnen("#/diskette/2")
    b.da("main .leiste", "Ohne Abbild")
    assert b.js("document.querySelector('#neu-auslesen, #probelauf, #oeffnen') === null")


def test_pflege_viele_in_haeppchen(b, stand):
    stand.weitere = 21
    stand.sammelfehler = {30: "Archiv ist schreibgeschützt"}
    b.oeffnen("#/pflege")
    b.klick("#alle")
    b.da("#auswahlzahl", "23 Disketten")
    b.klick("#sammel summary")
    b.tippe("input[name=ort]", "Fach 7")
    b.klick("#sammel-speichern")
    b.da("#sammel-ergebnis", "22 Disketten geändert")
    b.da("#sammel-ergebnis li", "Weitere 30: Archiv ist schreibgeschützt")
    teile = [a[3]["archive"] for a in stand.rufe("POST", "/archive/angaben")]
    assert [len(t) for t in teile] == [10, 10, 3]
    assert sorted(sum(teile, [])) == [1, 2, *range(10, 31)]


def test_pflege_mehrfachauswahl(b, stand):
    b.oeffnen("#/pflege")
    b.da("input[type=checkbox][value='1']")
    assert b.js("document.querySelector('#sammel-probelauf').disabled")
    b.klick("input[type=checkbox][value='1']")
    b.klick("input[type=checkbox][value='2']")
    b.da("#auswahlzahl", "2 Disketten")
    b.klick("#sammel summary")
    b.tippe("input[name=ort]", "Fach 7")
    b.klick("#sammel-speichern")
    b.da("#sammel-ergebnis", "2 Disketten geändert")
    assert stand.rufe("POST", "/archive/angaben")[0][3] == {"archive": [1, 2], "aenderung": {"ort": "Fach 7"}}
    b.da("#auswahlzahl", "2 Disketten")
    b.tippe("input[name=schlagworte_dazu]", "neu, alt")
    stand.sammelfehler = {2: "Archiv ist schreibgeschützt"}
    b.klick("#sammel-speichern")
    b.da("#sammel-ergebnis", "1 Diskette geändert")
    b.da("#sammel-ergebnis li", "Zweite Scheibe: Archiv ist schreibgeschützt")
    assert b.js("document.querySelector('input[name=schlagworte_dazu]').value") == "neu, alt"
    stand.sammelfehler = {}
    b.klick("#sammel-speichern")
    b.warte("document.querySelector('input[name=schlagworte_dazu]').value === ''")
    assert stand.rufe("POST", "/archive/angaben")[-1][3] == {
        "archive": [1, 2], "aenderung": {"schlagworte_dazu": ["neu", "alt"]}}
    b.foto("pflege_hell")
    b.klick("#sammel-probelauf")
    b.da(".auftrag", "Probelauf")
    assert stand.rufe("POST", "/auftraege")[0][3] == {
        "art": "neu_auslesen", "angaben": {"archive": [1, 2], "probelauf": True}}
    b.oeffnen("#/pflege?art=fehler")
    b.da(".auszug", "CRC")
    b.oeffnen("#/pflege?art=veraltet")
    b.da(".leer", "nichts zu tun")


def test_auftraege_und_rueckfragen(b, stand):
    b.oeffnen("#/auftraege")
    b.da("#eingang label", "alt.img")
    b.da(".leer", "Noch keine Aufträge")
    b.klick("#abbild-form button.haupt")
    b.da("#abbild-form .fehler", "mindestens ein Abbild")
    b.klick("input[value='alt.img']")
    b.tippe("#abbild-beschriftung", "Kasten 1")
    b.klick("#abbild-form button.haupt")
    b.da(".auftrag", "Abbild archivieren")
    assert stand.rufe("POST", "/auftraege")[0][3] == {
        "art": "abbild_archivieren", "angaben": {"dateien": ["alt.img"], "beschriftung": "Kasten 1"}}
    b.klick(".auftrag .abbrechen")
    b.da(".auftrag", "abgebrochen")

    b.tippe("#disk-beschriftung", "Reihe A")
    b.klick("#reihe")
    b.tippe("#reihe-anzahl", "3")
    b.klick("#disk-form button.haupt")
    b.da("#auftrag-2", "Diskette archivieren")
    assert stand.auftraege[0]["angaben"] == {"beschriftung": "Reihe A", "reihe": {"anzahl": 3, "start": 1}}

    def frage(f, **anders):
        stand.auftraege[0].update(zustand="rueckfrage", frage=f, **anders)
        stand.melden("auftrag", stand.auftraege[0])

    def antwort(knopf):
        n = len(stand.rufe("POST", "/auftraege/2/antwort"))
        b.klick("#auftrag-2 .frage button", knopf)
        b.warte("!document.querySelector('#auftrag-2 .frage')")
        return stand.rufe("POST", "/auftraege/2/antwort")[n][3]

    frage({"art": "einlegen", "nr": 1, "beschriftung": "Reihe A 1"}, anteil=0.25)
    b.da("#auftrag-2 .frage", "Diskette 1 einlegen")
    b.tippe(".frage-beschriftung", "Eigener Name")
    stand.melden("auftrag", stand.auftraege[0])  # dieselbe Frage: Eingabe bleibt
    stand.melden("auftrag", dict(stand.auftraege[0], meldung="wartet auf Diskette"))
    b.da("#auftrag-2", "wartet auf Diskette")
    assert b.js("document.querySelector('.frage-beschriftung').value") == "Eigener Name"
    b.foto("auftraege_hell")
    assert antwort("Weiter") == {"weiter": True, "beschriftung": "Eigener Name"}
    frage({"art": "lesefehler", "nr": 2, "text": "Spur 3 " + BOESE})
    b.da("#auftrag-2 .frage", "Spur 3")
    assert antwort("Wiederholen") == {"wiederholen": True}
    frage({"art": "lesefehler", "nr": 2, "text": "x"})
    assert antwort("Überspringen") == {"ueberspringen": True}
    frage({"art": "einlegen", "nr": 3, "beschriftung": ""})
    assert antwort("Reihe beenden") == {"ende": True}
    frage({"art": "verlust", "archiv": 1, "vergleich": {
        "geaendert": True, "verlust": True, "format": ["a", "b"], "dateisystem": ["cpa_auto", ""],
        "dateien": {"neu": [], "fehlt": [BOESE], "anders": []}, "hinweise": []}})
    b.da("#auftrag-2 .frage", "Fehlende Dateien (1)")
    assert antwort("Altes Archiv behalten") == {"uebernehmen": False}

    # Abriss des Ereignisstroms: neu verbinden und den Verlauf nachladen.
    vorher = stand.sse_verbindungen
    stand.auftraege[0].update(zustand="fertig", anteil=1, ergebnis={
        "archive": [{"pfad": "x.zip", "sha256": SHA, "angaben_fehler": "Titel " + BOESE}],
        "fehlschlaege": [{"nr": 2, "text": "nicht lesbar " + SKRIPT}], "uebersprungen": [3]})
    for q in list(stand.sse):
        q.put(None)
    b.da("#auftrag-2 .marke-klein", "fertig, mit Fehlern")
    assert "nicht lesbar" in b.text("#auftrag-2 .fehler") and "Titel" in b.text("#auftrag-2 .fehler")
    b.klick("#auftrag-2 .ergebnis summary")
    b.da("#auftrag-2 .ergebnis li", "x.zip")
    assert stand.sse_verbindungen > vorher
    b.klick("#auftrag-2 details:last-child summary")
    b.groesse(360, 800)
    b.foto("auftraege_360")
    assert b.js("document.documentElement.scrollWidth <= 360")


def test_ergebnis_neu_auslesen(b, stand):
    stand.auftraege = [auftrag(1, "neu_auslesen", {"archive": [1, 2], "probelauf": True}, zustand="fertig",
                               ergebnis={"vergleiche": [{"id": 1, "pfad": "ordner/disk1.zip", "vergleich": {
                                   "geaendert": True, "uebernommen": False, "verlust": False,
                                   "format": ["alt", "neu"], "dateisystem": ["cpa_auto", "cpa_auto"],
                                   "dateien": {"neu": ["NEU.COM"], "fehlt": [], "anders": []}, "hinweise": []}}],
                                   "fehlschlaege": [{"id": 2, "text": "Archiv gesperrt"}]})]
    b.oeffnen("#/auftraege")
    b.da("#auftrag-1 .marke-klein", "fertig, mit Fehlern")
    assert "Archiv gesperrt" in b.text("#auftrag-1 .fehler")
    b.klick("#auftrag-1 .ergebnis summary")
    b.da("#auftrag-1 .ergebnis li", "NEU.COM")
    b.klick("#auftrag-1 .ergebnis h3 a")
    b.warte("location.hash === '#/diskette/1'")


def test_titel_heisst_diskkatalog(b):
    b.oeffnen("#/suche")
    assert b.js("document.title") == "Suche – DiskKatalog"
    assert b.text(".marke").strip() == "DiskKatalog"


def test_ohne_greaseweazle_und_hochladen(b, stand, tmp_path):
    stand.greaseweazle = False
    b.oeffnen("#/auftraege")
    b.da("#diskette", "Kein Greaseweazle")
    assert b.js("document.querySelector('#disk-form')") is None
    quelle = tmp_path / "neu ä.img"
    quelle.write_bytes(b"\x00\x01\x02")
    knoten = b.befehl("Runtime.evaluate", expression="document.querySelector('#hochladen')")
    b.befehl("DOM.setFileInputFiles", files=[str(quelle)], objectId=knoten["result"]["objectId"])
    b.da("#meldung", "Hochgeladen")
    ruf = stand.rufe("POST", "/eingang")[0]
    assert ruf[2]["name"] == ["neu ä.img"] and ruf[3] == b"\x00\x01\x02"
    assert ruf[4] == "application/octet-stream"


def test_hinweise_und_export(b, stand):
    stand.letzter = {"rueckfrage": 7, "ordner_fehlt": True}
    b.oeffnen("#/export")
    b.da("#hinweise", "Archivordner ist nicht erreichbar")
    stand.letzter = {"rueckfrage": 7, "ordner_fehlt": False}
    b.klick("#abgleichen")
    b.warte("!document.querySelector('#hinweise').textContent.includes('nicht erreichbar')")
    # Eine Statusabfrage mit gleichem Ergebnis darf den Knopf nicht austauschen (Klick ginge verloren).
    b.js("document.querySelector('#loeschen-bestaetigen').dataset.probe = '1'")
    b.js("document.querySelector('#stand').textContent = 'warten'")
    b.klick("#abgleichen")
    b.warte("document.querySelector('#stand').textContent !== 'warten'")   # Antwort verarbeitet
    assert b.js("document.querySelector('#loeschen-bestaetigen').dataset.probe") == "1"
    b.klick("#loeschen-bestaetigen")
    b.warte("!document.querySelector('#hinweise').textContent")
    assert stand.rufe("POST", "/index/abgleich")[-1][3] == {"loeschen_bestaetigt": True}
    b.da("#export-vorschau dt", "ausgelassen, weil privat")
    b.klick("#uebergangen summary")
    b.da("#uebergangen li", "onerror")
    b.klick("#export-erzeugen")
    b.da("#export-ergebnis a", "Herunterladen")
    assert b.js("document.querySelector('#export-ergebnis a').getAttribute('href')") == \
        "/api/v1/export/diskkatalog_test_2026-12-29.zip"


def test_ohne_anmeldung(b, stand):
    stand.angemeldet = False
    b.oeffnen("#/suche")
    b.da("main h1", "Bitte über das Programm öffnen")
    b.klick("nav a", "Pflege")
    b.warte("location.hash === '#/pflege'")
    b.da("main h1", "Bitte über das Programm öffnen")
