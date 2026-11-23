#!/usr/bin/env python3
"""Erzeugt data/drucker_roms.yaml (Entwurf 49 §12, WP9) - EINMALWERKZEUG, nicht Laufzeit.

Die YAML traegt die ROM-Daten selbst als Intel-HEX (16 Byte je Zeile, Adresse ab 0000H, Endsatz :00000001FF);
Eintraege mit denselben Daten (IFSS-Varianten) verweisen per `daten_von` auf den ersten.  Quellen der Daten:
die Abzuege unter doc/EPROMS (die .bin bleiben Herkunftsbeleg).  K6316-Saetze = fuenf Einzelchips I1-I5 / V1-V5
lueckenlos hintereinander.

Aufruf (Metadaten aus einer bestehenden Katalogfassung, z. B. dem Stand vor WP9):
    git show 30f5fafb:data/drucker_roms.yaml > alt.yaml          # Eintraege mit `datei:` und `md5:`
    python3 tools/drucker_roms_bauen.py --meta alt.yaml [--ausgabe data/drucker_roms.yaml]
Ohne --meta liest das Skript die vorhandene data/drucker_roms.yaml NICHT (sie traegt keine `datei` mehr);
Aenderungen am Katalog macht man danach direkt in der YAML (Texteditor) - das Skript ist nur der Erstbau.
Die Herkunftspruefung (YAML byteweise gegen die .bin) macht tests/python/test_drucker_rom_katalog.py.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
EPROMS = ROOT / "doc" / "EPROMS"
ZEILE = 16

#: zusammengesetzte K6316-Saetze: Katalogdatei (alt) -> Chips in Reihenfolge
K6316_SAETZE = {
    "K6316/k6316_ifss.rom": [f"K6316/ifss/I{i}.BIN" for i in range(1, 6)],
    "K6316/k6316_v24.rom": [f"K6316/v24/V{i}.BIN" for i in range(1, 6)],
}


def quelle_bytes(datei: str) -> bytes:
    """Die Bytes eines alten `datei:`-Eintrags aus den Abzuegen (K6316: fuenf Einzelchips)."""
    if datei in K6316_SAETZE:
        return b"".join((EPROMS / c).read_bytes() for c in K6316_SAETZE[datei])
    return (EPROMS / datei).read_bytes()


def intel_hex(daten: bytes) -> str:
    """Intel-HEX-Text: Datensaetze zu je 16 Byte, Adresse ab 0000H (max. 64 KiB), Endsatz :00000001FF."""
    if len(daten) > 0x10000:
        raise ValueError("mehr als 64 KiB")
    zeilen = []
    for a in range(0, len(daten), ZEILE):
        teil = daten[a:a + ZEILE]
        rec = bytes([len(teil), a >> 8, a & 0xFF, 0]) + teil
        zeilen.append(":" + (rec + bytes([(-sum(rec)) & 0xFF])).hex().upper())
    zeilen.append(":00000001FF")
    return "\n".join(zeilen)


def vorspann_kommentare(text: str) -> dict:
    """Kommentarzeilen unmittelbar vor `- schluessel: X` der alten Fassung -> {X: [Zeilen]}."""
    res, puffer = {}, []
    for z in text.splitlines():
        s = z.strip()
        if s.startswith("#"):
            puffer.append(s)
            continue
        m = re.match(r"- schluessel:\s*(\S+)", s)
        if m and z.startswith("  - "):
            res[m.group(1)] = puffer
        if s:
            puffer = [] if not m else puffer
            if m:
                puffer = []
    return res


def q(s: str) -> str:
    return json.dumps(s, ensure_ascii=False)


KOPF = """\
# Katalog der EPROM-Saetze der Nadeldrucker (Entwurf 49 §12, WP9, Merkposten drucker.md Nr. 38).
# EINE Datei: Metadaten UND ROM-Daten (Intel-HEX).  Gelesen vom Kern (core/machines/printer/drucker_rom_katalog.*);
# Suchpfad: Umgebung K1520_PRINTER_ROMS -> <Modul>/../share/k1520emu/ -> data/.  Erzeugt mit tools/drucker_roms_bauen.py
# (Einmalwerkzeug); danach darf man sie mit einem Texteditor aendern - die Zeilenpruefsumme jeder HEX-Zeile ist die Pruefung.
#
# schluessel      eindeutig im ganzen Katalog (technischer Name, a-z 0-9 _ . -)
# typ             sd1157 | k6316-ifss | k6316-v24 | k6313 | k6313-ifss | k6311 | k6311-ifss | k6314 | k6314-ifss (= Typschluessel der Oberflaeche)
# titel, pgm      Anzeige / Etikett-Programmstand
# schnittstellen  Liste aus ifss, v24
# guete           ok | unvollstaendig | defekt | unbekannt
# vorgabe         genau ein Eintrag je typ ist die Vorgabe
# aliases         alte Schluessel (Konfigurationen, rom=repariert); nie entfernen
# groesse         Bytes der Daten (der Leser vergleicht; SD 1157: 10624 = 0000H-297FH; K6316/K6313/K6311 kurz: 10240; K6313 lang: 16384; K6311: auch 8192)
# daten           Intel-HEX, 16 Byte je Zeile, Adresse ab 0000H, Endsatz :00000001FF
# herkunft        Abzuege unter doc/EPROMS (relativ; bei mehreren lueckenlos hintereinander) - nur Beleg, KEINE Laufzeitquelle;
#                 ein Waechter vergleicht die Daten byteweise damit (nur im Quellbaum)
# daten_von       statt `daten`: Schluessel des Eintrags, dessen Daten dieser mitbenutzt (IFSS-Varianten)
version: 1
eintraege:
"""


def bauen(meta_text: str) -> str:
    meta = yaml.safe_load(meta_text)
    komm = vorspann_kommentare(meta_text)
    out = [KOPF.rstrip("\n")]
    besitzer: dict[str, str] = {}   # Quelle -> Schluessel mit Daten
    for e in meta["eintraege"]:
        k = e["schluessel"]
        for z in komm.get(k, []):
            out.append("  " + z)
        roh = quelle_bytes(e["datei"])
        if len(roh) != e["groesse"]:
            raise SystemExit(f"{k}: {len(roh)} Bytes, Metadaten {e['groesse']}")
        out.append(f"  - schluessel: {k}")
        out.append(f"    typ: {e['typ']}")
        out.append(f"    titel: {q(e['titel'])}")
        out.append(f"    pgm: {q(e.get('pgm', ''))}")
        out.append(f"    schnittstellen: [{', '.join(e.get('schnittstellen', []))}]")
        out.append(f"    zeichensatz: {q(e.get('zeichensatz', ''))}")
        out.append(f"    guete: {e['guete']}")
        out.append(f"    vorgabe: {'true' if e['vorgabe'] else 'false'}")
        out.append(f"    aliases: [{', '.join(e.get('aliases', []))}]")
        out.append(f"    groesse: {e['groesse']}")
        out.append(f"    hinweis: {q(e.get('hinweis', ''))}")
        if e["datei"] in besitzer:
            out.append(f"    daten_von: {besitzer[e['datei']]}")
        else:
            besitzer[e["datei"]] = k
            quelle = K6316_SAETZE.get(e["datei"], [e["datei"]])
            out.append(f"    herkunft: [{', '.join(quelle)}]")
            out.append("    daten: |")
            out.extend("      " + z for z in intel_hex(roh).split("\n"))
    return "\n".join(out) + "\n"


#: K6314 (WP11, Entwurf 49 §13): Eintraege, die zu einem bestehenden Katalog HINZUKOMMEN (--k6314-anhaengen).  (Datei unter doc/EPROMS/K6314, Schluessel, Etikett,
#: Zeichensatz, Hinweis); je Eintrag ein V.24-Satz (typ k6314) und ein IFSS-Satz (typ k6314-ifss, daten_von).  Nur Abzuege, die im Emulator laufen
#: (tests/integration/test_k6314.cpp); die Vorgabe ist die EPSON-Fassung 4.35-3-80/09 (Gegenstueck zum K6313-Vorgabeabzug 3.35-3-80/13).
K6314_EINTRAEGE = [
    ("43538009", "4.35-3-80/09 V24/CL/CEN EPS INT.", "im ROM (EPSON, international)", True,
     "Vorgabe.  Breitversion (136 Zeichen je Zeile in Pica); EPSON-Fassung, 6862 Byte Unterschied zu 4.35-3-80/08.  Fuenf EPROMs zu 2 KiB, Platine 05-260-6305-7."),
    ("43538008", "4.35-3-80/08 HCD 132 V24/CL/CEN INT.", "im ROM (international)", False,
     "Selbsttest und Text Punkt fuer Punkt gegen das ROM geprueft.  Zeilenbreite 136 Zeichen (Etikett 'HCD 132' = Hard-Copy-Geraet, Breitversion)."),
    ("43538007", "4.35-3-80/07 HCD 132 V24/CL/CEN INT.", "im ROM (international)", False, "5 Byte Unterschied zu 4.35-3-80/08; Selbsttest geprueft."),
    ("43538006", "4.35-3-80/06 HCD 132 V24/CL/CEN INT.", "im ROM (international)", False, "3 Byte Unterschied zu 4.35-3-80/07; Selbsttest geprueft."),
    ("43538508", "4.35-3-85/08 V24/CL/CEN EPS INT./1715", "im ROM (EPSON, international/1715)", False, "Zusatz 1715 wie 3.35-3-85/13; Selbsttest und Text geprueft."),
    ("43530806", "4.35-3-08/06 HCD 132 V24/CL/CEN US ASCII/KYR 0", "im ROM (US ASCII/Kyrillisch)", False, "Selbsttest und Text geprueft."),
    ("63538500", "6.35-3-85/00 V24/CL/CEN EPS INT./1715 (neue Platine)", "im ROM (EPSON, international/1715)", False,
     "Neue Platine: wie 5.35-3-85/00 (K6313) schlaegt die Firmware beim Anlauf zweimal an, die erste Zeile traegt Fremdpunkte (Merkposten Nr. 37 (d), /PC-Polaritaet nicht nachgebildet); ab der zweiten Zeile stimmt der Selbsttest Punkt fuer Punkt."),
    ("40835008", "4.08-3-50/08 ISO V24/IFSS/IFSP, inkl. Pruefprogramme", "im ROM (ISO)", False,
     "16 KiB (ein 27128), Speicherplan lang (RAM F000H).  Selbsttest und Text geprueft; Pruefprogramme ab 2800H nicht gefahren; der IFSP-Weg fehlt im Kern."),
    ("4b834000", "4.B8-3-40/00 V24/CL/IFSP ISO US ASCII", "im ROM (ISO, US ASCII)", False,
     "ISO-Fassung; Selbsttest und Text geprueft.  Block 1800H-1FFFH zu 54 % Null (wie 3.B8-3-40/00 des K6313) [?]; der IFSP-Weg fehlt im Kern."),
    ("4b834001", "4.B8-3-40/01 V24/CL/IFSP ISO US ASCII", "im ROM (ISO, US ASCII)", False, "ISO-Fassung; Selbsttest und Text geprueft; der IFSP-Weg fehlt im Kern."),
]


def k6314_text(vorhandene: str) -> str:
    """YAML-Text der K6314-Eintraege (V.24 mit Daten, IFSS mit `daten_von`); leer, wenn `k6314-` schon im Katalog steht."""
    if "typ: k6314" in vorhandene:
        return ""
    out = ["  # K6314 (WP11): Breitversion des K6313, dieselbe Karte; Abzuege aus doc/EPROMS/K6314 (README dort, firmware_diff.md §9)."]
    for datei, titel, zs, vorgabe, hinweis in K6314_EINTRAEGE:
        roh = (EPROMS / "K6314" / f"{datei}.bin").read_bytes()
        pgm = titel.split()[0]
        kenn = roh[len(roh) - 8:].decode("ascii")
        for typ, schnitt in (("k6314", "v24"), ("k6314-ifss", "ifss")):
            schluessel = f"{typ}-{datei}"
            out.append(f"  - schluessel: {schluessel}")
            out.append(f"    typ: {typ}")
            out.append(f"    titel: {q(titel)}")
            out.append(f"    pgm: {q(f'{pgm}, Kennung {kenn}')}")
            out.append(f"    schnittstellen: [{schnitt}]")
            out.append(f"    zeichensatz: {q(zs)}")
            out.append("    guete: ok")
            out.append(f"    vorgabe: {'true' if vorgabe else 'false'}")
            out.append("    aliases: []")
            out.append(f"    groesse: {len(roh)}")
            zusatz = "  Stromschleife (CL) laut Etikett; die Daten laufen wie am V.24 ueber SIO-Kanal A (Merkposten Nr. 36)." if typ == "k6314-ifss" else ""
            out.append(f"    hinweis: {q(('Vorgabe.  ' if vorgabe else '') + hinweis.replace('Vorgabe.  ', '') + zusatz)}")
            if typ == "k6314":
                out.append(f"    herkunft: [K6314/{datei}.bin]")
                out.append("    daten: |")
                out.extend("      " + z for z in intel_hex(roh).split("\n"))
            else:
                out.append(f"    daten_von: k6314-{datei}")
    return "\n".join(out) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--meta", help="alte Katalogfassung mit `datei:`")
    ap.add_argument("--k6314-anhaengen", action="store_true",
                    help="WP11: die K6314-Eintraege an die vorhandene --ausgabe-Datei anhaengen (nur, wenn noch keine da sind)")
    ap.add_argument("--ausgabe", default=str(ROOT / "data" / "drucker_roms.yaml"))
    a = ap.parse_args()
    if a.k6314_anhaengen:
        ziel = Path(a.ausgabe)
        text = ziel.read_text(encoding="utf-8")
        neu = k6314_text(text)
        if neu:
            ziel.write_text(text + neu, encoding="utf-8")
        return 0
    if not a.meta:
        ap.error("--meta fehlt")
    text = Path(a.meta).read_text(encoding="utf-8")
    Path(a.ausgabe).write_text(bauen(text), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
