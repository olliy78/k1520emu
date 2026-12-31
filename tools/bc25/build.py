#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
build.py  -  die Startdisketten des BC25 (K5126; 5,25" fuer Lade-ROM 3, 8" fuer Lade-ROM 1) bauen.
EIGENBAU, nach disks/a5120_bc25/ (Auslieferung und Testvorlage zugleich).

Alle sechs vorhandenen BC25-Disketten sind 8"; eine 5,25"-Diskette liegt nicht vor.  Beide
Disketten werden aus Einzelteilen zusammengesetzt (Herkunft je Datei: README.md): `bootabbild.bin`
bzw. `bootabbild8.bin` (CCP+BDOS einer 8"-Diskette, dahinter das aus den Quellen uebersetzte BIOS
3.14 bzw. 1.14) auf Zylinder 0, dazu die Programme und LIESMICH.TXT aus `inhalt/`.  Von den Archivabbildern wird
nichts 1:1 uebernommen.

  python3 tools/bc25/build.py --tool build/k1520disktool           # bauen
  python3 tools/bc25/build.py --tool build/k1520disktool --check   # Waechter cli_bc25
"""
import argparse
import os
import subprocess
import sys
import tempfile

HIER = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HIER))
sys.path.insert(0, os.path.join(REPO, 'tools'))
import diskbau as db  # noqa: E402
import disketten_beigaben as beigaben  # noqa: E402

#: (Zieldatei, Dateisystemprofil, Bootabbild)
DISKETTEN = (('a5120_bc25cpm_k5601_system.hfe', 'bc25_ds80_5x1024_boot', 'bootabbild.bin'),
             ('a5120_bc25cpm_mf6400ds_system.hfe', 'bc25_ds81_16x512_boot', 'bootabbild8.bin'))
INHALT = os.path.join(HIER, 'inhalt')


def lies(pfad):
    with open(pfad, 'rb') as f:
        return f.read()


def lauf(tool, *args):
    r = subprocess.run([*tool, *args], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"Fehler: {' '.join(args)}\n{r.stdout}{r.stderr}")
    return r.stdout


def soll():
    """{Diskettenname: Bytes} - Inhalt beider Disketten."""
    d = db.ordner(INHALT)
    d['LIESMICH.TXT'] = db.liesmich(d['LIESMICH.TXT'])
    return d


def bauen(tool, ziel, fs, boot):
    os.makedirs(os.path.dirname(ziel), exist_ok=True)
    if os.path.exists(ziel):
        os.remove(ziel)
    with tempfile.TemporaryDirectory() as tmp:
        quelle = os.path.join(tmp, 'q')
        os.makedirs(quelle)
        for n, d in soll().items():
            with open(os.path.join(quelle, n), 'wb') as f:
                f.write(d)
        lauf(tool, 'create', ziel, '--fs', fs, '--boot', boot)
        lauf(tool, 'put', ziel, quelle, '--fs', fs, '--no-backup')
    if 'ohne Befund' not in lauf(tool, 'check', ziel, '--fs', fs, '--full'):
        sys.exit('Dateisystempruefung hat Befunde')
    print(f'gebaut: {ziel}')


def pruefen(tool, ziel, fs, boot):
    """Dateien, Inhalte und Systemspuren der eingecheckten Diskette gegen die Beschreibung."""
    if not os.path.isfile(ziel):
        print(f'fehlt: {ziel}')
        return False
    ok = True
    with tempfile.TemporaryDirectory() as tmp:
        ordner = os.path.join(tmp, 'ist')
        os.makedirs(ordner)
        lauf(tool, 'get', ziel, '*', '--to', ordner, '--fs', fs)
        ist = {n: lies(os.path.join(ordner, n)) for n in os.listdir(ordner) if n != 'cpm-dateiangaben.txt'}
        erwartet = soll()
        for n in sorted(set(erwartet) | set(ist)):
            if erwartet.get(n) != ist.get(n):
                print(f'{n}: weicht ab'); ok = False
        abzug = os.path.join(tmp, 'boot.bin')
        lauf(tool, 'boot-get', ziel, abzug, '--fs', fs)
        if lies(abzug) != lies(boot):
            print('Systemspuren weichen ab'); ok = False
    if ok:
        print(f'ok ({len(erwartet)} Dateien)')
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--tool', required=True, help='k1520disktool')
    ap.add_argument('--emulator', action='append', default=[],
                    help='davor zu setzender Starter (Cross-Bau: wine; wiederholbar)')
    ap.add_argument('--out', default=os.path.join(REPO, 'disks'), help='Zielordner (Vorgabe: disks/)')
    ap.add_argument('--check', action='store_true', help='nur vergleichen, nichts schreiben')
    o = ap.parse_args()
    tool = [*o.emulator, os.path.abspath(o.tool)]
    ok = True
    for name, fs, boot in DISKETTEN:
        ziel, boot = beigaben.diskpfad(o.out, name), os.path.join(HIER, boot)
        if o.check:
            ok = pruefen(tool, ziel, fs, boot) and ok
        else:
            bauen(tool, ziel, fs, boot)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
