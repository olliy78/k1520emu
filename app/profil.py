"""Programmprofile: A5120 Emulator und K8915 Emulator — ein Programm, zwei Gesichter.

Die Oberfläche (`app/ui/main_window.py`) ist für beide Rechner dieselbe; was sie
unterscheidet, steht **hier** und nirgends sonst (doc/design/18_k8915emu_oberflaeche.md
§2): Maschinentyp des Kerns, Fenstertitel, Name der Konfigurationsdatei und ihrer
Auslieferungsvorgabe, Laufwerksbestückung, Nenntakt, Bildschirmtastatur, Lampen der
Frontplatte und die zusätzlichen Aktionen.  Wer eine Eigenheit einer Maschine
braucht, fragt das Profil — kein ``if machine == …`` quer durch die Oberfläche.

Gewählt wird das Profil beim Start (``app/main.py --machine k8915``, fest
übergeben vom Starter ``run_k8915emu.sh`` bzw. ``bin/k8915emu``); ohne Angabe ist
es der A5120 — so verhalten sich ältere Starter und Tests unverändert.

Das Modul importiert kein Qt: `app/paths.py` und `app/config_io.py` brauchen es
schon, bevor PySide6 geladen ist (``--paths``, ``--help``).
"""

from __future__ import annotations

import dataclasses
from dataclasses import dataclass, field
from typing import Optional, Tuple

from app import modell as _modell
from app import p8000_ram as _p8000_ram
from app import rtc as _rtc


@dataclass(frozen=True)
class Programmprofil:
    """Alles, worin sich die beiden Emulatoren unterscheiden."""

    #: Maschinenname der Bindung (``K1520Emulator(machine=…)``).
    maschine: str
    #: Programmname — Starter, ``.desktop``, Meldungen auf der Konsole.
    programm: str
    #: Fenstertitel, Startmenue-Eintrag, ``.desktop``-Name, Kopf der Startskripte.
    titel: str
    #: Rechner, wie er im Text genannt wird („Der A5120 laeuft mit …").
    rechner: str
    #: Einzeiler fuer „Ueber“ und ``--help``.
    beschreibung: str
    #: Konfiguration des Anwenders in :func:`app.paths.config_dir`.
    konfig_datei: str
    #: Auslieferungsvorgabe (``data/`` bzw. ``share/k1520emu/``).
    vorgabe_datei: str
    #: Nenntakt in Hertz und so, wie ihn der Anwender liest.
    nenntakt_hz: int
    nenntakt_text: str
    #: Bildschirmtastatur: ``"k7637"`` oder ``"k7672"``.
    tastatur: str
    #: Frontplatte mit Lampen in der Statuszeile (K8915: Run … Power).
    frontplatte: bool = False
    #: Kasten „EPROMmer“ mit virtuellem Sockel (PRG 710, doc/design/20_prg710.md AP-P7c).
    eprommer: bool = False
    #: Modellwahl unter *Einstellungen ▸ Allgemein*: A5120 / A5120.16 (Erweiterungs-
    #: modul, `app/modell.py`), K8915 V3 / V2, PRG 710 / PRG 710-1, PC 1715 / 1715W.
    modellwahl: bool = False
    #: Die waehlbaren Modelle: ``(Schluessel, Kern-Maschine, Kern-``em``, Anzeigename,
    #: Tastatur)``.  Leer = ein Modell, die Maschine des Profils.  Der Schluessel steht
    #: in der Konfiguration (``general.model``); ein unbekannter wird zum ersten.
    modelle: Tuple[Tuple[str, str, Optional[str], str, str], ...] = ()
    #: Hinweistext am Auswahlfeld des Modells.
    modell_tipp: str = ""
    #: Abweichender Nenntakt einzelner Modelle: ``(Schluessel, Hertz, Text)``.  Alle
    #: anderen Modelle laufen mit :attr:`nenntakt_hz` (PC 1715W: 3,9936 MHz).
    modell_takte: Tuple[Tuple[str, int, str], ...] = ()
    #: Modelle, die das Profil kennt, der Kern aber noch nicht faehrt:
    #: ``(Schluessel, Anzeigename, Begruendung)``.  Sie stehen ausgegraut im
    #: Auswahlfeld (mit der Begruendung als Hinweis), sind nicht waehlbar und gelten
    #: in einer Konfiguration als unbekannt.  Wer das Modell im Kern freischaltet,
    #: verschiebt die Zeile nach :attr:`modelle`.
    gesperrte_modelle: Tuple[Tuple[str, str, str], ...] = ()
    #: Waehlbare Hardwarevarianten unter *Einstellungen ▸ Allgemein* (Kaltstart noetig, wie die
    #: Modellwahl): ``(Schluessel, Beschriftung, Hinweis, ((Wert, Anzeige), …), Modelle)``.
    #: Der erste Wert ist die Vorgabe (fehlender Schluessel in der Konfiguration = Vorgabe).
    #: ``Modelle`` = die Modellschluessel, an denen die Wahl wirkt; sonst ist das Feld
    #: ausgegraut (PC 1715W: der Zeichensatz kommt von Diskette).  ``()`` = alle.
    hardware: Tuple[Tuple[str, str, str, Tuple[Tuple[str, str], ...], Tuple[str, ...]], ...] = ()
    #: Modelle als VORGABEN (A5120/A5130/K8924, Entwurf 33 §3a): ``(Schluessel, ((Option, Wert), …))``
    #: mit den Optionen ``ram``, ``bildschirm``, ``tastatur``, ``laderom``, ``erweiterungsmodul``,
    #: ``kassette`` und ``laufwerke`` (Tupel der Steckplaetze).  Die Modellwahl UEBERNIMMT diese
    #: Werte; danach ist jede Option einzeln aenderbar.  Leer = Modelle sind Maschinen (alle anderen
    #: Programme).  Optionen mit Auswahlfeld stehen zusaetzlich in :attr:`hardware`.
    modell_vorgaben: Tuple[Tuple[str, Tuple[Tuple[str, object], ...]], ...] = ()
    #: Bauarten als VORGABEN (P8000 / P8000 Compact, Ticket #15): ``(Schluessel, Anzeigename,
    #: Fenstertitel, ((Option, Wert), …))``.  Wie :attr:`modell_vorgaben` beim A5120: die Wahl
    #: UEBERNIMMT die Werte, danach ist jede Option einzeln aenderbar.  Optionen: die Hardwarefelder
    #: (``mon8``, ``mon16``, ``dram``, ``rtc``, ``rtc_versatz``), ``laufwerke`` (K5122-Steckplaetze)
    #: und ``winchester`` (Anzahl der Plattenlaufwerke).  Orthogonal zur Rechnerausstattung
    #: (:attr:`modelle`) und zur Betriebsart.  Leer = keine Bauarten.  Die erste ist die Vorgabe.
    bauarten: Tuple[Tuple[str, str, str, Tuple[Tuple[str, object], ...]], ...] = ()
    #: Terminal-Maschine (P8000): statt der Bildroehre ein Textbildschirm je Kern-Terminal
    #: (`app/ui/p8000_terminal.py`), Funktionstastenleiste statt Bildschirmtastatur.
    terminal: bool = False
    #: Kasten „Winchester" mit Plattenabbild (P8000, `app/ui/platten_widget.py`).
    platte: bool = False
    #: Port-Vorschlaege der seriellen Schnittstellen: ``(Schnittstellenname, Port)`` (P8000: tty0 …
    #: tty7 als Server fuer Arbeitsplatz-Terminals, XB5 der Terminaleinheit als Client).
    schnittstellen_ports: Tuple[Tuple[str, int], ...] = ()
    #: Terminalart je Modell (P8000, Entwurf 25 §11): ``(Schluessel, Art)`` mit Art ``"kern"`` (Rechner
    #: mit dem Kern-Terminal), ``"original"`` (Rechner mit dem Originalterminal Typ 2 an tty1) oder
    #: ``"einheit"`` (nur das Terminal, ohne Rechner, Leitung ueber den Hub).  Fehlt ein Modell: ``"kern"``.
    modell_arten: Tuple[Tuple[str, str], ...] = ()
    #: Zwei Auswahlfelder statt einem: *Rechnerausstattung* (die Modelle mit Rechner) und
    #: *Betriebsart* („Computer mit Terminal“ | „nur Terminal“ = das Modell der Art ``"einheit"``).
    #: Der Modellschluessel in der Konfiguration bleibt EINER (bei „nur Terminal“ der der Einheit);
    #: die gemerkte Ausstattung steht zusaetzlich als ``general.ausstattung`` (P23a).
    betriebsart_wahl: bool = False
    #: Fruehere Modellschluessel → heutige (alte Konfigurationen des P8000: die Kern-Terminal-Modelle
    #: ``p8000``/``p8000-16``/``p8000-8`` gibt es in der Oberflaeche nicht mehr).
    modell_alt: Tuple[Tuple[str, str], ...] = ()
    #: Gruppe „RTC" (Uhrenkarte, Entwurf 38 R3) unter *Allgemein*: nur am P8000.  Die beiden
    #: Felder stehen in :attr:`hardware` (Schluessel ``rtc``/``rtc_versatz``), werden aber als
    #: eigene Gruppe mit Anzeige der Gastzeit und Schaltflaeche gebaut.
    rtc_wahl: bool = False
    #: Vorgaben einzelner Hardwarefelder, die NICHT der erste Wert sind: ``(Schluessel, Wert)``.
    hardware_vorgaben: Tuple[Tuple[str, str], ...] = ()
    #: Kaestchen „Lochstreifen" unter *Allgemein* (K6022): am P8000 gibt es die Karte nicht.
    ptape_wahl: bool = True
    #: Kaestchen „Kassette (K5221, AKB K5020)" unter *Allgemein*: wie der Lochstreifen
    #: nicht am P8000 (kein K1520-Bus).
    tape_wahl: bool = True
    #: Option „AUP (Sparkasse)" unter *Allgemein* (AUP 062-8531, Entwurf 33 N10e): nur A5120-Profil.
    aup_wahl: bool = False
    #: Option „K3521 (batteriegepuffertes RAM)" unter *Allgemein* (N10h): nur A5120-Profil.
    k3521_wahl: bool = False
    #: Modelle mit fest eingebauter Kassette: das Kaestchen „Kassette“ ist dort ohne Wirkung
    #: (ausgegraut, der Kasten steht immer da) — MC80.21/.22 (MBI).
    #: Lampen der Frontplatte: ``"k8915"`` (Latch 61H, aktiv low) oder ``"p8000"``
    #: (Run/Unit16/Platte, aktiv high) — nur mit :attr:`frontplatte`.
    frontplatte_art: str = "k8915"
    #: Kernparameter je Modell: ``(Schluessel, ((Name, Wert), …))`` — Eintraege des
    #: Konfigurationstextes (P8000: ``karte16``, ``wdc``).  Leer = keine.
    modell_kern: Tuple[Tuple[str, Tuple[Tuple[str, str], ...]], ...] = ()
    #: Feste Kernparameter einzelner Modelle der Profile ohne :attr:`modell_kern`:
    #: ``(Schluessel, ((Name, Wert), …))`` — zusaetzliche Argumente fuer ``K1520Emulator(…)``
    #: (A5120 „BCU 880“: ``laderom="v06"``, ``tastatur="k7636"``).  Sie gehen der Hardwarewahl vor.
    modell_kernwahl: Tuple[Tuple[str, Tuple[Tuple[str, str], ...]], ...] = ()
    #: Auswahl „RAM-Disk" (RAF 128/512/2M, `app/raf.py`) samt Stand-by-Kaestchen
    #: unter *Einstellungen ▸ Allgemein* (doc/design/22_raf512.md §7).  Alle drei
    #: Programme bieten sie an; ohne sie laeuft die Maschine stets ohne RAF.
    raf_wahl: bool = True
    #: RAM-Floppys mit Speicherfenster (`app/raf.py::RAMFLOPPY_TYPEN`, Entwurf 55), die das
    #: Auswahlfeld „RAM-Disk“ zusaetzlich anbietet: nur das A5120-Programm (A5120/A5130/K8924).
    ramfloppy_typen: Tuple[str, ...] = ()
    #: Gruppe „Erweiterungskarten" unter *Einstellungen ▸ Allgemein* mit der IDE-Karte GIDE samt
    #: Uhr (`app/gide.py`, doc/design/50_gun_gide.md G6).  Spaeter haengen sich USB (U3) und
    #: Netzwerk (N3) in dieselbe Gruppe.  Nicht am P8000 (kein K1520-Bus) und nicht am MC80.
    erweiterungskarten: bool = True
    #: XT-Festplattenadapter auf 40H-43H (`app/xt.py`, Entwurf 55 K9): nur das A5120-Programm.
    xt_wahl: bool = False
    #: Festplattencontroller 045-8767 auf 70H-7FH (`app/hdc.py`, Entwurf 55a): nur der K8915 (V3).
    hdc_wahl: bool = False
    #: Vorauswahl der E/A-Basis der Steckkarten (`app/kartenwahl.py`): so gewaehlt, dass die Vorauswahlen
    #: aller drei Karten UNTEREINANDER und mit RAF, Kassette K5020, Lochstreifen K6022 und den festen Karten
    #: der Maschine disjunkt sind (Waechter `test_vorauswahl_kollidiert_nirgends`).
    #: GIDE D0H (die Basis der Urlader/Treiber/Werkzeuge der Gemeinschaft, Anwenderentscheid 2026-11-14);
    #: am PRG 710/-1 90H, weil der EPROMmer D0H..D4H belegt.  An K8915 und PC 1715 teilt sich D4H..D7H mit der
    #: K5020 (D0H..D7H): beide zugleich meldet der Kern als Konflikt (Fehlertext in der Oberflaeche), die Basis
    #: laesst sich von Hand aendern.
    gide_basis_vorgabe: int = 0xD0
    #: USB: 84H (GUN-Festlage), ausser wo 80H..87H belegt ist: ``usb_basis_modell`` = ``((Modell, Basis), …)``
    #: ueberstimmt (K8915 Gen2, PRG 710/-1: 8CH).
    usb_basis_vorgabe: int = 0x84
    usb_basis_modell: Tuple[Tuple[str, int], ...] = ()
    #: Netz: C0H (Standardlage der K1520-Netzkarte); PRG 710/-1: 28H (C0H..C3H = ATP-Zusatz).
    net_basis_vorgabe: int = 0xC0
    net_basis_modell: Tuple[Tuple[str, int], ...] = ()
    #: SOUND-Karte K1520 (`app/sound.py`, Entwurf 51): Zeilen unter *Einstellungen ▸ Allgemein*, ausser am
    #: P8000 (kein K1520-Bus).  Vorauswahl 38H; PC 1715W E0H (38H–3FH belegt, ``sound_basis_modell``).
    sound_wahl: bool = True
    sound_basis_vorgabe: int = 0x38
    sound_basis_modell: Tuple[Tuple[str, int], ...] = ()
    #: Hinweise, die der Laufwerkskasten beim Einlegen eines ``.cqm`` zeigt (Hinweiszeile,
    #: kein Meldungsfenster): was CopyQM an DIESEM Rechner unbrauchbar macht.  Leer = keine.
    cqm_hinweise: Tuple[str, ...] = ()
    #: Dasselbe fuer ``.td0`` (TeleDisk) und ``.imd`` (ImageDisk).
    td0_hinweise: Tuple[str, ...] = ()
    imd_hinweise: Tuple[str, ...] = ()
    #: Hinweise nach Abbildname: ``(Teilstring in Kleinschrift, Text)``; der Text erscheint
    #: unter dem Laufwerk, wenn der Dateiname den Teilstring enthaelt (BS600 am PRG, der Kern
    #: erkennt es noch nicht am Inhalt).
    namens_hinweise: Tuple[Tuple[str, str], ...] = ()
    #: Diskettenlaufwerke (K5122 o. ae.): ohne sie (MC80) fallen Kasten „Laufwerke“, die
    #: Diskettenmenues und die Laufwerksfelder der Statuszeile weg.
    laufwerke: bool = True
    #: Satzteil fuer „Ueber …“ (HTML): „des Buerocomputers <b>robotron A5120</b>“.
    ueber_rechner: str = ""
    #: Weitere Emulatoren neben :attr:`andere` (Menue *Werkzeuge*) — Maschinenname
    #: des Profils.
    weitere: Tuple[str, ...] = ()
    #: Aktionen, die nur dieses Programm hat (Namen aus `app/ui/actions.py`).
    eigene_aktionen: Tuple[str, ...] = field(default_factory=tuple)
    #: Die jeweils ANDERE Maschine (fuer *Werkzeuge ▸ … starten*).
    andere: str = ""
    #: Fruehere Namen serieller Schnittstellen → heutiger Name (Kern).  Die
    #: Konfiguration ist ueber den NAMEN verschluesselt; ohne diese Abbildung waeren
    #: Einstellungen unter einem alten Namen herrenlos (K8915: AP-S12).
    alte_schnittstellen: Tuple[Tuple[str, str], ...] = field(default_factory=tuple)
    #: Schnittstellen, die die Aktion „Terminal“ nie belegt (Drucker).
    terminal_ueberspringen: Tuple[str, ...] = ()

    # ── Modellwahl: Schluessel → Kern-Maschine / EM / Tastatur ───────────────
    # Ein Profil ohne `modelle` hat genau ein Modell: seine Maschine.

    def standard_modell(self) -> str:
        """Schlüssel des Modells ab Werk (das erste; ohne Modellwahl ``a5120``,
        der Schlüssel „kein Erweiterungsmodul“ aus `app/modell.py`)."""
        return self.modelle[0][0] if self.modelle else _modell.DEFAULT_MODEL

    def karten_vorauswahl(self, karte: str, modell: str = "") -> int:
        """Vorauswahl der E/A-Basis von *karte* (``"gide"``/``"usb"``/``"net"``) fuer *modell* (leer = Standardmodell)."""
        if karte == "gide":
            return self.gide_basis_vorgabe
        if karte == "sound":
            return dict(self.sound_basis_modell).get(modell or self.standard_modell(), self.sound_basis_vorgabe)
        tabelle = self.usb_basis_modell if karte == "usb" else self.net_basis_modell if karte == "net" else None
        if tabelle is None:
            raise ValueError(f"unbekannte Karte {karte!r}")
        modell = modell or self.standard_modell()
        for m, b in tabelle:
            if m == modell:
                return b
        return self.usb_basis_vorgabe if karte == "usb" else self.net_basis_vorgabe

    def modell_normalisieren(self, modell) -> str:
        """Ein bekannter Modellschlüssel — Unbekanntes/Fehlendes wird die Vorgabe."""
        modell = str(modell).strip().lower() if modell else ""
        modell = dict(self.modell_alt).get(modell, modell)
        return modell if any(m[0] == modell for m in self.modelle) \
            else self.standard_modell()

    def _modell_zeile(self, modell):
        schluessel = self.modell_normalisieren(modell)
        for m in self.modelle:
            if m[0] == schluessel:
                return m
        return None

    def modell_maschine(self, modell) -> str:
        """Maschinenname für ``K1520Emulator(machine=…)``."""
        z = self._modell_zeile(modell)
        return z[1] if z else self.maschine

    def modell_vorgabe(self, modell) -> dict:
        """Vorgaben des Modells (leer ohne :attr:`modell_vorgaben`): Optionen -> Wert,
        ``laufwerke`` als Liste der Kernprofile."""
        schluessel = self.modell_normalisieren(modell)
        for k, paare in self.modell_vorgaben:
            if k == schluessel:
                aus = dict(paare)
                if "laufwerke" in aus:
                    aus["laufwerke"] = list(aus["laufwerke"])
                return aus
        return {}

    def modell_em(self, modell, hardware=None) -> Optional[str]:
        """``em=``-Parameter des Kerns (``None`` = ohne Erweiterungsmodul).

        Mit :attr:`modell_vorgaben` ist das Erweiterungsmodul eine OPTION: wirksam nur am
        A5120 und nur mit der K3526 (64 KB) — sonst ``None``, auch wenn das Feld etwas anderes
        zeigt (es ist dann ausgegraut, :meth:`hardware_wirkt`)."""
        if self.modell_vorgaben:
            hw = self.hardware_normalisieren(hardware or {}, modell)
            em = hw.get("erweiterungsmodul", "none")
            if em == "none" or not self.hardware_wirkt("erweiterungsmodul", modell, hw):
                return None
            return em
        z = self._modell_zeile(modell)
        return z[2] if z else None

    def modell_nenntakt(self, modell) -> Tuple[int, str]:
        """``(Hertz, Text)`` des Nenntakts des Modells."""
        schluessel = self.modell_normalisieren(modell)
        for k, hz, text in self.modell_takte:
            if k == schluessel:
                return hz, text
        return self.nenntakt_hz, self.nenntakt_text

    # ── Bauarten (P8000 / P8000 Compact) ─────────────────────────────────────

    def standard_bauart(self) -> str:
        """Schluessel der Bauart ab Werk (die erste; ``""`` ohne :attr:`bauarten`)."""
        return self.bauarten[0][0] if self.bauarten else ""

    def bauart_normalisieren(self, bauart) -> str:
        """Eine bekannte Bauart — Unbekanntes/Fehlendes wird die Vorgabe."""
        b = str(bauart).strip().lower() if bauart else ""
        return b if any(x[0] == b for x in self.bauarten) else self.standard_bauart()

    def bauart_vorgabe(self, bauart) -> dict:
        """Vorgaben der Bauart (``laufwerke`` als Liste); leer ohne :attr:`bauarten`."""
        b = self.bauart_normalisieren(bauart)
        for k, _l, _t, paare in self.bauarten:
            if k == b:
                aus = dict(paare)
                if "laufwerke" in aus:
                    aus["laufwerke"] = list(aus["laufwerke"])
                return aus
        return {}

    def bauart_titel(self, bauart) -> str:
        b = self.bauart_normalisieren(bauart)
        for k, _l, titel, _p in self.bauarten:
            if k == b:
                return titel
        return self.titel

    def hardware_standard(self, modell=None, bauart=None) -> dict:
        """Vorgabe jeder Hardwarevariante (``{}`` ohne :attr:`hardware`).  Mit
        :attr:`modell_vorgaben` die des Modells *modell* (ohne Angabe: des Standardmodells),
        mit :attr:`bauarten` die der Bauart *bauart* (ohne Angabe: der ersten), sonst der erste
        Wert jeder Auswahl."""
        vorgabe = self.modell_vorgabe(modell or self.standard_modell())
        bau = self.bauart_vorgabe(bauart)
        eigene = dict(self.hardware_vorgaben)
        return {k: str(vorgabe.get(k, bau.get(k, eigene.get(k, werte[0][0]))))
                for k, _b, _t, werte, _m in self.hardware}

    def hardware_normalisieren(self, daten, modell=None, bauart=None) -> dict:
        """Hardwarewahl aus einem Konfigurationsabschnitt: fehlende oder unbekannte
        Werte werden zur Vorgabe (ältere Konfigurationen) — mit :attr:`modell_vorgaben`
        zur Vorgabe des Modells *modell*, mit :attr:`bauarten` zu der der Bauart *bauart*.
        Jede Option wird einzeln geprüft."""
        daten = daten if isinstance(daten, dict) else {}
        aus = self.hardware_standard(modell, bauart)
        for k, _b, _t, werte, _m in self.hardware:
            v = str(daten.get(k, "")).strip().lower()
            if k == "sicherheitsstecker" and k not in daten:
                # Rueckfall: der Schluessel hiess auf dem Entwicklungszweig kurz "bedienelement".
                v = str(daten.get("bedienelement", "")).strip().lower()
            for w, _a in werte:        # Gross-/Kleinschreibung egal ("1M@0"), Wert wie im Profil
                if v == w.lower():
                    aus[k] = w
                    break
            if k == "dram":            # P8000: Umzug alter Werte, eigene Bestueckung bleibt
                aus[k] = _p8000_ram.normalisieren(daten.get(k, aus[k]))
        return aus

    def hardware_wirkt(self, schluessel: str, modell, hardware=None) -> bool:
        """Wirkt die Wahl *schluessel* am Modell?  (Sonst im Feld ausgegraut.)

        Das Erweiterungsmodul (A5120.16, Entwurf 33 §3a) wirkt nur am A5120 UND nur mit der
        K3526 als RAM; *hardware* ist die aktuelle Wahl (fehlt sie: Vorgabe des Modells)."""
        for k, _b, _t, _w, modelle in self.hardware:
            if k == schluessel:
                if modelle and self.modell_normalisieren(modell) not in modelle:
                    return False
                if k == "rtc_versatz":
                    # Der Versatz wirkt nur mit gesteckter Karte; der gemerkte Wert bleibt.
                    hw = hardware if hardware is not None else self.hardware_standard(modell)
                    return hw.get("rtc", "keine") != "keine"
                if k == "sicherheitsstecker" and self.modell_vorgaben:
                    # K7637 (belegt) und K7636 (Annahme [?], gleiche Codes, S4): beide Tastaturen.
                    hw = hardware if hardware is not None else self.hardware_standard(modell)
                    return hw.get("tastatur") in ("k7636", "k7637")
                if k == "erweiterungsmodul" and self.modell_vorgaben:
                    hw = hardware if hardware is not None else self.hardware_standard(modell)
                    return hw.get("ram") == "k3526"
                return True
        return False

    def tastatur_bauart(self, modell, hardware=None) -> str:
        """Bauart der Bildschirmtastatur: :meth:`modell_tastatur`, beim PC 1715 mit dem
        QWERTZ-ROM ``"pc1715-tast618"``."""
        if self.modell_vorgaben:
            # A5120/A5130/K8924 (Entwurf 33 N7): die Bauart folgt der OPTION ``tastatur``
            # (k7636 | k7637), nicht dem Modell; die Modellzeile traegt nur die Vorgabe.
            hw = self.hardware_normalisieren(hardware or {}, modell)
            return hw["tastatur"]
        art = self.modell_tastatur(modell)
        if art == "pc1715" and (hardware or {}).get("tastatur") == "tast618":
            return "pc1715-tast618"
        return art

    def kern_parameter(self, modell, hardware=None, schalter=None) -> dict:
        """Zusatzargumente für ``K1520Emulator(…)`` aus Modell und Hardwarewahl.

        Ohne :attr:`modell_kern` (alle Maschinen außer dem P8000) sind es die
        Hardwarevarianten selbst (PC 1715: ``zeichensatz``, ``tastatur``).  Der P8000
        übersetzt beides in EIN Wörterbuch ``p8000={…}`` mit den Schlüsseln von
        ``k1520_create_p8000`` (Entwurf 25 §10.9): das Modell setzt ``karte16``/``wdc``,
        die Hardwarewahl ROM-Fassungen, Platinenindex und DRAM.
        """
        hardware = self.hardware_normalisieren(hardware or {}, modell)
        if self.modell_vorgaben:
            # A5120/A5130/K8924: alles als Einzeloptionen in EIN Woerterbuch ``konfig`` (Entwurf 33
            # N4: nicht mit ausfuehrung/tastatur/laderom/em/tape kombinierbar).  ``kassette``
            # fuegt die Maschinenerzeugung aus dem Kaestchen dazu; ``bildschirm`` ist ein Auswahlfeld (N6).
            konfig = {
                "ram": hardware["ram"],
                "bildschirm": hardware["bildschirm"],
                "tastatur": hardware["tastatur"],
                "laderom": hardware["laderom"],
                "em": self.modell_em(modell, hardware) or "none",
            }
            # Floppy-Controller: nur die abweichende Wahl (K5122 ist die Kern-Vorgabe).
            if hardware.get("afs", "k5122") != "k5122":
                konfig["afs"] = hardware["afs"]
            # Sicherheitsstecker (AP S3b, K7636 seit S4): nur wenn gesteckt.
            if hardware.get("sicherheitsstecker", "0") != "0":
                konfig["sicherheitsstecker"] = hardware["sicherheitsstecker"]
            # Anfangsstellung des Schiebeschalters: nur mit zwei Karten (sonst Fehler im Kern).
            if hardware["bildschirm"] == "beide":
                konfig["schalter"] = schalter if schalter in ("k7024", "k7023") else "k7024"
            return {"konfig": konfig}
        if not self.modell_kern:
            aus = dict(hardware)
            schluessel = self.modell_normalisieren(modell)
            for k, paare in self.modell_kernwahl:
                if k == schluessel:
                    aus.update(dict(paare))
            return aus
        schluessel = self.modell_normalisieren(modell)
        if self.modell_art(schluessel) == "einheit":
            # Terminal ohne Rechner: ROM-Fassungen/Platinenindex gibt es nicht; die Leitung
            # (Hub der Einheit) stellt der Reiter „Schnittstellen“ / der Verbindungsdialog ein.
            return {"p8000": {}}
        kern = {}
        for k, paare in self.modell_kern:
            if k == schluessel:
                kern.update(dict(paare))
        mit16 = kern.get("karte16") == "1"
        mit_wdc = kern.get("wdc", "aus") != "aus"
        # Platinenindex: ein Schalter fuer beide Karten (nur 1/1 oder 3/4 sind zulaessig).
        index = hardware.get("index", "11")
        kern["index8"] = index[0]
        if mit16:
            kern["index16"] = index[1]
            kern["mon16"] = hardware.get("mon16", "3.1")
            kern["dram"] = hardware.get("dram", _p8000_ram.STANDARD)
            if self.rtc_wahl and hardware.get("rtc", "keine") != "keine":
                # Uhrenkarte nur am 16-Bit-Teil (sonst Fehler im Kern); der gemerkte Wert bleibt in
                # der Konfiguration, wirkt aber erst wieder mit 16-Bit-Teil.
                kern["rtc"] = hardware["rtc"]
                kern["rtc_jahresversatz"] = _rtc.versatz_jahre(hardware.get("rtc_versatz"))
                kern["rtc_utc"] = 1          # R4b: WEGA liest die Karte als GMT und rechnet selbst um
                kern["rtc_zustand"] = _rtc.zustand_pfad(self.programm)
        kern["mon8"] = hardware.get("mon8", "3.1")
        if mit_wdc:
            kern["wdc"] = hardware.get("wdc", "4.2")
            kern["plattepar"] = hardware.get("platte_par", "aus")   # P24: Programmvorgabe AUS
        return {"p8000": kern}

    def modell_hat_wdc(self, modell) -> bool:
        """Hat das Modell einen Winchesterkontroller (nur Profile mit :attr:`platte`)?"""
        schluessel = self.modell_normalisieren(modell)
        for k, paare in self.modell_kern:
            if k == schluessel:
                return dict(paare).get("wdc", "aus") != "aus"
        return False

    def schnittstellen_hinweis(self, modell) -> str:
        """Hinweis über den Blöcken des Reiters „Schnittstellen“ (leer = keiner).  Nur P8000."""
        art = self.modell_art(modell)
        if art == "einheit":
            return ("Diese Leitung (XB5) führt zum <b>Rechner</b>: Betriebsart und Rechner-Adresse "
                    "einstellen, dann <i>Verbinden</i> (oder Menü <i>Maschine ▸ Verbindung zum "
                    "Rechner…</i>).  Der Rechner bietet die Leitung als Server an, z. B. tty4 auf "
                    "Port 5004.")
        if art == "keins":
            return ("<b>Nur Computer:</b> der Rechner hat kein Originalterminal; die Konsole <b>tty1</b> "
                    "steht hier wie tty0/tty2/tty3 als Schnittstelle zur Verfügung — <i>Starten</i> "
                    "drücken (Vorschlag Port 5001) und mit PuTTY, Tera Term o. ä. verbinden "
                    "(Telnet, rohe Verbindung).  Weitere Leitungen wie im Mehrplatzbetrieb.")
        if self.modell_arten and art in ("original", "kern") and self.modell_normalisieren(modell) != "p8000-8-ot":
            return ("<b>Mehrplatzbetrieb:</b> jede Leitung (tty0, tty2, tty3, tty4–7) kann als "
                    "<i>Server</i> für ein Arbeitsplatz-Terminal laufen — <i>Starten</i> drücken, "
                    "in einem zweiten <b>p8000emu</b> (<i>Betriebsart: nur Terminal</i>, "
                    "Menü <i>Maschine ▸ Verbindung zum Rechner…</i>) dieselbe Adresse und denselben "
                    "Port eintragen.  WEGA belegt "
                    "tty1 (Konsole), 6, 7, 0, 2, 4, 5.  Vorschläge: tty4 → 5004 … tty7 → 5007, "
                    "tty0 → 5000, tty2 → 5002, tty3 → 5003.")
        return ""

    def modell_art(self, modell) -> str:
        """Terminalart des Modells: ``"kern"`` | ``"original"`` | ``"einheit"`` | ``"keins"``
        (ohne Terminal, Konsole ueber die Schnittstellen; nur P8000)."""
        schluessel = self.modell_normalisieren(modell)
        for k, art in self.modell_arten:
            if k == schluessel:
                return art
        return "kern"

    def modell_original_terminal(self, modell) -> bool:
        """Zeigt das Modell das Originalterminal (mit Rechner oder allein)?"""
        return self.modell_art(modell) in ("original", "einheit")

    def modell_hat_rechner(self, modell) -> bool:
        """Gehört zum Modell ein Rechner (Laufwerke, Platte, Frontplatte)?  Nein nur an der
        eigenständigen Terminaleinheit."""
        return self.modell_art(modell) != "einheit"

    def ausstattungen(self) -> tuple:
        """Die Modelle MIT Rechner und Originalterminal (Auswahl „Rechnerausstattung“), als Zeilen
        von :attr:`modelle` — die ``-nt``-Modelle (ohne Terminal) kommen ueber die Betriebsart."""
        return tuple(m for m in self.modelle if self.modell_art(m[0]) in ("original", "kern"))

    def modell_ohne_terminal(self, modell) -> bool:
        """Ist es ein Rechner OHNE Originalterminal (Art ``keins``, Betriebsart „nur Computer“)?"""
        return self.modell_art(modell) == "keins"

    def ohne_terminal_von(self, modell) -> str:
        """Das ``-nt``-Modell zur Ausstattung *modell* (``p8000-ot`` -> ``p8000-nt``)."""
        k = self.modell_normalisieren(modell)
        return k[:-3] + "-nt" if k.endswith("-ot") else k

    def mit_terminal_von(self, modell) -> str:
        """Die Ausstattung mit Originalterminal zu *modell* (``p8000-nt`` -> ``p8000-ot``)."""
        k = self.modell_normalisieren(modell)
        return k[:-3] + "-ot" if k.endswith("-nt") else k

    def einheit_modell(self) -> Optional[str]:
        """Schlüssel des Modells „nur Terminal“ (``None`` ohne ein solches)."""
        for k, art in self.modell_arten:
            if art == "einheit":
                return k
        return None

    def ausstattung_normalisieren(self, wert) -> str:
        """Eine bekannte Rechnerausstattung — Unbekanntes, Fehlendes und das Terminalmodell
        werden zur Vorgabe (der ersten)."""
        k = self.mit_terminal_von(wert) if wert else ""
        z = self.ausstattungen()
        return k if any(m[0] == k for m in z) else (z[0][0] if z else self.standard_modell())

    def modell_titel(self, modell, bauart=None) -> str:
        """Fenstertitel des Modells: die eigenständige Terminaleinheit heißt „P8000 Terminal“,
        sonst folgt er der Bauart (P8000 | P8000 Compact)."""
        if self.modell_vorgaben:
            return _modell.titel(self.modell_normalisieren(modell))
        if self.modell_art(modell) == "einheit":
            return "P8000 Terminal"
        if self.bauarten:
            return self.bauart_titel(bauart)
        return "P8000 Emulator" if self.modell_arten else self.titel

    def modell_tastatur(self, modell) -> str:
        """Bildschirmtastatur des Modells (``"k7637"``/``"k7672"``/``"k7609"``)."""
        z = self._modell_zeile(modell)
        return z[4] if z else self.tastatur

    def schnittstellen_umbenennen(self, daten: dict) -> dict:
        """Abschnitt ``schnittstellen`` mit alten Namen auf die heutigen abbilden.

        Ein Eintrag unter dem heutigen Namen geht vor (er ist der jüngere); alles
        andere bleibt, wie es ist.
        """
        if not isinstance(daten, dict) or not self.alte_schnittstellen:
            return daten
        neu = dict(daten)
        for alt, heute in self.alte_schnittstellen:
            if alt in neu:
                wert = neu.pop(alt)
                neu.setdefault(heute, wert)
        return neu

    # Laufwerke stehen in `app/drive_types.py` (je Maschine) — dort ist der
    # Laufwerkskatalog; das Profil reicht nur durch.  Spaet importiert: die
    # Bindung (und damit die Kernbibliothek) soll hier nicht mitkommen.
    def standard_laufwerke(self) -> list:
        """Laufwerksbestückung ab Werk, je K5122-Steckplatz ein Kernprofil."""
        from app import drive_types as dt
        return dt.default_drive_types(self.maschine)

    def waehlbare_laufwerke(self) -> list:
        """Wählbare Laufwerkstypen im Einstellungskasten (Einträge aus DRIVE_TYPES)."""
        from app import drive_types as dt
        return dt.drive_types_for(self.maschine)


#: Hinweise zu CopyQM (.cqm) beim Einlegen; je Profil in `cqm_hinweise` gewaehlt.
CQM_HINWEIS_UDOS = ("CopyQM-Abbilder sind mit UDOS nicht verwendbar: das Format kann die Sektorkontrollblöcke nicht speichern.")
CQM_HINWEIS_BOOT = ("CopyQM ist für Bootdisketten ungeeignet: diese enthalten ein gemischtes Format (128-Byte-Systemspuren), das CopyQM nicht darstellen kann.")
# TeleDisk (.td0) und ImageDisk (.imd): Fehler-/Loeschmarken bleiben erhalten, UDOS geht nicht.
TD0_HINWEIS_UDOS = ("TeleDisk-Abbilder sind mit UDOS nicht verwendbar: das Format kann die Sektorkontrollblöcke nicht speichern.")
IMD_HINWEIS_UDOS = ("ImageDisk-Abbilder sind mit UDOS nicht verwendbar: das Format kann die Sektorkontrollblöcke nicht speichern.")
TD0_HINWEIS_INFO = ("Fehler- und Löschmarken bleiben erhalten. .td0 wird immer unkomprimiert (TD) geschrieben; "
                    "Pseudosektoren bleiben nur beim Speichern in .td0 erhalten.")
IMD_HINWEIS_INFO = "Fehler- und Löschmarken bleiben erhalten; Pseudosektoren des .td0 gehen beim Speichern als .imd verloren."

#: BS600-Disketten (Numerik-Betriebssystem): die Fassung haengt am Geraet (doc/merkposten/bs600.md).
BS600_HINWEIS = ("BS600: Die Fassung BS620 läuft nur am PRG 710-1 (Tastatur K7672), am PRG 710 bootet sie nicht; "
                 "BS610 gehört zum PRG 710.")

A5120 = Programmprofil(
    xt_wahl=True,
    ramfloppy_typen=("nanos1", "nanos2", "nanos3", "nanos4", "oss", "mkd256", "mkd512"),
    maschine="a5120",
    programm="a5120emu",
    titel="A5120 Emulator",
    rechner="A5120",
    cqm_hinweise=(CQM_HINWEIS_UDOS, CQM_HINWEIS_BOOT),
    td0_hinweise=(TD0_HINWEIS_UDOS, TD0_HINWEIS_INFO),
    imd_hinweise=(IMD_HINWEIS_UDOS, IMD_HINWEIS_INFO),
    beschreibung="Emulator des Bürocomputers robotron A5120 (K1520-Bus)",
    konfig_datei="a5120emu.yaml",
    vorgabe_datei="default_config_a5120.yaml",
    # 2,4576 MHz (K2526 CPU-Takt des Kerns, `nenntaktHz()`; vorher 2,45 gerundet -- Befund S0).
    nenntakt_hz=2_457_600,
    nenntakt_text="2,4576 MHz",
    tastatur="k7637",
    modellwahl=True,
    # Drei Rechner (Entwurf 33 §3a): A5120, A5130, K8924.  Ein Modell ist nur eine Sammlung von
    # Vorgaben (`modell_vorgaben`); die Spalte „Tastatur“ ist die Bauart der Bildschirmtastatur
    # (folgt der Tastaturoption erst mit N7).  Alte Schluessel (a5120.16, a5120-alt …) sind unbekannt.
    modelle=tuple((k, "a5120", None, lbl, "k7637") for k, lbl, _t in _modell.MODELS),
    modell_vorgaben=tuple((k, tuple(v.items())) for k, v in _modell.VORGABEN.items()),
    # AUP (Sparkasse) ist noch nicht anwenderreif (Firmware/SIMO/SIOS fehlen): in der Oberflaeche
    # ausgeblendet, Kern und Tests bleiben.  Wieder anschalten: True (Entwurf 33 N10, Merkposten 18-20).
    aup_wahl=False,
    k3521_wahl=True,
    # Optionen unter *Einstellungen ▸ Allgemein*.  Kaltstart noetig wie bei der Modellwahl.
    # Die Kassette ist das vorhandene Kaestchen (`tape_wahl`).  Das Lade-ROM „K8924 V0.9a
    # (handgepatcht)“ fehlt, bis der Kern es kennt (kein `v09a_k8924` in `A5120_KONFIG_WERTE`).
    hardware=(
        ("ram", "RAM:",
         "Speicherkarten: K3525 (je 16 KB) ab 0000H im 4000H-Raster oder die K3526 mit 64 KB.  "
         "Software, die mehr braucht (CP/A will den oberen Bereich), läuft mit weniger nicht.",
         (("k3525_1", "1x K3525 16KB"), ("k3525_2", "2x K3525 32KB"),
          ("k3525_4", "4x K3525 64KB"), ("k3526", "K3526 64KB")), ()),
        ("bildschirm", "Bildschirmkarte:",
         "K7024 (80x24, Zeichen 8x12) und/oder K7023 (64x16); DSY5 = K7024 mit zeichenweise "
         "inverser Darstellung (Bit 7, CP/A crt=dsy5); Farb-BWS von H. Poppe (80x24 und 64x32 in "
         "16 Farben, CP/A crt=bwshp).  Mit beiden Karten wählt der "
         "Schiebeschalter darunter, welche das Bild liefert; er wirkt sofort.",
         (("k7024", "K7024 Auflösung 24x80"), ("k7023", "K7023 Auflösung 16x64"),
          ("beide", "K7024 und K7023 mit Umschalter"),
          ("dsy5", "DSY5 24x80 (invers durch Bit 7)"),
          ("bws", "Farb-BWS (nach Reset 80x24)"), ("bws64", "Farb-BWS (nach Reset 64x32)")), ()),
        ("tastatur", "Tastatur:",
         "K7636 parallel am U-Bus der K2526, K7637 seriell am Kanal der K8025.",
         (("k7636", "K7636 (parallel)"), ("k7637", "K7637 (seriell)")), ()),
        ("sicherheitsstecker", "Sicherheitsstecker:",
         "Sicherheitsstecker (Bediensicherung, 8 Codierstopfen): Stopfen 1–3 sind die "
         "Bedienerkennung, die die Tastatur nach TYP und beim Stecken/Ziehen als Code meldet.  "
         "K7637 belegt, K7636 mit denselben Codes als Annahme.  Vorgabe 01 Chefschalter: unter SIOS volle Rechte (Arbeiten und Programmiererstatus, z. B. MEM/POU); CP/A, SCPX und UDOS werten den Stecker nicht aus.  "
         "*Maschine ▸ Sicherheitsstecker gesteckt* zieht/steckt ihn im Betrieb.",
         (("0", "keiner"), ("1", "01 Chefschalter"), ("2", "02 1. Bedienebene"),
          ("3", "03 (Stopfen 1+2)"), ("4", "04 (Stopfen 3)"), ("5", "05 (Stopfen 1+3)"),
          ("6", "06 5. Bedienebene")), ()),
        ("afs", "Floppy-Controller:",
         "K5122 (Vorgabe) oder die ältere K5120: feste Datenrate 250 kbit/s, deshalb keine 8\"-"
         "Disketten in MFM; Software und Lade-ROM sind dieselben.  K5126 (U8272 mit DMA, wie im "
         "BC25) braucht das Lade-ROM und das CP/M des BC25.",
         (("k5122", "K5122"), ("k5120", "K5120 (250 kbit/s)"), ("k5126", "K5126 (U8272, BC25)")), ()),
        ("laderom", "Lade-ROM:",
         "Lade-ROM der K2526.  V0.6 liest die BCU-Disketten „SYL auf Spur 1“; UL4 (Wilfling) bootet nach der Diskette von der GIDE-Platte (Basis D0H, Karte unter Erweiterungskarten stecken).",
         (("v09_2", "V0.9_2"), ("v09_1", "V0.9_1"), ("v06", "V0.6"), ("ul4", "UL4 (GIDE-Boot)"),
          ("bc25_lr3", "BC25 5,25\" (K5126)"), ("bc25_lr1", "BC25 8\" (K5126)")), ()),
        ("erweiterungsmodul", "Erweiterungsmodul:",
         "EM064/EM256 mit dem U8001 (A5120.16): nur am A5120 und nur mit der K3526 (64 KB) als RAM.  "
         "EM1024 (1 MB) ist eine Neuentwicklung ohne historisches Vorbild.",
         (("none", "keines"), ("em064", "EM064"), ("em256", "EM256 + U8001"),
          ("em1024", "EM1024 (Neuentwicklung, 1 MB)"),
          ("em1024+mapper", "EM1024 + Mapper (Neuentwicklung, Seitenabbildung)"),
          ("em1024+mapper+4m", "EM1024 + Mapper mit 4 MB (Neuentwicklung)")), ("a5120",)),
    ),
    modell_tipp=("Das Modell setzt Vorgaben für Bildschirm, RAM, Tastatur, Lade-ROM, Erweiterungsmodul, "
                 "Kassette und Laufwerke; danach lässt sich jede Einzelheit ändern.  Wählt man das "
                 "Modell erneut, gelten wieder seine Vorgaben.  Ein Wechsel erzeugt die Maschine "
                 "neu (wie ein Kaltstart)."),
    ueber_rechner="des Bürocomputers <b>robotron A5120</b>",
    andere="k8915",
    weitere=("prg710", "pc1715", "p8000", "mc80"),
)

K8915 = Programmprofil(
    maschine="k8915",
    programm="k8915emu",
    titel="K8915 Emulator",
    rechner="K8915",
    beschreibung="Emulator des Arbeitsplatzcomputers robotron K8915 (K1520-Bus)",
    konfig_datei="k8915emu.yaml",
    vorgabe_datei="default_config_k8915.yaml",
    # 2,4576 MHz (K8915Machine::CPU_HZ; Quarz 9,8304 MHz / 4).
    nenntakt_hz=2_457_600,
    nenntakt_text="2,4576 MHz",
    tastatur="k7672",
    frontplatte=True,
    eigene_aktionen=("nmi",),
    modellwahl=True,
    hdc_wahl=True,
    # doc/design/24_k8915_varianten.md R5: die Schluessel sind technisch und bleiben,
    # nur die Anzeigetexte tragen die Geraetenamen V3/V2 (F1, 2026-10-05: „Gen 2“ = V2).  Fehlt ``general.model`` (Vorgabe-
    # datei, aeltere Konfigurationen), ist es der V3.  Ein EM gibt es hier nicht
    # (``em`` = None in jeder Zeile) — ``a5120.16`` ist am K8915 unbekannt → V3.
    usb_basis_modell=(("k8915-g2", 0x8C),),      # Gen2: 84H belegt (K2521/K3528)
    modelle=(("k8915", "k8915", None, "K8915 V3 (ZRE 045-8762, 128 KB)", "k7672"),
             ("k8915-g2", "k8915-g2", None, "K8915 V2 (ZRE K2521, 64 KB)", "k7672")),
    # V1 (Tastatur K7634) faehrt der Kern nicht: kein Urlader-Baustein fuer 0400H
    # (F11, AP-V9 zurueckgestellt).  Die Bildschirmtastatur K7634 liegt bereit
    # (`app/ui/keyboard_k7634.py`), ist aber bewusst nicht eingehaengt.
    gesperrte_modelle=(("k8915-g1", "K8915 V1 (Tastatur K7634)",
                        "Nicht wählbar: kein Urlader-Baustein für 0400H (F11)."),),
    modell_tipp=("K8915 V3 (ZRE 045-8762, 128 KB) oder V2 (ZRE K2521 mit RAM-Karte "
                 "K3528, 64 KB).  Ein Wechsel erzeugt die Maschine neu (wie ein Kaltstart)."),
    ueber_rechner="des Arbeitsplatzcomputers <b>robotron K8915</b>",
    andere="a5120",
    weitere=("prg710", "pc1715", "p8000", "mc80"),
    # Bis AP-S12 hiessen SIO1-B und SIO2-A nach dem Entwurf „IFS 1"/„IFS 2"; seitdem
    # nach der Beschriftung am Geraet.  „V.24" (SIO1-A) blieb.
    alte_schnittstellen=(("IFS 1", "Drucker/IFSS1"), ("IFS 2", "DFÜ/IFSS2")),
)

PRG710 = Programmprofil(
    maschine="prg710",
    programm="prg710emu",
    titel="PRG710 Emulator",
    rechner="PRG 710",
    cqm_hinweise=(CQM_HINWEIS_UDOS,),
    td0_hinweise=(TD0_HINWEIS_UDOS, TD0_HINWEIS_INFO),
    imd_hinweise=(IMD_HINWEIS_UDOS, IMD_HINWEIS_INFO),
    namens_hinweise=(("bs6", BS600_HINWEIS),),
    beschreibung="Emulator der Programmiergeräte robotron PRG 710 und PRG 710-1 (K1520-Bus)",
    konfig_datei="prg710emu.yaml",
    vorgabe_datei="default_config_prg710.yaml",
    gide_basis_vorgabe=0x90,        # EPROMmer D0H..D4H belegt
    usb_basis_vorgabe=0x8C,         # 80H..87H belegt (ZRE)
    net_basis_vorgabe=0x28,         # C0H..C3H = ATP-Zusatz
    # 2,4576 MHz (Prg710Machine::CPU_HZ, wie der K8915).
    nenntakt_hz=2_457_600,
    nenntakt_text="2,4576 MHz",
    tastatur="k7609",
    eprommer=True,
    modellwahl=True,
    # Beide Geraete laufen auf derselben ZRE/ABS/AFS; das 710 hat die Tastatur
    # K7609 an einem 8279 (ATP), das 710-1 die K7672 an der K8025 (§3.9/§3.10).
    modelle=(("prg710", "prg710", None, "PRG 710 (Tastatur K7609)", "k7609"),
             ("prg710-1", "prg710-1", None, "PRG 710-1 (Tastatur K7672)", "k7672")),
    modell_tipp=("PRG 710 oder PRG 710-1: andere ZRE-Fassung, andere Tastatur und "
                 "andere Schnittstellen.  Ein Wechsel erzeugt die Maschine neu "
                 "(wie ein Kaltstart)."),
    ueber_rechner="der Programmiergeräte <b>robotron PRG 710 und PRG 710-1</b>",
    andere="a5120",
    weitere=("k8915", "pc1715", "p8000", "mc80"),
)

PC1715 = Programmprofil(
    maschine="pc1715",
    programm="pc1715emu",
    titel="PC1715 Emulator",
    rechner="PC 1715",
    beschreibung="Emulator der Bürocomputer robotron PC 1715 und PC 1715W",
    konfig_datei="pc1715emu.yaml",
    vorgabe_datei="default_config_pc1715.yaml",
    # 2,458 MHz (Pc1715Zre::CPU_HZ); der 1715W laeuft mit 3,9936 MHz (`modell_takte`).
    nenntakt_hz=2_458_000,
    nenntakt_text="2,458 MHz",
    tastatur="pc1715",
    modellwahl=True,
    # Der Bildschirm (K7222 80 × 24 / K7221 64 × 16) ist eine Hardwarevariante der
    # ZRE-Bestueckung, im Kern ein Konstruktorparameter (`bild`) → ein Wechsel ist ein
    # Kaltstart wie der Modellwechsel; er steht deshalb als Modell in der Auswahl.
    modelle=(("pc1715", "pc1715", None, "PC 1715 (Bildschirm K7222, 80 × 24)", "pc1715"),
             ("pc1715-k7221", "pc1715-k7221", None,
              "PC 1715 (Bildschirm K7221, 64 × 16)", "pc1715"),
             # Der 1715W hat nur den 8275-Bildschirm mit ladbarem Zeichensatz (kein
             # K7221) — als eigenes Modell ist die Kombination gar nicht waehlbar.
             ("pc1715w", "pc1715w", None, "PC 1715W (SCP 3.0, 256 KB, 80 × 24)",
              "pc1715")),
    modell_takte=(("pc1715w", 3_993_600, "3,9936 MHz"),),
    sound_basis_modell=(("pc1715w", 0xE0),),   # 1715W: 38H–3FH belegt; der PC 1715 hat die Lage der Gastsoftware (38H)
    # ROM-Varianten, die technisch etwas aendern (AP-6): die ZG-EPROMs der ZRE (nur PC 1715;
    # der 1715W laedt seinen Satz von Diskette) und das Tastatur-ROM (beide).
    hardware=(
        ("zeichensatz", "Zeichensatz:",
         "Bestückung der Zeichengenerator-EPROMs A25.2/A25.1 der ZRE.  Wirkt nur am PC 1715 — "
         "der PC 1715W bekommt seinen Satz von Diskette.  Ein Wechsel startet die Maschine kalt.",
         (("deutsch", "Deutsch (S619 + S602)"),
          ("polnisch", "Polnisch (S641 + S619)"),
          ("kyrillisch", "Kyrillisch (S643 + S605)")),
         ("pc1715", "pc1715-k7221")),
        ("tastatur", "Tastatur:",
         "ROM der Tastatur-CPU: S600 (QWERTY) oder TAST_618 (QWERTZ, Y und Z vertauscht, "
         "andere Zeichensetzung).  Ein Wechsel startet die Maschine kalt.",
         (("s600", "S600 (QWERTY)"), ("tast618", "TAST_618 (QWERTZ)")),
         ()),
    ),
    modell_tipp=("PC 1715 mit dem Bildschirm K7222 (80 × 24) oder K7221 (64 × 16), oder "
                 "PC 1715W (4 MHz, 256 KB, U8272).  "
                 "Ein Wechsel erzeugt die Maschine neu (wie ein Kaltstart)."),
    ueber_rechner="der Bürocomputer <b>robotron PC 1715</b>",
    andere="a5120",
    weitere=("k8915", "prg710", "p8000", "mc80"),
)

#: Modelle des P8000 mit einem Rechner / mit der 16-Bit-Karte (Wirkungsbereich der Hardwarewahl).
#: Die Kern-Terminal-Modelle (``p8000``, ``p8000-16``, ``p8000-8``) gibt es in der Oberflaeche nicht
#: mehr (P23a); im Kern bleiben sie als Testgegenstelle.
_RECHNER = ("p8000-ot", "p8000-16-ot", "p8000-8-ot", "p8000-nt", "p8000-16-nt", "p8000-8-nt")
_MIT16 = ("p8000-ot", "p8000-16-ot", "p8000-nt", "p8000-16-nt")
#: Modelle mit Winchesterkontroller.
_MIT_WDC = ("p8000-ot", "p8000-nt")

#: Bauarten (Voreinstellungen, Ticket #15; doc/p8000/compact.md): P8000 und P8000 Compact sind KEINE
#: Maschinen, sondern Vorgabe-Saetze fuer Einzeloptionen — wie A5120/A5130/K8924 beim A5120.  Die Wahl
#: uebernimmt sie ohne Rueckfrage; danach ist jede Option einzeln aenderbar.  Die RTC ist bei beiden
#: die U130X (Anwenderangabe); die Epson RTC-72421 bleibt waehlbar, ist aber nie Vorgabe.
_K5601 = "K5601"
P8000_BAUARTEN = (
    ("p8000", "P8000", "P8000 Emulator",
     (("index", "11"), ("mon8", "3.0"), ("mon16", "3.0"), ("dram", "4x256K"), ("rtc", _rtc.VORGABE_TYP),
      ("rtc_versatz", _rtc.VORGABE_VERSATZ),
      ("laufwerke", (_K5601, _K5601, "none", "none")), ("winchester", 1))),
    ("compact", "P8000 Compact", "P8000 Compact Emulator",
     (("index", "34"), ("mon8", "3.1"), ("mon16", "3.1"), ("dram", "4x1M"), ("rtc", _rtc.VORGABE_TYP),
      ("rtc_versatz", _rtc.VORGABE_VERSATZ),
      ("laufwerke", (_K5601, _K5601, _K5601, "none")), ("winchester", 1))),
)

P8000 = Programmprofil(
    maschine="p8000",
    programm="p8000emu",
    titel="P8000 Emulator",
    rechner="P8000",
    beschreibung="Emulator des 16-Bit-Arbeitsplatzcomputers EAW P8000 (U880 + U8001, UDOS und WEGA)",
    konfig_datei="p8000emu.yaml",
    vorgabe_datei="default_config_p8000.yaml",
    # 4 MHz (P8000Machine::Config::takt8_hz); 16-Bit-Karte und WDC laufen ebenfalls mit 4 MHz.
    nenntakt_hz=4_000_000,
    nenntakt_text="4 MHz",
    # Terminal ohne Rechner: der Z8 des Originalterminals (Quarz 7,3728 MHz / 2; P8000TerminalEinheit::Z8_HZ)
    # ist die Zeitbasis von `run()`, nicht der 4-MHz-Takt des Rechners.
    modell_takte=(("p8000-term", 3_686_400, "3,6864 MHz"),),
    tastatur="k7673",
    frontplatte=True,
    frontplatte_art="p8000",
    eigene_aktionen=("nmi", "stand_speichern", "stand_laden"),
    terminal=True,
    platte=True,
    ptape_wahl=False,
    tape_wahl=False,
    raf_wahl=False,                 # die RAF ist eine K1520-Karte; der P8000 hat keinen K1520-Bus
    erweiterungskarten=False,       # dito GIDE/USB/Netz
    sound_wahl=False,               # dito SOUND-Karte (K1520-Karte)
    rtc_wahl=True,
    hardware_vorgaben=(("rtc", _rtc.VORGABE_TYP), ("rtc_versatz", _rtc.VORGABE_VERSATZ)),
    modellwahl=True,
    betriebsart_wahl=True,
    # Das Vollgeraet (16-Bit-Teil + Winchester) steht vorn und ist damit die Vorgabe.  Alle sind
    # dieselbe Kernmaschine mit dem ORIGINALTERMINAL (Typ 2, Z8 + Firmware P8T 5.0 + Flachtastatur
    # K7673.09) an tty1 (Entwurf 25 §11, 28); sie unterscheiden sich in `karte16`/`wdc`.
    modelle=(("p8000-ot", "p8000", None, "Vollgerät (16-Bit-Teil und Winchester)", "k7673"),
             ("p8000-16-ot", "p8000", None, "ohne Winchester (16-Bit-Teil, nur UDOS)", "k7673"),
             ("p8000-8-ot", "p8000", None, "nur 8-Bit-Teil (UDOS, erste Baustufe)", "k7673"),
             # Dieselben Ausstattungen OHNE Originalterminal (Ticket #26, Betriebsart „nur Computer“):
             # tty1 (Konsole) geht ueber die Schnittstellen nach aussen.  Nicht in der Auswahl
             # „Rechnerausstattung“ (`ausstattungen()`), sondern ueber die Betriebsart.
             ("p8000-nt", "p8000", None, "Vollgerät, Konsole extern", "k7673"),
             ("p8000-16-nt", "p8000", None, "ohne Winchester, Konsole extern", "k7673"),
             ("p8000-8-nt", "p8000", None, "nur 8-Bit-Teil, Konsole extern", "k7673"),
             # Nur das Terminal: ein Arbeitsplatz, der sich ueber seine serielle Leitung mit dem
             # Rechner eines anderen Programms verbindet (Mehrplatzbetrieb).
             ("p8000-term", "p8000-terminal", None,
              "nur Terminal (Arbeitsplatz, ohne Rechner)", "k7673")),
    modell_kern=(("p8000-ot", (("karte16", "1"), ("wdc", "4.2"), ("terminal", "original"))),
                 ("p8000-16-ot", (("karte16", "1"), ("terminal", "original"))),
                 ("p8000-8-ot", (("karte16", "0"), ("terminal", "original"))),
                 ("p8000-nt", (("karte16", "1"), ("wdc", "4.2"), ("terminal", "none"))),
                 ("p8000-16-nt", (("karte16", "1"), ("terminal", "none"))),
                 ("p8000-8-nt", (("karte16", "0"), ("terminal", "none")))),
    modell_arten=(("p8000-ot", "original"), ("p8000-16-ot", "original"),
                  ("p8000-8-ot", "original"),
                  ("p8000-nt", "keins"), ("p8000-16-nt", "keins"), ("p8000-8-nt", "keins"),
                  ("p8000-term", "einheit")),
    # `p8000-c-ot` (nur kurz im Umlauf, 2026-10-23) ist heute die Bauart `compact` mit Vollgeraet.
    modell_alt=(("p8000", "p8000-ot"), ("p8000-16", "p8000-16-ot"), ("p8000-8", "p8000-8-ot"),
                ("p8000-c-ot", "p8000-ot")),
    bauarten=P8000_BAUARTEN,
    modell_tipp=("Rechnerausstattung: Vollgerät = 8-Bit-Karte, 16-Bit-Karte mit U8001 und "
                 "Winchesterkontroller (WEGA); ohne Winchester = nur UDOS und Monitor; nur 8-Bit-Teil "
                 "= wie die erste Baustufe des Geräts (die Koppelsoftware meldet „Hardware Error in "
                 "Connection“).  Betriebsart: „Computer mit Terminal“ bringt den Rechner samt "
                 "Originalterminal (Z8, Firmware P8T 5.0, Flachtastatur K7673.09) mit; „nur Computer“ "
                 "lässt das Terminal weg und führt die Konsole (tty1) über Einstellungen ▸ "
                 "Schnittstellen nach außen (Telnet/RFC 2217/Datei, z. B. PuTTY oder Tera Term); „nur Terminal“ "
                 "ist der Arbeitsplatz ohne Rechner, verbunden über die serielle Leitung mit einem "
                 "anderen P8000-Emulator.  Ein Wechsel erzeugt die Maschine neu (wie ein Kaltstart)."),
    # ROM-Fassungen und Platinenindex (Entwurf 25 §10.4); jeder Wechsel ist ein Kaltstart.
    # Wo eine Wahl am Modell nichts bewirkt (16-Bit-Karte, WDC), steht das Feld ausgegraut.
    hardware=(
        ("index", "Platinenindex:",
         "Ausgabestand der Karten: beide Index 1 (Voreinstellung P8000, passend zu MON 3.0) oder "
         "8-Bit-Karte Index 3 mit 16-Bit-Karte Index 4 (Voreinstellung P8000 Compact).  Wirkt auf "
         "Rücksetzweg, Kopplung und Laufwerksstecker.",
         (("11", "8-Bit 1 / 16-Bit 1"), ("34", "8-Bit 3 / 16-Bit 4")),
         _RECHNER),
        ("mon8", "MON8 (U880-Monitor):",
         "ROM-Fassung des Monitors der 8-Bit-Karte.",
         (("3.1", "MON8 3.1"), ("3.0", "MON8 3.0")),
         _RECHNER),
        ("mon16", "MON16 (U8000-Monitor):",
         "ROM-Fassung des Monitors der 16-Bit-Karte.",
         (("3.1", "MON16 3.1"), ("3.0", "MON16 3.0"), ("3.3", "MON16 3.3")),
         _MIT16),
        ("dram", "Hauptspeicher (16-Bit):", _p8000_ram.TIPP, _p8000_ram.AUSBAUTEN, _MIT16),
        ("wdc", "WDC-Firmware:",
         "Firmware des Winchesterkontrollers (Z80 mit eigener ROM).  4.2 ist laufwerksunabhängig "
         "(Parametersatz auf der Platte) und die geprüfte Fassung.  4.0.05 und 3.4.05 sind "
         "EXPERIMENTELL: ihr EPROM legt das Laufwerk fest (K5504.50, 1024/5/18), eine Platte "
         "anderer Größe wird abgewiesen, und das Spurformat der 3.x ist noch nicht belegt "
         "(doc/p8000/wdc_firmware.md §12 Nr. 11).",
         (("4.2", "WDC 4.2"), ("4.0.05", "WDC 4.0.05 (experimentell)"),
          ("3.4.05", "WDC 3.4.05 (experimentell)")),
         _MIT_WDC),
        # Uhrenkarte (Entwurf 38): als Gruppe „RTC“ gebaut (settings_widget), Vorgabe siehe hardware_vorgaben.
        (_rtc.SCHLUESSEL_TYP, "RTC:", _rtc.TIPP_TYP, _rtc.TYPEN, _MIT16),
        (_rtc.SCHLUESSEL_VERSATZ, "Zeitversatz:", _rtc.TIPP_VERSATZ, _rtc.VERSAETZE, _MIT16),
        ("platte_par", "Parametersatz der Platte:",
         "Was der WDC auf Zylinder 0 / Kopf 0 / Sektor 1 sieht.  aus (Vorgabe): nur das, was in der "
         "Datei steht — eine unformatierte Platte bleibt unformatiert.  ergänzen: fehlt der "
         "Parametersatz, liefert die Platte einen erzeugten (nur für das WEGA-3.1-Abbild des "
         "AVR-Emulators, 1380/10/18).",
         (("aus", "aus (Vorgabe)"), ("ergaenzen", "ergänzen (WEGA-3.1-AVR-Abbild)")),
         _MIT_WDC),
    ),
    schnittstellen_ports=(("tty0", 5000), ("tty1 CONSOLE", 5001), ("tty2", 5002), ("tty3 PRINTER", 5003),
                          ("tty4", 5004),
                          ("tty5", 5005), ("tty6", 5006), ("tty7", 5007),
                          ("Terminal (XB5)", 5004)),
    # Namen vor Ticket #26 (tty1/tty3 ohne Zusatz, auch mit Steckerangabe) auf die heutigen abbilden.
    alte_schnittstellen=(("tty1", "tty1 CONSOLE"), ("tty3", "tty3 PRINTER"),
                         ("tty0 (X4)", "tty0"), ("tty1 (X5)", "tty1 CONSOLE"), ("tty2 (X6)", "tty2"),
                         ("tty3 (X7)", "tty3 PRINTER"), ("tty4 (X4)", "tty4"), ("tty5 (X5)", "tty5"),
                         ("tty6 (X6)", "tty6"), ("tty7 (X7)", "tty7")),
    terminal_ueberspringen=("tty3 PRINTER",),
    ueber_rechner="des 16-Bit-Arbeitsplatzcomputers <b>EAW P8000</b>",
    andere="a5120",
    weitere=("k8915", "prg710", "pc1715", "mc80"),
)

MC80 = Programmprofil(
    maschine="mc80",
    programm="mc80emu",
    titel="MC80 Emulator",
    rechner="MC80",
    beschreibung="Emulator der Mikrorechner MC80.30, .31, .21 und .22 (VEB Elektronik Gera)",
    konfig_datei="mc80emu.yaml",
    vorgabe_datei="default_config_mc80.yaml",
    # 2,4576 MHz (Mc80Machine::CPU_HZ = Mc80Zve::CPU_HZ).
    nenntakt_hz=2_457_600,
    nenntakt_text="2,4576 MHz",
    tastatur="mc80",
    modellwahl=True,
    # Es gibt nur EINEN MC80.3x: .30 und .31 melden sich beide als „mc 80.30.“ (gleiches ROM);
    # die EPROM-Segmente 10H/20H gehoeren zur Ausstattung.  Alte Schluessel -> mc80.
    modelle=(("mc80", "mc80", None, "MC80.30", "mc80"),
             # MC80.2x (AP M11/M12): eigene Klasse, Bild 528 × 256 (Oszilloskop-Darstellung),
             # Matrixtastatur an der DPL, Kassette (MBI) fest eingebaut.  .21 und .22 sind im
             # Kern gleich (die verschiedenen PFS-Saetze passen nicht zum BSYS, Merkposten Nr. 30).
             ("mc80-21", "mc80-21", None, "MC80.21 (Oszilloskop-Bild, BSYS)", "mc80-2x"),
             ("mc80-22", "mc80-22", None, "MC80.22 (Oszilloskop-Bild, BSYS)", "mc80-2x")),
    modell_alt=(("mc80-31", "mc80"), ("mc80-33", "mc80")),
    hardware=(
        ("spe", "Speichererweiterung:",
         "Zahl der Speicherkarten SPE 2: die erste trägt ROM und RAM-Segment 01H, eine zweite "
         "nur RAM (Segment 02H).  Ein Wechsel startet die Maschine kalt.",
         (("1", "eine SPE 2"), ("2", "zwei SPE 2")),
         ("mc80",)),
        ("pcmc", "PCMC-Erweiterung:",
         "Das EPROM „mit PCMC-Erweiterung“ auf 2800H (3. Fassung der SPE 2): im EGOS gibt es dann "
         "das Programm PCMC (Datenaustausch PC ↔ MC80 über die IFSS).  Die Gegenstelle am PC "
         "schaltet *Maschine ▸ PCMC-Gegenstelle* ein.  Ein Wechsel startet die Maschine kalt.",
         (("0", "ohne"), ("1", "mit PCMC-EPROM (2800H)")),
         ("mc80",)),
    ),
    modell_tipp=("MC80.30 (EGOS, Grafikbild) oder MC80.21/.22 "
                 "(Mikrorechner mit Oszilloskop-Bild und Betriebssystem BSYS).  "
                 "Ein Wechsel erzeugt die Maschine neu (wie ein Kaltstart)."),
    eigene_aktionen=("speicherabzug_laden",),
    laufwerke=False,
    # Lochstreifen K6022 (E0H–E7H) kollidiert mit dem EPROM-Programmierer E0H–EFH; die RAF
    # (88H/89H) liegt im E/A-Bereich der ZVE (80H–8FH) [?].  Die Kassette ist fest eingebaut
    # (.30: K5020 an 30H mit EINEM Laufwerk, 2x: MBI) — kein Kaestchen.
    ptape_wahl=False,
    tape_wahl=False,
    raf_wahl=False,
    erweiterungskarten=False,       # MC80: keine GIDE (ausdruecklich, Entwurf 50)
    ueber_rechner="der Mikrorechner <b>MC80.30/21/22</b> des VEB Elektronik Gera",
    andere="a5120",
    weitere=("k8915", "prg710", "pc1715", "p8000"),
)

#: Alle Profile nach Name (Schluessel = Maschinenname).
PROFILE = {p.maschine: p for p in (A5120, K8915, PRG710, PC1715, P8000, MC80)}

#: Das Profil ohne Angabe — aeltere Starter, Tests, ``app/main.py`` ohne Schalter.
VORGABE = A5120


def profil(name: str = "") -> Programmprofil:
    """Profil zu einem Maschinennamen (``""`` = Vorgabe A5120).

    Raises:
        ValueError: bei einem unbekannten Namen — mit den bekannten im Text.
    """
    if not name:
        return VORGABE
    try:
        return PROFILE[name.lower()]
    except KeyError:
        raise ValueError(f"unbekannte Maschine {name!r} "
                         f"(bekannt: {', '.join(PROFILE)})") from None
