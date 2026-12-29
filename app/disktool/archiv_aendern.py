"""Bestehende Archive aendern: Angaben pflegen und neu auslesen (Entwurf 54 §6, 54a §3.4).

Beide Wege schreiben eine NEUE ``.zip`` (``archive.zip_schreiben``) und fassen die alte
erst an, wenn die neue vollstaendig ist.  :func:`angaben_aendern` kommt ohne native
Bibliothek aus; :func:`neu_auslesen` oeffnet das Abbild aus dem Archiv mit dem DiskTool.
"""

from __future__ import annotations

import contextlib
import datetime
import hashlib
import os
import sys
import tempfile
import threading
import unicodedata
import zipfile
from pathlib import Path

import yaml

from app.disktool import archiv_meta, archive
from app.diskkatalog.archivleser import lies_archiv
from app.diskkatalog.modelle import (ANGABEN, COLLECTION_FELDER, ArchivDefekt,
                                  SammlungFehler)

#: Hoechstlaengen in Zeichen; ``LISTE_MAX`` je Liste (Schlagworte, Rechner).
LAENGEN = {"titel": 200, "beschreibung": 20000, "betriebssystem": 200, "ort": 200,
           "beschriftung": 200}
WORT_MAX = 60
LISTE_MAX = 50
_HERKUNFT_MAX = 20000

_HERKUNFT = "HERKUNFT / BESCHREIBUNG"
_EINORDNUNG = "EINORDNUNG"
_EINORDNUNG_ZEILEN = (("title", "Titel"), ("description", "Beschreibung"),
                      ("tags", "Schlagworte"), ("machines", "Rechner"),
                      ("os", "Betriebssystem"), ("location", "Ort"), ("private", "Privat"))

# Zwei Faeden desselben Prozesses teilten sich sonst die eine Teildatei <ziel>.part.
_schreibsperre = threading.Lock()


class ArchivGeaendert(SammlungFehler):
    """Die Datei hat sich seit dem Lesen geaendert; es wurde nichts geschrieben."""

    def __init__(self, text: str = "Das Archiv wurde inzwischen geändert - bitte neu laden."):
        super().__init__("veraltet", text)


def _falsch(text: str) -> SammlungFehler:
    return SammlungFehler("angaben_ungueltig", text)


# ─── Pruefen der Angaben ─────────────────────────────────────────────────────

def _text(wert, name: str, hoechstens: int, mehrzeilig: bool = False) -> str:
    if wert is None:
        return ""
    if not isinstance(wert, str):
        raise _falsch(f"{name}: Text erwartet.")
    if mehrzeilig:
        wert = wert.replace("\r\n", "\n").replace("\r", "\n")
    erlaubt = "\n\t" if mehrzeilig else ""
    # Cs: ein einzelnes Ersatzzeichen liesse sich nicht als UTF-8 schreiben.
    if any(unicodedata.category(c) in ("Cc", "Cs", "Zl", "Zp") and c not in erlaubt
           for c in wert):
        raise _falsch(f"{name}: Steuerzeichen sind nicht erlaubt.")
    wert = wert.strip()
    if len(wert) > hoechstens:
        raise _falsch(f"{name}: höchstens {hoechstens} Zeichen.")
    return wert


def _worte(wert, name: str) -> list:
    if wert is None:
        return []
    if not isinstance(wert, (list, tuple)):
        raise _falsch(f"{name}: Liste erwartet.")
    aus = []
    for w in wert:
        if not isinstance(w, str):
            raise _falsch(f"{name}: Liste von Texten erwartet.")
        w = _text(w, name, WORT_MAX)
        if w and w not in aus:
            aus.append(w)
    if len(aus) > LISTE_MAX:
        raise _falsch(f"{name}: höchstens {LISTE_MAX} Einträge.")
    return aus


def _herkunft(wert) -> dict:
    """``{schluessel: bereinigter Wert oder None (= loeschen)}``."""
    if wert is None:
        return {}
    if not isinstance(wert, dict):
        raise _falsch("herkunft: Tabelle erwartet.")
    aus = {}
    for k, v in wert.items():
        try:
            archiv_meta.pruefe_schluessel(k)
            sauber = archiv_meta.bereinige_provenance({k: v}).get(k)
        except archiv_meta.ArchivMetaFehler as e:
            raise _falsch(str(e)) from None
        for teil in sauber if isinstance(sauber, list) else [sauber]:
            if isinstance(teil, str):
                _text(teil, f"herkunft.{k}", _HERKUNFT_MAX, mehrzeilig=True)
        aus[k] = sauber
    return aus


def pruefe_aenderung(aenderung) -> dict:
    """Die Aenderung pruefen und normieren; leere Werte bedeuten „entfernen“."""
    if not isinstance(aenderung, dict):
        raise _falsch("Änderung: Tabelle erwartet.")
    fremd = [str(k) for k in aenderung if k not in ANGABEN]
    if fremd:
        raise _falsch("Unbekannte Angaben: " + ", ".join(sorted(fremd)))
    aus = {}
    for k, v in aenderung.items():
        if k in ("schlagworte", "rechner"):
            aus[k] = _worte(v, k)
        elif k == "privat":
            if v is not None and not isinstance(v, bool):
                raise _falsch("privat: ja oder nein erwartet.")
            aus[k] = bool(v)
        elif k == "herkunft":
            aus[k] = _herkunft(v)
        else:
            aus[k] = _text(v, k, LAENGEN[k], mehrzeilig=(k == "beschreibung"))
    return aus


# ─── Das Inhaltsverzeichnis (.txt) ───────────────────────────────────────────

def _einordnung_abschnitt(collection: dict) -> str:
    zeilen = []
    for schluessel, name in _EINORDNUNG_ZEILEN:
        wert = (collection or {}).get(schluessel)
        if wert in (None, "", [], False):
            continue
        if wert is True:
            wert = "ja"
        elif isinstance(wert, (list, tuple)):
            wert = ", ".join(str(w) for w in wert)
        # Jede Folgezeile ist eingerueckt: eine Leerzeile beendet den Abschnitt.
        text = str(wert).strip().replace("\r\n", "\n").replace("\n", "\n" + " " * 15)
        zeilen.append(f"{name:<14} {text}")
    if not zeilen:
        return ""
    return "\n".join([_EINORDNUNG, "-" * 70] + zeilen) + "\n\n"


def _herkunft_abschnitt(provenance, beilagen) -> str:
    z = archive._herkunft_abschnitt(provenance or {}, tuple(beilagen))
    return "\n".join(z) + "\n" if z else ""


def _kopfende(text: str) -> int:
    """Position hinter der Leerzeile, die den Kopf abschliesst (-1 = nicht gefunden)."""
    a = text.find("\nArchiviert")
    e = text.find("\n\n", a + 1) if a >= 0 else -1
    return e + 2 if e >= 0 else -1


def _abschnitt_finden(text: str, titel: str, ab: int, alt: str = "") -> tuple:
    """``(anfang, ende)`` eines Abschnitts hinter ``ab``, oder ``(-1, -1)``."""
    marke = f"{titel}\n{'-' * 70}\n"
    a = text.find("\n" + marke, max(ab - 1, 0))
    if a < 0:
        return -1, -1
    a += 1
    if alt and text.startswith(alt, a):
        return a, a + len(alt)
    e = text.find("\n\n", a)
    return a, len(text) if e < 0 else e + 2


def _abschnitt_setzen(text: str, titel: str, neu: str, alt: str = "",
                      hinter: str = "") -> str:
    ab = max(_kopfende(text), 0)
    a, e = _abschnitt_finden(text, titel, ab, alt)
    if a >= 0:
        return text[:a] + neu + text[e:]
    if not neu:
        return text
    pos = _kopfende(text)
    if pos < 0:
        return text.rstrip("\n") + "\n\n" + neu
    if hinter:
        a, e = _abschnitt_finden(text, hinter, pos)
        if a >= 0:
            pos = e
    return text[:pos] + neu + text[pos:]


def _beschriftung_setzen(text: str, wert: str) -> str:
    ende = text.find("\nArchiviert")
    kopf, rest = (text, "") if ende < 0 else (text[:ende], text[ende:])
    zeilen = kopf.split("\n")
    neu = [f"Beschriftung  {wert}"] if wert else []
    for i, z in enumerate(zeilen):
        if z.startswith("Beschriftung "):
            zeilen[i:i + 1] = neu
            break
    else:
        # Hinter Titel, Unterstreichung und Leerzeile, wie create_archive es setzt.
        i = 3 if len(zeilen) > 2 and zeilen[1].startswith("=") else 0
        zeilen[i:i] = neu
    return "\n".join(zeilen) + rest


def _wurzelbeilagen(d: dict) -> list:
    """Die Beiblaetter, die der Aufrufer mitgab (nicht die des Auszugs unter dateien/)."""
    wurzel = str(d.get("files_root") or archive.DATEI_ORDNER) + "/"
    return [b for b in d.get("attachments") or [] if not str(b["path"]).startswith(wurzel)]


# ─── ZIP und YAML ────────────────────────────────────────────────────────────

def _sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def _lies_alles(pfad: Path) -> tuple:
    """``(sha256 der Datei, [(ZipInfo, Bytes)], Kommentar)``; die Datei ist danach zu.

    Die Pruefsumme wird VOR dem Lesen genommen: jede spaetere Aenderung faellt auf.
    """
    try:
        stand = archive._sha256(pfad)
        with zipfile.ZipFile(pfad) as z:
            eintraege = [(i, z.read(i)) for i in z.infolist()]
            return stand, eintraege, z.comment
    except FileNotFoundError:
        raise SammlungFehler("nicht_gefunden", f"{pfad.name} gibt es nicht.") from None
    except (OSError, zipfile.BadZipFile) as e:
        raise ArchivDefekt(f"Datei nicht lesbar: {e}") from e


def _erwartet(stand: str, erwartet_sha256) -> None:
    if erwartet_sha256 and stand != erwartet_sha256.lower():
        raise ArchivGeaendert()


def _kopie(info: zipfile.ZipInfo, zeit=None) -> zipfile.ZipInfo:
    neu = zipfile.ZipInfo(info.filename, zeit or info.date_time)
    for feld in ("compress_type", "external_attr", "internal_attr", "create_system", "comment"):
        setattr(neu, feld, getattr(info, feld))
    # Das zip64-Feld beschreibt die ALTE Lage in der Datei; zipfile setzt es selbst.
    extra, rest = b"", info.extra
    while len(rest) >= 4:
        n = 4 + int.from_bytes(rest[2:4], "little")
        if rest[:2] != b"\x01\x00":
            extra += rest[:n]
        rest = rest[n:]
    neu.extra = extra
    return neu


def _neuer_eintrag(name: str) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(name, datetime.datetime.now().timetuple()[:6])
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o100644 << 16
    return info


def _schreibe_zip(pfad: Path, eintraege: list, kommentar: bytes, stand: str) -> None:
    def fuellen(z):
        z.comment = kommentar
        for info, roh in eintraege:
            z.writestr(info, roh)

    def unveraendert():
        try:
            ist = archive._sha256(pfad)
        except OSError:
            ist = ""
        if ist != stand:
            raise ArchivGeaendert()

    rechte = pfad.stat().st_mode & 0o7777
    archive.zip_schreiben(pfad, fuellen, vor_ersetzen=unveraendert)
    with contextlib.suppress(OSError):
        os.chmod(pfad, rechte)


def _yaml_text(d: dict, alt: str) -> str:
    """``d`` mit dem Kommentarkopf der alten Datei."""
    kopf = []
    for zeile in alt.splitlines(keepends=True):
        if zeile.strip() and not zeile.startswith("#"):
            break
        kopf.append(zeile)
    return "".join(kopf) + yaml.safe_dump(d, sort_keys=False, allow_unicode=True,
                                          default_flow_style=False)


# ─── Angaben aendern ─────────────────────────────────────────────────────────

def _lies_geprueft(pfad: Path) -> tuple:
    """Alle Eintraege und die vom Leser geprueften Daten."""
    stand, eintraege, kommentar = _lies_alles(pfad)
    satz = lies_archiv(pfad, mit_text=False,
                       bekannt={_sha(roh) for _, roh in eintraege})
    inhalt = {i.filename: roh for i, roh in eintraege}
    text = inhalt[archive.INVENTAR_DATEI].decode("utf-8")
    d = yaml.safe_load(text)
    return stand, eintraege, kommentar, satz, inhalt, d, text


def _abgeleitete_kennung(pfad: Path, d: dict, eintraege: list) -> str:
    """Die Kennung, die der Leser ohne ``collection.id`` vergaebe - er selbst rechnet sie."""
    ohne = {k: v for k, v in d.items() if k != "collection"}
    with tempfile.TemporaryDirectory(prefix="k1520_kennung_") as tmp:
        probe = Path(tmp) / pfad.name
        with zipfile.ZipFile(probe, "w") as z:
            for info, roh in eintraege:
                if info.filename == archive.INVENTAR_DATEI:
                    roh = yaml.safe_dump(ohne, sort_keys=False).encode("utf-8")
                z.writestr(info.filename, roh)
        return lies_archiv(probe, mit_text=False,
                           bekannt={_sha(r) for _, r in eintraege}).kennung


def angaben_aendern(pfad, aenderung: dict, *, kennung=None, erwartet_sha256=None) -> str:
    """Angaben eines Archivs aendern; liefert die sha256 der ``.zip`` danach.

    Neu geschrieben werden nur ``diskarchive.yaml`` und das ``.txt``; alle anderen
    Eintraege behalten Inhalt, Zeit, Attribute und Reihenfolge.  Ohne Wirkung wird
    nicht geschrieben.

    Args:
        aenderung: Schluessel aus ``modelle.ANGABEN``; leere Werte entfernen.
        kennung: ``collection.id``, falls das Archiv noch keine fuehrt.
        erwartet_sha256: Stand, auf den sich die Aenderung bezieht.

    Raises:
        SammlungFehler: ``angaben_ungueltig``, ``veraltet`` (:class:`ArchivGeaendert`),
            ``nicht_gefunden``; ``KeinArchiv``/``ArchivDefekt`` wie beim Lesen.
    """
    aenderung = pruefe_aenderung(aenderung)
    if kennung is not None:
        kennung = _text(kennung, "kennung", 200)
    pfad = Path(os.path.realpath(pfad))
    with _schreibsperre:
        stand, eintraege, kommentar, satz, inhalt, d, yaml_alt = _lies_geprueft(pfad)
        _erwartet(stand, erwartet_sha256)

        alt_c = dict(d.get("collection") or {})
        neu_c = dict(alt_c)
        for k, schluessel in COLLECTION_FELDER.items():
            if k not in aenderung:
                continue
            if aenderung[k] in ("", [], False):
                neu_c.pop(schluessel, None)
            else:
                neu_c[schluessel] = aenderung[k]

        alt_p = dict(d.get("provenance") or {})
        neu_p = dict(alt_p)
        for k, v in (aenderung.get("herkunft") or {}).items():
            if v is None:
                neu_p.pop(k, None)
            else:
                neu_p[k] = v

        alt_l = d.get("label") or ""
        neu_l = aenderung.get("beschriftung", alt_l)

        if neu_c == alt_c and neu_p == alt_p and neu_l == alt_l:
            return stand

        entfernt = bool(set(alt_c) - set(neu_c))
        if not neu_c.get("id"):
            neu_c = {"id": kennung or satz.kennung,
                     **{k: v for k, v in neu_c.items() if k != "id"}}
        # Leerer Abschnitt verschwindet - aber nur, wenn die Kennung damit nicht wechselt.
        if (entfernt and set(neu_c) == {"id"}
                and neu_c["id"] == _abgeleitete_kennung(pfad, d, eintraege)):
            neu_c = {}

        if neu_c:
            d["collection"] = neu_c
        else:
            d.pop("collection", None)
        if neu_p:
            d["provenance"] = neu_p
        else:
            d.pop("provenance", None)
        if neu_l != alt_l:
            d["label"] = neu_l

        neu = {}
        katalog = d.get("catalogue")
        if katalog:
            roh = inhalt[katalog["path"]]
            # surrogateescape: was kein UTF-8 ist, bleibt Byte fuer Byte erhalten.
            txt = roh.decode("utf-8", "surrogateescape")
            crlf = "\r\n" in txt
            if crlf:
                txt = txt.replace("\r\n", "\n")
            if neu_l != alt_l:
                txt = _beschriftung_setzen(txt, neu_l)
            if neu_p != alt_p:
                namen = [b["path"] for b in _wurzelbeilagen(d)]
                txt = _abschnitt_setzen(txt, _HERKUNFT, _herkunft_abschnitt(neu_p, namen),
                                        alt=_herkunft_abschnitt(alt_p, namen))
            alt_e, neu_e = _einordnung_abschnitt(alt_c), _einordnung_abschnitt(neu_c)
            if alt_e != neu_e:
                txt = _abschnitt_setzen(txt, _EINORDNUNG, neu_e, alt=alt_e, hinter=_HERKUNFT)
            if crlf:
                txt = txt.replace("\n", "\r\n")
            neu_roh = txt.encode("utf-8", "surrogateescape")
            if neu_roh != roh:
                neu[katalog["path"]] = neu_roh
                katalog.update(size=len(neu_roh), sha256=_sha(neu_roh))
        neu[archive.INVENTAR_DATEI] = _yaml_text(d, yaml_alt).encode("utf-8")

        jetzt = datetime.datetime.now().timetuple()[:6]
        _schreibe_zip(pfad, [(_kopie(i, jetzt), neu[i.filename]) if i.filename in neu
                             else (_kopie(i), roh) for i, roh in eintraege],
                      kommentar, stand)
        return archive._sha256(pfad)


# ─── Neu auslesen ────────────────────────────────────────────────────────────

def _oeffne(pfade: list, satz_format: str):
    """Die Diskette(n) oeffnen; ohne erkanntes Dateisystem roh (eine) oder ``None`` (Satz)."""
    from app.core_binding.k1520disk import DiskTool, K1520DiskError
    from app.diskkatalog import katalog

    if satz_format is None:
        try:
            return DiskTool.open(pfade[0])
        except K1520DiskError:
            try:
                return DiskTool.open_raw(pfade[0])
            except K1520DiskError as e:
                raise SammlungFehler("abbild_fehler", str(e)) from e
    # Ein .img-Satz ist an der Groesse allein nicht eindeutig (die Erkennung nimmt dann ein
    # anderes Format): zuerst gilt das Format, mit dem er gebaut wurde.
    if satz_format:
        with contextlib.suppress(K1520DiskError):
            return DiskTool.open_tar_satz_format(pfade, katalog.format_aufloesen(satz_format))
    try:
        return DiskTool.open_tar_satz(pfade)
    except K1520DiskError:
        return None


def _quellzeilen(zeilen: list) -> list:
    """Die Zeilen zwischen Beschriftung und Format: woher die Diskette kam."""
    a = 3 if len(zeilen) > 2 and zeilen[1].startswith("=") else 0
    if a < len(zeilen) and zeilen[a].startswith("Beschriftung "):
        a += 1
    for i in range(a, len(zeilen)):
        if zeilen[i].startswith("Format "):
            return [a, i]
        if not zeilen[i]:
            break
    return []


def _kopf_uebernehmen(neu: str, alt: str, quelle: str, zeit: str) -> str:
    """Herkunftszeilen, Kommentar und Archivdatum des alten Kopfes in den neuen setzen."""
    n, a = neu.split("\n"), alt.replace("\r\n", "\n").split("\n")
    qn, qa = _quellzeilen(n), _quellzeilen(a)
    if qn:
        if qa:
            zeilen = a[qa[0]:qa[1]]
        else:
            zeilen = [f"Herkunft      {quelle}"] if quelle else []
        n[qn[0]:qn[1]] = zeilen

    def archiviert(z):
        return next((i for i, x in enumerate(z) if x.startswith("Archiviert ")), -1)

    i, j = archiviert(n), archiviert(a)
    if i < 0:
        return "\n".join(n)
    kommentar = []
    k = next((k for k, x in enumerate(a[:max(j, 0)]) if x.startswith("Kommentar ")), -1)
    if k >= 0:
        kommentar = a[k:j]
    datum = [a[j]] if j >= 0 else [n[i]]
    n[i:i + 1] = kommentar + datum + [f"Aufgefrischt  {zeit[:10]} {zeit[11:16]}"]
    return "\n".join(n)


def _name(datei) -> str:
    return f"{datei.ordner}/{datei.name}" if datei.ordner else datei.name


def _vergleich(alt_satz, neu_satz, alt_disk, neu_disk: dict, ohne_fs: bool) -> dict:
    alt = {_name(f): f for f in alt_satz.dateien}
    neu = {_name(f): f for f in neu_satz.dateien}
    hinweise = []
    dazu = sorted(set(neu) - set(alt))
    fehlt = sorted(set(alt) - set(neu))
    # Nur im Archiv anders benannt (gleicher Name auf der Diskette, gleiche Bytes): kein
    # Verlust - etwa ``wega`` neben ``WEGA``, das heute ``wega~1`` heisst.
    for n in list(dazu):
        m = f"{neu[n].ordner}/{neu[n].disk_name}".lstrip("/")
        if neu[n].disk_name and m in fehlt and alt[m].sha256 == neu[n].sha256:
            dazu.remove(n)
            fehlt.remove(m)
            hinweise.append(f"{m} heißt im Archiv jetzt {n}.")
    anders, verloren = [], bool(fehlt)
    for n in sorted(set(alt) & set(neu)):
        if alt[n].sha256 != neu[n].sha256:
            anders.append(n)
            if alt[n].beschaedigt:
                hinweise.append(f"{n}: war schon beschädigt und hat jetzt anderen Inhalt "
                                "(kein Verlust).")
            else:
                verloren = True
        if neu[n].beschaedigt and not alt[n].beschaedigt:
            hinweise.append(f"{n}: gilt jetzt als beschädigt.")

    def wert(schluessel, ersatz):
        if isinstance(alt_disk, dict):
            return str(alt_disk.get(schluessel) or "")
        return ersatz

    format_ = [wert("format", alt_satz.format), neu_disk["format"]]
    system = [wert("filesystem", alt_satz.dateisystem), neu_disk["filesystem"]]
    if ohne_fs:
        if system[0] or alt:
            verloren = True
        hinweise.append("Im Abbild wird kein Dateisystem erkannt.")
    elif system[0] and system[0] != system[1]:
        hinweise.append(f"Dateisystem jetzt '{system[1]}' statt '{system[0]}'.")
    if not isinstance(alt_disk, dict):
        hinweise.append("Das Archiv hatte noch keine Formatangaben (Abschnitt disk).")
    return {"geaendert": bool(dazu or fehlt or anders or alt_disk != neu_disk),
            "uebernommen": False, "verlust": verloren, "format": format_,
            "dateisystem": system,
            "dateien": {"neu": dazu, "fehlt": fehlt, "anders": anders}, "hinweise": hinweise}


def neu_auslesen(pfad, *, probelauf: bool = False, verlust_erlaubt: bool = False,
                 erwartet_sha256=None, fortschritt=None) -> dict:
    """Die Abbilder eines Archivs mit dem heutigen DiskTool erneut auswerten.

    ``dateien/``, ``disk:`` und das ``.txt`` werden neu; Abbilder, Beilagen, ``label``,
    ``source``, ``created``, ``transfer``, ``provenance``, ``source_container``,
    ``collection`` und unbekannte Schluessel bleiben.  Geschrieben wird nicht bei
    ``probelauf`` und nicht bei Verlust ohne ``verlust_erlaubt``.

    Returns:
        ``{geaendert, uebernommen, verlust, format: [alt, neu], dateisystem: [alt, neu],
        dateien: {neu, fehlt, anders}, hinweise}``.
    """
    melde = fortschritt or (lambda anteil, text: None)
    pfad = Path(os.path.realpath(pfad))
    melde(0.0, "Archiv lesen")
    with _schreibsperre:
        stand, eintraege, kommentar, alt_satz, inhalt, d, yaml_alt = _lies_geprueft(pfad)
        _erwartet(stand, erwartet_sha256)
        if not alt_satz.abbilder:
            raise SammlungFehler("kein_abbild", f"{pfad.name} enthält kein Abbild - "
                                 "neu auslesen ist nicht möglich.")
        wurzel = str(d.get("files_root") or archive.DATEI_ORDNER)
        if wurzel != archive.DATEI_ORDNER:
            raise ArchivDefekt(f"unbekannter Dateiordner '{wurzel}'")

        with tempfile.TemporaryDirectory(prefix="k1520_neu_") as tmp:
            tmpdir = Path(tmp)
            quelle = tmpdir / "abbild"
            quelle.mkdir()
            pfade = []
            for a in alt_satz.abbilder:
                ziel = quelle / a.pfad.rsplit("/", 1)[-1]
                if ziel.exists():
                    raise ArchivDefekt(f"Abbilder gleichen Namens: {ziel.name}")
                ziel.write_bytes(inhalt[a.pfad])
                if archive._sha256(ziel) != a.sha256:
                    raise ArchivDefekt(f"Pruefsumme stimmt nicht: {a.pfad}")
                pfade.append(str(ziel))

            satz = d.get("tar_satz")
            melde(0.1, "Abbild oeffnen")
            tool = _oeffne(pfade, None if satz is None else str(satz.get("format") or ""))
            if tool is None:
                raise SammlungFehler("abbild_fehler", "Der tar-Satz lässt sich nicht öffnen.")
            roh_zip = tmpdir / "neu.zip"
            with tool:
                ohne_fs = not tool.has_filesystem
                hinweis_mehrdeutig = not ohne_fs and not tool.unambiguous
                from app.core_binding.k1520disk import K1520DiskError
                try:
                    archive.create_archive(
                        tool, roh_zip, text_mode=d.get("transfer") == "text",
                        bezeichnung=str(d.get("label") or ""),
                        satz_abbilder=pfade if satz is not None else None,
                        fortschritt=lambda a, t: melde(0.1 + 0.7 * a, t))
                except (K1520DiskError, ValueError) as e:
                    raise SammlungFehler("abbild_fehler", str(e)) from e
                satz_format = tool.format

            _, frisch, _ = _lies_alles(roh_zip)
            frisch_inhalt = {i.filename: roh for i, roh in frisch}
            nd = yaml.safe_load(frisch_inhalt[archive.INVENTAR_DATEI].decode("utf-8"))

            zeit = datetime.datetime.now().astimezone().isoformat(timespec="seconds")
            katalog = d.get("catalogue") or {"path": nd["catalogue"]["path"]}
            beilagen = _wurzelbeilagen(d)
            alt_txt = inhalt.get(katalog["path"], b"").decode("utf-8", "replace")
            txt = frisch_inhalt[nd["catalogue"]["path"]].decode("utf-8")
            txt = _kopf_uebernehmen(txt, alt_txt, str(d.get("source") or ""), zeit)
            txt = _abschnitt_setzen(txt, _HERKUNFT, _herkunft_abschnitt(
                d.get("provenance"), [b["path"] for b in beilagen]))
            txt = _abschnitt_setzen(txt, _EINORDNUNG,
                                    _einordnung_abschnitt(d.get("collection")),
                                    hinter=_HERKUNFT)
            txt_roh = txt.encode("utf-8")

            alt_disk = d.get("disk")
            neu_d = dict(d)
            neu_d["generator"] = nd["generator"]
            neu_d["refreshed"] = zeit
            neu_d["catalogue"] = {**katalog, "size": len(txt_roh), "sha256": _sha(txt_roh)}
            neu_d["disk"] = nd["disk"]
            neu_d["files_root"] = nd["files_root"]
            neu_d["files"] = nd["files"]
            neu_d["attachments"] = [b for b in nd["attachments"]
                                    if b["path"].startswith(wurzel + "/")] + beilagen
            if satz is not None:
                neu_d["tar_satz"] = {**satz, "format": satz_format}

            # Unter dateien/ wird ersetzt, was das Archiv dort fuehrte; Unbekanntes bleibt.
            gefuehrt = {f["path"] for f in d.get("files") or []}
            gefuehrt |= {b["path"] for b in d.get("attachments") or []
                         if b["path"].startswith(wurzel + "/")}
            neue_namen = {i.filename for i, _ in frisch if i.filename.startswith(wurzel + "/")}
            yaml_roh = _yaml_text(neu_d, archive.INVENTAR_KOPF).encode("utf-8")
            aus, fremde = [], []
            for info, roh in eintraege:
                name = info.filename
                if name == archive.INVENTAR_DATEI:
                    aus.append((_neuer_eintrag(name), yaml_roh))
                elif name == katalog["path"]:
                    aus.append((_neuer_eintrag(name), txt_roh))
                elif not name.startswith(wurzel + "/"):
                    aus.append((_kopie(info), roh))
                elif not info.is_dir() and name not in gefuehrt and name not in neue_namen:
                    aus.append((_kopie(info), roh))
                    fremde.append(name)
            if katalog["path"] not in inhalt:
                aus.append((_neuer_eintrag(katalog["path"]), txt_roh))
            aus += [(_kopie(i), roh) for i, roh in frisch if i.filename in neue_namen]

            # Gegenprobe mit dem Leser, bevor irgendetwas Altes angefasst wird.
            probe = tmpdir / pfad.name
            with zipfile.ZipFile(probe, "w", zipfile.ZIP_DEFLATED) as z:
                for info, roh in aus:
                    z.writestr(_kopie(info), roh)
            melde(0.85, "vergleichen")
            neu_satz = lies_archiv(probe, mit_text=False,
                                   bekannt={_sha(roh) for _, roh in aus})

        erg = _vergleich(alt_satz, neu_satz, alt_disk, neu_d["disk"], ohne_fs)
        if hinweis_mehrdeutig:
            erg["hinweise"].append("Das Dateisystem ist nicht eindeutig erkannt.")
        if fremde:
            erg["hinweise"].append("Nicht verzeichnete Dateien blieben erhalten: "
                                   + ", ".join(sorted(fremde)))
        if probelauf or (erg["verlust"] and not verlust_erlaubt):
            return erg
        archive.pruefe_abbruch()
        melde(0.9, "Archiv schreiben")
        _schreibe_zip(pfad, aus, kommentar, stand)
        erg["uebernommen"] = True
        return erg


# ─── Kommandozeile ───────────────────────────────────────────────────────────

def _aus_paaren(paare: list) -> dict:
    """``schluessel=wert``; Listen mit Komma, ``herkunft.name=wert``, leer = entfernen."""
    aus: dict = {}
    for p in paare:
        k, gleich, v = p.partition("=")
        if not gleich:
            raise _falsch(f"'{p}': schluessel=wert erwartet.")
        if k.startswith("herkunft."):
            aus.setdefault("herkunft", {})[k[len("herkunft."):]] = v or None
        elif k in ("schlagworte", "rechner"):
            aus[k] = v.split(",")
        elif k == "privat":
            wahl = {"ja": True, "nein": False, "": False}.get(v.lower())
            if wahl is None:
                raise _falsch("privat: ja oder nein erwartet.")
            aus[k] = wahl
        else:
            aus[k] = v
    return aus


def main(argv=None) -> int:
    import argparse

    argv = sys.argv[1:] if argv is None else list(argv)
    proto = (archive.Protokoll(sys.stdout) if archive.protokoll_gewuenscht(argv) else None)

    class Parser(argparse.ArgumentParser):
        def error(self, message):
            if proto:
                proto.fehler("angaben_ungueltig", message)
            super().error(message)

    gemeinsam = argparse.ArgumentParser(add_help=False)
    gemeinsam.add_argument("archiv", metavar="ARCHIV")
    gemeinsam.add_argument("--erwartet", metavar="SHA256",
                           help="nur aendern, wenn die .zip diese Pruefsumme hat")
    gemeinsam.add_argument("--progress", choices=("json",),
                           help="Fortschritt und Ergebnis als JSON-Zeilen auf stdout")
    p = Parser(prog="python3 -m app.disktool.archiv_aendern",
               description="Ein Archiv neu auslesen oder seine Angaben aendern.")
    unter = p.add_subparsers(dest="befehl", required=True, parser_class=Parser)
    n = unter.add_parser("neu-auslesen", parents=[gemeinsam],
                         help="Abbild aus dem Archiv neu auswerten")
    n.add_argument("--probelauf", action="store_true", help="nur vergleichen, nie schreiben")
    n.add_argument("--verlust-erlaubt", action="store_true",
                   help="auch uebernehmen, wenn Dateien fehlen oder anders sind")
    a = unter.add_parser("angaben", parents=[gemeinsam], help="Angaben setzen")
    a.add_argument("paare", nargs="+", metavar="SCHLUESSEL=WERT",
                   help="titel, beschreibung, schlagworte, rechner, betriebssystem, ort, "
                        "privat, beschriftung, herkunft.NAME; leer = entfernen")
    o = p.parse_args(argv)

    def ausfuehren() -> int:
        try:
            if o.befehl == "angaben":
                summe = angaben_aendern(o.archiv, _aus_paaren(o.paare),
                                        erwartet_sha256=o.erwartet)
                if proto:
                    proto.zeile("fertig", archiv=o.archiv, sha256=summe)
                else:
                    print(summe)
                return 0
            erg = neu_auslesen(o.archiv, probelauf=o.probelauf,
                               verlust_erlaubt=o.verlust_erlaubt, erwartet_sha256=o.erwartet,
                               fortschritt=proto.fortschritt if proto else None)
        except SammlungFehler as e:
            print(f"Fehler: {e.text}", file=sys.stderr)
            if proto:
                proto.fehler(e.kennung, e.text)
            return 2 if e.kennung == "angaben_ungueltig" else 1
        if proto:
            proto.fortschritt(1.0, "fertig")
            proto.fertig(o.archiv, vergleich=erg)
        else:
            print(yaml.safe_dump(erg, sort_keys=False, allow_unicode=True), end="")
        return 0

    def sicher() -> int:
        try:
            return ausfuehren()
        except archive.Abgebrochen:
            print("Abgebrochen.", file=sys.stderr)
            if proto:
                proto.fehler("abgebrochen", "Abgebrochen.")
            return archive.ABGEBROCHEN_RC
        except Exception as e:                                       # noqa: BLE001
            print(f"Fehler: {type(e).__name__}: {e}", file=sys.stderr)
            if proto:
                proto.fehler("intern", f"{type(e).__name__}: {e}")
            return 1

    # stdout gehoert dem Protokoll: was sonst jemand druckt, geht auf stderr.
    umleiten = contextlib.redirect_stdout(sys.stderr) if proto else contextlib.nullcontext()
    with umleiten, archive.abbrechbar():
        return sicher()


if __name__ == "__main__":                           # pragma: no cover
    sys.exit(main())
