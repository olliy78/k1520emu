#!/usr/bin/env python3
"""Baut data/drucker_roms.yaml im Schema Grundgeraet + Interface-Kassette + Speicherkassette (Entwurf 49 §14, WP12).

EINMALWERKZEUG, nicht Laufzeit: Es wandelt die Katalogfassung VOR dem Umbau (Schema mit `typ:`, je Interface ein eigener
Eintrag, Stand Commit b3a5aaf2) in die neue um.  Danach pflegt man die YAML mit einem Texteditor; die Zeilenpruefsumme der
Intel-HEX-Daten und der Waechter `py_drucker_rom_katalog` (Herkunft byteweise gegen doc/EPROMS) halten sie zusammen.

Aufruf:
    git show b3a5aaf2:data/drucker_roms.yaml > alt.yaml
    python3 tools/drucker_roms_bauen.py --alt alt.yaml [--ausgabe data/drucker_roms.yaml]

Umbau je alter Eintrag (`typ` -> Grundgeraet + Interface):
    sd1157 -> sd1157, Interfaces aus `schnittstellen` (Schalterblock waehlt)     k6316-ifss -> k6316, ifss     k6316-v24 -> k6316, v24
    k6313|k6311|k6314 -> v24      k6313-ifss|k6311-ifss|k6314-ifss -> ifss
Ein IFSS-Eintrag mit `daten_von: <V.24-Eintrag>` wird NICHT mehr einzeln gefuehrt: der V.24-Eintrag bekommt `ifss` in
`interfaces` (die Abzuege laufen an beiden Kassetten gleich, WP11-Befund); ein IFSS-Eintrag mit eigenen Daten (K6311 13325212)
bleibt ein eigener Eintrag nur fuer `ifss`.  `vorgabe` ist eine Liste der Interfaces, fuer die der Eintrag die Vorgabe ist.
Aliase entfallen (keine Rueckwaertskompatibilitaet).  Die Speicherkassette wird aus der Abzugsgroesse und den Platinenangaben
der READMEs unter doc/EPROMS abgeleitet.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent

GERAETE = {"sd1157": "sd1157", "k6316-ifss": "k6316", "k6316-v24": "k6316", "k6313": "k6313", "k6313-ifss": "k6313",
           "k6311": "k6311", "k6311-ifss": "k6311", "k6314": "k6314", "k6314-ifss": "k6314"}
INTERFACE = {"k6316-ifss": "ifss", "k6316-v24": "v24", "k6313": "v24", "k6313-ifss": "ifss", "k6311": "v24", "k6311-ifss": "ifss",
             "k6314": "v24", "k6314-ifss": "ifss"}
#: Reihenfolge der Interfaces in der Datei (wie in der Oberflaeche: V.24 vor IFSS)
REIHE = ("v24", "ifss")

#: Abzuege auf der neuen Platine 05-260-6305-7 (README unter doc/EPROMS/K6313|K6314); alle anderen 10-KiB-Abzuege: 05-260-6111-0
NEUE_PLATINE = ("53538500", "43538009", "63538500")


def q(s: str) -> str:
    return json.dumps(s, ensure_ascii=False)


def speicherkassette(e: dict, geraet: str) -> dict:
    """Bezeichnung/Platine/RAM der Speicherkassette, abgeleitet aus Groesse und Gerat (nur Belegtes, sonst leer)."""
    g, k = e["groesse"], e["schluessel"]
    if geraet == "sd1157":
        return {"bezeichnung": "EPROM-Satz im Grundgeraet (0000H-297FH)", "platine": "", "ram": ""}
    if geraet == "k6316":
        return {"bezeichnung": "5 x 2 KiB EPROM (Satz im Schnittstellenmodul)", "platine": "", "ram": ""}
    if g == 16384:
        return {"bezeichnung": "16 KiB (ein 27128)", "platine": "SDM 80-5 (10-260-6316-x)", "ram": "2 KiB ab F000H"}
    if g == 8192:
        return {"bezeichnung": "8 KiB (4 x 2 KiB EPROM)", "platine": "05-260-6111-0 / BIMAR 6312", "ram": ""}
    platine = "05-260-6305-7" if any(n in k for n in NEUE_PLATINE) else "05-260-6111-0 / BIMAR 6312"
    return {"bezeichnung": "10 KiB (5 x 2 KiB EPROM)", "platine": platine, "ram": "1 KiB ab 3000H und 1 KiB ab 3800H"}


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
        puffer = []
    return res


def datenblock(roh: str) -> list:
    return ["      " + z for z in roh.splitlines() if z.strip()]


KOPF = """\
# Katalog der EPROM-Saetze der Nadeldrucker (Entwurf 49 §12/§14, WP9/WP12, Merkposten drucker.md Nr. 38/45).
# EINE Datei: Metadaten UND ROM-Daten (Intel-HEX).  Gelesen vom Kern (core/machines/printer/drucker_rom_katalog.*);
# Suchpfad: Umgebung K1520_PRINTER_ROMS -> <Modul>/../share/k1520emu/ -> data/.  Erzeugt mit tools/drucker_roms_bauen.py
# (Einmalwerkzeug); danach darf man sie mit einem Texteditor aendern - die Zeilenpruefsumme jeder HEX-Zeile ist die Pruefung.
#
# Ein Drucker besteht aus DREI Teilen: Grundgeraet + Interface-Kassette + Speicherkassette.  Ein Eintrag ist ein EPROM-Satz
# (= der Inhalt einer Speicherkassette) und sagt, in welchem Grundgeraet und an welchen Interface-Kassetten er laeuft.
#
# schluessel      eindeutig im ganzen Katalog (technischer Name, a-z 0-9 _ . -)
# grundgeraet     sd1157 | k6316 | k6313 | k6314 | k6311   (K6312 gibt es nicht: kein Abzug)
# interfaces      Liste der Interface-Kassetten, an denen der Abzug LAEUFT (gemessen, nicht nach dem Etikett): v24 | ifss.
#                 Beim SD 1157 ist das Interface der Schalterblock, beim K6316 das Schnittstellenmodul.
# titel, pgm      Anzeige / Etikett-Programmstand
# speicherkassette  { bezeichnung, platine, ram }: Aufbau der Speicherkassette (EPROM-Satz + Zusatz-RAM); leer = nicht belegt
# zeichensatz     Anzeige
# guete           ok | unvollstaendig | defekt | unbekannt
# vorgabe         Liste der Interfaces, fuer die dieser Eintrag die Vorgabe ist; genau EIN Eintrag je (grundgeraet, interface)
# groesse         Bytes der Daten (der Leser vergleicht; SD 1157: 10624 = 0000H-297FH; K6316/K6313/K6314/K6311 kurz: 10240;
#                 lang: 16384; K6311: auch 8192)
# daten           Intel-HEX, 16 Byte je Zeile, Adresse ab 0000H, Endsatz :00000001FF
# herkunft        Abzuege unter doc/EPROMS (relativ; bei mehreren lueckenlos hintereinander) - nur Beleg, KEINE Laufzeitquelle;
#                 ein Waechter vergleicht die Daten byteweise damit (nur im Quellbaum)
# daten_von       statt `daten`: Schluessel des Eintrags, dessen Daten dieser mitbenutzt (nur wo Daten wirklich geteilt werden)
version: 2
eintraege:
"""


def umbauen(alt_text: str) -> str:
    alt = yaml.safe_load(alt_text)
    komm = vorspann_kommentare(alt_text)
    nach_schluessel = {e["schluessel"]: e for e in alt["eintraege"]}
    # Eintraege, die in einen anderen aufgehen: IFSS mit daten_von auf einen V.24-Eintrag des gleichen Geraets
    aufgegangen: dict = {}
    for e in alt["eintraege"]:
        von = e.get("daten_von")
        if von and e["typ"].endswith("-ifss") and e["typ"] != "k6316-ifss" and GERAETE[nach_schluessel[von]["typ"]] == GERAETE[e["typ"]]:
            aufgegangen[e["schluessel"]] = von
    out = [KOPF.rstrip("\n")]
    for e in alt["eintraege"]:
        k = e["schluessel"]
        if k in aufgegangen:
            continue
        geraet = GERAETE[e["typ"]]
        if e["typ"] == "sd1157":
            interfaces = list(e["schnittstellen"])
        else:
            interfaces = [INTERFACE[e["typ"]]]
        vorgabe = [i for i in interfaces if e["vorgabe"]]
        hinweis = e.get("hinweis", "")
        for x in alt["eintraege"]:
            if aufgegangen.get(x["schluessel"]) == k:
                interfaces.append(INTERFACE[x["typ"]])
                if x["vorgabe"]:
                    vorgabe.append(INTERFACE[x["typ"]])
                ifss_hinweis = x.get("hinweis", "")
                # Der IFSS-Hinweis ergaenzt den V.24-Hinweis (Merkposten Nr. 36), soweit er etwas Eigenes sagt.
                eigen = [s for s in re.split(r"(?<=\.)\s+", ifss_hinweis) if "Stromschleife" in s or "IFSS" in s]
                if eigen:
                    hinweis += "  IFSS: " + " ".join(eigen)
        hinweis = hinweis.replace("Vorgabe.  ", "")
        hinweis = re.sub(r"\s*V\.24-Kassette; die IFSS-Kassette steht unter dem Typ K6313 \(IFSS\)\.", " V.24-Kassette und IFSS-Kassette.", hinweis)
        interfaces = [i for i in REIHE if i in interfaces]
        vorgabe = [i for i in REIHE if i in vorgabe]
        for z in komm.get(k, []):
            out.append("  " + z)
        neu_schluessel = k.replace("-ifss-", "-") if e["typ"].endswith("-ifss") and e["typ"] != "k6316-ifss" else k
        sp = speicherkassette({**e, "schluessel": neu_schluessel}, geraet)
        out.append(f"  - schluessel: {neu_schluessel}")
        out.append(f"    grundgeraet: {geraet}")
        out.append(f"    interfaces: [{', '.join(interfaces)}]")
        out.append(f"    titel: {q(e['titel'])}")
        out.append(f"    pgm: {q(e.get('pgm', ''))}")
        out.append(f"    speicherkassette: {{ bezeichnung: {q(sp['bezeichnung'])}, platine: {q(sp['platine'])}, ram: {q(sp['ram'])} }}")
        out.append(f"    zeichensatz: {q(e.get('zeichensatz', ''))}")
        out.append(f"    guete: {e['guete']}")
        out.append(f"    vorgabe: [{', '.join(vorgabe)}]")
        out.append(f"    groesse: {e['groesse']}")
        out.append(f"    hinweis: {q(hinweis)}")
        if e.get("daten_von"):
            out.append(f"    daten_von: {e['daten_von']}")
        else:
            out.append(f"    herkunft: [{', '.join(e['herkunft'])}]")
            out.append("    daten: |")
            out.extend(datenblock(e["daten"]))
    return "\n".join(out) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--alt", required=True, help="Katalogfassung vor WP12 (git show b3a5aaf2:data/drucker_roms.yaml)")
    ap.add_argument("--ausgabe", default=str(ROOT / "data" / "drucker_roms.yaml"))
    a = ap.parse_args()
    Path(a.ausgabe).write_text(umbauen(Path(a.alt).read_text(encoding="utf-8")), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
