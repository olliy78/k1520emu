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
    ("k6313", "dtr", "rfc2217", "ifss"),
    ("k6313", "xon", "telnet", "ifss"),
    ("k6313-ifss", "xon", "telnet", "ifss"),
    ("k6316-ifss", "xon", "telnet", "ifss"),
    ("k6316-v24", "xon", "rfc2217", "ifss"),
    ("k6316-v24", "dtr", "rfc2217", "ifss"),
    ("sd1157", "xon", "telnet", "ifss"),
    ("k6311", "dtr", "rfc2217", "ifss"),    # WP10: Werkseinstellung DTR (S2.7 EIN)
    ("k6311", "xon", "telnet", "ifss"),     # S2.7 AUS, S2.8 EIN
    ("k6311-ifss", "xon", "telnet", "ifss"),
    pytest.param("sd1157", "dtr", "rfc2217", "v24", marks=pytest.mark.xfail(
        strict=True, reason="SD 1157 V.24: Gastverhalten des Abzugs - das DC3 bei vollem Puffer wird nie wieder zurueckgenommen "
               "(mb dc3 bleibt), der Puffer laeuft ueber, etwa alle 4 Zeilen fehlt ein Zeichen "
               "(Merkposten drucker.md Nr. 40b, Waechter Sd1157Fluss.V24SendetNurEinDc3...)")),
]


@pytest.mark.parametrize("typ, fluss, transport, schnittstelle", FAELLE)
def test_druckprobe(typ, fluss, transport, schnittstelle, capsys):
    if transport == "rfc2217":
        pytest.importorskip("serial.rfc2217")
    rc = druckprobe.main(["--typ", typ, "--fluss", fluss, "--transport", transport,
                          "--schnittstelle", schnittstelle, "-q", "--frist", "200"])
    aus = capsys.readouterr().out
    assert rc == 0, aus


def test_dtr_ueber_telnet_wird_abgewiesen():
    """Telnet uebertraegt keine Leitungen: DTR-Protokoll nur mit RFC 2217 (sonst saehe der Rechner "belegt" nie)."""
    with pytest.raises(SystemExit, match="RFC 2217|rfc2217"):
        druckprobe.main(["--typ", "k6313", "--fluss", "dtr", "--transport", "telnet", "-q"])
