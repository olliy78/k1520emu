"""Monitor der seriellen Schnittstellen (Fehlersuche): Kern-Ring ueber die C-ABI, Aufbereitung, Kaestchen im Block.

Anlass (2026-11-19): Druck vom PC 1715/K8915 auf den K6313 brach ab bzw. kam nie an; ohne Sicht auf die Leitung war
nicht zu sagen, ob der Rechner nichts sendet, der Drucker nichts annimmt oder einer von beiden anhaelt.
"""

import socket
import time

from conftest import requires_core

pytestmark = requires_core

from app.core_binding import k1520 as K  # noqa: E402
from app.ui.serial_monitor import Aufbereitung, zeichen  # noqa: E402


def test_zeichen_macht_steuerzeichen_lesbar():
    assert zeichen(0x41) == "A"
    assert zeichen(0x0D) + zeichen(0x0A) == "<CR><LF>"
    assert zeichen(0x13) == "<DC3>"
    assert zeichen(0x9B) == "<9B>"


def test_aufbereitung_fasst_zusammen_und_bricht_an_pausen():
    a = Aufbereitung()
    e = [(0, 0, K.MON_VERBINDUNG, 1, 0)]
    e += [(1 + i, 1000 * i, K.MON_EMPFANGEN, b, 0) for i, b in enumerate(b"AB\r\n")]
    e += [(5, 500_000, K.MON_EMPFANGEN, ord("C"), 0),          # nach einer Pause: neue Zeile
          (6, 501_000, K.MON_GESENDET, 0x13, 0),
          (7, 502_000, K.MON_LEITUNGEN, K.SER_L_RTS | K.SER_L_CTS, 0),
          (8, 503_000, K.MON_LEITUNGEN, K.SER_L_CTS, 0),
          (9, 504_000, K.MON_HALT, 1, 0),
          (10, 505_000, K.MON_FORMAT, 0x83, 9600)]
    zeilen = a.verarbeite(e)
    text = "\n".join(zeilen)
    assert "Verbindung hergestellt" in zeilen[0]
    assert zeilen[1].endswith("AB<CR><LF>") and "herein" in zeilen[1]
    assert zeilen[2].endswith("C")
    assert zeilen[3].endswith("<DC3>") and "hinaus" in zeilen[3]
    assert "RTS+ DTR- CTS+" in zeilen[4]
    assert zeilen[5].endswith("RTS↓")
    assert "XOFF" in text and "9600 Bd 8N1" in text
    assert a.offene_zeile() is None
    # Luecke in den Nummern = vom Ring ueberschrieben
    assert "3 Einträge vom Ring überschrieben" in a.verarbeite([(14, 600_000, K.MON_EMPFANGEN, 0x41, 0)])[0]
    assert a.offene_zeile().endswith("A")


def _drucker():
    from app.printertool import typen
    b = typen.beschreibung("k6313", "ifss")
    emu = K.K1520Emulator(machine="printer", geraet="k6313", interface="ifss",
                          drucker=typen.konfig_text(b, "", "endlos", b.dil_vorgabe))
    idx = next(i for i in range(emu.serial_count()) if emu.serial_info(i).name == "IFSS")
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    emu.serial_configure(idx, betriebsart=K.SER_TELNET, rolle=K.SER_SERVER, host="127.0.0.1", port=port, loop=False)
    assert emu.serial_start(idx)
    return emu, idx, port, b.nenntakt_hz


def _bis_empfangen(emu, idx, n, takt):
    ende = time.monotonic() + 10
    while time.monotonic() < ende and emu.serial_status(idx).bytes_empfangen < n:
        emu.run(takt // 50)
        time.sleep(0.001)


def test_drucker_monitor_zeigt_was_ankommt(qapp):
    from app.ui.serial_widget import SerialWidget
    emu, idx, port, takt = _drucker()
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=5) as s:
            ende = time.monotonic() + 5
            while time.monotonic() < ende and emu.serial_status(idx).zustand != K.SER_VERBUNDEN:
                emu.run(takt // 100)
                time.sleep(0.01)
            emu.run(takt)                                  # Hochlauf: SIO programmiert, Format steht
            s.sendall(b"HALLO\r\n")
            _bis_empfangen(emu, idx, 7, takt)
            ein = emu.serial_monitor(idx)
            arten = [e[2] for e in ein]
            assert K.MON_VERBINDUNG in arten and K.MON_FORMAT in arten
            assert bytes(e[3] for e in ein if e[2] == K.MON_EMPFANGEN) == b"HALLO\r\n"
            assert [e[0] for e in ein] == list(range(len(ein)))
            assert all(a[1] <= b[1] for a, b in zip(ein, ein[1:]))   # Maschinenzeit steigt
            assert emu.serial_monitor(idx, ein[-1][0] + 1) == []

            w = SerialWidget(emu, nur={"IFSS"})
            block = w.block("IFSS")
            assert block.monitor.isHidden()
            block.monitor_knopf.setChecked(True)          # erst beim Aufklappen: mit Vorgeschichte
            text = block.monitor.inhalt()
            assert "Verbindung hergestellt" in text
            assert "← herein" in text and "HALLO<CR><LF>" in text
            assert "herein: 7 B" in block.monitor.zaehler.text()
            block.monitor.leeren()
            s.sendall(b"X")
            _bis_empfangen(emu, idx, 8, takt)
            block.aktualisieren()
            assert block.monitor.inhalt().strip().endswith("X")
            assert "HALLO" not in block.monitor.inhalt()
            w.beenden()
    finally:
        emu.serial_stop(idx)
