"""Abgleich des Archivordners mit dem Index (doc/design/54_diskkatalog.md §5).

Nur dieses Modul schreibt die Archivtabellen und die Suchindizes ``fts_*``.
"""

from __future__ import annotations

import hashlib
import json
import logging
import os
import sqlite3
import threading
import time
import unicodedata
from pathlib import Path, PurePosixPath
from typing import Dict, Optional, Set, Tuple

from .datenbank import jetzt
from .modelle import FEHLER, KEIN_ARCHIV, OK, ArchivSatz, KeinArchiv, SammlungFehler

log = logging.getLogger(__name__)

#: Ist die Aenderungszeit aelter, gilt ein Kopiervorgang als beendet (Sekunden).
RUHE_ALTER = 60.0
#: "Mehr als die Haelfte fehlt" greift erst ab dieser Zahl.
MIN_RUECKFRAGE = 5


def lies_archiv(pfad, **kw) -> ArchivSatz:
    """Weiterreichen an den Archivleser; Tests ersetzen dieses Modulattribut."""
    from . import archivleser

    return archivleser.lies_archiv(pfad, **kw)


def _nfc(text: str) -> str:
    return unicodedata.normalize("NFC", text)


def _datei_sha256(pfad: Path) -> str:
    h = hashlib.sha256()
    with open(pfad, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def _uebergehen(name: str) -> bool:
    return name.startswith(".") or name.lower().endswith(".part")


def _ist_in(pfad: str, wurzel: str) -> bool:
    ziel = os.path.normcase(os.path.realpath(pfad))
    wurzel = os.path.normcase(wurzel)
    return ziel == wurzel or ziel.startswith(wurzel.rstrip(os.sep) + os.sep)


def _flach(wert):
    """Alle Werte einer verschachtelten Herkunftsangabe als Texte."""
    if isinstance(wert, dict):
        for x in wert.values():
            yield from _flach(x)
    elif isinstance(wert, (list, tuple, set)):
        for x in wert:
            yield from _flach(x)
    elif wert is not None:
        yield str(wert)


class Abgleich:
    def __init__(self, db, ordner, ereignisse, *, unterordner=True, volltext=True):
        self.db = db
        self.ordner = Path(ordner)
        self.ereignisse = ereignisse
        self.unterordner = unterordner
        self.volltext = volltext
        self._sperre = threading.RLock()
        self._gesehen: Dict[str, Tuple[int, int]] = {}   # Ruhefrist
        self._bekannt: Optional[Set[str]] = None         # sha256 der Inhalte, je Lauf

    # ------------------------------------------------------------------ Ordner

    def _durchsuchen(self, abbruch):
        """``({rel: (Path, groesse, mtime_ns)}, unlesbare Praefixe, nicht speicherbare Namen)``.

        OSError nur, wenn schon der Archivordner selbst nicht lesbar ist.
        """
        wurzel = os.path.realpath(self.ordner)
        gefunden, unlesbar, schlecht = {}, set(), 0
        stapel = [(str(self.ordner), "")]
        besucht = {wurzel}
        while stapel:
            if abbruch is not None and abbruch.is_set():
                break
            verzeichnis, praefix = stapel.pop()
            try:
                with os.scandir(verzeichnis) as it:
                    eintraege = sorted(it, key=lambda e: e.name)
            except OSError as e:
                if not praefix:
                    raise
                log.warning("Unterordner nicht lesbar: %s (%s)", verzeichnis, e)
                unlesbar.add(praefix)
                continue
            for e in eintraege:
                if _uebergehen(e.name):
                    continue
                rel = praefix + _nfc(e.name)
                try:
                    if e.is_dir(follow_symlinks=False):
                        # Junctions (Windows) sind keine Symlinks: Ziel pruefen.
                        echt = os.path.realpath(e.path)
                        if self.unterordner and echt not in besucht and _ist_in(echt, wurzel):
                            besucht.add(echt)
                            stapel.append((e.path, rel + "/"))
                        continue
                    if not e.name.lower().endswith(".zip"):
                        continue
                    if e.is_symlink() and not _ist_in(e.path, wurzel):
                        continue
                    if not e.is_file():
                        continue
                    st = e.stat()
                except OSError as fehler:
                    log.warning("Nicht lesbar: %s (%s)", e.path, fehler)
                    unlesbar.add(rel)
                    unlesbar.add(rel + "/")
                    continue
                try:
                    rel.encode("utf-8")
                except UnicodeEncodeError:
                    log.warning("Dateiname ist kein gueltiges UTF-8: %r", e.path)
                    schlecht += 1
                    continue
                gefunden.setdefault(rel, (Path(e.path), st.st_size, st.st_mtime_ns))
        return gefunden, unlesbar, schlecht

    def _zeilen(self) -> dict:
        return {r["pfad"]: r for r in self.db.lesen().execute(
            "SELECT id, pfad, groesse, mtime_ns, sha256 FROM archiv")}

    def _wirklich_fort(self, alt: str, neu: Path) -> bool:
        pfad = self.ordner / alt
        if not os.path.lexists(pfad):
            return True
        try:   # Windows/macOS: nur die Schreibweise geaendert
            return pfad.name.lower() == neu.name.lower() and os.path.samefile(pfad, neu)
        except OSError:
            return False

    def _verschoben_von(self, sha: str, fehlt: dict, neu: Path) -> Optional[str]:
        for alt, zeile in fehlt.items():
            if zeile["sha256"] == sha and self._wirklich_fort(alt, neu):
                return alt
        return None

    # -------------------------------------------------------------------- Lauf

    def lauf(self, *, loeschen_bestaetigt=False, abbruch=None) -> dict:
        """Ein Abgleich.  ``abbruch`` (Event) beendet ihn zwischen zwei Archiven."""
        with self._sperre:
            beginn = time.monotonic()
            erg = dict(neu=0, geaendert=0, verschoben=0, geloescht=0, unveraendert=0,
                       fehler=0, wartend=0, rueckfrage=0, ordner_fehlt=False, dauer=0.0)
            try:
                if not self.ordner.is_dir():
                    erg["ordner_fehlt"] = True
                else:
                    self._lauf(erg, loeschen_bestaetigt, abbruch)
            except OSError as e:
                log.warning("Archivordner nicht lesbar: %s", e)
                erg["ordner_fehlt"] = True
            erg["dauer"] = round(time.monotonic() - beginn, 3)
            self.ereignisse.melden("abgleich", dict(erg))
            return erg

    def _lauf(self, erg, bestaetigt, abbruch) -> None:
        self._bekannt = None
        gefunden, unlesbar, erg["fehler"] = self._durchsuchen(abbruch)
        if abbruch is not None and abbruch.is_set():
            return
        zeilen = self._zeilen()
        fehlt = {p: z for p, z in zeilen.items() if p not in gefunden
                 and not any(p == u or (u.endswith("/") and p.startswith(u)) for u in unlesbar)}

        anstehend, wartende_groessen, gesehen = [], set(), {}
        for rel, (pfad, groesse, mtime) in gefunden.items():
            zeile = zeilen.get(rel)
            if zeile and (zeile["groesse"], zeile["mtime_ns"]) == (groesse, mtime):
                erg["unveraendert"] += 1
                continue
            gesehen[rel] = (groesse, mtime)
            if time.time() - mtime / 1e9 > RUHE_ALTER or self._gesehen.get(rel) == (groesse, mtime):
                anstehend.append(rel)
            else:
                erg["wartend"] += 1
                if zeile is None:
                    wartende_groessen.add(groesse)
        self._gesehen = gesehen

        for nr, rel in enumerate(anstehend, 1):
            if abbruch is not None and abbruch.is_set():
                return
            pfad, groesse, mtime = gefunden[rel]
            try:
                self._aufnehmen(rel, pfad, groesse, mtime, zeilen.get(rel), fehlt, erg)
            except FileNotFoundError:
                pass   # inzwischen weg; der naechste Lauf sieht es
            except OSError as e:
                log.warning("Nicht lesbar: %s (%s)", pfad, e)
                erg["fehler"] += 1
            self.ereignisse.melden("abgleich_fortschritt",
                                   {"erledigt": nr, "gesamt": len(anstehend)})

        # Gleich grosse wartende Dateien koennen ein Verschieben sein: noch nicht loeschen.
        weg = [z for z in fehlt.values() if z["groesse"] not in wartende_groessen]
        if (not bestaetigt and len(weg) >= MIN_RUECKFRAGE and 2 * len(weg) > len(zeilen)):
            erg["rueckfrage"] = len(weg)
            return
        for zeile in weg:
            if abbruch is not None and abbruch.is_set():
                return
            self._loeschen(zeile["id"])
            erg["geloescht"] += 1

    def _aufnehmen(self, rel, pfad, groesse, mtime, zeile, fehlt, erg) -> int:
        """Eine neue oder geaenderte Datei lesen und speichern; zaehlt in ``erg``."""
        sha = _datei_sha256(pfad)
        art, alte_id = "geaendert" if zeile else "neu", zeile["id"] if zeile else None
        alt = None
        if zeile is None:
            alt = self._verschoben_von(sha, fehlt, pfad)
            if alt is not None:
                art, alte_id = "verschoben", fehlt[alt]["id"]
        kopf = dict(pfad=rel, groesse=groesse, mtime_ns=mtime, sha256=sha)
        archiv_id, zustand = self._einlesen(pfad, kopf, alte_id)
        if alt is not None:
            del fehlt[alt]
        erg[art] += 1
        if zustand == FEHLER:
            erg["fehler"] += 1
        self.ereignisse.melden("archiv", {"id": archiv_id, "art": art})
        return archiv_id

    def aufnehmen(self, rel_pfad) -> int:
        """Eine Datei sofort lesen, ohne Ruhefrist; liefert ``archiv.id``."""
        with self._sperre:
            self._bekannt = None
            rel, pfad = self._pfad_pruefen(rel_pfad)
            try:
                st = pfad.stat()
                zeilen = self._zeilen()
                fehlt = {p: z for p, z in zeilen.items()
                         if p != rel and not os.path.lexists(self.ordner / p)}
                erg = dict(neu=0, geaendert=0, verschoben=0, fehler=0)
                archiv_id = self._aufnehmen(rel, pfad, st.st_size, st.st_mtime_ns,
                                            zeilen.get(rel), fehlt, erg)
            except OSError as e:
                raise SammlungFehler("nicht_gefunden", f"Datei nicht lesbar: {e}") from e
            self._gesehen.pop(rel, None)
            return archiv_id

    def _pfad_pruefen(self, rel_pfad) -> Tuple[str, Path]:
        text = str(rel_pfad).replace(os.sep, "/")
        teile = PurePosixPath(text).parts
        if (not teile or Path(text).is_absolute() or text.startswith("/") or ".." in teile
                or any(_uebergehen(t) for t in teile) or not teile[-1].lower().endswith(".zip")
                or (not self.unterordner and len(teile) > 1)):
            raise SammlungFehler("anfrage_ungueltig", f"Kein Archivpfad im Archivordner: {text}")
        pfad = self.ordner
        for teil in teile:
            naechster = pfad / teil
            if not os.path.lexists(naechster) and pfad.is_dir():
                # Dateisystem fuehrt den Namen in anderer Unicode-Form.
                naechster = next((p for p in pfad.iterdir() if _nfc(p.name) == _nfc(teil)),
                                 naechster)
            pfad = naechster
        if not _ist_in(str(pfad), os.path.realpath(self.ordner)):
            raise SammlungFehler("anfrage_ungueltig", f"Pfad fuehrt aus dem Archivordner: {text}")
        if not pfad.is_file():
            raise SammlungFehler("nicht_gefunden", f"Datei nicht gefunden: {text}")
        return _nfc("/".join(teile)), pfad

    # --------------------------------------------------------------- Schreiben

    def _bekannte(self) -> Set[str]:
        if self._bekannt is None:
            sql = "SELECT sha256 FROM inhalt"
            if self.volltext:   # Texte ohne Suchzeile muessen noch einmal gelesen werden
                sql += " WHERE art <> 'text' OR id IN (SELECT rowid FROM fts_text)"
            self._bekannt = {r[0] for r in self.db.lesen().execute(sql)}
        return self._bekannt

    def _einlesen(self, pfad: Path, kopf: dict, alte_id) -> Tuple[int, str]:
        """Lesen (ausserhalb der Transaktion), dann in EINER Transaktion speichern."""
        satz, zustand, grund = None, OK, ""
        try:
            satz = lies_archiv(pfad, bekannt=frozenset(self._bekannte()),
                               mit_text=self.volltext)
        except KeinArchiv as e:
            zustand, grund = KEIN_ARCHIV, e.text
        except SammlungFehler as e:
            zustand, grund = FEHLER, e.text
        except OSError:
            raise
        except Exception as e:   # fremde Eingabe darf die uebrigen nicht aufhalten
            log.exception("Archivleser gescheitert: %s", pfad)
            zustand, grund = FEHLER, f"{type(e).__name__}: {e}"
        if satz is not None:
            try:
                return self._speichern(kopf, alte_id, satz, OK, ""), OK
            except sqlite3.OperationalError:
                raise   # gesperrt oder Platte voll: kein Fehler des Archivs
            except Exception as e:
                log.exception("Archiv laesst sich nicht speichern: %s", pfad)
                zustand, grund = FEHLER, f"{type(e).__name__}: {e}"
        grund = grund.encode("utf-8", "replace").decode("utf-8")
        return self._speichern(kopf, alte_id, None, zustand, grund), zustand

    def _speichern(self, kopf, alte_id, s: Optional[ArchivSatz], zustand, grund) -> int:
        werte = dict(kopf, zustand=zustand, fehler=grund, indiziert=jetzt())
        if s is None:
            werte.update(
                kennung="", kennung_abgeleitet=1, anzeige=PurePosixPath(kopf["pfad"]).stem,
                titel="", beschriftung="", quelle="", erstellt="", transfer="", generator="",
                format="", dateisystem="", fs_typ="", gesamt=None, belegt=None, frei=None,
                inhalt_sha256="", verzeichnis_pfad="", beschreibung="", betriebssystem="",
                ort="", privat=0, hat_disk=0, dateizahl=0)
        else:
            for name in ("kennung", "anzeige", "titel", "beschriftung", "quelle", "erstellt",
                         "transfer", "generator", "format", "dateisystem", "fs_typ", "gesamt",
                         "belegt", "frei", "inhalt_sha256", "verzeichnis_pfad", "beschreibung",
                         "betriebssystem", "ort"):
                werte[name] = getattr(s, name)
            werte.update(kennung_abgeleitet=int(s.kennung_abgeleitet), privat=int(s.privat),
                         hat_disk=int(s.hat_disk), dateizahl=len(s.dateien))
        neu_bekannt, entfernt = set(), set()
        with self.db.schreiben() as con:
            alte_inhalte = []
            spalten = list(werte)
            if alte_id is None:
                archiv_id = con.execute(
                    f"INSERT INTO archiv ({','.join(spalten)}) "
                    f"VALUES ({','.join('?' * len(spalten))})",
                    [werte[k] for k in spalten]).lastrowid
            else:
                archiv_id = alte_id
                alte_inhalte = self._anhang_loeschen(con, archiv_id)
                con.execute(f"UPDATE archiv SET {','.join(k + '=?' for k in spalten)} WHERE id=?",
                            [werte[k] for k in spalten] + [archiv_id])
            if s is not None:
                self._anhang_schreiben(con, archiv_id, kopf["pfad"], s, neu_bekannt)
            self._verwaiste_loeschen(con, alte_inhalte, entfernt)
        if self._bekannt is not None:
            self._bekannt |= neu_bekannt
            self._bekannt -= entfernt
        return archiv_id

    def _anhang_schreiben(self, con, archiv_id, pfad, s: ArchivSatz, neu_bekannt) -> None:
        con.executemany("INSERT INTO abbild (archiv_id, nr, pfad, groesse, sha256) "
                        "VALUES (?,?,?,?,?)",
                        [(archiv_id, a.nr, a.pfad, a.groesse, a.sha256) for a in s.abbilder])
        ids: Dict[str, int] = {}
        for d in s.dateien:
            if d.sha256 not in ids:
                ids[d.sha256] = self._inhalt(con, d.sha256, s)
                neu_bekannt.add(d.sha256)
            rowid = con.execute(
                "INSERT INTO datei (archiv_id, inhalt_id, pfad, ordner, name, disk_name, typ,"
                " attribute, datum, beschaedigt) VALUES (?,?,?,?,?,?,?,?,?,?)",
                (archiv_id, ids[d.sha256], d.pfad, d.ordner, d.name, d.disk_name, d.typ,
                 d.attribute, d.datum, int(d.beschaedigt))).lastrowid
            con.execute("INSERT INTO fts_name (rowid, name, ordner) VALUES (?,?,?)",
                        (rowid, d.name, d.ordner))
        schlagworte = list(dict.fromkeys(str(x) for x in s.schlagworte))
        rechner = list(dict.fromkeys(str(x) for x in s.rechner))
        herkunft = {str(k): v for k, v in s.herkunft.items()}
        con.executemany("INSERT INTO archiv_schlagwort (archiv_id, schlagwort) VALUES (?,?)",
                        [(archiv_id, x) for x in schlagworte])
        con.executemany("INSERT INTO archiv_rechner (archiv_id, rechner) VALUES (?,?)",
                        [(archiv_id, x) for x in rechner])
        con.executemany("INSERT INTO herkunft (archiv_id, schluessel, wert) VALUES (?,?,?)",
                        [(archiv_id, k, json.dumps(v, ensure_ascii=False, default=str))
                         for k, v in herkunft.items()])
        angaben = [s.titel, s.beschriftung, s.beschreibung, *schlagworte, *rechner,
                   s.betriebssystem, s.ort, s.quelle, pfad, *_flach(herkunft)]
        con.execute("INSERT INTO fts_archiv (rowid, anzeige, angaben) VALUES (?,?,?)",
                    (archiv_id, s.anzeige, "\n".join(x for x in angaben if x)))

    def _inhalt(self, con, sha, s: ArchivSatz) -> int:
        satz = s.inhalte.get(sha)
        zeile = con.execute("SELECT id FROM inhalt WHERE sha256=?", (sha,)).fetchone()
        if zeile:
            inhalt_id = zeile[0]
        else:
            if satz is None:
                raise ValueError(f"Inhalt fehlt im Archivsatz: {sha}")
            inhalt_id = con.execute(
                "INSERT INTO inhalt (sha256, groesse, art, kodierung) VALUES (?,?,?,?)",
                (sha, satz.groesse, satz.art, satz.kodierung)).lastrowid
        if (self.volltext and satz is not None and satz.art == "text"
                and not con.execute("SELECT 1 FROM fts_text WHERE rowid=?",
                                    (inhalt_id,)).fetchone()):
            con.execute("INSERT INTO fts_text (rowid, text, text_um) VALUES (?,?,?)",
                        (inhalt_id, satz.text, satz.text_um))
        return inhalt_id

    @staticmethod
    def _anhang_loeschen(con, archiv_id) -> list:
        """Alles zu einem Archiv ausser der Zeile selbst; liefert die beruehrten Inhalte."""
        inhalte = [r[0] for r in con.execute(
            "SELECT DISTINCT inhalt_id FROM datei WHERE archiv_id=?", (archiv_id,))]
        con.execute("DELETE FROM fts_name WHERE rowid IN "
                    "(SELECT id FROM datei WHERE archiv_id=?)", (archiv_id,))
        con.execute("DELETE FROM fts_archiv WHERE rowid=?", (archiv_id,))
        for tabelle in ("datei", "abbild", "archiv_schlagwort", "archiv_rechner", "herkunft"):
            con.execute(f"DELETE FROM {tabelle} WHERE archiv_id=?", (archiv_id,))
        return inhalte

    @staticmethod
    def _verwaiste_loeschen(con, inhalt_ids, entfernt: set) -> None:
        for i in inhalt_ids:
            zeile = con.execute(
                "SELECT sha256 FROM inhalt WHERE id=? AND NOT EXISTS "
                "(SELECT 1 FROM datei WHERE inhalt_id=?)", (i, i)).fetchone()
            if zeile:
                con.execute("DELETE FROM fts_text WHERE rowid=?", (i,))
                con.execute("DELETE FROM inhalt WHERE id=?", (i,))
                entfernt.add(zeile[0])

    def _loeschen(self, archiv_id) -> None:
        entfernt: set = set()
        with self.db.schreiben() as con:
            inhalte = self._anhang_loeschen(con, archiv_id)
            con.execute("DELETE FROM archiv WHERE id=?", (archiv_id,))
            self._verwaiste_loeschen(con, inhalte, entfernt)
        if self._bekannt is not None:
            self._bekannt -= entfernt
        self.ereignisse.melden("archiv", {"id": archiv_id, "art": "geloescht"})


class Ueberwacher:
    """Faden, der ``abgleich.lauf()`` alle ``intervall`` Sekunden ruft."""

    def __init__(self, abgleich, intervall=10.0):
        self.abgleich = abgleich
        self.intervall = intervall
        self.letzter: dict = {}
        self.laeuft = False
        self._wecken = threading.Event()
        self._ende = threading.Event()
        self._sperre = threading.Lock()
        self._bestaetigt = False
        self._faden: Optional[threading.Thread] = None

    def start(self) -> None:
        if self._faden is not None and self._faden.is_alive():
            return
        self._ende.clear()
        self._faden = threading.Thread(target=self._schleife, name="diskkatalog-abgleich",
                                       daemon=True)
        self._faden.start()

    def stop(self) -> None:
        self._ende.set()
        self._wecken.set()
        if self._faden is not None:
            self._faden.join(timeout=30)
            if not self._faden.is_alive():
                self._faden = None

    def anstossen(self, loeschen_bestaetigt=False) -> None:
        with self._sperre:
            self._bestaetigt = self._bestaetigt or loeschen_bestaetigt
        self._wecken.set()

    def _schleife(self) -> None:
        try:
            while not self._ende.is_set():
                self._wecken.clear()
                with self._sperre:
                    bestaetigt, self._bestaetigt = self._bestaetigt, False
                self.laeuft = True
                try:
                    self.letzter = self.abgleich.lauf(loeschen_bestaetigt=bestaetigt,
                                                      abbruch=self._ende)
                except Exception:   # der Faden darf an keinem Lauf sterben
                    log.exception("Abgleich gescheitert")
                finally:
                    self.laeuft = False
                if not self._ende.is_set():
                    self._wecken.wait(self.intervall)
        finally:
            self.abgleich.db.faden_beenden()
