"""Druckprobe (tools/drucker/druckprobe.py): eine bekannte Datei wie ein Rechner auf jeden Drucker schicken.

Der Sender beachtet XON/XOFF bzw. DTR (ueber RFC 2217 als DSR), die Leitung ist "duenn" (hoechstens ein Zeichen
unterwegs), die Zeit ist Maschinenzeit.  Geprueft wird gegen die Pruefdatei tests/fixtures/drucker/druckprobe.txt:
alles angenommen, alle 40 Zeilen gedruckt, jede Zeile so breit wie ihre Zeichenzahl, kein DC4, Drucker am Ende bereit.

Anlass (2026-11-15): Ausdruck aus TP am A5120 brach nach einigen Zeilen ab - K6313 meldete "Puffer voll" weder per
DTR noch per DC3 (Merkposten drucker.md Nr. 39), K6316 V.24 nahm nach RTS-Halt nichts mehr an (Nr. 40).
"""

import sys
from pathlib import Path

import pytest

from conftest import requires_core

pytestmark = requires_core

WURZEL = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(WURZEL / "tools" / "drucker"))
import druckprobe  # noqa: E402

FAELLE = [
    ("k6313", "v24", "dtr", "rfc2217"),
    ("k6313", "v24", "xon", "telnet"),
    ("k6313", "ifss", "xon", "telnet"),
    ("k6316", "ifss", "xon", "telnet"),
    ("k6316", "v24", "xon", "rfc2217"),
    ("k6316", "v24", "dtr", "rfc2217"),
    ("sd1157", "ifss", "xon", "telnet"),
    ("k6311", "v24", "dtr", "rfc2217"),    # WP10: Werkseinstellung DTR (S2.7 EIN)
    ("k6311", "v24", "xon", "telnet"),     # S2.7 AUS, S2.8 EIN
    ("k6311", "ifss", "xon", "telnet"),
    pytest.param("sd1157", "v24", "dtr", "rfc2217", marks=pytest.mark.xfail(
        strict=True, reason="SD 1157 V.24: Gastverhalten des Abzugs - das DC3 bei vollem Puffer wird nie wieder zurueckgenommen "
               "(mb dc3 bleibt), der Puffer laeuft ueber, etwa alle 4 Zeilen fehlt ein Zeichen "
               "(Merkposten drucker.md Nr. 40b, Waechter Sd1157Fluss.V24SendetNurEinDc3...)")),
]


@pytest.mark.parametrize("geraet, interface, fluss, transport", FAELLE)
def test_druckprobe(geraet, interface, fluss, transport, capsys):
    if transport == "rfc2217":
        pytest.importorskip("serial.rfc2217")
    rc = druckprobe.main(["--geraet", geraet, "--interface", interface, "--fluss", fluss, "--transport", transport,
                          "-q", "--frist", "200"])
    aus = capsys.readouterr().out
    assert rc == 0, aus


def test_dtr_ueber_telnet_wird_abgewiesen():
    """Telnet uebertraegt keine Leitungen: DTR-Protokoll nur mit RFC 2217 (sonst saehe der Rechner "belegt" nie)."""
    with pytest.raises(SystemExit, match="RFC 2217|rfc2217"):
        druckprobe.main(["--geraet", "k6313", "--interface", "v24", "--fluss", "dtr", "--transport", "telnet", "-q"])
