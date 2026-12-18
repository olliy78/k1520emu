# Merkposten (aus mutos8k Plan 48 C1.3, 2026-11-17): Drucker an PIO A31, Zeichenstrom im Debugger

Nur Doku, vom Projekt mutos8k abgelegt; kein Code, kein Commit hier.  Befund: `mutos8k/doc/mutos_io/udos_drucker.md`.

1. **PIO A31 (Ports 54H-57H) hat am A5120 keinen Drucker.**  Das UDOS-Programm `PIOPR` (Parallel-Druckertreiber der MUTOS-Ladediskette, `BOOT MUTOS.PIO`) schreibt Zeichen mit `OUT (54H),A`
   und erwartet einen PIO-A-Interrupt (Vektor F0H) als "Byte uebernommen".  Im Emulator liefert `IN (54H)` stets AEH, der Interrupt kommt nie; der Treiber endet nach ~36,6 Mio. Takten mit Zeitablauf (Status C2H).
   Wunsch: Abbild der DIL-Schalter weiter lassen, aber optional ein Parallel-Druckerziel (Strobe/Ready-Handshake an PIO A, Mode 2) -- nur falls PIOPR je getestet werden soll.  Bislang nicht noetig.
2. **`k1520dbg` hat keinen Seriell-Hub**: die Zeichen, die das Gastsystem an den Hauptdrucker (SIO A32 Kanal B, 5EH) schickt, sind nur ueber `lp`/`iow` am Port sichtbar, nicht als Text.
   Wunsch: Debuggerbefehl, der den Drucker-Anschluss (`K8025::Schnittstelle::Drucker`) in eine Datei leitet, um einen Druckauftrag als Byteprotokoll zu sichern.
