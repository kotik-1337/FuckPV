#!/usr/bin/env node
/* browser_e2e.js — T-232: браузерная e2e-приёмка WASM-бандла FuckPV (WebGL1).
 *
 * Zero-npm harness (Node 22: global fetch/WebSocket, built-in zlib/child_process):
 *   1. поднимает локальный HTTP-сервер над web-bundle (не file://);
 *   2. запускает установленный Chrome/Edge в headless-режиме с CDP;
 *   3. проходит сценарии: загрузка race_ring/bando/bando_v3, пресет, 404/пустой/битый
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
  /* Изоляция e2e от физического пульта хоста: сценарии, которым нужен
   * Gamepad, сами подменяют navigator.getGamepads после этого скрипта. */
  try {
    Object.defineProperty(navigator, 'getGamepads', {
      configurable: true, value: function () { return []; }
    });
  } catch (e) {}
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
  function ui() {
    const m = window.Module;
    if (!m || typeof m._mt_web_get_ui_info !== 'function') return null;
    const p = m._malloc(384);
    if (!p) return null;
    try {
      new Int32Array(m.HEAPU8.buffer, p, 1)[0] = 384;
      const rc = m._mt_web_get_ui_info(p);
      if (rc !== 0) return { rc };
      const a = new Int32Array(m.HEAPU8.buffer, p, 21);
      const extra = new Int32Array(m.HEAPU8.buffer, p + 364, 5);
      const dec = b => new TextDecoder().decode(b).replace(/\0.*$/, '');
      return {
        screen: a[1], modal: a[2], focus: a[3], focusCount: a[4], tab: a[5], tabCount: a[6],
        levelId: a[7] >>> 0, dronePresetId: a[8] >>> 0, levelCursor: a[9] >>> 0,
        presetCursor: a[10] >>> 0, dirty: a[11], flags: a[12], loading: a[13],
        windowFocus: a[14], pointerConnected: a[15], flightActive: a[16],
        quitRequested: a[17], levelCount: a[18], presetCount: a[19], windowVisible: a[20],
        armed: extra[0], controlScreen: extra[1], controlDirty: extra[2],
        controlHasProfile: extra[3], controlField0: extra[4],
        screenId: dec(m.HEAPU8.subarray(p + 84, p + 108)),
        error: dec(m.HEAPU8.subarray(p + 108, p + 364))
      };
    } finally { m._free(p); }
  }
  function hid() {
    const m = window.Module;
    if (!m || typeof m._mt_web_get_hid_info !== 'function') return null;
    const p = m._malloc(484);
    if (!p) return null;
    try {
      new Int32Array(m.HEAPU8.buffer, p, 1)[0] = 484;
      const rc = m._mt_web_get_hid_info(p);
      if (rc !== 0) return { rc };
      const a = new Int32Array(m.HEAPU8.buffer, p, 10);
      const f = new Float32Array(m.HEAPU8.buffer, p + 40, 4);
      const u16 = new Uint16Array(m.HEAPU8.buffer, p + 56, 8);
      const fc = new Uint16Array(m.HEAPU8.buffer, p + 452, 16);
      const dec = b => new TextDecoder().decode(b).replace(/\0.*$/, '');
      return {
        backend: a[1], connected: a[2], deviceOpen: a[3], hasSample: a[4],
        inputSource: a[5], keyboardFallback: a[6],
        samplesProduced: a[7] >>> 0, samplesConsumed: a[8] >>> 0, timeouts: a[9] >>> 0,
        ch: [f[0], f[1], f[2], f[3]], rcUs: [u16[0], u16[1], u16[2], u16[3]],
        fcRcUs: Array.from(fc),
        vid: u16[4], pid: u16[5],
        product: dec(m.HEAPU8.subarray(p + 68, p + 196)),
        path: dec(m.HEAPU8.subarray(p + 196, p + 452))
      };
    } finally { m._free(p); }
  }
  window.__e2e = { status, info, gl, snapshot, ui, hid };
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
    '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--window-size=1440,1000', '--disable-background-timer-throttling',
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

  const keyInfo = (code, key, vk) => ({ type: 'keyDown', code, key, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  const upKeyInfo = (code, key, vk) => ({ type: 'keyUp', code, key, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  async function tapKey(code, key, vk, holdMs) {
    await cdp.send('Input.dispatchKeyEvent', keyInfo(code, key, vk));
    await sleep(holdMs || 70);
    await cdp.send('Input.dispatchKeyEvent', upKeyInfo(code, key, vk));
    await sleep(160);
  }
  async function clickCanvasAt(vx, vy) {
    const pt = await cdp.eval(`(() => {
      const c = document.getElementById('canvas');
      const r = c.getBoundingClientRect();
      return { x: r.left + (${vx} / c.width) * r.width, y: r.top + (${vy} / c.height) * r.height };
    })()`);
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: pt.x, y: pt.y });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await sleep(220);
  }
  async function wheelCanvasAt(vx, vy, deltaY) {
    const pt = await cdp.eval(`(() => {
      const c = document.getElementById('canvas');
      const r = c.getBoundingClientRect();
      return { x: r.left + (${vx} / c.width) * r.width, y: r.top + (${vy} / c.height) * r.height };
    })()`);
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: pt.x, y: pt.y });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: pt.x, y: pt.y, deltaX: 0, deltaY });
    await sleep(220);
  }
  async function clickElement(sel) {
    const rect = await cdp.eval(`(() => { const b = document.querySelector(${JSON.stringify(sel)}); const r = b.getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()`);
    await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: rect.x, y: rect.y, button: 'left', clickCount: 1 });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: rect.x, y: rect.y, button: 'left', clickCount: 1 });
    await sleep(220);
  }
  async function getUi() {
    return cdp.eval(`window.__e2e.ui()`);
  }
  async function navigateWithStorage(url, items) {
    const sets = Object.keys(items || {}).map(k =>
      `localStorage.setItem(${JSON.stringify(k)}, ${JSON.stringify(items[k])});`).join(' ');
    const source = `(() => { try { localStorage.clear(); ${sets} } catch (e) {} })();`;
    const r = await cdp.send('Page.addScriptToEvaluateOnNewDocument', { source });
    try {
      /* Маркер старого документа: waitFor ниже ждёт именно новый документ,
       * иначе waitApp может увидеть ещё работающий старый (гонка навигации). */
      try { await cdp.eval(`window.__e2eNavOld = 1`); } catch (e) {}
      await cdp.send('Page.navigate', { url });
      await waitFor(async () => {
        try {
          const fresh = await cdp.eval(`!!(window.__e2e && !window.__e2eNavOld && document.readyState !== 'loading')`);
          return { done: !!fresh };
        } catch (e) { return { done: false }; }
      }, 15000, 100);
    } finally {
      try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: r.identifier }); } catch (e) {}
    }
  }
  async function getHid() {
    return cdp.eval(`window.__e2e.hid()`);
  }
  async function setMockHidInjection(on) {
    if (on && !injectedMockHidId) {
      const source = `(() => {
        const mock = { requests: 0, opened: 0, timer: 0, devListeners: {}, hidListeners: {} };
        const dev = {
          vendorId: 0x1209, productId: 0x4f54, productName: 'Radiomaster Pocket (mock)',
          opened: false, collections: [{ usagePage: 1, usage: 4, inputReports: [{ reportId: 1, items: [
            { usagePage: 9, usages: [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16],
              reportSize: 1, reportCount: 16, logicalMinimum: 0, logicalMaximum: 1, isConstant: false },
            { usagePage: 1, usages: [0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37],
              reportSize: 16, reportCount: 8, logicalMinimum: -32768, logicalMaximum: 32767, isConstant: false }
          ] }] }],
          addEventListener: function (ev, cb) { mock.devListeners[ev] = cb; },
          open: function () { this.opened = true; mock.opened++; return Promise.resolve(); }
        };
        mock.device = dev;
        mock.send = function (axes, buttons) {
          const buf = new ArrayBuffer(18);
          const dv = new DataView(buf);
          const btn = buttons || 0;
          dv.setUint8(0, btn & 0xFF);
          dv.setUint8(1, (btn >> 8) & 0xFF);
          const a = axes || [16384, 0, -32768, 0, 0, 0, 0, 0];
          for (let i = 0; i < 8; i++) dv.setInt16(2 + i * 2, Math.max(-32768, Math.min(32767, a[i] | 0)), true);
          if (mock.devListeners.inputreport) mock.devListeners.inputreport({ data: buf, reportId: 1 });
          return Array.from(new Uint8Array(buf));
        };
        mock.start = function (axes, buttons) {
          if (mock.timer) clearInterval(mock.timer);
          mock.timer = setInterval(function () { mock.send(axes, buttons); }, 12);
          mock.send(axes, buttons);
        };
        mock.disconnect = function () {
          if (mock.timer) { clearInterval(mock.timer); mock.timer = 0; }
          if (mock.devListeners.disconnect) mock.devListeners.disconnect({ device: dev });
          if (mock.hidListeners.disconnect) mock.hidListeners.disconnect({ device: dev });
        };
        const hid = {
          getDevices: function () { return Promise.resolve([]); },
          requestDevice: function () { mock.requests++; return Promise.resolve([dev]); },
          addEventListener: function (ev, cb) { mock.hidListeners[ev] = cb; }
        };
        try { Object.defineProperty(navigator, 'hid', { configurable: true, value: hid }); }
        catch (e) { navigator.hid = hid; }
        window.__mockHid = mock;
      })();`;
      const r = await cdp.send('Page.addScriptToEvaluateOnNewDocument', { source });
      injectedMockHidId = r.identifier;
    } else if (!on && injectedMockHidId) {
      try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: injectedMockHidId }); } catch (e) {}
      injectedMockHidId = null;
    }
  }
  let injectedMockHidId = null;
  let injectedPocketHidId = null;
  async function setPocketMockInjection(on) {
    if (on && !injectedPocketHidId) {
      const source = `(() => {
        const mock = { requests: 0, opened: 0, timer: 0, devListeners: {}, hidListeners: {} };
        const items = [{ usageMinimum: 589825, usageMaximum: 589848, reportSize: 1,
          reportCount: 24, logicalMinimum: 0, logicalMaximum: 1, isConstant: false }];
        for (let i = 0; i < 8; i++) {
          items.push({ usages: [65584 + i], reportSize: 16, reportCount: 1,
            logicalMinimum: 0, logicalMaximum: 2047, isConstant: false });
        }
        const dev = {
          vendorId: 0x1209, productId: 0x4f54, productName: 'Radiomaster Pocket (real-mock)',
          opened: false,
          collections: [{ usagePage: 1, usage: 5,
            inputReports: [{ reportId: 0, items: items }] }],
          addEventListener: function (ev, cb) { mock.devListeners[ev] = cb; },
          open: function () { this.opened = true; mock.opened++; return Promise.resolve(); }
        };
        mock.device = dev;
        mock.send = function (axes, buttons) {
          const buf = new ArrayBuffer(19);
          const dv = new DataView(buf);
          const btn = buttons || 0;
          dv.setUint8(0, btn & 0xFF);
          dv.setUint8(1, (btn >> 8) & 0xFF);
          dv.setUint8(2, (btn >> 16) & 0xFF);
          const a = axes || [1024, 1024, 0, 1024, 0, 0, 0, 0];
          for (let i = 0; i < 8; i++) {
            dv.setUint16(3 + i * 2, Math.max(0, Math.min(2047, a[i] | 0)), true);
          }
          if (mock.devListeners.inputreport) mock.devListeners.inputreport({ data: buf, reportId: 0 });
          return Array.from(new Uint8Array(buf));
        };
        mock.start = function (axes, buttons) {
          if (mock.timer) clearInterval(mock.timer);
          mock.timer = setInterval(function () { mock.send(axes, buttons); }, 12);
          mock.send(axes, buttons);
        };
        mock.disconnect = function () {
          if (mock.timer) { clearInterval(mock.timer); mock.timer = 0; }
          if (mock.devListeners.disconnect) mock.devListeners.disconnect({ device: dev });
          if (mock.hidListeners.disconnect) mock.hidListeners.disconnect({ device: dev });
        };
        const hid = {
          getDevices: function () { return Promise.resolve([]); },
          requestDevice: function () { mock.requests++; return Promise.resolve([dev]); },
          addEventListener: function (ev, cb) { mock.hidListeners[ev] = cb; }
        };
        try { Object.defineProperty(navigator, 'hid', { configurable: true, value: hid }); }
        catch (e) { navigator.hid = hid; }
        /* Конфликтующий Gamepad (как Gamepad API, видящий тот же пульт/джойстик):
         * включается сценарием через window.__conflictGamepadOn. */
        try {
          const pad = {
            index: 0, id: 'Conflicting Gamepad (mock)', connected: true,
            axes: [0.9, -0.9, 0.9, -0.9, 0.8, -0.8, 0.8, -0.8],
            buttons: [{ pressed: false, value: 0 }, { pressed: false, value: 0 }]
          };
          window.__conflictGamepadOn = false;
          Object.defineProperty(navigator, 'getGamepads', {
            configurable: true,
            value: function () { return window.__conflictGamepadOn ? [pad] : []; }
          });
        } catch (e) {}
        window.__pocketHid = mock;
      })();`;
      const r = await cdp.send('Page.addScriptToEvaluateOnNewDocument', { source });
      injectedPocketHidId = r.identifier;
    } else if (!on && injectedPocketHidId) {
      try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: injectedPocketHidId }); } catch (e) {}
      injectedPocketHidId = null;
    }
  }
  async function setNoHidInjection(on) {
    if (on && !injectedNoHidId) {
      const r = await cdp.send('Page.addScriptToEvaluateOnNewDocument', {
        source: `try { Object.defineProperty(navigator, 'hid', { configurable: true, value: undefined }); } catch (e) { navigator.hid = undefined; }`
      });
      injectedNoHidId = r.identifier;
    } else if (!on && injectedNoHidId) {
      try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: injectedNoHidId }); } catch (e) {}
      injectedNoHidId = null;
    }
  }
  let injectedNoHidId = null;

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
      sc.ui = await getUi();
      check('race_ring: UI синхронизирован с загруженным уровнем (каталог: bando=0, bando_v3=1, race_ring=2)',
        sc.ui && sc.ui.levelId === 2 && sc.ui.levelCursor === 2, sc.ui);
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
      sc.ui = await getUi();
      check('bando: UI синхронизирован с загруженным уровнем (каталог: bando=0)',
        sc.ui && sc.ui.levelId === 0 && sc.ui.levelCursor === 0, sc.ui);
      sc.snapAfter = await cdp.eval(`window.__e2e.snapshot()`);
      sc.shotPage = await screenshot('bando-full', false);
      sc.shotCanvas = await screenshot('bando-canvas', true);
      check('bando: canvas WebGL1 отрисован (не чёрный)', sc.shotCanvas.stats && sc.shotCanvas.stats.nonBlackPct > 20 && sc.shotCanvas.stats.uniqueColors > 16, sc.shotCanvas.stats);
    } else {
      sc.shotPage = await screenshot('bando-failed', false);
    }
    sc.events = await eventsSummary(mark);
  })();

  /* Scenario 2b: T-013 bando_v3 «Завод „Восход“» (третий уровень, safe-вариант 51 МБ) */
  await (async () => {
    const sc = { name: 'bando_v3', url: baseUrl + '?level=levels/bando_v3/bando_v3.mtlvl' };
    scenarios.push(sc);
    const mark = cdp.mark();
    const t0 = Date.now();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp(90000);
    sc.loadMs = Date.now() - t0;
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    check('bando_v3: сцена запущена (running)', w.outcome === 'running', sc.snap ? { error: sc.snap.errorText, status: sc.snap.statusText } : null);
    check('bando_v3: уровень загружен', !!(w.snap && w.snap.info && w.snap.info.loaded), w.snap && w.snap.info);
    if (w.outcome === 'running') {
      await sleep(2000);
      sc.ui = await getUi();
      check('bando_v3: UI синхронизирован с загруженным уровнем (каталог: bando=0, bando_v3=1)',
        sc.ui && sc.ui.levelId === 1 && sc.ui.levelCursor === 1, sc.ui);
      sc.snapAfter = await cdp.eval(`window.__e2e.snapshot()`);
      sc.shotPage = await screenshot('bando_v3-full', false);
      sc.shotCanvas = await screenshot('bando_v3-canvas', true);
      check('bando_v3: canvas WebGL1 отрисован (не чёрный)', sc.shotCanvas.stats && sc.shotCanvas.stats.nonBlackPct > 20 && sc.shotCanvas.stats.uniqueColors > 16, sc.shotCanvas.stats);
      check('bando_v3: память в лимите 256 МиБ', sc.snapAfter.info && sc.snapAfter.info.heap_bytes <= 256 * 1024 * 1024, sc.snapAfter.info && { heap_bytes: sc.snapAfter.info.heap_bytes });
    } else {
      sc.shotPage = await screenshot('bando_v3-failed', false);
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
      sc.ui = await getUi();
      check('preset: UI синхронизирован с загруженным пресетом 7" long-range (каталог: 3"=0, 5_freestyle=1, 5_racing=2, 7_lr=3, 7_racing=4)',
        sc.ui && sc.ui.dronePresetId === 3 && sc.ui.presetCursor === 3, sc.ui);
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
    // T-250: canvas focus capture (клик по canvas -> клавиатура для UI/полёта).
    await clickCanvasAt(640, 360);
    const focusSnap = await cdp.eval(`({ active: document.activeElement && document.activeElement.id, captured: MTWebInput.status().captured, tabindex: document.getElementById('canvas').tabIndex })`);
    sc.focusSnap = focusSnap;
    check('canvas focus: canvas tabindex=0 и захват клавиатуры после клика', focusSnap.tabindex === 0 && focusSnap.active === 'canvas' && focusSnap.captured === true, focusSnap);
    await cdp.eval(`window.__e2ePrevented = []; window.addEventListener('keydown', function (ev) { window.__e2ePrevented.push({ code: ev.code, prevented: ev.defaultPrevented }); });`);
    // Keyboard: W (index 2), Digit1 (index 8)
    await cdp.send('Input.dispatchKeyEvent', keyInfo('KeyW', 'w', 87));
    await sleep(180);
    const keysW = await cdp.eval(`(() => { const a = new Uint8Array(11); MTWebInput.fillKeys(a); return Array.from(a); })()`);
    const prevented = await cdp.eval(`window.__e2ePrevented`);
    const hidDuringW = await getHid();
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', code: 'KeyW', key: 'w', windowsVirtualKeyCode: 87, nativeVirtualKeyCode: 87 });
    await sleep(150);
    const keysWUp = await cdp.eval(`(() => { const a = new Uint8Array(11); MTWebInput.fillKeys(a); return Array.from(a); })()`);
    sc.keyboardInput = { keysW, keysWUp, prevented, hidDuringW };
    check('keyboard: KeyW регистрируется в MTWebInput', keysW[2] === 1 && keysWUp[2] === 0, { down: keysW, up: keysWUp });
    check('keyboard: preventDefault для игровой клавиши (KeyW)', Array.isArray(prevented) && prevented.some(x => x.code === 'KeyW' && x.prevented === true), prevented);
    check('keyboard: клавиатура доходит до RC (pitch/gas меняются)', hidDuringW && (Math.abs(hidDuringW.ch[1]) > 0.01 || hidDuringW.rcUs[1] > 1500), hidDuringW && { ch: hidDuringW.ch, rcUs: hidDuringW.rcUs, inputSource: hidDuringW.inputSource });
    // Клик по боковой кнопке забирает фокус у canvas -> захват снят, клавиши сброшены.
    await cdp.eval(`(() => { const k = new Uint8Array(11); MTWebInput._state.keys[2] = 1; })()`);
    await clickElement('#btn-save');
    const blurSnap = await cdp.eval(`({ active: document.activeElement && document.activeElement.tagName, captured: MTWebInput.status().captured, keys: (() => { const a = new Uint8Array(11); MTWebInput.fillKeys(a); return Array.from(a); })() })`);
    sc.canvasBlur = blurSnap;
    check('canvas blur: потеря фокуса canvas снимает захват и очищает клавиши', blurSnap.active !== 'CANVAS' && blurSnap.captured === false && blurSnap.keys.every(v => v === 0), blurSnap);
    await clickCanvasAt(640, 360);

    await cdp.send('Input.dispatchKeyEvent', keyInfo('Digit1', '1', 49));
    await sleep(500);
    sc.snapKeyboard = await cdp.eval(`window.__e2e.snapshot()`);
    check('keyboard: источник ввода = клавиатура (5)', sc.snapKeyboard.status && sc.snapKeyboard.status.input_source === 5, sc.snapKeyboard.status && { input_source: sc.snapKeyboard.status.input_source });
    sc.shotKeyboard = await screenshot('input_keyboard-canvas', true);
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', code: 'Digit1', key: '1', windowsVirtualKeyCode: 49, nativeVirtualKeyCode: 49 });

    // T-250: паритет desktop — P открывает PAUSE-экран UI, Esc/P возвращают в FLIGHT,
    // выход из полёта через меню PAUSE + подтверждение модалки (кадры UI не останавливаются).
    const appSnapshot = `(() => { const s = window.__e2e.snapshot(); s.isPaused = window.MTWebAppInstance.isPaused(); s.ui = window.__e2e.ui(); return s; })()`;
    const frames0 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    const uiFlight = await getUi();
    check('UI: старт в ?level=... открывает FLIGHT (screen 3)', uiFlight && uiFlight.screen === 3 && uiFlight.screenId === 'flight', uiFlight);
    await tapKey('KeyP', 'p', 80);
    await sleep(250);
    const pausedSnap = await cdp.eval(appSnapshot);
    const framesPause1 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await sleep(600);
    const framesPause2 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    sc.pauseState = {
      frames0, framesPause1, framesPause2,
      paused: pausedSnap.isPaused, running: pausedSnap.running, ui: pausedSnap.ui,
      statusText: pausedSnap.statusText
    };
    check('pause: P открывает экран PAUSE (screen 4), кадры UI продолжают рендериться',
      pausedSnap.isPaused === true && pausedSnap.ui && pausedSnap.ui.screen === 4 && framesPause2 > framesPause1, sc.pauseState);
    sc.shotPause = await screenshot('pause-canvas', true);
    await tapKey('KeyP', 'p', 80);
    await sleep(300);
    const resumedSnap = await cdp.eval(appSnapshot);
    const framesResume = await cdp.eval(`window.Module._mt_web_frame_count()`);
    sc.resumeState = {
      paused: resumedSnap.isPaused, running: resumedSnap.running, frames: framesResume, ui: resumedSnap.ui
    };
    check('pause: повторный P возобновляет FLIGHT (screen 3)', resumedSnap.isPaused === false && resumedSnap.ui && resumedSnap.ui.screen === 3 && framesResume > framesPause2, sc.resumeState);
    await tapKey('Escape', 'Escape', 27);
    await sleep(250);
    const escPause = await getUi();
    check('pause: Esc в полёте открывает PAUSE (desktop-паритет)', escPause && escPause.screen === 4, escPause);
    // PAUSE: фокус 0 resume, 1 restart, 2 settings, 3 exit -> Down x3 + Enter -> модалка -> Right + Enter -> MAIN.
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    const pauseFocusExit = await getUi();
    await tapKey('Enter', 'Enter', 13);
    const modalSnap = await getUi();
    await tapKey('ArrowRight', 'ArrowRight', 39);
    await tapKey('Enter', 'Enter', 13);
    await sleep(300);
    const exitSnap = await cdp.eval(appSnapshot);
    sc.exitState = {
      pauseFocusExit, modal: modalSnap, ui: exitSnap.ui, running: exitSnap.running,
      paused: exitSnap.isPaused, statusText: exitSnap.statusText, errorText: exitSnap.errorText
    };
    check('pause: выход из полёта через меню PAUSE + модалка подтверждения -> MAIN (screen 0)',
      pauseFocusExit.focus === 3 && modalSnap.modal === 2 && exitSnap.ui && exitSnap.ui.screen === 0 && exitSnap.ui.flightActive === 0 && exitSnap.running === true, sc.exitState);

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
        check('gamepad(симуляция): стик вверх (axes[3]<0) даёт pitch > центра (desktop-конвенция)',
          padInfo.pitch > 1024 && padInfo.pitch <= 2047, { pitch: padInfo.pitch });
        sc.shotCanvas = await screenshot('gamepad_sim-canvas', true);
      }
      sc.events = await eventsSummary(mark);
    } finally {
      await setGamepadInjection(false);
    }
  })();

  /* Scenario 9: WebHID unavailable (navigator.hid нет) — понятная ошибка, не падение */
  await (async () => {
    const sc = { name: 'webhid_unavailable', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    const mark = cdp.mark();
    await setNoHidInjection(true);
    try {
      await cdp.send('Page.navigate', { url: sc.url });
      const w = await waitApp();
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      sc.snap = w.snap || null;
      if (w.outcome === 'running') {
        await clickElement('#btn-hid');
        await sleep(500);
        const after = await cdp.eval(`window.__e2e.snapshot()`);
        sc.hidAfterClick = { logTail: after.logText.split('\n').slice(-4), hid: after.hid, running: after.running,
                             statusText: after.statusText, input_source: after.status && after.status.input_source };
        const errText = (after.logText || '') + ' ' + (after.statusText || '');
        check('WebHID (нет navigator.hid): понятная ошибка без падения', after.running === true &&
          /WebHID недоступен/i.test(errText), sc.hidAfterClick);
      } else {
        check('WebHID (нет navigator.hid): понятная ошибка без падения', false, { skipped: 'runtime not running' });
      }
      sc.events = await eventsSummary(mark);
    } finally {
      await setNoHidInjection(false);
    }
  })();

  /* Scenario 10: меню desktop-паритета → экраны/настройки/калибровка/привязки → localStorage */
  await (async () => {
    const sc = { name: 'menu_ui_settings_storage', url: baseUrl };
    scenarios.push(sc);
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
    const mark = cdp.mark();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    if (w.outcome !== 'running') {
      check('меню: главный экран MAIN запущен', false, { error: sc.snap && sc.snap.errorText });
      sc.events = await eventsSummary(mark);
      return;
    }
    await sleep(400);
    sc.menuUi = await getUi();
    sc.shotMenu = await screenshot('menu-main-canvas', true);
    check('меню: старт без ?level= открывает MAIN и каталог уровней/пресетов',
      sc.menuUi && sc.menuUi.screen === 0 && sc.menuUi.screenId === 'main' &&
      sc.menuUi.levelCount >= 3 && sc.menuUi.presetCount >= 3, sc.menuUi);
    check('меню: MAIN отрисован (не чёрный)', sc.shotMenu.stats && sc.shotMenu.stats.nonBlackPct > 10, sc.shotMenu.stats);

    // Клавиатура: canvas фокус -> Enter (MAIN row0 FLIGHT/LEVELS) -> LEVELS
    await clickCanvasAt(640, 360);
    const focusMenu = await cdp.eval(`({ active: document.activeElement && document.activeElement.id, captured: MTWebInput.status().captured })`);
    check('меню: клик по canvas захватывает клавиатуру', focusMenu.active === 'canvas' && focusMenu.captured === true, focusMenu);
    await tapKey('Enter', 'Enter', 13);
    const levelsUi = await getUi();
    check('меню: Enter на MAIN открывает LEVELS (screen 1)', levelsUi && levelsUi.screen === 1 && levelsUi.screenId === 'levels', levelsUi);
    const presetBefore = levelsUi ? levelsUi.presetCursor : -1;
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowLeft', 'ArrowLeft', 37);
    const levelsSel = await getUi();
    check('меню: выбор уровня/пресета в LEVELS (focus/cursor меняются)',
      levelsSel && levelsSel.focus === 1 && levelsSel.presetCursor !== presetBefore, { before: presetBefore, after: levelsSel });
    await tapKey('Escape', 'Escape', 27);
    const backMain = await getUi();
    check('меню: Esc из LEVELS возвращает MAIN (screen 0)', backMain && backMain.screen === 0, backMain);

    // Мышь: клик по строке «Настройки» на canvas (MAIN row1: x 92..596, y 202..242 вирт. 1280x720)
    await clickCanvasAt(300, 222);
    const settingsUi = await getUi();
    sc.mouseSettings = settingsUi;
    check('мышь: клик по строке SETTINGS на canvas открывает SETTINGS (screen 8)', settingsUi && settingsUi.screen === 8 && settingsUi.screenId === 'settings', settingsUi);

    // Настройки: язык (tab0 row0 Right -> EN), FPS (row3 Right), затем вкладки Q/E и калибровка/привязки.
    await tapKey('ArrowRight', 'ArrowRight', 39);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowRight', 'ArrowRight', 39);
    const settingsChanged = await getUi();
    await tapKey('KeyE', 'e', 69);
    const tab1 = await getUi();
    await tapKey('KeyE', 'e', 69);
    const tab2 = await getUi();
    check('настройки: Q/E переключают вкладки (INPUT tab 2)', tab1 && tab1.tab === 1 && tab2 && tab2.tab === 2, { tab1, tab2 });
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('Enter', 'Enter', 13);
    await sleep(300);
    const calUi = await getUi();
    sc.calShot = await screenshot('menu-calibration-canvas', true);
    check('калибровка HID: экран CALIBRATION доступен из настроек (screen 9) и отрисован',
      calUi && calUi.screen === 9 && calUi.screenId === 'calibration' && sc.calShot.stats && sc.calShot.stats.nonBlackPct > 5, { ui: calUi, stats: sc.calShot.stats });
    await tapKey('Escape', 'Escape', 27);
    await sleep(200);
    const calBack = await getUi();
    check('калибровка HID: Esc отменяет мастер и возвращает SETTINGS (screen 8)', calBack && calBack.screen === 8, calBack);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('Enter', 'Enter', 13);
    await sleep(200);
    const bindUi = await getUi();
    check('привязки: экран BINDINGS доступен (screen 10)', bindUi && bindUi.screen === 10 && bindUi.screenId === 'bindings', bindUi);
    await tapKey('Escape', 'Escape', 27);
    await sleep(150);
    await tapKey('Escape', 'Escape', 27);
    await sleep(400);
    const savedSnap = await cdp.eval(`window.__e2e.snapshot()`);
    const uiKeyVal = await cdp.eval(`localStorage.getItem('fuckpv.ui.v1')`);
    const savedUi = await getUi();
    sc.settingsSaved = { uiKeyHead: uiKeyVal ? uiKeyVal.slice(0, 300) : null, keys: Object.keys(savedSnap.storage || {}),
                         status: savedSnap.status, ui: savedUi, changed: settingsChanged };
    check('localStorage: настройки/графика/калибровка сохранены при выходе из SETTINGS',
      ['fuckpv.ui.v1', 'fuckpv.graphics.v1', 'fuckpv.calibration.v1'].every(k => sc.settingsSaved.keys.includes(k)) &&
      uiKeyVal && /"lang":\s*"en"/.test(uiKeyVal) && /"show_fps":\s*1/.test(uiKeyVal) &&
      savedSnap.status && savedSnap.status.storage_saves >= 1 && savedUi && savedUi.screen === 0, sc.settingsSaved);

    // Reload: настройки прочитаны из localStorage, приложение снова в меню.
    await cdp.send('Page.navigate', { url: sc.url });
    const w2 = await waitApp();
    await sleep(300);
    const reloadUi = await getUi();
    const reloadSnap = await cdp.eval(`window.__e2e.snapshot()`);
    sc.reload = { outcome: w2.outcome, ui: reloadUi, status: reloadSnap.status, storage: reloadSnap.storage };
    check('localStorage: повторное чтение после reload (MAIN, storage_loads >= 1)',
      w2.outcome === 'running' && reloadUi && reloadUi.screen === 0 && reloadSnap.status && reloadSnap.status.storage_loads >= 1, sc.reload);
    const uiKeyReload = await cdp.eval(`localStorage.getItem('fuckpv.ui.v1')`);
    check('localStorage: изменения сохранились после reload', uiKeyReload && /"lang":\s*"en"/.test(uiKeyReload), { head: uiKeyReload && uiKeyReload.slice(0, 200) });

    // Повреждённый ключ: при загрузке — дефолты, ключ не перезаписывается и при
    // последующем сохранении (страницу перед reload не даём перезаписать onHide).
    await cdp.eval(`(function () { const a = window.MTWebAppInstance; if (a) a.onHide = function () {}; localStorage.setItem('fuckpv.ui.v1', '{corrupt-save-test'); })();`);
    await cdp.send('Page.navigate', { url: sc.url });
    const wCorrupt = await waitApp();
    await sleep(250);
    const corruptAfterLoad = await cdp.eval(`localStorage.getItem('fuckpv.ui.v1')`);
    await clickElement('#btn-save');
    await sleep(300);
    const corruptAfterSave = await cdp.eval(`localStorage.getItem('fuckpv.ui.v1')`);
    check('localStorage: повреждённый ключ не перезаписывается при загрузке и сохранении',
      wCorrupt.outcome === 'running' && corruptAfterLoad === '{corrupt-save-test' &&
      corruptAfterSave === '{corrupt-save-test', { outcome: wCorrupt.outcome, load: corruptAfterLoad, save: corruptAfterSave });
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);

    // Выход из приложения: MAIN -> SETTINGS -> вкладка SYS (E x5) -> строка quit (Down x6) -> модалка -> подтверждение.
    await cdp.send('Page.navigate', { url: sc.url });
    const w3 = await waitApp();
    if (w3.outcome === 'running') {
      await clickCanvasAt(640, 360);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('Enter', 'Enter', 13);
      for (let i = 0; i < 5; i++) await tapKey('KeyE', 'e', 69);
      for (let i = 0; i < 6; i++) await tapKey('ArrowDown', 'ArrowDown', 40);
      const quitFocus = await getUi();
      await tapKey('Enter', 'Enter', 13);
      await tapKey('ArrowRight', 'ArrowRight', 39);
      await tapKey('Enter', 'Enter', 13);
      await sleep(400);
      const quitSnap = await cdp.eval(`window.__e2e.snapshot()`);
      const quitUi = await getUi();
      sc.quit = { focus: quitFocus, ui: quitUi, running: quitSnap.running, statusText: quitSnap.statusText };
      check('выход: SYS → Выход → модалка подтверждения останавливает приложение',
        quitFocus && quitFocus.tab === 5 && quitFocus.focus === 6 && quitUi && quitUi.quitRequested === 1 &&
        quitSnap.running === false && /Выход/.test(quitSnap.statusText), sc.quit);
    }
    sc.events = await eventsSummary(mark);
  })();

  /* Scenario 11: WebHID mock (реальный путь requestDevice → open → inputreport → RC/FC) */
  await (async () => {
    const sc = { name: 'webhid_mock', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    await setMockHidInjection(true);
    try {
      const mark = cdp.mark();
      await cdp.send('Page.navigate', { url: sc.url });
      const w = await waitApp();
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      sc.snap = w.snap || null;
      if (w.outcome !== 'running') {
        check('WebHID(mock): сцена запущена', false, { error: sc.snap && sc.snap.errorText });
        sc.events = await eventsSummary(mark);
        return;
      }
      await clickElement('#btn-hid');
      await sleep(400);
      const reqInfo = await cdp.eval(`({ requests: __mockHid.requests, opened: __mockHid.opened })`);
      await cdp.eval(`__mockHid.start([16384, 0, -32768, 0, 0, 0, 0, 0], 1)`);
      await waitFor(async () => {
        const h = await getHid();
        const st = await cdp.eval(`MTWebInput.status()`);
        const s = await cdp.eval(`window.__e2e.status()`);
        const good = h && h.backend === 3 && h.connected === 1 && h.rcUs[0] > 1600 &&
                     st.hidReports > 2 && s && s.input_source === 3;
        return { done: !!good, h, st, s };
      }, 5000, 200);
      await sleep(300);
      const after = await cdp.eval(`window.__e2e.snapshot()`);
      const hidInfo = await getHid();
      const inputStatus = await cdp.eval(`MTWebInput.status()`);
      sc.webhid = { reqInfo, hid: after.hid, hidInfo, inputStatus, status: after.status,
                    statusText: after.statusText, logTail: after.logText.split('\n').slice(-6),
                    ui: await getUi() };
      check('WebHID(mock): requestDevice вызван кнопкой, устройство открыто',
        reqInfo.requests === 1 && reqInfo.opened === 1 && inputStatus.hidDevices === 1 &&
        inputStatus.connected === true && inputStatus.hidReports > 0, { reqInfo, inputStatus });
      check('WebHID(mock): статус показывает открытое устройство и отчёты',
        /WebHID:.*Radiomaster.*открыт.*отчёты/i.test(inputStatus.statusText || '') &&
        /WebHID:.*Radiomaster/i.test(after.statusText || ''), { statusText: inputStatus.statusText, pageStatus: after.statusText });
      check('WebHID(mock): разбор дескриптора/осей/кнопок дошёл до C/RC (backend 3, rcUs)',
        hidInfo && hidInfo.backend === 3 && hidInfo.connected === 1 && hidInfo.deviceOpen === 1 &&
        hidInfo.samplesProduced > 0 && hidInfo.rcUs[0] > 1600 && hidInfo.rcUs[0] < 1900 &&
        hidInfo.rcUs[2] < 1100 && after.status && after.status.input_source === 3,
        { hidInfo, input_source: after.status && after.status.input_source });
      sc.shotWebhid = await screenshot('webhid_mock-canvas', true);

      // Нейтрализуем стики/кнопки пульта перед UI-навигацией (иначе отклонённый
      // стик в PAUSE сразу активирует Resume/пункт меню).
      await cdp.eval(`__mockHid.start([0, 0, -32768, 0, 0, 0, 0, 0], 0)`);
      await sleep(250);

      // Калибровка HID с активным WebHID-устройством: PAUSE -> SETTINGS -> INPUT -> CALIBRATION.
      await clickCanvasAt(640, 360);
      await tapKey('KeyP', 'p', 80);
      await sleep(200);
      const pauseUi = await getUi();
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('Enter', 'Enter', 13);
      await sleep(200);
      const setUi = await getUi();
      await tapKey('KeyE', 'e', 69);
      await tapKey('KeyE', 'e', 69);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('Enter', 'Enter', 13);
      await sleep(500);
      const calUi = await getUi();
      const hidCal = await getHid();
      sc.hidCalibration = { pauseUi: pauseUi && pauseUi.screen, setUi: setUi && setUi.screen, calUi, hidCal, inputStatus: await cdp.eval(`MTWebInput.status()`) };
      check('калибровка HID: мастер открыт при активном WebHID и получает raw-сэмплы',
        pauseUi && pauseUi.screen === 4 && setUi && setUi.screen === 8 &&
        calUi && calUi.screen === 9 && hidCal && hidCal.samplesProduced > hidInfo.samplesProduced,
        sc.hidCalibration);
      sc.shotCalHid = await screenshot('webhid_calibration-canvas', true);
      await tapKey('Escape', 'Escape', 27);
      await sleep(200);

      // Потеря устройства: disconnect -> статус/ошибка, возврат на keyboard fallback без падения.
      await cdp.eval(`__mockHid.disconnect()`);
      await sleep(1800);
      const afterDisc = await cdp.eval(`window.__e2e.snapshot()`);
      const hidAfterDisc = await getHid();
      const inputAfterDisc = await cdp.eval(`MTWebInput.status()`);
      sc.disconnect = { hid: afterDisc.hid, inputStatus: inputAfterDisc, hidInfo: hidAfterDisc,
                        running: afterDisc.running, status: afterDisc.status, statusText: afterDisc.statusText,
                        logTail: afterDisc.logText.split('\n').slice(-5) };
      check('WebHID(mock): потеря устройства → подключение снято, понятная ошибка',
        inputAfterDisc.hidDevices === 0 && inputAfterDisc.connected === false &&
        /отключ|WebHID/i.test(inputAfterDisc.lastError || ''), inputAfterDisc);
      check('WebHID(mock): после потери — keyboard fallback, приложение работает',
        afterDisc.running === true && hidAfterDisc && hidAfterDisc.connected === 0 &&
        (hidAfterDisc.inputSource === 5 || hidAfterDisc.inputSource === 4) &&
        afterDisc.status && afterDisc.status.input_source === hidAfterDisc.inputSource, sc.disconnect);
      sc.events = await eventsSummary(mark);
    } finally {
      await setMockHidInjection(false);
    }
  })();

  /* Scenario 12: T-250 паритет меню — загрузка обоих уровней из меню и колесо */
  await (async () => {
    const sc = { name: 'menu_level_load_wheel', url: baseUrl };
    scenarios.push(sc);
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
    const mark = cdp.mark();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    if (w.outcome !== 'running') {
      check('меню-загрузка: MAIN запущен', false, { error: sc.snap && sc.snap.errorText });
      sc.events = await eventsSummary(mark);
      return;
    }
    await sleep(300);
    await clickCanvasAt(640, 360);
    const beforeWheel = await getUi();
    await wheelCanvasAt(800, 300, 120); /* колесо вниз */
    const afterWheelDown = await getUi();
    await wheelCanvasAt(800, 300, -120); /* колесо вверх */
    const afterWheelUp = await getUi();
    sc.wheelMain = { beforeWheel, afterWheelDown, afterWheelUp };
    check('колесо (MAIN): вниз увеличивает фокус, вверх возвращает (web=desktop)',
      beforeWheel && afterWheelDown && afterWheelUp &&
      afterWheelDown.focus === beforeWheel.focus + 1 && afterWheelUp.focus === beforeWheel.focus,
      sc.wheelMain);

    await tapKey('Enter', 'Enter', 13);
    const levelsUi = await getUi();
    check('меню-загрузка: Enter на MAIN открывает LEVELS', levelsUi && levelsUi.screen === 1 && levelsUi.screenId === 'levels', levelsUi);
    const lvlWheel0 = await getUi();
    await wheelCanvasAt(800, 300, 120);
    const lvlWheel1 = await getUi();
    await wheelCanvasAt(800, 300, -120);
    const lvlWheel2 = await getUi();
    sc.wheelLevels = { lvlWheel0, lvlWheel1, lvlWheel2 };
    check('колесо (LEVELS): вниз увеличивает фокус, вверх возвращает',
      lvlWheel0 && lvlWheel1 && lvlWheel2 &&
      lvlWheel1.focus === lvlWheel0.focus + 1 && lvlWheel2.focus === lvlWheel0.focus,
      sc.wheelLevels);

    await tapKey('Enter', 'Enter', 13);
    const raceWaitRes = await waitFor(async () => {
      const ui = await getUi();
      const snap = await cdp.eval(`window.__e2e.snapshot()`);
      const info = snap && snap.info;
      /* каталог сортируется по пути: bando (0), bando_v3 (1), race_ring (2) */
      const ok = ui && ui.screen === 3 && ui.flightActive === 1 && info && info.loaded &&
                 /Bando/i.test(info.name || '');
      return { done: !!ok, ui, info, log: snap && snap.logText, statusText: snap && snap.statusText };
    }, 20000, 250);
    const raceWait = raceWaitRes.last || raceWaitRes;
    sc.race = { ui: raceWait.ui, info: raceWait.info, statusText: raceWait.statusText,
                logTail: (raceWait.log || '').split('\n').slice(-12) };
    check('меню-загрузка: выбор первого уровня (bando) из LEVELS запускает полёт',
      raceWait.ui && raceWait.ui.screen === 3 && raceWait.ui.flightActive === 1 &&
      raceWait.info && raceWait.info.loaded && /Bando/i.test(raceWait.info.name || ''),
      sc.race);
    check('меню-загрузка: bando загружен (preset+level в журнале)',
      /preset loaded:/.test(raceWait.log || '') && /level loaded:/.test(raceWait.log || ''),
      { logTail: sc.race.logTail });

    /* Второй уровень из меню: reload -> LEVELS -> вниз -> Enter (bando_v3, T-013) */
    await cdp.send('Page.navigate', { url: sc.url });
    const w2 = await waitApp();
    await sleep(300);
    await clickCanvasAt(640, 360);
    await tapKey('Enter', 'Enter', 13);
    await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('Enter', 'Enter', 13);
    const bandoWaitRes = await waitFor(async () => {
      const ui = await getUi();
      const snap = await cdp.eval(`window.__e2e.snapshot()`);
      const info = snap && snap.info;
      const ok = ui && ui.screen === 3 && ui.flightActive === 1 && info && info.loaded &&
                 /Bando V3/i.test(info.name || '');
      return { done: !!ok, ui, info, log: snap && snap.logText, statusText: snap && snap.statusText };
    }, 60000, 250);
    const bandoWait = bandoWaitRes.last || bandoWaitRes;
    sc.bando = { ui: bandoWait.ui, info: bandoWait.info, statusText: bandoWait.statusText,
                 logTail: (bandoWait.log || '').split('\n').slice(-12) };
    check('меню-загрузка: выбор второго уровня (bando_v3) из LEVELS запускает полёт',
      bandoWait.ui && bandoWait.ui.screen === 3 && bandoWait.ui.flightActive === 1 &&
      bandoWait.info && bandoWait.info.loaded && /Bando V3/i.test(bandoWait.info.name || ''),
      sc.bando);
    check('меню-загрузка: bando_v3 загружен (preset+level в журнале)',
      /preset loaded:/.test(bandoWait.log || '') && /level loaded:/.test(bandoWait.log || ''),
      { logTail: sc.bando.logTail });
    sc.events = await eventsSummary(mark);
  })();

  /* Scenario 13: T-250 калибровка (полный мастер), сохранение и arm (WebHID mock) */
  await (async () => {
    const sc = { name: 'calibration_save_arm', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
    scenarios.push(sc);
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
    await setMockHidInjection(true);
    try {
      const mark = cdp.mark();
      await cdp.send('Page.navigate', { url: sc.url });
      const w = await waitApp();
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      sc.snap = w.snap || null;
      if (w.outcome !== 'running') {
        check('калибровка: сцена запущена', false, { error: sc.snap && sc.snap.errorText });
        sc.events = await eventsSummary(mark);
        return;
      }
      await clickElement('#btn-hid');
      await sleep(300);
      await cdp.eval(`window.__calAxes = [0, 0, 0, 0, 1024, 1024, 1024, 1024];
        window.__calBtn = 0;
        window.__mockHid.start(window.__calAxes, window.__calBtn);`);
      await cdp.eval(`window.__mockHid.timer && clearInterval(window.__mockHid.timer);
        window.__calTimer = setInterval(function () { window.__mockHid.send(window.__calAxes, window.__calBtn); }, 16);`);
      await sleep(300);
      const hidBefore = await getHid();

      /* Вход: клик по canvas, P -> PAUSE, Down x3 -> SETTINGS (row 2), E x2 -> INPUT, Down x2, Enter */
      await clickCanvasAt(640, 360);
      await tapKey('KeyP', 'p', 80);
      await sleep(200);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('Enter', 'Enter', 13);
      await sleep(200);
      await tapKey('KeyE', 'e', 69);
      await tapKey('KeyE', 'e', 69);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('ArrowDown', 'ArrowDown', 40);
      await tapKey('Enter', 'Enter', 13);
      await sleep(300);
      let ui = await getUi();
      check('калибровка: мастер открыт', ui && ui.screen === 9, ui);

      /* Шаг 0 -> 1: Enter (next) */
      await tapKey('Enter', 'Enter', 13);
      await sleep(250);
      /* центрированные оси (в т.ч. газ: центр калибруется в 0) */
      await cdp.eval(`window.__calAxes = [0, 0, 0, 0, 1024, 1024, 1024, 1024];`);
      await sleep(250);
      /* Шаг 1 -> 2: Enter (capture center) */
      await tapKey('Enter', 'Enter', 13);
      await sleep(250);
      /* Шаг 2: прогнать оси по краям */
      await cdp.eval(`window.__calAxes = [0, 0, 0, 0, 1024, 1024, 1024, 1024];`);
      await sleep(150);
      await cdp.eval(`window.__calAxes = [32767, 32767, 32767, 32767, 1024, 1024, 1024, 1024];`);
      await sleep(150);
      await cdp.eval(`window.__calAxes = [-32768, -32768, -32768, -32768, 1024, 1024, 1024, 1024];`);
      await sleep(150);
      await cdp.eval(`window.__calAxes = [0, 0, 0, 0, 1024, 1024, 1024, 1024];`);
      await sleep(200);
      await tapKey('Enter', 'Enter', 13);
      await sleep(250);
      /* Шаг 3: 4 направления — подаём 4 разных оси по очереди с удержанием */
      const feedHold = async (axes) => {
        await cdp.eval(`window.__calAxes = ${JSON.stringify(axes)};`);
        await sleep(500);
        await cdp.eval(`window.__calAxes = [0, 0, 0, 0, 1024, 1024, 1024, 1024];`);
        await sleep(200);
      };
      await feedHold([32767, 0, 0, 0, 1024, 1024, 1024, 1024]);
      await feedHold([0, 32767, 0, 0, 1024, 1024, 1024, 1024]);
      await feedHold([0, 0, 32767, 0, 1024, 1024, 1024, 1024]);
      await feedHold([0, 0, 0, 32767, 1024, 1024, 1024, 1024]);
      await tapKey('Enter', 'Enter', 13);
      await sleep(250);
      /* Шаг 4: Enter */
      await tapKey('Enter', 'Enter', 13);
      await sleep(250);
      /* Шаг 5: Enter -> finish/save */
      await tapKey('Enter', 'Enter', 13);
      await sleep(600);
      ui = await getUi();
      const snap = await cdp.eval(`window.__e2e.snapshot()`);
      const calKey = await cdp.eval(`localStorage.getItem('fuckpv.calibration.v1')`);
      sc.cal = { ui, status: snap && snap.status, storage: snap && snap.storage,
                 calHead: calKey ? calKey.slice(0, 300) : null,
                 logTail: (snap && snap.logText ? snap.logText : '').split('\n').slice(-10) };
      let calJson = null;
      try { calJson = JSON.parse(calKey || 'null'); } catch (e) { calJson = null; }
      sc.calParsed = calJson ? {
        axisCount: calJson.profile && calJson.profile.report &&
          calJson.profile.report.layout_override && (calJson.profile.report.layout_override.axes || []).length,
        switches: calJson.profile && (calJson.profile.switches || []).map(s => ({ name: s.name, source: s.source, index: s.index, aux: s.aux_channel })),
        channels: calJson.profile && (calJson.profile.channels || []).map(c => ({ ch: c.channel, src: c.src_axis, min: c.min, max: c.max, center: c.center }))
      } : null;
      check('калибровка: JSON содержит layout_override (8 осей) и ARM-свитч',
        sc.calParsed && sc.calParsed.axisCount === 8 && sc.calParsed.switches &&
        sc.calParsed.switches.length >= 1 && sc.calParsed.switches[0].aux === 0,
        sc.calParsed);
      check('калибровка: маппинг 4 каналов (roll/pitch/throttle/yaw) и полный диапазон min/max',
        sc.calParsed && sc.calParsed.channels &&
        sc.calParsed.channels.length === 4 &&
        sc.calParsed.channels.every(c => c.min === 0 && c.max === 2047 && c.center === 1024) &&
        sc.calParsed.channels.map(c => c.src).join(',') === '0,1,2,3',
        sc.calParsed && sc.calParsed.channels);
      check('калибровка: мастер завершён и вернулся в SETTINGS (save при завершении)',
        ui && ui.screen === 8 && calKey && /"layout_override"/.test(calKey) &&
        /"switches"/.test(calKey) && snap && snap.status && snap.status.storage_saves >= 1,
        sc.cal);
      check('калибровка: профиль сохранил калиброванные min/max/center',
        calKey && /"min":\s*0/.test(calKey) && /"max":\s*2047/.test(calKey),
        { calHead: sc.cal.calHead });

      /* Arm через кнопку 0 (кнопка A / SW1 / WebHID button0) после калибровки */
      await tapKey('Escape', 'Escape', 27); /* settings back? */
      await sleep(200);
      await tapKey('Escape', 'Escape', 27);
      await sleep(200);
      /* возвращаемся в полёт: reload direct level, профиль калибровки из localStorage */
      await cdp.send('Page.navigate', { url: sc.url });
      const w2 = await waitApp();
      await sleep(250);
      await clickElement('#btn-hid');
      await sleep(300);
      await cdp.eval(`window.__calButtonHold = 1;`);
      await cdp.eval(`window.__mockHid.start([0, 0, -32768, 0, 1024, 1024, 1024, 1024], 1);`);
      await cdp.eval(`window.__mockHid.timer && clearInterval(window.__mockHid.timer);
        window.__calTimer = setInterval(function () { window.__mockHid.send([0, 0, -32768, 0, 1024, 1024, 1024, 1024], 1); }, 16);`);
      await sleep(1800);
      const uiArm = await getUi();
      const hidArm = await getHid();
      const snapArm = await cdp.eval(`window.__e2e.snapshot()`);
      sc.arm = { outcome: w2.outcome, ui: uiArm, hid: hidArm,
                 statusText: snapArm && snapArm.statusText,
                 logTail: (snapArm && snapArm.logText || '').split('\n').slice(-12) };
      check('arm: удержание кнопки/свитча AUX1 вооружает FC (armed=1)',
        w2.outcome === 'running' && uiArm && uiArm.armed === 1, sc.arm);
      await cdp.eval(`if (window.__calTimer) clearInterval(window.__calTimer);`);
      await cdp.eval(`window.__mockHid.start([0, 0, -32768, 0, 1024, 1024, 1024, 1024], 0);`);
      await cdp.eval(`window.__mockHid.timer && clearInterval(window.__mockHid.timer);
        window.__calTimer = setInterval(function () { window.__mockHid.send([0, 0, -32768, 0, 1024, 1024, 1024, 1024], 0); }, 16);`);
      await sleep(800);
      const uiDisarm = await getUi();
      sc.disarm = { ui: uiDisarm };
      check('arm: снятие кнопки/свитча AUX1 снимает ARM (armed=0)',
        uiDisarm && uiDisarm.armed === 0, sc.disarm);
      sc.events = await eventsSummary(mark);
    } finally {
      await setMockHidInjection(false);
    }
  })();

  /* Scenario 15: T-250 полётный паритет WebHID (Pocket 19 Б, reportId=0,
   * 24 кнопки + 8 осей 0..2047) при конфликтующем Gamepad API: стики и
   * направления AETR, AUX1..4 на FC, ARM на старте, stick_mode Mode 4. */
  const near = (v, w, tol) => typeof v === 'number' && Math.abs(v - w) <= tol;
  await setPocketMockInjection(true);
  let flightParityOk = false;
  try {
    {
      const sc = { name: 'flight_parity_pocket', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
      scenarios.push(sc);
      await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
      const mark = cdp.mark();
      await cdp.send('Page.navigate', { url: sc.url });
      const w = await waitApp();
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      if (w.outcome === 'running') {
        await cdp.eval(`window.__conflictGamepadOn = true;`);
        await clickElement('#btn-hid');
        await sleep(350);
        /* ARM (AUX1 = ось 4) высокий с первого отчёта: свежий полёт должен
         * вооружиться, а конфликтующий Gamepad не перебивает WebHID. */
        await cdp.eval(`window.__pocketHid.start([1024,1024,0,1024,2047,0,0,0], 0)`);
        await sleep(1800);
        const armStart = { ui: await getUi(), hid: await getHid() };
        sc.armStart = armStart;
        check('полёт Pocket: WebHID backend 3, ARM/AUX1 high на старте вооружает FC',
          armStart.hid && armStart.hid.inputSource === 3 && armStart.hid.backend === 3 &&
          armStart.ui && armStart.ui.armed === 1 && armStart.hid.fcRcUs &&
          armStart.hid.fcRcUs[4] > 1900, armStart);

        const sendAxes = async (axes, btn, waitMs) => {
          await cdp.eval(`window.__pocketHid.start(${JSON.stringify(axes)}, ${btn || 0});`);
          await sleep(waitMs || 260);
          return await getHid();
        };
        const neutral = [1024, 1024, 0, 1024, 0, 0, 0, 0];
        let h = await sendAxes(neutral, 0, 500);
        sc.neutral = h;
        check('полёт Pocket (Gamepad конфликтует): нейтраль идёт с WebHID, не с Gamepad',
          h && h.inputSource === 3 && h.fcRcUs &&
          near(h.fcRcUs[0], 1500, 25) && near(h.fcRcUs[1], 1500, 25) &&
          near(h.fcRcUs[2], 1000, 25) && near(h.fcRcUs[3], 1500, 25) &&
          near(h.ch[0], 0, 0.05) && near(h.ch[1], 0, 0.05), h);

        h = await sendAxes([2047, 1024, 0, 1024, 0, 0, 0, 0], 0);
        check('полёт Pocket: roll (ось 0 вправо) -> FC roll высокий, остальные нейтральны',
          near(h.fcRcUs[0], 2000, 30) && near(h.fcRcUs[1], 1500, 30) &&
          near(h.fcRcUs[2], 1000, 30) && near(h.fcRcUs[3], 1500, 30), h.fcRcUs);
        h = await sendAxes([1024, 2047, 0, 1024, 0, 0, 0, 0], 0);
        check('полёт Pocket: pitch (ось 1 вверх) -> FC pitch высокий',
          near(h.fcRcUs[0], 1500, 30) && near(h.fcRcUs[1], 2000, 30) &&
          near(h.fcRcUs[2], 1000, 30) && near(h.fcRcUs[3], 1500, 30), h.fcRcUs);
        h = await sendAxes([1024, 1024, 2047, 1024, 0, 0, 0, 0], 0);
        check('полёт Pocket: throttle (ось 2 вверх) -> FC throttle высокий',
          near(h.fcRcUs[0], 1500, 30) && near(h.fcRcUs[1], 1500, 30) &&
          near(h.fcRcUs[2], 2000, 30) && near(h.fcRcUs[3], 1500, 30), h.fcRcUs);
        h = await sendAxes([1024, 1024, 0, 2047, 0, 0, 0, 0], 0);
        check('полёт Pocket: yaw (ось 3 вправо) -> FC yaw высокий',
          near(h.fcRcUs[0], 1500, 30) && near(h.fcRcUs[1], 1500, 30) &&
          near(h.fcRcUs[2], 1000, 30) && near(h.fcRcUs[3], 2000, 30), h.fcRcUs);

        h = await sendAxes([1024, 1024, 0, 1024, 0, 2047, 0, 0], 0);
        check('полёт Pocket: AUX2 (ось 5) доходит до FC, AUX1/AUX3/AUX4 low',
          h.fcRcUs && near(h.fcRcUs[5], 2000, 30) && near(h.fcRcUs[4], 1000, 30) &&
          near(h.fcRcUs[6], 1000, 30) && near(h.fcRcUs[7], 1000, 30), h.fcRcUs);
        h = await sendAxes([1024, 1024, 0, 1024, 0, 0, 2047, 2047], 0);
        check('полёт Pocket: AUX3/AUX4 (оси 6/7) доходят до FC',
          h.fcRcUs && near(h.fcRcUs[6], 2000, 30) && near(h.fcRcUs[7], 2000, 30), h.fcRcUs);

        /* Stick mode 4 (mode=3): roll уходит в FC yaw-позицию — ветка была
         * только в desktop; web должен паритетно переставлять rc_us[0]<->[2]. */
        await navigateWithStorage(sc.url, {
          'fuckpv.ui.v1': JSON.stringify({ format_version: 1, stick_mode: 3 })
        });
        await waitApp();
        await clickElement('#btn-hid');
        await sleep(350);
        await cdp.eval(`window.__pocketHid.start([2047,1024,0,1024,0,0,0,0], 0)`);
        await sleep(500);
        const mode4 = { ui: await getUi(), hid: await getHid() };
        sc.mode4 = mode4;
        check('полёт Pocket: stick_mode Mode 4 (mode=3) переставляет roll/yaw паритетно desktop',
          mode4.hid && mode4.hid.fcRcUs &&
          near(mode4.hid.fcRcUs[0], 1500, 30) && near(mode4.hid.fcRcUs[1], 1500, 30) &&
          near(mode4.hid.fcRcUs[2], 1000, 30) && near(mode4.hid.fcRcUs[3], 2000, 30), mode4.hid.fcRcUs);
        sc.events = await eventsSummary(mark);
        flightParityOk = true;
      } else {
        check('полёт Pocket: сцена запущена', false, { error: w.snap && w.snap.errorText });
        check('полёт Pocket: WebHID backend 3, ARM/AUX1 high на старте вооружает FC', false);
        check('полёт Pocket (Gamepad конфликтует): нейтраль идёт с WebHID, не с Gamepad', false);
        check('полёт Pocket: roll (ось 0 вправо) -> FC roll высокий, остальные нейтральны', false);
        check('полёт Pocket: pitch (ось 1 вверх) -> FC pitch высокий', false);
        check('полёт Pocket: throttle (ось 2 вверх) -> FC throttle высокий', false);
        check('полёт Pocket: yaw (ось 3 вправо) -> FC yaw высокий', false);
        check('полёт Pocket: AUX2 (ось 5) доходит до FC, AUX1/AUX3/AUX4 low', false);
        check('полёт Pocket: AUX3/AUX4 (оси 6/7) доходят до FC', false);
        check('полёт Pocket: stick_mode Mode 4 (mode=3) переставляет roll/yaw паритетно desktop', false);
      }
    }

    /* Scenario 16: T-250 старый fuckpv.calibration.v1 без layout_override
     * (switch_count=1, ARM на button0), калибровка+инверсия применяются в
     * полёте, оси 4..7 аддитивно дают AUX1..4. */
    {
      const sc = { name: 'legacy_profile_flight', url: baseUrl + '?level=levels/race_ring/race_ring.mtlvl' };
      scenarios.push(sc);
      const legacy = {
        $schema: 'urn:fuckpv:schema:input_profile:v1',
        format_version: 1,
        profile: {
          name: 'legacy-pocket', backend: 'auto',
          match: { vendor_id: 0, product_id: 0, usage_page: 0, usage: 0, report_id: 0, report_size: 0 },
          report: { report_id: 0, report_size: 0, prefer_descriptor: true },
          poll_hz: 1000, channel_map: 'AETR', channel_count: 16, switch_count: 1,
          failsafe_timeout_ms: 250, failsafe_hold_aux: false, failsafe_throttle: 0,
          channels: [
            { channel: 0, role: 'roll', src_axis: 0, min: 0, center: 1024, max: 2047,
              invert: false, deadband: 0, expo: 0, rate: 1, trim: 0 },
            { channel: 1, role: 'pitch', src_axis: 1, min: 0, center: 1024, max: 2047,
              invert: true, deadband: 0, expo: 0, rate: 1, trim: 0 },
            { channel: 2, role: 'throttle', src_axis: 2, min: 0, center: 1024, max: 2047,
              invert: false, deadband: 0, expo: 0, rate: 1, trim: 0 },
            { channel: 3, role: 'yaw', src_axis: 3, min: 0, center: 1024, max: 2047,
              invert: false, deadband: 0, expo: 0, rate: 1, trim: 0 }
          ],
          switches: [{ name: 'arm', source: 'button', index: 0, positions: 2,
            threshold_milli: [0, 500], aux_channel: 0, flags: 0 }]
        }
      };
      const mark = cdp.mark();
      await navigateWithStorage(sc.url, {
        'fuckpv.calibration.v1': JSON.stringify(legacy)
      });
      const w = await waitApp();
      sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
      if (w.outcome === 'running') {
        await clickElement('#btn-hid');
        await sleep(350);
        /* Центр roll/yaw (1024 -> 1500), pitch вверх (2047 -> invert -> 1000),
         * AUX1..4 (оси 4..7) high: проверяем калибровку, инверсию и auto-AUX.
         * Без предельного roll/pitch на низком газе, чтобы не спровоцировать
         * крэш и штатное снятие ARM (arm_lock после crash/respawn). */
        await cdp.eval(`window.__pocketHid.start([1024,2047,0,1024,2047,2047,2047,2047], 0)`);
        await sleep(1800);
        const h = await getHid();
        const ui = await getUi();
        sc.legacy = { hid: h, ui, calKey: await cdp.eval(`localStorage.getItem('fuckpv.calibration.v1')`) };
        check('старый профиль: загрузка без layout_override, калибровка/invert и auto-AUX в полёте',
          h && h.inputSource === 3 && h.fcRcUs &&
          near(h.fcRcUs[0], 1500, 30) && near(h.fcRcUs[1], 1000, 30) &&
          near(h.fcRcUs[2], 1000, 30) && near(h.fcRcUs[3], 1500, 30) &&
          near(h.fcRcUs[4], 2000, 30) && near(h.fcRcUs[5], 2000, 30) &&
          near(h.fcRcUs[6], 2000, 30) && near(h.fcRcUs[7], 2000, 30) &&
          ui && ui.armed === 1, sc.legacy);
        sc.events = await eventsSummary(mark);
      } else {
        check('старый профиль: загрузка без layout_override, калибровка/invert и auto-AUX в полёте', false,
          { error: w.snap && w.snap.errorText });
      }
    }
  } finally {
    await setPocketMockInjection(false);
  }

  /* Scenario 14: T-250 экран PID/рейтов (desktop-паритет в web), клик по верхней
   * вкладке не меняет настройки, dirty/apply/discard/reset/refresh/confirm. */
  await (async () => {
    const sc = { name: 'pid_control_screen', url: baseUrl };
    scenarios.push(sc);
    await cdp.eval(`try { localStorage.clear(); } catch (e) {}`);
    const mark = cdp.mark();
    await cdp.send('Page.navigate', { url: sc.url });
    const w = await waitApp();
    sc.outcome = w.outcome || (w.timeout ? 'timeout' : 'unknown');
    sc.snap = w.snap || null;
    if (w.outcome !== 'running') {
      check('PID: меню запущено', false, { error: sc.snap && sc.snap.errorText });
      sc.events = await eventsSummary(mark);
      return;
    }
    await sleep(350);
    await clickCanvasAt(640, 360);
    await clickCanvasAt(300, 222); /* MAIN -> SETTINGS */
    await sleep(150);
    for (let i = 0; i < 3; i++) await tapKey('KeyE', 'e', 69); /* -> DRONE/VTX tab 3 */
    const droneUi = await getUi();
    sc.droneUi = droneUi;
    check('PID: вкладка DRONE/VTX и профиль управления доступны до старта полёта',
      droneUi && droneUi.screen === 8 && droneUi.tab === 3 && droneUi.controlHasProfile === 1,
      droneUi);

    /* Строка 6 (PID/рейты) — action ОТКРЫТЬ: клик по правой зоне action открывает экран PID. */
    await clickCanvasAt(560, 146 + 6 * 44 + 22);
    await sleep(200);
    const pidUi = await getUi();
    sc.pidUi = pidUi;
    check('PID: клик по строке PID/рейты (ОТКРЫТЬ) открывает экран PID в web',
      pidUi && pidUi.screen === 8 && pidUi.controlScreen === 1 && pidUi.controlHasProfile === 1,
      pidUi);
    sc.shotPid = await screenshot('pid-screen-canvas', true);
    check('PID: экран PID отрисован (не пустой)', sc.shotPid.stats && sc.shotPid.stats.nonBlackPct > 5,
      sc.shotPid.stats);

    /* Навигация к ROLL P (row4) и правка поля стрелкой вправо. */
    const f0Before = pidUi.controlField0;
    for (let i = 0; i < 4; i++) await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowRight', 'ArrowRight', 39);
    await sleep(150);
    const edited = await getUi();
    sc.edited = edited;
    check('PID: редактирование ROLL P меняет поле и dirty=1',
      edited && edited.controlScreen === 1 && edited.controlDirty === 1 &&
      edited.controlField0 === f0Before + 1, { before: f0Before, edited });

    /* APPLY (row0): подтверждение/применение черновика, dirty=0, значение сохраняется. */
    for (let i = 0; i < 4; i++) await tapKey('ArrowUp', 'ArrowUp', 40);
    await tapKey('Enter', 'Enter', 13);
    await sleep(250);
    const applied = await getUi();
    const ctlKey = await cdp.eval(`localStorage.getItem('fuckpv.drone_control.v1')`);
    sc.applied = { ui: applied, keyHead: ctlKey ? ctlKey.slice(0, 300) : null };
    check('PID: Применить (APPLY) сбрасывает dirty и сохраняет профиль в fuckpv.drone_control.v1',
      applied && applied.controlDirty === 0 && applied.controlField0 === f0Before + 1 &&
      ctlKey && ctlKey.indexOf('"format_version"') >= 0 && ctlKey.indexOf('"profiles"') >= 0,
      sc.applied);
    const savedF0 = applied ? applied.controlField0 : -1;

    /* Изменить и DISCARD (row1): возврат к применённому значению. */
    for (let i = 0; i < 4; i++) await tapKey('ArrowDown', 'ArrowDown', 40);
    await tapKey('ArrowRight', 'ArrowRight', 39);
    await sleep(100);
    for (let i = 0; i < 3; i++) await tapKey('ArrowUp', 'ArrowUp', 40); /* row4 -> row1 */
    await tapKey('Enter', 'Enter', 13);
    await sleep(200);
    const discarded = await getUi();
    sc.discarded = discarded;
    check('PID: Отменить правки (DISCARD) возвращает применённое значение',
      discarded && discarded.controlDirty === 0 && discarded.controlField0 === savedF0,
      { savedF0, discarded });

    /* RESET (row2): сброс к дефолту класса -> dirty=1. */
    await tapKey('ArrowDown', 'ArrowDown', 40); /* row1 -> row2 reset */
    await tapKey('Enter', 'Enter', 13);
    await sleep(200);
    const resetUi = await getUi();
    sc.reset = resetUi;
    check('PID: Сбросить к дефолту класса (RESET) -> dirty=1',
      resetUi && resetUi.controlDirty === 1, resetUi);

    /* REFRESH (row3): обновить из BF/storage -> dirty=0. */
    await tapKey('ArrowDown', 'ArrowDown', 40); /* row2 -> row3 refresh */
    await tapKey('Enter', 'Enter', 13);
    await sleep(200);
    const refreshed = await getUi();
    sc.refreshed = refreshed;
    check('PID: Обновить (REFRESH) снимает dirty и возвращает сохранённое значение',
      refreshed && refreshed.controlDirty === 0 && refreshed.controlField0 === savedF0,
      refreshed);

    /* T-219: dirty + BACK в подэкране возвращает на DRONE/VTX, сохраняя dirty;
     * BACK из настроек открывает подтверждение выхода kind=2, отмена остаётся. */
    await tapKey('ArrowDown', 'ArrowDown', 40); /* row3 -> row4 */
    await tapKey('ArrowRight', 'ArrowRight', 39);
    await sleep(100);
    await tapKey('Escape', 'Escape', 27);
    await sleep(150);
    const pidBackUi = await getUi();
    check('PID: BACK при dirty возвращает SETTINGS DRONE/VTX, сохраняя dirty',
      pidBackUi && pidBackUi.screen === 8 && pidBackUi.tab === 3 &&
      pidBackUi.controlScreen === 0 && pidBackUi.controlDirty === 1, pidBackUi);
    await tapKey('Escape', 'Escape', 27);
    await sleep(150);
    const confirmUi = await getUi();
    await tapKey('Escape', 'Escape', 27);
    await sleep(150);
    const cancelUi = await getUi();
    sc.confirm = { confirmUi, cancelUi };
    check('PID: выход из настроек при dirty открывает подтверждение, отмена не выходит',
      confirmUi && confirmUi.screen === 8 && confirmUi.tab === 3 &&
      cancelUi && cancelUi.screen === 8 && cancelUi.tab === 3 &&
      cancelUi.controlScreen === 0, sc.confirm);

    /* Открыть PID (фокус на row6), DISCARD (row1) и выход из экрана PID. */
    await tapKey('Enter', 'Enter', 13);
    await sleep(150);
    await tapKey('ArrowDown', 'ArrowDown', 40); /* row0 -> row1 */
    await tapKey('Enter', 'Enter', 13); /* row1 discard */
    await sleep(150);
    await tapKey('Escape', 'Escape', 27);
    await sleep(200);
    const backSettings = await getUi();
    sc.backSettings = backSettings;
    check('PID: выход из экрана PID возвращает SETTINGS DRONE/VTX',
      backSettings && backSettings.screen === 8 && backSettings.tab === 3 &&
      backSettings.controlScreen === 0 && backSettings.controlDirty === 0, backSettings);

    /* Клик по верхней вкладке SETTINGS: переключает только вкладку, экран/настройки не меняет. */
    await clickCanvasAt(285, 58);
    await sleep(200);
    const afterTabClick = await getUi();
    sc.afterTabClick = afterTabClick;
    check('UI: клик по верхней вкладке переключает вкладку и не уходит с SETTINGS/не открывает строки',
      afterTabClick && afterTabClick.screen === 8 && afterTabClick.tab !== 3 &&
      afterTabClick.controlScreen === 0 && afterTabClick.modal === 0, afterTabClick);
    sc.shotAfterTab = await screenshot('settings-tab-click-canvas', true);
    check('UI: после клика по вкладке кадр не пустой', sc.shotAfterTab.stats &&
      sc.shotAfterTab.stats.nonBlackPct > 5, sc.shotAfterTab.stats);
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
