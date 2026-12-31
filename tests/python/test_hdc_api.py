"""Festplattencontroller 045-8767 ueber C-ABI und Bindung (doc/design/55a_k8915_festplatte.md)."""

import gzip

import pytest

from conftest import requires_core

pytestmark = requires_core

SEKTORBYTES_JE_ZYLINDER = 5 * 17 * 512


def _emu(**kw):
    from app.core_binding.k1520 import K1520Emulator
    kw.setdefault("machine", "k8915")
    return K1520Emulator(**kw)


def test_ohne_karte():
    emu = _emu()
    assert not emu.hdc_installed() and emu.hdc_status() is None and emu.hdc_image_path() == ""
    assert emu.hdc_image_mount("x") is False and "kein Festplattencontroller" in emu.hdc_error()
    assert emu.hdc_image_eject() is False and emu.hdc_set_write_protect(True) is False


def test_anlegen_einlegen_trennen(tmp_path):
    emu = _emu(hdc=True)
    assert emu.hdc_installed()
    st = emu.hdc_status()
    assert (st["abbild_vorhanden"], st["zylinder"], st["schreibschutz"], st["kommandos"]) == (0, 0, 0, 0)
    pfad = tmp_path / "hd.img.gz"
    assert emu.hdc_image_create(pfad, 128), emu.hdc_error()
    with gzip.open(pfad) as f:
        assert f.read() == b"\xe5" * (128 * SEKTORBYTES_JE_ZYLINDER)
    assert emu.hdc_image_create(pfad, 128) is False          # nie ueberschreiben
    assert emu.hdc_image_mount(pfad), emu.hdc_error()
    st = emu.hdc_status()
    assert (st["abbild_vorhanden"], st["zylinder"]) == (1, 128)
    assert emu.hdc_image_path() == str(pfad) and (tmp_path / "hd.img.gz.lock").exists()
    assert emu.hdc_set_write_protect(True) and emu.hdc_status()["schreibschutz"] == 1
    assert emu.hdc_image_eject() and emu.hdc_image_path() == ""
    assert not (tmp_path / "hd.img.gz.lock").exists()


def test_unformatiert_und_beim_stecken_einlegen(tmp_path):
    pfad = tmp_path / "leer.img"
    assert _emu(hdc=True).hdc_image_create(pfad, 3, formatiert=False)
    assert pfad.stat().st_size == 3 * SEKTORBYTES_JE_ZYLINDER and pfad.read_bytes().count(0) == pfad.stat().st_size
    emu = _emu(hdc={"abbild": str(pfad), "schreibschutz": True})
    st = emu.hdc_status()
    assert (st["zylinder"], st["schreibschutz"]) == (3, 1)


def test_fehler(tmp_path):
    for maschine in ("a5120", "k8915-g2", "pc1715"):
        with pytest.raises(ValueError, match="nur K8915 V3"):
            _emu(machine=maschine, hdc=True)
    with pytest.raises(ValueError, match="nicht oeffenbar|Abbild"):
        _emu(hdc={"abbild": str(tmp_path / "fehlt.img")})
    emu = _emu(hdc=True)
    assert emu.hdc_image_create(tmp_path / "a.img", 2000) is False
    assert "Zylinderzahl" in emu.hdc_error()
    (tmp_path / "schief.img").write_bytes(bytes(100 * 512))
    assert emu.hdc_image_mount(tmp_path / "schief.img") is False and "passt nicht" in emu.hdc_error()


def test_portkonflikt_in_beiden_reihenfolgen():
    """GIDE auf 70H und der Controller: wer als zweiter kommt, wird abgewiesen."""
    with pytest.raises(ValueError, match="belegt"):
        _emu(hdc=True, gide={"basis": 0x70})
    emu = _emu(hdc=True, gide={"basis": 0xD0})
    assert emu.hdc_installed() and emu.gide_installed()
