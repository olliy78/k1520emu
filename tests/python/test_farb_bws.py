"""Farb-BWS von Heiko Poppe (Entwurf 55 K7): Bindung, Palette, Texturdaten und Oberflaeche.

Die Karte selbst pruefen `test_bws_poppe.cpp` und `test_bws_cpa.cpp`; hier geht es um den Weg bis zum
Bildschirm-Widget.  Offscreen gibt es keinen FBO: die Aufbereitung ist als reine Funktion pruefbar,
die Shader werden uebersetzt, wenn ein GL-Kontext zu bekommen ist.
"""

from pathlib import Path

import pytest

from conftest import requires_core

pytestmark = requires_core

ROT, BLAU = (200, 0, 0), (0, 0, 200)


@pytest.fixture
def konfig_ordner(tmp_path, monkeypatch):
    monkeypatch.setenv("XDG_CONFIG_HOME", str(tmp_path / "xdg"))
    from app import config_io
    Path(config_io.default_config_dir()).mkdir(parents=True, exist_ok=True)


def _rechner(wert):
    from app.core_binding.k1520 import K1520Emulator
    return K1520Emulator(konfig={"bildschirm": wert})


@pytest.mark.parametrize("wert,groesse,spalten,zeilen",
                         [("bws", (640, 240), 80, 24), ("bws64", (384, 256), 64, 32)])
def test_bindung_liefert_palette_indizes_und_text(wert, groesse, spalten, zeilen):
    emu = _rechner(wert)
    try:
        emu.power_on()
        assert emu.bildschirm == "bws"
        assert emu.framebuffer_size() == groesse
        palette = emu.framebuffer_palette()
        assert len(palette) == 16 and palette[1] == ROT and palette[4] == BLAU
        assert palette[0] == (0, 0, 0) and palette[15] == (255, 255, 255)
        emu.mem_write(0xF800, ord("H"))   # Farb-RAM nach Netz-Ein: 07H
        bild = emu.framebuffer_bytes()
        assert len(bild) == groesse[0] * groesse[1]
        assert set(bild[:groesse[0] * 8]) >= {0, 7}
        text = emu.screen_text().split("\n")
        assert len(text) == zeilen and len(text[0]) == spalten and text[0][0] == "H"
    finally:
        del emu


@pytest.mark.parametrize("wert", ["k7024", "k7023", "beide", "dsy5"])
def test_einfarbige_karten_haben_keine_palette(wert):
    emu = _rechner(wert)
    try:
        assert emu.framebuffer_palette() is None
    finally:
        del emu


def test_farbtextur_ist_index_mal_palette():
    from app.ui.screen_widget import farbtextur, farbtabelle
    palette = ((0, 0, 0), ROT, (0, 200, 0), (10, 20, 30))
    assert farbtextur(bytes([0, 1, 3, 2]), palette) == bytes(
        [0, 0, 0, 200, 0, 0, 10, 20, 30, 0, 200, 0])
    tabelle = farbtabelle(palette, 2.0)
    assert [f & 0xFFFFFF for f in tabelle] == [0, 0xFF0000, 0x00FF00, 0x14283C]


def _fenster(qapp):
    from app import profil
    from app.ui.main_window import MainWindow
    w = MainWindow(None, profil=profil.profil("a5120"))
    w.show()
    qapp.processEvents()
    return w


def _karte(w, qapp, wert):
    box = w.settings_widget.hardware_combos["bildschirm"]
    box.setCurrentIndex(box.findData(wert))
    qapp.processEvents()


def _phosphorfelder(w):
    return w.settings_widget._nur_einfarbig


def test_oberflaeche_waehlt_farb_bws_und_wechselt_zurueck(qapp, konfig_ordner):
    w = _fenster(qapp)
    try:
        assert len(_phosphorfelder(w)) == 4
        assert all(f.isEnabledTo(f.parentWidget()) for f in _phosphorfelder(w))
        _karte(w, qapp, "bws")
        assert w.emulator.bildschirm == "bws"
        assert w.emulator.framebuffer_size() == (640, 240)
        assert not any(f.isEnabledTo(f.parentWidget()) for f in _phosphorfelder(w))
        w.screen_widget._bild_holen()
        assert len(w.screen_widget._fb_palette) == 16
        assert (w.screen_widget._fb_w, w.screen_widget._fb_h) == (640, 240)
        _karte(w, qapp, "bws64")
        assert w.emulator.framebuffer_size() == (384, 256)
        _karte(w, qapp, "k7024")
        w.screen_widget._bild_holen()
        assert w.screen_widget._fb_palette is None
        assert all(f.isEnabledTo(f.parentWidget()) for f in _phosphorfelder(w))
    finally:
        w.close()
        qapp.processEvents()


class _Farbmaschine:
    """Ersatz-Emulator: ein einfarbig blaues Farbbild."""
    def framebuffer_size(self):
        return (384, 256)

    def framebuffer_palette(self):
        return ((0, 0, 0), ROT, (0, 200, 0), (200, 200, 0), BLAU)

    def framebuffer_bytes(self):
        return bytes([4]) * (384 * 256)

    def is_framebuffer_dirty(self):
        return True

    def clear_framebuffer_dirty_flag(self):
        pass


def test_schlichte_flaeche_zeichnet_in_farbe(qapp):
    from app.ui.screen_widget import ScreenWidget, FARBE_HELLIGKEIT_NEUTRAL
    widget = ScreenWidget()
    try:
        widget.params.crt_on = False
        widget.params.brightness = FARBE_HELLIGKEIT_NEUTRAL     # Palette unveraendert
        widget.resize(640, 480)
        widget.set_emulator(_Farbmaschine())
        widget.set_powered(True)
        widget.parameter_geaendert()
        widget.show()
        qapp.processEvents()
        widget._bild_holen()
        bild = widget.grab().toImage()
        farbe = bild.pixelColor(bild.width() // 2, bild.height() // 2)
        assert (farbe.red(), farbe.green(), farbe.blue()) == BLAU
    finally:
        widget.close()


def test_farbshader_uebersetzt(qapp):
    from PySide6.QtGui import QOffscreenSurface, QOpenGLContext
    from PySide6.QtOpenGL import QOpenGLShader, QOpenGLShaderProgram
    from app.ui import screen_widget as sw

    flaeche = QOffscreenSurface()
    flaeche.create()
    kontext = QOpenGLContext()
    if not (kontext.create() and kontext.makeCurrent(flaeche)):
        pytest.skip("kein OpenGL-Kontext")
    try:
        for quelle in (sw._farbshader(), sw._FRAG_SHADER_EINFACH_FARBE):
            prog = QOpenGLShaderProgram()
            assert prog.addShaderFromSourceCode(QOpenGLShader.Vertex, sw._VERT_SHADER), prog.log()
            assert prog.addShaderFromSourceCode(QOpenGLShader.Fragment, quelle), prog.log()
            assert prog.link(), prog.log()
    finally:
        kontext.doneCurrent()
