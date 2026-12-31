# Zeichengenerator der Farb-BWS (Kombi-BWS 64x32 / 80x24) von Heiko Poppe

`ZG6480.BIN` — Inhalt des EPROM 2764 (IC2), 8 KByte, höchstwertiges Bit links, 8 Byte je Zeichen:
0000h 64×32 Satz 1, 0800h Satz 2, 1000h 80×24 Punktzeilen 1–8, 1800h Punktzeilen 9 und 10.

Herkunft: Unterlagen von Heiko Poppe zur Karte (Version 1a, 2015), lokale Ablage
`robotron/K1520/Farb-BWS_Heiko_Poppe/Entpackt/ZG6480/`.  Die Übernahme in dieses Projekt hat der Anwender am
2026-12-31 freigegeben; die Freigabe gilt nur für diese Datei.

Im Kern eingebaut als `core/cards/bws_poppe/chargen_bws_poppe.h` (`tools/eprom_to_h.py`); der Test
`BwsPoppe.ZeichengeneratorIstDerBeleg` vergleicht beide.
