# Merkposten: `itrace` protokolliert nicht jede angenommene Unterbrechung

Fund 2026-11-17 (Plan 48 C1.7 im Projekt mutos8k, Branch `mutos-plus`, `versuche/plus_cpa/itest.py`).

* Aufbau: `k1520dbg --em em256 --laderom ul4 --gide=0xD0`, GIDE-CP/A; ein eigener CTC-Kanal-1-ISR (Port 0DH, 50 Hz, Vektor F7FAH) zaehlt in einer Speicherzelle.
  Gleichzeitig `itrace <datei>` und ein `logpoint` auf der ersten ISR-Anweisung.
* Beobachtung: der Zaehler im Gast und der Logpoint zeigen **500** Aufrufe in einem 10-s-Fenster, `itrace` nur **490** Zeilen mit `vec=FA`;
  in Fenstern mit Diskettenzugriff 454 von 464, 177 von 186, in einem Konsolfenster 52 von 61.  Im selben Lauf stimmen Zaehler und Logpoint immer ueberein.
  Zu den fehlenden Zeilen steht in `itrace` im Umkreis von 300 Takten **kein** anderer Eintrag.
* Wunsch: `itrace` soll jede Annahme verzeichnen (oder dokumentieren, wann es das nicht tut).  Behelf im Projekt: `logpoint` auf der ISR-Adresse.
* Zweiter Wunsch (billig, kein Muss): `keys <text>` laeuft die Maschine selbst (~750 000 Takte je Zeichen); ein Befehl, der Tasten **zeitlich verteilt waehrend** eines
  folgenden `g`/`gscreen` einspeist, wuerde Tastaturversuche mit laufendem Gastprogramm erleichtern.
