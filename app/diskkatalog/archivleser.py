"""Eine Archiv-``.zip`` des DiskTools lesen und pruefen (Entwurf 54 §4 und §5 Nr. 8).

Archive sind fremde Eingaben: nichts wird auf die Platte entpackt, die Entpackgrenze
gilt beim Lesen, jede Pruefsumme wird gegengerechnet, und nach aussen dringen nur
``KeinArchiv`` und ``ArchivDefekt``.
"""

from __future__ import annotations

import datetime
import hashlib
import re
import uuid
import zipfile
from contextlib import contextmanager
from pathlib import Path

import yaml

from app.diskkatalog import katalog, textinhalt
from app.diskkatalog.modelle import (AbbildSatz, ArchivDefekt, ArchivSatz, DateiSatz,
                                  InhaltSatz, KeinArchiv, SammlungFehler)

GRENZE_EINTRAEGE = 100_000
GRENZE_ENTPACKT = 512 << 20
#: Hoechstgroesse der ``diskarchive.yaml`` (echte Archive: unter 1 MiB).
GRENZE_VERZEICHNIS = 16 << 20
#: Beiblaetter und ``.txt``, die ausgewertet werden.
_GRENZE_BEIBLATT = 4 << 20

VERZEICHNIS = "diskarchive.yaml"
FASSUNG = 1
NAMENSRAUM = uuid.uuid5(uuid.NAMESPACE_URL, "urn:diskkatalog")

_YAML = getattr(yaml, "CSafeLoader", yaml.SafeLoader)
# Verweise vervielfachen sich beim Auswerten (Alias-Bombe), tiefe Schachtelung
# sprengt den Stapel von libyaml.
_MAX_VERWEISE = 16
_MAX_TIEFE = 40
_MAX_KNOTEN = 2_000_000

_HEX64 = re.compile(r"[0-9a-fA-F]{64}")
_NAME = re.compile(r"[A-Za-z0-9_.+-]+")


def _defekt(text: str):
    raise ArchivDefekt(text)


@contextmanager
def _nur_eigene_fehler():
    try:
        yield
    except SammlungFehler:
        raise
    except zipfile.BadZipFile as e:
        raise ArchivDefekt(f"ZIP-Datei beschaedigt: {e}") from e
    except OSError as e:
        raise ArchivDefekt(f"Datei nicht lesbar: {e.strerror or e}") from e
    except yaml.YAMLError as e:
        raise ArchivDefekt(f"{VERZEICHNIS} ist kein gueltiges YAML: {e}") from e
    except Exception as e:      # fremde Eingabe: nichts anderes darf hinaus
        raise ArchivDefekt(f"Archiv nicht auswertbar ({type(e).__name__}: {e})") from e


# ─── ZIP ─────────────────────────────────────────────────────────────────────

def _pruefe_pfad(name: str) -> None:
    teile = name.split("/")
    if (not name or name.startswith("/") or "\\" in name or "\x00" in name
            or ".." in teile or re.match(r"[A-Za-z]:", name)):
        _defekt(f"unzulaessiger Pfad im Archiv: {name!r}")


class _Zip:
    """Eintraege lesen; die Entpackgrenze zaehlt die wirklich gelesenen Bytes."""

    def __init__(self, z: zipfile.ZipFile):
        self.z = z
        self.gelesen = 0

    def info(self, name: str) -> zipfile.ZipInfo:
        _pruefe_pfad(name)
        try:
            info = self.z.getinfo(name)
        except KeyError:
            _defekt(f"Eintrag fehlt im Archiv: {name}")
        # bzip2/LZMA entpackt zipfile ohne Obergrenze je Haeppchen.
        if info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            _defekt(f"nicht unterstuetztes Packverfahren: {name}")
        if info.flag_bits & 1:
            _defekt(f"verschluesselter Eintrag: {name}")
        return info

    def lies(self, name: str, grenze: int, behalten: bool = True):
        """(Bytes oder b'', Groesse, sha256)."""
        info = self.info(name)
        if info.file_size > grenze:
            _defekt(f"Eintrag zu gross: {name}")
        summe, stuecke, groesse = hashlib.sha256(), [], 0
        with self.z.open(info) as f:
            while True:
                stueck = f.read(1 << 16)
                if not stueck:
                    break
                groesse += len(stueck)
                self.gelesen += len(stueck)
                if groesse > grenze or self.gelesen > GRENZE_ENTPACKT:
                    _defekt(f"Entpackgrenze ueberschritten bei {name}")
                summe.update(stueck)
                if behalten:
                    stuecke.append(stueck)
        return b"".join(stuecke), groesse, summe.hexdigest()


# ─── YAML ────────────────────────────────────────────────────────────────────

def _lade_yaml(roh: bytes):
    text = roh.decode("utf-8")
    tiefe = verweise = knoten = 0
    for ereignis in yaml.parse(text, Loader=_YAML):
        knoten += 1
        if isinstance(ereignis, yaml.CollectionStartEvent):
            tiefe += 1
        elif isinstance(ereignis, yaml.CollectionEndEvent):
            tiefe -= 1
        elif isinstance(ereignis, yaml.AliasEvent):
            verweise += 1
        if tiefe > _MAX_TIEFE or verweise > _MAX_VERWEISE or knoten > _MAX_KNOTEN:
            _defekt(f"{VERZEICHNIS} ist zu verschachtelt oder zu gross")
    daten = yaml.load(text, Loader=_YAML)
    rest = [_MAX_KNOTEN]

    def zaehle(wert, tiefe):
        rest[0] -= 1
        if rest[0] < 0 or tiefe > _MAX_TIEFE:
            _defekt(f"{VERZEICHNIS} ist zu verschachtelt oder zu gross")
        if isinstance(wert, dict):
            for k, v in wert.items():
                zaehle(k, tiefe + 1)
                zaehle(v, tiefe + 1)
        elif isinstance(wert, (list, tuple, set)):
            for v in wert:
                zaehle(v, tiefe + 1)

    zaehle(daten, 0)
    return daten


# ─── Typpruefung ─────────────────────────────────────────────────────────────

def _tabelle(wert, wo: str) -> dict:
    if wert is None:
        return {}
    if not isinstance(wert, dict):
        _defekt(f"{wo}: Tabelle erwartet")
    return wert


def _liste(wert, wo: str) -> list:
    if wert is None:
        return []
    if not isinstance(wert, list):
        _defekt(f"{wo}: Liste erwartet")
    return wert


def _text(wert, wo: str) -> str:
    if wert is None:
        return ""
    if isinstance(wert, (datetime.date, datetime.datetime)):
        return wert.isoformat()
    if not isinstance(wert, (str, int, float)):
        _defekt(f"{wo}: Text erwartet")
    # Ersatzzeichen (\ud800) wuerden erst beim Speichern auffallen.
    return str(wert).encode("utf-8", "replace").decode("utf-8")


def _zahl(wert, wo: str) -> int:
    if isinstance(wert, bool) or not isinstance(wert, int) or not 0 <= wert < 1 << 62:
        _defekt(f"{wo}: ganze Zahl erwartet")
    return wert


def _wahr(wert, wo: str) -> bool:
    if wert is None:
        return False
    if not isinstance(wert, bool):
        _defekt(f"{wo}: true oder false erwartet")
    return wert


def _worte(wert, wo: str) -> list:
    """Liste von Woertern ohne Leere und Doppelte."""
    aus = []
    for w in _liste(wert, wo):
        w = _text(w, wo).strip()
        if w and w not in aus:
            aus.append(w)
    return aus


def _frei(wert):
    """Freie Angaben (``provenance``) als JSON-taugliche Werte."""
    if isinstance(wert, dict):
        return {_text(k, "provenance"): _frei(v) for k, v in wert.items()}
    if isinstance(wert, (list, tuple, set)):
        return [_frei(v) for v in wert]
    if isinstance(wert, str) or isinstance(wert, (datetime.date, datetime.datetime)):
        return _text(wert, "provenance")
    if wert is None or isinstance(wert, (bool, int)):
        return wert
    if isinstance(wert, float) and -1e300 < wert < 1e300:
        return wert
    return str(wert)


def _utc(wert: str) -> str:
    """ISO 8601 nach UTC ('...Z'); Unlesbares bleibt stehen."""
    try:
        zeit = datetime.datetime.fromisoformat(wert.replace("Z", "+00:00"))
        if zeit.tzinfo:
            zeit = zeit.astimezone(datetime.timezone.utc)
        return zeit.strftime("%Y-%m-%dT%H:%M:%SZ")
    except (ValueError, OverflowError):
        return wert


# ─── Inhaltsverzeichnis (.txt) alter Archive ─────────────────────────────────

_BELEGUNG = re.compile(r"(?m)^\S.*?   (\d{1,12}) KB belegt, (\d{1,12}) KB frei\s+"
                       r"\(von (\d{1,12}) KB\)[ \t]*$")


def _kopfzeile(kopf: str, feld: str) -> str:
    """Wert einer Kopfzeile; nur ein Name zaehlt, nie ein Rest der naechsten Zeile."""
    m = re.search(rf"(?m)^{feld}[ \t]+([^ \t\n]+)(?:[ \t]+\(nicht eindeutig erkannt\))?[ \t]*$",
                  kopf)
    return m.group(1) if m and _NAME.fullmatch(m.group(1)) else ""


def _aus_verzeichnis(satz: ArchivSatz, text: str) -> None:
    text = text.replace("\r\n", "\n")
    kopf = text.split("\nArchiviert", 1)[0]
    satz.format = katalog.format_aufloesen(_kopfzeile(kopf, "Format"))
    satz.dateisystem = katalog.dateisystem_aufloesen(_kopfzeile(kopf, "Dateisystem"))
    satz.fs_typ = katalog.fs_typ(satz.dateisystem)
    seiten = _BELEGUNG.findall(text)
    if seiten:
        satz.belegt, satz.frei, satz.gesamt = (1024 * sum(int(s[i]) for s in seiten)
                                               for i in range(3))


def _aus_disk(satz: ArchivSatz, disk: dict) -> None:
    satz.format = katalog.format_aufloesen(_text(disk.get("format"), "disk.format"))
    satz.dateisystem = katalog.dateisystem_aufloesen(
        _text(disk.get("filesystem"), "disk.filesystem"))
    satz.fs_typ = (katalog.familie(_text(disk.get("fs_type"), "disk.fs_type"))
                   or katalog.fs_typ(satz.dateisystem))
    seiten = [_tabelle(s, "disk.volumes") for s in _liste(disk.get("volumes"), "disk.volumes")]
    for feld, name in (("gesamt", "total"), ("belegt", "used"), ("frei", "free")):
        werte = [_zahl(s[name], f"disk.volumes.{name}") for s in seiten
                 if s.get(name) is not None]
        if werte:
            setattr(satz, feld, sum(werte))


# ─── Dateiangaben ────────────────────────────────────────────────────────────

def _fileinfo(text: str) -> dict:
    """``schluessel=wert`` je Zeile (core/filesystem/fileinfo.cpp)."""
    aus = {}
    for zeile in text.splitlines():
        if not zeile.startswith("#") and "=" in zeile:
            k, _, v = zeile.partition("=")
            aus[k] = v
    return aus


def _beiblatt(text: str) -> dict:
    """Sammelbeiblatt: ``<Dateiname> schluessel=wert ...`` je Zeile."""
    aus = {}
    for zeile in text.splitlines():
        if zeile.startswith("#") or not zeile.strip():
            continue
        # CP/M-Namen ohne Leerzeichen; der Dateiname endet vor dem ersten Schluessel.
        m = re.match(r"(.+?) ((?:typ|name|attr)=.*)$", zeile)
        if m:
            aus[m.group(1)] = dict(f.split("=", 1) for f in m.group(2).split() if "=" in f)
    return aus


def _unix_datum(sekunden) -> str:
    try:
        s = int(sekunden)
        if s <= 0:
            return ""
        zeit = datetime.datetime(1970, 1, 1) + datetime.timedelta(seconds=s)
        return zeit.strftime("%Y-%m-%dT%H:%M:%SZ")
    except (ValueError, TypeError, OverflowError):
        return ""


_UNIX_ART = {0o040000: "d", 0o020000: "c", 0o060000: "b", 0o010000: "p", 0o100000: "-"}


def _angaben_setzen(datei: DateiSatz, roh: dict) -> None:
    """Rohangaben einer der drei Quellen in typ/attribute/datum umsetzen."""
    def wert(k):
        v = str(roh.get(k) or "")
        return "" if v == "-" else v

    if "mode" in roh or "mtime" in roh:          # UNIX (WEGA, tar)
        art = str(roh.get("art") or "")
        if not art:
            try:
                art = _UNIX_ART.get(int(str(roh.get("mode")), 8) & 0o170000, "")
            except ValueError:
                art = ""
        datei.typ = art
        datei.attribute = str(roh.get("mode") or "")
        datei.datum = _unix_datum(roh.get("mtime"))
        return
    datei.typ = wert("typ")
    datei.attribute = wert("eig") or wert("attr")
    datei.datum = (wert("geaend") or wert("erst")).replace("_", " ").strip() or wert("datum")


def _dateiangaben(dateien, zip_: _Zip, beiblaetter: set, wurzel: str) -> None:
    sammel = {}

    def lies(pfad):
        return zip_.lies(pfad, _GRENZE_BEIBLATT)[0].decode("utf-8", "replace")

    for datei, unix in dateien:
        einzeln = datei.pfad + ".fileinfo"
        if einzeln in beiblaetter:
            _angaben_setzen(datei, _fileinfo(lies(einzeln)))
            continue
        ordner = "/".join(p for p in (wurzel, datei.ordner) if p)
        if ordner not in sammel:
            tabelle = {}
            for name in ("udos-dateiangaben.txt", "cpm-dateiangaben.txt"):
                pfad = f"{ordner}/{name}" if ordner else name
                if pfad in beiblaetter:
                    tabelle.update(_beiblatt(lies(pfad)))
            sammel[ordner] = tabelle
        if datei.name in sammel[ordner]:
            _angaben_setzen(datei, sammel[ordner][datei.name])
        elif unix:
            _angaben_setzen(datei, unix)


# ─── Das Archiv ──────────────────────────────────────────────────────────────

def _sha_datei(pfad: Path) -> str:
    h = hashlib.sha256()
    with open(pfad, "rb") as f:
        for stueck in iter(lambda: f.read(1 << 20), b""):
            h.update(stueck)
    return h.hexdigest()


def _geprueft(zip_: _Zip, angabe: dict, wo: str, behalten: bool = False):
    """Den Eintrag einer Angabe ``{path, size, sha256}`` lesen und gegenrechnen."""
    pfad = angabe.get("path")
    soll = angabe.get("sha256")
    if not isinstance(pfad, str) or not isinstance(soll, str) or not _HEX64.fullmatch(soll):
        _defekt(f"{wo}: path/sha256 fehlt oder ist unbrauchbar")
    roh, groesse, ist = zip_.lies(pfad, GRENZE_ENTPACKT, behalten)
    if ist != soll.lower():
        _defekt(f"Pruefsumme stimmt nicht: {pfad}")
    if angabe.get("size") is not None and _zahl(angabe["size"], wo) != groesse:
        _defekt(f"Groesse stimmt nicht: {pfad}")
    return pfad, groesse, ist, roh


def _anzeige(satz: ArchivSatz, dateiname: str) -> str:
    herkunft = satz.herkunft
    name = herkunft.get("set_name")
    name = " ".join(name.split()) if isinstance(name, str) else ""
    nr = herkunft.get("disk_index")
    if name and isinstance(nr, (int, str)) and str(nr).strip():
        name = f"{name} (Diskette {nr})"
    etikett = herkunft.get("web_label")
    etikett = etikett if isinstance(etikett, str) else ""
    for kandidat in (satz.titel, satz.beschriftung, name, etikett):
        kandidat = " ".join(kandidat.split())
        if kandidat:
            return kandidat[:200]
    stamm = dateiname[:-4] if dateiname.lower().endswith(".zip") else dateiname
    return (stamm or dateiname).encode("utf-8", "replace").decode("utf-8")


def lies_archiv(pfad, *, bekannt=frozenset(), mit_text=True) -> ArchivSatz:
    """Ein Archiv lesen und vollstaendig pruefen.

    ``bekannt``: sha256, deren ``InhaltSatz`` der Aufrufer schon hat - sie werden geprueft,
    aber nicht analysiert und fehlen in ``inhalte``.

    Raises:
        KeinArchiv: eine .zip ohne ``diskarchive.yaml``.
        ArchivDefekt: alles andere.
    """
    pfad = Path(pfad)
    with _nur_eigene_fehler():
        with zipfile.ZipFile(pfad) as z:
            return _lies(pfad, _Zip(z), bekannt, mit_text)


def _lies(pfad: Path, zip_: _Zip, bekannt, mit_text: bool) -> ArchivSatz:
    infos = zip_.z.infolist()
    namen = {i.filename for i in infos}
    if VERZEICHNIS not in namen:
        raise KeinArchiv()
    if len(infos) > GRENZE_EINTRAEGE:
        _defekt("zu viele Eintraege")
    if sum(i.file_size for i in infos) > GRENZE_ENTPACKT:
        _defekt("entpackt zu gross")
    if len(namen) != len(infos):
        _defekt("doppelte Eintraege im Archiv")
    for i in infos:
        _pruefe_pfad(i.filename)

    d = _tabelle(_lade_yaml(zip_.lies(VERZEICHNIS, GRENZE_VERZEICHNIS)[0]), VERZEICHNIS)
    fassung = d.get("diskarchive")
    if not isinstance(fassung, int):
        _defekt(f"{VERZEICHNIS}: Fassung fehlt")
    if fassung > FASSUNG:
        _defekt(f"Archiv der neueren Fassung {fassung} - bitte das Programm aktualisieren")

    collection = _tabelle(d.get("collection"), "collection")
    satz = ArchivSatz(kennung="", kennung_abgeleitet=False, anzeige="")
    satz.titel = _text(collection.get("title"), "collection.title").strip()
    satz.beschreibung = _text(collection.get("description"), "collection.description")
    satz.schlagworte = _worte(collection.get("tags"), "collection.tags")
    satz.rechner = _worte(collection.get("machines"), "collection.machines")
    satz.betriebssystem = _text(collection.get("os"), "collection.os")
    satz.ort = _text(collection.get("location"), "collection.location")
    satz.privat = _wahr(collection.get("private"), "collection.private")
    satz.herkunft = _frei(_tabelle(d.get("provenance"), "provenance"))
    satz.beschriftung = _text(d.get("label"), "label")
    satz.quelle = _text(d.get("source"), "source")
    satz.erstellt = _utc(_text(d.get("created"), "created"))
    satz.transfer = _text(d.get("transfer"), "transfer") or "binary"
    satz.generator = _text(d.get("generator"), "generator")

    # Abbilder (bei einem tar-Satz in Stromreihenfolge)
    abbilder = []
    if d.get("tar_satz") is not None:
        teile = [_tabelle(b, "tar_satz.images") for b in
                 _liste(_tabelle(d["tar_satz"], "tar_satz").get("images"), "tar_satz.images")]
        abbilder = sorted(teile, key=lambda b: _zahl(b.get("index"), "tar_satz.index"))
    elif d.get("image") is not None:
        abbilder = [_tabelle(d["image"], "image")]
    for nr, angabe in enumerate(abbilder, 1):
        p, groesse, sha, _ = _geprueft(zip_, angabe, "image")
        satz.abbilder.append(AbbildSatz(nr, p, groesse, sha))

    verzeichnis = b""
    if d.get("catalogue") is not None:
        angabe = _tabelle(d["catalogue"], "catalogue")
        satz.verzeichnis_pfad, _, _, verzeichnis = _geprueft(zip_, angabe, "catalogue", True)

    satz.hat_disk = d.get("disk") is not None
    if satz.hat_disk:
        _aus_disk(satz, _tabelle(d["disk"], "disk"))
    else:
        _aus_verzeichnis(satz, verzeichnis.decode("utf-8", "replace"))

    wurzel = _text(d.get("files_root"), "files_root") or "dateien"
    dateien = []
    for angabe in _liste(d.get("files"), "files"):
        angabe = _tabelle(angabe, "files")
        p, groesse, sha, roh = _geprueft(zip_, angabe, "files", True)
        name = _text(angabe.get("name"), "files.name") or p.rsplit("/", 1)[-1]
        datei = DateiSatz(pfad=p, ordner=_text(angabe.get("dir"), "files.dir"), name=name,
                          groesse=groesse, sha256=sha,
                          disk_name=_text(angabe.get("disk_name"), "files.disk_name"),
                          beschaedigt=_wahr(angabe.get("damaged"), "files.damaged"))
        satz.dateien.append(datei)
        dateien.append((datei, _tabelle(angabe.get("unix"), "files.unix")))
        if sha not in bekannt and sha not in satz.inhalte:
            if mit_text:
                satz.inhalte[sha] = textinhalt.analysiere(roh, sha)
            else:
                inhalt = textinhalt.analysiere(roh, sha)
                satz.inhalte[sha] = InhaltSatz(sha, groesse, inhalt.art, inhalt.kodierung)

    beiblaetter = set()
    for angabe in _liste(d.get("attachments"), "attachments"):
        beiblaetter.add(_geprueft(zip_, _tabelle(angabe, "attachments"), "attachments")[0])
    _dateiangaben(dateien, zip_, beiblaetter, wurzel)

    if satz.dateien and not any(f.beschaedigt for f in satz.dateien):
        zeilen = sorted(f"{f.ordner}\0{f.name}\0{f.sha256}\n" for f in satz.dateien)
        satz.inhalt_sha256 = hashlib.sha256(
            "".join(zeilen).encode("utf-8", "replace")).hexdigest()

    satz.kennung = _text(collection.get("id"), "collection.id").strip()
    if not satz.kennung:
        satz.kennung_abgeleitet = True
        if len(satz.abbilder) == 1:
            grund = "abbild:" + satz.abbilder[0].sha256
        elif satz.abbilder:
            grund = "satz:" + ",".join(a.sha256 for a in satz.abbilder)
        elif satz.inhalt_sha256:
            grund = "inhalt:" + satz.inhalt_sha256
        else:
            grund = "zip:" + _sha_datei(pfad)
        satz.kennung = str(uuid.uuid5(NAMENSRAUM, grund))
    satz.anzeige = _anzeige(satz, pfad.name)
    return satz


def lies_eintrag(pfad, eintrag: str, sha256=None, grenze: int = 64 << 20) -> bytes:
    """Einen Eintrag fuer Vorschau/Download lesen; mit ``sha256`` wird gegengerechnet."""
    with _nur_eigene_fehler():
        with zipfile.ZipFile(pfad) as z:
            roh, _, ist = _Zip(z).lies(eintrag, grenze)
    if sha256 and ist != sha256.lower():
        _defekt(f"Pruefsumme stimmt nicht: {eintrag}")
    return roh
