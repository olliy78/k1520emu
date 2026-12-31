"""Der HTTP-Dienst von DiskKatalog (Entwurf 54 §7, 54a §3.7).

Nur ``127.0.0.1``.  Weil jede Webseite im Browser Anfragen dorthin schicken kann, prueft jede
Anfrage ``Host`` (DNS-Rebinding), schreibende zusaetzlich ``Origin``/``Sec-Fetch-Site``, und
``/api/`` verlangt das Sitzungscookie aus dem Einmalschluessel des Startlinks.
"""

from __future__ import annotations

import hmac
import io
import json
import logging
import os
import queue
import secrets
import select
import socket
import socketserver
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, quote, unquote

from app.diskkatalog.modelle import SammlungFehler
from .router import Anfrage, Antwort, HttpFehler, Router, ungueltig

_log = logging.getLogger(__name__)

GRENZE_JSON = 1 << 20
GRENZE_ROH = 64 << 20
SCHLUESSEL_GUELTIG = 300.0
SCHLUESSEL_MAX = 100
ZUGANG_KOPF = "X-DiskKatalog-Zugang"

_STATUS = {"anfrage_ungueltig": 400, "anmeldung": 401, "herkunft": 403, "nicht_gefunden": 404,
           "veraltet": 409, "zu_gross": 413, "intern": 500}

_CSP = ("default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; "
        "connect-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'")

# Fest statt ``mimetypes``: die Windows-Registry liefert dort gern text/plain fuer .js.
_TYPEN = {
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".ico": "image/x-icon",
    ".json": "application/json; charset=utf-8",
    ".yaml": "application/yaml; charset=utf-8",
}

_GERAETE = {"con", "prn", "aux", "nul"} | {f"{n}{i}" for n in ("com", "lpt") for i in range(10)}

_SCHREIBEND = ("POST", "PUT", "PATCH", "DELETE")

_WEITER = ('<!doctype html><meta charset="utf-8"><meta http-equiv="refresh" content="0; url=/">'
           '<title>DiskKatalog</title><a href="/">Weiter zu DiskKatalog</a>')

_VERBRAUCHT = ('<!doctype html><meta charset="utf-8"><title>DiskKatalog</title>'
               '<p>Dieser Startlink ist verbraucht oder abgelaufen. Bitte DiskKatalog erneut '
               'aus dem Programm öffnen.</p>')


def _gleich(a: str, b: str) -> bool:
    return hmac.compare_digest(a.encode("utf-8", "replace"), b.encode("utf-8", "replace"))


def _disposition(name, anhang: bool) -> str:
    """``Content-Disposition`` nach RFC 5987; der Name stammt womoeglich von der Diskette."""
    art = "attachment" if anhang else "inline"
    if name is None:
        return art
    rein = "".join(c for c in name.encode("utf-8", "replace").decode("utf-8")
                   if c >= " " and not "\x7f" <= c <= "\x9f") or "datei"
    ersatz = "".join(c if " " <= c <= "~" and c not in '"\\/%' else "_" for c in rein)
    return f"{art}; filename=\"{ersatz}\"; filename*=UTF-8''{quote(rein, safe='')}"


class _Koerper:
    """Liest hoechstens die angekuendigte Laenge aus der Verbindung."""

    def __init__(self, strom, laenge: int):
        self._strom = strom
        self.rest = laenge

    def read(self, n: int = -1) -> bytes:
        if n is None or n < 0 or n > self.rest:
            n = self.rest
        stuecke = []
        while n:
            stueck = self._strom.read(min(n, 1 << 16))
            if not stueck:
                raise ungueltig("Der Inhalt ist kürzer als angekündigt.")
            stuecke.append(stueck)
            n -= len(stueck)
            self.rest -= len(stueck)
        return b"".join(stuecke)


class _Empfang(io.RawIOBase):
    """Lesen in kurzen Wartescheiben, damit ``stop()`` auch ruhende Verbindungen beendet.

    Unter Windows weckt ``shutdown()`` einen Faden nicht, der auf eine Anfrage wartet.
    """

    def __init__(self, sock, ende: threading.Event, frist: float):
        self._sock, self._ende, self._frist = sock, ende, frist
        self._abgelaufen = False

    def readable(self) -> bool:
        return True

    def readinto(self, puffer) -> int:
        if self._abgelaufen:
            raise OSError("Zeitgrenze ist abgelaufen")
        bis = time.monotonic() + self._frist
        while True:
            rest = bis - time.monotonic()
            if select.select([self._sock], [], [], max(0.0, min(0.2, rest)))[0]:
                return self._sock.recv_into(puffer)
            if self._ende.is_set():
                return 0
            if rest <= 0:
                self._abgelaufen = True
                raise TimeoutError("timed out")


class _Server(ThreadingHTTPServer):
    daemon_threads = True
    block_on_close = False
    # Unter Windows duerfte man mit SO_REUSEADDR einen fremden Lauscher kapern.
    allow_reuse_address = os.name != "nt"

    def __init__(self, adresse, klasse, dienst):
        self.dienst = dienst
        self.offen = {}                       # Socket -> Faden
        self.offen_sperre = threading.Lock()
        self.lesen_ende = threading.Event()   # gesetzt von HttpDienst.stop()
        super().__init__(adresse, klasse)

    def server_bind(self):
        if os.name == "nt" and hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        # Nicht HTTPServer.server_bind: dessen getfqdn() kann auf DNS warten.
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]

    def process_request_thread(self, request, client_address):
        with self.offen_sperre:
            self.offen[request] = threading.current_thread()
        try:
            super().process_request_thread(request, client_address)
        finally:
            with self.offen_sperre:
                self.offen.pop(request, None)

    def handle_error(self, request, client_address):
        _log.debug("Verbindung abgebrochen: %s", sys.exc_info()[1])


class _Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "DiskKatalog"
    sys_version = ""

    def setup(self):
        self.timeout = self.server.dienst.zeitgrenze
        super().setup()
        self.rfile.close()
        self.rfile = io.BufferedReader(
            _Empfang(self.connection, self.server.lesen_ende, self.timeout))

    def version_string(self):
        return self.server_version

    def log_message(self, format, *args):     # noqa: A002 - nie auf stderr, nie den Schluessel
        pass

    def send_error(self, code, message=None, explain=None):
        """Fehler aus dem Zerlegen der Anfrage (kaputte Zeile, unbekannte Methode)."""
        self.close_connection = True
        self._koerper = None
        self._gesendet = False
        try:
            self._fehler(code, "anfrage_ungueltig", "Ungültige Anfrage.")
        except OSError:
            pass

    def handle_one_request(self):
        try:
            super().handle_one_request()
        except OSError:                       # Leser weg oder Zeitgrenze
            self.close_connection = True

    # --- Senden -----------------------------------------------------------

    def _kopf(self, status, felder, laenge=None):
        self._gesendet = True
        self.send_response(status)
        alle = {"Content-Security-Policy": _CSP, "X-Content-Type-Options": "nosniff",
                "Referrer-Policy": "no-referrer", "Cache-Control": "no-store"}
        alle.update(felder)
        if laenge is not None:
            alle["Content-Length"] = str(laenge)
        if self.close_connection:
            alle["Connection"] = "close"
        for name, wert in alle.items():
            self.send_header(name, wert)
        self.end_headers()

    def _senden(self, status, typ, daten: bytes, felder=None):
        alle = {"Content-Type": typ}
        alle.update(felder or {})
        self._kopf(status, alle, len(daten))
        if self.command != "HEAD":
            self.wfile.write(daten)

    def _fehler(self, status, kennung, text):
        a = Antwort.json({"fehler": {"kennung": kennung, "text": text}}, status)
        self._senden(status, a.typ, a.daten)

    def _antworten(self, a: Antwort):
        if a.art == "ereignisse":
            self._ereignisse()
            return
        felder = dict(a.kopf)
        if a.art == "leer":
            self._kopf(a.status, felder)
            return
        felder["Content-Type"] = a.typ
        if a.name is not None:
            felder["Content-Disposition"] = _disposition(a.name, a.anhang)
        if a.art == "datei":
            self._datei_senden(a.status, a.pfad, felder)
        else:
            self._senden(a.status, a.typ, a.daten, felder)

    def _datei_senden(self, status, pfad, felder):
        try:
            f = open(pfad, "rb")
        except OSError:
            raise HttpFehler(404, "nicht_gefunden", "Die Datei ist nicht mehr da.") from None
        with f:
            rest = os.fstat(f.fileno()).st_size
            self._kopf(status, felder, rest)
            if self.command == "HEAD":
                return
            while rest:
                stueck = f.read(min(rest, 1 << 16))
                if not stueck:                # geschrumpft: die Laenge stimmt nicht mehr
                    self.close_connection = True
                    return
                self.wfile.write(stueck)
                rest -= len(stueck)

    def _ereignisse(self):
        dienst = self.server.dienst
        self.close_connection = True
        felder = {"Content-Type": "text/event-stream; charset=utf-8"}
        if self.command == "HEAD":
            self._kopf(200, felder)
            return
        # Erst abonnieren, dann antworten: wer die Kopfzeilen sieht, verpasst nichts mehr.
        q = dienst.ereignisse.abonnieren()
        with dienst.sperre:
            dienst.stroeme.append(q)
        try:
            self._kopf(200, felder)
            self.wfile.write(b": bereit\n\n")
            letzter = time.monotonic()
            while not dienst.ende.is_set():
                try:
                    ereignis = q.get(timeout=min(0.2, dienst.herzschlag))
                except queue.Empty:
                    ereignis = None
                if dienst.ende.is_set():
                    break
                if ereignis is not None:
                    name, daten = ereignis
                    name = name.replace("\r", "").replace("\n", "")
                    block = f"event: {name}\ndata: {json.dumps(daten)}\n\n"
                elif time.monotonic() - letzter >= dienst.herzschlag:
                    block = ": herzschlag\n\n"
                else:
                    block = ""
                if block:
                    self.wfile.write(block.encode("utf-8"))
                    letzter = time.monotonic()
                if (select.select([self.connection], [], [], 0)[0]
                        and not self.connection.recv(1, socket.MSG_PEEK)):
                    break                     # Leser hat aufgelegt
        finally:
            dienst.ereignisse.abmelden(q)
            with dienst.sperre:
                dienst.stroeme.remove(q)

    # --- Verteilen --------------------------------------------------------

    def _anfrage(self):
        self._koerper = None
        self._gesendet = False
        dienst = self.server.dienst
        pfad = self.path.split("?", 1)[0]
        status = 200
        try:
            try:
                self._verteilen(pfad)
            except HttpFehler as e:
                status = e.status
                self._fehlschlag(status, e.kennung, e.text)
            except SammlungFehler as e:
                status = _STATUS.get(e.kennung, 400)
                self._fehlschlag(status, e.kennung, e.text)
            except OSError as e:
                if isinstance(e, (ConnectionError, socket.timeout, TimeoutError)):
                    raise
                status = 500
                self._intern(pfad)
            except Exception:
                status = 500
                self._intern(pfad)
            self._rest_abholen(status)
        finally:
            if dienst.db is not None:
                dienst.db.faden_beenden()

    do_GET = do_HEAD = do_POST = do_PUT = do_PATCH = do_DELETE = do_OPTIONS = _anfrage

    def _intern(self, pfad):
        _log.exception("Fehler bei %s %s", self.command, pfad)
        self._fehlschlag(500, "intern", "Interner Fehler; Einzelheiten stehen im Protokoll.")

    def _fehlschlag(self, status, kennung, text):
        if self._gesendet:                    # mitten in der Antwort: nur noch auflegen
            self.close_connection = True
            return
        if status == 413:
            self.close_connection = True
        self._fehler(status, kennung, text)

    def _rest_abholen(self, status):
        """Nicht gelesenen Koerper verwerfen.

        Ein Schliessen mit ungelesenen Daten schickt RST, und der Leser verloere die Antwort.
        """
        koerper = self._koerper
        if koerper is None or not koerper.rest:
            return
        if status == 413 or koerper.rest > GRENZE_JSON:
            self.close_connection = True
        try:
            self.wfile.flush()
            if self.close_connection:
                self.connection.shutdown(socket.SHUT_WR)
            frist = time.monotonic() + 5.0
            rest = min(koerper.rest, 2 * GRENZE_ROH)
            while rest and time.monotonic() < frist:
                stueck = self.rfile.read1(min(rest, 1 << 16))
                if not stueck:
                    self.close_connection = True
                    return
                rest -= len(stueck)
            if rest:
                self.close_connection = True
        except OSError:
            self.close_connection = True

    def _laenge(self) -> int:
        if self.headers.get("Transfer-Encoding") is not None:
            self.close_connection = True
            raise ungueltig("Transfer-Encoding wird nicht unterstützt.")
        werte = {w.strip() for w in self.headers.get_all("Content-Length", [])}
        if not werte:
            if self.command in ("POST", "PUT", "PATCH"):
                self.close_connection = True
                raise HttpFehler(411, "anfrage_ungueltig", "Content-Length fehlt.")
            return 0
        wert = werte.pop()
        if werte or not (wert.isascii() and wert.isdigit()) or len(wert) > 18:
            self.close_connection = True
            raise ungueltig("Content-Length ist ungültig.")
        return int(wert)

    def _verteilen(self, pfad):
        dienst = self.server.dienst
        # Zuerst die Laenge: ohne sie laesst sich die Verbindung nicht weiterbenutzen.
        laenge = self._laenge()
        self._koerper = _Koerper(self.rfile, laenge)
        eigene = [f"{h}:{self.server.server_port}" for h in ("127.0.0.1", "localhost")]
        hosts = self.headers.get_all("Host", [])
        if len(hosts) != 1 or hosts[0].strip().lower() not in eigene:
            raise HttpFehler(403, "herkunft", "Unbekannter Host.")
        schreibend = self.command in _SCHREIBEND
        if schreibend:
            ursprung = self.headers.get("Origin")
            if ((ursprung is not None and ursprung.lower() not in [f"http://{e}" for e in eigene])
                    or self.headers.get("Sec-Fetch-Site", "").lower() == "cross-site"):
                raise HttpFehler(403, "herkunft", "Anfrage von fremder Herkunft.")
        if not pfad.startswith("/"):
            raise ungueltig("Ungültiger Pfad.")
        try:
            query = parse_qs(self.path.partition("?")[2], keep_blank_values=True,
                             max_num_fields=1000)
        except ValueError:
            raise ungueltig("Zu viele Parameter.") from None

        if pfad != "/api" and not pfad.startswith("/api/"):
            self._statisch(pfad, query)
            return

        if self.command == "POST" and pfad == "/api/v1/startlink":
            if not _gleich(self.headers.get(ZUGANG_KOPF, ""), dienst.zugang):
                raise HttpFehler(401, "anmeldung", "Nicht angemeldet.")
        elif not self._angemeldet():
            raise HttpFehler(401, "anmeldung", "Nicht angemeldet.")
        route, werte = dienst.router.finden(self.command, pfad)
        if schreibend:
            # Beide Typen loesen im Browser eine Vorabanfrage aus, die hier scheitert.
            typ = (self.headers.get("Content-Type") or "").split(";")[0].strip().lower()
            if typ not in ("application/json", "application/octet-stream"):
                raise ungueltig("Content-Type fehlt oder ist nicht erlaubt.")
            if laenge > (GRENZE_ROH if typ == "application/octet-stream" else GRENZE_JSON):
                raise HttpFehler(413, "zu_gross", "Die Anfrage ist zu groß.")
        elif laenge > GRENZE_JSON:
            raise HttpFehler(413, "zu_gross", "Die Anfrage ist zu groß.")
        anfrage = Anfrage(self.command, unquote(pfad), werte, query, self.headers,
                          self._koerper, laenge)
        antwort = route.funktion(anfrage)
        if not isinstance(antwort, Antwort):
            raise TypeError(f"Handler von {route.muster} lieferte keine Antwort")
        self._antworten(antwort)

    def _angemeldet(self) -> bool:
        name = self.server.dienst.cookie_name
        gefunden = False
        for kopf in self.headers.get_all("Cookie", []):
            for teil in kopf.split(";"):
                k, _, v = teil.strip().partition("=")
                if k == name and _gleich(v, self.server.dienst.sitzung):
                    gefunden = True
        return gefunden

    def _statisch(self, pfad, query):
        if self.command not in ("GET", "HEAD"):
            raise HttpFehler(405, "anfrage_ungueltig", "Diese Methode ist hier nicht erlaubt.")
        dienst = self.server.dienst
        if pfad == "/" and "schluessel" in query:
            self._anmelden(query["schluessel"][0])
            return
        datei = dienst.web_datei(pfad)
        if datei is None:
            raise HttpFehler(404, "nicht_gefunden", "Nicht gefunden.")
        stand = datei.stat()
        etag = f'"{stand.st_mtime_ns:x}-{stand.st_size:x}"'
        felder = {"Cache-Control": "no-cache", "ETag": etag}
        if etag in [t.strip() for t in self.headers.get("If-None-Match", "").split(",")]:
            self._kopf(304, felder)
            return
        felder["Content-Type"] = _TYPEN.get(datei.suffix.lower(), "application/octet-stream")
        self._datei_senden(200, datei, felder)

    def _anmelden(self, schluessel: str):
        dienst = self.server.dienst
        typ = _TYPEN[".html"]
        neu = self.command == "GET" and dienst.einloesen(schluessel)
        if not neu and not self._angemeldet():
            self._senden(401, typ, _VERBRAUCHT.encode("utf-8"))
            return
        felder = {}
        if neu:
            felder["Set-Cookie"] = (f"{dienst.cookie_name}={dienst.sitzung}; "
                                    "HttpOnly; SameSite=Strict; Path=/")
        # Keine 302: in einer von fremder Seite begonnenen Weiterleitungskette sendet der
        # Browser ein Strict-Cookie nicht mit.  Die Zwischenseite navigiert selbst.
        self._senden(200, typ, _WEITER.encode("utf-8"), felder)


class HttpDienst:
    """Lauscht auf ``127.0.0.1``; ``port=0`` waehlt einen freien Port.

    Der Dienst traegt ``POST /api/v1/startlink`` und ``GET /api/v1/ereignisse`` selbst in
    ``router`` ein.  ``zeitgrenze``, ``herzschlag`` und ``uhr`` sind zum Verstellen da.
    """

    def __init__(self, router: Router, *, web: Path, ereignisse, port: int = 0, db=None):
        self.router = router
        self.web = Path(web)
        self.ereignisse = ereignisse
        self.db = db
        self.zeitgrenze = 30.0
        self.herzschlag = 15.0
        self.uhr = time.monotonic
        self._wunschport = port
        self._server = None
        self._faden = None
        self._zugang = secrets.token_urlsafe(32)
        self.sitzung = secrets.token_urlsafe(32)
        self._schluessel = {}                 # Einmalschluessel -> Ablauf
        self.sperre = threading.Lock()
        self.stroeme = []
        self.ende = threading.Event()
        self._eigene_routen()

    def _eigene_routen(self):
        vorhanden = {(r.methode, r.muster) for r in self.router.routen}
        if ("POST", "/api/v1/startlink") in vorhanden:
            raise ValueError("Der Router gehört schon zu einem anderen HttpDienst.")
        self.router.route("POST", "/api/v1/startlink", kurz="Neuen Startlink erzeugen")(
            lambda anfrage: Antwort.json({"adresse": self.startlink()}))
        self.router.route("GET", "/api/v1/ereignisse", kurz="Ereignisstrom (SSE)")(
            lambda anfrage: Antwort(art="ereignisse"))

    @property
    def port(self) -> int:
        return self._server.server_port if self._server else self._wunschport

    @property
    def zugang(self) -> str:
        return self._zugang

    @property
    def cookie_name(self) -> str:
        # Cookies gelten hostweit, nicht portweit: zwei Instanzen duerfen sich nicht verdraengen.
        return f"diskkatalog_{self.port}"

    def startlink(self) -> str:
        if self._server is None:
            raise RuntimeError("HttpDienst laeuft nicht")
        schluessel = secrets.token_urlsafe(32)
        jetzt = self.uhr()
        with self.sperre:
            for alt in [k for k, ablauf in self._schluessel.items() if ablauf <= jetzt]:
                del self._schluessel[alt]
            while len(self._schluessel) >= SCHLUESSEL_MAX:
                del self._schluessel[next(iter(self._schluessel))]
            self._schluessel[schluessel] = jetzt + SCHLUESSEL_GUELTIG
        return f"http://127.0.0.1:{self.port}/?schluessel={schluessel}"

    def einloesen(self, schluessel: str) -> bool:
        with self.sperre:
            for k, ablauf in list(self._schluessel.items()):
                if _gleich(k, schluessel):
                    del self._schluessel[k]
                    return self.uhr() < ablauf
        return False

    def web_datei(self, roh_pfad: str):
        """Datei unter ``web`` zum (kodierten) URL-Pfad oder ``None``."""
        if roh_pfad == "/":
            roh_pfad = "/index.html"
        try:
            teile = [unquote(t, errors="strict") for t in roh_pfad[1:].split("/")]
        except UnicodeDecodeError:
            return None
        for t in teile:
            if (not t or t.startswith(".") or t.endswith((".", " "))
                    or any(c in "/\\:" or c < " " for c in t)
                    or t.split(".")[0].lower() in _GERAETE):
                return None
        try:
            wurzel = self.web.resolve()
            ziel = wurzel.joinpath(*teile).resolve()
            ziel.relative_to(wurzel)          # Verknuepfungen, die hinausfuehren
            return ziel if ziel.is_file() else None
        except (OSError, ValueError, RuntimeError):
            return None

    def start(self) -> None:
        if self._server is not None:
            return
        self.ende.clear()
        self._server = _Server(("127.0.0.1", self._wunschport), _Handler, self)
        self._faden = threading.Thread(target=self._server.serve_forever,
                                       kwargs={"poll_interval": 0.1},
                                       name="diskkatalog-http", daemon=True)
        self._faden.start()

    def stop(self) -> None:
        server = self._server
        if server is None:
            return
        self.ende.set()
        server.shutdown()
        server.server_close()
        self._faden.join(5)
        with self.sperre:
            for q in self.stroeme:
                try:
                    q.put_nowait(None)        # weckt den wartenden Strom sofort
                except queue.Full:
                    pass
        # Erst nur das Lesen beenden (laufende Antworten gehen noch hinaus), dann hart.
        server.lesen_ende.set()
        for richtung, frist in ((socket.SHUT_RD, 2.0), (socket.SHUT_RDWR, 2.0)):
            with server.offen_sperre:
                offen = list(server.offen.items())
            for sock, _ in offen:
                try:
                    sock.shutdown(richtung)
                except OSError:
                    pass
            ende = time.monotonic() + frist
            for _, faden in offen:
                faden.join(max(0.0, ende - time.monotonic()))
        with self.sperre:
            self._schluessel.clear()
        self._server = None
        self._faden = None
