#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
disketten_beigaben.py  -  eigene CP/M-Programme auf die Bootdisketten in disks/ bringen
=====================================================================================

Die Arbeitsdisketten in ``disks/`` (und damit die Beispieldisketten des Pakets,
``packaging/build_payload.sh``) tragen die eigenen Programme, damit sie am
Emulator wie am Geraet ohne eigenen Kopierschritt bereitstehen:

  SERTEST.COM   tools/sertest/   A5120 (CP/A) und K8915 (SCPX 8915)
  ROMREAD.COM   tools/romread/   A5120 — liest das Boot-EPROM der ZRE (BS-PIO 0AH)
  EM256ADR.COM  tools/em256/     A5120.16 — Pruefprogramme der EM064/EM256
  EM16ABL.COM   tools/em256/
  EM256FUL.COM  tools/em256/
  PCTEST.COM    tests/fixtures/cpm/  PC 1715 — Werkstest von Robotron (kein eigener Quelltext;
                Fassung aus SOFT1715.img, die Workbench-Fassung V 0.1 ist beschaedigt)
  RAFCPM.COM    doc/raf512/      RAM-Floppy RAF (Entwurf 22): Original-Treiber, Laufwerk M:
  RAF512.COM    doc/raf512/      dieselbe Karte, DKt-Fassung 2008, Laufwerk P: (alle drei Maschinen)
  KMBGTEST.COM  tools/kassette/kmbgtest/  A5120 SCPX 1.7 — Kassette K5020 ueber die Robotron-Bibliothek
  KMBG.REL      doc/kassette/fex/   die Bibliothek selbst (zum Binden eigener Programme, M80/LINKMT);
                CP/A und SCPX haben keinen Kassettentreiber im BIOS (doc/a5120_alt/bcu.md §10)
  AUPTEST.COM   tools/auptest/   A5120/K8924 — AUP 062-8531 Tastaturteil (E/A 40H-43H, N10c)
  AUPTSIO.COM   tools/auptest/   dieselbe Karte, Sonderschnittstelle CTC/SIO B0H-B7H (N10d)
  K3521TST.COM  tools/k3521tst/  A5120/K8924 — Pruefprogramm K3521.30: Speichertest und Editor (N10i)
  GIDE/UHR/USB/Netz  tools/gide/  Gast-Software der Hardwareoptionen (GIDEHP90/GIDN90, UHR, UTools, CPMNET/TFTP) je Rechner;
                Zusammenstellung in tools/gide/karten.py (Waechter ``cli_karten_beigaben``), Herkunft in tools/gide/README.md
  KERMIT.COM    tools/kermit80/  Kermit-80 4.11, je Rechner eine Ueberlagerung (KERMIT80): A5120 (CP/A, SCPX),
                K8915, PC 1715 (SCP 1715, CP/A 1715), PC 1715W (SCP 3.0), PRG 710/710-1 (SCPX) und P8000 (OS/M) — Beigabe
                zum Ausprobieren der V.24-Schnittstelle

Ausserdem legt ``ORDNER`` die Unterordner aller Abbilder in ``disks/`` fest, auch der Abbilder,
die kein CP/M-Bauskript erzeugt: BCU 880 (tools/bcu_a5120/build.py, Waechter ``cli_bcu_a5120``:
zwei Disketten aus den Belegen doc/a5120_alt/bcu/, die formatierte BCU-Kassette und das
Demo-Bootband ``bandtest_boot.k52``).

Nach jedem Neubau einer .com muessen diese Kopien nachgezogen werden — sonst
liefert das Paket eine alte Fassung aus.  Ebenso die Prueflinge der Tests unter
``tests/fixtures/cpm/`` (EM*.COM) und ``tests/fixtures/raf/`` (RAF*.COM), die
bytegleich bleiben muessen.

Aufruf:
  python3 tools/disketten_beigaben.py --tool <k1520disktool>            # aufspielen
  python3 tools/disketten_beigaben.py --tool <k1520disktool> --check    # nur vergleichen

``--check`` ist der Waechter ``cli_beigaben_auf_den_disketten``: Exit 1, wenn eine
Diskette ein Programm nicht oder in anderer Fassung traegt oder ein Pruefling abweicht.
"""

import argparse
import filecmp
import os
import shutil
import subprocess
import sys
import tempfile

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TOOLS)
FIXTURES = os.path.join(REPO, 'tests', 'fixtures', 'cpm')
RAF = os.path.join(REPO, 'doc', 'raf512')
RAF_FIXTURES = os.path.join(REPO, 'tests', 'fixtures', 'raf')

# Name auf der Diskette (8.3, CP/A erwartet Grossbuchstaben) -> eingecheckte .com
PROGRAMME = {
    'SERTEST.COM':  os.path.join(TOOLS, 'sertest', 'sertest.com'),
    'ROMREAD.COM':  os.path.join(TOOLS, 'romread', 'romread.com'),
    'EM256ADR.COM': os.path.join(TOOLS, 'em256', 'em256adr.com'),
    'EM16ABL.COM':  os.path.join(TOOLS, 'em256', 'em16abl.com'),
    'EM256FUL.COM': os.path.join(TOOLS, 'em256', 'em256ful.com'),
    'PCTEST.COM':   os.path.join(FIXTURES, 'PCTEST.COM'),
    'RAFCPM.COM':   os.path.join(RAF, 'RAFCPM.COM'),
    'RAF512.COM':   os.path.join(RAF, 'RAF512.COM'),
    'LBREAD.COM':   os.path.join(TOOLS, 'lochband', 'lbread.com'),
    'LBPUNCH.COM':  os.path.join(TOOLS, 'lochband', 'lbpunch.com'),
    'KMBGTEST.COM': os.path.join(TOOLS, 'kassette', 'kmbgtest', 'kmbgtest.com'),
    'KMBG.REL':     os.path.join(REPO, 'doc', 'kassette', 'fex', 'KMBG.REL'),
    'AUPTEST.COM':  os.path.join(TOOLS, 'auptest', 'auptest.com'),
    'AUPTSIO.COM':  os.path.join(TOOLS, 'auptest', 'auptsio.com'),
    'K3521TST.COM': os.path.join(TOOLS, 'k3521tst', 'k3521tst.com'),
}
# Kermit-80 (CP/M-Kermit) als Beigabe zum Ausprobieren der V.24-Schnittstelle: je Rechner eine eigene
# Ueberlagerung (Anschluss und Zeitgeber, tools/kermit80/bau.py), auf der Diskette immer KERMIT.COM.
KERMIT80 = {r: os.path.join(TOOLS, 'kermit80', f'kermit_{r}.com') for r in ('a5120', 'k8915', 'pc1715', 'pc1715w', 'prg710', 'p8000')}
LOCHBAND = ['LBREAD.COM', 'LBPUNCH.COM']   # K6022/SIF1000 auf E0H-E7H; A5120, K8915, PRG (SCPX und CP/A getestet)
PC1715 = ['PCTEST.COM']      # SERTEST V0.2 kennt den 1715, steht aber nur auf der CP/A-Systemdiskette (tools/cpa_pc1715); LB* nur mechanisch
A5120 = [n for n in PROGRAMME if n not in PC1715]
RAF_TREIBER = ['RAFCPM.COM', 'RAF512.COM']   # E/A 88H/89H — an allen drei Maschinen
K8915 = ['SERTEST.COM', *RAF_TREIBER, *LOCHBAND]        # ROMREAD/EM* sprechen A5120-Hardware an
PRG710_1 = RAF_TREIBER + LOCHBAND                       # SCPX 1.7: RAF512 im Gast nachgewiesen (AP-R5)

# Bootdisketten und was sie tragen.  SCPX 1526 am A5120 ist nicht geprueft und
# fehlt deshalb.
# Die Systemdisketten werden von ihren Bauskripten (tools/cpa_*, tools/scp*) gebaut und tragen die Beigaben
# selbst; hier bleibt nur die Liste der Programme (PROGRAMME) und der Pruefling-Vergleich (KOPIEN).
DISKETTEN = {}

# Prueflinge der Tests, die dieselbe Fassung tragen muessen.
KOPIEN = {
    os.path.join(FIXTURES, 'em256adr.com'): PROGRAMME['EM256ADR.COM'],
    os.path.join(FIXTURES, 'em16abl.com'): PROGRAMME['EM16ABL.COM'],
    os.path.join(FIXTURES, 'em256ful.com'): PROGRAMME['EM256FUL.COM'],
    os.path.join(RAF_FIXTURES, 'RAFCPM.COM'): PROGRAMME['RAFCPM.COM'],
    os.path.join(RAF_FIXTURES, 'RAF512.COM'): PROGRAMME['RAF512.COM'],
}


def tool(disktool, *args):
    # disktool = Befehlszeile als Liste (Emulator wie `wine` + Programm)
    return subprocess.run([*disktool, *args], capture_output=True, text=True,
                          errors='replace')


def lies(disktool, abbild, name, tmp):
    """Datei @p name von der Diskette holen; None, wenn sie keine traegt."""
    ziel = os.path.join(tmp, 'get', os.path.basename(abbild))
    shutil.rmtree(ziel, ignore_errors=True)   # sonst faende man die alte Fassung
    tool(disktool, 'get', abbild, name, '--to', ziel)
    for wurzel, _, dateien in os.walk(ziel):
        for d in dateien:
            if d.upper() == name:
                with open(os.path.join(wurzel, d), 'rb') as f:
                    return f.read()
    return None


#: Unterordner von ``disks/`` je Diskette (Schema ``<maschine>_<system>``, wie ``p8000_wega30``).
#: EINE Wahrheit fuer Bauskripte und Waechter; Bootabbilder liegen in ``data/bootsektoren/``.
ORDNER = {
    'a5120_cpa_k5601_system.hfe': 'a5120_cpa',
    # CP/A-Treiber der neuen K1520-Karten (tools/cpa_karten/build.py, Entwurf 55 K11)
    'a5120_cpa_k5601_karten.hfe': 'a5120_cpa',
    # Startdisketten des BC25 / K5126 (tools/bc25/build.py, Eigenbau)
    'a5120_bc25cpm_k5601_system.hfe': 'a5120_bc25',
    'a5120_bc25cpm_mf6400ds_system.hfe': 'a5120_bc25',
    'a5120_scpx17_k5601_system.hfe': 'a5120_scpx17',
    'a5120_udos43_k5601_entwickler.hfe': 'a5120_udos43',
    'a5120_udos50_k5601_system.hfe': 'a5120_udos50',
    'k8915_scpx8915_v24_system.hfe': 'k8915_scpx8915',
    'k8915_scpx8915_83_hd_system.hfe': 'k8915_scpx8915',
    'pc1715_cpa1715_system.hfe': 'pc1715_cpa1715',
    'pc1715_microdos_k5601_system.hfe': 'pc1715_microdos',
    'pc1715_cpz22_system.hfe': 'pc1715_cpz22',
    'pc1715_scp1715_v0006_system.hfe': 'pc1715_scp1715_v0006',
    'pc1715_scp1715_v0007_system.hfe': 'pc1715_scp1715_v0007',
    'pc1715w_scp30_system.hfe': 'pc1715w_scp30',
    'p8000_osm30_system.hfe': 'p8000_osm30',
    'p8000_osm20_system.hfe': 'p8000_osm20',
    'p8000_udos30_system.hfe': 'p8000_udos30',
    'p8000_udos30_sprachen.hfe': 'p8000_udos30',
    'p8000_udos31_system.hfe': 'p8000_udos31',
    'p8000_udos31_sprachen.hfe': 'p8000_udos31',
    'udos1715_640k_pc1715_system.hfe': 'pc1715_udos1715',
    'prg710_scpx15_system.hfe': 'prg710_scpx15',
    'prg710-1_scpx17_system.hfe': 'prg710-1_scpx17',
    'prg710_udos43_k5601_system.hfe': 'prg710_udos43',
    'prg710-1_udos43_k5601_v43_189.hfe': 'prg710-1_udos43',
    # BCU 880 am fruehen A5120 (tools/bcu_a5120/build.py, doc/a5120_alt/bcu.md §10)
    'a5120_bcu12_k5600-10_start-syl.hfe': 'a5120_bcu',
    'a5120_bcu12_k5600-10_arbeit-sys1.hfe': 'a5120_bcu',
    'a5120_bcu12_k5600-10_kombi40-eigenbau.hfe': 'a5120_bcu',
    'a5120_bcu21_k5600-10_eigenbau-syl-v21.hfe': 'a5120_bcu',
    'a5120_bcu12_k5600-20_kombi80-eigenbau.hfe': 'a5120_bcu',
    'a5120_bcu12_k5600-20_arbeit80-eigenbau.hfe': 'a5120_bcu',
    'a5120_bcu12_k5600-10_arbeit40-eigenbau.hfe': 'a5120_bcu',
    'bcu_kassette_formatiert.k52': 'a5120_bcu',
    'bandtest_boot.k52': 'a5120_bandtest',
    # SIOS 1526 (tools/sios_a5120/build.py, doc/design/43_sios1526.md S8)
    'a5120_sios11_3xk5601_seriell.hfe': 'a5120_sios1526',
    'a5120_sios11_3xk5601_seriell_sl1.hfe': 'a5120_sios1526',
    'a5120_sios09_3xk5601_parallel.hfe': 'a5120_sios1526',
    'a5120_sios09_3xk5600_10_parallel.hfe': 'a5120_sios1526',
    'a5120_sios_programme1.hfe': 'a5120_sios1526',
    'a5120_sios_programme2.hfe': 'a5120_sios1526',
    'a5120_sios_generierung.hfe': 'a5120_sios1526',
    # MicroDOS 1526 (tools/microdos/build.py)
    'a5120_microdos26_k5601_seriell.hfe': 'a5120_microdos1526',
    'a5120_microdos26_k5601_parallel.hfe': 'a5120_microdos1526',
    'a5120_microdos26_k5600_10_seriell.hfe': 'a5120_microdos1526',
    'a5120_microdos26_k5600_10_parallel.hfe': 'a5120_microdos1526',
}


def diskpfad(wurzel, name):
    """Pfad einer Diskette unter ``wurzel`` (``disks/``): ``<wurzel>/<ordner>/<name>``."""
    return os.path.join(wurzel, ORDNER.get(name, ''), name)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    ap.add_argument('--tool', required=True, help='Pfad zu k1520disktool')
    ap.add_argument('--emulator', action='append', default=[],
                    help='davor zu setzender Starter (Cross-Bau: wine; wiederholbar)')
    ap.add_argument('--check', action='store_true', help='nur vergleichen')
    ap.add_argument('--ordner', default=os.path.join(REPO, 'disks'),
                    help='Diskettenordner (Vorgabe: disks/)')
    ap.add_argument('--nur', nargs='+', metavar='NAME', default=list(DISKETTEN),
                    help='nur diese Disketten (Vorgabe: alle aus DISKETTEN)')
    a = ap.parse_args()
    a.tool = [*a.emulator, a.tool]

    fehler = 0
    for kopie, quelle in KOPIEN.items():
        name = os.path.relpath(kopie, REPO)
        if os.path.isfile(kopie) and filecmp.cmp(kopie, quelle, shallow=False):
            continue
        if a.check:
            print(f'ALT     {name}')
            fehler += 1
        else:
            shutil.copyfile(quelle, kopie)
            print(f'NEU     {name}')

    with tempfile.TemporaryDirectory() as tmp:
        for diskette in a.nur:
            abbild = diskpfad(a.ordner, diskette)
            if not os.path.isfile(abbild):
                print(f'FEHLT   {diskette}')
                fehler += 1
                continue
            for name in DISKETTEN.get(diskette, A5120):
                with open(PROGRAMME[name], 'rb') as f:
                    soll = f.read()
                ist = lies(a.tool, abbild, name, tmp)
                if ist == soll:
                    print(f'aktuell {diskette}: {name}')
                    continue
                if a.check:
                    print(f'{"ALT    " if ist else "OHNE   "} {diskette}: {name}')
                    fehler += 1
                    continue
                # put ueberschreibt nicht; eine alte Fassung erst loeschen.
                if ist is not None:
                    tool(a.tool, 'rm', '--no-backup', abbild, name)
                # Unter dem 8.3-Namen aufspielen, den CP/A erwartet.
                quelle = os.path.join(tmp, name)
                shutil.copyfile(PROGRAMME[name], quelle)
                r = tool(a.tool, 'put', '--no-backup', '--binary', abbild, quelle)
                if r.returncode != 0 or lies(a.tool, abbild, name, tmp) != soll:
                    print(f'FEHLER  {diskette}: {name}: {r.stdout.strip()} {r.stderr.strip()}')
                    fehler += 1
                else:
                    print(f'NEU     {diskette}: {name}')
    if fehler and a.check:
        print('Nachziehen mit: python3 tools/disketten_beigaben.py --tool <k1520disktool>')
    return 1 if fehler else 0


if __name__ == '__main__':
    sys.exit(main())
