#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
build.py  -  die SCPX-Systemdiskette des K8915 bauen   (disks/k8915_scpx8915_v24_system.hfe)

SCPX 8915 V 5.3, Anpassung „V24 (XON/XOFF)“ (die fruehere Diskette „901“; der Handschrift-Name der Diskette soll nicht
mehr im Dateinamen stehen).  Systemspuren `data/bootsektoren/boot_scpx8915_v24.bin`, System- und Dienstdateien in
`inhalt/` (DISGEN, FORMAT, POWER, RADE von 901; DUMP, PIP, SOFTKEY, STAT, SUBM von 900), dazu gemeinsame Programme
(tools/scp_gemeinsam/) und die eigenen Pruefprogramme.  Nicht dabei: die Datentraegerkennung `***901.VOL`/`-SICHERH.901`.
Alle Programme wurden am K8915-Emulator gestartet (Nachweis: README.md).

  python3 tools/scpx_k8915/build.py --tool build/k1520disktool            # bauen
  python3 tools/scpx_k8915/build.py --tool build/k1520disktool --check    # Waechter cli_scpx_k8915
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import diskbau as db  # noqa: E402

DISK = db.Diskette(__file__, 'k8915_scpx8915_v24_system.hfe', fs='scpx8915_ds80_5x1024_boot', boot='boot_scpx8915_v24.bin')
HIER = DISK.hier


def soll():
    d = db.ordner(os.path.join(HIER, 'inhalt'))
    d['LIESMICH.TXT'] = db.liesmich(d['LIESMICH.TXT'])
    d['WM.HLP'] = db.wm_hlp()
    d.update(db.gemeinsam(
        'TP.COM', 'TPHT.OVR', 'TPOVLY1.OVR', 'TPDRUCK.OVR', 'TPINSCPA.COM', 'WM.COM', 'DIENST.COM', 'BASIC.COM',
        'PASCAL.COM', 'PASCAL.TXT', 'PASCAL.RES', 'PASSAVE.COM', 'PASINST.COM', 'M80.COM', 'LINKMT.COM', 'MLOAD.COM',
        'Z1.COM', 'ZSID.COM', 'RAMTEST.COM', 'DIMA.COM', 'UNERA.COM', 'DISKCOPY.COM'))
    d.update(db.beigaben('SERTEST.COM', 'RAFCPM.COM', 'RAF512.COM', 'LBREAD.COM', 'LBPUNCH.COM'))
    d.update(db.kermit80('k8915'))
    d.update(db.karten('k8915_scpx'))
    d['RAFTEST.COM'] = db.raftest()
    d.update(db.aus_fixture(os.path.join('tests', 'fixtures', 'raf'), 'RAFQUICK.COM'))
    return d


# Zweite Diskette: SCPX 8915 mit BIOS 8.3 (Festplatte am Controller 045-8767, Entwurf 55a §5).  Bootabbild und
# DISGEN/FORMAT/POWER/RADE/INTE12/PRINST in `inhalt_hd/`; PIP, STAT, SUBM, DUMP aus `inhalt/`.
DISK_HD = db.Diskette(__file__, 'k8915_scpx8915_83_hd_system.hfe', fs='scpx8915_ds80_5x1024_boot',
                      boot='boot_scpx8915_83hd.bin')


def soll_hd():
    d = db.ordner(os.path.join(HIER, 'inhalt_hd'))
    d['LIESMICH.TXT'] = db.liesmich(d['LIESMICH.TXT'])
    alt = db.ordner(os.path.join(HIER, 'inhalt'))
    d.update({n: alt[n] for n in ('PIP.COM', 'STAT.COM', 'SUBM.COM', 'DUMP.COM')})
    d['WM.HLP'] = db.wm_hlp()
    d.update(db.gemeinsam(
        'TP.COM', 'TPHT.OVR', 'TPOVLY1.OVR', 'TPDRUCK.OVR', 'TPINSCPA.COM', 'WM.COM', 'DIENST.COM', 'BASIC.COM',
        'PASCAL.COM', 'PASCAL.TXT', 'PASCAL.RES', 'PASSAVE.COM', 'PASINST.COM', 'M80.COM', 'LINKMT.COM', 'MLOAD.COM',
        'Z1.COM', 'ZSID.COM', 'RAMTEST.COM', 'DIMA.COM', 'UNERA.COM', 'DISKCOPY.COM'))
    d.update(db.beigaben('SERTEST.COM', 'LBREAD.COM', 'LBPUNCH.COM'))
    return d


if __name__ == '__main__':
    db.main_mehrere([(DISK, soll), (DISK_HD, soll_hd)], __doc__)
