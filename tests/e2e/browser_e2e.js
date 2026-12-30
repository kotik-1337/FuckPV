#!/usr/bin/env node
/* browser_e2e.js — T-232: браузерная e2e-приёмка WASM-бандла FuckPV (WebGL1).
 *
 * Zero-npm harness (Node 22: global fetch/WebSocket, built-in zlib/child_process):
 *   1. поднимает локальный HTTP-сервер над web-bundle (не file://);
 *   2. запускает установленный Chrome/Edge в headless-режиме с CDP;
 *   3. проходит сценарии: загрузка race_ring/bando, пресет, 404/пустой/битый
 *      .mtlvl, клавиатура, смоделированный Gamepad, WebHID-кнопка, сохранение
 *      и повторное чтение localStorage, повреждённый ключ настроек, пауза/выход,
 *      память/время загрузки/кадры; снимает скриншоты и считает статистику
 *      пикселей canvas (не чёрный ли).
 *
 * Использование:
 *   node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle \
 *        --out build/wasm-release/e2e-evidence [--chrome <path>] [--timeout 60000]
 *
 * Результат: <out>/result.json, <out>/*.png. Код возврата 0 — все проверки
 * прошли, 1 — есть провалившиеся проверки (BLOCKER/дефекты), 2 — ошибка запуска.
 */
'use strict';

const http = require('http');
const fs = require('fs');
const path = require('path');
const os = require('os');
const zlib = require('zlib');
const { spawn, spawnSync } = require('child_process');

/* ------------------------------- args -------------------------------- */
function parseArgs(argv) {
  const out = {};
  for (let i = 2; i < argv.length; i++) {
    const a = argv[i];
    if (a.startsWith('--')) {
      const k = a.slice(2);
      const v = argv[i + 1] && !argv[i + 1].startsWith('--') ? argv[++i] : true;
      out[k] = v;
    }
  }
  return out;
}
const args = parseArgs(process.argv);
const ROOT = path.resolve(__dirname, '..', '..');
const BUNDLE = path.resolve(args.bundle || path.join(ROOT, 'build', 'wasm-release', 'web-bundle'));
const OUT = path.resolve(args.out || path.join(ROOT, 'build', 'wasm-release', 'e2e-evidence'));
const TIMEOUT_MS = parseInt(args.timeout || '60000', 10);

function findChrome() {
  if (args.chrome && fs.existsSync(args.chrome)) return args.chrome;
  const candidates = [
    process.env.CHROME_PATH,
    'C:/Program Files/Google/Chrome/Application/chrome.exe',
    'C:/Program Files (x86)/Google/Chrome/Application/chrome.exe',
    'C:/Program Files/Microsoft/Edge/Application/msedge.exe',
    'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
    '/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser',
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'
  ].filter(Boolean);
  for (const c of candidates) if (fs.existsSync(c)) return c;
  return null;
}

/* --------------------------- static server ---------------------------- */
function contentType(p) {
  if (p.endsWith('.html')) return 'text/html; charset=utf-8';
  if (p.endsWith('.js')) return 'application/javascript; charset=utf-8';
  if (p.endsWith('.wasm')) return 'application/wasm';
  if (p.endsWith('.json')) return 'application/json; charset=utf-8';
  if (p.endsWith('.mtlvl')) return 'application/octet-stream';
  if (p.endsWith('.png')) return 'image/png';
  return 'application/octet-stream';
}

function startServer(bundleDir) {
  const racePath = path.join(bundleDir, 'levels', 'race_ring', 'race_ring.mtlvl');
  const raceBytes = fs.existsSync(racePath) ? fs.readFileSync(racePath) : Buffer.alloc(0);
  const special = {
    '/__e2e__/corrupt.mtlvl': Buffer.alloc(4096, 0xab),
    '/__e2e__/empty.mtlvl': Buffer.alloc(0),
    '/__e2e__/truncated.mtlvl': raceBytes.subarray(0, 1024)
  };
  const server = http.createServer((req, res) => {
    let urlPath;
    try { urlPath = decodeURIComponent(new URL(req.url, 'http://x').pathname); }
    catch (e) { res.writeHead(400); res.end('bad url'); return; }
    if (Object.prototype.hasOwnProperty.call(special, urlPath)) {
      const body = special[urlPath];
      res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'Content-Length': body.length });
      res.end(body);
      return;
    }
    if (urlPath === '/') urlPath = '/index.html';
    const fp = path.normalize(path.join(bundleDir, urlPath));
    if (!fp.startsWith(path.normalize(bundleDir))) { res.writeHead(403); res.end('forbidden'); return; }
    fs.stat(fp, (err, st) => {
      if (err || !st.isFile()) { res.writeHead(404, { 'Content-Type': 'text/plain' }); res.end('not found'); return; }
      res.writeHead(200, { 'Content-Type': contentType(fp), 'Content-Length': st.size });
      fs.createReadStream(fp).pipe(res);
    });
  });
  return new Promise(resolve => {
    server.listen(0, '127.0.0.1', () => resolve({ server, port: server.address().port }));
  });
}

/* ------------------------------ CDP ----------------------------------- */
class CDP {
  constructor(ws) {
    this.ws = ws;
    this.id = 0;
    this.pending = new Map();
    this.events = [];
    ws.onmessage = ev => {
      let msg;
      try { msg = JSON.parse(ev.data); } catch (e) { return; }
      if (msg.id && this.pending.has(msg.id)) {
        const { resolve, reject } = this.pending.get(msg.id);
        this.pending.delete(msg.id);
        if (msg.error) reject(new Error(JSON.stringify(msg.error))); else resolve(msg.result);
      } else if (msg.method) {
        this.events.push(msg);
      }
    };
  }
  send(method, params = {}) {
    const id = ++this.id;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject });
      this.ws.send(JSON.stringify({ id, method, params }));
    });
  }
  async eval(expr, awaitPromise = true) {
    const r = await this.send('Runtime.evaluate', { expression: expr, awaitPromise, returnByValue: true });
    if (r.exceptionDetails) {
      const d = r.exceptionDetails;
      throw new Error('eval exception: ' + (d.exception && d.exception.description ? d.exception.description : d.text));
    }
    return r.result.value;
  }
  mark() { return this.events.length; }
  slice(mark) { return this.events.slice(mark); }
}

const sleep = ms => new Promise(r => setTimeout(r, ms));

async function waitFor(fn, timeoutMs, stepMs = 250) {
  const t0 = Date.now();
  let last;
  while (Date.now() - t0 < timeoutMs) {
    try { last = await fn(); } catch (e) { last = { error: String(e) }; }
    if (last && last.done) return last;
    await sleep(stepMs);
  }
  return { done: false, timeout: true, last };
}

/* ------------------------- in-page helpers ---------------------------- */
const PAGE_HELPERS = `
(() => {
  function status() {
    const m = window.Module;
    if (!m || typeof m._mt_web_get_status !== 'function') return null;
    const ptr = m._malloc(64);
    if (!ptr) return null;
    try {
      new Int32Array(m.HEAPU8.buffer, ptr, 15)[0] = 60; /* sizeof(mt_web_status) */
      const rc = m._mt_web_get_status(ptr);
      if (rc !== 0) return { rc };
      const i = Array.from(new Int32Array(m.HEAPU8.buffer, ptr, 15));
      const f = Array.from(new Float32Array(m.HEAPU8.buffer, ptr, 15));
      return { rc: 0, width: i[1], height: i[2], frames: i[3], triangles: i[4], ticks: i[5],
        input_source: i[6], osd_cells: i[7], ui_cmds: i[8], assets_loaded: i[9],
        storage_loads: i[10], storage_saves: i[11], flight_active: i[12], level_ready: i[13], fps: f[14] };
    } finally { m._free(ptr); }
  }
  function info() {
    const m = window.Module;
    if (!m) return null;
    function cstr(fn, cap) {
      if (typeof fn !== 'function') return null;
      const p = m._malloc(cap);
      try { const n = fn(p, cap); if (!(n > 0)) return ''; return new TextDecoder().decode(m.HEAPU8.subarray(p, p + n)); }
      finally { m._free(p); }
    }
    let name = null;
    if (typeof m._mt_web_level_name === 'function') {
      const p = m._malloc(64);
      try { const n = m._mt_web_level_name(p, 64); name = n > 0 ? new TextDecoder().decode(m.HEAPU8.subarray(p, p + n)) : ''; }
      finally { m._free(p); }
    }
    return {
      loaded: typeof m._mt_web_level_loaded === 'function' ? !!m._mt_web_level_loaded() : null,
      level_id: typeof m._mt_web_level_id === 'function' ? m._mt_web_level_id() : null,
      tri_count: typeof m._mt_web_level_tri_count === 'function' ? m._mt_web_level_tri_count() : null,
      vertex_count: typeof m._mt_web_level_vertex_count === 'function' ? m._mt_web_level_vertex_count() : null,
      image_bytes: typeof m._mt_web_level_image_bytes === 'function' ? m._mt_web_level_image_bytes() : null,
      content_hash: typeof m._mt_web_level_content_hash === 'function' ? String(m._mt_web_level_content_hash()) : null,
      name,
      abi_version: typeof m._mt_web_abi_version === 'function' ? m._mt_web_abi_version() : null,
      api_version: typeof m._mt_web_api_version === 'function' ? m._mt_web_api_version() : null,
      fc_abi: typeof m._mt_web_fc_abi === 'function' ? m._mt_web_fc_abi() : null,
      max_level_bytes: typeof m._mt_web_max_level_bytes === 'function' ? m._mt_web_max_level_bytes() : null,
      frame_count: typeof m._mt_web_frame_count === 'function' ? m._mt_web_frame_count() : null,
      tick_count: typeof m._mt_web_tick_count === 'function' ? String(m._mt_web_tick_count()) : null,
      heap_bytes: m.HEAPU8 ? m.HEAPU8.length : null
    };
  }
  function gl() {
    const c = document.getElementById('canvas');
    if (!c) return { canvas: false };
    let g = null;
    try { g = c.getContext('webgl'); } catch (e) { return { canvas: true, error: String(e) }; }
    if (!g) return { canvas: true, webgl: false };
    const dbg = g.getExtension('WEBGL_debug_renderer_info');
    return {
      canvas: true, webgl: true,
      version: g.getParameter(g.VERSION),
      renderer: g.getParameter(g.RENDERER),
      unmaskedRenderer: dbg ? g.getParameter(dbg.UNMASKED_RENDERER_WEBGL) : null,
      unmaskedVendor: dbg ? g.getParameter(dbg.UNMASKED_VENDOR_WEBGL) : null,
      drawingBufferWidth: g.drawingBufferWidth, drawingBufferHeight: g.drawingBufferHeight,
      contextLost: g.isContextLost(),
      extensions: (g.getSupportedExtensions() || []).length
    };
  }
  function snapshot() {
    const m = window.Module;
    return {
      ready: document.readyState,
      statusText: (document.getElementById('status') || {}).textContent || '',
      errorText: (document.getElementById('error') || {}).textContent || '',
      errorShown: (document.getElementById('error') || {}).style ? document.getElementById('error').style.display : '',
      logText: (document.getElementById('log') || {}).value || '',
      loadingText: (document.getElementById('loading') || {}).textContent || '',
      running: window.MTWebAppInstance ? window.MTWebAppInstance.isRunning() : null,
      appApi: window.MTWebAppInstance ? Object.keys(window.MTWebAppInstance) : null,
      hasModule: typeof window.Module !== 'undefined',
      status: status(),
      info: info(),
      gl: (window.MTWebAppInstance && window.MTWebAppInstance.isRunning()) ? gl() : null,
      canvas: (() => { const c = document.getElementById('canvas'); return c ? { w: c.width, h: c.height, cw: c.clientWidth, ch: c.clientHeight } : null; })(),
      storage: Object.keys(localStorage).reduce((acc, k) => { const v = localStorage.getItem(k); acc[k] = { len: v ? v.length : 0, head: v ? String(v).slice(0, 160) : '' }; return acc; }, {}),
      hid: window.MTWebInput && window.MTWebInput.status ? window.MTWebInput.status() : null,
      inputDevices: window.MTWebInput && window.MTWebInput.deviceCount ? window.MTWebInput.deviceCount() : null
    };
  }
  window.__e2e = { status, info, gl, snapshot };
})();
`;

/* --------------------------- PNG stats -------------------------------- */
function pngStats(buf) {
  if (buf.length < 8 || buf.readUInt32BE(0) !== 0x89504e47) throw new Error('not a PNG');
  let pos = 8, w = 0, h = 0, bitDepth = 0, colorType = 0;
  const idats = [];
  while (pos + 8 <= buf.length) {
    const len = buf.readUInt32BE(pos);
    const type = buf.toString('ascii', pos + 4, pos + 8);
    const data = buf.subarray(pos + 8, pos + 8 + len);
    if (type === 'IHDR') { w = data.readUInt32BE(0); h = data.readUInt32BE(4); bitDepth = data[8]; colorType = data[9]; }
    else if (type === 'IDAT') idats.push(data);
    else if (type === 'IEND') break;
    pos += 12 + len;
  }
  if (bitDepth !== 8 || (colorType !== 6 && colorType !== 2)) {
    throw new Error('unsupported PNG format ' + bitDepth + '/' + colorType);
  }
  const bpp = colorType === 6 ? 4 : 3;
  const raw = zlib.inflateSync(Buffer.concat(idats));
  const stride = w * bpp;
  const out = Buffer.alloc(h * stride);
  let rp = 0;
  for (let y = 0; y < h; y++) {
    const filter = raw[rp++];
    for (let x = 0; x < stride; x++) {
      const val = raw[rp++];
      const a = x >= bpp ? out[y * stride + x - bpp] : 0;
      const b = y > 0 ? out[(y - 1) * stride + x] : 0;
      const c = (x >= bpp && y > 0) ? out[(y - 1) * stride + x - bpp] : 0;
      let recon;
      switch (filter) {
        case 0: recon = val; break;
        case 1: recon = val + a; break;
        case 2: recon = val + b; break;
        case 3: recon = val + ((a + b) >> 1); break;
        case 4: {
          const p = a + b - c;
          const pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
          const pr = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
          recon = val + pr; break;
        }
        default: throw new Error('bad PNG filter ' + filter);
      }
      out[y * stride + x] = recon & 0xff;
    }
  }
  let sum = 0, nonBlack = 0, n = 0;
  const colors = new Set();
  const step = Math.max(1, Math.floor(Math.sqrt((w * h) / 30000)));
  for (let y = 0; y < h; y += step) {
    for (let x = 0; x < w; x += step) {
      const i = y * stride + x * bpp;
      const r = out[i], g = out[i + 1], b2 = out[i + 2];
      const lum = 0.299 * r + 0.587 * g + 0.114 * b2;
      sum += lum; if (lum > 12) nonBlack++; n++;
      colors.add(((r >> 3) << 10) | ((g >> 3) << 5) | (b2 >> 3));
    }
  }
  return {
    width: w, height: h,
    meanLuma: +(sum / n).toFixed(2),
    nonBlackPct: +(100 * nonBlack / n).toFixed(2),
    uniqueColors: colors.size
  };
}

/* ------------------------------ run ----------------------------------- */
const checks = [];
const scenarios = [];
function check(name, cond, detail) {
  checks.push({ name, pass: !!cond, detail: detail === undefined ? null : detail });
  return !!cond;
}

async function main() {
  fs.mkdirSync(OUT, { recursive: true });
  if (!fs.existsSync(path.join(BUNDLE, 'index.html'))) {
    console.error('bundle not found: ' + BUNDLE);
    process.exit(2);
  }
  const chromePath = findChrome();
  if (!chromePath) {
    console.error('Chrome/Edge not found (use --chrome <path>)');
    process.exit(2);
  }
  const manifest = JSON.parse(fs.readFileSync(path.join(BUNDLE, 'manifest.json'), 'utf8'));
  const report = {
    date: new Date().toISOString(),
    bundle: BUNDLE,
    chrome: chromePath,
    manifest: {
      files: manifest.files ? manifest.files.length : undefined,
      total_bytes: manifest.total_bytes,
      wasm_memory: manifest.wasm_memory,
      web_levels: manifest.web_levels
    },
    checks, scenarios
  };

  const { server, port } = await startServer(BUNDLE);
  const baseUrl = `http://127.0.0.1:${port}/`;
  const cdpPort = 9300 + Math.floor(Math.random() * 200);
  const profile = path.join(os.tmpdir(), 'mt-e2e-chrome-' + process.pid + '-' + Date.now());
  fs.rmSync(profile, { recursive: true, force: true });
  const chromeArgs = [
    '--headless=new', `--remote-debugging-port=${cdpPort}`, `--user-data-dir=${profile}`,
    '--no-first-run', '--no-default-browser-check', '--enable-unsafe-swiftshader',
    '--ignore-gpu-blocklist', '--window-size=1440,1000', '--disable-background-timer-throttling',
    '--disable-renderer-backgrounding', 'about:blank'
  ];
  const child = spawn(chromePath, chromeArgs, { stdio: 'ignore' });
  const cleanup = () => {
    try {
      if (process.platform === 'win32') spawnSync('taskkill', ['/PID', String(child.pid), '/T', '/F'], { stdio: 'ignore' });
      else child.kill('SIGKILL');
    } catch (e) {}
    try { server.close(); } catch (e) {}
    try { fs.rmSync(profile, { recursive: true, force: true }); } catch (e) {}
  };

  let wsUrl = null;
  for (let i = 0; i < 80 && !wsUrl; i++) {
    try {
      const r = await fetch(`http://127.0.0.1:${cdpPort}/json/list`);
      const list = await r.json();
      const page = list.find(t => t.type === 'page');
      if (page) wsUrl = page.webSocketDebuggerUrl;
    } catch (e) {}
    if (!wsUrl) await sleep(250);
  }
  if (!wsUrl) { cleanup(); console.error('Chrome CDP did not start'); process.exit(2); }

  const ws = new WebSocket(wsUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  const cdp = new CDP(ws);
  await cdp.send('Page.enable');
  await cdp.send('Runtime.enable');
  await cdp.send('Network.enable');
  await cdp.send('Log.enable');
  await cdp.send('Page.addScriptToEvaluateOnNewDocument', { source: PAGE_HELPERS });

  let injectedId = null;
  async function setGamepadInjection(on) {
    if (on && !injectedId) {
      const source = `(() => {
        function pad() {
          return {
            id: 'E2E Virtual Gamepad (STANDARD GAMEPAD)', index: 0, connected: true,
            mapping: 'standard', timestamp: performance.now(),
            axes: [0.25, -0.75, 0.5, -0.5],
            buttons: Array.from({ length: 16 }, (_, i) => ({ pressed: i === 0, touched: i === 0, value: i === 0 ? 1 : 0 }))
          };
        }
        try {
          Object.defineProperty(navigator, 'getGamepads', { configurable: true, value: function () { return [pad()]; } });
        } catch (e) { navigator.getGamepads = function () { return [pad()]; }; }
      })();`;
      const r = await cdp.send('Page.addScriptToEvaluateOnNewDocument', { source });
      injectedId = r.identifier;
    } else if (!on && injectedId) {
      try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: injectedId }); } catch (e) {}
      injectedId = null;
    }
  }

  async function waitApp(timeout = TIMEOUT_MS) {
    return waitFor(async () => {
      const s = await cdp.eval(`window.__e2e ? window.__e2e.snapshot() : null`);
      if (!s) return { done: false };
      if (s.running) return { done: true, snap: s, outcome: 'running' };
      if (s.errorShown === 'block' && s.errorText) return { done: true, snap: s, outcome: 'error' };
      return { done: false };
    }, timeout);
  }

  async function eventsSummary(mark) {
    const evs = cdp.slice(mark);
    const consoleEvents = [];
    const netFailures = [];
    const responses = [];
    const exceptions = [];
    for (const e of evs) {
      if (e.method === 'Runtime.exceptionThrown') {
        exceptions.push(e.params.exceptionDetails && (e.params.exceptionDetails.exception ? e.params.exceptionDetails.exception.description : e.params.exceptionDetails.text));
      } else if (e.method === 'Runtime.consoleAPICalled') {
        consoleEvents.push({ type: e.params.type, text: (e.params.args || []).map(a => a.value !== undefined ? a.value : a.description).join(' ') });
      } else if (e.method === 'Log.entryAdded') {
        const en = e.params.entry;
        consoleEvents.push({ source: en.source, level: en.level, text: en.text, url: en.url });
      } else if (e.method === 'Network.loadingFailed') {
        netFailures.push({ url: e.params.requestId, error: e.params.errorText, canceled: e.params.canceled });
      } else if (e.method === 'Network.responseReceived') {
        const r = e.params.response;
        responses.push({ url: r.url, status: r.status, type: e.params.type, mime: r.mimeType, encodedBytes: r.encodedDataLength });
      }
    }
    return { consoleEvents, netFailures, responses, exceptions };
  }

  async function screenshot(name, clipCanvas) {
    let params = { format: 'png' };
    if (clipCanvas) {
      const rect = await cdp.eval(`(() => { const c = document.getElementById('canvas'); if (!c) return null; const r = c.getBoundingClientRect(); return { x: Math.max(0, Math.floor(r.x)), y: Math.max(0, Math.floor(r.y)), width: Math.floor(r.width), height: Math.floor(r.height), scale: 1 }; })()`);
      if (rect && rect.width > 0 && rect.height > 0) params.clip = rect;
    }
    const shot = await cdp.send('Page.captureScreenshot', params);
    const buf = Buffer.from(shot.data, 'base64');
    const file = path.join(OUT, name + '.png');
    fs.writeFileSync(file, buf);
    let stats = null;
    try { stats = pngStats(buf); } catch (e) { stats = { error: String(e) }; }
    return { file, bytes: buf.length, stats };
  }

  function finishScenario(name, extra) {
    const last = scenarios.find(s => s.name === name);
    if (last) Object.assign(last, extra);
  }

  /* Scenario 1: race_ring */
  await (async () => {
    const sc = { name: 'race_ring', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
    const mark = cdp.mark();
    const t0 = Date.now();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.loadMs = Date.now() - t0;
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    check('race_ring: сцена запущена (running)', w.outcome === 'running', sc.snap ? { error: sc.snap.errorText, status: sc.snap.statusText } : null);
    check('race_ring: уровень загружен', !!(w.snap && w.snap.info && w.snap.info.loaded), w.snap && w.snap.info);
    if (w.outcome === 'running') {
      const f1 = await cdp.eval(`window.Module._mt_web_frame_count()`);
      const t1 = Date.now();
      await sleep(3000);
      const f2 = await cdp.eval(`window.Module._mt_web_frame_count()`);
      const t2 = Date.now();
      sc.framesMeasured = { frames: f2 - f1, ms: t2 - t1, fps: +(((f2 - f1) / ((t2 - t1) / 1000)).toFixed(1)) };
      sc.snapAfter = await cdp.eval(`window.__e2e.snapshot()`);
      sc.shotPage = await screenshot('race_ring-full', false);
      sc.shotCanvas = await screenshot('race_ring-canvas', true);
      check('race_ring: canvas WebGL1 отрисован (не чёрный)', sc.shotCanvas.stats && sc.shotCanvas.stats.nonBlackPct > 20 && sc.shotCanvas.stats.uniqueColors > 16, sc.shotCanvas.stats);
      check('race_ring: память в лимите 256 МиБ', sc.snapAfter.info && sc.snapAfter.info.heap_bytes <= 256 * 1024 * 1024, sc.snapAfter.info && { heap_bytes: sc.snapAfter.info.heap_bytes });
      check('race_ring: статус-панель оболочки обновляется (кадры/FPS)', /кадров/.test(sc.snapAfter.statusText), { statusText: sc.snapAfter.statusText });
      sc.events = await eventsSummary(mark);
    } else {
      sc.shotPage = await screenshot('race_ring-failed', false);
      sc.events = await eventsSummary(mark);
      check('race_ring: canvas WebGL1 отрисован (не чёрный)', false, { skipped: 'runtime not running', error: sc.snap && sc.snap.errorText });
    }
  })();

  /* Scenario 2: bando */
  await (async () => {
    const sc = { name: 'bando', url: baseUrl + '?level=levels/bando/bando.mtlvl' };
    scenarios.push(sc);
    const mark = cdp.mark();
    const t0 = Date.now();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.loadMs = Date.now() - t0;
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    check('bando: сцена запущена (running)', w.outcome === 'running', sc.snap ? { error: sc.snap.errorText, status: sc.snap.statusText } : null);
    check('bando: уровень загружен', !!(w.snap && w.snap.info && w.snap.info.loaded), w.snap && w.snap.info);
    if (w.outcome === 'running') {
      await sleep(2000);
      sc.snapAfter = await cdp.eval(`window.__e2e.snapshot()`);
      sc.shotPage = await screenshot('bando-full', false);
      sc.shotCanvas = await screenshot('bando-canvas', true);
      check('bando: canvas WebGL1 отрисован (не чёрный)', sc.shotCanvas.stats && sc.shotCanvas.stats.nonBlackPct > 20 && sc.shotCanvas.stats.uniqueColors > 16, sc.shotCanvas.stats);
    } else {
      sc.shotPage = await screenshot('bando-failed', false);
    }
    sc.events = await eventsSummary(mark);
  })();

  /* Scenario 3: preset via query */
  await (async () => {
    const sc = { name: 'preset_longrange', url: baseUrl + '?preset=presets/drone_7_longrange.json&level=levels/bando/bando.mtlvl' };
    scenarios.push(sc);
    const mark = cdp.mark();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    const log = sc.snap ? sc.snap.logText : '';
    check('preset: пресет 7" long-range принят', w.outcome === 'running' && /preset loaded: presets\/drone_7_longrange\.json/.test(log), { outcome: sc.outcome, log });
    if (w.outcome === 'running') {
      await sleep(1000);
      sc.shotCanvas = await screenshot('preset_longrange-canvas', true);
    }
    sc.events = await eventsSummary(mark);
  })();

  /* Scenario 4-6: error paths */
  const errorCases = [
    ['level_404', 'levels/missing/nope.mtlvl', /not-found|HTTP 404/],
    ['level_corrupt', '__e2e__/corrupt.mtlvl', /corrupt|поврежд/i],
    ['level_truncated', '__e2e__/truncated.mtlvl', /corrupt|invalid|поврежд/i],
    ['level_empty', '__e2e__/empty.mtlvl', /empty|пуст/i]
  ];
  for (const [name, levelPath, re] of errorCases) {
    await (async () => {
      const sc = { name, url: baseUrl + '?level=' + levelPath };
      scenarios.push(sc);
      const mark = cdp.mark();
      await cdp.send('Page.navigate', { url: sc.url });
      const w = await waitApp(20000);
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      sc.snap = w.snap || null;
      const err = sc.snap ? (sc.snap.errorText + ' | ' + sc.snap.logText) : '';
      check(name + ': понятная ошибка без падения', w.outcome === 'error' && re.test(err), { outcome: sc.outcome, error: sc.snap && sc.snap.errorText, log: sc.snap && sc.snap.logText });
      sc.events = await eventsSummary(mark);
    })();
  }

  /* Scenario 7: keyboard + storage + pause/exit on a running scene */
  await (async () => {
    const sc = { name: 'input_storage_pause', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
    const mark = cdp.mark();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    if (w.outcome !== 'running') {
      check('input/storage/pause: сцена запущена', false, { error: sc.snap && sc.snap.errorText });
      sc.events = await eventsSummary(mark);
      return;
    }
    // Keyboard: W (index 2), Digit1 (index 8)
    const keyInfo = (code, key, vk) => ({ type: 'keyDown', code, key, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
    await cdp.send('Input.dispatchKeyEvent', keyInfo('KeyW', 'w', 87));
    await sleep(120);
    const keysW = await cdp.eval(`(() => { const a = new Uint8Array(11); MTWebInput.fillKeys(a); return Array.from(a); })()`);
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', code: 'KeyW', key: 'w', windowsVirtualKeyCode: 87, nativeVirtualKeyCode: 87 });
    await sleep(120);
    const keysWUp = await cdp.eval(`(() => { const a = new Uint8Array(11); MTWebInput.fillKeys(a); return Array.from(a); })()`);
    check('keyboard: KeyW регистрируется в MTWebInput', keysW[2] === 1 && keysWUp[2] === 0, { down: keysW, up: keysWUp });

    await cdp.send('Input.dispatchKeyEvent', keyInfo('Digit1', '1', 49));
    await sleep(500);
    sc.snapKeyboard = await cdp.eval(`window.__e2e.snapshot()`);
    check('keyboard: источник ввода = клавиатура (5)', sc.snapKeyboard.status && sc.snapKeyboard.status.input_source === 5, sc.snapKeyboard.status && { input_source: sc.snapKeyboard.status.input_source });
    sc.shotKeyboard = await screenshot('input_keyboard-canvas', true);
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', code: 'Digit1', key: '1', windowsVirtualKeyCode: 49, nativeVirtualKeyCode: 49 });

    // Pause / resume / exit (T-248 / D-5): P — пауза/продолжить, Esc — выход.
    const upKey = (code, key, vk) => ({ type: 'keyUp', code, key, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
    async function tapKey(code, key, vk) {
      await cdp.send('Input.dispatchKeyEvent', keyInfo(code, key, vk));
      await sleep(80);
      await cdp.send('Input.dispatchKeyEvent', upKey(code, key, vk));
      await sleep(150);
    }
    const appSnapshot = `(() => { const s = window.__e2e.snapshot(); s.isPaused = window.MTWebAppInstance.isPaused(); return s; })()`;
    const frames0 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await tapKey('KeyP', 'p', 80);
    const pausedSnap = await cdp.eval(appSnapshot);
    const framesPause1 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await sleep(700);
    const framesPause2 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    sc.pauseState = {
      frames0, framesPause1, framesPause2,
      paused: pausedSnap.isPaused, running: pausedSnap.running,
      statusText: pausedSnap.statusText,
      logTail: pausedSnap.logText.split('\n').slice(-3),
      appApi: pausedSnap.appApi
    };
    check('pause: P ставит на паузу (кадры останавливаются)', pausedSnap.isPaused === true && framesPause2 === framesPause1, sc.pauseState);
    sc.shotPause = await screenshot('pause-canvas', true);
    await tapKey('KeyP', 'p', 80);
    await sleep(600);
    const resumedSnap = await cdp.eval(appSnapshot);
    const framesResume = await cdp.eval(`window.Module._mt_web_frame_count()`);
    sc.resumeState = {
      paused: resumedSnap.isPaused, running: resumedSnap.running, frames: framesResume,
      statusText: resumedSnap.statusText, logTail: resumedSnap.logText.split('\n').slice(-3)
    };
    check('pause: повторный P возобновляет полёт', resumedSnap.isPaused === false && framesResume > framesPause2, sc.resumeState);
    await tapKey('Escape', 'Escape', 27);
    await sleep(300);
    const exitSnap = await cdp.eval(appSnapshot);
    sc.exitState = {
      running: exitSnap.running, paused: exitSnap.isPaused, statusText: exitSnap.statusText,
      logTail: exitSnap.logText.split('\n').slice(-3), errorText: exitSnap.errorText
    };
    check('pause: Esc завершает полёт (выход в меню)', exitSnap.running === false && exitSnap.isPaused === false, sc.exitState);

    // Storage save + reload + corrupt key
    await cdp.eval(`document.getElementById('btn-save').click()`);
    await sleep(400);
    const snapSaved = await cdp.eval(`window.__e2e.snapshot()`);
    sc.storageAfterSave = snapSaved.storage;
    const keysAfterSave = Object.keys(snapSaved.storage || {});
    check('storage: сохранены ключи fuckpv.ui/graphics/calibration.v1',
      ['fuckpv.ui.v1', 'fuckpv.graphics.v1', 'fuckpv.calibration.v1'].every(k => keysAfterSave.includes(k)),
      { keys: keysAfterSave, lengths: snapSaved.storage });
    check('storage: счётчик сохранений увеличился', snapSaved.status && snapSaved.status.storage_saves >= 1, snapSaved.status && { loads: snapSaved.status.storage_loads, saves: snapSaved.status.storage_saves });

    await cdp.send('Page.navigate', { url: sc.url });
    const w2 = await waitApp();
    sc.reloadOutcome = w2.outcome || (w2.timeout ? 'timeout' : 'unknown');
    sc.snapReload = w2.snap || null;
    check('storage: повторное чтение после reload', w2.outcome === 'running' && w2.snap.status && w2.snap.status.storage_loads >= 1, w2.snap && w2.snap.status && { loads: w2.snap.status.storage_loads, saves: w2.snap.status.storage_saves });
    check('storage: ключи сохранены после reload', w2.snap && Object.keys(w2.snap.storage || {}).length >= 3, w2.snap && w2.snap.storage && Object.keys(w2.snap.storage));

    // Corrupt key -> defaults, no crash, key not overwritten.
    // Отключаем save-on-hide текущей страницы, чтобы beforeunload не перезаписал
    // повреждённый ключ перед загрузкой новой страницы.
    await cdp.eval(`(function () { const a = window.MTWebAppInstance; if (a) a.onHide = function () {}; localStorage.setItem('fuckpv.ui.v1', '{corrupt-json'); })();`);
    await cdp.send('Page.navigate', { url: sc.url });
    const w3 = await waitApp();
    sc.corruptOutcome = w3.outcome || (w3.timeout ? 'timeout' : 'unknown');
    sc.snapCorrupt = w3.snap || null;
    const corruptKeyValue = await cdp.eval(`localStorage.getItem('fuckpv.ui.v1')`);
    sc.corruptKeyAfterLoad = corruptKeyValue;
    check('storage: повреждённый ключ не роняет приложение', w3.outcome === 'running', { outcome: sc.corruptOutcome, error: w3.snap && w3.snap.errorText });
    check('storage: повреждённый ключ не перезаписан при загрузке', corruptKeyValue === '{corrupt-json', { value: corruptKeyValue });
    sc.events = await eventsSummary(mark);
  })();

  /* Scenario 8: Gamepad (simulated navigator.getGamepads) */
  await (async () => {
    const sc = { name: 'gamepad_sim', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    await setGamepadInjection(true);
    const mark = cdp.mark();
    try {
      await cdp.send('Page.navigate', { url: sc.url });
      const w = await waitApp();
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      sc.snap = w.snap || null;
      check('gamepad(симуляция): сцена запущена', w.outcome === 'running', w.snap && { error: w.snap.errorText });
      if (w.outcome === 'running') {
        const padInfo = await cdp.eval(`(() => {
          const report = new Uint8Array(19);
          const n = MTWebInput.takeReport(report);
          const devs = [];
          for (let i = 0; i < MTWebInput.deviceCount(); i++) devs.push(MTWebInput.deviceInfo(i));
          return { deviceCount: MTWebInput.deviceCount(), devices: devs, reportLen: n, report: Array.from(report),
                   btn0: report[0], roll: report[3] | (report[4] << 8), pitch: report[5] | (report[6] << 8),
                   thr: report[7] | (report[8] << 8), yaw: report[9] | (report[10] << 8) };
        })()`);
        sc.gamepad = padInfo;
        sc.snapAfter = await cdp.eval(`window.__e2e.snapshot()`);
        check('gamepad(симуляция): backend=input_source 4 (Gamepad)', sc.snapAfter.status && sc.snapAfter.status.input_source === 4, sc.snapAfter.status && { input_source: sc.snapAfter.status.input_source });
        check('gamepad(симуляция): отчёт 19 Б с кнопкой A и осями', padInfo.reportLen === 19 && (padInfo.btn0 & 1) === 1 && padInfo.roll > 1000 && padInfo.roll < 2047, padInfo);
        sc.shotCanvas = await screenshot('gamepad_sim-canvas', true);
      }
      sc.events = await eventsSummary(mark);
    } finally {
      await setGamepadInjection(false);
    }
  })();

  /* Scenario 9: WebHID button (no physical device in headless) */
  await (async () => {
    const sc = { name: 'webhid_button', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    const mark = cdp.mark();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    if (w.outcome === 'running') {
      const rect = await cdp.eval(`(() => { const b = document.getElementById('btn-hid'); const r = b.getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()`);
      await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: rect.x, y: rect.y, button: 'left', clickCount: 1 });
      await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: rect.x, y: rect.y, button: 'left', clickCount: 1 });
      await sleep(800);
      const after = await cdp.eval(`window.__e2e.snapshot()`);
      sc.hidAfterClick = { logTail: after.logText.split('\\n').slice(-4), hid: after.hid, running: after.running, input_source: after.status && after.status.input_source };
      check('WebHID: кнопка не роняет приложение (graceful статус)', after.running === true, sc.hidAfterClick);
      sc.shotCanvas = await screenshot('webhid_click-canvas', true);
    } else {
      check('WebHID: кнопка не роняет приложение (graceful статус)', false, { skipped: 'runtime not running' });
    }
    sc.events = await eventsSummary(mark);
  })();

  cleanup();

  /* ----------------------------- summary ----------------------------- */
  const failed = checks.filter(c => !c.pass);
  report.summary = {
    total: checks.length,
    passed: checks.length - failed.length,
    failed: failed.length,
    failedNames: failed.map(c => c.name),
    verdict: failed.length === 0 ? 'PASS' : 'FAIL'
  };
  const resultFile = path.join(OUT, 'result.json');
  fs.writeFileSync(resultFile, JSON.stringify(report, null, 2));
  console.log('e2e result:', report.summary.verdict, `${report.summary.passed}/${report.summary.total} checks passed`);
  for (const c of checks) console.log((c.pass ? 'PASS ' : 'FAIL ') + c.name);
  console.log('report:', resultFile);
  process.exit(failed.length === 0 ? 0 : 1);
}

main().catch(e => {
  console.error('FATAL:', e && e.stack ? e.stack : e);
  process.exit(2);
});
