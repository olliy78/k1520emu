# Merkposten: `keys` im Debugger kann 7FH (DEL) nicht einspeisen

Entdeckt in Plan 48 C3.4 (mutos8k-plus).  `keys \x7f` (A5120/K7637-Zweig): `decodeKey` liefert 0x7F, aber nur Codes < 20H und 80H..FFH bekommen das Rohbit
(`code |= 0x02000000`); 7FH geht als Qt-Code an `K7637::translateKey`, das nur 20H..7EH als Zeichen kennt -> Taste verpufft (gemessen: das CP/A-BIOS `CONIN` kommt nie).
Folge: das Loeschzeichen DEL (MUTOS-Kernel `CERASE` 0177) laesst sich in Gastskripten nicht tippen.  Wunsch: 7FH wie Steuercodes als Rohbyte senden.
