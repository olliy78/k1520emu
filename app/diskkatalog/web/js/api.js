// Zugriff auf /api/v1.  Die Anmeldung steckt im Cookie, das der Startlink gesetzt hat.

export class ApiFehler extends Error {
  constructor(status, kennung, text) {
    super(text);
    this.status = status;
    this.kennung = kennung;
    this.text = text;
  }
}

let beiAbmeldung = () => {};
export const abmeldungMelden = (fn) => { beiAbmeldung = fn; };

export const URL_API = '/api/v1';

export async function api(pfad, { methode = 'GET', daten, roh, signal } = {}) {
  const wahl = { method: methode, signal, credentials: 'same-origin', headers: {} };
  if (roh !== undefined) {
    wahl.headers['Content-Type'] = 'application/octet-stream';
    wahl.body = roh;
  } else if (methode !== 'GET') {
    wahl.headers['Content-Type'] = 'application/json';
    wahl.body = JSON.stringify(daten || {});
  }
  let antwort;
  let text;
  try {
    antwort = await fetch(URL_API + pfad, wahl);
    text = await antwort.text();
  } catch (e) {
    if (e.name === 'AbortError') throw e;
    throw new ApiFehler(0, 'keine_verbindung', 'Der Dienst antwortet nicht. Läuft DiskKatalog noch?');
  }
  const json = (antwort.headers.get('Content-Type') || '').includes('json');
  let inhalt = text;
  if (json && text) {
    try { inhalt = JSON.parse(text); } catch { throw new ApiFehler(antwort.status, 'intern', 'Unlesbare Antwort des Dienstes.'); }
  }
  if (!antwort.ok) {
    if (antwort.status === 401) beiAbmeldung();
    const f = (inhalt && inhalt.fehler) || {};
    throw new ApiFehler(antwort.status, f.kennung || '', f.text || `Fehler ${antwort.status} vom Dienst.`);
  }
  return inhalt;
}

// Listen kommen blank oder als Seite ({treffer: [...]}).
export const alsListe = (d) => (Array.isArray(d) ? d : (d && (d.treffer || d.dateien || d.eintraege)) || []);

// Ereignisstrom mit Wiederverbinden: nach einem Abriss laedt die Seite ihren Stand neu.
export function ereignisStrom(namen, beiEreignis, beiWiederkehr) {
  let warte = 1000;
  let abgerissen = false;
  let quelle = null;
  // Verdeckte Reiter geben ihre Verbindung frei: HTTP/1.1 erlaubt nur sechs je Rechner.
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) {
      if (quelle) { quelle.close(); quelle = null; abgerissen = true; }
    } else if (!quelle) verbinden();
  });
  const verbinden = () => {
    if (document.hidden || (quelle && quelle.readyState !== EventSource.CLOSED)) return;
    const q = new EventSource(`${URL_API}/ereignisse`);
    quelle = q;
    q.addEventListener('open', () => {
      warte = 1000;
      if (abgerissen) { abgerissen = false; beiWiederkehr(); }
    });
    q.addEventListener('error', () => {
      if (q !== quelle) return;
      abgerissen = true;
      // Bei einem HTTP-Fehler gibt der Browser auf; dann selbst neu verbinden.
      if (q.readyState === EventSource.CLOSED) {
        setTimeout(verbinden, warte);
        warte = Math.min(warte * 2, 30000);
      }
    });
    for (const name of namen) {
      q.addEventListener(name, (e) => {
        let daten;
        try { daten = JSON.parse(e.data); } catch { return; }
        beiEreignis(name, daten);
      });
    }
  };
  verbinden();
}
