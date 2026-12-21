#!/usr/bin/env python3
"""druckprobe - eine bekannte Datei auf einen emulierten Drucker schicken, wie es ein Rechner tut.

Der Rechner wird nachgebildet, nicht der Drucker: ein Sender mit der Zeichenrate einer seriellen
Leitung (Vorgabe 9600 Bd, 10 Bit je Zeichen), der die Flusssteuerung des Druckers beachtet:

* ``--fluss xon``: nach DC3 anhalten, nach DC1 weiter (DC4 = Fehler des Druckers).
* ``--fluss dtr``: nur senden, solange das DTR des Druckers aktiv ist.  Ueber RFC 2217 kommt es als
  DSR beim Rechner an (Nullmodem, Entwurf 19 §6.4).  Telnet uebertraegt keine Leitungen - DTR
  geht deshalb nur mit ``--transport rfc2217``.

Zwei Betriebsarten:

* **intern** (``--geraet k6313 --interface v24`` ...): der Drucker laeuft in DIESEM Prozess (``libk1520core``), sein
  Server lauscht auf einem freien Port, der Sender verbindet sich wie ein Rechner-Emulator.  Die
  Zeit ist Maschinenzeit; die Leitung ist "duenn" (hoechstens ein Zeichen unterwegs, gemessen am
  Empfangszaehler des Druckers) - wie ein Kabel, kein Puffer, den es am Geraet nicht gibt
  (Merkposten drucker.md Nr. 18).  Am Ende wird gegen die Datei geprueft: alles angenommen,
  jede Textzeile gedruckt, kein DC4, Drucker wieder bereit.  Rueckgabe 0 = bestanden.
* **extern** (``--ziel HOST:PORT``): gegen einen laufenden ``k1520printer``.  Gesendet wird in
  Wirtszeit mit der Zeichenrate; geprueft wird nur, was die Leitung zeigt.  Das Blatt sieht man im
  Programm an.

Beispiele::

    tools/drucker/druckprobe.py --geraet k6313 --interface v24 --fluss dtr --transport rfc2217
    tools/drucker/druckprobe.py --geraet k6313 --interface v24 --fluss xon --transport telnet --png /tmp/blatt.png
    tools/drucker/druckprobe.py --geraet k6316 --interface v24 --fluss xon
    tools/drucker/druckprobe.py --ziel 127.0.0.1:5000 --fluss xon --transport telnet

Die Pruefdatei ``tests/fixtures/drucker/druckprobe.txt`` hat 40 nummerierte Zeilen zu hoechstens
76 Zeichen (3000 B, mehr als jeder Druckerpuffer); Zeilen ueber 80 Zeichen meldet der K6316 als
Fehler (DC4, Gastverhalten), der K6313 bricht sie um.
"""

from __future__ import annotations

import argparse
import os
import socket
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import List, Optional

WURZEL = Path(__file__).resolve().parents[2]
if str(WURZEL) not in sys.path:
    sys.path.insert(0, str(WURZEL))

PRUEFDATEI = WURZEL / "tests" / "fixtures" / "drucker" / "druckprobe.txt"
DC1, DC3, DC4 = 0x11, 0x13, 0x14

#: DIL-Schalter je Typ und Protokoll (Bitmaske im Raster des Kerns, zur Vorgabe des Typs hinzu bzw. weg).
#: K6313: 17-1 ON = XON/XOFF (Bit (17-5)*2 = 24), sonst DTR.  K6316 V.24: S17 = XON/XOFF (Bit 6) und S18 = Vollduplex (Bit 7):
#: ohne S18 wartet das V.24-ROM vor jedem DC1/DC3 nach gesetztem RTS auf eine CTS-Aenderung (Halbduplex, 1984H-1999H) - ein
#: Rechner am Nullmodem antwortet darauf nicht, der Drucker bliebe stehen.
XON_BIT = {("k6313", "v24"): 1 << 24, ("k6313", "ifss"): 1 << 24, ("k6314", "v24"): 1 << 24, ("k6314", "ifss"): 1 << 24,
           ("k6316", "v24"): (1 << 6) | (1 << 7), ("k6316", "ifss"): 0, ("k6311", "v24"): 1 << 11}
#: Bits, die das DTR-Protokoll zusaetzlich SETZT (und XON/XOFF loescht): K6311 S2.7 EIN = DTR, AUS = S2.8 entscheidet (Manual Abschn. 7.3).
DTR_BIT = {("k6311", "v24"): 1 << 10}


@dataclass
class Ergebnis:
    gesendet: int = 0
    angenommen: Optional[int] = None      # intern: Empfangszaehler des Druckers
    dc1: int = 0
    dc3: int = 0
    dc4: int = 0
    dtr_gefallen: int = 0
    antwort: bytes = b""                  # vom Drucker empfangen ausser DC1/DC3/DC4 (z. B. ESC [ 4 n)
    zeilen_soll: int = 0
    zeilen_gedruckt: Optional[int] = None
    bereit_am_ende: bool = False
    sekunden: float = 0.0                 # Maschinenzeit (intern) bzw. Wirtszeit (extern)
    fehler: List[str] = field(default_factory=list)

    @property
    def bestanden(self) -> bool:
        return not self.fehler


# ── Leitung: Telnet (Rohsocket) oder RFC 2217 (pyserial) ─────────────────────────────────────────────

class Leitung:
    """Sender/Empfaenger der Rechnerseite.  ``lies()`` liefert Datenbytes, ``dsr()`` das DTR des Druckers."""

    def __init__(self, host: str, port: int, transport: str, baud: int):
        self.transport = transport
        if transport == "rfc2217":
            try:
                import serial  # noqa: F401
                import serial.rfc2217  # noqa: F401
            except ImportError:
                raise SystemExit("RFC 2217 braucht pyserial (requirements-dev.txt): pip install pyserial")
            import serial as _s
            self.ser = _s.serial_for_url(f"rfc2217://{host}:{port}", baudrate=baud, timeout=0)
            self.sock = None
        else:
            self.ser = None
            self.sock = socket.create_connection((host, port), timeout=5)
            self.sock.setblocking(False)
            self._iac = 0                  # Telnet-Befehle der Gegenstelle ueberlesen

    def schreib(self, b: bytes) -> None:
        if self.ser is not None:
            self.ser.write(b)
        else:
            self.sock.sendall(b.replace(b"\xff", b"\xff\xff"))

    def lies(self) -> bytes:
        if self.ser is not None:
            n = self.ser.in_waiting
            return self.ser.read(n) if n else b""
        try:
            roh = self.sock.recv(4096)
        except (BlockingIOError, InterruptedError):
            return b""
        aus = bytearray()
        for ch in roh:                     # IAC-Folgen (Aushandlung) verwerfen, IAC IAC = FFH
            if self._iac == 0:
                if ch == 0xFF:
                    self._iac = 1
                else:
                    aus.append(ch)
            elif self._iac == 1:
                if ch == 0xFF:
                    aus.append(0xFF); self._iac = 0
                elif ch in (0xFB, 0xFC, 0xFD, 0xFE):
                    self._iac = 2
                elif ch == 0xFA:
                    self._iac = 3
                else:
                    self._iac = 0
            elif self._iac == 2:
                self._iac = 0
            elif self._iac == 3 and ch == 0xF0:   # SB ... SE (vereinfacht: bis SE)
                self._iac = 0
        return bytes(aus)

    def dsr(self) -> bool:
        return bool(self.ser.dsr) if self.ser is not None else True

    def schliessen(self) -> None:
        try:
            (self.ser or self.sock).close()
        except Exception:                   # noqa: BLE001
            pass


# ── Gemeinsamer Sender ───────────────────────────────────────────────────────────────────────────────

class Sender:
    """Zeichen fuer Zeichen mit Flusssteuerung; die Uhr (Maschinen- oder Wirtszeit) gibt der Aufrufer."""

    def __init__(self, daten: bytes, fluss: str, leitung: Leitung, erg: Ergebnis, protokoll, nach_sperre: int = 0,
                 dsr_bei_dc4: bool = False):
        self.daten, self.fluss, self.leitung, self.erg = daten, fluss, leitung, erg
        #: Wie SCPX am A5120: nach DC4 sofort ``ESC [ 5 n`` (Geraetestatus) senden, ohne auf DC1 zu warten, und dann auf DC1 warten
        #: (K6311-IFSS: die Antwort ``ESC [ 4 n`` quittiert den Fehler, Merkposten drucker.md Nr. 43).
        self.dsr_bei_dc4 = dsr_bei_dc4
        self.einschub = b""
        #: Zeichen, die der Rechner nach DC3 bzw. nach DTR aus noch sendet (traege Gegenstelle, gestauter Rueckweg);
        #: 0 = ein echter Rechner mit duenner Leitung.  Misst die Reserve des Druckerpuffers (Merkposten Nr. 40).
        self.nach_sperre = nach_sperre
        self.rest = 0
        self.pos = 0
        self.xoff = fluss == "xon"         # XON/XOFF: erst nach dem ersten DC1 (der Drucker meldet sich bereit)
        self.dtr_vorher = None
        self.protokoll = protokoll

    def empfangen(self) -> None:
        for ch in self.leitung.lies():
            if ch == DC1:
                self.erg.dc1 += 1; self.xoff = False; self.rest = 0
            elif ch == DC3:
                self.erg.dc3 += 1; self.xoff = True; self.rest = self.nach_sperre
            elif ch == DC4:
                self.erg.dc4 += 1; self.xoff = True
                self.protokoll(f"DC4 vom Drucker nach {self.pos} Zeichen (Fehlerzustand)")
                if self.dsr_bei_dc4:
                    self.einschub += b"\x1b[5n"
            elif ch >= 0x20 or ch == 0x1B:
                self.erg.antwort += bytes([ch])
        if self.fluss == "dtr":
            d = self.leitung.dsr()
            if self.dtr_vorher and not d:
                self.erg.dtr_gefallen += 1
                self.rest = self.nach_sperre
            if d:
                self.rest = 0
            self.dtr_vorher = d

    def darf(self) -> bool:
        if self.einschub:
            return True
        if self.pos >= len(self.daten):
            return False
        return self.bereit() or self.rest > 0

    def sende_eins(self) -> None:
        if self.einschub:                  # Statusabfrage nach DC4: geht an der Flusssteuerung vorbei
            self.leitung.schreib(self.einschub[:1])
            self.einschub = self.einschub[1:]
            return
        if not self.bereit():
            self.rest -= 1                 # Nachlauf nach der Sperre
        self.leitung.schreib(self.daten[self.pos:self.pos + 1])
        self.pos += 1
        self.erg.gesendet = self.pos

    def bereit(self) -> bool:
        return self.leitung.dsr() if self.fluss == "dtr" else not self.xoff


# ── intern: Drucker im eigenen Prozess, Maschinenzeit ────────────────────────────────────────────────

def textzeilen(daten: bytes) -> int:
    return sum(1 for z in daten.replace(b"\r", b"").split(b"\n") if z.strip())


def baender(emu) -> List[tuple]:
    """Gedruckte Textzeilen = Baender mit Punkten, getrennt durch mehr als 6 leere Rasterzeilen.

    Je Band (linkes, rechtes Pixel mit Punkt): alle Zeilen der Pruefdatei sind gleich lang, ein fehlendes oder
    verschlucktes Zeichen macht ein Band um eine Zeichenbreite schmaler."""
    b, h = emu.printer_sheet_size() or (0, 0)
    if not h:
        return []
    zb = (b + 7) // 8
    d = emu.printer_sheet_rows(0, h)
    aus, leer, drin = [], 99, False
    for y in range(h):
        zeile = d[y * zb:(y + 1) * zb]
        voll = any(zeile)
        if voll and not drin and leer > 6:
            aus.append([b, -1])
        if voll:
            li = next(i for i, x in enumerate(zeile) if x)
            re = max(i for i, x in enumerate(zeile) if x)
            band = aus[-1]
            band[0] = min(band[0], li * 8 + 8 - (zeile[li]).bit_length())
            band[1] = max(band[1], re * 8 + 7 - ((zeile[re] & -zeile[re]).bit_length() - 1))
        drin = voll
        leer = 0 if voll else leer + 1
    return [tuple(x) for x in aus]


def breitenpruefung(baender_, zeilen: List[bytes], xdpi: int) -> List[str]:
    """Baender, deren Breite nicht zur Zeichenzahl ihrer Zeile passt (Toleranz eine halbe Zeichenbreite bei 10 cpi)."""
    if len(baender_) != len(zeilen) or not zeilen:
        return []
    # Breite je Zeichen aus der laengsten Zeile schaetzen (alle Zeilen der Pruefdatei sind gleich lang)
    laengen = [len(z) for z in zeilen]
    bezug = max(range(len(zeilen)), key=lambda i: laengen[i])
    je_zeichen = (baender_[bezug][1] - baender_[bezug][0]) / max(1, laengen[bezug] - 1)
    fehler = []
    for i, ((li, re), z) in enumerate(zip(baender_, zeilen)):
        soll = je_zeichen * (len(z) - 1)
        if abs((re - li) - soll) > je_zeichen / 2:
            fehler.append(f"Zeile {i + 1} ist {((re - li) - soll) / je_zeichen:+.1f} Zeichen breiter als erwartet "
                          f"(Zeichen verloren oder doppelt)")
    return fehler


def intern(a, daten: bytes, protokoll) -> Ergebnis:
    from app.core_binding import k1520 as K
    from app.printertool import typen

    erg = Ergebnis(zeilen_soll=textzeilen(daten))
    g = typen.geraet(a.geraet)
    if g.schluessel != a.geraet:
        raise SystemExit(f"unbekanntes Grundgeraet {a.geraet!r} (bekannt: {', '.join(x.schluessel for x in typen.GERAETE)})")
    schnittstelle = a.interface
    b = g.beschreibung(schnittstelle)
    if a.fluss == "dtr" and schnittstelle != "v24":
        raise SystemExit("DTR gibt es nur am V.24 (IFSS hat keine Steuerleitungen) - --fluss xon nehmen")
    if a.fluss == "dtr" and a.transport != "rfc2217":
        raise SystemExit("DTR braucht --transport rfc2217 (Telnet uebertraegt keine Leitungen)")
    dil = b.dil_vorgabe
    xbit, dbit = XON_BIT.get((a.geraet, schnittstelle), 0), DTR_BIT.get((a.geraet, schnittstelle), 0)
    dil = ((dil | xbit) & ~dbit) if a.fluss == "xon" else ((dil & ~xbit) | dbit)
    if a.dil:
        dil |= int(a.dil, 0)
    emu = K.K1520Emulator(machine="printer", geraet=a.geraet, interface=schnittstelle,
                          drucker=typen.konfig_text(b, a.rom or "", "endlos", dil))
    name = "V.24" if schnittstelle == "v24" else "IFSS"
    idx = next(i for i in range(emu.serial_count()) if emu.serial_info(i).name == name)
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    emu.serial_configure(idx, betriebsart=K.SER_RFC2217 if a.transport == "rfc2217" else K.SER_TELNET,
                         rolle=K.SER_SERVER, host="127.0.0.1", port=port, loop=False)
    if not emu.serial_start(idx):
        raise SystemExit("Server des Druckers startet nicht")
    takt = b.nenntakt_hz
    protokoll(f"intern: {b.titel}, {name}, {a.transport}, Fluss {a.fluss}, DIL {dil:#x}, Port {port}")

    # Verbinden, solange der Drucker hochlaeuft: so wie ein Rechner, der schon am Kabel haengt.
    leitung = Leitung("127.0.0.1", port, a.transport, a.baud)
    sender = Sender(daten, a.fluss, leitung, erg, protokoll, a.nach_dc3, a.dsr_bei_dc4)
    zt = takt * 10 // a.baud                       # Takte je Zeichen auf der Leitung
    schritt = max(500, zt // 4)
    naechst, frist = 0, int(a.frist * takt)
    blatt_stand, blatt_seit = -1, 0
    try:
        while emu.gelaufene_takte() < frist:
            emu.run(schritt)
            jetzt = emu.gelaufene_takte()
            sender.empfangen()
            st = emu.serial_status(idx)
            if jetzt >= naechst and sender.darf() and (sender.einschub or sender.pos - st.bytes_empfangen <= 1):
                sender.sende_eins()
                naechst = jetzt + zt
            v = emu.printer_sheet_version()
            if v != blatt_stand:
                blatt_stand, blatt_seit = v, jetzt
            # fertig: alles angenommen, Drucker wieder bereit und seit `nachlauf` Sekunden kein neuer Punkt (der Puffer
            # des Druckers ist leergedruckt - der SD 1157 haelt bis ~1 KiB, das sind Sekunden nach dem letzten Zeichen)
            if (sender.pos >= len(daten) and st.bytes_empfangen >= len(daten) and sender.bereit()
                    and jetzt - blatt_seit > a.nachlauf * takt):
                break
            if a.wirtszeit:
                time.sleep(0)                  # dem Netzfaden Luft lassen
        sender.empfangen()
        st = emu.serial_status(idx)
        erg.angenommen = st.bytes_empfangen
        bd = baender(emu)
        erg.zeilen_gedruckt = len(bd)
        zeilen = [z for z in daten.replace(b"\r", b"").split(b"\n") if z.strip()]
        erg.fehler.extend(breitenpruefung(bd, zeilen, emu.printer_geometry()[0]))
        erg.bereit_am_ende = sender.bereit()
        erg.sekunden = emu.gelaufene_takte() / takt
        if a.png:
            blatt_png(emu, a.png)
            protokoll(f"Blatt: {a.png}")
    finally:
        leitung.schliessen()
        emu.serial_stop(idx)

    if erg.gesendet < len(daten):
        erg.fehler.append(f"nur {erg.gesendet} von {len(daten)} Zeichen gesendet (Drucker blieb belegt)")
    if erg.angenommen is not None and erg.angenommen < erg.gesendet:
        erg.fehler.append(f"Drucker nahm nur {erg.angenommen} von {erg.gesendet} Zeichen an")
    if erg.dc4 and not (a.dsr_bei_dc4 and erg.gesendet == len(daten) and erg.bereit_am_ende):
        erg.fehler.append(f"Drucker meldete {erg.dc4}x DC4 (Fehler)")
    if erg.zeilen_gedruckt is not None and erg.zeilen_gedruckt != erg.zeilen_soll:
        erg.fehler.append(f"{erg.zeilen_gedruckt} Zeilen gedruckt, erwartet {erg.zeilen_soll}")
    if not erg.bereit_am_ende:
        erg.fehler.append("Drucker am Ende nicht bereit (kein DC1 bzw. DTR aus)")
    if a.fluss == "xon" and erg.dc3 == 0 and len(daten) > 1100:
        erg.fehler.append("kein DC3, obwohl die Datei groesser als der Puffer ist")
    if a.fluss == "dtr" and erg.dtr_gefallen == 0 and len(daten) > 1100:
        erg.fehler.append("DTR fiel nie, obwohl die Datei groesser als der Puffer ist")
    return erg


def blatt_png(emu, pfad: str) -> None:
    os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    from PySide6.QtGui import QImage
    b, h = emu.printer_sheet_size()
    zb = (b + 7) // 8
    img = QImage(bytes(emu.printer_sheet_rows(0, h)), b, h, zb, QImage.Format_Mono)
    img.setColorTable([0xFFFFFFFF, 0xFF000000])
    xdpi, ydpi, _ = emu.printer_geometry()
    img.scaled(b, int(h * xdpi / ydpi)).save(pfad)


# ── extern: laufender k1520printer, Wirtszeit ────────────────────────────────────────────────────────

def extern(a, daten: bytes, protokoll) -> Ergebnis:
    host, _, port = a.ziel.rpartition(":")
    erg = Ergebnis(zeilen_soll=textzeilen(daten))
    if a.fluss == "dtr" and a.transport != "rfc2217":
        raise SystemExit("DTR braucht --transport rfc2217 (Telnet uebertraegt keine Leitungen)")
    leitung = Leitung(host or "127.0.0.1", int(port), a.transport, a.baud)
    sender = Sender(daten, a.fluss, leitung, erg, protokoll, a.nach_dc3)
    if a.fluss == "xon" and a.sofort:
        sender.xoff = False                    # Drucker laeuft schon und hat sein erstes DC1 laengst gesendet
    zt = 10.0 / a.baud
    t0 = naechst = time.monotonic()
    ende_seit = None
    protokoll(f"extern: {a.ziel}, {a.transport}, Fluss {a.fluss}, {len(daten)} Zeichen")
    try:
        while time.monotonic() - t0 < a.frist:
            sender.empfangen()
            jetzt = time.monotonic()
            if jetzt >= naechst and sender.darf():
                sender.sende_eins()
                naechst = max(naechst + zt, jetzt - zt)
            if sender.pos >= len(daten):
                ende_seit = ende_seit or jetzt
                if sender.bereit() and jetzt - ende_seit > a.nachlauf:
                    break
            time.sleep(min(zt, 0.002))
        erg.bereit_am_ende = sender.bereit()
        erg.sekunden = time.monotonic() - t0
    finally:
        leitung.schliessen()
    if erg.gesendet < len(daten):
        erg.fehler.append(f"nur {erg.gesendet} von {len(daten)} Zeichen gesendet (Drucker blieb belegt)")
    if erg.dc4:
        erg.fehler.append(f"Drucker meldete {erg.dc4}x DC4 (Fehler)")
    if not erg.bereit_am_ende:
        erg.fehler.append("Drucker am Ende nicht bereit (kein DC1 bzw. DTR aus)")
    return erg


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    p.add_argument("datei", nargs="?", default=str(PRUEFDATEI), help="zu druckende Datei (Vorgabe: Pruefdatei)")
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument("--geraet", choices=("sd1157", "k6316", "k6313", "k6314", "k6311"),
                   help="intern: Grundgeraet (dazu --interface)")
    g.add_argument("--ziel", help="extern: HOST:PORT eines laufenden k1520printer")
    p.add_argument("--fluss", choices=("xon", "dtr"), default="xon", help="Flusssteuerung des Rechners (Vorgabe xon)")
    p.add_argument("--transport", choices=("rfc2217", "telnet"), default="rfc2217", help="Vorgabe rfc2217")
    p.add_argument("--interface", choices=("ifss", "v24"), default="v24",
                   help="intern: Interface-Kassette (SD 1157: Schalterblock, K6316: Schnittstellenmodul); Vorgabe v24")
    p.add_argument("--baud", type=int, default=9600)
    p.add_argument("--nach-dc3", type=int, default=0, dest="nach_dc3", metavar="N",
                   help="nach jedem DC3 (bzw. DTR aus) noch N Zeichen weitersenden (Reserve des Druckerpuffers messen; "
                        "ein echter Rechner stoppt nach 1-2 Zeichen)")
    p.add_argument("--dsr-bei-dc4", action="store_true", dest="dsr_bei_dc4",
                   help="nach DC4 wie SCPX am A5120 mit ESC [ 5 n den Status abfragen und auf DC1 warten (K6311-IFSS)")
    p.add_argument("--dil", help="intern: zusaetzliche DIL-Bits (Kernraster, z. B. 0x4400000 = K6313 8N1)")
    p.add_argument("--rom", help="intern: EPROM-Satz (Katalogschluessel)")
    p.add_argument("--frist", type=float, default=300.0, help="Hoechstdauer in Sekunden (Maschinen- bzw. Wirtszeit)")
    p.add_argument("--nachlauf", type=float, default=5.0, help="Sekunden nach dem letzten Zeichen (Druck beenden)")
    p.add_argument("--sofort", action="store_true", help="extern + xon: nicht auf das erste DC1 warten")
    p.add_argument("--wirtszeit", action="store_true", help=argparse.SUPPRESS)
    p.add_argument("--png", help="intern: Blatt als Bild speichern")
    p.add_argument("-q", "--leise", action="store_true")
    a = p.parse_args(argv)

    daten = Path(a.datei).read_bytes().rstrip(b"\x1a")
    protokoll = (lambda _t: None) if a.leise else (lambda t: print(t, flush=True))
    erg = intern(a, daten, protokoll) if a.geraet else extern(a, daten, protokoll)
    zeit = "Maschinenzeit" if a.geraet else "Wirtszeit"
    print(f"gesendet {erg.gesendet}/{len(daten)}"
          + (f", angenommen {erg.angenommen}" if erg.angenommen is not None else "")
          + f", DC1 {erg.dc1}, DC3 {erg.dc3}, DC4 {erg.dc4}" + (f", Antwort {erg.antwort!r}" if erg.antwort else "")
          + (f", DTR gefallen {erg.dtr_gefallen}x" if a.fluss == "dtr" else "")
          + (f", Zeilen {erg.zeilen_gedruckt}/{erg.zeilen_soll}" if erg.zeilen_gedruckt is not None else "")
          + f", {erg.sekunden:.1f} s {zeit}")
    if erg.bestanden:
        print("BESTANDEN")
        return 0
    for f in erg.fehler:
        print(f"FEHLER: {f}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
