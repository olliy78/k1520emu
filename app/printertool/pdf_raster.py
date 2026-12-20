"""Schlanker PDF-Schreiber fuer gerasterte Druckseiten (Merkposten drucker.md Nr. 49).

Warum nicht ``QPdfWriter``: Qt legt JEDES Bild als farbiges JPEG ab (gemessen mit PySide 6.11: auch eine ``QBitmap`` und ein
``Format_Mono``-Bild werden ``/DeviceRGB /DCTDecode``, eine Maske kommt als zweites Bild dazu) - verlustbehaftet und ein
Vielfaches groesser als noetig.  Eine Druckseite ist aber nur schwarz auf weiss: hier wird sie als **Bildmaske** abgelegt
(1 Bit je Pixel, ``/ImageMask true``, zlib/``FlateDecode``), gemalt in Schwarz; die Leselinien liegen als Rechtecke darunter
und scheinen zwischen den Punkten durch.

Koordinaten der Aufrufer: Punkte (1/72 Zoll), Ursprung **oben links** wie bei Qt; umgerechnet wird hier.
"""

from __future__ import annotations

import zlib
from dataclasses import dataclass, field
from datetime import datetime, timezone
from typing import List, Tuple


@dataclass
class Seite:
    breite_pt: float
    hoehe_pt: float
    #: Bildmaske: ``bild_breite`` x ``bild_hoehe`` Pixel, Zeilen zu ``(bild_breite+7)//8`` Byte, Bit 7 links, 1 = schwarz.
    bild_breite: int = 0
    bild_hoehe: int = 0
    bits: bytes = b""
    #: Gefuellte Rechtecke unter dem Bild: (x, y, b, h) in Punkten ab oben links.
    rechtecke: List[Tuple[float, float, float, float]] = field(default_factory=list)
    farbe: Tuple[float, float, float] = (0.84, 0.925, 0.84)


def _zahl(v: float) -> str:
    s = f"{v:.3f}".rstrip("0").rstrip(".")
    return s if s not in ("", "-0") else "0"


def _text(s: str) -> str:
    """PDF-Zeichenkette (nur ASCII, Klammern und Rueckstrich maskiert)."""
    s = s.encode("ascii", "replace").decode("ascii")
    return "(" + s.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)") + ")"


def schreiben(pfad: str, seiten: List[Seite], titel: str = "K1520 Printer") -> None:
    objekte: List[bytes] = []

    def neu(inhalt: bytes) -> int:
        objekte.append(inhalt)
        return len(objekte)

    def strom(kopf: str, daten: bytes) -> bytes:
        return (f"<< {kopf} /Length {len(daten)} >>\nstream\n").encode("ascii") + daten + b"\nendstream"

    katalog = neu(b"")                     # Platzhalter, unten gesetzt
    baum = neu(b"")
    kinder = []
    for s in seiten:
        bild = None
        if s.bild_breite > 0 and s.bild_hoehe > 0 and s.bits:
            bild = neu(strom(f"/Type /XObject /Subtype /Image /Width {s.bild_breite} /Height {s.bild_hoehe} "
                             f"/ImageMask true /Decode [1 0] /Filter /FlateDecode", zlib.compress(s.bits, 6)))
        teile = []
        if s.rechtecke:
            teile.append(f"{_zahl(s.farbe[0])} {_zahl(s.farbe[1])} {_zahl(s.farbe[2])} rg")
            for x, y, b, h in s.rechtecke:
                teile.append(f"{_zahl(x)} {_zahl(s.hoehe_pt - y - h)} {_zahl(b)} {_zahl(h)} re f")
        if bild is not None:
            teile.append(f"q 0 g {_zahl(s.breite_pt)} 0 0 {_zahl(s.hoehe_pt)} 0 0 cm /Im0 Do Q")
        inhalt = neu(strom("/Filter /FlateDecode", zlib.compress("\n".join(teile).encode("ascii"), 6)))
        res = f"/Resources << /XObject << /Im0 {bild} 0 R >> >>" if bild is not None else "/Resources << >>"
        kinder.append(neu((f"<< /Type /Page /Parent {baum} 0 R /MediaBox [0 0 {_zahl(s.breite_pt)} {_zahl(s.hoehe_pt)}] "
                           f"{res} /Contents {inhalt} 0 R >>").encode("ascii")))
    objekte[baum - 1] = (f"<< /Type /Pages /Kids [{' '.join(f'{k} 0 R' for k in kinder)}] /Count {len(kinder)} >>"
                         ).encode("ascii")
    objekte[katalog - 1] = f"<< /Type /Catalog /Pages {baum} 0 R >>".encode("ascii")
    jetzt = datetime.now(timezone.utc).strftime("D:%Y%m%d%H%M%SZ")
    info = neu(f"<< /Title {_text(titel)} /Creator (K1520 Printer) /Producer (K1520 Printer) /CreationDate ({jetzt}) >>"
               .encode("ascii"))

    aus = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    lagen = []
    for i, o in enumerate(objekte, 1):
        lagen.append(len(aus))
        aus += f"{i} 0 obj\n".encode("ascii") + o + b"\nendobj\n"
    xref = len(aus)
    aus += f"xref\n0 {len(objekte) + 1}\n0000000000 65535 f \n".encode("ascii")
    for l in lagen:
        aus += f"{l:010d} 00000 n \n".encode("ascii")
    aus += (f"trailer\n<< /Size {len(objekte) + 1} /Root {katalog} 0 R /Info {info} 0 R >>\nstartxref\n{xref}\n%%EOF\n"
            ).encode("ascii")
    with open(pfad, "wb") as f:
        f.write(aus)
