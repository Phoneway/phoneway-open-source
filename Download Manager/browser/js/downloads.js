const MAX_TOTAL = 512 * 1048576;
const CONCURRENCY = 3;

function bytesLabel(n) {
  if (!Number.isFinite(n) || n < 0) return 'unknown size';
  if (n < 1024) return `${n} B`;
  if (n < 1048576) return `${(n/1024).toFixed(1)} KiB`;
  return `${(n/1048576).toFixed(2)} MiB`;
}

function safeName(name) {
  return (String(name).split(/[\\/]/).pop() || 'download').replace(/[<>:"|?*\x00-\x1f\u202a-\u202e\u2066-\u2069]/g, '_');
}

function filenameFrom(url, response) {
  const disp = response.headers.get('content-disposition') || '';
  const utf = disp.match(/filename\*=UTF-8''([^;]+)/i);
  const plain = disp.match(/filename="?([^"]+)"?/i);
  let name = '';
  try { name = decodeURIComponent((utf?.[1] || plain?.[1] || '').trim()); } catch { name = (plain?.[1] || '').trim(); }
  if (!name) {
    try { name = decodeURIComponent(new URL(url).pathname.split('/').pop() || 'download'); } catch { name = 'download'; }
  }
  return safeName(name || 'download');
}

function saveBlob(blob, name) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = name;
  document.body.append(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 30000);
}

export function parseDownloadUrl(text) {
  let url;
  try { url = new URL(String(text).trim()); } catch { throw Error('Enter a valid HTTP or HTTPS file link.'); }
  if (!['http:','https:'].includes(url.protocol) || url.username || url.password)
    throw Error('Enter a valid HTTP or HTTPS file link without login details.');
  return url;
}

export function initDownloads(root) {
  root.innerHTML = `
    <form class="flex" id="links">
      <input class="grow" required type="url" placeholder="https://example.com/file.pdf" aria-label="Direct file URL" id="link">
      <button class="primary">Add to queue</button>
    </form>
    <p>Queue direct HTTP or HTTPS file links. Up to ${CONCURRENCY} downloads run together. Pause keeps received bytes when the server supports Range requests.</p>
    <small>512 MiB total in this tab. Sites that block browser access (CORS) cannot be fetched here; use Open link for those files. Keep this tab open while downloading.</small>
    <div class="toolbar" style="margin-top:12px">
      <button type="button" id="pause-all">Pause all</button>
      <button type="button" id="resume-all">Resume all</button>
      <button type="button" id="clear-done">Clear completed</button>
    </div>
    <p id="error" role="alert"></p>
    <div id="queue"></div>`;

  const tasks = [];
  let stored = 0;

  const activeCount = () => tasks.filter(t => t.state === 'busy').length;

  function renderTask(task) {
    task.status.textContent = task.message;
    task.meter.hidden = task.state !== 'busy' && task.state !== 'paused';
    if (task.total) { task.meter.max = task.total; task.meter.value = task.received; }
    else task.meter.removeAttribute('value');
    task.speed.textContent = task.state === 'busy' ? `${bytesLabel(task.rate)}/s${task.eta ? ` · ${task.eta}s left` : ''}` : '';
    task.pauseBtn.hidden = task.state !== 'busy';
    task.resumeBtn.hidden = !(task.state === 'paused' || task.state === 'stopped');
    task.saveBtn.hidden = task.state !== 'ready';
    task.open.hidden = task.state === 'queued' || task.state === 'busy';
  }

  function pump() {
    while (activeCount() < CONCURRENCY) {
      const next = tasks.find(t => t.state === 'queued');
      if (!next) return;
      start(next);
    }
  }

  async function start(task) {
    task.state = 'busy';
    task.controller = new AbortController();
    task.message = task.received ? 'Resuming…' : 'Connecting…';
    renderTask(task);
    const headers = {};
    if (task.received) headers.Range = `bytes=${task.received}-`;
    const started = Date.now();
    const already = task.received;
    try {
      const response = await fetch(task.url, {credentials:'omit', referrerPolicy:'no-referrer', signal:task.controller.signal, headers});
      if (response.status === 416) throw Error('range');
      if (!response.ok && response.status !== 206) throw Error('http');
      const type = response.headers.get('content-type') || '';
      if (type.includes('text/html')) throw Error('html');
      if (task.received && response.status !== 206) { task.chunks = []; task.received = 0; stored -= already; }
      if (!task.nameLocked) { task.name = filenameFrom(task.url, response); task.title.textContent = task.name; task.nameLocked = true; }
      const length = Number(response.headers.get('content-length'));
      if (response.status === 206) {
        const range = response.headers.get('content-range') || '';
        const total = Number(range.split('/')[1]);
        if (total) task.total = total;
      } else if (length) task.total = length;
      if (task.total && stored - task.received + task.total > MAX_TOTAL) throw Error('limit');
      if (!response.body) throw Error('http');
      const reader = response.body.getReader();
      while (true) {
        const {done, value} = await reader.read();
        if (done) break;
        task.chunks.push(value);
        task.received += value.length;
        stored += value.length;
        if (stored > MAX_TOTAL) { await reader.cancel(); throw Error('limit'); }
        const elapsed = Math.max(0.2, (Date.now()-started)/1000);
        task.rate = (task.received - already) / elapsed;
        task.eta = task.total && task.rate ? Math.max(0, Math.round((task.total - task.received)/task.rate)) : 0;
        task.message = `${bytesLabel(task.received)}${task.total ? ' of '+bytesLabel(task.total) : ''} received`;
        renderTask(task);
      }
      task.blob = new Blob(task.chunks, {type:'application/octet-stream'});
      task.state = 'ready';
      task.message = `${bytesLabel(task.blob.size)} · Ready to save`;
    } catch (err) {
      if (task.controller.signal.aborted && task.pauseRequested) {
        task.state = 'paused';
        task.message = `${bytesLabel(task.received)} · Paused`;
      } else if (task.controller.signal.aborted) {
        task.state = 'stopped';
        task.message = 'Cancelled';
      } else {
        task.state = 'stopped';
        task.message = err.message === 'limit' ? 'Queue size limit reached. Remove saved items or open the link.'
          : err.message === 'html' ? 'This link opens a web page. Use a direct file URL.'
          : err.message === 'range' ? 'The server rejected resume. Retry to restart the download.'
          : 'Download blocked or unavailable. The site may not allow browser access. Open the link directly.';
      }
    } finally {
      task.pauseRequested = false;
      renderTask(task);
      pump();
    }
  }

  function add(urlText) {
    const url = parseDownloadUrl(urlText);
    const row = document.createElement('div'); row.className = 'row';
    const info = document.createElement('div'); info.className = 'grow';
    const title = document.createElement('div'); title.textContent = safeName(url.pathname.split('/').pop() || url.host);
    const status = document.createElement('small');
    const speed = document.createElement('small');
    const meter = document.createElement('progress'); meter.hidden = true;
    info.append(title, status, speed, meter); row.append(info);
    const task = {url:url.href, name:title.textContent, nameLocked:false, state:'queued', chunks:[], received:0, total:0, rate:0, eta:0, blob:null, message:'Queued', row, title, status, speed, meter};
    const button = (label, fn) => { const b = document.createElement('button'); b.textContent = label; b.onclick = fn; row.append(b); return b; };
    task.pauseBtn = button('Pause', () => { task.pauseRequested = true; task.controller?.abort(); });
    task.resumeBtn = button('Resume', () => { task.state = 'queued'; task.message = 'Queued'; renderTask(task); pump(); });
    task.saveBtn = button('Save', () => saveBlob(task.blob, task.name));
    task.saveBtn.classList.add('primary');
    task.open = document.createElement('a');
    Object.assign(task.open, {href:task.url, className:'button', textContent:'Open link ↗', target:'_blank', rel:'noreferrer noopener'});
    row.append(task.open);
    task.removeBtn = button('Remove', () => {
      task.pauseRequested = false; task.controller?.abort();
      stored -= task.received; tasks.splice(tasks.indexOf(task), 1); row.remove(); pump();
    });
    root.querySelector('#queue').append(row);
    tasks.push(task); renderTask(task); pump();
  }

  root.querySelector('#links').onsubmit = e => {
    e.preventDefault();
    root.querySelector('#error').textContent = '';
    try { add(root.querySelector('#link').value); root.querySelector('#link').value = ''; }
    catch (err) { root.querySelector('#error').textContent = err.message; }
  };
  root.querySelector('#pause-all').onclick = () => tasks.filter(t => t.state==='busy').forEach(t => { t.pauseRequested = true; t.controller?.abort(); });
  root.querySelector('#resume-all').onclick = () => { tasks.filter(t => t.state==='paused' || t.state==='stopped').forEach(t => { t.state='queued'; t.message='Queued'; renderTask(t); }); pump(); };
  root.querySelector('#clear-done').onclick = () => {
    [...tasks].filter(t => t.state==='ready').forEach(t => t.removeBtn.click());
  };
}
