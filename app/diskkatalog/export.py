"""Export der Sammlung im neutralen Austauschformat (doc/design/54_diskkatalog.md §9).

Das Format beschreibt ``austausch/README.md``; hier nur gelesen aus dem Index, nie
aus ihm hinaus: Ort, Pfade des Archivordners, Volltexte und Dateiinhalte.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import tempfile
import zipfile
import zlib
from contextlib import contextmanager
from pathlib import Path
from typing import Dict, List

from app.diskkatalog.datenbank import jetzt
from app.diskkatalog.modelle import FEHLER, OK, SammlungFehler

FORMAT_NAME = "diskkatalog-export"
FORMAT_FASSUNG = 1

#: Namensteile eines Herkunftsschluessels, die einen Ort auf DIESEM Rechner nennen.
_PFAD_SCHLUESSEL = frozenset((
    "pfad", "path", "ordner", "verzeichnis", "dir", "directory", "folder",
    "lokal", "local", "localpath", "ort", "location"))

#: Anfang eines lokalen Pfads irgendwo in einem Text.  Lieber einmal zu viel: ein
#: faelschlich weggelassener Wert ist harmlos, ein Benutzername beim Server nicht.
_LOKAL = re.compile(
    r"(?i)\bfile:"                              # file:-Adresse
    r"|(?<![a-z])[a-z]:[\\/]"                   # C:\ (nicht das 'p://' einer URL)
    r"|\\\\[^\\\s]+\\"                          # \\server\freigabe
    r"|%[a-z_]+%\\|\$\{?home\}?/"               # %APPDATA%\ , $HOME/
    r"|(?<![\w/.:-])(?:~[\w.-]*/|\.\.?[\\/]|/[^\s/]+/)"   # ~/ , ./ , /a/b
    r"|(?<![\w/.:-])/(?:home|users|mnt|media|tmp|var|root|srv|opt)\b"
    r"|^\s*/(?=\S)")

_ENTFERNT = "[lokaler Pfad entfernt]"
_HEX64 = re.compile(r"[0-9a-f]{64}\Z")
_ENDUNGEN = (".hfe", ".img", ".dmk", ".cqm", ".td0", ".imd")
_STUECK = 1 << 16
#: Zeitstempel der ZIP-Eintraege; fest, damit er nichts ueber den Rechner sagt.
_ZIP_ZEIT = (1980, 1, 1, 0, 0, 0)


# ─── Bereinigen ──────────────────────────────────────────────────────────────

def _ohne_pfade(text: str) -> str:
    """Freitext: ab dem ersten lokalen Pfad den Rest der Zeile streichen.

    Den Rest und nicht nur das Wort, weil Pfade Leerzeichen enthalten duerfen.
    """
    zeilen = str(text or "").split("\n")
    for i, zeile in enumerate(zeilen):
        m = _LOKAL.search(zeile)
        if m:
            zeilen[i] = zeile[:m.start()] + _ENTFERNT
    return "\n".join(zeilen)


def _nur_name(text: str) -> str:
    """Der letzte Pfadteil, gleich ob mit / oder \\ geschrieben."""
    teile = [t for t in re.split(r"[\\/]", str(text or "")) if t]
    return re.sub(r"(?i)^(file:|[a-z]:)", "", teile[-1]) if teile else ""


def _feld(text: str) -> str:
    """Einzeiliges Feld (Anzeige, Titel ...): ein Pfad wird zum Dateinamen."""
    text = str(text or "")
    return _nur_name(text) if _LOKAL.search(text) else text


def _ist_lokal(wert) -> bool:
    if isinstance(wert, str):
        return bool(_LOKAL.search(wert))
    if isinstance(wert, dict):
        return any(_pfad_schluessel(k) or _ist_lokal(v) for k, v in wert.items())
    if isinstance(wert, (list, tuple)):
        return any(_ist_lokal(v) for v in wert)
    return False


def _pfad_schluessel(schluessel) -> bool:
    s = str(schluessel)
    return bool(_PFAD_SCHLUESSEL & set(s.lower().split("_"))) or _ist_lokal(s)


# ─── Lesen ───────────────────────────────────────────────────────────────────

@contextmanager
def _lesetransaktion(con):
    """Alle Abfragen sehen denselben Stand, auch wenn der Index nebenher schreibt."""
    if con.in_transaction:
        yield
        return
    con.execute("BEGIN")
    try:
        yield
    finally:
        con.execute("ROLLBACK")


def _auswahl(con):
    """(gewaehlte archiv-Zeilen, uebergangene) - stabil geordnet."""
    zeilen = con.execute("SELECT * FROM archiv WHERE zustand IN (?, ?) ORDER BY id",
                         (OK, FEHLER)).fetchall()
    # "private: true" gilt der Diskette, nicht der Datei: eine Kopie ohne den Haken
    # darf sie nicht doch hinaustragen.
    privat = {z["kennung"] for z in zeilen if z["privat"] and z["kennung"]}
    uebergangen, je_kennung = [], {}

    def uebergehen(z, grund):
        uebergangen.append({"id": z["id"], "anzeige": z["anzeige"] or _nur_name(z["pfad"]),
                            "grund": grund})

    for z in zeilen:
        if z["zustand"] == FEHLER:
            uebergehen(z, "fehler")
        elif z["privat"] or z["kennung"] in privat:
            uebergehen(z, "privat")
        else:
            je_kennung.setdefault(z["kennung"], []).append(z)

    gewaehlt = []
    for kennung in sorted(je_kennung):
        kopien = sorted(je_kennung[kennung], key=lambda z: z["pfad"])
        kopien.sort(key=lambda z: z["erstellt"], reverse=True)    # stabil: dann Pfad
        gewaehlt.append(kopien[0])
        for z in kopien[1:]:
            uebergehen(z, "doppelt")
    uebergangen.sort(key=lambda u: u["id"])
    return gewaehlt, uebergangen


def _sammle(con, abbilder: bool) -> dict:
    with _lesetransaktion(con):
        gewaehlt, uebergangen = _auswahl(con)
        disketten, dateien, inhalte, quellen = [], [], {}, {}
        ausgelassen = 0
        for z in gewaehlt:
            nr, kennung = z["id"], z["kennung"]

            def werte(tabelle, spalte):
                return sorted({_feld(r[0]) for r in con.execute(
                    f"SELECT {spalte} FROM {tabelle} WHERE archiv_id=?", (nr,))})

            herkunft = {}
            for r in con.execute("SELECT schluessel, wert FROM herkunft WHERE archiv_id=? "
                                 "ORDER BY schluessel", (nr,)):
                try:
                    wert = json.loads(r["wert"])
                except ValueError:
                    wert = r["wert"]
                if _pfad_schluessel(r["schluessel"]) or _ist_lokal(wert):
                    ausgelassen += 1
                else:
                    herkunft[r["schluessel"]] = wert

            bilder = []
            for a in con.execute("SELECT * FROM abbild WHERE archiv_id=? ORDER BY nr", (nr,)):
                endung = os.path.splitext(a["pfad"])[1].lower()
                endung = endung if endung in _ENDUNGEN else ".hfe"
                eintrag = {"nr": a["nr"], "groesse": a["groesse"], "sha256": a["sha256"],
                           "datei": ""}
                if abbilder:
                    if not _HEX64.match(a["sha256"]):
                        raise SammlungFehler(
                            "abbild_verfaelscht",
                            f"{z['anzeige']}: im Index steht keine gültige Prüfsumme")
                    name = f"abbilder/{a['sha256']}{endung}"
                    quellen.setdefault(a["sha256"], (name, z["pfad"], a["pfad"],
                                                     a["groesse"], z["anzeige"]))
                    eintrag["datei"] = quellen[a["sha256"]][0]
                bilder.append(eintrag)

            anzahl = 0
            for d in con.execute(
                    "SELECT d.*, i.sha256 AS sha, i.groesse AS bytes, i.art, i.kodierung "
                    "FROM datei d JOIN inhalt i ON i.id = d.inhalt_id "
                    "WHERE d.archiv_id=? ORDER BY d.pfad, d.id", (nr,)):
                anzahl += 1
                dateien.append({
                    "diskette": kennung, "pfad": d["pfad"], "ordner": d["ordner"],
                    "name": d["name"], "disk_name": d["disk_name"], "sha256": d["sha"],
                    "groesse": d["bytes"], "typ": d["typ"], "attribute": d["attribute"],
                    "datum": d["datum"], "beschaedigt": bool(d["beschaedigt"])})
                inhalte[d["sha"]] = {"sha256": d["sha"], "groesse": d["bytes"],
                                     "art": d["art"], "kodierung": d["kodierung"]}

            disketten.append({
                "kennung": kennung,
                "kennung_abgeleitet": bool(z["kennung_abgeleitet"]),
                "anzeige": _feld(z["anzeige"]),
                "titel": _feld(z["titel"]),
                "beschriftung": _feld(z["beschriftung"]),
                "quelle": _nur_name(z["quelle"]),
                "erstellt": z["erstellt"],
                "transfer": z["transfer"],
                "generator": _feld(z["generator"]),
                "format": z["format"],
                "dateisystem": z["dateisystem"],
                "fs_typ": z["fs_typ"],
                "gesamt": z["gesamt"], "belegt": z["belegt"], "frei": z["frei"],
                "inhalt_sha256": z["inhalt_sha256"],
                "beschreibung": _ohne_pfade(z["beschreibung"]),
                "betriebssystem": _feld(z["betriebssystem"]),
                "schlagworte": werte("archiv_schlagwort", "schlagwort"),
                "rechner": werte("archiv_rechner", "rechner"),
                "herkunft": herkunft,
                "abbilder": bilder,
                "dateizahl": anzahl,
            })

    gruende = [u["grund"] for u in uebergangen]
    return {
        "disketten": disketten, "dateien": dateien,
        "inhalte": [inhalte[s] for s in sorted(inhalte)], "quellen": quellen,
        "uebergangen": uebergangen,
        "zahlen": {
            "disketten": len(disketten), "dateien": len(dateien), "inhalte": len(inhalte),
            "privat": gruende.count("privat"), "fehler": gruende.count("fehler"),
            "doppelt": gruende.count("doppelt"), "ausgelassene_herkunft": ausgelassen,
            "abbilder": len(quellen),
            "abbilder_bytes": sum(q[3] for q in quellen.values()),
        },
    }


def vorschau(con, *, abbilder: bool = False) -> dict:
    """Was ``exportiere`` hinausgaebe: Zahlen und die uebergangenen Archive."""
    s = _sammle(con, abbilder)
    return dict(s["zahlen"], uebergangen=s["uebergangen"])


# ─── Schreiben ───────────────────────────────────────────────────────────────

def _jsonl(zeilen: List[dict]) -> bytes:
    text = "".join(json.dumps(z, ensure_ascii=False, sort_keys=True,
                              separators=(",", ":")) + "\n" for z in zeilen)
    # U+0085/2028/2029 gelten manchen Lesern als Zeilenende; in JSON darf man sie escapen.
    for c in ("\x85", "\u2028", "\u2029"):
        text = text.replace(c, "\\u%04x" % ord(c))
    return text.encode("utf-8")


def _abbild_kopieren(aus: zipfile.ZipFile, sha: str, quelle, ordner: Path) -> None:
    """Ein Abbild aus seinem Archiv in den Export uebernehmen, Pruefsumme mitrechnen."""
    name, archiv, eintrag, groesse, anzeige = quelle
    verfaelscht = SammlungFehler(
        "abbild_verfaelscht",
        f"{anzeige}: das Abbild im Archiv passt nicht zum Index - erst neu abgleichen")
    try:
        with zipfile.ZipFile(ordner / archiv) as ein:
            info = ein.getinfo(eintrag)
            if info.file_size != groesse:      # vor dem Entpacken: keine ZIP-Bombe
                raise verfaelscht
            summe = hashlib.sha256()
            ziel = zipfile.ZipInfo(name, _ZIP_ZEIT)
            ziel.compress_type = zipfile.ZIP_DEFLATED
            ziel.file_size = groesse
            with ein.open(info) as lesen, aus.open(ziel, "w") as schreiben:
                while True:
                    try:
                        stueck = lesen.read(_STUECK)
                    except (zipfile.BadZipFile, zlib.error, EOFError) as e:
                        raise verfaelscht from e
                    if not stueck:
                        break
                    summe.update(stueck)
                    schreiben.write(stueck)
    except (FileNotFoundError, KeyError) as e:
        raise SammlungFehler("abbild_fehlt",
                             f"{anzeige}: das Abbild ist nicht mehr zu finden") from e
    except (zipfile.BadZipFile, RuntimeError, NotImplementedError, OSError) as e:
        if isinstance(e, SammlungFehler):
            raise
        raise SammlungFehler("abbild_fehlt",
                             f"{anzeige}: das Abbild ist nicht lesbar ({e})") from e
    if summe.hexdigest() != sha:
        raise verfaelscht


def exportiere(con, ziel, *, sammler_id: str, sammler_name: str, archiv_ordner,
               abbilder: bool = False) -> dict:
    """Den vollstaendigen Stand des Sammlers als ZIP schreiben (unteilbar)."""
    if not sammler_id:
        raise SammlungFehler("sammler_fehlt", "Ohne Sammler-Kennung gibt es keinen Export")
    ziel, ordner = Path(ziel), Path(archiv_ordner)
    s = _sammle(con, abbilder)

    # Ein Export ueber ein Archiv der Sammlung vernichtete die einzige Wahrheit.
    if ziel.exists():
        for r in con.execute("SELECT pfad FROM archiv").fetchall():
            p = ordner / r[0]
            if p.exists() and os.path.samefile(p, ziel):
                raise SammlungFehler("ziel_ist_archiv",
                                     "Das Ziel ist ein Archiv der Sammlung")

    daten = {f"{art}.jsonl": _jsonl(s[art]) for art in ("disketten", "dateien", "inhalte")}
    z = s["zahlen"]
    manifest = {
        "format": FORMAT_NAME, "fassung": FORMAT_FASSUNG,
        "sammler": {"id": sammler_id, "name": sammler_name},
        "erstellt": jetzt(),
        "abbilder_enthalten": bool(abbilder),
        "zaehler": {k: z[k] for k in ("disketten", "dateien", "inhalte", "abbilder",
                                      "abbilder_bytes")},
        "uebergangen": {k: z[k] for k in ("privat", "fehler", "doppelt",
                                          "ausgelassene_herkunft")},
        "dateien": {name: {"zeilen": z[name[:-6]], "groesse": len(b),
                           "sha256": hashlib.sha256(b).hexdigest()}
                    for name, b in daten.items()},
    }
    daten["manifest.json"] = (json.dumps(manifest, ensure_ascii=False, sort_keys=True,
                                         indent=2) + "\n").encode("utf-8")

    teil = None
    try:
        ziel.parent.mkdir(parents=True, exist_ok=True)
        griff, teil = tempfile.mkstemp(dir=ziel.parent, prefix=ziel.name + ".",
                                       suffix=".part")
        teil = Path(teil)
        with os.fdopen(griff, "w+b") as f:
            with zipfile.ZipFile(f, "w") as aus:
                for name in ("manifest.json", "disketten.jsonl", "dateien.jsonl",
                             "inhalte.jsonl"):
                    info = zipfile.ZipInfo(name, _ZIP_ZEIT)
                    info.compress_type = zipfile.ZIP_DEFLATED
                    aus.writestr(info, daten[name])
                for sha in sorted(s["quellen"]):
                    _abbild_kopieren(aus, sha, s["quellen"][sha], ordner)
            f.flush()
            os.fsync(f.fileno())
        os.chmod(teil, 0o644)                  # mkstemp legt 0600 an
        with zipfile.ZipFile(teil) as probe:
            kaputt = probe.testzip()
        if kaputt:
            raise SammlungFehler("export_schreiben", f"Der Export ist fehlerhaft: {kaputt}")
        os.replace(teil, ziel)
    except OSError as e:
        raise SammlungFehler("export_schreiben",
                             f"Der Export lässt sich nicht schreiben: {e}") from e
    finally:
        if teil is not None:
            Path(teil).unlink(missing_ok=True)
    return dict(z, uebergangen=s["uebergangen"], datei=ziel.name)
