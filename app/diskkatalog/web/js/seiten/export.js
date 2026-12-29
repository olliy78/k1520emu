import { api, URL_API } from '../api.js';
import { h, adr, laedt, fehlerKasten } from '../dom.js';
import { groesse } from '../format.js';
import { wert } from '../teile.js';

const ZAHLEN = [['disketten', 'Disketten'], ['dateien', 'Dateien'], ['inhalte', 'verschiedene Dateiinhalte'],
  ['abbilder', 'Abbilder'], ['abbilder_bytes', 'Größe der Abbilder'], ['privat', 'ausgelassen, weil privat'],
  ['fehler', 'ausgelassen, weil fehlerhaft'], ['doppelt', 'ausgelassen, weil doppelt'],
  ['ausgelassene_herkunft', 'ausgelassene Angaben zur Herkunft']];
const GRUND = { privat: 'privat', fehler: 'fehlerhaft', doppelt: 'doppelt' };

function vorschauTeile(d) {
  const weg = d.uebergangen || [];
  return [h('dl', { class: 'angaben' }, ZAHLEN.filter(([k]) => k in d).map(([k, t]) => [h('dt', null, t),
    h('dd', null, k === 'abbilder_bytes' ? groesse(d[k]) : wert(d[k]))])),
    weg.length > 0 && h('details', { class: 'abschnitt', id: 'uebergangen' }, h('summary', null, `Nicht dabei (${weg.length})`),
      h('ul', null, weg.map((u) => h('li', null, h('a', { href: adr.diskette(u.id) }, u.anzeige), ` – ${GRUND[u.grund] || u.grund}`))))]
    .filter(Boolean);
}

export function exportSeite({ ziel, signal }) {
  const vorschau = h('div', { id: 'export-vorschau' });
  const ergebnis = h('div', { id: 'export-ergebnis' });
  const abbilder = h('input', { type: 'checkbox', id: 'abbilder', on: { change: () => { ergebnis.replaceChildren(); laden(); } } });
  const knopf = h('button', { type: 'button', class: 'haupt', id: 'export-erzeugen', on: { click: erzeugen } }, 'Export erzeugen');
  let lauf = 0;

  async function laden() {
    const meiner = ++lauf;
    knopf.disabled = true;
    vorschau.replaceChildren(laedt());
    try {
      const d = await api(`/export/vorschau${abbilder.checked ? '?abbilder=1' : ''}`, { signal });
      if (meiner !== lauf) return;
      vorschau.replaceChildren(...vorschauTeile(d));
      knopf.disabled = false;
    } catch (e) {
      if (!signal.aborted && meiner === lauf) vorschau.replaceChildren(fehlerKasten(e, laden));
    }
  }

  async function erzeugen() {
    knopf.disabled = true;
    ergebnis.replaceChildren(laedt('Erzeuge den Export …'));
    try {
      const d = await api('/export', { methode: 'POST', daten: { abbilder: abbilder.checked }, signal });
      const name = String((d && (d.datei || d.name)) || '').split(/[\\/]/).pop();
      ergebnis.replaceChildren(h('div', { class: 'hinweis', role: 'alert' }, 'Export erzeugt. ',
        name && h('a', { class: 'knopf', href: `${URL_API}/export/${encodeURIComponent(name)}`, download: '' }, 'Herunterladen'),
        ' ', h('span', { class: 'dateiname' }, name)));
    } catch (e) {
      if (!signal.aborted) ergebnis.replaceChildren(fehlerKasten(e));
    }
    knopf.disabled = false;
  }

  ziel.append(h('h1', null, 'Export'),
    h('p', null, 'Der Export fasst die Angaben Ihrer Sammlung zum Weitergeben zusammen. Aufbewahrungsorte und als privat markierte Disketten sind nie enthalten.'),
    h('label', { class: 'haken' }, abbilder, 'Abbilder mitgeben (nur wenn Sie die Software weitergeben dürfen)'),
    h('h2', null, 'Das geht hinaus'), vorschau, h('p', null, knopf), ergebnis);
  laden();
  return { titel: 'Export' };
}
