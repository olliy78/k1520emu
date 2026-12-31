"""Festplatte des K8915 in der Oberflaeche (doc/design/55a_k8915_festplatte.md).

Zeile unter *Einstellungen ▸ Allgemein*, Kasten im Reiter *Laufwerke*, Leuchte „HD“.  Dateidialoge
werden umgangen.
"""

from pathlib import Path

from conftest import requires_core
from test_xt_gui import _fenster, _zu, konfig_ordner  # noqa: F401  (Fixture)

pytestmark = requires_core


def _stecken(w, qapp, an=True):
    w.settings_widget.xt_gruppe.karte_box.setChecked(an)
    qapp.processEvents()


def test_konfig_und_dialog(qapp, tmp_path):
    from app import hdc
    from app.ui.hdc_gruppe import NeueHdcPlatteDialog
    assert hdc.SCHLUESSEL == "hdc" and hdc.kern_param(hdc.vorgabe()) is None
    assert hdc.laufwerke(1024) == 8 and round(hdc.mbyte(1024)) == 42
    d = NeueHdcPlatteDialog(str(tmp_path))
    d.name_edit.setText(str(tmp_path / "x"))
    assert d.formatiert_box.isChecked() and d.ergebnis() == (str(tmp_path / "x.img.gz"), 1024)


def test_stecken_platte_und_konfig(qapp, konfig_ordner, tmp_path):  # noqa: F811
    w = _fenster(qapp, "k8915")
    pfad = str(tmp_path / "hd.img.gz")
    try:
        assert not w.settings_widget.xt_gruppe.isHidden()
        assert "HDC" in w.settings_widget.xt_gruppe.layout().itemAt(0).widget().text()
        assert not w.emulator.hdc_installed()
        assert "hdc" in w._gather_config()["general"] and "xt" not in w._gather_config()["general"]
        _stecken(w, qapp)
        assert w.emulator.hdc_installed()
        assert w.xt_platte.isVisibleTo(w.drives_dock.widget())
        assert w.status_widget.xt.isVisibleTo(w.status_widget)
        w.xt_platte.neue_platte(pfad, 384)
        qapp.processEvents()
        assert w.emulator.hdc_image_path() == pfad, w.xt_platte.fehler_label.text()
        assert w.emulator.hdc_status()["zylinder"] == 384
        w.xt_platte.schutz_box.setChecked(True)
        assert w._gather_config()["general"]["hdc"] == {"enabled": True, "image": pfad, "schreibschutz": True}
        w.settings_widget.ptapeChanged.emit(True)       # Neuaufbau nimmt Karte und Platte mit
        qapp.processEvents()
        assert w.emulator.hdc_image_path() == pfad and w.emulator.hdc_status()["schreibschutz"] == 1
        # Die V2 nimmt die Karte nicht; die Wahl bleibt fuer den V3 erhalten.
        w._on_model_selected("k8915-g2")
        qapp.processEvents()
        assert not w.emulator.hdc_installed()
        assert w._gather_config()["general"]["hdc"]["enabled"] is True
        w._on_model_selected("k8915")
        qapp.processEvents()
        assert w.emulator.hdc_image_path() == pfad
        w._autosave_now()
    finally:
        _zu(w, qapp)
    assert not Path(pfad + ".lock").exists()
    w = _fenster(qapp, "k8915")
    try:
        assert w.emulator.hdc_image_path() == pfad
        w.xt_platte.trennen_knopf.click()
        assert w.emulator.hdc_image_path() == ""
        _stecken(w, qapp, False)
        assert not w.emulator.hdc_installed() and not w.status_widget.xt.isVisibleTo(w.status_widget)
    finally:
        _zu(w, qapp)
