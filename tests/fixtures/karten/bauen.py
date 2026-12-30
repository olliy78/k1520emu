#!/usr/bin/env python3
"""Baut die CP/A-Testsysteme (konfig/*.config) mit der CPA_Workbench (Zweig karten).

Je Variante wird die Workbench in ein Wegwerfverzeichnis kopiert, weil patch_mac die
Quellen aendert.  Aufruf:

    python3 -I bauen.py [--workbench ~/projects/CPA_Workbench-karten] [--check] [NAME ...]

--check vergleicht nur mit den vorhandenen .COM (Rueckgabe 1 bei Abweichung).
"""
import argparse
import hashlib
import shutil
import sys
import tempfile
from pathlib import Path

HIER = Path(__file__).resolve().parent


def baue(workbench, name):
    """@os.com der Variante als Bytes."""
    with tempfile.TemporaryDirectory() as tmp:
        projekt = Path(tmp) / 'wb'
        shutil.copytree(workbench, projekt, ignore=shutil.ignore_patterns(
            '.*', 'build', 'dist', '__pycache__', '16bitTest'))
        shutil.copy(HIER / 'konfig' / f'{name}.config', projekt / '.config')
        sys.path.insert(0, str(projekt / 'tools'))
        for m in ('cpa_builder', 'cpa_regeln', 'cpa_kconfig_parser', 'gw_suche'):
            sys.modules.pop(m, None)
        from cpa_builder import CPABuilder
        log = []
        builder = CPABuilder(str(projekt), log_callback=log.append)
        try:
            config = builder.load_config(str(projekt / '.config'))
            maengel = builder.pruefe_system(config)
            if maengel:
                raise RuntimeError('; '.join(maengel))
            builder.run_patch_mac('.config', builder.get_variant(config), 'patch')
            builder.build('os', config)
        except Exception:
            print('\n'.join(log), file=sys.stderr)
            raise
        finally:
            sys.path.pop(0)
        for zeile in log:
            if 'biosln um' in zeile:
                print(f'{name}: {zeile}')
        return (projekt / 'build' / '@os.com').read_bytes()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--workbench', default=str(Path.home() / 'projects' / 'CPA_Workbench-karten'))
    p.add_argument('--check', action='store_true')
    p.add_argument('name', nargs='*')
    a = p.parse_args()
    abweichend = 0
    for name in a.name or sorted(f.stem for f in (HIER / 'konfig').glob('*.config')):
        daten = baue(Path(a.workbench), name)
        ziel = HIER / f'{name}.COM'
        summe = hashlib.sha256(daten).hexdigest()
        if a.check:
            gleich = ziel.exists() and ziel.read_bytes() == daten
            abweichend += not gleich
            print(f'{name}.COM {len(daten)} {summe} {"gleich" if gleich else "ABWEICHEND"}')
        else:
            ziel.write_bytes(daten)
            print(f'{name}.COM {len(daten)} {summe}')
    return 1 if abweichend else 0


if __name__ == '__main__':
    sys.exit(main())
