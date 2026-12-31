# Lade-ROMs des BC25 (Floppy-Controller K5126)

Je 1 KB, gesteckt auf der ZRE K2526 anstelle des A5120-Lade-ROMs.

| Datei | Fassung | Laufwerke |
|-------|---------|-----------|
| `laderom_bc25_lr3.bin` (`.mac`) | Lade-ROM 3, Vers. 1.4, 31.08.83 (`LR314`) | 2 x 5,25" doppelseitig, 5 x 1024 |
| `laderom_bc25_lr1.bin` (`.mac`) | Lade-ROM 1 (`LR114`) | 2 x 8" doppelseitig |

Herkunft: Sammlung robotrontechnik (`K1520/FDC_K5126/BC25_Lade-ROM/`, `.COM` = ROM-Abbild, `.MAC` =
Quelltext in CP437). Weitergabe im Paket vom Anwender am 2026-12-31 freigegeben.

Header erzeugen:

    python3 tools/eprom_to_h.py doc/EPROMS/K5126/laderom_bc25_lr3.bin ZRE_LADEROM_BC25_LR3 core/cards/k2526/laderom_bc25_lr3_data.h
    python3 tools/eprom_to_h.py doc/EPROMS/K5126/laderom_bc25_lr1.bin ZRE_LADEROM_BC25_LR1 core/cards/k2526/laderom_bc25_lr1_data.h
