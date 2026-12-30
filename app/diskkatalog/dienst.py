"""Der Dienst von DiskKatalog: Datenbank, Abgleich, Auftraege und HTTP zusammen.

Entwurf doc/design/54_diskkatalog.md §5-§9.  Je Datenbank laeuft hoechstens ein Dienst; wer
schon laeuft, ist ueber die Datei ``<datenbank>.instanz`` zu finden.
"""

from __future__ import annotations

import copy
import http.client
import json
import logging
import os
import tempfile
import threading
from pathlib import Path
from typing import Optional

from app import version
from app.diskkatalog import abfrage
from app.diskkatalog.auftraege import Auftraege
from app.diskkatalog.datenbank import Datenbank
from app.diskkatalog.ereignisse import Ereignisse
from app.diskkatalog.http import api
from app.diskkatalog.http.router import Router
from app.diskkatalog.http.server import ZUGANG_KOPF, HttpDienst
from app.diskkatalog.index import Abgleich, Ueberwacher
from app.diskkatalog.konfig import Konfig, datenbank_pfad
from app.diskkatalog.modelle import SammlungFehler

log = logging.getLogger(__name__)

WEB_VORGABE = Path(__file__).with_name("web")
#: So viele Folgeports werden probiert, bevor das System einen aussucht.
PORT_VERSUCHE = 20
#: Zeitgrenze der Frage an eine schon laufende Instanz (Sekunden).
ANFRAGE_FRIST = 2.0


def _neben(datenbank: Path, endung: str) -> Path:
    return datenbank.with_name(datenbank.name + endung)


def _ordner_schluessel(ordner: str) -> str:
    return os.path.normcase(os.path.abspath(os.path.expanduser(ordner)))


class Instanzsperre:
    """Betriebssystemsperre auf ``<datenbank>.sperre``; endet spaetestens mit dem Prozess."""

    def __init__(self, datenbank: Path):
        self.pfad = _neben(Path(datenbank), ".sperre")
        self._datei = None

    def nehmen(self) -> bool:
        self.pfad.parent.mkdir(parents=True, exist_ok=True)
        datei = open(self.pfad, "a+b")
        try:
            if os.name == "nt":
                import msvcrt

                datei.seek(0)
                msvcrt.locking(datei.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl

                fcntl.flock(datei.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            datei.close()
            return False
        self._datei = datei
        return True

    def loesen(self) -> None:
        # Die Datei bleibt liegen: sie zu loeschen oeffnete ein Fenster fuer zwei Sperren.
        if self._datei is None:
            return
        try:
            if os.name == "nt":
                import msvcrt

                self._datei.seek(0)
                msvcrt.locking(self._datei.fileno(), msvcrt.LK_UNLCK, 1)
        except OSError:
            pass
        self._datei.close()
        self._datei = None


def laufende_instanz(konfig: Konfig) -> Optional[str]:
    """Startlink des schon laufenden Dienstes derselben Datenbank, sonst ``None``.

    Geprueft wird durch eine echte Anfrage: eine PID sagt nach einem Absturz nichts.
    """
    datei = _neben(datenbank_pfad(konfig), ".instanz")
    try:
        daten = json.loads(datei.read_text(encoding="utf-8"))
        port, zugang = int(daten["port"]), str(daten["zugang"])
        con = http.client.HTTPConnection("127.0.0.1", port, timeout=ANFRAGE_FRIST)
        try:
            con.request("POST", "/api/v1/startlink", body=b"{}",
                        headers={ZUGANG_KOPF: zugang, "Content-Type": "application/json"})
            antwort = con.getresponse()
            roh = antwort.read(1 << 16)
        finally:
            con.close()
        if antwort.status != 200:
            return None
        adresse = json.loads(roh)["adresse"]
    except (OSError, ValueError, KeyError, TypeError, OverflowError, http.client.HTTPException):
        return None
    if isinstance(adresse, str) and adresse.startswith(f"http://127.0.0.1:{port}/"):
        return adresse
    return None


def index_zuordnen(db: Datenbank, ordner: str) -> list:
    """Den Index an ``ordner`` binden; gehoerte er zu einem anderen, wird er geleert.

    ``archiv.pfad`` ist relativ: ohne das zeigte ein alter Eintrag auf eine fremde Datei.
    Ein leerer ``ordner`` laesst alles stehen.  Liefert ``[True]``, wenn geleert wurde.
    """
    if not ordner:
        return []
    marke = _neben(db.pfad, ".ordner")
    neu = _ordner_schluessel(ordner)
    try:
        alt = marke.read_text(encoding="utf-8")
    except (OSError, UnicodeError):
        alt = ""
    if alt == neu:
        return []
    geleert = []
    if db.lesen().execute("SELECT 1 FROM archiv LIMIT 1").fetchone():
        # Ueber den Abgleich, weil nur er die Archivtabellen und Suchindizes schreibt.
        with tempfile.TemporaryDirectory(prefix="diskkatalog-") as leer:
            Abgleich(db, leer, Ereignisse()).lauf(loeschen_bestaetigt=True)
        geleert = [True]
    marke.write_text(neu, encoding="utf-8")
    return geleert


class Dienst:
    """``start()`` / ``stop()``; dazwischen ``adresse``, ``startlink()``, ``status()``.

    ``ereignisse`` gibt es schon vor dem Start; ``db``, ``abgleich``, ``ueberwacher`` und
    ``auftraege`` erst danach.  Ohne Archivordner bleiben ``abgleich``/``ueberwacher`` ``None``.
    """

    def __init__(self, konfig: Konfig, *, web=None):
        self.konfig = copy.deepcopy(konfig)
        self.web = Path(web) if web else WEB_VORGABE
        self.ereignisse = Ereignisse()
        self.db: Optional[Datenbank] = None
        self.abgleich: Optional[Abgleich] = None
        self.ueberwacher: Optional[Ueberwacher] = None
        self.auftraege: Optional[Auftraege] = None
        self.http: Optional[HttpDienst] = None
        #: Haelt Schreiben in Archive und das Anlegen von Auftraegen auseinander.
        self.schreibsperre = threading.RLock()
        self._sperre: Optional[Instanzsperre] = None
        self._nachzieher: Optional[threading.Thread] = None
        self._nachzieh_ende = threading.Event()

    # ── Start und Ende ──────────────────────────────────────────────────────

    def start(self) -> None:
        if self.http is not None:
            return
        pfad = datenbank_pfad(self.konfig)
        sperre = Instanzsperre(pfad)
        if not sperre.nehmen():
            raise SammlungFehler("laeuft_schon", "DiskKatalog läuft schon.")
        self._sperre = sperre
        try:
            self.db = Datenbank(pfad)
            self.auftraege = Auftraege(
                self.db, api.BereinigteEreignisse(self), archiv_ordner=self._leerziel(),
                eingang_ordner=None, nach_archiv=self._nach_archiv,
                laufwerk=self.konfig.laufwerk)
            self._auftraege_einstellen()
            index_zuordnen_und_abbrechen(self)
            self._abgleich_starten()
            self.auftraege_starten()
            self._http_starten()
            self._instanz_schreiben()
        except BaseException:
            self._abbauen()
            raise

    def stop(self) -> None:
        self._abbauen()

    def _abbauen(self) -> None:
        if self.http is not None:
            self.http.stop()
            self.http = None
            _neben(self.db.pfad, ".instanz").unlink(missing_ok=True)
        if self.auftraege is not None:
            self.auftraege.stop()
            self.auftraege = None
        self._abgleich_stoppen()
        if self.db is not None:
            self.db.schliessen()
            self.db = None
        if self._sperre is not None:
            self._sperre.loesen()
            self._sperre = None

    def _http_starten(self) -> None:
        wunsch = self.konfig.port
        ports = [wunsch]
        if wunsch:
            ports += [p for p in range(wunsch + 1, wunsch + 1 + PORT_VERSUCHE) if p < 65536] + [0]
        for i, port in enumerate(ports):
            router = Router()
            dienst = HttpDienst(router, web=self.web, ereignisse=self.ereignisse, port=port,
                                db=self.db)
            api.eintragen(router, self)
            try:
                dienst.start()
            except OSError as e:
                if i + 1 == len(ports):
                    raise SammlungFehler("port", f"Kein Port frei: {e.strerror}") from e
                log.warning("Port %s ist belegt, versuche den naechsten", port)
                continue
            self.http = dienst
            return

    def _instanz_schreiben(self) -> None:
        ziel = _neben(self.db.pfad, ".instanz")
        nr, neben = tempfile.mkstemp(prefix=ziel.name + ".", suffix=".part", dir=str(ziel.parent))
        try:                                        # mkstemp legt 0600 an
            with os.fdopen(nr, "w", encoding="utf-8") as f:
                json.dump({"port": self.http.port, "pid": os.getpid(),
                           "zugang": self.http.zugang}, f)
            os.replace(neben, ziel)
        finally:
            if os.path.exists(neben):
                os.unlink(neben)

    # ── Abgleich und Auftraege ──────────────────────────────────────────────

    @property
    def archiv_ordner(self) -> str:
        roh = self.konfig.archiv_ordner
        return os.path.abspath(os.path.expanduser(roh)) if roh else ""

    @property
    def eingang_ordner(self) -> str:
        roh = self.konfig.eingang_ordner
        return os.path.abspath(os.path.expanduser(roh)) if roh else ""

    def _leerziel(self) -> Path:
        """Platzhalter, solange kein Archivordner eingestellt ist (nie benutzt)."""
        return _neben(datenbank_pfad(self.konfig), ".kein-ordner")

    def _auftraege_einstellen(self) -> None:
        a = self.auftraege
        a.archiv_ordner = Path(self.archiv_ordner) if self.archiv_ordner else self._leerziel()
        a.eingang_ordner = Path(self.eingang_ordner) if self.eingang_ordner else None
        a.laufwerk = dict(self.konfig.laufwerk)

    def auftraege_starten(self) -> None:
        """Nur mit erreichbarem Archivordner: sonst legten wartende Auftraege ihn neu an."""
        if self.archiv_ordner and os.path.isdir(self.archiv_ordner):
            self.auftraege.start()

    def _nach_archiv(self, rel: str) -> None:
        abgleich = self.abgleich
        if abgleich is not None:
            abgleich.aufnehmen(rel)

    def _abgleich_starten(self) -> None:
        if not self.archiv_ordner:
            return
        self.abgleich = Abgleich(self.db, self.archiv_ordner, self.ereignisse,
                                 unterordner=self.konfig.unterordner,
                                 volltext=self.konfig.volltext)
        self.ueberwacher = Ueberwacher(self.abgleich, self.konfig.intervall)
        self.ueberwacher.start()
        if self.konfig.volltext:
            self._nachzieh_ende = threading.Event()
            self._nachzieher = threading.Thread(
                target=self._texte_nachziehen, args=(self.abgleich, self._nachzieh_ende),
                name="diskkatalog-volltext", daemon=True)
            self._nachzieher.start()

    def _abgleich_stoppen(self) -> None:
        self._nachzieh_ende.set()
        if self._nachzieher is not None:
            self._nachzieher.join(30)
            self._nachzieher = None
        if self.ueberwacher is not None:
            self.ueberwacher.stop()
            self.ueberwacher = None
        self.abgleich = None

    def _texte_nachziehen(self, abgleich: Abgleich, ende: threading.Event) -> None:
        """Ohne Volltext gelesene Archive noch einmal lesen.

        Der Abgleich oeffnet unveraenderte Dateien nicht; gesucht wird nach Texten ohne
        Suchzeile, damit ein abgebrochener Durchgang beim naechsten Start weitergeht.
        """
        try:
            pfade = [r[0] for r in abgleich.db.lesen().execute(
                "SELECT DISTINCT a.pfad FROM archiv a JOIN datei d ON d.archiv_id=a.id "
                "JOIN inhalt i ON i.id=d.inhalt_id WHERE a.zustand='ok' AND i.art='text' "
                "AND i.id NOT IN (SELECT rowid FROM fts_text)")]
            for rel in pfade:
                if ende.is_set():
                    return
                try:
                    abgleich.aufnehmen(rel)
                except SammlungFehler as e:
                    log.warning("Volltext nicht nachgezogen (%s): %s", rel, e)
        except Exception:                            # der Dienst laeuft auch ohne weiter
            log.exception("Volltext nachziehen gescheitert")
        finally:
            abgleich.db.faden_beenden()

    # ── Auskunft ────────────────────────────────────────────────────────────

    @property
    def adresse(self) -> str:
        return f"http://127.0.0.1:{self.http.port}/" if self.http else ""

    def startlink(self) -> str:
        if self.http is None:
            raise SammlungFehler("nicht_gestartet", "Der Dienst läuft nicht.")
        return self.http.startlink()

    def status(self) -> dict:
        ueberwacher = self.ueberwacher
        if ueberwacher is not None:
            abgleich = {"laeuft": ueberwacher.laeuft, "letzter": dict(ueberwacher.letzter)}
        else:
            abgleich = {"laeuft": False, "letzter": {"ordner_fehlt": True}}
        zaehler = (abfrage.zaehler(self.db.lesen()) if self.db is not None
                   else dict.fromkeys(("archive", "dateien", "inhalte", "fehler",
                                       "kein_archiv"), 0))
        return {"fassung": version.fassung(), "archiv_ordner": self.archiv_ordner,
                "eingang_ordner": self.eingang_ordner, "zaehler": zaehler,
                "abgleich": abgleich, "greaseweazle": api.greaseweazle_da(),
                "sammler_name": self.konfig.sammler_name}

    # ── Konfiguration im Betrieb ────────────────────────────────────────────

    def _keine_offenen_auftraege(self) -> None:
        if self.auftraege.liste(offen=True, grenze=1):
            raise SammlungFehler("auftraege_laufen",
                                 "Erst die offenen Aufträge beenden oder abbrechen.")

    def konfig_uebernehmen(self, konfig: Konfig) -> None:
        """Neue Einstellungen wirksam machen.

        Raises:
            SammlungFehler: ``auftraege_laufen`` bei offenen Auftraegen, wenn Ordner, Port
                oder Datenbank wechseln (die beiden letzten starten den Dienst neu).
        """
        neu = copy.deepcopy(konfig)
        alt = self.konfig
        if self.http is None:
            self.konfig = neu
            return
        if (datenbank_pfad(neu), neu.port) != (datenbank_pfad(alt), alt.port):
            with self.schreibsperre:
                self._keine_offenen_auftraege()
            self.stop()
            self.konfig = neu
            self.start()
            return
        with self.schreibsperre:
            ordner_neu = (neu.archiv_ordner != alt.archiv_ordner)
            if ordner_neu:
                # Laufende und wartende Auftraege meinen Dateien und Nummern des alten Ordners.
                self._keine_offenen_auftraege()
            abgleich_neu = ordner_neu or (neu.unterordner, neu.volltext, neu.intervall) != \
                (alt.unterordner, alt.volltext, alt.intervall)
            if abgleich_neu:
                self._abgleich_stoppen()
            if ordner_neu:
                self.auftraege.stop()
            self.konfig = neu
            self._auftraege_einstellen()
            if abgleich_neu:
                index_zuordnen_und_abbrechen(self)
                self._abgleich_starten()
            self.auftraege_starten()


def index_zuordnen_und_abbrechen(dienst: Dienst) -> None:
    """:func:`index_zuordnen`, und wartende "neu auslesen" verwerfen: ihre Nummern sind tot."""
    if not index_zuordnen(dienst.db, dienst.archiv_ordner):
        return
    for a in dienst.auftraege.liste(offen=True, grenze=1_000_000):
        if a["art"] == "neu_auslesen":
            dienst.auftraege.abbrechen(a["id"])
