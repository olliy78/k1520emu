"""Archive unteilbar schreiben, Abschnitt ``disk:`` und ``--progress=json`` (AP A1).

Kein echtes Laufwerk: das Ersatzgeraet :class:`gw_fake.HfeDevice` steht fuer den
Greaseweazle, wie in ``test_physical_cli.py``.
"""

from __future__ import annotations

import hashlib
import json
import signal
import zipfile
from pathlib import Path

import pytest
import yaml

from app.disktool import archive
from conftest import requires_disk
from gw_fake import HfeDevice

CPM = "cpa_cpa780_k5601_noclock.hfe"
UDOS = "udos_boot_scp.hfe"


def _sha(p: Path) -> str:
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def _altes_archiv(ordner: Path) -> Path:
    ziel = ordner / "a.zip"
    with zipfile.ZipFile(ziel, "w") as z:
        z.writestr("alt.txt", "der alte Stand")
    return ziel


def _zeilen(text: str) -> list:
    """Alle stdout-Zeilen als JSON; jede andere Zeile ist ein Fehlschlag."""
    return [json.loads(z) for z in text.splitlines()]


# ─── zip_schreiben ───────────────────────────────────────────────────────────

def test_zip_schreiben_legt_das_archiv_an_und_raeumt_die_teildatei_weg(tmp_path):
    ziel = tmp_path / "neu" / "a.zip"
    archive.zip_schreiben(ziel, lambda z: z.writestr("x", "y"))
    with zipfile.ZipFile(ziel) as z:
        assert z.read("x") == b"y"
    assert sorted(p.name for p in ziel.parent.iterdir()) == ["a.zip"]


def test_zip_schreiben_nutzt_die_teildatei_im_selben_ordner(tmp_path):
    ziel = _altes_archiv(tmp_path)
    alt = ziel.read_bytes()
    gesehen = []

    def fuellen(z):
        gesehen.append(sorted(p.name for p in tmp_path.iterdir()))
        assert ziel.read_bytes() == alt, "das Ziel wurde vor dem Ende angefasst"
        z.writestr("neu", "1")

    archive.zip_schreiben(ziel, fuellen)
    assert gesehen == [["a.zip", "a.zip.part"]]
    assert ziel.read_bytes() != alt


@pytest.mark.parametrize("ausnahme", [OSError("Platte voll"), KeyboardInterrupt(),
                                      archive.Abgebrochen()])
def test_abbruch_in_fuellen_laesst_das_alte_archiv_bytegleich(tmp_path, ausnahme):
    ziel = _altes_archiv(tmp_path)
    alt = ziel.read_bytes()

    def fuellen(z):
        z.writestr("halb", "x" * 100000)
        raise ausnahme

    with pytest.raises(type(ausnahme)):
        archive.zip_schreiben(ziel, fuellen)
    assert ziel.read_bytes() == alt
    assert [p.name for p in tmp_path.iterdir()] == ["a.zip"]


@pytest.mark.parametrize("stelle", ["testzip", "fsync", "replace"])
def test_fehler_nach_dem_fuellen_laesst_das_alte_archiv_bytegleich(tmp_path, monkeypatch,
                                                                   stelle):
    ziel = _altes_archiv(tmp_path)
    alt = ziel.read_bytes()

    def scheitert(*_a, **_k):
        raise OSError(stelle)

    if stelle == "testzip":
        monkeypatch.setattr(zipfile.ZipFile, "testzip", lambda self: "halb")
        erwartet = zipfile.BadZipFile
    else:
        monkeypatch.setattr(archive.os, stelle, scheitert)
        erwartet = OSError
    with pytest.raises(erwartet):
        archive.zip_schreiben(ziel, lambda z: z.writestr("neu", "1"))
    assert ziel.read_bytes() == alt
    assert [p.name for p in tmp_path.iterdir()] == ["a.zip"]


@requires_disk
def test_create_archive_schreibt_ueber_zip_schreiben(tmp_path, fixture_disks, monkeypatch):
    """Abbruch mitten im Packen eines echten Archivs: das alte bleibt heil."""
    from app.core_binding.k1520disk import DiskTool

    ziel = _altes_archiv(tmp_path)
    alt = ziel.read_bytes()

    def abbruch(self, *_a, **_k):
        raise KeyboardInterrupt

    with DiskTool.open(fixture_disks / CPM) as d:
        monkeypatch.setattr(zipfile.ZipFile, "write", abbruch)
        with pytest.raises(KeyboardInterrupt):
            archive.create_archive(d, ziel)
    assert ziel.read_bytes() == alt
    assert [p.name for p in tmp_path.iterdir()] == ["a.zip"]


# ─── disk: ───────────────────────────────────────────────────────────────────

@requires_disk
@pytest.mark.parametrize("abbild,familie", [(CPM, "cpm"), (UDOS, "udos")])
def test_disk_abschnitt_stimmt_mit_dem_kopf_des_txt_ueberein(tmp_path, fixture_disks,
                                                             abbild, familie):
    from app.core_binding.k1520disk import DiskTool

    with DiskTool.open(fixture_disks / abbild) as d:
        angaben = archive.disk_angaben(d)
        ziel = archive.create_archive(d, tmp_path / "a.zip", bezeichnung="probe")
        assert angaben["format"] == d.format and angaben["filesystem"] == d.filesystem

    with zipfile.ZipFile(ziel) as z:
        daten = yaml.safe_load(z.read(archive.INVENTAR_DATEI))
        kopf = z.read("probe.txt").decode("utf-8").splitlines()
    assert daten["diskarchive"] == 1
    disk = daten["disk"]
    assert disk == angaben
    assert disk["fs_type"] == familie

    assert f"Format        {disk['format']}" in kopf
    fs = next(z for z in kopf if z.startswith("Dateisystem "))
    assert fs.split()[1] == disk["filesystem"]
    belegung = [z for z in kopf if " KB belegt, " in z]
    assert len(belegung) == len(disk["volumes"]) >= 1
    for zeile, v in zip(belegung, disk["volumes"]):
        assert zeile.startswith(v["dir"] or "Datentraeger")
        assert (f"{v['used'] // 1024} KB belegt, {v['free'] // 1024} KB frei"
                f"  (von {v['total'] // 1024} KB)") in zeile
        assert v["label"] in zeile
    if familie == "udos":
        assert [v["dir"] for v in disk["volumes"]] == ["Side0", "Side1"]


def test_disk_angaben_ohne_dateisystem_erfindet_nichts():
    class Roh:
        has_filesystem = False

    assert archive.disk_angaben(Roh()) == {
        "format": "", "filesystem": "", "fs_type": "", "volumes": []}


def test_disk_angaben_nennt_die_familie_wega_ohne_zusatz():
    class Wega:
        format = filesystem = "wega"
        filesystem_type = "wega_mutos"

        def volumes(self):
            return []

    assert archive.disk_angaben(Wega())["fs_type"] == "wega"


# ─── --progress=json, Abbild ─────────────────────────────────────────────────

@requires_disk
def test_progress_json_endet_mit_fertig_und_sha256(tmp_path, fixture_disks, capsys):
    ziel = tmp_path / "a.zip"
    rc = archive.main([str(fixture_disks / CPM), str(ziel), "--progress=json"])
    zeilen = _zeilen(capsys.readouterr().out)
    assert rc == 0
    anteile = [z["anteil"] for z in zeilen if z["art"] == "fortschritt"]
    assert anteile == sorted(anteile) and anteile[0] == 0.0 and anteile[-1] == 1.0
    assert len(set(anteile)) > 3
    assert zeilen[-1] == {"art": "fertig", "archiv": str(ziel), "sha256": _sha(ziel)}


@pytest.mark.parametrize("argumente,kennung,rc", [
    (["x.hfe"], "angaben_ungueltig", 2),                      # Ziel fehlt
    (["x.hfe", "{ziel}", "--herkunft", "BOESE=1"], "angaben_ungueltig", 2),
    (["x.hfe", "{alt}"], "ziel_vorhanden", 2),
    (["x.hfe", "o", "--satz-entpacken", "o"], "angaben_ungueltig", 2),
])
def test_eingabefehler_kommen_als_fehlerzeile(tmp_path, capsys, argumente, kennung, rc):
    alt = _altes_archiv(tmp_path)
    args = [a.format(ziel=tmp_path / "neu.zip", alt=alt) for a in argumente]
    assert archive.main(args + ["--progress=json"]) == rc
    zeilen = _zeilen(capsys.readouterr().out)
    assert [z["art"] for z in zeilen] == ["fehler"]
    assert zeilen[0]["kennung"] == kennung and zeilen[0]["text"]


@pytest.mark.parametrize("argumente", [["--gibtsnicht", "--progress=json"],
                                       ["a", "b", "--progress=xml"]])
def test_parserfehler_kommt_als_fehlerzeile(capsys, argumente):
    with pytest.raises(SystemExit) as e:
        archive.main(argumente)
    assert e.value.code == 2
    zeilen = _zeilen(capsys.readouterr().out)
    assert [(z["art"], z["kennung"]) for z in zeilen] == [("fehler", "angaben_ungueltig")]


@requires_disk
def test_unlesbares_abbild_kommt_als_fehlerzeile(tmp_path, capsys):
    rc = archive.main([str(tmp_path / "fehlt.hfe"), str(tmp_path / "a.zip"),
                       "--progress=json"])
    zeilen = _zeilen(capsys.readouterr().out)
    assert rc == 1
    assert zeilen[-1]["art"] == "fehler" and zeilen[-1]["kennung"] == "abbild_fehler"
    assert not (tmp_path / "a.zip").exists()


@requires_disk
def test_unerwartete_ausnahme_bleibt_eine_fehlerzeile(tmp_path, fixture_disks, capsys,
                                                      monkeypatch):
    def kaputt(*_a, **_k):
        print("Gerede auf stdout")
        raise RuntimeError("bumm")

    monkeypatch.setattr(archive, "create_archive", kaputt)
    rc = archive.main([str(fixture_disks / CPM), str(tmp_path / "a.zip"), "--progress=json"])
    aus = capsys.readouterr()
    assert rc == 1
    assert _zeilen(aus.out)[-1]["kennung"] == "intern"
    assert "Gerede" in aus.err


@requires_disk
@pytest.mark.parametrize("zusatz", [[], ["--progress=json"]])
def test_sigterm_beim_packen_laesst_keinen_rest(tmp_path, fixture_disks, capsys,
                                                monkeypatch, zusatz):
    ziel = _altes_archiv(tmp_path)
    alt = ziel.read_bytes()
    vorher = signal.getsignal(signal.SIGTERM)
    echt = zipfile.ZipFile.write

    def mit_signal(self, *a, **k):
        assert (tmp_path / "a.zip.part").exists()
        signal.raise_signal(signal.SIGTERM)
        return echt(self, *a, **k)

    monkeypatch.setattr(zipfile.ZipFile, "write", mit_signal)
    rc = archive.main([str(fixture_disks / CPM), str(ziel), "--force", *zusatz])
    aus = capsys.readouterr()
    assert rc == archive.ABGEBROCHEN_RC
    assert ziel.read_bytes() == alt
    assert [p.name for p in tmp_path.iterdir()] == ["a.zip"]
    assert signal.getsignal(signal.SIGTERM) == vorher
    if zusatz:
        assert _zeilen(aus.out)[-1]["kennung"] == "abgebrochen"


# ─── --progress=json, Laufwerk ───────────────────────────────────────────────

@pytest.fixture
def laufwerk(monkeypatch, fixture_disks):
    """`physical_cli.main` mit dem Ersatzlaufwerk statt eines Adapters."""
    from app.disktool import physical_cli
    from app.gw import PhysicalSession, Sync, TrackWorker

    geraet = HfeDevice(fixture_disks / UDOS)

    def start(*, drive="a", cell_rate_kbps=250, writable=False, read_ahead=True, rpm=300,
              verify_writes=True, **_):
        sync = Sync(num_cyls=geraet.num_cyls, num_heads=geraet.num_heads,
                    cell_rate_kbps=cell_rate_kbps, rpm=rpm, writable=writable,
                    read_ahead=read_ahead, verify_writes=verify_writes)
        worker = TrackWorker(sync, geraet)
        worker.start()
        return PhysicalSession(sync, worker, geraet, drive=drive, writable=writable,
                               cell_rate_kbps=cell_rate_kbps,
                               num_cyls=geraet.num_cyls, num_heads=geraet.num_heads)

    monkeypatch.setattr(PhysicalSession, "start", staticmethod(start))

    def fahre(*argv):
        return physical_cli.main(["--physical", *argv])

    fahre.geraet = geraet
    return fahre


@requires_disk
def test_laufwerk_meldet_den_fortschritt_der_sitzung(laufwerk, tmp_path, capsys):
    ziel = tmp_path / "a.zip"
    rc = laufwerk("archive", str(ziel), "--label", "Nr 7", "--progress=json")
    zeilen = _zeilen(capsys.readouterr().out)
    assert rc == 0
    schritte = [z for z in zeilen if z["art"] == "fortschritt"]
    anteile = [z["anteil"] for z in schritte]
    assert anteile == sorted(anteile) and anteile[-1] == 1.0
    spuren = [z for z in schritte if z["text"].endswith(" Spuren")]
    assert spuren, "kein Fortschritt aus der Sitzung"
    bekannt, gesamt = spuren[-1]["text"].split()[-2].split("/")
    assert int(gesamt) == laufwerk.geraet.num_cyls * laufwerk.geraet.num_heads
    assert int(bekannt) == int(gesamt)
    assert zeilen[-1] == {"art": "fertig", "archiv": str(ziel), "sha256": _sha(ziel)}
    with zipfile.ZipFile(ziel) as z:
        assert yaml.safe_load(z.read(archive.INVENTAR_DATEI))["disk"]["fs_type"] == "udos"


@pytest.mark.parametrize("argumente,kennung,rc", [
    (["archive"], "angaben_ungueltig", 1),
    (["archive", "{alt}"], "ziel_vorhanden", 1),
    (["archive", "{ziel}", "--herkunft", "BOESE=1"], "angaben_ungueltig", 2),
    (["ls"], "angaben_ungueltig", 1),
    (["loeschmich"], "angaben_ungueltig", 1),
    ([], "angaben_ungueltig", 1),
])
def test_laufwerk_eingabefehler_als_zeile_ohne_die_diskette(laufwerk, tmp_path, capsys,
                                                            argumente, kennung, rc):
    alt = _altes_archiv(tmp_path)
    args = [a.format(ziel=tmp_path / "neu.zip", alt=alt) for a in argumente]
    assert laufwerk(*args, "--progress=json") == rc
    aus = capsys.readouterr().out
    # Ohne Befehl kommt vorher die Hilfe - die darf nicht auf stdout stehen.
    zeilen = _zeilen(aus)
    assert [(z["art"], z["kennung"]) for z in zeilen] == [("fehler", kennung)]
    assert laufwerk.geraet.gelesen == []


def test_laufwerk_ohne_adapter_meldet_eine_fehlerzeile(monkeypatch, tmp_path, capsys):
    from app.disktool import physical_cli
    from app.gw import PhysicalSession

    def start(**_):
        raise RuntimeError("kein Greaseweazle gefunden")

    monkeypatch.setattr(PhysicalSession, "start", staticmethod(start))
    rc = physical_cli.main(["--physical", "archive", str(tmp_path / "a.zip"),
                            "--progress=json"])
    zeilen = _zeilen(capsys.readouterr().out)
    assert rc == 1
    assert [(z["art"], z["kennung"]) for z in zeilen] == [("fehler", "laufwerk")]


@requires_disk
def test_laufwerk_sigterm_beim_lesen_laesst_keinen_rest(laufwerk, tmp_path, capsys,
                                                        monkeypatch):
    """Das Signal trifft den Hauptfaden, waehrend der Arbeitsfaden auf Spuren wartet."""
    ziel = _altes_archiv(tmp_path)
    alt = ziel.read_bytes()
    echt = zipfile.ZipFile.write

    def mit_signal(self, *a, **k):
        signal.raise_signal(signal.SIGTERM)
        # Erst weiter, wenn der Hauptfaden das Signal behandelt hat.
        assert archive._abbruch.wait(10)
        return echt(self, *a, **k)

    monkeypatch.setattr(zipfile.ZipFile, "write", mit_signal)
    rc = laufwerk("archive", str(ziel), "--force", "--progress=json")
    zeilen = _zeilen(capsys.readouterr().out)
    assert rc == archive.ABGEBROCHEN_RC
    assert zeilen[-1]["kennung"] == "abgebrochen"
    assert not any(z["art"] == "fertig" for z in zeilen)
    assert ziel.read_bytes() == alt
    assert [p.name for p in tmp_path.iterdir()] == ["a.zip"]
