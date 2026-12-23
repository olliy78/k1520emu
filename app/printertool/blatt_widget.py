"""BlattWidget: das Papierblatt des Druckers (Entwurf 49 §4.5) - weisses Blatt, schwarze Punkte.

Kein ``ScreenWidget`` und kein OpenGL: ein einfaches ``QWidget``, das ein Bitbild zeichnet.

**Datenhaltung.**  Das Widget haelt eine eigene Kopie des Blatts (1 Bit je Punkt, Zeilen auf
4 Byte aufgefuellt).  Gezeichnet wird je Nadelanschlag EIN runder Punkt - aber nicht Punkt fuer Punkt bei jedem
Neuaufbau, sondern aus einem **Bildpuffer**: Kacheln von ``BAND`` Blattzeilen x ``KACHEL_BREITE`` Bildschirmpunkten, im
Kern gerastert (``k1520_printer_raster``, ohne Kernsperre und ohne GIL) und behalten, bis neue Zeilen kommen oder sich
Massstab/Punktgroesse aendern.  Vorher rechnete Python je Bild die Anschlaege der Baender am Kopf neu und hielt dabei den
GIL - der Emulationsfaden des Druckers fiel beim Drucken auf 0,4-0,6x Echtzeit (Merkposten drucker.md Nr. 48/49).  Der Kern kennt nur
einen Versionszaehler, keine Aenderungsliste: holt wird deshalb nicht jedes Mal das ganze
Blatt, sondern die Zeilen ab ``min(Kopfzeile vorher, Kopfzeile jetzt) - ZEILEN_VORLAUF``.  Punkte
entstehen nur in der Naehe der Nadeln, und die Nadeln stehen zwischen zwei Abfragen nicht
ausserhalb dieses Bereichs (Papier und Kopf bewegen sich in beschraenkten Schritten); die ganze
Kopie wird nur beim ersten Lesen, nach "Blatt leeren" und bei Breitenaenderung neu geholt.

**Ansicht.**  ``zoom`` = Bildschirmpixel je Blattpixel.  Im Modus "Einpassen" folgt der Zoom der
Fensterbreite.  "Blatt folgen" (Vorgabe) zeigt den Drucker wie er dasteht: der Druckkopf sitzt
UNTEN auf der Zeile, die gerade entsteht, und verdeckt sie auf ``KOPF_ZEICHEN`` Zeichen Breite; die
fertigen Zeilen darueber sind lesbar und wandern mit dem Papier nach oben.  Das Endlospapier reicht
dabei vom Blattanfang bis unter den Kopf; ueber der Oberkante liegt die Tischplatte (beim Start
schaut nur der obere Rand des Blatts heraus).  Wer hochrollt, beendet
das Folgen; dann zeigt nur noch das Dreieck auf der Schiene, wo der Kopf steht.  Wer bis ans Ende
rollt (der Ausschnitt, den "Folgen" zeigen wuerde), schaltet es wieder ein.

**Papier** (nur Bahn 0, ``set_papier``): das eingelegte Format bestimmt die sichtbare Breite (linke Kante und Breite in
Blattpixeln) und - ueber ``set_formular_zeilen`` - die Seitenhoehe mit der Perforation dazwischen.  Punkte neben dem Papier
werden nicht gezeichnet.  *Endlospapier* (``set_endlos``) setzt links und rechts das Fuehrungslochband an (``LOCHBAND_ZOLL``
breit, Loecher im Abstand 1/2 Zoll, Perforation als duenne Linie) - nur Bildschirm, nicht im PDF.  *Leselinien*
(``set_leselinien``): gruene Streifen wie im PDF (``ausgabe.LESELINIE_ZOLL``).

**Masse kommen aus dem Kern** (``printer_geometry``/``printer_sheet_size``): kein Rasterwert ist
hier fest verdrahtet.
"""

from __future__ import annotations

import math
from typing import Optional

from PySide6.QtCore import QPointF, QRectF, Qt, Signal
from PySide6.QtGui import QBrush, QColor, QImage, QPainter, QPen, QPolygonF

from app.printertool import ausgabe
from PySide6.QtWidgets import QWidget

#: So viele Zeilen oberhalb der Kopfzeile werden bei jeder Abfrage erneut gelesen.
ZEILEN_VORLAUF = 48
#: Breite des Druckkopfs in Zeichen (10 je Zoll): das gedruckte Zeichen und je drei links und rechts.
KOPF_ZEICHEN = 7
#: Ueberstand des Kopfgehaeuses ueber die oberste Nadel und Papier unter der untersten Nadel (Zoll).
KOPF_UEBER_ZOLL = 0.03
KOPF_UNTER_ZOLL = 0.10
#: Hoehe der Schiene (Kopfbahn) am unteren Rand in Bildschirmpixeln.
SCHIENE = 16
#: Nadelband des Kopfes: 9 Nadeln im Abstand von 2 Zeilen (Darstellung, keine Mechanikangabe).
NADELBAND_ZEILEN = 18
ZOOM_MIN, ZOOM_MAX = 0.05, 8.0
#: Blattzeilen je Kachel des Bildpuffers (``_kachel``) und Breite einer Kachel in Bildschirmpunkten.
BAND = 32
KACHEL_BREITE = 1024
#: So viele Kacheln werden hoechstens behalten (aelteste zuerst verworfen).
KACHELN_MAX = 400
#: Fuehrungslochband des Endlospapiers: Breite je Seite, Lochabstand, Lochdurchmesser (Zoll; uebliche Traktorlochung).
LOCHBAND_ZOLL = 0.5
LOCH_ABSTAND_ZOLL = 0.5
LOCH_ZOLL = 0.157
#: Farben: Tischplatte, Perforation.
TISCH = QColor(58, 60, 64)
PERFORATION = QColor(150, 150, 150)

class BlattWidget(QWidget):
    """Zeichnet das Blatt; ``aktualisieren(emu)`` zieht Blatt und Kopf aus dem Kern nach."""

    #: Ansicht (Ausschnitt, Zoom, Blattgroesse) hat sich geaendert - die Rollbalken ziehen nach.
    ansicht_geaendert = Signal()
    #: Der Anwender hat von Hand gerollt oder gezoomt: "Blatt folgen" ist damit aus.
    folgen_beendet = Signal()
    #: Der Anwender hat bis ans Ende gerollt: "Blatt folgen" ist wieder an.
    folgen_begonnen = Signal()
    #: Kopf bewegt: (x_pixel, y_zeile, lauf) - fuer die Statuszeile.
    kopf_geaendert = Signal(int, int, int)

    def __init__(self, parent=None, bahn: int = 0):
        super().__init__(parent)
        #: Bahn des Kerns: 0 = Endlospapier, 1 = Vorsteckbeleg (K6316).  Auf dem Beleg steht der Kopf nur, solange
        #: der Beleg unter der Druckzeile liegt; seine x-Lage ist die des Kopfes minus der Linkskante des Belegs.
        self._bahn = int(bahn)
        self.setMinimumSize(320, 240 if bahn == 0 else 120)
        self.setFocusPolicy(Qt.NoFocus)
        self.setAutoFillBackground(False)
        self._breite = 0                 # Blattpixel
        self._hoehe = 0                  # gelesene Zeilen
        self._zb = 0                     # Bytes je Zeile (Kern)
        self._stride = 0                 # Bytes je Zeile (hier, auf 4 aufgefuellt)
        self._daten = bytearray()
        self._version = -1
        self._xdpi, self._ydpi = 200, 144
        self._punkt = (2, 1, 2)          # Stempel eines Anschlags (Breite, Hoehe, Nadelteilung) aus printer_dot
        self._kacheln: dict = {}         # (Band, Spalte) -> (Schluessel des Massstabs, QImage Alpha8)
        self._kopf = (0, 0, 0)
        self._kopf_y_vorher = 0
        self._zoom = 0.5
        self._einpassen = True
        self._folgen = True
        self._ox = 0.0                   # Blattkoordinaten der linken oberen Ecke der Ansicht
        self._oy = 0.0
        self._formular_zeilen = 0        # 0 = keine Perforation zeichnen
        self._schnitte = []              # Zeilen der Schnitte (K6316)
        self._kopf_sichtbar = True
        self._farbe_punkt = QColor(0, 0, 0)
        self._papier: Optional[tuple] = None   # (linke Kante, Breite) in Blattpixeln; None = ganzes Blatt (Beleg)
        self._endlos = True
        self._leselinien = False

    # ── Abfragen ─────────────────────────────────────────────────────────────

    def blatt_breite(self) -> int:
        return self._breite

    def blatt_hoehe(self) -> int:
        return self._hoehe

    def raster(self) -> tuple:
        return (self._xdpi, self._ydpi)

    def kopf(self) -> tuple:
        return self._kopf

    def zoom(self) -> float:
        return self._zoom

    def einpassen(self) -> bool:
        return self._einpassen

    def folgen(self) -> bool:
        return self._folgen

    def ansicht_ursprung(self) -> tuple:
        return (self._ox, self._oy)

    def punkt_gesetzt(self, x: int, y: int) -> bool:
        if not (0 <= x < self._breite and 0 <= y < self._hoehe):
            return False
        return bool(self._daten[y * self._stride + (x >> 3)] & (0x80 >> (x & 7)))

    def punkte_zaehlen(self) -> int:
        return int.from_bytes(self._daten, "big").bit_count()

    def kopie(self):
        """Eine Kopie fuer die Ausgabe (PDF/Druck): :class:`app.printertool.ausgabe.BlattKopie`."""
        from app.printertool.ausgabe import BlattKopie
        zeilen = bytearray()
        for y in range(self._hoehe):
            zeilen += self._daten[y * self._stride:y * self._stride + self._zb]
        fw, fh, t = self._punkt
        return BlattKopie(self._breite, self._hoehe, bytes(zeilen), self._xdpi, self._ydpi, fw, fh, t)

    # ── Einstellung ──────────────────────────────────────────────────────────

    def set_formular_zeilen(self, zeilen: int) -> None:
        zeilen = max(0, int(zeilen))
        if zeilen != self._formular_zeilen:
            self._formular_zeilen = zeilen
            self.update()

    def set_papier(self, x0: float, breite: float) -> None:
        """Eingelegtes Papier: linke Kante und Breite in Blattpixeln (die Hoehe kommt ueber ``set_formular_zeilen``)."""
        neu = (float(x0), float(breite))
        if neu != self._papier:
            self._papier = neu
            self._nachfuehren()
            self.ansicht_geaendert.emit()
            self.update()

    def papier(self) -> Optional[tuple]:
        return self._papier

    def set_endlos(self, an: bool) -> None:
        self._endlos = bool(an)
        self._nachfuehren()
        self.ansicht_geaendert.emit()
        self.update()

    def endlos(self) -> bool:
        return self._endlos

    def set_leselinien(self, an: bool) -> None:
        self._leselinien = bool(an)
        self.update()

    def leselinien(self) -> bool:
        return self._leselinien

    def bereich_x(self) -> tuple:
        """Waagerecht darstellbarer Bereich (Blattpixel): das Papier samt Lochband, ohne Papier das ganze Blatt."""
        if self._papier is None:
            return (0.0, float(self._breite))
        x0, b = self._papier
        rand = LOCHBAND_ZOLL * self._xdpi if self._endlos else 0.0
        return (x0 - rand, x0 + b + rand)

    def set_kopf_sichtbar(self, sichtbar: bool) -> None:
        self._kopf_sichtbar = bool(sichtbar)
        self.update()

    def set_folgen(self, an: bool) -> None:
        an = bool(an)
        if an != self._folgen:
            self._folgen = an
        if an:
            self._nachfuehren()
        self.ansicht_geaendert.emit()
        self.update()

    def set_einpassen(self, an: bool) -> None:
        self._einpassen = bool(an)
        self._zoom_einpassen()
        self._nachfuehren()
        self.ansicht_geaendert.emit()
        self.update()

    def set_zoom(self, zoom: float, *, von_hand: bool = False) -> None:
        """Zoom setzen (schaltet "Einpassen" ab)."""
        zoom = min(ZOOM_MAX, max(ZOOM_MIN, float(zoom)))
        self._einpassen = False
        if abs(zoom - self._zoom) > 1e-9:
            self._zoom = zoom
        if von_hand:
            self.folgen_beendet.emit()
        else:
            self._nachfuehren()
        self._begrenzen()
        self.ansicht_geaendert.emit()
        self.update()

    def rollen_nach(self, ox: float, oy: float) -> None:
        """Von Hand gerollt (Rollbalken): am Ende schaltet das Folgen ein, sonst aus."""
        self._ox, self._oy = float(ox), float(oy)
        self._begrenzen()
        self._folgen_von_hand(self._oy >= self.ende_oy() - 0.5)
        self.update()

    def _folgen_von_hand(self, an: bool) -> None:
        if an == self._folgen:
            return
        self._folgen = an
        if an:
            self._nachfuehren()
            self.folgen_begonnen.emit()
        else:
            self.folgen_beendet.emit()
        self.ansicht_geaendert.emit()

    def _nadelband(self) -> float:
        """Hoehe des Nadelbands in Blattzeilen."""
        return NADELBAND_ZEILEN * self._ydpi / 144.0

    def ende_oy(self) -> float:
        """Ansichtsursprung bei "Blatt folgen": die Kopfzeile unten, knapp ueber der Schiene.  Auf dem Endlospapier
        darf das negativ sein (Papier vor dem Blattanfang), auf dem Beleg nicht."""
        sh = self.ansicht_masse()[1]
        if self._bahn == 0 or self._kopf_sichtbar:
            unten = self._kopf[1] + self._nadelband() + KOPF_UNTER_ZOLL * self._ydpi
        else:
            unten = self._hoehe
        e = unten - sh
        return e if self._bahn == 0 else max(0.0, e)

    def roll_bereich(self) -> tuple:
        """(kleinster, groesster) Ansichtsursprung senkrecht; der groesste ist der des Folgens."""
        e = self.ende_oy()
        return (min(0.0, e), e)

    def ansicht_masse(self) -> tuple:
        """(sichtbare Blattbreite, sichtbare Blatthoehe) in Blattpixeln bzw. -zeilen."""
        z = self._zoom if self._zoom > 0 else 1.0
        return (self.width() / z, max(0, self.height() - SCHIENE) / (z * self._seitenverhaeltnis()))

    def _seitenverhaeltnis(self) -> float:
        """Bildschirmpixel je Blattzeile im Verhaeltnis zu je Blattpixel: das Raster ist nicht quadratisch (SD 1157 200 x 144,
        K6313 480 x 216 je Zoll).  Ohne den Ausgleich staucht die Ansicht die Schrift senkrecht (K6313 auf 45 %)."""
        return self._xdpi / float(self._ydpi) if self._xdpi > 0 and self._ydpi > 0 else 1.0

    # ── Abgleich mit dem Kern ────────────────────────────────────────────────

    def leeren(self) -> None:
        """Lokale Kopie verwerfen (Blatt geleert / neue Maschine)."""
        self._breite = self._hoehe = self._zb = self._stride = 0
        self._daten = bytearray()
        self._version = -1
        self._kopf_y_vorher = 0
        self._schnitte = []
        self._kacheln = {}
        self._oy = 0.0
        self.ansicht_geaendert.emit()
        self.update()

    def aktualisieren(self, emu) -> bool:
        """Blatt und Kopf aus ``emu`` nachziehen; ``True`` bei sichtbarer Aenderung."""
        geaendert = False
        geom = emu.printer_geometry()
        if geom is not None:
            self._xdpi, self._ydpi = geom[0], geom[1]
        punkt = emu.printer_dot() if hasattr(emu, "printer_dot") else None
        if punkt is not None and punkt != self._punkt:
            self._punkt = punkt
            self._kacheln = {}
        kopf = emu.printer_head()
        if self._bahn == 1 and kopf is not None:
            st = emu.printer_beleg_state()
            ueber = bool(st and st["eingelegt"] and st["druck_y"] >= 0)
            if ueber != self._kopf_sichtbar:
                self.set_kopf_sichtbar(ueber)
            kopf = (kopf[0] - st["x_links"], st["druck_y"], kopf[2]) if ueber else self._kopf
        if kopf is not None and kopf != self._kopf:
            self._kopf = kopf
            self.kopf_geaendert.emit(*kopf)
            geaendert = True
        ver = emu.printer_sheet_version(self._bahn)
        if ver != self._version:
            groesse = emu.printer_sheet_size(self._bahn)
            if groesse is not None:
                self._blatt_lesen(emu, groesse, kopf[1] if kopf else 0)
                self._schnitte = emu.printer_sheet_cuts(self._bahn)   # K6316: Schneideinrichtung (sonst leer)
                self._version = ver
                geaendert = True
        if kopf is not None:
            self._kopf_y_vorher = kopf[1]
        if geaendert:
            self._nachfuehren()
            self.ansicht_geaendert.emit()
            self.update()
        return geaendert

    def _blatt_lesen(self, emu, groesse, kopf_y: int) -> None:
        breite, hoehe = groesse
        if breite != self._breite or hoehe < self._hoehe:        # neue Breite / Blatt geleert
            self._breite, self._hoehe = breite, 0
            self._zb = (breite + 7) // 8
            self._stride = (self._zb + 3) & ~3
            self._daten = bytearray()
            self._kacheln = {}
        ab = min(self._hoehe, max(0, min(self._kopf_y_vorher, kopf_y) - ZEILEN_VORLAUF))
        # Kacheln ab der ersten neu gelesenen Zeile verwerfen (ein Anschlag reicht punkt_hoehe Zeilen nach oben, sein runder
        # Punkt etwa eine Nadelteilung)
        erstes = max(0, ab - self._punkt[1] - 2 * self._punkt[2]) // BAND   # Punkt reicht ueber den Stempel hinaus
        for k in [k for k in self._kacheln if k[0] >= erstes]:
            del self._kacheln[k]
        zeilen = emu.printer_sheet_rows(ab, hoehe - ab, self._bahn)
        n = len(zeilen) // self._zb if self._zb else 0
        if hoehe > self._hoehe:
            self._daten.extend(bytes((hoehe - self._hoehe) * self._stride))
            self._hoehe = hoehe
        zb, stride = self._zb, self._stride
        for i in range(n):
            o = (ab + i) * stride
            self._daten[o:o + zb] = zeilen[i * zb:(i + 1) * zb]

    # ── Ansicht ──────────────────────────────────────────────────────────────

    def _zoom_einpassen(self) -> None:
        xa, xe = self.bereich_x()
        if self._einpassen and xe > xa:
            self._zoom = min(ZOOM_MAX, max(ZOOM_MIN, self.width() / float(xe - xa)))

    def _begrenzen(self) -> None:
        sb, sh = self.ansicht_masse()
        xa, xe = self.bereich_x()
        if sb >= xe - xa:                       # alles sichtbar: Papier mittig (ohne Papier links buendig wie bisher)
            self._ox = xa - (sb - (xe - xa)) / 2.0 if self._papier is not None else xa
        else:
            self._ox = min(max(xa, self._ox), xe - sb)
        min_oy, max_oy = self.roll_bereich()
        self._oy = min(max(min_oy, self._oy), max_oy)

    def _nachfuehren(self) -> None:
        """Bei "Blatt folgen" Kopfzeile und -spalte in die Ansicht holen."""
        self._zoom_einpassen()
        if not self._folgen or self._breite <= 0:
            self._begrenzen()
            return
        sb, _ = self.ansicht_masse()
        self._oy = self.ende_oy()
        x = self._kopf[0]
        xa, xe = self.bereich_x()
        if sb < xe - xa and not (self._ox + 0.05 * sb <= x <= self._ox + 0.95 * sb):
            self._ox = x - sb / 2.0
        self._begrenzen()

    def resizeEvent(self, ev):
        super().resizeEvent(ev)
        self._nachfuehren()
        self.ansicht_geaendert.emit()

    def wheelEvent(self, ev):
        delta = ev.angleDelta().y()
        if ev.modifiers() & Qt.ControlModifier:
            self.set_zoom(self._zoom * (1.15 if delta > 0 else 1 / 1.15), von_hand=True)
        else:
            self._oy -= (delta / 120.0) * 60.0 / max(self._zoom * self._seitenverhaeltnis(), 0.01)
            self._begrenzen()
            self._folgen_von_hand(self._oy >= self.ende_oy() - 0.5)     # hoch = aus, bis ans Ende = wieder an
            self.ansicht_geaendert.emit()
            self.update()
        ev.accept()

    # ── Zeichnen ─────────────────────────────────────────────────────────────

    def paintEvent(self, ev):
        p = QPainter(self)
        p.fillRect(self.rect(), TISCH)                                    # Tischplatte
        z = self._zoom
        if self._breite > 0 and z > 0:
            self._blatt_zeichnen(p, z, z * self._seitenverhaeltnis())
        self._schiene_zeichnen(p, z)
        if self._folgen and self._kopf_sichtbar and self._breite > 0 and z > 0:
            self._kopf_zeichnen(p, z, z * self._seitenverhaeltnis())
        p.end()

    def _kachel(self, i: int, j: int, z: float, zy: float, d: float) -> QImage:
        """Deckungsbild (Alpha8: schwarz mit Deckung) der Blattzeilen [i*BAND, (i+1)*BAND), Bildschirmspalten
        [j*KACHEL_BREITE, (j+1)*KACHEL_BREITE) ab Blattpixel 0 - gerastert im Kern, behalten bis zur naechsten Aenderung."""
        schluessel = (z, zy, d)
        alt = self._kacheln.get((i, j))
        if alt is not None and alt[0] == schluessel:
            return alt[1]
        from app.core_binding import k1520 as B
        w, h = KACHEL_BREITE, max(1, int(math.ceil(BAND * zy)))
        stride = (w + 3) & ~3
        deckung = bytearray(stride * h)
        B.drucker_rastern(self._daten, self._stride, self._breite, self._hoehe, self._punkt[0], self._punkt[1],
                          j * KACHEL_BREITE / z, float(i * BAND), z, zy, d, deckung, stride, w, h)
        bild = QImage(deckung, w, h, stride, QImage.Format_Alpha8).copy()   # copy: eigener Speicher statt des bytearray
        if len(self._kacheln) >= KACHELN_MAX:
            for k in list(self._kacheln)[:KACHELN_MAX // 4]:
                del self._kacheln[k]
        self._kacheln[(i, j)] = (schluessel, bild)
        return bild

    def _punkte_zeichnen(self, p: QPainter, z: float, zy: float, y0: int, y1: int) -> None:
        """Je Nadelanschlag EIN runder Punkt (Durchmesser = Nadelteilung * ``ausgabe.NADEL_FAKTOR``), aus den Kacheln."""
        if self._hoehe <= 0:
            return
        d = self._punkt[2] / float(self._ydpi) * ausgabe.NADEL_FAKTOR * self._xdpi * z     # Bildschirmpixel
        xa, xe = self.bereich_x()
        sb, _ = self.ansicht_masse()
        x_von, x_bis = max(xa, self._ox), min(xe, self._ox + sb)                        # Blattpixel
        j0, j1 = int(max(0.0, x_von) * z) // KACHEL_BREITE, int(max(0.0, x_bis) * z) // KACHEL_BREITE
        for i in range(max(0, y0) // BAND, min(self._hoehe, max(0, y1)) // BAND + 1):
            y = (i * BAND - self._oy) * zy
            for j in range(j0, j1 + 1):
                p.drawImage(QPointF(j * KACHEL_BREITE - self._ox * z, y), self._kachel(i, j, z, zy, d))

    def _blatt_zeichnen(self, p: QPainter, z: float, zy: float) -> None:
        """``z`` = Bildschirmpixel je Blattpixel (waagerecht), ``zy`` = je Blattzeile (senkrecht)."""
        sh = self.height() - SCHIENE
        # Blatt (weiss): von Zeile 0 bis zur gelesenen Hoehe, sichtbarer Teil
        links = -self._ox * z
        oben = -self._oy * zy
        if self._papier is not None:   # eingelegtes Papier: seine Breite (samt Lochband), ab der Oberkante bis unter den Kopf
            px0, pb = self._papier
            links, pbreite = (px0 - self._ox) * z, pb * z
            blatt = QRectF(links, max(0.0, oben), pbreite, max(0.0, sh - max(0.0, oben)))
        elif self._bahn == 0:      # Endlospapier: ab der Oberkante (Zeile 0) bis unter den Kopf, darueber die Tischplatte
            blatt = QRectF(links, max(0.0, oben), self._breite * z, max(0.0, sh - max(0.0, oben)))
        else:
            blatt = QRectF(links, oben, self._breite * z, max(self._hoehe, 1) * zy)
        sicht = QRectF(0, 0, self.width(), sh)
        p.save()
        p.setClipRect(sicht)
        p.fillRect(blatt.intersected(sicht), QColor(255, 255, 255))
        if self._papier is not None and self._endlos:
            self._lochband_zeichnen(p, z, zy, blatt)
        if self._papier is not None and self._leselinien:
            self._leselinien_zeichnen(p, zy, blatt, oben, sh)
        p.save()
        p.setClipRect(blatt.intersected(sicht))                           # neben dem Papier keine Punkte
        # Punkte: nur die Baender des sichtbaren Ausschnitts (plus eine Zeile Rand fuer angeschnittene Punkte)
        y0 = int(self._oy) - 4
        y1 = min(self._hoehe, int(self._oy + sh / zy) + 4)
        if y1 > y0:
            self._punkte_zeichnen(p, z, zy, y0, y1)
        p.restore()
        if self._papier is not None:          # die Perforation laeuft ueber das Lochband mit
            xa, xe = self.bereich_x()
            links, breite_px = (xa - self._ox) * z, xe - xa
        else:
            breite_px = self._breite
        # Perforation an den Formulargrenzen
        if self._formular_zeilen > 0:
            p.setPen(QPen(PERFORATION, 1, Qt.DashLine))
            k = max(self._formular_zeilen, (int(self._oy) // self._formular_zeilen + 1) * self._formular_zeilen)   # Oberkante ist kein Falz
            while (k - self._oy) * zy < sh:
                if k <= self._hoehe:
                    y = oben + k * zy
                    p.drawLine(QPointF(max(0.0, links), y), QPointF(min(self.width(), links + breite_px * z), y))
                k += self._formular_zeilen
        # Schnittkanten (K6316): durchgezogen rot, das Papier ist dort getrennt
        if self._schnitte:
            p.setPen(QPen(QColor(200, 40, 40), 1, Qt.SolidLine))
            for k in self._schnitte:
                y = oben + k * zy
                if 0 <= y <= self.height():
                    p.drawLine(QPointF(max(0.0, links), y), QPointF(min(self.width(), links + breite_px * z), y))
        p.restore()

    def _lochband_zeichnen(self, p: QPainter, z: float, zy: float, papier: QRectF) -> None:
        """Fuehrungslochband links und rechts neben ``papier`` (Bildschirmrechteck): weiss, Loecher (die Tischplatte scheint
        durch) im Abstand ``LOCH_ABSTAND_ZOLL`` ab der Oberkante, Perforation als duenne gestrichelte Linie."""
        rand = LOCHBAND_ZOLL * self._xdpi * z
        streifen = (QRectF(papier.left() - rand, papier.top(), rand, papier.height()),
                    QRectF(papier.right(), papier.top(), rand, papier.height()))
        for s in streifen:
            p.fillRect(s, QColor(255, 255, 255))
        r = LOCH_ZOLL / 2.0 * self._xdpi * z
        ry = LOCH_ZOLL / 2.0 * self._ydpi * zy
        abstand = LOCH_ABSTAND_ZOLL * self._ydpi                           # Blattzeilen
        oben = -self._oy * zy                                              # Bildschirm-y der Zeile 0
        k0 = max(0, int((self._oy - abstand) // abstand))
        p.save()
        p.setRenderHint(QPainter.Antialiasing, True)
        p.setPen(QPen(QColor(120, 120, 120), 0.8))
        p.setBrush(QBrush(TISCH))
        k = k0
        while True:
            y = oben + (k + 0.5) * abstand * zy
            if y - ry > papier.bottom():
                break
            if y + ry >= papier.top():
                for s in streifen:
                    p.drawEllipse(QPointF(s.center().x(), y), r, ry)
            k += 1
        p.setPen(QPen(PERFORATION, 1, Qt.DashLine))
        for x in (papier.left(), papier.right()):
            p.drawLine(QPointF(x, papier.top()), QPointF(x, papier.bottom()))
        p.restore()

    def _leselinien_zeichnen(self, p: QPainter, zy: float, papier: QRectF, oben: float, sh: float) -> None:
        """Gruene Streifen (``ausgabe.LESELINIE_ZOLL``) auf dem Papier, je Seite ab ihrer Oberkante (wie im PDF)."""
        s = ausgabe.LESELINIE_ZOLL * self._ydpi                           # Blattzeilen je Streifen
        f = self._formular_zeilen if self._formular_zeilen > 0 else 1 << 30
        y_oben, y_unten = max(0.0, self._oy), self._oy + sh / zy
        seite = int(y_oben // f)
        while seite * f < y_unten:
            k = 1
            while k * s < f:
                a = seite * f + k * s
                if a > y_unten:
                    break
                e = min(a + s, (seite + 1) * f)
                if e >= y_oben:
                    r = QRectF(papier.left(), oben + a * zy, papier.width(), (e - a) * zy).intersected(papier)
                    if not r.isEmpty():
                        p.fillRect(r, ausgabe.LESELINIE_FARBE)
                k += 2
            seite += 1

    def _kopf_zeichnen(self, p: QPainter, z: float, zy: float) -> None:
        """Der Druckkopf bei "Blatt folgen": undurchsichtiges Gehaeuse, ``KOPF_ZEICHEN`` Zeichen breit, von knapp ueber
        der obersten Nadel bis auf die Schiene; in der Mitte die Nadelreihe (rot, solange der Kopf druckt).  Er verdeckt
        die entstehende Zeile wie am Geraet; die Zeilen darueber bleiben frei."""
        kx, ky, lauf = self._kopf
        halb = KOPF_ZEICHEN / 2.0 * self._xdpi / 10.0                   # Blattpixel
        x0 = (kx - halb - self._ox) * z
        breite = max(2 * halb * z, 14.0)
        y0 = (ky - KOPF_UEBER_ZOLL * self._ydpi - self._oy) * zy
        y1 = self.height() - 2
        if y1 - y0 < 8:
            y0 = y1 - 8
        p.save()
        p.setRenderHint(QPainter.Antialiasing, True)
        p.setPen(QPen(QColor(20, 20, 22), 1))
        p.setBrush(QBrush(QColor(78, 80, 86)))
        p.drawRoundedRect(QRectF(x0, y0, breite, y1 - y0), 3, 3)
        # Nadelreihe: ein Schlitz ueber dem Nadelband an der x-Position des Wagens
        sx = (kx - self._ox) * z
        sw = max(3.0, self._xdpi / 10.0 / 3.0 * z)
        sy0 = (ky - self._oy) * zy
        sy1 = sy0 + max(self._nadelband() * zy, 4.0)
        p.setPen(Qt.NoPen)
        p.setBrush(QBrush(QColor(230, 70, 45) if lauf else QColor(150, 60, 50)))
        p.drawRect(QRectF(sx - sw / 2, sy0, sw, sy1 - sy0))
        p.restore()

    def _schiene_zeichnen(self, p: QPainter, z: float) -> None:
        """Schiene am unteren Rand mit Dreieck an der x-Position des Kopfes."""
        y0 = self.height() - SCHIENE
        p.fillRect(QRectF(0, y0, self.width(), SCHIENE), QColor(34, 36, 40))
        if not self._kopf_sichtbar or self._breite <= 0:
            return
        x = (self._kopf[0] - self._ox) * z
        if -8 <= x <= self.width() + 8:
            p.setPen(Qt.NoPen)
            p.setBrush(QBrush(QColor(255, 120, 90) if self._kopf[2] else QColor(200, 200, 200)))
            p.drawPolygon(QPolygonF([QPointF(x, y0 + 1), QPointF(x - 6, y0 + SCHIENE - 2),
                                     QPointF(x + 6, y0 + SCHIENE - 2)]))
