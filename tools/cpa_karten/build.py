#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
build.py  -  die CP/A-Startdiskette der neuen K1520-Karten bauen   (disks/a5120_cpa/a5120_cpa_k5601_karten.hfe)

EINE Diskette fuer alle Karten mit CP/A-Treiber (Entwurf 55 K11): `@OS.COM` ist das Standard-CP/A ohne Uhr
(tools/cpa_a5120/varianten/OSNOCLK.COM, bootet auch mit Farb-BWS, DSY5 und K5120), daneben je Karte ein CP/A mit
eingebautem Treiber unter eigenem Namen, vom `A>` aus zu starten.  Ein CP/A kennt nur EINE Art RAM-Floppy (M:), eine
Bildschirmkarte und einen Floppy-Controller - deshalb mehrere Systeme statt eines.

Die Treiber-Systeme sind die eingecheckten Testsysteme tests/fixtures/karten/OS*.COM (Bauweg dort: bauen.py mit der
CPA_Workbench, `bauen.py --check`); sie werden nicht ein zweites Mal abgelegt.  SETCOLOR.COM und FARBON.COM
(Farb-BWS) sind fremde Programme ohne Freigabe und fehlen bewusst.

  python3 tools/cpa_karten/build.py --tool build/k1520disktool            # bauen
  python3 tools/cpa_karten/build.py --tool build/k1520disktool --check    # Waechter cli_cpa_karten
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import diskbau as db  # noqa: E402

DISK = db.Diskette(__file__, 'a5120_cpa_k5601_karten.hfe', fs='cpa_ds80_5x1024_boot', boot='boot_cpa780.bin',
                   erste=['@OS.COM'])
HIER = DISK.hier
CPA = os.path.join(db.TOOLS, 'cpa_a5120')

#: Treiber-Systeme, Name auf der Diskette = Name der Fixture
SYSTEME = ('OSNAN1.COM', 'OSNAN4.COM', 'OSMKD.COM', 'OSOSS.COM', 'OSDSY5.COM', 'OSBWS.COM', 'OSK5120.COM',
           'OSHDXT.COM')
PROGRAMME = ('PIP.COM', 'STAT.COM', 'FORMAT.COM', 'POWER.COM')


def soll():
    d = db.ordner(os.path.join(HIER, 'inhalt'))
    d['LIESMICH.TXT'] = db.liesmich(d['LIESMICH.TXT'])
    d['@OS.COM'] = db.lies(CPA, 'varianten', 'OSNOCLK.COM')
    d.update({n: db.lies(CPA, 'inhalt', n) for n in PROGRAMME})
    d.update(db.aus_fixture(os.path.join('tests', 'fixtures', 'karten'), *SYSTEME))
    return d


if __name__ == '__main__':
    DISK.main(soll, __doc__)
