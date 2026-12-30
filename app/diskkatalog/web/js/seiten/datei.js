import { api, alsListe, URL_API } from '../api.js';
import { h, adr, laedt, leer, fehlerKasten } from '../dom.js';
import { anzahl, groesse } from '../format.js';
import { dateiTabelle } from '../teile.js';

// Gemeinsames Geruest: laden, Fehler zeigen, erneut versuchen.
function mit(ziel, signal, titel, bauen) {
  const laden = async () => {
    ziel.replaceChildren(h('h1', null, titel), laedt());
    try {
      await bauen();
    } catch (e) {
      if (!signal.aborted) ziel.replaceChildren(h('h1', null, titel), fehlerKasten(e, laden));
    }
  };
  laden();
}

function hexTabelle(zeilen) {
  return zeilen.map((z) => `${typeof z.adresse === 'number' ? z.adresse.toString(16).padStart(6, '0').toUpperCase() : z.adresse}  ${z.hex}  ${z.zeichen}`).join('\n');
}

export function datei({ ziel, teile, signal }) {
  const id = Number(teile[0]) || 0;
  mit(ziel, signal, 'Datei', async () => {
    const d = await api(`/dateien/${id}`, { signal });
    const sha = /^[0-9a-f]{64}$/.test(d.sha256) ? d.sha256 : '';
    const [archiv, auch] = await Promise.all([
      api(`/archive/${Number(d.archiv_id)}`, { signal }),
      sha ? api(`/inhalte/${sha}`, { signal }) : Promise.resolve({ vorkommen: [] })]);
    const vorschau = h('div', { id: 'vorschau' });
    const knoepfe = {};
    let lauf = 0;
    async function zeigen(als) {
      const meiner = ++lauf;
      for (const [k, b] of Object.entries(knoepfe)) b.setAttribute('aria-pressed', String(k === als));
      vorschau.replaceChildren(laedt());
      try {
        const v = await api(`/dateien/${id}/vorschau?als=${als}`, { signal });
        if (meiner !== lauf) return;
        const text = als === 'hex' ? hexTabelle(v.zeilen || []) : v.text;
        vorschau.replaceChildren(
          text ? h('pre', { tabindex: '0' }, text) : leer('Die Datei ist leer.'),
          h('p', { class: 'leise' }, [als === 'text' && v.kodierung && `Zeichensatz: ${v.kodierung}`,
            v.gekuerzt && 'Vorschau gekürzt – die ganze Datei gibt es beim Herunterladen.'].filter(Boolean).join(' · ')));
      } catch (e) {
        if (!signal.aborted && meiner === lauf) vorschau.replaceChildren(fehlerKasten(e, () => zeigen(als)));
      }
    }
    for (const [als, name] of [['text', 'Text'], ['hex', 'Hex']]) {
      knoepfe[als] = h('button', { type: 'button', id: `als-${als}`, on: { click: () => zeigen(als) } }, name);
    }
    const andere = (auch.vorkommen || []).filter((v) => v.id !== d.id);
    const fass = h('div', null);
    const fassKnopf = h('button', { type: 'button', id: 'fassungen', on: { click: async () => {
      fassKnopf.disabled = true;
      fass.replaceChildren(laedt());
      try {
        fass.replaceChildren(fassungsListe(alsListe(await api(`/fassungen?name=${encodeURIComponent(d.name)}`, { signal })), sha));
      } catch (e) {
        if (!signal.aborted) { fass.replaceChildren(fehlerKasten(e)); fassKnopf.disabled = false; }
      }
    } } }, 'Andere Fassungen gleichen Namens zeigen');
    document.title = `${d.name} – DiskKatalog`;
    ziel.replaceChildren(
      h('h1', { class: 'dateiname' }, d.name),
      h('p', null, 'auf ', h('a', { id: 'zur-diskette', href: adr.diskette(archiv.id) }, archiv.anzeige || archiv.pfad)),
      h('dl', { class: 'angaben' }, [['Pfad im Archiv', d.pfad], ['Name auf der Diskette', d.disk_name], ['Größe', groesse(d.groesse)],
        ['Typ', d.typ], ['Attribute', d.attribute], ['Datum', d.datum], ['Art', d.art === 'text' ? 'Text' : 'Binärdatei'], ['SHA-256', d.sha256]]
        .filter(([, v]) => v).map(([k, v]) => [h('dt', null, k), h('dd', { class: 'dateiname' }, v)])),
      d.beschaedigt ? h('div', { class: 'fehler' }, 'Diese Datei wurde nur beschädigt gelesen.') : '',
      h('div', { class: 'leiste reiter' }, knoepfe.text, knoepfe.hex,
        h('a', { class: 'knopf', href: `${URL_API}/dateien/${id}/inhalt`, download: '' }, 'Herunterladen')),
      vorschau,
      h('h2', null, 'Liegt auch auf'),
      andere.length ? dateiTabelle(andere, true) : leer('Genau diese Datei gibt es auf keiner anderen Diskette.'),
      h('h2', null, 'Andere Fassungen'), fassKnopf, fass);
    zeigen(d.art === 'text' ? 'text' : 'hex');
  });
  return { titel: 'Datei' };
}

// Die Antwort nennt jeden Fundort; gezeigt wird jede Fassung einmal mit ihren Disketten.
function fassungsListe(funde, eigene) {
  if (!funde.length) return leer('Keine weiteren Fassungen.');
  const je = new Map();
  for (const d of funde) {
    if (!je.has(d.sha256)) je.set(d.sha256, []);
    je.get(d.sha256).push(d);
  }
  return h('ul', { class: 'treffer' }, [...je].map(([sha, orte]) => h('li', null,
    h('a', { class: 'dateiname', href: adr.inhalt(sha) }, orte[0].name), ' ',
    h('span', { class: 'leise' }, [groesse(orte[0].groesse), anzahl(orte.length, 'Fundort', 'Fundorte'),
      sha === eigene && 'diese Fassung'].filter(Boolean).join(' · ')),
    h('ul', { class: 'fundstellen' }, orte.slice(0, 10).map((d) => h('li', null,
      h('a', { href: adr.diskette(d.archiv_id) }, (d.archiv && d.archiv.anzeige) || 'Diskette'))),
    orte.length > 10 && h('li', { class: 'leise' }, `und ${orte.length - 10} weitere`)))));
}

export function inhalt({ ziel, teile, signal }) {
  const sha = /^[0-9a-f]{64}$/.test(teile[0]) ? teile[0] : '';
  mit(ziel, signal, 'Gleicher Inhalt', async () => {
    const d = await api(`/inhalte/${sha}`, { signal });
    const v = d.vorkommen || [];
    ziel.replaceChildren(h('h1', null, 'Gleicher Inhalt'),
      h('p', { class: 'leise dateiname' }, `${groesse(d.groesse)} · SHA-256 ${d.sha256}`),
      v.length ? dateiTabelle(v, true) : leer('Kein Fundort mehr.'));
  });
  return { titel: 'Gleicher Inhalt' };
}

export function fassungen({ ziel, p, signal }) {
  const name = p.get('name') || '';
  mit(ziel, signal, 'Fassungen', async () => {
    const f = alsListe(await api(`/fassungen?name=${encodeURIComponent(name)}`, { signal }));
    ziel.replaceChildren(h('h1', { class: 'dateiname' }, name), fassungsListe(f, ''));
  });
  return { titel: 'Fassungen' };
}
