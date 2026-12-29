"""Archive aendern: Angaben pflegen und neu auslesen (AP A7).

Die Archive sind ECHT (``create_archive`` aus Fixtures); "alte" Archive entstehen daraus
durch Zuruecknehmen dessen, was aeltere Fassungen nicht schrieben (``_umbauen``).
"""

from __future__ import annotations

import hashlib
import json
import os
import random
import signal
import subprocess
import sys
import zipfile
from pathlib import Path

import pytest
import yaml

from app.disktool import archiv_aendern, archive
from app.disktool.archiv_aendern import ArchivGeaendert, angaben_aendern, neu_auslesen
from app.diskkatalog.archivleser import lies_archiv
from app.diskkatalog.modelle import ArchivDefekt, KeinArchiv, SammlungFehler
from conftest import FIXTURE_DISKS, PROJECT_ROOT, requires_disk
from diskkatalog_hilfe import baue_archiv

YAML = archive.INVENTAR_DATEI
CPM = "cpa_cpa780_k5601_noclock.hfe"
UDOS = "udos_boot_scp.hfe"


def _sha(p) -> str:
    return hashlib.sha256(p if isinstance(p, bytes) else Path(p).read_bytes()).hexdigest()


def _inhalt(pfad) -> dict:
    with zipfile.ZipFile(pfad) as z:
        return {i.filename: z.read(i) for i in z.infolist()}


def _kopf(pfad) -> list:
    """Alles ausser dem Inhalt: Reihenfolge, Zeiten, Attribute."""
    with zipfile.ZipFile(pfad) as z:
        return [(i.filename, i.date_time, i.external_attr, i.create_system, i.compress_type)
                for i in z.infolist()]


def _yaml(pfad) -> dict:
    return yaml.safe_load(_inhalt(pfad)[YAML])


def _txt(pfad) -> str:
    d = _yaml(pfad)
    return _inhalt(pfad)[d["catalogue"]["path"]].decode("utf-8")


def _umbauen(pfad, aendern=None, ersetzen=None, dazu=None, weg=()):
    """Archiv umschreiben: ``aendern(dict)``, Eintraege ersetzen (samt Pruefsummen), dazu, weg."""
    inhalt = _inhalt(pfad)
    d = yaml.safe_load(inhalt[YAML])
    kopf = inhalt[YAML].decode("utf-8").split("diskarchive:")[0]
    inhalt.update(dazu or {})
    for name, roh in (ersetzen or {}).items():
        inhalt[name] = roh
        angaben = ([d.get("image"), d.get("catalogue")] + d["files"] + d["attachments"]
                   + (d.get("tar_satz") or {}).get("images", []))
        for a in angaben:
            if a and a["path"] == name:
                a.update(size=len(roh), sha256=_sha(roh))
    if aendern:
        aendern(d)
    inhalt[YAML] = (kopf + yaml.safe_dump(d, sort_keys=False, allow_unicode=True)).encode()
    with zipfile.ZipFile(pfad, "w", zipfile.ZIP_DEFLATED) as z:
        for name, roh in inhalt.items():
            if name not in weg:
                z.writestr(name, roh)


def _alt_machen(pfad):
    """Stand vor A1: kein ``disk:``, kein ``generator`` von heute, alter Formatname im .txt."""
    d = _yaml(pfad)
    name = d["catalogue"]["path"]
    txt = _inhalt(pfad)[name].decode("utf-8")
    zeilen = txt.split("\n")
    zeilen = [("Abbild        original.img" if z.startswith("Abbild ") else
               "Archiviert    2020-01-02 03:04" if z.startswith("Archiviert ") else z)
              for z in zeilen]

    def aendern(x):
        del x["disk"]
        x["generator"] = "k1520DiskTool (alt)"
        x["source"] = "original.img"

    _umbauen(pfad, aendern, {name: "\n".join(zeilen).encode("utf-8")})


def _archiv(tmp_path, abbild=CPM, name="a.zip", **kw) -> Path:
    from app.core_binding.k1520disk import DiskTool
    with DiskTool.open(FIXTURE_DISKS / abbild) as d:
        return archive.create_archive(d, tmp_path / name, **kw)


@pytest.fixture(scope="module")
def vorlage(tmp_path_factory):
    """Ein CP/M-Archiv mit Herkunft, Beilage und Beschriftung - einmal gebaut."""
    return _archiv(tmp_path_factory.mktemp("vorlage"), bezeichnung="Probe 1",
                   provenance={"set_name": "Satz A", "hinweise": ["eins", "zwei"],
                               "eigenes": "frei"},
                   beilagen={"lies.txt": "Beschreibung\n"}).read_bytes()


@pytest.fixture
def cpm(vorlage, tmp_path):
    p = tmp_path / "a.zip"
    p.write_bytes(vorlage)
    return p


VOLL = {"titel": "Grundsoftware", "beschreibung": "Zeile eins\n\nZeile drei",
        "schlagworte": ["system", " text ", "system"], "rechner": ["k8915"],
        "betriebssystem": "SCPX 8915", "ort": "Kasten 3, Fach 12", "privat": True,
        "beschriftung": "Neue Beschriftung",
        "herkunft": {"note": "Flohmarkt", "eigenes": None}}


def _nur_yaml_und_txt_geaendert(vor: dict, nach: dict, txt: str):
    assert list(vor) == list(nach)
    assert [n for n in vor if vor[n] != nach[n]] in ([YAML], [txt, YAML])


# ─── angaben_aendern ─────────────────────────────────────────────────────────

def test_modul_laedt_keine_native_bibliothek():
    code = ("import sys, app.disktool.archiv_aendern; "
            "print('app.core_binding.k1520disk' in sys.modules)")
    aus = subprocess.run([sys.executable, "-c", code], cwd=PROJECT_ROOT, text=True,
                         capture_output=True, check=True)
    assert aus.stdout.strip() == "False"


@requires_disk
def test_jede_angabe_setzen_und_alles_andere_bleibt_bytegleich(cpm):
    vor, kopf, alt = _inhalt(cpm), _kopf(cpm), lies_archiv(cpm)
    txt_name = _yaml(cpm)["catalogue"]["path"]
    summe = angaben_aendern(cpm, VOLL)
    assert summe == _sha(cpm)
    nach = _inhalt(cpm)
    _nur_yaml_und_txt_geaendert(vor, nach, txt_name)
    geaendert = {YAML, txt_name}
    assert [k for k in _kopf(cpm) if k[0] not in geaendert] == \
        [k for k in kopf if k[0] not in geaendert]
    assert [k[0] for k in _kopf(cpm)] == [k[0] for k in kopf]

    satz = lies_archiv(cpm)
    assert (satz.titel, satz.beschreibung) == ("Grundsoftware", "Zeile eins\n\nZeile drei")
    assert satz.schlagworte == ["system", "text"] and satz.rechner == ["k8915"]
    assert (satz.betriebssystem, satz.ort, satz.privat) == ("SCPX 8915", "Kasten 3, Fach 12", True)
    assert satz.beschriftung == "Neue Beschriftung"
    assert satz.herkunft == {"set_name": "Satz A", "hinweise": ["eins", "zwei"], "note": "Flohmarkt"}
    assert satz.kennung == alt.kennung and not satz.kennung_abgeleitet
    assert satz.abbilder == alt.abbilder and satz.dateien == alt.dateien
    # Kommentarkopf der yaml bleibt
    kopfzeilen = vor[YAML].split(b"diskarchive: 1")[0]
    assert kopfzeilen.startswith(b"# k1520DiskTool") and nach[YAML].startswith(kopfzeilen)

    txt = _txt(cpm)
    assert "Beschriftung  Neue Beschriftung\n" in txt and "Probe 1\n" not in txt.split("Archiviert")[0]
    assert txt.count("EINORDNUNG\n") == 1 and txt.count("HERKUNFT / BESCHREIBUNG\n") == 1
    assert "Titel          Grundsoftware\n" in txt and "Privat         ja\n" in txt
    assert "Bemerkung      Flohmarkt\n" in txt and "eigenes" not in txt
    assert "Beiblaetter    lies.txt\n" in txt


@requires_disk
def test_mehrfaches_aendern_haeuft_nichts_an_und_loeschen_stellt_das_txt_wieder_her(cpm):
    original = _txt(cpm)
    angaben_aendern(cpm, VOLL)
    einmal = _txt(cpm)
    angaben_aendern(cpm, {"titel": "Zweiter"})
    angaben_aendern(cpm, {"titel": "Grundsoftware"})
    assert _txt(cpm) == einmal
    kennung = _yaml(cpm)["collection"]["id"]

    angaben_aendern(cpm, {"titel": "", "beschreibung": None, "schlagworte": [], "rechner": [],
                          "betriebssystem": "", "ort": "", "privat": False,
                          "beschriftung": "Probe 1",
                          "herkunft": {"note": "", "eigenes": "frei"}})
    d = _yaml(cpm)
    # leerer Abschnitt verschwindet; die Kennung ist dieselbe wie vorher
    assert "collection" not in d
    assert lies_archiv(cpm).kennung == kennung
    assert d["label"] == "Probe 1" and d["provenance"]["eigenes"] == "frei"
    assert "EINORDNUNG" not in _txt(cpm) and _txt(cpm) == original


@requires_disk
def test_einzelne_angabe_entfernt_nur_ihren_schluessel(cpm):
    angaben_aendern(cpm, VOLL)
    angaben_aendern(cpm, {"ort": ""})
    c = _yaml(cpm)["collection"]
    assert "location" not in c and c["title"] == "Grundsoftware"
    assert "Kasten 3" not in _txt(cpm)


@requires_disk
def test_herkunft_und_beschriftung_ganz_loeschen(cpm):
    angaben_aendern(cpm, {"beschriftung": "", "herkunft": {"set_name": None, "hinweise": None,
                                                           "eigenes": None}})
    d = _yaml(cpm)
    assert "provenance" not in d and d["label"] == ""
    txt = _txt(cpm)
    assert "Beschriftung" not in txt and "Satz A" not in txt
    # die Beilage bleibt genannt
    assert "Beiblaetter    lies.txt" in txt
    lies_archiv(cpm)


@requires_disk
def test_kennung_argument_nur_solange_keine_da_ist(cpm):
    angaben_aendern(cpm, {"titel": "x"}, kennung="meine-kennung")
    assert lies_archiv(cpm).kennung == "meine-kennung"
    angaben_aendern(cpm, {"titel": "y"}, kennung="andere")
    assert lies_archiv(cpm).kennung == "meine-kennung"
    # eine fremde Kennung bleibt auch ohne weitere Angaben stehen
    angaben_aendern(cpm, {"titel": ""})
    assert _yaml(cpm)["collection"] == {"id": "meine-kennung"}


@requires_disk
def test_ohne_wirkung_wird_nicht_geschrieben(cpm):
    angaben_aendern(cpm, {"titel": "x", "schlagworte": ["a"]})
    roh, stand = cpm.read_bytes(), cpm.stat().st_mtime_ns
    for nichts in ({}, {"titel": " x "}, {"schlagworte": ["a", "a"]}, {"ort": ""},
                   {"privat": False}, {"beschriftung": "Probe 1"},
                   {"herkunft": {"gibtsnicht": None}}, {"herkunft": None}):
        assert angaben_aendern(cpm, nichts) == _sha(roh)
    assert cpm.read_bytes() == roh and cpm.stat().st_mtime_ns == stand


@requires_disk
def test_veraltet_schreibt_nichts(cpm):
    roh = cpm.read_bytes()
    with pytest.raises(ArchivGeaendert) as e:
        angaben_aendern(cpm, {"titel": "x"}, erwartet_sha256="0" * 64)
    assert e.value.kennung == "veraltet" and cpm.read_bytes() == roh
    angaben_aendern(cpm, {"titel": "x"}, erwartet_sha256=_sha(roh).upper())
    assert lies_archiv(cpm).titel == "x"


@requires_disk
def test_fremde_aenderung_waehrend_des_schreibens_wird_nicht_ueberschrieben(cpm, monkeypatch):
    echt = os.fsync

    def dazwischen(fd):
        echt(fd)
        cpm.write_bytes(cpm.read_bytes() + b"fremd")

    monkeypatch.setattr(archive.os, "fsync", dazwischen)
    vorher = cpm.read_bytes()
    with pytest.raises(ArchivGeaendert):
        angaben_aendern(cpm, {"titel": "x"})
    assert cpm.read_bytes() == vorher + b"fremd"
    assert [p.name for p in cpm.parent.iterdir()] == ["a.zip"]


@pytest.mark.parametrize("falsch", [
    {"farbe": "rot"}, {"titel": 3}, {"titel": "x" * 201}, {"titel": "a\nb"}, {"ort": "a\x00"},
    {"beschreibung": "x" * 20001}, {"beschreibung": "a\x1b"}, {"beschriftung": "\ud800"},
    {"schlagworte": "system"}, {"schlagworte": [1]}, {"schlagworte": ["x" * 61]},
    {"rechner": [f"r{i}" for i in range(51)]}, {"privat": "ja"}, {"herkunft": []},
    {"herkunft": {"Gross": "x"}}, {"herkunft": {"a": {"b": 1}}},
    {"herkunft": {"a": "x" * 20001}}, ["titel"]])
def test_fachregeln(tmp_path, falsch):
    p = baue_archiv(tmp_path / "a.zip")
    roh = p.read_bytes()
    with pytest.raises(SammlungFehler) as e:
        angaben_aendern(p, falsch)
    assert e.value.kennung == "angaben_ungueltig" and p.read_bytes() == roh


def test_grenzwerte_sind_erlaubt(tmp_path):
    p = baue_archiv(tmp_path / "a.zip")
    angaben_aendern(p, {"titel": "x" * 200, "beschreibung": "y" * 20000,
                        "schlagworte": [f"{i:060d}" for i in range(50)]})
    assert len(lies_archiv(p).schlagworte) == 50


def test_altes_archiv_unbekannte_schluessel_und_leere_ordner_bleiben(tmp_path):
    p = baue_archiv(tmp_path / "a.zip", disk=None, label="Alt",
                    collection={"eigener": 1}, aendern=lambda d: d.update(kuenftig={"a": [1]}))
    with zipfile.ZipFile(p, "a") as z:
        z.writestr("dateien/Side1/", "")
    z_vorher, kopf = _inhalt(p), _kopf(p)
    txt_vorher = _txt(p)
    angaben_aendern(p, {"titel": "T"})
    d = _yaml(p)
    assert d["kuenftig"] == {"a": [1]} and d["collection"]["eigener"] == 1 and "disk" not in d
    assert [k[0] for k in _kopf(p)] == [k[0] for k in kopf]
    assert z_vorher["dateien/Side1/"] == _inhalt(p)["dateien/Side1/"]
    neu = _txt(p)
    block = f"EINORDNUNG\n{'-' * 70}\nTitel          T\n\n"
    assert block in neu and neu.replace(block, "") == txt_vorher
    assert lies_archiv(p).titel == "T"


def test_txt_mit_crlf_bleibt_crlf(tmp_path):
    p = baue_archiv(tmp_path / "a.zip")
    name = _yaml(p)["catalogue"]["path"]
    _umbauen(p, ersetzen={name: _inhalt(p)[name].replace(b"\n", b"\r\n")})
    angaben_aendern(p, {"titel": "T", "beschriftung": "B"})
    roh = _inhalt(p)[name]
    assert roh.count(b"\n") == roh.count(b"\r\n") and b"Beschriftung  B\r\n" in roh
    lies_archiv(p)


def test_ohne_verzeichnis_geht_es_auch(tmp_path):
    p = baue_archiv(tmp_path / "a.zip", aendern=lambda d: d.pop("catalogue"))
    angaben_aendern(p, {"titel": "T"})
    assert lies_archiv(p).titel == "T"


def test_fehlerwege(tmp_path):
    with pytest.raises(SammlungFehler) as e:
        angaben_aendern(tmp_path / "weg.zip", {"titel": "x"})
    assert e.value.kennung == "nicht_gefunden"
    kein = tmp_path / "k.zip"
    with zipfile.ZipFile(kein, "w") as z:
        z.writestr("x", "y")
    with pytest.raises(KeinArchiv):
        angaben_aendern(kein, {"titel": "x"})
    muell = tmp_path / "m.zip"
    muell.write_bytes(b"kein zip")
    with pytest.raises(ArchivDefekt):
        angaben_aendern(muell, {"titel": "x"})
    defekt = baue_archiv(tmp_path / "d.zip", aendern=lambda d: d["image"].update(sha256="0" * 64))
    roh = defekt.read_bytes()
    with pytest.raises(ArchivDefekt):
        angaben_aendern(defekt, {"titel": "x"})
    assert defekt.read_bytes() == roh


@pytest.mark.skipif(os.name == "nt", reason="Rechte und Verweise wie unter UNIX")
def test_rechte_und_verweis_bleiben(tmp_path):
    p = baue_archiv(tmp_path / "a.zip")
    p.chmod(0o640)
    verweis = tmp_path / "v.zip"
    verweis.symlink_to(p)
    angaben_aendern(verweis, {"titel": "x"})
    assert verweis.is_symlink() and p.stat().st_mode & 0o777 == 0o640
    assert lies_archiv(p).titel == "x"


# ─── neu_auslesen ────────────────────────────────────────────────────────────

def _bleibt(vor: Path, nach: Path):
    """Was das Neu-Auslesen nie anfassen darf."""
    a, b = _inhalt(vor), _inhalt(nach)
    for name in a:
        if not name.startswith("dateien/") and name != YAML and not name.endswith(".txt"):
            assert a[name] == b[name], name
    da, db = _yaml(vor), _yaml(nach)
    for k in ("label", "source", "created", "transfer", "provenance", "source_container",
              "collection", "image", "kuenftig"):
        assert da.get(k) == db.get(k), k
    assert [x for x in da["attachments"] if not x["path"].startswith("dateien/")] == \
        [x for x in db["attachments"] if not x["path"].startswith("dateien/")]


@requires_disk
@pytest.mark.parametrize("abbild", [CPM, UDOS])
def test_altes_archiv_wird_aufgefrischt(tmp_path, abbild):
    p = _archiv(tmp_path, abbild, bezeichnung="Alt 1", provenance={"set_name": "S"},
                beilagen={"lies.txt": "b\n"})
    _umbauen(p, lambda d: d.update(kuenftig=7))
    _alt_machen(p)
    angaben_aendern(p, {"titel": "T", "schlagworte": ["x"], "ort": "hier"})
    vor = tmp_path / "vor.zip"
    vor.write_bytes(p.read_bytes())

    erg = neu_auslesen(p)
    assert erg["uebernommen"] and erg["geaendert"] and not erg["verlust"], erg
    assert erg["dateien"] == {"neu": [], "fehlt": [], "anders": []}
    assert erg["format"][0] == erg["format"][1] != ""
    _bleibt(vor, p)
    d = _yaml(p)
    assert d["refreshed"] and d["disk"]["filesystem"] and d["generator"] != "k1520DiskTool (alt)"
    a, b = _inhalt(vor), _inhalt(p)
    assert {n: v for n, v in a.items() if n.startswith("dateien/")} == \
        {n: v for n, v in b.items() if n.startswith("dateien/")}

    satz, alt = lies_archiv(p), lies_archiv(vor)
    assert satz.hat_disk and satz.titel == "T" and satz.ort == "hier"
    assert satz.kennung == alt.kennung and satz.dateien == alt.dateien
    assert satz.erstellt == alt.erstellt

    txt = _txt(p)
    kopf = txt.split("\n\n")
    assert "Abbild        original.img\n" in txt and "Alt_1.hfe\nFormat" not in txt
    assert "Archiviert    2020-01-02 03:04\nAufgefrischt  " in kopf[1]
    assert txt.count("EINORDNUNG\n") == 1 and txt.count("HERKUNFT / BESCHREIBUNG\n") == 1
    assert "Beiblaetter    lies.txt" in txt

    # ein zweites Mal: nichts haeuft sich an, nichts gilt als geaendert
    erg = neu_auslesen(p)
    assert erg["uebernommen"] and not erg["geaendert"] and erg["hinweise"] == []
    def ohne_zeit(t):
        return [z for z in t.split("\n") if not z.startswith("Aufgefrischt ")]
    assert ohne_zeit(_txt(p)) == ohne_zeit(txt)


@requires_disk
def test_wega_archiv(tmp_path):
    from app.core_binding.k1520disk import DiskTool
    quelle = tmp_path / "q"
    (quelle / "bin").mkdir(parents=True)
    (quelle / "bin" / "ls").write_bytes(b"\x01\x02" * 700)
    (quelle / "motd").write_bytes(b"hallo\n")
    img = tmp_path / "w.hfe"
    with DiskTool.create(img, "wega_ds80_9x512") as d:
        d.set_read_only(False)
        d.insert(str(quelle / "motd"), "motd")
        d.insert(str(quelle / "bin" / "ls"), "bin/ls")
        d.flush()
    with DiskTool.open(img) as d:
        p = archive.create_archive(d, tmp_path / "w.zip", bezeichnung="wega")
    vor = tmp_path / "vor.zip"
    vor.write_bytes(p.read_bytes())
    erg = neu_auslesen(p)
    assert erg["uebernommen"] and not erg["verlust"] and not erg["geaendert"], erg
    _bleibt(vor, p)
    assert lies_archiv(p).dateien == lies_archiv(vor).dateien
    assert "tar-Satz" not in _txt(p)


@requires_disk
def test_satzarchiv(tmp_path):
    from app.core_binding.k1520disk import DiskTool
    gross = bytes((9 + i * 7) & 0xFF for i in range(220000))
    (tmp_path / "gross.bin").write_bytes(gross)
    with DiskTool.tar_satz_neu("ss40_16x256", tmp_path / "satz.img") as t:
        t.insert(str(tmp_path / "gross.bin"), "gross.bin")
        namen = t.tar_satz_speichern()["geschrieben"]
    assert len(namen) == 2
    with DiskTool.open_tar_satz_format(namen, "ss40_16x256") as d:
        p = archive.create_archive(d, tmp_path / "s.zip", satz_abbilder=d.tar_satz_dateien)
    angaben_aendern(p, {"titel": "Satz"})
    vor = tmp_path / "vor.zip"
    vor.write_bytes(p.read_bytes())
    erg = neu_auslesen(p)
    assert erg["uebernommen"] and not erg["verlust"], erg
    _bleibt(vor, p)
    assert _yaml(p)["tar_satz"] == _yaml(vor)["tar_satz"]
    satz = lies_archiv(p)
    assert [a.sha256 for a in satz.abbilder] == [_sha(n) for n in namen]
    assert satz.dateien[0].sha256 == _sha(gross) and satz.titel == "Satz"
    txt = _txt(p)
    assert "1. satz1.img" in txt and "Titel          Satz" in txt


@requires_disk
def test_satz_der_sich_nicht_oeffnen_laesst(tmp_path, cpm):
    def aendern(d):
        d["tar_satz"] = {"format": "ss40_16x256", "images": [dict(index=1, **d.pop("image"))]}

    _umbauen(cpm, aendern)
    roh = cpm.read_bytes()
    with pytest.raises(SammlungFehler) as e:
        neu_auslesen(cpm)
    assert e.value.kennung == "abbild_fehler" and cpm.read_bytes() == roh


def _verlustfall(cpm):
    """Das alte Archiv fuehrt eine Datei mehr und eine mit anderem Inhalt."""
    erste = _yaml(cpm)["files"][0]
    mehr = b"nur im alten Archiv"

    def aendern(d):
        d["files"].append({"path": "dateien/ZUVIEL.TXT", "dir": "", "name": "ZUVIEL.TXT",
                           "size": len(mehr), "sha256": _sha(mehr)})

    _umbauen(cpm, aendern, {erste["path"]: b"anders"}, dazu={"dateien/ZUVIEL.TXT": mehr})
    return erste["name"]


@requires_disk
def test_verlust_haelt_an(cpm):
    name = _verlustfall(cpm)
    roh, stand = cpm.read_bytes(), cpm.stat().st_mtime_ns
    erg = neu_auslesen(cpm)
    assert erg["verlust"] and erg["geaendert"] and not erg["uebernommen"]
    assert erg["dateien"] == {"neu": [], "fehlt": ["ZUVIEL.TXT"], "anders": [name]}
    assert cpm.read_bytes() == roh and cpm.stat().st_mtime_ns == stand
    assert [p.name for p in cpm.parent.iterdir()] == ["a.zip"]

    assert not neu_auslesen(cpm, probelauf=True, verlust_erlaubt=True)["uebernommen"]
    assert cpm.read_bytes() == roh

    assert neu_auslesen(cpm, verlust_erlaubt=True)["uebernommen"]
    assert "dateien/ZUVIEL.TXT" not in _inhalt(cpm)
    assert name in [f.name for f in lies_archiv(cpm).dateien]


@requires_disk
def test_beschaedigte_datei_mit_neuem_inhalt_ist_kein_verlust(cpm):
    erste = _yaml(cpm)["files"][0]
    _umbauen(cpm, lambda d: d["files"][0].update(damaged=True), {erste["path"]: b"halb"})
    erg = neu_auslesen(cpm)
    assert erg["uebernommen"] and not erg["verlust"]
    assert erg["dateien"]["anders"] == [erste["name"]]
    assert any("beschädigt" in h for h in erg["hinweise"])


@requires_disk
def test_neue_datei_ist_kein_verlust_und_unbekanntes_bleibt(cpm):
    erste = _yaml(cpm)["files"][0]
    _umbauen(cpm, lambda d: d["files"].pop(0), weg=(erste["path"],),
             dazu={"dateien/VON.HAND": b"dazugelegt"})
    erg = neu_auslesen(cpm)
    assert erg["uebernommen"] and not erg["verlust"]
    assert erg["dateien"]["neu"] == [erste["name"]]
    assert _inhalt(cpm)["dateien/VON.HAND"] == b"dazugelegt"
    assert any("VON.HAND" in h for h in erg["hinweise"])


@requires_disk
def test_kein_dateisystem_mehr_ist_verlust(tmp_path, cpm):
    from app.core_binding.k1520disk import DiskTool
    img, hfe = tmp_path / "z.img", tmp_path / "z.hfe"
    random.seed(1)
    img.write_bytes(bytes(random.getrandbits(8) for _ in range(819200)))
    with DiskTool.open_raw(img) as d:
        assert not d.has_filesystem
        d.export_image(hfe)
    img.unlink()
    bild = _yaml(cpm)["image"]["path"]
    _umbauen(cpm, ersetzen={bild: hfe.read_bytes()})
    hfe.unlink()
    roh = cpm.read_bytes()
    erg = neu_auslesen(cpm)
    assert erg["verlust"] and not erg["uebernommen"] and erg["dateisystem"][1] == ""
    assert erg["dateien"]["fehlt"] and any("kein Dateisystem" in h for h in erg["hinweise"])
    assert cpm.read_bytes() == roh
    assert neu_auslesen(cpm, verlust_erlaubt=True)["uebernommen"]
    satz = lies_archiv(cpm)
    assert not satz.dateien and satz.dateisystem == ""


@requires_disk
def test_text_archiv_wird_wieder_als_text_ausgelesen(tmp_path):
    p = _archiv(tmp_path, text_mode=True)
    erg = neu_auslesen(p)
    assert erg["uebernommen"] and not erg["verlust"] and not erg["geaendert"], erg
    assert _yaml(p)["transfer"] == "text"


def test_ohne_abbild_klarer_fehler(tmp_path):
    p = baue_archiv(tmp_path / "a.zip", abbild=None)
    roh = p.read_bytes()
    with pytest.raises(SammlungFehler, match="kein Abbild") as e:
        neu_auslesen(p)
    assert e.value.kennung == "kein_abbild" and p.read_bytes() == roh


@requires_disk
def test_neu_auslesen_veraltet_und_abbruch(cpm, monkeypatch):
    roh = cpm.read_bytes()
    with pytest.raises(ArchivGeaendert):
        neu_auslesen(cpm, erwartet_sha256="1" * 64)
    echt = archive.create_archive

    def dann_aendern(*a, **k):
        r = echt(*a, **k)
        cpm.write_bytes(roh + b"x")
        return r

    monkeypatch.setattr(archive, "create_archive", dann_aendern)
    with pytest.raises(ArchivGeaendert):
        neu_auslesen(cpm)
    assert cpm.read_bytes() == roh + b"x"
    assert [p.name for p in cpm.parent.iterdir()] == ["a.zip"]


# ─── Kommandozeile ───────────────────────────────────────────────────────────

def _zeilen(text: str) -> list:
    return [json.loads(z) for z in text.splitlines()]


@requires_disk
def test_cli_protokoll(cpm, capsys):
    assert archiv_aendern.main(["neu-auslesen", str(cpm), "--probelauf", "--progress=json"]) == 0
    z = _zeilen(capsys.readouterr().out)
    assert [x["art"] for x in z][-1] == "fertig" and {"fortschritt"} <= {x["art"] for x in z}
    anteile = [x["anteil"] for x in z if x["art"] == "fortschritt"]
    assert anteile == sorted(anteile) and anteile[-1] == 1.0
    assert z[-1]["vergleich"]["uebernommen"] is False and z[-1]["sha256"] == _sha(cpm)

    assert archiv_aendern.main(["neu-auslesen", str(cpm), "--progress=json"]) == 0
    z = _zeilen(capsys.readouterr().out)
    assert z[-1]["vergleich"]["uebernommen"] and z[-1]["archiv"] == str(cpm)
    assert z[-1]["sha256"] == _sha(cpm)


def test_cli_angaben(tmp_path, capsys):
    p = baue_archiv(tmp_path / "a.zip")
    assert archiv_aendern.main(["angaben", str(p), "titel=T=1", "schlagworte=a,b", "privat=ja",
                                "herkunft.note=n", "--progress=json"]) == 0
    z = _zeilen(capsys.readouterr().out)
    assert z == [{"art": "fertig", "archiv": str(p), "sha256": _sha(p)}]
    s = lies_archiv(p)
    assert (s.titel, s.schlagworte, s.privat, s.herkunft) == ("T=1", ["a", "b"], True, {"note": "n"})
    assert archiv_aendern.main(["angaben", str(p), "herkunft.note=", "privat=nein",
                                "--erwartet", _sha(p)]) == 0
    assert capsys.readouterr().out.strip() == _sha(p)


@pytest.mark.parametrize("argumente,kennung,rc", [
    (["angaben", "ARCHIV", "titel"], "angaben_ungueltig", 2),
    (["angaben", "ARCHIV", "privat=vielleicht"], "angaben_ungueltig", 2),
    (["angaben", "ARCHIV", "farbe=rot"], "angaben_ungueltig", 2),
    (["angaben", "ARCHIV", "titel=x", "--erwartet", "00"], "veraltet", 1),
    (["neu-auslesen", "ARCHIV"], "kein_abbild", 1),
    (["neu-auslesen", "weg.zip"], "nicht_gefunden", 1),
])
def test_cli_fehler(tmp_path, capsys, argumente, kennung, rc):
    p = baue_archiv(tmp_path / "a.zip", abbild=None)
    argumente = [str(p) if a == "ARCHIV" else a for a in argumente]
    assert archiv_aendern.main(argumente + ["--progress=json"]) == rc
    z = _zeilen(capsys.readouterr().out)
    assert z[-1]["art"] == "fehler" and z[-1]["kennung"] == kennung


def test_cli_falscher_aufruf(capsys):
    with pytest.raises(SystemExit):
        archiv_aendern.main(["neu-auslesen", "--progress=json"])
    assert _zeilen(capsys.readouterr().out)[0]["kennung"] == "angaben_ungueltig"


@requires_disk
@pytest.mark.skipif(os.name == "nt", reason="SIGTERM gibt es nur unter UNIX")
def test_sigterm_hinterlaesst_nichts(tmp_path, cpm):
    """Der Prozess wird mitten im Auslesen beendet: Archiv unveraendert, keine Reste."""
    eigenes = tmp_path / "tmp"
    eigenes.mkdir()
    # Haelt nach create_archive an, bis das Signal kommt - ohne Wettlauf und ohne sleep.
    code = (
        "import signal, sys\n"
        "from app.disktool import archive, archiv_aendern\n"
        "echt = archive.create_archive\n"
        "def halt(*a, **k):\n"
        "    echt(*a, **k)\n"
        "    print('bereit', file=sys.__stderr__, flush=True)\n"
        "    signal.pause()\n"
        "archive.create_archive = halt\n"
        "sys.exit(archiv_aendern.main(sys.argv[1:]))\n")
    roh = cpm.read_bytes()
    p = subprocess.Popen([sys.executable, "-c", code, "neu-auslesen", str(cpm),
                          "--progress=json"], cwd=PROJECT_ROOT, text=True,
                         env={**os.environ, "TMPDIR": str(eigenes)},
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        for zeile in p.stderr:
            if "bereit" in zeile:
                break
        p.send_signal(signal.SIGTERM)
        aus, _ = p.communicate(timeout=20)
    finally:
        if p.poll() is None:
            p.kill()
    assert p.returncode == archive.ABGEBROCHEN_RC
    assert _zeilen(aus)[-1]["kennung"] == "abgebrochen"
    assert cpm.read_bytes() == roh
    assert list(eigenes.iterdir()) == []
    assert sorted(x.name for x in tmp_path.iterdir()) == ["a.zip", "tmp"]
