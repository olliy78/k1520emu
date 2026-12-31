"""XT-Festplattenadapter ueber C-ABI und Bindung (doc/design/55_k1520_karten.md K9)."""

import gzip

import pytest

from conftest import requires_core

pytestmark = requires_core


def _emu(**kw):
    from app.core_binding.k1520 import K1520Emulator
    return K1520Emulator(**kw)


def test_ohne_karte():
    emu = _emu()
    assert not emu.xt_installed() and emu.xt_status() is None and emu.xt_image_path() == ""
    assert emu.xt_image_mount("x") is False and "kein XT" in emu.xt_error()
    assert emu.xt_image_eject() is False and emu.xt_set_write_protect(True) is False


def test_anlegen_einlegen_trennen(tmp_path):
    emu = _emu(xt=True)
    assert emu.xt_installed()
    st = emu.xt_status()
    assert (st["abbild_vorhanden"], st["phase"], st["schreibschutz"], st["koepfe"]) == (0, 0, 0, 0)
    pfad = tmp_path / "xt.img.gz"
    assert emu.xt_image_create(pfad, 40), emu.xt_error()
    with gzip.open(pfad) as f:
        assert len(f.read()) == 40 * 4 * 17 * 512
    assert emu.xt_image_create(pfad, 40) is False          # nie ueberschreiben
    assert emu.xt_image_mount(pfad), emu.xt_error()
    st = emu.xt_status()
    assert (st["abbild_vorhanden"], st["zylinder"], st["koepfe"]) == (1, 40, 4)
    assert emu.xt_image_path() == str(pfad) and (tmp_path / "xt.img.gz.lock").exists()
    assert emu.xt_set_write_protect(True) and emu.xt_status()["schreibschutz"] == 1
    assert emu.xt_image_eject() and emu.xt_image_path() == ""
    assert not (tmp_path / "xt.img.gz.lock").exists()


def test_beim_stecken_einlegen(tmp_path):
    pfad = tmp_path / "xt.img"
    _emu(xt=True).xt_image_create(pfad, 12, 2)
    emu = _emu(xt={"abbild": str(pfad), "koepfe": 2, "schreibschutz": True})
    st = emu.xt_status()
    assert (st["zylinder"], st["koepfe"], st["schreibschutz"]) == (12, 2, 1)


def test_fehler(tmp_path):
    with pytest.raises(ValueError, match="nur A5120"):
        _emu(machine="k8915", xt=True)
    with pytest.raises(ValueError, match="nicht oeffenbar|Abbild"):
        _emu(xt={"abbild": str(tmp_path / "fehlt.img")})
    emu = _emu(xt=True)
    assert emu.xt_image_create(tmp_path / "a.img", 5000) is False
    assert "Geometrie" in emu.xt_error()
    assert emu.xt_image_create(tmp_path / "b.img"), emu.xt_error()
    assert (tmp_path / "b.img").stat().st_size == 612 * 4 * 17 * 512
