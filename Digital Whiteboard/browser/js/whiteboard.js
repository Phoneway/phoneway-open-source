const WIDTH = 1800, HEIGHT = 1050;
const KEY = 'phoneway-whiteboard-doc';

function clone(value) { return JSON.parse(JSON.stringify(value)); }

function blankPage() {
  return {background:'#ffffff', pattern:'plain', items:[]};
}

function dist(a,b) { return Math.hypot(a.x-b.x, a.y-b.y); }

export function createDocument() {
  return {version:1, page:0, pages:[blankPage()]};
}

export function drawPattern(ctx, page) {
  ctx.fillStyle = page.background;
  ctx.fillRect(0,0,WIDTH,HEIGHT);
  ctx.save();
  ctx.strokeStyle = page.background === '#111827' || page.background === '#000000' ? '#ffffff33' : '#1d213022';
  ctx.lineWidth = 1;
  if (page.pattern === 'grid' || page.pattern === 'dots') {
    for (let x=40; x<WIDTH; x+=40) for (let y=40; y<HEIGHT; y+=40) {
      if (page.pattern === 'dots') { ctx.fillStyle = ctx.strokeStyle; ctx.fillRect(x,y,2,2); }
    }
    if (page.pattern === 'grid') {
      ctx.beginPath();
      for (let x=40; x<WIDTH; x+=40) { ctx.moveTo(x,0); ctx.lineTo(x,HEIGHT); }
      for (let y=40; y<HEIGHT; y+=40) { ctx.moveTo(0,y); ctx.lineTo(WIDTH,y); }
      ctx.stroke();
    }
  }
  if (page.pattern === 'ruled') {
    ctx.beginPath();
    for (let y=48; y<HEIGHT; y+=36) { ctx.moveTo(0,y); ctx.lineTo(WIDTH,y); }
    ctx.stroke();
  }
  ctx.restore();
}

function drawItem(ctx, item) {
  ctx.save();
  ctx.lineCap = 'round'; ctx.lineJoin = 'round';
  if (item.type === 'stroke' || item.type === 'highlight' || item.type === 'erase') {
    ctx.globalAlpha = item.type === 'highlight' ? 0.35 : 1;
    ctx.strokeStyle = item.type === 'erase' ? '#0000' : item.color;
    ctx.globalCompositeOperation = item.type === 'erase' ? 'destination-out' : 'source-over';
    ctx.lineWidth = item.width;
    ctx.beginPath();
    item.points.forEach((p,i) => i ? ctx.lineTo(p.x,p.y) : ctx.moveTo(p.x,p.y));
    if (item.points.length === 1) ctx.lineTo(item.points[0].x+0.01, item.points[0].y);
    ctx.stroke();
  } else if (item.type === 'line' || item.type === 'arrow') {
    ctx.strokeStyle = item.color; ctx.fillStyle = item.color; ctx.lineWidth = item.width;
    ctx.beginPath(); ctx.moveTo(item.x1, item.y1); ctx.lineTo(item.x2, item.y2); ctx.stroke();
    if (item.type === 'arrow') {
      const angle = Math.atan2(item.y2-item.y1, item.x2-item.x1);
      ctx.beginPath();
      ctx.moveTo(item.x2, item.y2);
      ctx.lineTo(item.x2 - 18*Math.cos(angle-0.4), item.y2 - 18*Math.sin(angle-0.4));
      ctx.lineTo(item.x2 - 18*Math.cos(angle+0.4), item.y2 - 18*Math.sin(angle+0.4));
      ctx.closePath(); ctx.fill();
    }
  } else if (item.type === 'rect') {
    ctx.strokeStyle = item.color; ctx.lineWidth = item.width;
    ctx.strokeRect(Math.min(item.x1,item.x2), Math.min(item.y1,item.y2), Math.abs(item.x2-item.x1), Math.abs(item.y2-item.y1));
  } else if (item.type === 'ellipse') {
    ctx.strokeStyle = item.color; ctx.lineWidth = item.width;
    ctx.beginPath();
    ctx.ellipse((item.x1+item.x2)/2, (item.y1+item.y2)/2, Math.abs(item.x2-item.x1)/2, Math.abs(item.y2-item.y1)/2, 0, 0, Math.PI*2);
    ctx.stroke();
  } else if (item.type === 'text') {
    ctx.fillStyle = item.color;
    ctx.font = `${Math.max(16, item.width*4)}px "Segoe UI", sans-serif`;
    ctx.fillText(item.text, item.x, item.y);
  }
  ctx.restore();
}

export function paintPage(canvas, page) {
  const ctx = canvas.getContext('2d');
  const background = document.createElement('canvas');
  const layer = document.createElement('canvas');
  background.width = layer.width = WIDTH;
  background.height = layer.height = HEIGHT;
  drawPattern(background.getContext('2d'), page);
  const lctx = layer.getContext('2d');
  for (const item of page.items) drawItem(lctx, item);
  ctx.clearRect(0,0,WIDTH,HEIGHT);
  ctx.drawImage(background, 0, 0);
  ctx.drawImage(layer, 0, 0);
}

export function initWhiteboard(root) {
  root.innerHTML = `
    <div class="toolbar">
      <button data-tool="pen" aria-pressed="true">Pen</button>
      <button data-tool="highlight" aria-pressed="false">Highlighter</button>
      <button data-tool="erase" aria-pressed="false">Eraser</button>
      <button data-tool="line" aria-pressed="false">Line</button>
      <button data-tool="arrow" aria-pressed="false">Arrow</button>
      <button data-tool="rect" aria-pressed="false">Rectangle</button>
      <button data-tool="ellipse" aria-pressed="false">Ellipse</button>
      <button data-tool="text" aria-pressed="false">Text</button>
      <input type="color" id="wb-color" value="#382598" aria-label="Pen color">
      <input type="range" id="wb-size" min="2" max="50" value="6" aria-label="Brush size">
      <select id="wb-bg" aria-label="Background"><option value="#ffffff">White</option><option value="#fff7d6">Paper</option><option value="#111827">Blackboard</option></select>
      <select id="wb-pattern" aria-label="Pattern"><option value="plain">Plain</option><option value="grid">Grid</option><option value="ruled">Ruled</option><option value="dots">Dots</option></select>
    </div>
    <div class="toolbar">
      <button id="wb-undo" disabled>Undo</button>
      <button id="wb-redo" disabled>Redo</button>
      <button id="wb-clear">Clear</button>
      <button id="wb-add">Add page</button>
      <button id="wb-dup">Duplicate page</button>
      <button id="wb-save">Save project</button>
      <button id="wb-open">Open project</button>
      <input hidden id="wb-file" type="file" accept=".json,application/json">
      <button id="wb-png" class="primary">Save PNG</button>
    </div>
    <p class="note">Draw with a mouse, stylus or finger. The board autosaves in this browser. Save a project file to keep a copy you can reopen later.</p>
    <div class="board-wrap"><canvas id="canvas" width="${WIDTH}" height="${HEIGHT}" aria-label="Drawing area"></canvas></div>
    <div class="pages" id="wb-pages"></div>`;

  const canvas = root.querySelector('#canvas');
  let doc = createDocument();
  try {
    const saved = JSON.parse(localStorage.getItem(KEY) || 'null');
    if (saved?.pages?.length) doc = saved;
  } catch {}
  let tool = 'pen', active = null, draft = null;
  const undo = [], redo = [];

  const page = () => doc.pages[doc.page] || doc.pages[0];
  const snapshot = () => { undo.push(clone(doc)); if (undo.length > 80) undo.shift(); redo.length = 0; };
  const persist = () => { try { localStorage.setItem(KEY, JSON.stringify(doc)); } catch {} };
  const controls = () => {
    root.querySelector('#wb-undo').disabled = !undo.length;
    root.querySelector('#wb-redo').disabled = !redo.length;
    root.querySelector('#wb-pages').innerHTML = doc.pages.map((_,i) => `<button data-page="${i}" aria-pressed="${i===doc.page}">${i+1}</button>`).join('');
    root.querySelector('#wb-bg').value = page().background;
    root.querySelector('#wb-pattern').value = page().pattern;
  };
  const redraw = () => { paintPage(canvas, page()); controls(); persist(); };

  const point = e => {
    const r = canvas.getBoundingClientRect();
    return {x:(e.clientX-r.left)*WIDTH/r.width, y:(e.clientY-r.top)*HEIGHT/r.height};
  };

  root.querySelector('.toolbar').onclick = e => {
    const btn = e.target.closest('button[data-tool]'); if (!btn) return;
    tool = btn.dataset.tool;
    root.querySelectorAll('button[data-tool]').forEach(b => b.setAttribute('aria-pressed', b===btn));
  };
  root.querySelector('#wb-color').oninput = () => { if (tool==='erase') { tool='pen'; root.querySelectorAll('button[data-tool]').forEach(b => b.setAttribute('aria-pressed', b.dataset.tool==='pen')); } };
  root.querySelector('#wb-bg').onchange = e => { snapshot(); page().background = e.target.value; redraw(); };
  root.querySelector('#wb-pattern').onchange = e => { snapshot(); page().pattern = e.target.value; redraw(); };

  canvas.onpointerdown = e => {
    if (active !== null || e.button !== 0) return;
    active = e.pointerId; canvas.setPointerCapture(active);
    const p = point(e);
    const color = root.querySelector('#wb-color').value;
    const width = Number(root.querySelector('#wb-size').value) * (tool==='erase' ? 4 : tool==='highlight' ? 2 : 1);
    snapshot();
    if (tool === 'text') {
      const text = prompt('Annotation text');
      if (text) page().items.push({type:'text', text, color, width, x:p.x, y:p.y});
      else undo.pop();
      active = null; redraw(); return;
    }
    if (tool === 'pen' || tool === 'highlight' || tool === 'erase') draft = {type: tool==='pen'?'stroke':tool, color, width, points:[p]};
    else draft = {type:tool, color, width, x1:p.x, y1:p.y, x2:p.x, y2:p.y};
    page().items.push(draft); redraw();
  };
  canvas.onpointermove = e => {
    if (active !== e.pointerId || !draft) return;
    const p = point(e);
    if (draft.points) {
      if (dist(draft.points.at(-1), p) < 0.8) return;
      draft.points.push(p);
    } else { draft.x2 = p.x; draft.y2 = p.y; }
    paintPage(canvas, page());
  };
  const finish = e => {
    if (e.pointerId !== active) return;
    active = null; draft = null; redraw();
  };
  canvas.onpointerup = finish;
  canvas.onlostpointercapture = finish;

  root.querySelector('#wb-undo').onclick = () => { if (!undo.length) return; redo.push(clone(doc)); doc = undo.pop(); redraw(); };
  root.querySelector('#wb-redo').onclick = () => { if (!redo.length) return; undo.push(clone(doc)); doc = redo.pop(); redraw(); };
  root.querySelector('#wb-clear').onclick = () => { if (!page().items.length || !confirm('Clear this page?')) return; snapshot(); page().items = []; redraw(); };
  root.querySelector('#wb-add').onclick = () => { snapshot(); doc.pages.push(blankPage()); doc.page = doc.pages.length-1; redraw(); };
  root.querySelector('#wb-dup').onclick = () => { snapshot(); doc.pages.splice(doc.page+1, 0, clone(page())); doc.page += 1; redraw(); };
  root.querySelector('#wb-pages').onclick = e => { const btn = e.target.closest('button'); if (!btn) return; doc.page = Number(btn.dataset.page); redraw(); };
  root.querySelector('#wb-png').onclick = () => canvas.toBlob(blob => {
    const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = `phoneway-whiteboard-page-${doc.page+1}.png`;
    document.body.append(a); a.click(); a.remove(); setTimeout(()=>URL.revokeObjectURL(a.href), 30000);
  });
  root.querySelector('#wb-save').onclick = () => {
    const blob = new Blob([JSON.stringify(doc)], {type:'application/json'});
    const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = 'phoneway-whiteboard.json';
    document.body.append(a); a.click(); a.remove(); setTimeout(()=>URL.revokeObjectURL(a.href), 30000);
  };
  root.querySelector('#wb-open').onclick = () => root.querySelector('#wb-file').click();
  root.querySelector('#wb-file').onchange = async e => {
    const file = e.target.files[0]; e.target.value = '';
    if (!file) return;
    try {
      const next = JSON.parse(await file.text());
      if (!next?.pages?.length) throw Error();
      snapshot(); doc = next; redraw();
    } catch { alert('Choose a Phoneway whiteboard project file.'); }
  };
  document.addEventListener('keydown', e => {
    if (root.closest('section')?.hidden) return;
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase()==='z') { e.preventDefault(); root.querySelector('#wb-undo').click(); }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase()==='y') { e.preventDefault(); root.querySelector('#wb-redo').click(); }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase()==='s') { e.preventDefault(); root.querySelector('#wb-save').click(); }
  });
  redraw();
}
