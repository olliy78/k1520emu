// Alles, was Elemente baut.  Fremde Daten (Disketten) gehen nur als Textknoten in die Seite.

export function h(tag, attribute, ...kinder) {
  const e = document.createElement(tag);
  for (const [name, wert] of Object.entries(attribute || {})) {
    if (wert === null || wert === undefined || wert === false) continue;
    if (name === 'on') {
      for (const [art, fn] of Object.entries(wert)) e.addEventListener(art, fn);
    } else if (name === 'value' || name === 'checked') {
      e[name] = wert;
    } else {
      e.setAttribute(name, wert === true ? '' : String(wert));
    }
  }
  anhaengen(e, kinder);
  return e;
}

function anhaengen(e, kinder) {
  for (const k of kinder) {
    if (k === null || k === undefined || k === false || k === '') continue;
    if (Array.isArray(k)) anhaengen(e, k);
    else e.append(k instanceof Node ? k : String(k));
  }
}

// Verweise entstehen nur aus Zahlen und geprueften Pruefsummen, nie aus Namen.
const zahl = (n) => (Number.isInteger(Number(n)) ? Number(n) : 0);
export const adr = {
  diskette: (id) => `#/diskette/${zahl(id)}`,
  datei: (id) => `#/datei/${zahl(id)}`,
  inhalt: (sha) => (/^[0-9a-f]{64}$/.test(sha) ? `#/inhalt/${sha}` : '#/dubletten'),
};

export const feld = (beschriftung, eingabe, klasse) =>
  h('label', { class: klasse ? `feld ${klasse}` : 'feld' }, h('span', null, beschriftung), eingabe);

export const laedt = (text = 'Lade …') => h('p', { class: 'leer', 'aria-busy': 'true' }, text);
export const leer = (text) => h('p', { class: 'leer' }, text);

export function fehlerKasten(fehler, nochmal) {
  return h('div', { class: 'fehler', role: 'alert' }, fehler.text || String(fehler.message || fehler), ' ',
    nochmal && h('button', { type: 'button', on: { click: nochmal } }, 'Erneut versuchen'));
}

let meldungUhr = 0;
export function melden(text) {
  const m = document.getElementById('meldung');
  m.textContent = text;
  clearTimeout(meldungUhr);
  meldungUhr = setTimeout(() => { m.textContent = ''; }, 6000);
}

// Fundstelle im Namen hervorheben (ohne Suchmuster und Anfuehrungszeichen).
export function markiert(text, suche) {
  const s = String(text);
  const nadel = String(suche || '').replace(/["*?]/g, '').trim().toLowerCase();
  const klein = s.toLowerCase();
  const wo = nadel && klein.length === s.length ? klein.indexOf(nadel) : -1;
  if (wo < 0) return [s];
  return [s.slice(0, wo), h('mark', null, s.slice(wo, wo + nadel.length)), s.slice(wo + nadel.length)];
}
