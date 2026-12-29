// Adressen im Hash: #/<seite>/<kennung>?<werte>.  Jede Seite bekommt ein eigenes Abbruchsignal.
import { api, abmeldungMelden, ereignisStrom } from './api.js';
import { h, melden, fehlerKasten } from './dom.js';
import { anzahl } from './format.js';
import { suche } from './seiten/suche.js';
import { diskette } from './seiten/diskette.js';
import { datei, inhalt, fassungen } from './seiten/datei.js';
import { dubletten } from './seiten/dubletten.js';
import { pflege } from './seiten/pflege.js';
import { auftraege } from './seiten/auftraege.js';
import { exportSeite } from './seiten/export.js';

const SEITEN = { suche, diskette, datei, inhalt, fassungen, dubletten, pflege, auftraege, export: exportSeite };
const haupt = document.getElementById('inhalt');
const app = { status: null, abgemeldet: false };
let jetzt = null;
let statusUhr = 0;
let statusFolge = 0;
let hinweisStand = '';

function zerlegen() {
  const [pfad, rest] = location.hash.replace(/^#\/?/, '').split(/\?(.*)/s);
  const [name, ...teile] = pfad.split('/');
  return { name: Object.hasOwn(SEITEN, name) ? name : 'suche', teile, p: new URLSearchParams(rest || '') };
}

function zeigen() {
  if (app.abgemeldet) return;
  const { name, teile, p } = zerlegen();
  // Die Suche bleibt stehen, damit Eingabefeld und Fokus beim Filtern erhalten bleiben.
  if (jetzt && jetzt.name === name && jetzt.seite.aktualisieren) {
    jetzt.seite.aktualisieren(p, teile);
    return;
  }
  const erster = jetzt === null;
  if (jetzt) jetzt.abbruch.abort();
  const abbruch = new AbortController();
  const ziel = h('div', null);
  haupt.replaceChildren(ziel);
  const seite = SEITEN[name]({ ziel, teile, p, signal: abbruch.signal, app });
  jetzt = { name, seite, abbruch };
  document.title = `${seite.titel} – DiskKatalog`;
  for (const a of document.querySelectorAll('nav a[data-bereich]')) {
    if (a.dataset.bereich === name) a.setAttribute('aria-current', 'page');
    else a.removeAttribute('aria-current');
  }
  if (seite.fokus) seite.fokus();
  else if (!erster) haupt.focus({ preventScroll: true });
  if (!erster) window.scrollTo(0, 0);
}

abmeldungMelden(() => {
  if (app.abgemeldet) return;
  app.abgemeldet = true;
  if (jetzt) jetzt.abbruch.abort();
  document.getElementById('hinweise').replaceChildren();
  document.getElementById('stand').textContent = 'nicht angemeldet';
  haupt.replaceChildren(h('div', { class: 'hinweis warn', role: 'alert' },
    h('h1', null, 'Bitte über das Programm öffnen'),
    h('p', null, 'Diese Seite hat keine gültige Anmeldung. Wählen Sie im Fenster von DiskKatalog „Im Browser öffnen“.')));
});

function hinweiseZeigen(status) {
  const letzter = (status.abgleich && status.abgleich.letzter) || {};
  // Unveraendertes stehen lassen: ein ausgetauschter Knopf verschluckt einen gerade begonnenen Klick.
  const stand = JSON.stringify([letzter.ordner_fehlt, letzter.rueckfrage, status.archiv_ordner]);
  if (stand === hinweisStand) return;
  hinweisStand = stand;
  const kaesten = [];
  if (letzter.ordner_fehlt) {
    kaesten.push(h('div', { class: 'hinweis warn' }, 'Der Archivordner ist nicht erreichbar',
      status.archiv_ordner ? ` (${status.archiv_ordner})` : '', '. Der Index bleibt unverändert.'));
  }
  if (letzter.rueckfrage > 0) {
    kaesten.push(h('div', { class: 'hinweis warn' },
      `Beim Abgleich fehlen auffällig viele Archive (${letzter.rueckfrage}). Sie bleiben im Index, bis Sie das Entfernen bestätigen. `,
      h('button', { type: 'button', id: 'loeschen-bestaetigen', on: { click: () => abgleichen(true) } }, 'Aus dem Index entfernen')));
  }
  document.getElementById('hinweise').replaceChildren(...kaesten);
}

async function statusLaden() {
  // Abfragen koennen sich ueberholen; nur die juengste gilt.
  const folge = ++statusFolge;
  let status;
  try {
    status = await api('/status');
  } catch (e) {
    if (!app.abgemeldet && folge === statusFolge) {
      hinweisStand = '';
      document.getElementById('stand').textContent = 'Dienst nicht erreichbar';
      document.getElementById('hinweise').replaceChildren(fehlerKasten(e, statusLaden));
    }
    return;
  }
  if (folge !== statusFolge) return;
  app.status = status;
  const z = app.status.zaehler || {};
  const laeuft = app.status.abgleich && app.status.abgleich.laeuft;
  document.getElementById('stand').textContent = [anzahl(z.archive, 'Diskette', 'Disketten'),
    anzahl(z.dateien, 'Datei', 'Dateien'), laeuft && 'Abgleich läuft …'].filter(Boolean).join(' · ');
  hinweiseZeigen(app.status);
  if (jetzt && jetzt.seite.status) jetzt.seite.status(app.status);
}

async function abgleichen(bestaetigt) {
  try {
    await api('/index/abgleich', { methode: 'POST', daten: { loeschen_bestaetigt: bestaetigt === true } });
    melden('Abgleich angestoßen.');
    await statusLaden();
  } catch (e) {
    melden(e.text || String(e));
  }
}

function ereignis(name, daten) {
  if (app.abgemeldet) return;
  if (name === 'abgleich_fortschritt') {
    document.getElementById('stand').textContent = `Abgleich ${daten.erledigt} von ${daten.gesamt} …`;
    return;
  }
  if (name === 'abgleich' || name === 'archiv') {
    // Viele Aenderungen auf einmal: erst nach kurzer Ruhe neu fragen.
    clearTimeout(statusUhr);
    statusUhr = setTimeout(statusLaden, 300);
  }
  if (jetzt && jetzt.seite.ereignis) jetzt.seite.ereignis(name, daten);
}

document.getElementById('abgleichen').addEventListener('click', () => abgleichen(false));
document.getElementById('sprung').addEventListener('click', (e) => { e.preventDefault(); haupt.focus(); });
document.addEventListener('keydown', (e) => {
  if (e.key !== '/' || e.ctrlKey || e.metaKey || e.altKey) return;
  if (e.target.closest('input:not([type="checkbox"]):not([type="radio"]), textarea, select')) return;
  e.preventDefault();
  if (zerlegen().name !== 'suche') location.hash = '#/suche';
  else if (jetzt && jetzt.seite.fokus) jetzt.seite.fokus();
});
window.addEventListener('hashchange', () => {
  zeigen();
});

zeigen();
statusLaden().then(() => {
  if (app.abgemeldet) return;
  ereignisStrom(['abgleich', 'abgleich_fortschritt', 'archiv', 'auftrag'], ereignis, () => {
    statusLaden();
    if (jetzt && jetzt.seite.wiederverbunden) jetzt.seite.wiederverbunden();
  });
});
