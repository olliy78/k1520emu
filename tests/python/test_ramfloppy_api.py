"""RAM-Floppy mit Speicherfenster (NANOS, OSS, MKD256) ueber C-ABI und Bindung (Entwurf 55 K2)."""

import pytest

from conftest import requires_core

pytestmark = requires_core

KB = 1024


def _emu(**kw):
    from app.core_binding.k1520 import K1520Emulator
    return K1520Emulator(**kw)


@pytest.mark.parametrize("karten", [1, 2, 3, 4])
def test_anlegen(karten):
    emu = _emu(ramfloppy=f"nanos{karten}")
    assert emu.ramfloppy_variant == f"nanos{karten}"
    assert emu.ramfloppy_size == karten * 256 * KB
    assert emu.ramfloppy_basis == 0xC0
    assert emu.ramfloppy_peek(0) == 0
    assert emu.ramfloppy_peek(karten * 256 * KB) == 0xFF
    assert emu.raf_variant == ""


@pytest.mark.parametrize("typ,kb", [("mkd256", 256), ("mkd512", 512)])
def test_mkd(tmp_path, typ, kb):
    emu = _emu(ramfloppy=typ)
    assert (emu.ramfloppy_variant, emu.ramfloppy_size, emu.ramfloppy_basis) == (typ, kb * KB, 0x88)
    daten = bytes((i * 5 + 1) & 0xFF for i in range(kb * KB))
    quelle = tmp_path / "in.bin"
    quelle.write_bytes(daten)
    assert emu.ramfloppy_load(quelle) and emu.ramfloppy_peek(kb * KB - 1) == daten[-1]


def test_oss_ohne_ablage(tmp_path):
    emu = _emu(ramfloppy="oss")
    assert (emu.ramfloppy_variant, emu.ramfloppy_size, emu.ramfloppy_basis) == ("oss", 48 * KB, 0xEE)
    assert emu.ramfloppy_peek(0) == 0xA5
    quelle = tmp_path / "in.bin"
    quelle.write_bytes(bytes(48 * KB))
    assert emu.ramfloppy_load(quelle) is False and emu.ramfloppy_peek(0) == 0xA5
    assert emu.ramfloppy_save(tmp_path / "out.bin") is False
    assert not (tmp_path / "out.bin").exists()


@pytest.mark.parametrize("typ", ["nanos1", "oss", "mkd256"])
def test_standby_oberflaeche_und_kern_einig(typ, tmp_path):
    from app import raf
    assert raf.standby_moeglich(typ) is _emu(ramfloppy=typ).ramfloppy_save(tmp_path / "x")


def test_basis_waehlbar():
    assert _emu(ramfloppy="nanos1", ramfloppy_basis=0x40).ramfloppy_basis == 0x40


def test_ohne_karte(tmp_path):
    for r in (None, "none"):
        emu = _emu(ramfloppy=r)
        assert emu.ramfloppy_variant == "" and emu.ramfloppy_size == 0
        assert emu.ramfloppy_basis == -1 and emu.ramfloppy_peek(0) == 0xFF
        assert emu.ramfloppy_load(tmp_path / "x") is False
        assert emu.ramfloppy_save(tmp_path / "x") is False


@pytest.mark.parametrize("kw,text", [
    (dict(ramfloppy="nanos7"), "Unbekannte"),
    (dict(ramfloppy="nanos1", ramfloppy_basis=0xC1), "Vielfaches"),
    (dict(ramfloppy="oss", ramfloppy_basis=0xC0), "fest"),
    (dict(ramfloppy="oss", machine="k8915"), "A5120"),
    (dict(ramfloppy="mkd256", ramfloppy_basis=0x80), "fest"),
    (dict(ramfloppy="mkd256", raf="raf512"), "belegt"),
    (dict(ramfloppy="mkd512", net={"basis": 0x88}), "belegt .MKD256"),
    (dict(ramfloppy="mkd512", machine="prg710"), "A5120"),
    (dict(ramfloppy="nanos1", machine="k8915"), "A5120"),
    (dict(ramfloppy="nanos1", machine="prg710"), "A5120"),
    (dict(ramfloppy="nanos1", net={"basis": 0xC0}), "belegt .NANOS-RAF"),
    (dict(ramfloppy="nanos3", gide={"basis": 0xD0}), "belegt .NANOS-RAF"),
    (dict(ramfloppy="nanos1", ramfloppy_basis=0x88, raf="raf512"), "belegt"),
])
def test_fehler_mit_grund(kw, text):
    with pytest.raises(ValueError, match=text):
        _emu(**kw)


def test_nach_erstem_lauf_abgelehnt():
    from app.core_binding.k1520 import _lib
    emu = _emu()
    emu.power_on()
    emu.run(1000)
    assert _lib.k1520_ramfloppy_install(emu._handle, b"nanos1", -1) is False
    assert b"vor dem ersten" in _lib.k1520_last_init_error()


def test_ablage_rundreise_und_falsche_groesse(tmp_path):
    emu = _emu(ramfloppy="nanos1")
    daten = bytes((i * 7 + 3) & 0xFF for i in range(256 * KB))
    quelle = tmp_path / "in.bin"
    quelle.write_bytes(daten)
    assert emu.ramfloppy_load(quelle) is True
    assert emu.ramfloppy_peek(12345) == daten[12345]
    ziel = tmp_path / "out.bin"
    assert emu.ramfloppy_save(ziel) and ziel.read_bytes() == daten
    assert _emu(ramfloppy="nanos2").ramfloppy_load(quelle) is False
