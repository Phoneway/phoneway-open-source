import {initElectronics} from './electronics.js';
import {initUnpacker} from './unpacker.js';
import {initWhiteboard} from './whiteboard.js';
import {initDownloads} from './downloads.js';
import {initShop} from './shop.js';

const $ = id => document.getElementById(id);
const tools = [
  ['downloads','Download Manager','Queue direct links, pause or resume transfers, track speed and save files.','url fetch internet download pause resume','#e6dffe',
    `<g transform="rotate(-9 100 94)"><path fill="#5941bf" d="M28 115l20-28h104l20 28v26q0 11-11 11H39q-11 0-11-11Z"/><path fill="#fcfcff" d="M29 115h43l9 13h38l9-13h43v26q0 10-10 10H39q-10 0-10-10Z"/><path fill="#a88aff" d="M80 21h40v47h25l-45 45-45-45h25Z"/><path fill="#7352e3" stroke="none" d="M104 70h36l-40 40-11-11 15-15Z"/><path d="M89 32v28" stroke="white" stroke-width="6"/><circle cx="150" cy="133" r="4" fill="#75daae"/></g>`],
  ['unpack','File Unpacker','Open ZIP, TAR and GZIP archives, preview files and extract them locally.','gz tar zip decompress compressed folder unzip preview','#ffedbd',
    `<g transform="rotate(8 100 90)"><path fill="#e99532" d="M29 135V43q0-10 10-10h41l15 16h58q10 0 10 10v76Z"/><path fill="white" d="M41 89V63h110v26"/><path fill="#ffcd50" d="M18 75h164l-12 64q-2 10-12 10H42q-10 0-12-10Z"/><path d="M30 85h36" stroke="white" stroke-width="6"/><path stroke-width="16" stroke-dasharray="3 6" d="M96 76v71M104 81v66"/><rect x="86" y="89" width="28" height="19" rx="5" fill="white"/><path fill="#fffcf3" d="M94 99h12l5 24H89Z"/><path d="M98 116h4"/></g>`],
  ['board','Digital Whiteboard','Sketch, annotate, keep multiple pages and save a project or PNG.','draw writing paint pen canvas pages shapes','#cef2e4',
    `<g transform="rotate(-7 100 88)"><rect x="25" y="34" width="144" height="116" rx="11" fill="#39ac91"/><rect x="25" y="29" width="144" height="112" rx="10" fill="#fafffc"/><path d="M43 101C66 19 109 49 67 97s38-51 30-10-9 6 20 8" fill="none" stroke="#1c937c" stroke-width="6"/><path d="M41 122h54" opacity=".3"/></g><g transform="rotate(34 146 93)"><rect x="133" y="27" width="26" height="108" rx="6" fill="#ffbd66"/><path d="M133 125h26l-13 31Z" fill="white"/><path d="M133 49h26m-26 9h26M146 145v9"/><path stroke="#fff1bf" d="M141 65v51"/></g>`],
  ['electronics','Electronics Toolkit','Use 51 engineering calculators for circuits, components, batteries and PCB estimates.','led divider resistance ohm watts amps circuit bands colors pcb battery','#ffded2',
    `<g transform="rotate(12 100 90)"><path stroke-width="8" d="M69 22v136m21-136v136m21-136v136m21-136v136M30 59h140M30 80h140M30 101h140M30 122h140"/><rect x="43" y="36" width="114" height="114" rx="14" fill="#bf5641"/><rect x="43" y="30" width="114" height="114" rx="14" fill="#ff8c70"/><rect x="58" y="45" width="84" height="84" rx="9" fill="#fff3e9"/><circle cx="69" cy="56" r="2"/><path fill="#ffd450" d="M103 57 79 92h18l-4 25 28-38h-18Z"/></g>`],
  ['shop','Shop Management','Keep customers, stock, sales, repair jobs, payments and invoices in this browser.','shop store inventory sales invoice repair customer stock payment billing','#d9ecff',
    `<g transform="rotate(-6 100 92)"><path fill="#2f6fbf" d="M34 78h132v62q0 10-10 10H44q-10 0-10-10Z"/><path fill="#f7fbff" d="M46 92h48v28H46Zm60 0h48v18h-48Z"/><path fill="#7eb6f2" d="M28 78 46 42h108l18 36Z"/><path fill="#ffd36a" d="M46 42h22l-8 36H38Zm44 0h22l-4 36H86Zm44 0h22l8 36h-22Z"/><rect x="88" y="108" width="24" height="32" rx="3" fill="#1d4f8c"/></g>`]
];

for (const [id,title,desc,keywords,tint,art] of tools) {
  const a = document.createElement('a');
  a.href = '#'+id; a.className = 'card'; a.style.setProperty('--t', tint);
  a.dataset.key = (title+' '+desc+' '+keywords).toLowerCase();
  a.innerHTML = `<h2>${title}</h2><p>${desc}</p><div class="open"><b>→</b>Open tool</div>
  <svg class="art" aria-hidden="true" viewBox="0 0 200 180" stroke="#202232" stroke-linejoin="round" stroke-linecap="round" stroke-width="4"><ellipse cx="101" cy="161" rx="65" ry="7" fill="#1d1a36" opacity=".11" stroke="none"/>${art}<path d="M24 14v16m-8-8h16m145 124v12m-6-6h12" stroke-width="3.5"/><circle cx="176" cy="27" r="4" fill="#fff" stroke-width="3"/></svg>`;
  $('grid').append(a);
}

$('search').oninput = () => {
  let any = false;
  for (const a of $('grid').children) {
    a.hidden = !a.dataset.key.includes($('search').value.trim().toLowerCase());
    any ||= !a.hidden;
  }
  $('empty').hidden = any;
};
$('search').onkeydown = e => { if (e.key === 'Enter') document.querySelector('.card:not([hidden])')?.click(); };
document.addEventListener('keydown', e => {
  if (e.key === '/' && !$('home').hidden && e.target !== $('search')) { e.preventDefault(); $('search').focus(); }
});

function route() {
  const tool = tools.find(t => '#'+t[0] === location.hash);
  $('home').hidden = !!tool;
  document.querySelector('.back').hidden = !tool;
  for (const [id] of tools) $(id).hidden = tool?.[0] !== id;
  if (!tool) { $('search').value = ''; $('search').oninput(); }
  document.title = (tool ? tool[1]+' · ' : '') + 'Phoneway Tools';
  scrollTo(0,0);
}
window.addEventListener('hashchange', route);
route();

try { document.body.classList.toggle('dark', localStorage.getItem('phoneway-theme') === 'dark'); } catch {}
$('theme').onclick = () => {
  const dark = document.body.classList.toggle('dark');
  try { localStorage.setItem('phoneway-theme', dark ? 'dark' : 'light'); } catch {}
};

initDownloads($('downloads-app'));
initUnpacker($('unpack-app'));
initWhiteboard($('board-app'));
initElectronics($('electronics-app'));
initShop($('shop-app'));
