import { api } from '../api.js';
import { h, adr, laedt, leer, fehlerKasten } from '../dom.js';
import { anzahl, groesse } from '../format.js';
import { archivEintrag, seitenwahl } from '../teile.js';

const GRUND = { abbild: 'Abbild bitgleich', inhalt: 'gleiche Dateien, Abbild abweichend', kennung: 'gleiche Kennung (kopiertes Archiv)' };

export function dubletten({ ziel, p, signal }) {
  const art = p.get('art') === 'datei' ? 'datei' : 'diskette';
  const seite = Number(p.get('seite')) || 1;
  const bereich = h('div', null);
  const gehe = (a, s) => { location.hash = `#/dubletten?art=${a}${s > 1 ? `&seite=${s}` : ''}`; };
  let lauf = 0;

  async function laden(artJetzt, seiteJetzt) {
    const meiner = ++lauf;
    ziel.replaceChildren(h('h1', null, 'Dubletten'),
      h('div', { class: 'leiste reiter' }, [['diskette', 'Disketten'], ['datei', 'Dateien']].map(([k, t]) =>
        h('button', { type: 'button', id: `art-${k}`, 'aria-pressed': String(k === artJetzt), on: { click: () => gehe(k, 1) } }, t))),
      bereich);
    bereich.replaceChildren(laedt());
    try {
      const d = await api(`/dubletten?art=${artJetzt}&seite=${seiteJetzt}`, { signal });
      if (meiner !== lauf) return;
      let liste;
      if (!d.treffer.length) liste = leer('Keine Dubletten gefunden.');
      else if (artJetzt === 'diskette') {
        liste = h('ul', { class: 'treffer' }, d.treffer.map((g) => h('li', null,
          h('h3', null, `${GRUND[g.grund] || g.grund} – ${anzahl(g.archive.length, 'Diskette', 'Disketten')}`),
          h('ul', { class: 'fundstellen' }, g.archive.map((a) => h('li', null, archivEintrag(a)))))));
      } else {
        liste = h('ul', { class: 'treffer' }, d.treffer.map((g) => h('li', null,
          h('a', { class: 'dateiname', href: adr.inhalt(g.sha256) }, g.name), ' ',
          h('span', { class: 'leise' }, `${groesse(g.groesse)} · ${anzahl(g.anzahl, 'Fundort', 'Fundorte')}`))));
      }
      bereich.replaceChildren(liste, ...[seitenwahl(d, (s) => gehe(artJetzt, s))].filter(Boolean));
    } catch (e) {
      if (!signal.aborted && meiner === lauf) bereich.replaceChildren(fehlerKasten(e, () => laden(artJetzt, seiteJetzt)));
    }
  }

  laden(art, seite);
  return { titel: 'Dubletten' };
}
