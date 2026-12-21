"""Schlanker PDF-Schreiber fuer gerasterte Druckseiten (Merkposten drucker.md Nr. 49).

Warum nicht ``QPdfWriter``: Qt legt JEDES Bild als farbiges JPEG ab (gemessen mit PySide 6.11: auch eine ``QBitmap`` und ein
``Format_Mono``-Bild werden ``/DeviceRGB /DCTDecode``, eine Maske kommt als zweites Bild dazu) - verlustbehaftet und ein
Vielfaches groesser als noetig.  Eine Druckseite ist aber nur schwarz auf weiss: hier wird sie als **Bildmaske** abgelegt
(1 Bit je Pixel, ``/ImageMask true``, zlib/``FlateDecode``), gemalt in Schwarz; die Leselinien liegen als Rechtecke darunter
und scheinen zwischen den Punkten durch.

Koordinaten der Aufrufer: Punkte (1/72 Zoll), Ursprung **oben links** wie bei Qt; umgerechnet wird hier.

**Textschicht (Entwurf 49 §16):** ueber dem Bild liegt der gedruckte Text unsichtbar (Darstellungsart 3), jede Zeile in ihr
Rechteck gestreckt - markierbar, kopierbar, durchsuchbar.  Schrift Courier (nicht eingebettet, wird nie gezeigt), die Codes
werden je Datei vergeben, eine ``/ToUnicode``-Tabelle sagt, welches Zeichen sie sind (auch Kyrillisch, U+FFFD).  Das PDF ist
**getaggt** (``/MarkInfo``, Strukturbaum Document -> P je Zeile, ``/Lang``): ein Vorleseprogramm liest die Zeilen, Bild und
Leselinien sind als Artefakt markiert.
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
    #: Textzeilen: (x, y, b, h, text) in Punkten ab oben links, das Rechteck der gedruckten Zeichen.
    texte: List[Tuple[float, float, float, float, str]] = field(default_factory=list)


def _zahl(v: float) -> str:
    s = f"{v:.3f}".rstrip("0").rstrip(".")
    return s if s not in ("", "-0") else "0"


def _text(s: str) -> str:
    """PDF-Zeichenkette (nur ASCII, Klammern und Rueckstrich maskiert)."""
    s = s.encode("ascii", "replace").decode("ascii")
    return "(" + s.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)") + ")"


#: Courier: jedes Zeichen 0,6 Geviert breit.
_COURIER = 0.6
#: Lage der Grundlinie im Rechteck der Nadelreihe (7 von 9 Nadeln ueber der Grundlinie).
_GRUNDLINIE = 7.0 / 9.0


class _Codes:
    """Zeichen -> Byte der Schrift (je Datei): ASCII bleibt, alles andere bekommt freie Codes ab 80H (dann 01H..1FH)."""

    def __init__(self):
        self.code: dict = {}
        self._frei = list(range(0x80, 0x100)) + list(range(0x01, 0x20)) + [0x7F]

    def kodieren(self, s: str) -> bytes:
        aus = bytearray()
        for ch in s:
            if ch not in self.code:
                if 0x20 <= ord(ch) < 0x7F:
                    self.code[ch] = ord(ch)
                elif self._frei:
                    self.code[ch] = self._frei.pop(0)
                else:
                    ch = "?"                                  # mehr als 255 verschiedene Zeichen: Rest als "?"
                    self.code.setdefault(ch, ord(ch))
            aus.append(self.code[ch])
        return bytes(aus)

    def to_unicode(self) -> bytes:
        def utf16(ch: str) -> str:
            return ch.encode("utf-16-be").hex().upper()
        eintraege = sorted((c, ch) for ch, c in self.code.items())
        teile = ["/CIDInit /ProcSet findresource begin", "12 dict begin", "begincmap",
                 "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def",
                 "/CMapName /K1520-UCS def", "/CMapType 2 def",
                 "1 begincodespacerange", "<00> <FF>", "endcodespacerange"]
        for i in range(0, len(eintraege), 100):
            block = eintraege[i:i + 100]
            teile.append(f"{len(block)} beginbfchar")
            teile += [f"<{c:02X}> <{utf16(ch)}>" for c, ch in block]
            teile.append("endbfchar")
        teile += ["endcmap", "CMapName currentdict /CMap defineresource pop", "end", "end"]
        return "\n".join(teile).encode("ascii")


def _textbefehle(texte, hoehe_pt: float, codes: _Codes, mcid0: int) -> Tuple[List[str], int]:
    """Unsichtbarer Text je Zeile, jede als markierter Inhalt /P mit eigener MCID; Rueckgabe (Befehle, Zahl der Zeilen)."""
    aus, n = [], 0
    for x, y, b, h, text in texte:
        kern = text.strip(" ")
        if not kern:
            continue
        vorne = len(text) - len(text.lstrip(" "))
        k = len(kern)
        zelle = b / max(0.7, k - 0.3)                          # Zeichenschritt: das Rechteck endet an der letzten Spalte
        # Schriftgroesse aus dem Zeichenschritt (Courier: 0,6 Geviert), NICHT gestreckt: mit Tz > 100 sehen Textextraktoren
        # jeden Wortabstand als Spaltenbruch ("Zeile" allein in der Zeile).  Hoehe: Grundlinie wie gedruckt.
        gr = max(1.0, zelle / _COURIER)
        x0 = x - vorne * zelle
        basis = hoehe_pt - (y + _GRUNDLINIE * h)
        # /ActualText = die Zeile, wie sie kopiert und vorgelesen wird.  Ohne sie setzen Betrachter die Woerter aus den
        # Glyphenlagen neu zusammen und machen aus mehreren Leerzeichen eines (Tabellen fallen zusammen), der Einzug fehlt.
        echt = (" " * vorne + kern).encode("utf-16-be").hex().upper()
        # (Gemessen: pdfium - Chrome, Qt - wertet /ActualText nicht aus und fasst jeden Leerraum zusammen, auch U+00A0/
        # U+2007; dort bleibt nur das Kopieren aus dem Programm selbst, Datei ▸ Text kopieren.)
        glyphen = " " * vorne + kern
        aus.append(f"/P <</MCID {mcid0 + n}>> BDC /Span <</ActualText <FEFF{echt}>>> BDC BT 3 Tr /F1 {_zahl(gr)} Tf "
                   f"1 0 0 1 {_zahl(x0)} {_zahl(basis)} Tm <{codes.kodieren(glyphen).hex().upper()}> Tj ET EMC EMC")
        n += 1
    return aus, n


def schreiben(pfad: str, seiten: List[Seite], titel: str = "K1520 Printer", sprache: str = "de-DE") -> None:
    objekte: List[bytes] = []

    def neu(inhalt: bytes) -> int:
        objekte.append(inhalt)
        return len(objekte)

    def strom(kopf: str, daten: bytes) -> bytes:
        return (f"<< {kopf} /Length {len(daten)} >>\nstream\n").encode("ascii") + daten + b"\nendstream"

    katalog = neu(b"")                     # Platzhalter, unten gesetzt
    baum = neu(b"")
    struktur = neu(b"")                    # StructTreeRoot
    dokument = neu(b"")                    # StructElem /Document
    schrift = neu(b"")
    codes = _Codes()
    kinder, absaetze, eltern = [], [], []  # Seiten, P-Elemente, ParentTree-Eintraege je Seite
    for i, s in enumerate(seiten):
        bild = None
        if s.bild_breite > 0 and s.bild_hoehe > 0 and s.bits:
            bild = neu(strom(f"/Type /XObject /Subtype /Image /Width {s.bild_breite} /Height {s.bild_hoehe} "
                             f"/ImageMask true /Decode [1 0] /Filter /FlateDecode", zlib.compress(s.bits, 6)))
        teile = []
        if s.rechtecke:
            teile.append("/Artifact BMC")
            teile.append(f"{_zahl(s.farbe[0])} {_zahl(s.farbe[1])} {_zahl(s.farbe[2])} rg")
            for x, y, b, h in s.rechtecke:
                teile.append(f"{_zahl(x)} {_zahl(s.hoehe_pt - y - h)} {_zahl(b)} {_zahl(h)} re f")
            teile.append("EMC")
        if bild is not None:
            teile.append(f"/Artifact BMC q 0 g {_zahl(s.breite_pt)} 0 0 {_zahl(s.hoehe_pt)} 0 0 cm /Im0 Do Q EMC")
        befehle, n = _textbefehle(s.texte, s.hoehe_pt, codes, 0)
        teile += befehle
        inhalt = neu(strom("/Filter /FlateDecode", zlib.compress("\n".join(teile).encode("ascii"), 6)))
        res = []
        if bild is not None:
            res.append(f"/XObject << /Im0 {bild} 0 R >>")
        if n:
            res.append(f"/Font << /F1 {schrift} 0 R >>")
        seite = neu(b"")
        objekte[seite - 1] = (f"<< /Type /Page /Parent {baum} 0 R /MediaBox [0 0 {_zahl(s.breite_pt)} {_zahl(s.hoehe_pt)}] "
                              f"/Resources << {' '.join(res)} >> /Contents {inhalt} 0 R /StructParents {i} "
                              f"/Tabs /S >>").encode("ascii")
        kinder.append(seite)
        hier = []
        for m in range(n):
            hier.append(neu(f"<< /Type /StructElem /S /P /P {dokument} 0 R /Pg {seite} 0 R /K {m} >>".encode("ascii")))
        absaetze += hier
        eltern.append(f"{i} [{' '.join(f'{p} 0 R' for p in hier)}]")
    objekte[baum - 1] = (f"<< /Type /Pages /Kids [{' '.join(f'{k} 0 R' for k in kinder)}] /Count {len(kinder)} >>"
                         ).encode("ascii")
    objekte[dokument - 1] = (f"<< /Type /StructElem /S /Document /P {struktur} 0 R "
                             f"/K [{' '.join(f'{p} 0 R' for p in absaetze)}] >>").encode("ascii")
    objekte[struktur - 1] = (f"<< /Type /StructTreeRoot /K {dokument} 0 R /ParentTree << /Nums [{' '.join(eltern)}] >> "
                             f"/ParentTreeNextKey {len(seiten)} >>").encode("ascii")
    tu = neu(strom("", codes.to_unicode()))
    objekte[schrift - 1] = (f"<< /Type /Font /Subtype /Type1 /BaseFont /Courier /FirstChar 0 /LastChar 255 "
                            f"/Widths [{' '.join(['600'] * 256)}] /ToUnicode {tu} 0 R >>").encode("ascii")
    objekte[katalog - 1] = (f"<< /Type /Catalog /Pages {baum} 0 R /MarkInfo << /Marked true >> /StructTreeRoot {struktur} 0 R "
                            f"/Lang {_text(sprache)} /ViewerPreferences << /DisplayDocTitle true >> >>").encode("ascii")
    jetzt = datetime.now(timezone.utc).strftime("D:%Y%m%d%H%M%SZ")
    info = neu(f"<< /Title {_text(titel)} /Creator (K1520 Printer) /Producer (K1520 Printer) /CreationDate ({jetzt}) >>"
               .encode("ascii"))

    aus = bytearray(b"%PDF-1.5\n%\xe2\xe3\xcf\xd3\n")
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
