const MAX_ARCHIVE = 250 * 1048576;
const MAX_FILE = 200 * 1048576;
const MAX_ENTRIES = 10000;
const crcTable = Uint32Array.from({length:256}, (_,n) => { for (let i=0;i<8;i++) n = (n>>>1) ^ ((n&1) ? 0xedb88320 : 0); return n>>>0; });

export function crc32(bytes) {
  let crc = -1;
  for (let i=0;i<bytes.length;i++) crc = (crc>>>8) ^ crcTable[(crc ^ bytes[i]) & 255];
  return (~crc) >>> 0;
}

const u16 = (v,i) => v.getUint16(i, true);
const u32 = (v,i) => v.getUint32(i, true);
const u64 = (v,i) => {
  const n = v.getUint32(i, true) + v.getUint32(i+4, true) * 2**32;
  if (!Number.isSafeInteger(n)) throw Error('Archive uses values too large for this browser.');
  return n;
};

function decodeName(bytes, utf8) {
  try { return new TextDecoder(utf8 ? 'utf-8' : 'utf-8', {fatal:false}).decode(bytes); }
  catch { return new TextDecoder('latin1').decode(bytes); }
}

function extraZip64(extra, need) {
  let i = 0;
  while (i + 4 <= extra.length) {
    const id = extra[i] | extra[i+1]<<8;
    const size = extra[i+2] | extra[i+3]<<8;
    if (i + 4 + size > extra.length) break;
    if (id === 1) {
      const view = new DataView(extra.buffer, extra.byteOffset + i + 4, size);
      const out = {};
      let o = 0;
      if (need.size && o+8 <= size) { out.size = u64(view, o); o += 8; }
      if (need.packed && o+8 <= size) { out.packed = u64(view, o); o += 8; }
      if (need.offset && o+8 <= size) { out.offset = u64(view, o); o += 8; }
      return out;
    }
    i += 4 + size;
  }
  return {};
}

function findEocd(view) {
  const min = Math.max(0, view.byteLength - 65557);
  for (let i = view.byteLength - 22; i >= min; i--) {
    if (u32(view, i) === 0x06054b50 && i + 22 + u16(view, i+20) === view.byteLength) return i;
  }
  throw Error('This is not a valid ZIP archive.');
}

function zip64Info(view, eocd) {
  let entries = u16(view, eocd+10);
  let cdSize = u32(view, eocd+12);
  let cdOffset = u32(view, eocd+16);
  if (entries !== 0xffff && cdSize !== 0xffffffff && cdOffset !== 0xffffffff) return {entries, cdSize, cdOffset};
  const locator = eocd - 20;
  if (locator < 0 || u32(view, locator) !== 0x07064b50) throw Error('ZIP64 locator is missing.');
  const zip64 = u64(view, locator+8);
  if (zip64 + 56 > view.byteLength || u32(view, zip64) !== 0x06064b50) throw Error('ZIP64 end record is invalid.');
  return {entries: u64(view, zip64+32), cdSize: u64(view, zip64+40), cdOffset: u64(view, zip64+48)};
}

export function listZip(buffer) {
  const view = new DataView(buffer);
  if (buffer.byteLength < 22) throw Error('This is not a valid ZIP archive.');
  const eocd = findEocd(view);
  if (u16(view, eocd+4) || u16(view, eocd+6)) throw Error('Multi-disk ZIP archives are unsupported.');
  const {entries, cdOffset} = zip64Info(view, eocd);
  if (entries > MAX_ENTRIES) throw Error(`This archive has more than ${MAX_ENTRIES} entries.`);
  let i = cdOffset;
  const items = [];
  for (let n=0; n<entries; n++) {
    if (i + 46 > buffer.byteLength || u32(view, i) !== 0x02014b50) throw Error('The ZIP directory is damaged.');
    const flag = u16(view, i+8), method = u16(view, i+10), crc = u32(view, i+16);
    let packed = u32(view, i+20), size = u32(view, i+24), offset = u32(view, i+42);
    const nameLen = u16(view, i+28), extraLen = u16(view, i+30), commentLen = u16(view, i+32);
    if (i + 46 + nameLen + extraLen + commentLen > buffer.byteLength) throw Error('The ZIP directory is damaged.');
    const nameBytes = new Uint8Array(buffer, i+46, nameLen);
    const extra = new Uint8Array(buffer, i+46+nameLen, extraLen);
    const zip64 = extraZip64(extra, {size: size===0xffffffff, packed: packed===0xffffffff, offset: offset===0xffffffff});
    if (size===0xffffffff) size = zip64.size;
    if (packed===0xffffffff) packed = zip64.packed;
    if (offset===0xffffffff) offset = zip64.offset;
    const name = decodeName(nameBytes, flag & 0x800);
    const directory = name.endsWith('/');
    let reason = '';
    if (flag & 1) reason = 'Encrypted';
    else if (![0,8].includes(method)) reason = 'Unsupported compression';
    else if (size > MAX_FILE) reason = 'Over 200 MiB';
    if (!directory) {
      if (offset + 30 > buffer.byteLength || u32(view, offset) !== 0x04034b50) throw Error('A ZIP local header is damaged.');
      const localName = u16(view, offset+26), localExtra = u16(view, offset+28);
      const start = offset + 30 + localName + localExtra;
      if (start + packed > buffer.byteLength) throw Error('A ZIP entry is truncated.');
      items.push({name, method, size, packed, crc, start, directory:false, reason, kind:'zip'});
    } else items.push({name, method, size:0, packed:0, crc:0, start:0, directory:true, reason:'', kind:'zip'});
    i += 46 + nameLen + extraLen + commentLen;
  }
  return items.filter(item => !item.directory);
}

async function inflate(bytes, format) {
  if (typeof DecompressionStream === 'undefined') throw Error('This browser cannot decompress archives.');
  const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream(format));
  const reader = stream.getReader();
  const chunks = [];
  let total = 0;
  while (true) {
    const {done, value} = await reader.read();
    if (done) break;
    total += value.length;
    if (total > MAX_FILE) { await reader.cancel(); throw Error('Extracted file exceeds 200 MiB.'); }
    chunks.push(value);
  }
  const out = new Uint8Array(total);
  let offset = 0;
  for (const chunk of chunks) { out.set(chunk, offset); offset += chunk.length; }
  return out;
}

export async function extractZipEntry(buffer, entry) {
  if (entry.reason) throw Error(entry.reason);
  const packed = new Uint8Array(buffer, entry.start, entry.packed);
  const data = entry.method === 0 ? packed.slice() : await inflate(packed, 'deflate-raw');
  if (data.length !== entry.size) throw Error('Extracted size does not match the archive.');
  if (crc32(data) !== entry.crc) throw Error('CRC check failed. The file is damaged.');
  return data;
}

function tarString(bytes) {
  const end = bytes.indexOf(0);
  return new TextDecoder().decode(end >= 0 ? bytes.subarray(0, end) : bytes).trim();
}
function tarOctal(bytes) {
  const text = tarString(bytes).replace(/\0/g,'').trim();
  if (!text) return 0;
  if (bytes[0] & 0x80) {
    let n = 0;
    for (let i=1;i<bytes.length;i++) n = n*256 + bytes[i];
    return n;
  }
  const n = parseInt(text, 8);
  if (!Number.isFinite(n)) throw Error('TAR header is damaged.');
  return n;
}

export function listTar(buffer) {
  const bytes = new Uint8Array(buffer);
  const items = [];
  let offset = 0, longName = '';
  while (offset + 512 <= bytes.length) {
    const header = bytes.subarray(offset, offset+512);
    if (header.every(b => b === 0)) break;
    const name = longName || (tarString(header.subarray(345, 500)) ? `${tarString(header.subarray(345,500))}/${tarString(header.subarray(0,100))}` : tarString(header.subarray(0,100)));
    longName = '';
    const size = tarOctal(header.subarray(124, 136));
    const type = header[156];
    const start = offset + 512;
    const padded = Math.ceil(size / 512) * 512;
    if (start + size > bytes.length) throw Error('TAR archive is truncated.');
    if (type === 76 || type === 0x4c) { // GNU long name
      longName = tarString(bytes.subarray(start, start+size));
    } else if (type === 0 || type === 48 || type === 0x30) {
      let reason = size > MAX_FILE ? 'Over 200 MiB' : '';
      items.push({name, method:'tar', size, packed:size, crc:0, start, directory:false, reason, kind:'tar'});
    }
    offset = start + padded;
    if (items.length > MAX_ENTRIES) throw Error(`This archive has more than ${MAX_ENTRIES} entries.`);
  }
  if (!items.length && bytes.length) throw Error('No files were found in this TAR archive.');
  return items;
}

export async function extractTarEntry(buffer, entry) {
  if (entry.reason) throw Error(entry.reason);
  return new Uint8Array(buffer, entry.start, entry.size).slice();
}

export function detectKind(name, buffer) {
  const lower = name.toLowerCase();
  const bytes = new Uint8Array(buffer);
  if (bytes.length >= 2 && bytes[0]===0x1f && bytes[1]===0x8b) return lower.endsWith('.tar.gz') || lower.endsWith('.tgz') ? 'tgz' : 'gzip';
  if (bytes.length >= 4 && bytes[0]===0x50 && bytes[1]===0x4b) return 'zip';
  if (bytes.length >= 262 && tarString(bytes.subarray(257, 262)) === 'ustar') return 'tar';
  if (lower.endsWith('.tar')) return 'tar';
  if (lower.endsWith('.zip')) return 'zip';
  if (lower.endsWith('.gz') || lower.endsWith('.gzip')) return 'gzip';
  throw Error('Choose a ZIP, ZIP64, TAR, TAR.GZ, TGZ or GZIP file.');
}

export async function openArchive(file) {
  if (file.size > MAX_ARCHIVE) throw Error('Choose an archive of 250 MiB or less.');
  let buffer = await file.arrayBuffer();
  let kind = detectKind(file.name, buffer);
  let display = file.name;
  if (kind === 'gzip' || kind === 'tgz') {
    const unpacked = await inflate(new Uint8Array(buffer), 'gzip');
    if (kind === 'tgz' || (unpacked.length >= 262 && tarString(unpacked.subarray(257,262)) === 'ustar')) {
      buffer = unpacked.buffer;
      kind = 'tar';
    } else {
      const outName = file.name.replace(/\.gz(ip)?$/i, '') || file.name + '.out';
      return {kind:'gzip', name:display, buffer, entries:[{name:outName, method:'gzip', size:unpacked.length, packed:file.size, crc:0, start:0, directory:false, reason:'', kind:'gzip', data:unpacked}]};
    }
  }
  const entries = kind === 'zip' ? listZip(buffer) : listTar(buffer);
  return {kind, name:display, buffer, entries};
}

export async function extractEntry(archive, entry) {
  if (entry.kind === 'gzip') return entry.data;
  if (entry.kind === 'zip') return extractZipEntry(archive.buffer, entry);
  return extractTarEntry(archive.buffer, entry);
}

function dosTime(date=new Date()) {
  const time = ((date.getHours()&31)<<11) | ((date.getMinutes()&63)<<5) | ((Math.floor(date.getSeconds()/2))&31);
  const day = (((date.getFullYear()-1980)&127)<<9) | (((date.getMonth()+1)&15)<<5) | (date.getDate()&31);
  return {time, day};
}

export function buildStoredZip(files) {
  const encoder = new TextEncoder();
  const locals = [], centrals = [];
  let offset = 0;
  const stamp = dosTime();
  for (const file of files) {
    const name = encoder.encode(file.name.replace(/\\/g,'/'));
    const data = file.data;
    const crc = crc32(data);
    const local = new Uint8Array(30 + name.length + data.length);
    const lv = new DataView(local.buffer);
    lv.setUint32(0, 0x04034b50, true); lv.setUint16(4, 20, true); lv.setUint16(6, 0x800, true);
    lv.setUint16(8, 0, true); lv.setUint16(10, stamp.time, true); lv.setUint16(12, stamp.day, true);
    lv.setUint32(14, crc, true); lv.setUint32(18, data.length, true); lv.setUint32(22, data.length, true);
    lv.setUint16(26, name.length, true); lv.setUint16(28, 0, true);
    local.set(name, 30); local.set(data, 30+name.length);
    const central = new Uint8Array(46 + name.length);
    const cv = new DataView(central.buffer);
    cv.setUint32(0, 0x02014b50, true); cv.setUint16(4, 20, true); cv.setUint16(6, 20, true); cv.setUint16(8, 0x800, true);
    cv.setUint16(10, 0, true); cv.setUint16(12, stamp.time, true); cv.setUint16(14, stamp.day, true);
    cv.setUint32(16, crc, true); cv.setUint32(20, data.length, true); cv.setUint32(24, data.length, true);
    cv.setUint16(28, name.length, true); cv.setUint32(42, offset, true);
    central.set(name, 46);
    locals.push(local); centrals.push(central); offset += local.length;
  }
  const cdSize = centrals.reduce((n,c)=>n+c.length, 0);
  const end = new Uint8Array(22);
  const ev = new DataView(end.buffer);
  ev.setUint32(0, 0x06054b50, true); ev.setUint16(8, files.length, true); ev.setUint16(10, files.length, true);
  ev.setUint32(12, cdSize, true); ev.setUint32(16, offset, true);
  const out = new Uint8Array(offset + cdSize + 22);
  let p = 0;
  for (const part of locals) { out.set(part, p); p += part.length; }
  for (const part of centrals) { out.set(part, p); p += part.length; }
  out.set(end, p);
  return out;
}

export function safeName(name) {
  return (name.split(/[\\/]/).pop() || 'file').replace(/[<>:"|?*\x00-\x1f\u202a-\u202e\u2066-\u2069]/g, '_');
}

export function safePath(name) {
  return name.replace(/\\/g,'/').split('/').filter(part => part && part !== '.' && part !== '..').map(safeName).join('/');
}

const bytesLabel = n => n<1024 ? n+' B' : n<1048576 ? (n/1024).toFixed(1)+' KiB' : (n/1048576).toFixed(2)+' MiB';

function saveBlob(data, name) {
  const blob = data instanceof Blob ? data : new Blob([data], {type:'application/octet-stream'});
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = safeName(name);
  document.body.append(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 30000);
}

function previewKind(name) {
  const lower = name.toLowerCase();
  if (/\.(png|jpe?g|gif|webp|bmp|svg)$/.test(lower)) return 'image';
  if (/\.(txt|md|json|csv|xml|html|css|js|svg|log|ini|py|c|cpp|h)$/.test(lower)) return 'text';
  return 'hex';
}

export function initUnpacker(root) {
  let archive = null, selected = 0, version = 0;
  root.innerHTML = `
    <input hidden id="archive" type="file" accept=".zip,.zipx,.gz,.gzip,.tar,.tgz,.tar.gz">
    <button class="drop" id="drop">Choose or drop a ZIP, TAR, TAR.GZ or GZIP file</button>
    <p>Inspect and extract files on your device. Nothing is uploaded.</p>
    <small>Up to 250 MiB per archive and 200 MiB per extracted file. ZIP/ZIP64 stored or deflated, TAR, TAR.GZ/TGZ and GZIP. Encrypted archives are listed but not extracted.</small>
    <div class="toolbar" style="margin-top:14px">
      <input class="grow" id="file-filter" type="search" placeholder="Filter files" aria-label="Filter files">
      <button id="extract-selected" disabled>Extract selected</button>
      <button id="extract-all" class="primary" disabled>Extract all as ZIP</button>
    </div>
    <p id="notice" role="status"></p>
    <div id="files"></div>
    <div id="preview" class="preview" hidden></div>`;

  const notice = root.querySelector('#notice');
  const filesBox = root.querySelector('#files');
  const preview = root.querySelector('#preview');

  async function showPreview(index) {
    selected = index;
    const entry = archive.entries[index];
    preview.hidden = false;
    preview.textContent = 'Reading preview…';
    try {
      const data = await extractEntry(archive, entry);
      const kind = previewKind(entry.name);
      if (kind === 'image') {
        const url = URL.createObjectURL(new Blob([data]));
        preview.replaceChildren();
        const img = document.createElement('img');
        img.alt = entry.name; img.src = url;
        preview.append(img);
        setTimeout(() => URL.revokeObjectURL(url), 30000);
      } else if (kind === 'text') {
        preview.textContent = new TextDecoder().decode(data.subarray(0, 8192)) + (data.length > 8192 ? '\n…' : '');
      } else {
        const slice = data.subarray(0, 256);
        preview.textContent = [...slice].map((b,i) => `${i%16===0 ? '\n'+i.toString(16).padStart(4,'0')+'  ' : ''}${b.toString(16).padStart(2,'0')}`).join(' ') + (data.length>256 ? '\n…' : '');
      }
    } catch (err) {
      preview.textContent = err.message || 'Preview unavailable.';
    }
    render();
  }

  function render() {
    if (!archive) { filesBox.replaceChildren(); return; }
    const q = root.querySelector('#file-filter').value.trim().toLowerCase();
    const rows = archive.entries.map((entry, index) => ({entry, index})).filter(({entry}) => !q || entry.name.toLowerCase().includes(q));
    filesBox.innerHTML = `<table class="file-table"><thead><tr><th>Name</th><th>Size</th><th>Status</th><th></th></tr></thead><tbody>${
      rows.map(({entry,index}) => `<tr data-index="${index}" style="${index===selected?'background:var(--soft)':''}"><td>${entry.name.replace(/[&<>]/g, s => ({'&':'&amp;','<':'&lt;','>':'&gt;'}[s]))}</td><td>${bytesLabel(entry.size)}</td><td>${entry.reason || archive.kind.toUpperCase()}</td><td>${entry.reason ? '' : `<button data-act="preview">Preview</button> <button data-act="extract">Extract</button>`}</td></tr>`).join('')
    }</tbody></table>`;
  }

  async function load(file) {
    if (!file) return;
    const current = ++version;
    archive = null; preview.hidden = true; filesBox.replaceChildren();
    notice.textContent = 'Reading…';
    root.querySelector('#extract-all').disabled = true;
    root.querySelector('#extract-selected').disabled = true;
    try {
      const opened = await openArchive(file);
      if (current !== version) return;
      archive = opened; selected = 0;
      notice.textContent = `${file.name} · ${archive.entries.length} file${archive.entries.length===1?'':'s'} · ${archive.kind.toUpperCase()}`;
      const usable = archive.entries.some(e => !e.reason);
      root.querySelector('#extract-all').disabled = !usable;
      root.querySelector('#extract-selected').disabled = !usable;
      render();
    } catch (err) {
      if (current === version) notice.textContent = err.message || 'Could not read this archive.';
    }
  }

  async function extractOne(index) {
    const entry = archive.entries[index];
    notice.textContent = `Extracting ${entry.name}…`;
    const data = await extractEntry(archive, entry);
    saveBlob(data, entry.name);
    notice.textContent = `${entry.name} · ${bytesLabel(data.length)} · Extracted`;
  }

  root.querySelector('#drop').onclick = () => root.querySelector('#archive').click();
  root.querySelector('#archive').onchange = e => { load(e.target.files[0]); e.target.value=''; };
  root.querySelector('#drop').ondragover = e => { e.preventDefault(); root.querySelector('#drop').classList.add('over'); };
  root.querySelector('#drop').ondragleave = () => root.querySelector('#drop').classList.remove('over');
  root.querySelector('#drop').ondrop = e => { e.preventDefault(); root.querySelector('#drop').classList.remove('over'); load(e.dataTransfer.files[0]); };
  root.querySelector('#file-filter').oninput = render;
  filesBox.onclick = async e => {
    const row = e.target.closest('tr'); if (!row) return;
    const index = Number(row.dataset.index);
    if (e.target.dataset.act === 'preview') return showPreview(index);
    if (e.target.dataset.act === 'extract') {
      try { await extractOne(index); } catch (err) { notice.textContent = err.message; }
    } else showPreview(index);
  };
  root.querySelector('#extract-selected').onclick = async () => {
    if (!archive) return;
    try { await extractOne(selected); } catch (err) { notice.textContent = err.message; }
  };
  root.querySelector('#extract-all').onclick = async () => {
    if (!archive) return;
    notice.textContent = 'Extracting all files…';
    try {
      const files = [];
      for (const entry of archive.entries) {
        if (entry.reason) continue;
        files.push({name: safePath(entry.name) || safeName(entry.name), data: await extractEntry(archive, entry)});
      }
      if (!files.length) throw Error('No extractable files.');
      saveBlob(buildStoredZip(files), archive.name.replace(/\.[^.]+$/, '') + '-extracted.zip');
      notice.textContent = `Packed ${files.length} extracted file${files.length===1?'':'s'} into a ZIP download.`;
    } catch (err) { notice.textContent = err.message; }
  };
}
