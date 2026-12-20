"""Ausgabe des Blatts: PDF und System-Druck ueber EINE Zeichenroutine (Entwurf 49 §4.5).

**Rasterbild je Seite** (2026-12-20, Merkposten drucker.md Nr. 49): ``seitendeckung`` rastert die Seite mit ``RASTER_DPI``
(300) im Kern (``k1520_printer_raster``, ohne Kernsperre und ohne GIL).  Das PDF schreibt ``pdf_raster`` selbst, je Seite
eine 1-Bit-Bildmaske (``QPdfWriter`` machte aus jedem Bild ein farbiges JPEG); der Druck (``QPrinter``) bekommt je Seite
ein Bild (``seitenbild``), verlustfrei (``QPainter.LosslessImageRendering``, sonst JPEG).  Vorher war jeder Punkt ein Kreis: ~1,5 MB je dichte Seite, und ein Betrachter rechnete lange.
Die Leselinien liegen im PDF als Flaechen unter der Maske.

**Ein Nadelanschlag = EIN runder Punkt.**  Der Kern stempelt je Anschlag ein Rechteck von
``punkt_breite`` Pixeln x ``punkt_hoehe`` Zeilen (``printer_dot``: SD 1157 2 x 1, K6313 4 x 2) in sein
Raster (x: 1/200 bzw. 1/480 Zoll, y: 1/144 bzw. 1/216 Zoll).  ``anschlaege`` findet die Anschlaege
wieder (Erosion mit dem Stempel: ein Pixel ist linke obere Ecke eines Anschlags, wenn das ganze
Rechteck ab ihm gesetzt ist; ueberlappende Anschlaege bleiben so getrennt), und jeder wird als
gefuellter Kreis vom Durchmesser ``Nadelteilung * NADEL_FAKTOR`` gemalt: benachbarte Punkte
ueberlappen leicht, Striche wirken wie Linien.  Frueher wurde jede Pixelfolge in Teilpunkte zerlegt -
beim K6313 wurden aus einem Anschlag vier kleine Kreise, das Bild wirkte grau.  Pixel, die kein
ganzer Stempel deckt (Blattrand), werden einzeln als Punkt gemalt, damit nichts verloren geht.
Durchmesser und Faktor sind **Darstellung** (Mechanikmass des Punktes ``[?]``, Merkposten 3).

**Seitenumbruch** an der Formularlaenge (``formular_zoll``, Vorgabe 12 Zoll wie im Kern); leere
Seiten am Ende entfallen.

**Papier.**  PDF und Druck kommen auf das **eingelegte Papierformat** (``typen.Papierformat``, je Geraet waehlbar), in
Originalgroesse: die linke Papierkante liegt ``typen.RAND_LINKS_ZOLL`` vor der ersten Spalte des Geraets, eine Seite ist so
hoch wie das Papier.  Was neben dem Papier gedruckt wuerde, liegt nicht auf dem Papier und entfaellt.  Im PDF ist die Seite
genau das Papier; am Drucker wird das Papier gleichmaessig in den bedruckbaren Bereich eingepasst (die Raender des Druckers
wuerden sonst Punkte abschneiden).  Format und Ausrichtung bekommt der ``QPrinter`` vor dem Dialog (sonst US Letter o. ae.).
**Leselinien** (Tabellierpapier): vorgedruckte gruene Streifen von je ``LESELINIE_ZOLL`` Hoehe, unabhaengig vom Zeilenabstand
des Druckers; sie erscheinen auch im PDF und im Ausdruck.  Das Fuehrungslochband des Endlospapiers ist nur Bildschirm.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Iterator, List, Tuple

from PySide6.QtCore import QRectF, Qt
from PySide6.QtGui import QBrush, QColor, QImage, QPageLayout, QPageSize, QPainter
from PySide6.QtPrintSupport import QPrinter

from app.printertool.typen import Papier, Papierformat

#: Durchmesser des gemalten Punkts im Verhaeltnis zur Nadelteilung (Darstellung): etwas ueber 1, damit sich
#: benachbarte Punkte leicht ueberlappen und Striche als Linien erscheinen (SD 1157 und K6313: 1/72" * 1,36 = 0,48 mm;
#: waagerechter Punktabstand im Zeichen SD 1157 0,5 mm).  1,7 wirkte verschmiert (Anwender 2026-12-20: 20 % kleiner).
NADEL_FAKTOR = 1.36
#: Aufloesung des Rasterbilds einer Seite (PDF und Druck) in Punkten je Zoll; Punkt bei 300 dpi rund 6 Bildpunkte breit.
RASTER_DPI = 300
#: Hoehe eines Leselinien-Streifens (Zoll) und seine Farbe.
LESELINIE_ZOLL = 1 / 6.0
LESELINIE_FARBE = QColor(214, 236, 214)

#: Qt-Seitengroessen der Formate (``typen.Papierformat.norm``).
QT_GROESSE = {"A4": QPageSize.A4, "A3": QPageSize.A3, "B3": QPageSize.B3, "A2": QPageSize.A2}


@dataclass
class BlattKopie:
    """Ein Abzug des Blatts: ``daten`` = ``hoehe`` Zeilen zu ``(breite+7)//8`` Byte, Bit 7 links."""
    breite: int
    hoehe: int
    daten: bytes
    xdpi: int = 200
    ydpi: int = 144
    punkt_breite: int = 2        #: Stempel eines Anschlags (``printer_dot``)
    punkt_hoehe: int = 1
    teilung: int = 2             #: Nadelteilung in Zeilen

    def durchmesser_zoll(self) -> float:
        """Durchmesser des gemalten Punkts in Zoll."""
        return self.teilung / float(self.ydpi) * NADEL_FAKTOR

    @property
    def zb(self) -> int:
        return (self.breite + 7) // 8

    def formular_zeilen(self, zoll: float) -> int:
        return max(1, int(round(zoll * self.ydpi)))


def anschlaege(zeile, breite: int, hoehe: int, y0: int, y1: int, fw: int, fh: int) -> Iterator[Tuple[float, float]]:
    """Mitten der Nadelanschlaege, die in den Zeilen ``y0 <= y < y1`` beginnen, als ``(x, y)`` in Blattkoordinaten
    (stetig: Pixel x reicht von x bis x+1).  ``zeile(y)`` liefert Zeile y als ``int`` (Bit ``breite-1`` = Pixel 0).

    Erosion mit dem ``fw`` x ``fh``-Stempel; Pixel ohne ganzen Stempel kommen als eigener Punkt heraus."""
    fw, fh = max(1, fw), max(1, fh)
    hoch = breite - 1
    y0, y1 = max(0, y0), min(y1, hoehe)
    waag: dict = {}
    ero: dict = {}

    def w(y: int) -> int:                       # Zeile waagerecht erodiert
        if y not in waag:
            r = zeile(y) if 0 <= y < hoehe else 0
            h = r
            for k in range(1, fw):
                h &= r << k
            waag[y] = h
        return waag[y]

    def e(y: int) -> int:                       # Anschlaege mit linker oberer Ecke in Zeile y
        if y not in ero:
            v = w(y)
            for dy in range(1, fh):
                if not v:
                    break
                v &= w(y + dy)
            ero[y] = v
        return ero[y]

    mx, my = fw / 2.0, fh / 2.0
    for y in range(y0, y1):
        r = zeile(y)
        if not r:
            continue
        v = e(y)
        deck = 0
        for dy in range(fh):
            u = v if dy == 0 else e(y - dy)
            for k in range(fw):
                deck |= u >> k
        rest = r & ~deck
        while v:
            b = v & -v
            v ^= b
            yield (hoch - (b.bit_length() - 1) + mx, y + my)
        while rest:
            b = rest & -rest
            rest ^= b
            yield (hoch - (b.bit_length() - 1) + 0.5, y + 0.5)


def punkte(kopie: BlattKopie, y0: int, y1: int) -> Iterator[Tuple[float, float]]:
    """Alle Nadelanschlaege, die in den Zeilen ``y0 <= y < y1`` beginnen, als Mitte ``(x, y)`` in Blattkoordinaten."""
    zb, daten = kopie.zb, kopie.daten
    return anschlaege(lambda y: int.from_bytes(daten[y * zb:(y + 1) * zb], "big"), zb * 8, kopie.hoehe, y0, y1,
                      kopie.punkt_breite, kopie.punkt_hoehe)


def punkte_zaehlen(kopie: BlattKopie, y0: int = 0, y1: int = 1 << 30) -> int:
    return sum(1 for _ in punkte(kopie, y0, y1))


def leselinien_zeichnen(painter: QPainter, x: float, y: float, breite: float, hoehe: float, je_zoll: float) -> None:
    """Gruene Streifen eines Tabellierpapiers in das Rechteck (Painter-Einheiten, ``je_zoll`` je Zoll Papier), ab der
    Oberkante der Seite: der erste Streifen weiss, der zweite gruen usw."""
    s = LESELINIE_ZOLL * je_zoll
    painter.save()
    painter.setPen(Qt.NoPen)
    painter.setBrush(QBrush(LESELINIE_FARBE))
    k = 1
    while k * s < hoehe:
        painter.drawRect(QRectF(x, y + k * s, breite, min(s, hoehe - k * s)))
        k += 2
    painter.restore()


def seiten(kopie: BlattKopie, formular_zeilen: int) -> List[Tuple[int, int]]:
    """Zeilenbereiche der Seiten; leere Seiten (ausser der ersten) entfallen."""
    out = []
    for y0 in range(0, max(1, kopie.hoehe), formular_zeilen):
        y1 = y0 + formular_zeilen
        if not out or punkte_zaehlen(kopie, y0, y1) > 0:
            out.append((y0, y1))
    return out


def seitendeckung(kopie: BlattKopie, papier: Papier, fmt: Papierformat, y0: int, y1: int,
                  dpi: int = RASTER_DPI) -> Tuple[bytearray, int, int, int, int]:
    """Die Seite ``fmt`` (Blattzeilen [y0, y1)) in ``dpi`` gerastert (im Kern, ohne Kernsperre/GIL): Rueckgabe
    (Deckung 0..255 mit 255 = schwarz, Bytes je Zeile, Breite, Hoehe, Punkte).  Linke Papierkante = Blattpixel
    ``papier.x0_zoll * xdpi`` (``typen.Papier``); was neben dem Papier liegt, entfaellt."""
    from app.core_binding import k1520 as B
    w, h = max(1, int(round(fmt.breite_zoll * dpi))), max(1, int(round(fmt.hoehe_zoll * dpi)))
    stride = (w + 3) & ~3
    deckung = bytearray(stride * h)
    zeilen = max(0, min(y1, kopie.hoehe) - y0)
    n = 0
    if zeilen > 0:
        bits = bytearray(kopie.daten[y0 * kopie.zb:(y0 + zeilen) * kopie.zb])
        n = B.drucker_rastern(bits, kopie.zb, kopie.breite, zeilen, kopie.punkt_breite, kopie.punkt_hoehe,
                              papier.x0_zoll * kopie.xdpi, 0.0, dpi / kopie.xdpi, dpi / kopie.ydpi,
                              kopie.durchmesser_zoll() * dpi, deckung, stride, w, h)
    return deckung, stride, w, h, n


def leselinien_streifen(hoehe_zoll: float) -> List[Tuple[float, float]]:
    """Gruene Streifen einer Seite als (oben, Hoehe) in Zoll: der erste Streifen weiss, der zweite gruen usw."""
    s, aus, k = LESELINIE_ZOLL, [], 1
    while k * s < hoehe_zoll:
        aus.append((k * s, min(s, hoehe_zoll - k * s)))
        k += 2
    return aus


def seitenbild(kopie: BlattKopie, papier: Papier, fmt: Papierformat, y0: int, y1: int, leselinien: bool,
               dpi: int = RASTER_DPI) -> Tuple[QImage, int]:
    """Die ganze Seite als Bild (Papier weiss, Leselinien, Punkte schwarz) in ``dpi`` - fuer den Druck."""
    deckung, stride, w, h, n = seitendeckung(kopie, papier, fmt, y0, y1, dpi)
    seite = QImage(w, h, QImage.Format_RGB32)
    seite.fill(QColor(255, 255, 255))
    p = QPainter(seite)
    if leselinien:
        for oben, hoehe in leselinien_streifen(fmt.hoehe_zoll):
            p.fillRect(QRectF(0, oben * dpi, w, hoehe * dpi), LESELINIE_FARBE)
    p.drawImage(0, 0, QImage(deckung, w, h, stride, QImage.Format_Alpha8))    # Alpha8 = schwarz mit Deckung
    p.end()
    return seite, n


def seiten_zeilen(kopie: BlattKopie, fmt: Papierformat) -> int:
    """Blattzeilen je Seite = Hoehe des Papiers."""
    return kopie.formular_zeilen(fmt.hoehe_zoll)


def pdf_speichern(pfad: str, kopie: BlattKopie, papier: Papier = Papier(), format_schluessel: str = "",
                  leselinien: bool = False, titel: str = "K1520 Printer") -> int:
    """Das Blatt als PDF, eine Seite je Papierlaenge, die Seite = das Papier in Originalgroesse; Rueckgabe = Zahl der Punkte.
    Je Seite eine 1-Bit-Bildmaske in ``RASTER_DPI`` (``pdf_raster``), Leselinien als Rechtecke darunter."""
    from app.core_binding import k1520 as B
    from app.printertool import pdf_raster
    fmt = papier.format(format_schluessel)
    bw, bh = fmt.breite_zoll * 72.0, fmt.hoehe_zoll * 72.0
    streifen = [(0.0, o * 72.0, bw, hh * 72.0) for o, hh in leselinien_streifen(fmt.hoehe_zoll)] if leselinien else []
    farbe = (LESELINIE_FARBE.redF(), LESELINIE_FARBE.greenF(), LESELINIE_FARBE.blueF())
    blaetter, gesamt = [], 0
    for y0, y1 in seiten(kopie, seiten_zeilen(kopie, fmt)):
        deckung, stride, w, h, n = seitendeckung(kopie, papier, fmt, y0, y1)
        gesamt += n
        blaetter.append(pdf_raster.Seite(bw, bh, w, h, B.drucker_bits(deckung, stride, w, h) if n else b"", streifen, farbe))
    pdf_raster.schreiben(pfad, blaetter, titel)
    return gesamt


def seite_einrichten(printer, papier: Papier = Papier(), format_schluessel: str = "") -> None:
    """Papierformat und Ausrichtung am ``QPrinter`` voreinstellen (VOR dem Druckdialog; dort noch aenderbar)."""
    fmt = papier.format(format_schluessel)
    printer.setPageSize(QPageSize(QT_GROESSE[fmt.norm]))
    printer.setPageOrientation(QPageLayout.Landscape if fmt.quer else QPageLayout.Portrait)


def drucken(printer, kopie: BlattKopie, papier: Papier = Papier(), format_schluessel: str = "", leselinien: bool = False) -> int:
    """Auf einen ``QPrinter``: je Papierlaenge eine Seite als Rasterbild (``RASTER_DPI``), gleichmaessig in den bedruckbaren
    Bereich der im Dialog gewaehlten Seite eingepasst (mittig)."""
    fmt = papier.format(format_schluessel)
    painter = QPainter(printer)
    if not painter.isActive():
        return 0
    seite = printer.pageRect(QPrinter.DevicePixel)
    res = printer.resolution()
    je_zoll = res * min(seite.width() / (fmt.breite_zoll * res), seite.height() / (fmt.hoehe_zoll * res))
    ox = (seite.width() - fmt.breite_zoll * je_zoll) / 2.0
    oy = (seite.height() - fmt.hoehe_zoll * je_zoll) / 2.0
    ziel = QRectF(ox, oy, fmt.breite_zoll * je_zoll, fmt.hoehe_zoll * je_zoll)
    gesamt = 0
    for i, (y0, y1) in enumerate(seiten(kopie, seiten_zeilen(kopie, fmt))):
        if i:
            printer.newPage()
        bild, n = seitenbild(kopie, papier, fmt, y0, y1, leselinien)
        painter.setRenderHint(QPainter.SmoothPixmapTransform, True)
        # Verlustfrei: ohne den Hinweis legt Qt das Seitenbild im Druckstrom (PDF an CUPS) als JPEG ab - Artefakte an jeder
        # Punktkante.  Mit ihm Flate, und eine Druckseite bleibt trotzdem klein (meist weiss).
        painter.setRenderHint(QPainter.LosslessImageRendering, True)
        painter.drawImage(ziel, bild)
        gesamt += n
    painter.end()
    return gesamt
