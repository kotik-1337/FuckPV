#!/usr/bin/env node
/* web_graphics_e2e.js — T-250: браузерная e2e-проверка настроек графики WASM
 * (паритет desktop): пресеты/масштаб/пост/visibility/OSD/HUD/камера,
 * разрешение canvas, оконный/безрамочный/полноэкранный (Fullscreen API),
 * VSync (rAF/setTimeout), сохранение fuckpv.graphics.v1 и восстановление после
 * reload, визуальные изменения реального рендера (сравнение пикселей canvas).
 *
 * Zero-npm harness (Node 22: fetch/WebSocket, built-in zlib/child_process).
 * Использование:
 *   node tests/e2e/web_graphics_e2e.js --bundle build/wasm-release/web-bundle \
 *        --out build/wasm-release/web-graphics-e2e [--chrome <path>] [--timeout 60000]
 * Коды возврата: 0 — все проверки прошли; 1 — есть провалы; 2 — ошибка запуска.
 */
'use strict';

const http = require('http');
const fs = require('fs');
const path = require('path');
const os = require('os');
const zlib = require('zlib');
const { spawn, spawnSync } = require('child_process');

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
const OUT = path.resolve(args.out || path.join(ROOT, 'build', 'wasm-release', 'web-graphics-e2e'));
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

function contentType(p) {
  if (p.endsWith('.html')) return 'text/html; charset=utf-8';
  if (p.endsWith('.js')) return 'application/javascript; charset=utf-8';
  if (p.endsWith('.wasm')) return 'application/wasm';
  if (p.endsWith('.json')) return 'application/json; charset=utf-8';
  return 'application/octet-stream';
}
function startServer(dir) {
  const server = http.createServer((req, res) => {
    let urlPath;
    try { urlPath = decodeURIComponent(new URL(req.url, 'http://x').pathname); }
    catch (e) { res.writeHead(400); res.end('bad url'); return; }
    if (urlPath === '/') urlPath = '/index.html';
    const fp = path.normalize(path.join(dir, urlPath));
    if (!fp.startsWith(path.normalize(dir))) { res.writeHead(403); res.end('forbidden'); return; }
    fs.stat(fp, (err, st) => {
      if (err || !st.isFile()) { res.writeHead(404); res.end('not found'); return; }
      res.writeHead(200, { 'Content-Type': contentType(fp), 'Content-Length': st.size });
      fs.createReadStream(fp).pipe(res);
    });
  });
  return new Promise(resolve => server.listen(0, '127.0.0.1', () => resolve({ server, port: server.address().port })));
}
const sleep = ms => new Promise(r => setTimeout(r, ms));
async function waitFor(fn, timeoutMs, stepMs = 150) {
  const t0 = Date.now();
  let last;
  while (Date.now() - t0 < timeoutMs) {
    try { last = await fn(); } catch (e) { last = { error: String(e) }; }
    if (last && last.done) return last;
    await sleep(stepMs);
  }
  return { done: false, timeout: true, last };
}

class CDP {
  constructor(ws) {
    this.ws = ws; this.id = 0; this.pending = new Map();
    ws.onmessage = ev => {
      let msg;
      try { msg = JSON.parse(ev.data); } catch (e) { return; }
      if (msg.id && this.pending.has(msg.id)) {
        const { resolve, reject } = this.pending.get(msg.id);
        this.pending.delete(msg.id);
        if (msg.error) reject(new Error(JSON.stringify(msg.error))); else resolve(msg.result);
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
  async eval(expr) {
    const r = await this.send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) {
      const d = r.exceptionDetails;
      throw new Error('eval exception: ' + (d.exception && d.exception.description ? d.exception.description : d.text));
    }
    return r.result.value;
  }
}

/* --------------------------- PNG decode/compare ------------------------- */
function decodePng(buf) {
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
  return { width: w, height: h, bpp, data: out };
}

function pngStats(img) {
  const { width: w, height: h, bpp, data } = img;
  let sum = 0, nonBlack = 0, n = 0;
  const colors = new Set();
  const step = Math.max(1, Math.floor(Math.sqrt((w * h) / 30000)));
  for (let y = 0; y < h; y += step) {
    for (let x = 0; x < w; x += step) {
      const i = (y * w + x) * bpp;
      const r = data[i], g = data[i + 1], b = data[i + 2];
      const lum = 0.299 * r + 0.587 * g + 0.114 * b;
      sum += lum; if (lum > 12) nonBlack++; n++;
      colors.add(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
    }
  }
  return {
    width: w, height: h, meanLuma: +(sum / n).toFixed(2),
    nonBlackPct: +(100 * nonBlack / n).toFixed(2), uniqueColors: colors.size
  };
}

function compareImages(a, b) {
  if (!a || !b) return { error: 'no image' };
  if (a.width !== b.width || a.height !== b.height) {
    return { error: 'size mismatch ' + a.width + 'x' + a.height + ' vs ' + b.width + 'x' + b.height };
  }
  const n = a.width * a.height;
  let sum = 0, big16 = 0, changed = 0;
  for (let i = 0; i < n; i++) {
    const ia = i * a.bpp, ib = i * b.bpp;
    const dr = Math.abs(a.data[ia] - b.data[ib]);
    const dg = Math.abs(a.data[ia + 1] - b.data[ib + 1]);
    const db = Math.abs(a.data[ia + 2] - b.data[ib + 2]);
    const d = (dr + dg + db) / 3.0;
    sum += d;
    if (d > 16.0) big16++;
    if (Math.max(dr, dg, db) > 8) changed++;
  }
  return {
    meanAbsDiff: +(sum / n).toFixed(4),
    outlier16Pct: +(100.0 * big16 / n).toFixed(3),
    changedPct: +(100.0 * changed / n).toFixed(3)
  };
}

/* ------------------------- in-page helpers ---------------------------- */
const PAGE_HELPERS = `
(() => {
  try {
    Object.defineProperty(navigator, 'getGamepads', { configurable: true, value: function () { return []; } });
  } catch (e) {}
  window.__g = {
    gfx() {
      const m = window.Module;
      if (!m || typeof m._mt_web_get_gfx_info !== 'function') return null;
      const p = m._malloc(372);
      if (!p) return null;
      try {
        new Int32Array(m.HEAPU8.buffer, p, 1)[0] = 372;
        const rc = m._mt_web_get_gfx_info(p);
        if (rc !== 0) return { rc };
        const a = new Int32Array(m.HEAPU8.buffer, p, 45);
        const f = new Float32Array(m.HEAPU8.buffer, p + 164, 3);
        const dec = b => new TextDecoder().decode(b).replace(/\\0.*$/, '');
        return {
          rc: 0, preset: a[1], basePreset: a[2], internalScalePct: a[3], quality: a[4],
          postEnabled: a[5], postPasses: a[6], postEffects: a[7], visMode: a[8],
          cameraProfile: a[9], cameraFovDeg: a[10], cameraTiltDeg: a[11],
          osd: a[12], osdReadable: a[13], osdAlphaPct: a[14], hud: a[15], hudScalePct: a[16],
          resolutionIdx: a[17], windowMode: a[18], vsync: a[19],
          runtimeW: a[20], runtimeH: a[21], fullscreenActual: a[22], renderLoop: a[23],
          applyRev: a[24], applyError: a[25],
          fxPct: Array.prototype.slice.call(a, 26, 41),
          visContrast: f[0], visPresharp: f[1], lensVignetteScale: f[2],
          crosshairMode: a[44],
          lastError: dec(m.HEAPU8.subarray(p + 180, p + 372))
        };
      } finally { m._free(p); }
    },
    ui() {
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
        const dec = b => new TextDecoder().decode(b).replace(/\\0.*$/, '');
        return {
          rc: 0, screen: a[1], modal: a[2], focus: a[3], focusCount: a[4], tab: a[5], tabCount: a[6],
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
    },
    display() {
      const app = window.MTWebAppInstance;
      const c = document.getElementById('canvas');
      const w = document.getElementById('canvasWrap');
      let gl = null;
      if (c) {
        try { gl = c.getContext('webgl') || c.getContext('webgl2') || c.getContext('experimental-webgl'); } catch (e) {}
      }
      const r = c ? c.getBoundingClientRect() : null;
      const st = app && app.getDisplayState ? app.getDisplayState() : {};
      const err = document.getElementById('error');
      return Object.assign({}, st, {
        activeElement: document.activeElement ? document.activeElement.id : null,
        canvasAttrW: c ? c.width : 0, canvasAttrH: c ? c.height : 0,
        rectW: r ? Math.round(r.width * 100) / 100 : 0, rectH: r ? Math.round(r.height * 100) / 100 : 0,
        glW: gl ? gl.drawingBufferWidth : 0, glH: gl ? gl.drawingBufferHeight : 0,
        innerW: window.innerWidth, innerH: window.innerHeight,
        fullscreenElement: document.fullscreenElement ? (document.fullscreenElement.id || document.fullscreenElement.tagName) : null,
        wrapClass: w ? w.className : '',
        statusText: (document.getElementById('status') || {}).textContent || '',
        errorText: err ? err.textContent : '',
        running: app ? app.isRunning() : false,
        frameCount: window.Module && window.Module._mt_web_frame_count ? window.Module._mt_web_frame_count() : -1,
        captured: !!(window.MTWebInput && window.MTWebInput.status && window.MTWebInput.status().captured)
      });
    },
    capture() {
      const m = window.Module;
      if (m && typeof m._mt_web_frame === 'function') {
        const rc = m._mt_web_frame(1 / 60);
        if (rc !== 0) return { rc };
      }
      const c = document.getElementById('canvas');
      return { rc: 0, png: c.toDataURL('image/png') };
    },
    status() {
      const app = window.MTWebAppInstance;
      if (app && app.statusUpdate) { try { app.statusUpdate(); } catch (e) {} }
      return (document.getElementById('status') || {}).textContent || '';
    }
  };
})();
`;

/* ------------------------------ run ----------------------------------- */
const checks = [];
const shots = {};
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
  if (!chromePath) { console.error('Chrome/Edge not found (use --chrome <path>)'); process.exit(2); }

  const { server, port } = await startServer(BUNDLE);
  const baseUrl = `http://127.0.0.1:${port}/`;
  const levelUrl = baseUrl + '?level=levels/race_ring/race_ring.mtlvl';
  const cdpPort = 9500 + Math.floor(Math.random() * 200);
  const profile = path.join(os.tmpdir(), 'mt-gfx-chrome-' + process.pid + '-' + Date.now());
  const child = spawn(chromePath, [
    '--headless=new', `--remote-debugging-port=${cdpPort}`, `--user-data-dir=${profile}`,
    '--no-first-run', '--no-default-browser-check', '--enable-unsafe-swiftshader',
    '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--window-size=1440,1000',
    '--disable-background-timer-throttling', '--disable-renderer-backgrounding',
    'about:blank'
  ], { stdio: 'ignore' });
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
      const list = await (await fetch(`http://127.0.0.1:${cdpPort}/json/list`)).json();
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
  await cdp.send('Page.addScriptToEvaluateOnNewDocument', { source: PAGE_HELPERS });
  try { await cdp.send('Page.bringToFront'); } catch (e) {}

  const report = { date: new Date().toISOString(), bundle: BUNDLE, chrome: chromePath, checks, scenarios, shots: {} };

  async function getGfx() { return cdp.eval('window.__g ? window.__g.gfx() : null'); }
  async function getUi() { return cdp.eval('window.__g ? window.__g.ui() : null'); }
  async function getDisplay() { return cdp.eval('window.__g ? window.__g.display() : null'); }
  async function getStatus() { return cdp.eval('window.__g ? window.__g.status() : ""'); }

  const keyDown = (code, key, vk) => ({ type: 'keyDown', code, key, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  const keyUp = (code, key, vk) => ({ type: 'keyUp', code, key, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  async function tapKey(code, key, vk, waitMs) {
    await cdp.send('Input.dispatchKeyEvent', keyDown(code, key, vk));
    await sleep(8);
    await cdp.send('Input.dispatchKeyEvent', keyUp(code, key, vk));
    await sleep(waitMs === undefined ? 28 : waitMs);
  }
  async function fastKey(code, key, vk, n) {
    for (let i = 0; i < n; i++) {
      await cdp.send('Input.dispatchKeyEvent', keyDown(code, key, vk));
      await cdp.send('Input.dispatchKeyEvent', keyUp(code, key, vk));
      await sleep(2);
    }
    await sleep(40);
  }
  const K = {
    up: ['ArrowUp', 'ArrowUp', 38], down: ['ArrowDown', 'ArrowDown', 40],
    left: ['ArrowLeft', 'ArrowLeft', 37], right: ['ArrowRight', 'ArrowRight', 39],
    enter: ['Enter', 'Enter', 13], esc: ['Escape', 'Escape', 27],
    keyE: ['KeyE', 'e', 69], keyQ: ['KeyQ', 'q', 81], keyP: ['KeyP', 'p', 80]
  };
  async function press(k, waitMs) { await tapKey(k[0], k[1], k[2], waitMs); }
  async function pressN(k, n, waitMs) { for (let i = 0; i < n; i++) await press(k, waitMs); }
  async function fastN(k, n) { await fastKey(k[0], k[1], k[2], n); }

  async function clickCanvasCenter() {
    const pt = await cdp.eval(`(() => { const c = document.getElementById('canvas'); const r = c.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2 }; })()`);
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: pt.x, y: pt.y });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await sleep(80);
  }

  async function waitRunning(timeout) {
    return waitFor(async () => {
      const st = await cdp.eval(`(() => {
        const app = window.MTWebAppInstance;
        const m = window.Module;
        const e = document.getElementById('error');
        return {
          running: !!(app && app.isRunning()),
          err: e ? e.textContent : '',
          frames: m && m._mt_web_frame_count ? m._mt_web_frame_count() : -1,
          loaded: m && m._mt_web_level_loaded ? !!m._mt_web_level_loaded() : false
        };
      })()`);
      if (st && st.running && st.frames > 2 && st.loaded && !st.err) return { done: true, st };
      if (st && st.err) return { done: true, error: st.err, st };
      return { done: false, st };
    }, timeout || TIMEOUT_MS);
  }

  async function capture(name, saveShot) {
    const r = await cdp.eval('window.__g.capture()');
    if (!r || r.rc !== 0 || !r.png) return { ok: false, rc: r && r.rc };
    const buf = Buffer.from(r.png.slice(22), 'base64');
    if (saveShot !== false) fs.writeFileSync(path.join(OUT, name + '.png'), buf);
    let img = null, stats = null;
    try { img = decodePng(buf); stats = pngStats(img); } catch (e) { stats = { error: String(e) }; }
    const s = { name, ok: true, img, stats, bytes: buf.length };
    shots[name] = s;
    report.shots[name] = { file: name + '.png', stats };
    return s;
  }
  function cmp(a, b) {
    if (!a || !b || !a.img || !b.img) return { error: 'missing shot' };
    return compareImages(a.img, b.img);
  }
  function checkDiff(name, a, b, minMean, minChanged, minOutlier) {
    const m = cmp(a, b);
    const ok = !m.error && (
      (minMean > 0 && m.meanAbsDiff >= minMean) ||
      (minChanged > 0 && m.changedPct >= minChanged) ||
      (minOutlier > 0 && m.outlier16Pct >= minOutlier));
    check(name, ok, m);
    return m;
  }
  function checkStable(name, a, b, maxMean) {
    const m = cmp(a, b);
    check(name, !m.error && m.meanAbsDiff <= maxMean, m);
    return m;
  }
  function checkNonBlack(name, s, minPct) {
    check(name, !!(s && s.ok && s.stats && !s.stats.error && s.stats.nonBlackPct >= (minPct || 15) && s.stats.uniqueColors > 16),
      s && s.stats);
  }
  /* T-252: геометрия прицела в точности повторяет rr_core (4 штриха + центр
   * пиксель; толщина 1 px до 1440p, длина/зазор масштабируются от высоты). */
  function crosshairGeom(w, h) {
    const t = h >= 1800 ? 2 : 1;
    let arm = Math.round((h * 9.0) / 720.0);
    arm = Math.max(4, Math.min(24, arm));
    let gap = Math.round((h * 4.0) / 720.0);
    gap = Math.max(2, Math.min(10, gap));
    const cx0 = Math.floor((w - t) / 2);
    const cy0 = Math.floor((h - t) / 2);
    const rects = [
      [cx0 - gap - arm, cy0, cx0 - gap, cy0 + t],
      [cx0 + t + gap, cy0, cx0 + t + gap + arm, cy0 + t],
      [cx0, cy0 - gap - arm, cx0 + t, cy0 - gap],
      [cx0, cy0 + t + gap, cx0 + t, cy0 + t + gap + arm],
      [cx0, cy0, cx0 + t, cy0 + t]
    ];
    let count = 0;
    for (const r of rects) count += Math.max(0, r[2] - r[0]) * Math.max(0, r[3] - r[1]);
    /* T-253: ограничивающий квадрат прицела (2*arm + 2*gap + t). */
    const square = { x0: cx0 - gap - arm, y0: cy0 - gap - arm, side: 2 * arm + 2 * gap + t };
    return { t, arm, gap, cx0, cy0, rects, count, square };
  }
  function inRects(geom, x, y) {
    for (const r of geom.rects) if (x >= r[0] && x < r[2] && y >= r[1] && y < r[3]) return true;
    return false;
  }
  function pixelAt(img, x, y) {
    const i = (y * img.width + x) * img.bpp;
    return [img.data[i], img.data[i + 1], img.data[i + 2]];
  }
  function countRgbInRect(img, x0, y0, w, h, rgb, tol) {
    if (!img) return -1;
    let n = 0;
    const x1 = Math.min(img.width, x0 + w), y1 = Math.min(img.height, y0 + h);
    for (let y = Math.max(0, y0); y < y1; y++) {
      for (let x = Math.max(0, x0); x < x1; x++) {
        const p = pixelAt(img, x, y);
        if (Math.abs(p[0] - rgb[0]) <= tol && Math.abs(p[1] - rgb[1]) <= tol &&
            Math.abs(p[2] - rgb[2]) <= tol) n++;
      }
    }
    return n;
  }
  function crosshairUiColorCount(img, geom) {
    if (!img) return -1;
    const expected = [0xd8, 0xf4, 0xec];
    let n = 0;
    for (const r of geom.rects) {
      for (let y = r[1]; y < r[3]; y++) {
        for (let x = r[0]; x < r[2]; x++) {
          if (x < 0 || y < 0 || x >= img.width || y >= img.height) continue;
          const p = pixelAt(img, x, y);
          if (Math.abs(p[0] - expected[0]) <= 3 && Math.abs(p[1] - expected[1]) <= 3 &&
              Math.abs(p[2] - expected[2]) <= 3) n++;
        }
      }
    }
    return n;
  }
  /* T-253: среднее RGB ограничивающего квадрата прицела из базового кадра
   * без прицела. Та же детерминированная формула half-up, что в rr_core:
   * avg = floor((2*sum + n) / (2*n)); цвет инверсии — 255 - avg. */
  function crosshairSquareAvg(img, geom) {
    if (!img || !geom || !geom.square) return null;
    const sq = geom.square;
    const x0 = Math.max(0, sq.x0), y0 = Math.max(0, sq.y0);
    const x1 = Math.min(img.width, sq.x0 + sq.side);
    const y1 = Math.min(img.height, sq.y0 + sq.side);
    let sr = 0, sg = 0, sb = 0, n = 0;
    for (let y = y0; y < y1; y++) {
      for (let x = x0; x < x1; x++) {
        const p = pixelAt(img, x, y);
        sr += p[0]; sg += p[1]; sb += p[2]; n++;
      }
    }
    if (n === 0) return null;
    const avg = [Math.floor((2 * sr + n) / (2 * n)),
                 Math.floor((2 * sg + n) / (2 * n)),
                 Math.floor((2 * sb + n) / (2 * n))];
    return {
      avg, inv: [255 - avg[0], 255 - avg[1], 255 - avg[2]], count: n,
      rect: { x: x0, y: y0, w: x1 - x0, h: y1 - y0 }
    };
  }
  /* T-253: инверсия рисует все элементы прицела одним непрозрачным цветом,
   * равным 255 - среднее квадрата; вне геометрии прицела изменений нет. */
  function analyzeCrosshairInvertSquare(base, shot, geom) {
    if (!base || !shot || !base.img || !shot.img) return { error: 'missing image' };
    const a = base.img, b = shot.img;
    if (a.width !== b.width || a.height !== b.height) return { error: 'size mismatch' };
    const sq = crosshairSquareAvg(a, geom);
    if (!sq) return { error: 'empty square' };
    const exp = sq.inv;
    let geoCount = 0, match = 0, changedInside = 0, outside = 0, changed = 0;
    let iMinX = 1e9, iMinY = 1e9, iMaxX = -1, iMaxY = -1;
    const minC = [255, 255, 255], maxC = [0, 0, 0];
    const samples = [];
    for (const r of geom.rects) {
      for (let y = r[1]; y < r[3]; y++) {
        for (let x = r[0]; x < r[2]; x++) {
          if (x < 0 || y < 0 || x >= b.width || y >= b.height) continue;
          geoCount++;
          const pa = pixelAt(a, x, y), pb = pixelAt(b, x, y);
          for (let c = 0; c < 3; c++) {
            if (pb[c] < minC[c]) minC[c] = pb[c];
            if (pb[c] > maxC[c]) maxC[c] = pb[c];
          }
          if (Math.abs(pb[0] - exp[0]) <= 2 && Math.abs(pb[1] - exp[1]) <= 2 &&
              Math.abs(pb[2] - exp[2]) <= 2) match++;
          if (Math.max(Math.abs(pa[0] - pb[0]), Math.abs(pa[1] - pb[1]),
                       Math.abs(pa[2] - pb[2])) > 8) {
            changedInside++;
            if (x < iMinX) iMinX = x;
            if (y < iMinY) iMinY = y;
            if (x > iMaxX) iMaxX = x;
            if (y > iMaxY) iMaxY = y;
          }
          if (samples.length < 6) samples.push({ x, y, base: pa, now: pb });
        }
      }
    }
    for (let y = 0; y < a.height; y++) {
      for (let x = 0; x < a.width; x++) {
        if (inRects(geom, x, y)) continue;
        const pa = pixelAt(a, x, y), pb = pixelAt(b, x, y);
        if (Math.max(Math.abs(pa[0] - pb[0]), Math.abs(pa[1] - pb[1]),
                     Math.abs(pa[2] - pb[2])) > 8) {
          outside++;
          changed++;
        }
      }
    }
    const spread = Math.max(maxC[0] - minC[0], maxC[1] - minC[1], maxC[2] - minC[2]);
    return {
      changed, outside, changedInside, geoCount, match, spread,
      minColor: minC, maxColor: maxC, expected: exp, baseAvg: sq.avg,
      square: sq.rect, squareCount: sq.count,
      uiColor: crosshairUiColorCount(b, geom),
      expectedCount: geom.count,
      insideBbox: iMaxX >= 0
          ? { x: iMinX, y: iMinY, w: iMaxX - iMinX + 1, h: iMaxY - iMinY + 1 }
          : null,
      samples
    };
  }
  function analyzeCrosshair(base, shot, geom) {
    if (!base || !shot || !base.img || !shot.img) return { error: 'missing image' };
    const a = base.img, b = shot.img;
    if (a.width !== b.width || a.height !== b.height) return { error: 'size mismatch' };
    let changed = 0, inside = 0, outside = 0, complement = 0;
    let iMinX = 1e9, iMinY = 1e9, iMaxX = -1, iMaxY = -1;
    const samples = [];
    for (let y = 0; y < a.height; y++) {
      for (let x = 0; x < a.width; x++) {
        const pa = pixelAt(a, x, y), pb = pixelAt(b, x, y);
        const dr = Math.abs(pa[0] - pb[0]), dg = Math.abs(pa[1] - pb[1]), db = Math.abs(pa[2] - pb[2]);
        if (Math.max(dr, dg, db) > 8) {
          changed++;
          const inGeo = inRects(geom, x, y);
          if (inGeo) {
            inside++;
            if (x < iMinX) iMinX = x; if (y < iMinY) iMinY = y;
            if (x > iMaxX) iMaxX = x; if (y > iMaxY) iMaxY = y;
          } else {
            outside++;
          }
          const invOk = Math.abs(pa[0] + pb[0] - 255) <= 3 &&
                        Math.abs(pa[1] + pb[1] - 255) <= 3 &&
                        Math.abs(pa[2] + pb[2] - 255) <= 3;
          if (invOk) complement++;
          if (samples.length < 6) samples.push({ x, y, base: pa, now: pb, invOk });
        }
      }
    }
    return {
      changed, inside, outside, complement, uiColor: crosshairUiColorCount(b, geom),
      expectedCount: geom.count,
      insideBbox: iMaxX >= 0
          ? { x: iMinX, y: iMinY, w: iMaxX - iMinX + 1, h: iMaxY - iMinY + 1 }
          : null,
      samples
    };
  }

  /* ---------------- UI navigation helpers (settings/menus) --------------- */
  function isPostScreen(u) {
    return !!(u && u.screen === 8 && u.focusCount === 22);
  }
  async function clickCanvasAt(vx, vy) {
    const pt = await cdp.eval(`(() => { const c = document.getElementById('canvas'); const r = c.getBoundingClientRect(); return { x: r.left + (${vx} / c.width) * r.width, y: r.top + (${vy} / c.height) * r.height }; })()`);
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: pt.x, y: pt.y });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await sleep(60);
  }
  async function flushFrame() {
    return cdp.eval(`(function () {
      var rc = window.Module._mt_web_frame(1/60);
      if (window.MTWebAppInstance && window.MTWebAppInstance.syncDisplay) window.MTWebAppInstance.syncDisplay();
      return rc;
    })()`);
  }
  /* Стрелки строки настроек: строка 0 -> y=168, left=(396,168), right=(674,168). */
  async function clickRowArrow(row, dir) {
    const x = dir < 0 ? 396 : 674;
    const y = 168 + row * 44;
    /* при JS-паузе кадр не рисуется: сначала строим hit-зоны текущего экрана */
    await flushFrame();
    await clickCanvasAt(x, y);
    await flushFrame();
    await sleep(60);
  }
  async function moveRow(tab, target) {
    for (let i = 0; i < 30; i++) {
      const u = await getUi();
      if (!u || u.screen !== 8 || u.tab !== tab) return u;
      if (u.focus === target) return u;
      if (u.focus < target) await press(K.down, 18);
      else await press(K.up, 18);
    }
    return await getUi();
  }
  async function gotoPostRow(target) {
    for (let i = 0; i < 30; i++) {
      const u = await getUi();
      if (!isPostScreen(u)) return u;
      if (u.focus === target) return u;
      if (u.focus < target) await press(K.down, 18);
      else await press(K.up, 18);
    }
    return await getUi();
  }
  async function gotoSettingsTab(targetTab) {
    let u = await getUi();
    for (let i = 0; i < 4 && u && u.modal; i++) { await press(K.esc); u = await getUi(); }
    if (u && u.screen === 3) { await press(K.keyP, 60); u = await getUi(); }
    if (u && u.screen === 4) {
      for (let i = 0; i < 6; i++) {
        u = await getUi();
        if (!u || u.screen !== 4 || u.focus === 2) break;
        await press(u.focus < 2 ? K.down : K.up, 18);
      }
      await press(K.enter);
      u = await getUi();
    }
    if (u && u.screen === 8) {
      for (let i = 0; i < 4 && u && u.controlScreen; i++) { await press(K.esc); u = await getUi(); }
      for (let i = 0; i < 4 && isPostScreen(u); i++) { await press(K.esc); u = await getUi(); }
      let guard = 0;
      const TAB_COUNT = u.tabCount || 7;
      while (u && u.screen === 8 && u.tab !== targetTab && guard++ < 12) {
        // Q = TAB_PREV, E = TAB_NEXT (циклически)
        let steps = (u.tab - targetTab + TAB_COUNT) % TAB_COUNT;
        if (steps > 0 && steps <= TAB_COUNT / 2) await press(K.keyQ);
        else await press(K.keyE);
        u = await getUi();
      }
    }
    return u;
  }
  async function gotoGfx() { return gotoSettingsTab(1); }
  async function backToFlight() {
    let u = await getUi();
    for (let i = 0; i < 4 && u && u.modal; i++) { await press(K.esc); u = await getUi(); }
    for (let i = 0; i < 4 && isPostScreen(u); i++) { await press(K.esc); u = await getUi(); }
    if (u && u.screen === 8) { await press(K.esc); u = await getUi(); }
    for (let i = 0; i < 4 && u && u.modal; i++) { await press(K.esc); u = await getUi(); }
    if (u && u.screen === 4) { await press(K.keyP, 70); u = await getUi(); }
    return u;
  }
  async function flightShot(name) {
    const u = await backToFlight();
    if (!u || u.screen !== 3) {
      scenarios.push({ stage: 'flightShot:' + name, error: 'not in flight', ui: u });
      return { ok: false, ui: u };
    }
    return await capture(name);
  }
  async function waitFullscreen(want, timeoutMs) {
    return waitFor(async () => {
      const d = await getDisplay();
      const active = !!(d && d.fullscreenElement);
      return { done: active === want, d };
    }, timeoutMs || 4000, 80);
  }

  /* =================================================================== */
  let fatalError = null;
  try {
    /* --- Scenario 1: defaults, baseline, presets/scale/post/visibility --- */
    const sc1 = { name: 'gfx_controls', url: levelUrl };
    scenarios.push(sc1);
    await cdp.send('Page.navigate', { url: levelUrl });
    let wr = await waitRunning();
    check('gfx: direct ?level= запущен и уровень загружен', wr.done && !wr.error, wr);
    if (!wr.done || wr.error) throw new Error('runtime not started: ' + JSON.stringify(wr));
    await clickCanvasCenter();
    let u0 = await getUi();
    check('gfx: старт в FLIGHT (screen 3), canvas в фокусе', u0 && u0.screen === 3 && u0.flightActive === 1, u0);
    await getStatus();
    let g0 = await getGfx();
    let d0 = await getDisplay();
    sc1.defaults = { gfx: g0, display: d0 };
    check('gfx: дефолты Performance (25%, optics-only, visibility contrast+presharp)',
      g0 && g0.preset === 0 && g0.internalScalePct === 25 && g0.postEnabled === 1 &&
      g0.postPasses === 1 && g0.postEffects === 64 &&
      g0.visMode === 3 && g0.visContrast === 1.5 && g0.visPresharp === 1.0 &&
      g0.lensVignetteScale === 0, g0);
    check('gfx: дефолты камеры/OSD/HUD/дисплея (P1, 110/30, osd/readable, 1280x720 window vsync)',
      g0 && g0.cameraProfile === 0 && g0.cameraFovDeg === 110 && g0.cameraTiltDeg === 30 &&
      g0.osd === 1 && g0.osdReadable === 1 && g0.osdAlphaPct === 80 &&
      g0.hud === 1 && g0.hudScalePct === 100 &&
      g0.resolutionIdx === 0 && g0.windowMode === 0 && g0.vsync === 1 &&
      g0.runtimeW === 1280 && g0.runtimeH === 720 && g0.fullscreenActual === 0 &&
      g0.renderLoop === 0 && g0.applyError === 0 && g0.lastError === '', g0);
    check('gfx: canvas/GL 1280x720, окно, vsync rAF',
      d0 && d0.canvasAttrW === 1280 && d0.canvasAttrH === 720 && d0.glW === 1280 && d0.glH === 720 &&
      d0.windowMode === 0 && d0.borderless === false && d0.fullscreen === false &&
      d0.loopMode === 0 && d0.displayError === '', d0);
    check('gfx: fx_pct дефолт Performance (motion blur/rolling shutter 100, VTX 0)',
      g0 && g0.fxPct && g0.fxPct[12] === 100 && g0.fxPct[13] === 100 &&
      g0.fxPct[14] === 0 && g0.fxPct[4] === 0 && g0.fxPct[0] === 0, g0 && g0.fxPct);

    /* JS-цикл останавливаем (пауза) для детерминированных ручных кадров. */
    await cdp.eval(`window.MTWebAppInstance.pause()`);
    await sleep(80);
    const basePerf = await capture('base_perf');
    const basePerf2 = await capture('base_perf_stable');
    checkNonBlack('gfx: базовый кадр Performance не чёрный', basePerf, 20);
    checkStable('gfx: базовый кадр стабилен между кадрами (контроль шума)', basePerf, basePerf2, 1.0);

    /* SETTINGS -> GFX */
    let u = await gotoGfx();
    check('gfx: SETTINGS вкладка GFX открыта', u && u.screen === 8 && u.tab === 1, u);

    /* Preset High */
    await moveRow(1, 2);
    await pressN(K.right, 4);
    let gHigh = await getGfx();
    sc1.high = gHigh;
    check('gfx: пресет High (50%, полный пост без CRT, visibility 1.5/1.0)',
      gHigh && gHigh.preset === 4 && gHigh.internalScalePct === 50 &&
      gHigh.postEnabled === 1 && gHigh.postPasses === 7 && gHigh.postEffects === 125 &&
      gHigh.visMode === 3 && gHigh.visContrast === 1.5 && gHigh.visPresharp === 1.0 &&
      gHigh.lensVignetteScale === 1.0 && gHigh.applyError === 0 &&
      gHigh.applyRev > g0.applyRev, gHigh);
    const shotHigh50 = await flightShot('high50');
    checkNonBlack('gfx: кадр High 50% не чёрный', shotHigh50, 20);
    checkDiff('gfx: рендер изменился визуально Performance -> High', basePerf, shotHigh50, 1.0, 5.0, 2.0);

    /* Preset Ultra */
    await gotoGfx(); await moveRow(1, 2);
    await press(K.right);
    let gUltra = await getGfx();
    sc1.ultra = gUltra;
    check('gfx: пресет Ultra (100%, все эффекты включая CRT, visibility off)',
      gUltra && gUltra.preset === 5 && gUltra.internalScalePct === 100 &&
      gUltra.postEnabled === 1 && gUltra.postPasses === 7 && gUltra.postEffects === 127 &&
      gUltra.visMode === 0 && gUltra.visContrast === 0 && gUltra.visPresharp === 0 &&
      gUltra.lensVignetteScale === 1.0 && gUltra.applyError === 0, gUltra);
    const shotUltra100 = await flightShot('ultra100');
    checkNonBlack('gfx: кадр Ultra 100% не чёрный', shotUltra100, 20);
    checkDiff('gfx: рендер изменился визуально High 50% -> Ultra 100%', shotHigh50, shotUltra100, 1.0, 5.0, 2.0);

    /* Назад к High, затем internal_scale 50 -> 80 (Custom) */
    await gotoGfx(); await moveRow(1, 2);
    await press(K.left);
    let gBackHigh = await getGfx();
    check('gfx: возврат к пресету High (50%)', gBackHigh && gBackHigh.preset === 4 && gBackHigh.internalScalePct === 50, gBackHigh);
    await moveRow(1, 4);
    await pressN(K.right, 6);
    let gCustom80 = await getGfx();
    sc1.custom80 = gCustom80;
    check('gfx: internal_scale 50 -> 80% (Custom), live apply',
      gCustom80 && gCustom80.internalScalePct === 80 && gCustom80.preset === 7 &&
      gCustom80.applyError === 0 && gCustom80.applyRev > gBackHigh.applyRev, gCustom80);
    const shotCustom80 = await flightShot('custom80');
    checkNonBlack('gfx: кадр Custom 80% не чёрный', shotCustom80, 20);
    checkDiff('gfx: рендер изменился визуально scale 50% -> 80%', shotHigh50, shotCustom80, 0.5, 2.0, 0.5);
    await gotoGfx(); await moveRow(1, 4);
    await pressN(K.left, 6);
    let gScale50 = await getGfx();
    check('gfx: internal_scale возвращён к 50% (снова High)', gScale50 && gScale50.internalScalePct === 50 && gScale50.preset === 4, gScale50);

    /* Постобработка: master off/on + отдельные эффекты */
    await moveRow(1, 5);
    await press(K.enter);
    u = await getUi();
    check('gfx: экран постобработки открыт (22 строки)', isPostScreen(u) && u.focus === 0, u);
    await press(K.left);
    let gPostOff = await getGfx();
    check('gfx: мастер поста ВЫКЛ (post_enabled/passes/effects/fx_pct = 0)',
      gPostOff && gPostOff.postEnabled === 0 && gPostOff.postPasses === 0 && gPostOff.postEffects === 0 &&
      gPostOff.fxPct.every(v => v === 0) && gPostOff.lensVignetteScale === 0, gPostOff);
    await press(K.esc);
    const shotPostOff = await flightShot('post_off');
    checkNonBlack('gfx: кадр с выключенным постом не чёрный', shotPostOff, 20);
    await gotoGfx(); await moveRow(1, 5); await press(K.enter);
    await press(K.right);
    let gPostOn = await getGfx();
    sc1.postOn = gPostOn;
    check('gfx: мастер поста ВКЛ (все 18 эффектов, проходы optics/vtx/grade)',
      gPostOn && gPostOn.postEnabled === 1 && gPostOn.postPasses === 7 && gPostOn.postEffects === 127 &&
      gPostOn.fxPct.every(v => v === 100) && gPostOn.lensVignetteScale === 1.0, gPostOn);
    check('gfx: motion blur / rolling shutter силы присутствуют в web (100%)',
      gPostOn && gPostOn.fxPct[12] === 100 && gPostOn.fxPct[13] === 100, gPostOn && gPostOn.fxPct);
    const shotPostOn = await flightShot('post_on');
    checkNonBlack('gfx: кадр с полным постом не чёрный', shotPostOn, 20);
    checkDiff('gfx: рендер изменился визуально пост OFF -> ON', shotPostOff, shotPostOn, 1.0, 5.0, 2.0);

    await gotoGfx(); await moveRow(1, 5); await press(K.enter);
    /* lens vignette row3 -> 0 -> 100 */
    await gotoPostRow(3);
    await pressN(K.left, 4);
    let gLens0 = await getGfx();
    check('gfx: пост-эффект lens vignette выключен (fx_pct[14]=0, scale=0)',
      gLens0 && gLens0.fxPct[14] === 0 && gLens0.lensVignetteScale === 0, gLens0);
    await press(K.right); /* из 0 -> 100% (UI_GFX_FX_PCT_DEFAULT) */
    let gLens100 = await getGfx();
    check('gfx: lens vignette снова включён (fx_pct[14]=100, scale=1)',
      gLens100 && gLens100.fxPct[14] === 100 && gLens100.lensVignetteScale === 1.0, gLens100);
    /* motion blur row5: 100 -> 0 -> 100 -> 25 -> 100 */
    await gotoPostRow(5);
    await pressN(K.left, 4);
    let gMb0 = await getGfx();
    check('gfx: пост-эффект motion blur выключен (fx_pct[12]=0)', gMb0 && gMb0.fxPct[12] === 0, gMb0 && gMb0.fxPct);
    await press(K.right);
    let gMb100 = await getGfx();
    check('gfx: motion blur снова включён (fx_pct[12]=100)', gMb100 && gMb100.fxPct[12] === 100, gMb100 && gMb100.fxPct);
    await pressN(K.left, 3);
    let gMb25 = await getGfx();
    check('gfx: motion blur 25% (fx_pct[12]=25)', gMb25 && gMb25.fxPct[12] === 25, gMb25 && gMb25.fxPct);
    await pressN(K.right, 3);
    let gMb100b = await getGfx();
    check('gfx: motion blur возвращён к 100%', gMb100b && gMb100b.fxPct[12] === 100, gMb100b && gMb100b.fxPct);
    /* rolling shutter row6: 100 -> 0 -> 100 -> 25 -> 100 */
    await gotoPostRow(6);
    await pressN(K.left, 4);
    let gRs0 = await getGfx();
    check('gfx: пост-эффект rolling shutter выключен (fx_pct[13]=0)', gRs0 && gRs0.fxPct[13] === 0, gRs0 && gRs0.fxPct);
    await press(K.right);
    let gRs100 = await getGfx();
    check('gfx: rolling shutter снова включён (fx_pct[13]=100)', gRs100 && gRs100.fxPct[13] === 100, gRs100 && gRs100.fxPct);
    await pressN(K.left, 3);
    let gRs25 = await getGfx();
    check('gfx: rolling shutter 25% (fx_pct[13]=25)', gRs25 && gRs25.fxPct[13] === 25, gRs25 && gRs25.fxPct);
    await pressN(K.right, 3);
    let gRs100b = await getGfx();
    check('gfx: rolling shutter возвращён к 100%', gRs100b && gRs100b.fxPct[13] === 100, gRs100b && gRs100b.fxPct);
    /* profile distortion row2 toggle */
    await gotoPostRow(2);
    await press(K.enter);
    let gProfOff = await getGfx();
    check('gfx: эффект profile distortion выключается (бит PROFILE снят)',
      gProfOff && (gProfOff.postEffects & 64) === 0, gProfOff);
    await press(K.enter);
    let gProfOn = await getGfx();
    check('gfx: эффект profile distortion включается (бит PROFILE)',
      gProfOn && (gProfOn.postEffects & 64) !== 0, gProfOn);
    /* CA row4 -> 0 -> 100 (legacy bit CA) */
    await gotoPostRow(4);
    await pressN(K.left, 4);
    let gCa0 = await getGfx();
    check('gfx: эффект CA выключен (fx_pct[3]=0, бит CA снят)',
      gCa0 && gCa0.fxPct[3] === 0 && (gCa0.postEffects & 32) === 0, gCa0);
    await press(K.right);
    let gCa100 = await getGfx();
    check('gfx: эффект CA включён (fx_pct[3]=100, бит CA)',
      gCa100 && gCa100.fxPct[3] === 100 && (gCa100.postEffects & 32) !== 0, gCa100);
    /* CRT row20, dither row21 toggle */
    await gotoPostRow(20);
    await press(K.enter);
    let gCrtOff = await getGfx();
    check('gfx: эффект CRT выключен (бит CRT снят)', gCrtOff && (gCrtOff.postEffects & 2) === 0, gCrtOff);
    await press(K.enter);
    let gCrtOn = await getGfx();
    check('gfx: эффект CRT включён (бит CRT)', gCrtOn && (gCrtOn.postEffects & 2) !== 0, gCrtOn);
    await gotoPostRow(21);
    await press(K.enter);
    let gDithOff = await getGfx();
    check('gfx: эффект dither выключен (бит DITHER снят)', gDithOff && (gDithOff.postEffects & 8) === 0, gDithOff);
    await press(K.enter);
    let gDithOn = await getGfx();
    check('gfx: эффект dither включён (бит DITHER)', gDithOn && (gDithOn.postEffects & 8) !== 0, gDithOn);
    let gPostRestored = await getGfx();
    check('gfx: силы post в норме (lens/mb/rs = 100%)',
      gPostRestored && gPostRestored.fxPct[14] === 100 && gPostRestored.fxPct[12] === 100 &&
      gPostRestored.fxPct[13] === 100 && gPostRestored.lensVignetteScale === 1.0, gPostRestored);
    await press(K.esc);
    u = await getUi();
    check('gfx: закрытие экрана поста возвращает вкладку GFX',
      u && u.screen === 8 && u.tab === 1 && !isPostScreen(u), u);

    /* Visibility */
    await moveRow(1, 6);
    await press(K.right); /* 3 -> 0 off */
    let gVisOff = await getGfx();
    check('gfx: visibility OFF обнуляет силы (0/0)',
      gVisOff && gVisOff.visMode === 0 && gVisOff.visContrast === 0 && gVisOff.visPresharp === 0, gVisOff);
    const shotVisOff = await flightShot('vis_off');
    checkNonBlack('gfx: кадр visibility off не чёрный', shotVisOff, 20);
    await gotoGfx(); await moveRow(1, 6);
    await press(K.left); /* 0 -> 3 contrast_presharp */
    let gVisOn = await getGfx();
    check('gfx: visibility contrast+presharp (1.5/1.0)',
      gVisOn && gVisOn.visMode === 3 && gVisOn.visContrast === 1.5 && gVisOn.visPresharp === 1.0, gVisOn);
    const shotVisOn = await flightShot('vis_on');
    checkNonBlack('gfx: кадр visibility on не чёрный', shotVisOn, 20);
    checkDiff('gfx: рендер изменился визуально visibility OFF -> contrast+presharp', shotVisOff, shotVisOn, 0.02, 0.2, 0);
    await gotoGfx(); await moveRow(1, 6);
    await press(K.right); /* 3 -> 0 */
    await press(K.right); /* 0 -> 1 contrast */
    let gVisC = await getGfx();
    check('gfx: visibility contrast — только contrast (presharp 0)',
      gVisC && gVisC.visMode === 1 && gVisC.visContrast === 1.5 && gVisC.visPresharp === 0, gVisC);
    await press(K.right); /* 1 -> 2 presharp */
    let gVisP = await getGfx();
    check('gfx: visibility presharp — только presharp (contrast 0)',
      gVisP && gVisP.visMode === 2 && gVisP.visContrast === 0 && gVisP.visPresharp === 1.0, gVisP);
    await press(K.right); /* 2 -> 3 */
    await moveRow(1, 7);
    await press(K.left);
    let gVisC2 = await getGfx();
    check('gfx: сила vis_contrast меняется стрелкой (1.5 -> 1.4)',
      gVisC2 && Math.abs(gVisC2.visContrast - 1.4) < 0.001, gVisC2);
    await press(K.right);
    await moveRow(1, 8);
    await press(K.right);
    let gVisP2 = await getGfx();
    check('gfx: сила vis_presharp меняется стрелкой (1.0 -> 1.1)',
      gVisP2 && Math.abs(gVisP2.visPresharp - 1.1) < 0.001, gVisP2);
    await press(K.left);

    /* OSD/HUD */
    await moveRow(1, 10);
    await press(K.right); /* osd 1 -> 0 */
    let gOsdOff = await getGfx();
    check('gfx: OSD выключен (osd=0)', gOsdOff && gOsdOff.osd === 0, gOsdOff);
    const shotOsdOff = await flightShot('osd_off');
    checkNonBlack('gfx: кадр OSD off не чёрный', shotOsdOff, 20);
    await gotoGfx(); await moveRow(1, 10);
    await press(K.right); /* osd 0 -> 1 */
    let gOsdOn = await getGfx();
    check('gfx: OSD включён (osd=1)', gOsdOn && gOsdOn.osd === 1, gOsdOn);
    const shotOsdOn = await flightShot('osd_on');
    checkNonBlack('gfx: кадр OSD on не чёрный', shotOsdOn, 20);
    checkDiff('gfx: рендер изменился визуально OSD OFF -> ON', shotOsdOff, shotOsdOn, 0.01, 0.03, 0);
    await gotoGfx(); await moveRow(1, 11);
    await press(K.right); /* osd_readable 1 -> 0 */
    let gOsdReal = await getGfx();
    check('gfx: OSD реалистичный (osd_readable=0)', gOsdReal && gOsdReal.osdReadable === 0, gOsdReal);
    await press(K.right); /* back -> 1 */
    let gOsdRead = await getGfx();
    check('gfx: OSD читаемый (osd_readable=1)', gOsdRead && gOsdRead.osdReadable === 1, gOsdRead);
    /* HUD scale 100 -> 125 */
    await moveRow(1, 12);
    const shotHud100 = await flightShot('hud100');
    checkNonBlack('gfx: кадр HUD 100% не чёрный', shotHud100, 20);
    await gotoGfx(); await moveRow(1, 12);
    await press(K.right);
    let gHud125 = await getGfx();
    check('gfx: HUD scale 100 -> 125%', gHud125 && gHud125.hudScalePct === 125, gHud125);
    const shotHud125 = await flightShot('hud125');
    checkNonBlack('gfx: кадр HUD 125% не чёрный', shotHud125, 20);
    checkDiff('gfx: рендер изменился визуально HUD 100% -> 125%', shotHud100, shotHud125, 0.01, 0.03, 0);
    /* HUD on/off (вкладка «Интерфейс», tab 0 row 6) */
    await gotoSettingsTab(0);
    await moveRow(0, 6);
    await press(K.right);
    let gHudOff = await getGfx();
    check('gfx: HUD в полёте выключен (hud=0, вкладка Интерфейс)', gHudOff && gHudOff.hud === 0, gHudOff);
    const shotHudOff = await flightShot('hud_off');
    checkNonBlack('gfx: кадр HUD off не чёрный', shotHudOff, 20);
    checkDiff('gfx: рендер изменился визуально HUD ON -> OFF', shotHud125, shotHudOff, 0.01, 0.03, 0);
    await gotoSettingsTab(0); await moveRow(0, 6);
    await press(K.right);
    let gHudOn = await getGfx();
    check('gfx: HUD в полёте включён (hud=1)', gHudOn && gHudOn.hud === 1, gHudOn);
    /* OSD alpha 80 -> 60 */
    await gotoGfx(); await moveRow(1, 13);
    await pressN(K.left, 4);
    let gAlpha60 = await getGfx();
    check('gfx: OSD alpha 80 -> 60%', gAlpha60 && gAlpha60.osdAlphaPct === 60, gAlpha60);
    const shotAlpha60 = await flightShot('osd_alpha60');
    checkNonBlack('gfx: кадр OSD alpha 60 не чёрный', shotAlpha60, 20);
    checkDiff('gfx: рендер изменился визуально OSD alpha 80% -> 60%', shotOsdOn, shotAlpha60, 0.005, 0.01, 0);
    await gotoGfx(); await moveRow(1, 13);
    await pressN(K.right, 4);
    let gAlpha80 = await getGfx();
    check('gfx: OSD alpha возвращён к 80%', gAlpha80 && gAlpha80.osdAlphaPct === 80, gAlpha80);

    /* --- Камера: профиль/FOV/tilt (вкладка DRONE/VTX tab 3) --- */
    await gotoSettingsTab(3);
    u = await getUi();
    check('gfx: вкладка DRONE/VTX (tab 3) открыта', u && u.screen === 8 && u.tab === 3, u);
    await moveRow(3, 1);
    const shotCamP1 = await flightShot('cam_p1');
    checkNonBlack('gfx: кадр camera P1 не чёрный', shotCamP1, 20);
    await gotoSettingsTab(3); await moveRow(3, 1);
    await pressN(K.right, 2);
    let gCamP3 = await getGfx();
    check('gfx: профиль камеры P1 -> P3 (camera_profile=2)', gCamP3 && gCamP3.cameraProfile === 2, gCamP3);
    const shotCamP3 = await flightShot('cam_p3');
    checkNonBlack('gfx: кадр camera P3 не чёрный', shotCamP3, 20);
    checkDiff('gfx: рендер изменился визуально camera P1 -> P3', shotCamP1, shotCamP3, 0.02, 0.2, 0);
    /* FOV 110 -> 100 */
    await gotoSettingsTab(3); await moveRow(3, 9);
    const shotFov110 = await flightShot('fov110');
    await gotoSettingsTab(3); await moveRow(3, 9);
    await pressN(K.left, 10);
    let gFov100 = await getGfx();
    check('gfx: FOV камеры 110 -> 100°', gFov100 && gFov100.cameraFovDeg === 100, gFov100);
    const shotFov100 = await flightShot('fov100');
    checkNonBlack('gfx: кадр FOV 100 не чёрный', shotFov100, 20);
    checkDiff('gfx: рендер изменился визуально FOV 110 -> 100', shotFov110, shotFov100, 0.5, 2.0, 0.5);
    /* Tilt 30 -> 20 */
    await gotoSettingsTab(3); await moveRow(3, 10);
    const shotTilt30 = await flightShot('tilt30');
    await gotoSettingsTab(3); await moveRow(3, 10);
    await pressN(K.left, 10);
    let gTilt20 = await getGfx();
    check('gfx: tilt камеры 30 -> 20°', gTilt20 && gTilt20.cameraTiltDeg === 20, gTilt20);
    const shotTilt20 = await flightShot('tilt20');
    checkNonBlack('gfx: кадр tilt 20 не чёрный', shotTilt20, 20);
    checkDiff('gfx: рендер изменился визуально tilt 30 -> 20', shotTilt30, shotTilt20, 0.5, 2.0, 0.5);
    /* Клампы FOV/tilt через UI */
    await gotoSettingsTab(3); await moveRow(3, 9);
    await fastN(K.left, 60);
    let gFovMin = await getGfx();
    check('gfx: FOV клампится к минимуму 60°', gFovMin && gFovMin.cameraFovDeg === 60, gFovMin);
    await fastN(K.right, 50);
    let gFov110 = await getGfx();
    check('gfx: FOV возвращён к 110°', gFov110 && gFov110.cameraFovDeg === 110, gFov110);
    await moveRow(3, 10);
    await fastN(K.right, 60);
    let gTiltMax = await getGfx();
    check('gfx: tilt клампится к максимуму 60°', gTiltMax && gTiltMax.cameraTiltDeg === 60, gTiltMax);
    await fastN(K.left, 30);
    let gTilt30 = await getGfx();
    check('gfx: tilt возвращён к 30°', gTilt30 && gTilt30.cameraTiltDeg === 30, gTilt30);

    /* --- Разрешение canvas / rr_resize --- */
    await gotoGfx(); await moveRow(1, 1);
    let gRes0 = await getGfx();
    check('gfx: исходное разрешение 1280x720 (idx 0)', gRes0 && gRes0.resolutionIdx === 0 && gRes0.runtimeW === 1280 && gRes0.runtimeH === 720, gRes0);
    await press(K.right); /* -> 1600x900 */
    let gRes1 = await getGfx();
    let dRes1 = await getDisplay();
    sc1.res1600 = { gfx: gRes1, display: dRes1 };
    check('gfx: разрешение 1600x900 применено к runtime/canvas/GL',
      gRes1 && gRes1.resolutionIdx === 1 && gRes1.runtimeW === 1600 && gRes1.runtimeH === 900 &&
      dRes1 && dRes1.canvasAttrW === 1600 && dRes1.canvasAttrH === 900 &&
      dRes1.glW === 1600 && dRes1.glH === 900 && dRes1.displayError === '', sc1.res1600);
    check('gfx: CSS canvas сохраняет пропорции 16:9 (rect > 0)',
      dRes1 && dRes1.rectW > 100 && dRes1.rectH > 50 &&
      Math.abs(dRes1.rectW / dRes1.rectH - 1600 / 900) < 0.08, dRes1 && { rectW: dRes1.rectW, rectH: dRes1.rectH });
    const shotRes1600 = await flightShot('res1600');
    checkNonBlack('gfx: кадр 1600x900 не чёрный', shotRes1600, 20);
    let uFlight = await getUi();
    check('gfx: полёт не прерван после смены разрешения', uFlight && uFlight.screen === 3 && uFlight.flightActive === 1, uFlight);
    await gotoGfx(); await moveRow(1, 1);
    await press(K.right); /* -> 1920x1080 */
    let gRes2 = await getGfx();
    let dRes2 = await getDisplay();
    check('gfx: разрешение 1920x1080 применено к runtime/canvas/GL',
      gRes2 && gRes2.resolutionIdx === 2 && gRes2.runtimeW === 1920 && gRes2.runtimeH === 1080 &&
      dRes2 && dRes2.canvasAttrW === 1920 && dRes2.canvasAttrH === 1080 &&
      dRes2.glW === 1920 && dRes2.glH === 1080, { gfx: gRes2, display: dRes2 });
    const shotRes1920 = await flightShot('res1920');
    checkNonBlack('gfx: кадр 1920x1080 не чёрный', shotRes1920, 20);
    await gotoGfx(); await moveRow(1, 1);
    await pressN(K.left, 2); /* -> 1280x720 */
    let gResBack = await getGfx();
    let dResBack = await getDisplay();
    check('gfx: разрешение возвращено к 1280x720',
      gResBack && gResBack.resolutionIdx === 0 && gResBack.runtimeW === 1280 && gResBack.runtimeH === 720 &&
      dResBack && dResBack.canvasAttrW === 1280 && dResBack.canvasAttrH === 720 &&
      dResBack.glW === 1280 && dResBack.glH === 720, { gfx: gResBack, display: dResBack });

    /* --- Режимы окна: window -> borderless -> fullscreen --- */
    await gotoGfx();
    await moveRow(1, 0);
    let gWin0 = await getGfx();
    let dWin0 = await getDisplay();
    check('gfx: оконный режим (window_mode=0, без borderless/fullscreen)',
      gWin0 && gWin0.windowMode === 0 && dWin0 && dWin0.windowMode === 0 &&
      dWin0.borderless === false && dWin0.fullscreen === false && !dWin0.fullscreenElement, { gfx: gWin0, display: dWin0 });
    /* Fullscreen API требует user activation: в headless CDP keyDown не даёт
     * жест, поэтому переключаем режим реальными кликами по стрелкам UI
     * (клик по canvas — доверенный ввод; событие обрабатывается в кадре). */
    await clickRowArrow(0, +1); /* 0 -> 1 borderless */
    let gBorder = await getGfx();
    let dBorder = await getDisplay();
    check('gfx: безрамочный режим (window_mode=1, canvasWrap.borderless)',
      gBorder && gBorder.windowMode === 1 && dBorder && dBorder.windowMode === 1 &&
      dBorder.borderless === true && String(dBorder.wrapClass).indexOf('borderless') >= 0 &&
      dBorder.fullscreen === false, { gfx: gBorder, display: dBorder });
    check('gfx: borderless canvas вписан в viewport с сохранением 16:9',
      dBorder && dBorder.rectW > 100 && dBorder.rectH > 50 &&
      dBorder.rectW <= dBorder.innerW + 2 && dBorder.rectH <= dBorder.innerH + 2 &&
      Math.abs(dBorder.rectW / dBorder.rectH - 1280 / 720) < 0.08,
      dBorder && { rectW: dBorder.rectW, rectH: dBorder.rectH, innerW: dBorder.innerW, innerH: dBorder.innerH });
    const shotBorder = await flightShot('borderless');
    checkNonBlack('gfx: кадр borderless не чёрный', shotBorder, 20);
    await gotoGfx(); await moveRow(1, 0);
    await clickRowArrow(0, +1); /* 1 -> 2 fullscreen (реальный клик-жест) */
    let fsWait = await waitFullscreen(true, 5000);
    let dFs = await getDisplay();
    let gFs = await getGfx();
    sc1.fullscreen = { gfx: gFs, display: dFs };
    check('gfx: полноэкранный режим — Fullscreen API активен (canvasWrap)',
      fsWait.done && dFs && dFs.fullscreen === true && dFs.fullscreenElement === 'canvasWrap' &&
      gFs && gFs.windowMode === 2 && gFs.fullscreenActual === 1, sc1.fullscreen);
    check('gfx: fullscreen canvas вписан в экран с сохранением пропорций',
      dFs && dFs.rectW > 100 && dFs.rectH > 50 &&
      dFs.rectW <= dFs.innerW + 2 && dFs.rectH <= dFs.innerH + 2 &&
      Math.abs(dFs.rectW / dFs.rectH - 1280 / 720) < 0.08,
      dFs && { rectW: dFs.rectW, rectH: dFs.rectH, innerW: dFs.innerW, innerH: dFs.innerH });
    const shotFs = await capture('fullscreen_settings');
    checkNonBlack('gfx: кадр в fullscreen (UI) не чёрный', shotFs, 5);
    await clickCanvasCenter();
    await flushFrame();
    let dFsClick = await getDisplay();
    check('gfx: указатель/фокус работают в fullscreen (canvas активен)',
      dFsClick && dFsClick.activeElement === 'canvas' && dFsClick.running === true, dFsClick);
    /* Переключение режима из fullscreen в borderless через UI: выход из fullscreen */
    await clickRowArrow(0, -1); /* 2 -> 1 borderless */
    let fsExit1 = await waitFullscreen(false, 4000);
    let dAfterFs1 = await getDisplay();
    let gAfterFs1 = await getGfx();
    check('gfx: смена fullscreen -> borderless выходит из Fullscreen API',
      fsExit1.done && gAfterFs1 && gAfterFs1.windowMode === 1 &&
      gAfterFs1.fullscreenActual === 0 && dAfterFs1 && dAfterFs1.fullscreen === false &&
      dAfterFs1.borderless === true, { gfx: gAfterFs1, display: dAfterFs1 });
    await clickRowArrow(0, -1); /* 1 -> 0 window */
    let gBackWin = await getGfx();
    let dBackWin = await getDisplay();
    check('gfx: возврат в оконный режим (window_mode=0)',
      gBackWin && gBackWin.windowMode === 0 && dBackWin && dBackWin.borderless === false &&
      dBackWin.fullscreen === false, { gfx: gBackWin, display: dBackWin });
    /* Вход в fullscreen и выход через exitFullscreen (как Esc) -> window_mode=0 + сохранение */
    await clickRowArrow(0, +1); /* 0 -> 1 */
    await clickRowArrow(0, +1); /* 1 -> 2 */
    let dBeforeFs2 = await getDisplay();
    let fsWait2 = await waitFullscreen(true, 5000);
    check('gfx: повторный вход в fullscreen', fsWait2.done, { wait: fsWait2, before: dBeforeFs2 });
    let exitRes = await cdp.eval(`(async () => { try { if (!document.fullscreenElement) return 'no-fullscreen'; await document.exitFullscreen(); return 'ok'; } catch (e) { return 'err:' + (e && e.message ? e.message : e); } })()`);
    let fsExit2 = await waitFullscreen(false, 4000);
    sc1.exitFullscreenCall = exitRes;
    await sleep(150);
    let gAfterEsc = await getGfx();
    let dAfterEsc = await getDisplay();
    let gfxKeyRaw = await cdp.eval(`localStorage.getItem('fuckpv.graphics.v1')`);
    let gfxKeyParsed = null;
    try { gfxKeyParsed = JSON.parse(gfxKeyRaw || 'null'); } catch (e) {}
    sc1.afterExitFullscreen = { gfx: gAfterEsc, display: dAfterEsc, storageWindowMode: gfxKeyParsed && gfxKeyParsed.settings && gfxKeyParsed.settings.window_mode };
    check('gfx: выход из fullscreen (Esc/exitFullscreen) возвращает window_mode=0 в UI и storage',
      fsExit2.done && gAfterEsc && gAfterEsc.windowMode === 0 && gAfterEsc.fullscreenActual === 0 &&
      dAfterEsc && dAfterEsc.fullscreen === false &&
      gfxKeyParsed && gfxKeyParsed.settings && gfxKeyParsed.settings.window_mode === 'window',
      sc1.afterExitFullscreen);
    /* Отказ Fullscreen API (rejected promise): ошибка без падения, откат в window */
    await cdp.eval(`(function () { const w = document.getElementById('canvasWrap'); w.__origRF = w.requestFullscreen; w.requestFullscreen = function () { return Promise.reject(new Error('e2e-denied')); }; return true; })()`);
    await clickRowArrow(0, +1); /* 0 -> 1 */
    await clickRowArrow(0, +1); /* 1 -> 2 -> reject */
    await sleep(350);
    let gReject = await getGfx();
    let dReject = await getDisplay();
    sc1.fullscreenReject = { gfx: gReject, display: dReject };
    check('gfx: отказ Fullscreen API — ошибка без падения, откат в window_mode=0',
      gReject && gReject.windowMode === 0 && gReject.fullscreenActual === 0 &&
      dReject && dReject.fullscreen === false && dReject.running === true &&
      /e2e-denied/.test(dReject.displayError || '') && /ошибка fullscreen/i.test(dReject.statusText || ''),
      sc1.fullscreenReject);
    await cdp.eval(`(function () { const w = document.getElementById('canvasWrap'); if (w.__origRF === undefined) delete w.requestFullscreen; else { w.requestFullscreen = w.__origRF; delete w.__origRF; } return true; })()`);
    await sleep(80);

    /* --- VSync: переключение и цикл кадров --- */
    await gotoGfx();
    await moveRow(1, 9);
    let uVs = await getUi();
    check('gfx: фокус на строке VSync (tab 1 row 9)', uVs && uVs.screen === 8 && uVs.tab === 1 && uVs.focus === 9, uVs);
    await cdp.eval(`window.MTWebAppInstance.resume()`);
    await sleep(250);
    let gVsync1 = await getGfx();
    let dVsync1 = await getDisplay();
    check('gfx: VSync включён (rAF, loopMode=0, renderLoop=0)',
      gVsync1 && gVsync1.vsync === 1 && gVsync1.renderLoop === 0 &&
      dVsync1 && dVsync1.loopMode === 0, { gfx: gVsync1, display: dVsync1 });
    const vf0 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await sleep(250);
    const vf1 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await press(K.right); /* vsync 1 -> 0 */
    await sleep(250);
    let gVsync0 = await getGfx();
    let dVsync0 = await getDisplay();
    let statusV0 = await getStatus();
    sc1.vsyncOff = { display: dVsync0, gfx: gVsync0, frames: vf1 - vf0, status: statusV0 };
    check('gfx: VSync выключен — цикл setTimeout (gfx.vsync=0, loopMode=1, renderLoop=1), статус «vsync выкл»',
      gVsync0 && gVsync0.vsync === 0 && gVsync0.renderLoop === 1 &&
      dVsync0 && dVsync0.vsync === 0 && dVsync0.loopMode === 1 &&
      vf1 > vf0 && /vsync выкл/i.test(statusV0), sc1.vsyncOff);
    const vf2 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await sleep(500);
    const vf3 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    check('gfx: vsync=0 — кадры продолжают идти (setTimeout-цикл)', vf3 > vf2, { f0: vf2, f1: vf3 });
    await press(K.right); /* vsync 0 -> 1 */
    await sleep(250);
    let gLoop0 = await getGfx();
    let dLoop0 = await getDisplay();
    let statusLoop0 = await getStatus();
    const vf4 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    await sleep(400);
    const vf5 = await cdp.eval(`window.Module._mt_web_frame_count()`);
    sc1.vsyncOn = { display: dLoop0, gfx: gLoop0, frames: vf5 - vf4, status: statusLoop0 };
    check('gfx: vsync=1 — цикл rAF (loopMode=0, renderLoop=0), кадры идут',
      dLoop0 && dLoop0.vsync === 1 && dLoop0.loopMode === 0 &&
      gLoop0 && gLoop0.vsync === 1 && gLoop0.renderLoop === 0 &&
      vf5 > vf4 && /vsync rAF/i.test(statusLoop0), sc1.vsyncOn);
    await cdp.eval(`window.MTWebAppInstance.pause()`);
    await sleep(80);

    /* --- T-252: прицел-крестик (ВЫКЛ / ЦВЕТ UI / ИНВЕРСИЯ) --- */
    await gotoSettingsTab(0);
    let uCross = await getUi();
    check('crosshair: вкладка ИНТЕРФЕЙС открыта (8 строк)',
      uCross && uCross.screen === 8 && uCross.tab === 0 && uCross.focusCount === 8, uCross);
    await moveRow(0, 7);
    uCross = await getUi();
    check('crosshair: фокус на строке «Прицел» (tab 0 row 7)',
      uCross && uCross.focus === 7, uCross);
    const shotCrossSetting = await capture('crosshair_setting_off');
    const amberCrossRow = countRgbInRect(shotCrossSetting && shotCrossSetting.img,
                                         92, 410, 600, 44, [0xff, 0xc2, 0x4d], 8);
    check('crosshair: строка «Прицел» видна в списке (фокус-подсветка 7-й строки)',
      amberCrossRow > 2000, { amberPixels: amberCrossRow });
    let dCross = await getDisplay();
    let gCross0 = await getGfx();
    check('crosshair: по умолчанию ВЫКЛ (crosshair_mode=0)',
      gCross0 && gCross0.crosshairMode === 0 && gCross0.applyError === 0, gCross0);
    const crossW = (dCross && dCross.canvasAttrW) || 1280;
    const crossH = (dCross && dCross.canvasAttrH) || 720;
    const cg = crosshairGeom(crossW, crossH);
    const shotCrossOff = await flightShot('crosshair_off');
    checkNonBlack('crosshair: кадр с выключенным прицелом не чёрный', shotCrossOff, 20);

    /* Режим 1: цвет UI. */
    await gotoSettingsTab(0);
    await moveRow(0, 7);
    await press(K.right);
    let gCrossUi = await getGfx();
    check('crosshair: включён режим «ЦВЕТ UI» (crosshair_mode=1)',
      gCrossUi && gCrossUi.crosshairMode === 1 && gCrossUi.applyError === 0, gCrossUi);
    const shotCrossUi = await flightShot('crosshair_ui');
    checkNonBlack('crosshair: кадр с прицелом цветом UI не чёрный', shotCrossUi, 20);
    const crossUi = analyzeCrosshair(shotCrossOff, shotCrossUi, cg);
    check('crosshair: UI-прицел — тонкая геометрия в центре (4 штриха + точка), цвет палитры UI',
      !crossUi.error && crossUi.inside === cg.count &&
      crossUi.uiColor >= cg.count - 1 &&
      crossUi.insideBbox && crossUi.insideBbox.x + crossUi.insideBbox.w / 2 >= crossW / 2 - 2 &&
      crossUi.insideBbox.x + crossUi.insideBbox.w / 2 <= crossW / 2 + 2 &&
      crossUi.insideBbox.y + crossUi.insideBbox.h / 2 >= crossH / 2 - 2 &&
      crossUi.insideBbox.y + crossUi.insideBbox.h / 2 <= crossH / 2 + 2,
      crossUi);

    /* HUD off: прицел остаётся виден и не зависит от HUD. */
    await gotoSettingsTab(0);
    await moveRow(0, 6);
    await press(K.right);
    let gHudOffCross = await getGfx();
    check('crosshair: HUD выключен для проверки независимости прицела',
      gHudOffCross && gHudOffCross.hud === 0 && gHudOffCross.crosshairMode === 1, gHudOffCross);
    const shotCrossUiHudOff = await flightShot('crosshair_ui_hud_off');
    checkNonBlack('crosshair: кадр UI-прицела с HUD off не чёрный', shotCrossUiHudOff, 20);
    check('crosshair: при HUD off пиксели UI-прицела на месте',
      crosshairUiColorCount(shotCrossUiHudOff.img, cg) >= cg.count - 1,
      { uiColor: crosshairUiColorCount(shotCrossUiHudOff.img, cg), expected: cg.count });

    /* Режим 2: инверсия. */
    await gotoSettingsTab(0);
    await moveRow(0, 7);
    await press(K.right);
    let gCrossInv = await getGfx();
    check('crosshair: включён режим «ИНВЕРСИЯ» (crosshair_mode=2)',
      gCrossInv && gCrossInv.crosshairMode === 2 && gCrossInv.applyError === 0, gCrossInv);
    const shotCrossInvert = await flightShot('crosshair_invert');
    checkNonBlack('crosshair: кадр с инверсным прицелом не чёрный', shotCrossInvert, 20);

    /* Режим 0: циклическое возвращение ВЫКЛ. */
    await gotoSettingsTab(0);
    await moveRow(0, 7);
    await press(K.right);
    let gCrossOff2 = await getGfx();
    check('crosshair: цикл ВЫКЛ -> ЦВЕТ UI -> ИНВЕРСИЯ -> ВЫКЛ',
      gCrossOff2 && gCrossOff2.crosshairMode === 0 && gCrossOff2.applyError === 0, gCrossOff2);
    const shotCrossOffHudOff = await flightShot('crosshair_off_hud_off');
    checkNonBlack('crosshair: кадр с выключенным прицелом и HUD off не чёрный', shotCrossOffHudOff, 20);
    const crossInv = analyzeCrosshairInvertSquare(shotCrossOffHudOff, shotCrossInvert, cg);
    check('crosshair: инверсия — один цвет всех элементов = 255 - среднее квадрата прицела',
      !crossInv.error && crossInv.geoCount === cg.count &&
      crossInv.match >= cg.count - 1 && crossInv.spread <= 2 &&
      crossInv.changedInside >= cg.count - 1 && crossInv.uiColor === 0 &&
      crossInv.insideBbox && crossInv.insideBbox.x + crossInv.insideBbox.w / 2 >= crossW / 2 - 2 &&
      crossInv.insideBbox.x + crossInv.insideBbox.w / 2 <= crossW / 2 + 2 &&
      crossInv.insideBbox.y + crossInv.insideBbox.h / 2 >= crossH / 2 - 2 &&
      crossInv.insideBbox.y + crossInv.insideBbox.h / 2 <= crossH / 2 + 2,
      crossInv);
    const crossUiHudOff = analyzeCrosshair(shotCrossOffHudOff, shotCrossUiHudOff, cg);
    check('crosshair: UI-режим с HUD off — только геометрия прицела, цвет UI',
      !crossUiHudOff.error && crossUiHudOff.inside >= cg.count - 1 &&
      crossUiHudOff.uiColor === cg.count &&
      crossUiHudOff.insideBbox && crossUiHudOff.insideBbox.x + crossUiHudOff.insideBbox.w / 2 >= crossW / 2 - 2 &&
      crossUiHudOff.insideBbox.x + crossUiHudOff.insideBbox.w / 2 <= crossW / 2 + 2 &&
      crossUiHudOff.insideBbox.y + crossUiHudOff.insideBbox.h / 2 >= crossH / 2 - 2 &&
      crossUiHudOff.insideBbox.y + crossUiHudOff.insideBbox.h / 2 <= crossH / 2 + 2,
      crossUiHudOff);
    check('crosshair: при ВЫКЛ пикселей прицела в центре нет',
      crosshairUiColorCount(shotCrossOffHudOff.img, cg) <= 1,
      { uiColor: crosshairUiColorCount(shotCrossOffHudOff.img, cg) });
    await gotoSettingsTab(0);
    await moveRow(0, 6);
    await press(K.right);
    let gHudRestored = await getGfx();
    check('crosshair: HUD включён обратно, прицел остаётся ВЫКЛ',
      gHudRestored && gHudRestored.hud === 1 && gHudRestored.crosshairMode === 0, gHudRestored);

    /* --- Persistence: сохранить набор настроек и reload --- */
    const sc2 = { name: 'gfx_persistence', url: levelUrl };
    scenarios.push(sc2);
    /* beforeunload старой страницы сохраняет её настройки, поэтому чистим
     * localStorage скриптом нового документа ДО старта приложения. */
    const clearId = await cdp.send('Page.addScriptToEvaluateOnNewDocument', {
      source: `try { localStorage.clear(); } catch (e) {}`
    });
    await cdp.send('Page.navigate', { url: levelUrl });
    wr = await waitRunning();
    await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: clearId.identifier });
    check('persist: чистая загрузка запущена (localStorage очищен)', wr.done && !wr.error, wr);
    await clickCanvasCenter();
    await cdp.eval(`window.MTWebAppInstance.pause()`);
    await gotoGfx();
    /* resolution idx2 (1920x1080) */
    await moveRow(1, 1); await pressN(K.right, 2);
    /* High */
    await moveRow(1, 2); await pressN(K.right, 4);
    /* post screen: lens vignette 50% */
    await moveRow(1, 5); await press(K.enter);
    await gotoPostRow(3); await pressN(K.left, 2);
    await press(K.esc);
    /* visibility contrast only */
    await moveRow(1, 6); await pressN(K.right, 2); /* 3 -> 0 -> 1 */
    /* osd off, realistic, hud scale 125, alpha 60 */
    await moveRow(1, 10); await press(K.right);
    await moveRow(1, 11); await press(K.right);
    await moveRow(1, 12); await press(K.right);
    await moveRow(1, 13); await pressN(K.left, 4);
    /* vsync off */
    await moveRow(1, 9); await press(K.right);
    /* camera profile P3, FOV 100, tilt 20 */
    await pressN(K.keyE, 2);
    u = await getUi();
    check('persist: вкладка DRONE/VTX открыта', u && u.screen === 8 && u.tab === 3, u);
    await moveRow(3, 1); await pressN(K.right, 2);
    await moveRow(3, 9); await pressN(K.left, 10);
    await moveRow(3, 10); await pressN(K.left, 10);
    /* window borderless */
    await pressN(K.keyQ, 2);
    await moveRow(1, 0); await press(K.right);
    /* T-252: прицел-крестик (цвет UI) сохраняется в том же наборе. */
    await gotoSettingsTab(0);
    await moveRow(0, 7);
    await press(K.right);
    let gSaved = await getGfx();
    let dSaved = await getDisplay();
    sc2.beforeSave = { gfx: gSaved, display: dSaved };
    check('persist: набор настроек собран через UI (Custom/High, 1920x1080, borderless, P3, 100/20, post, vis, OSD, vsync off, crosshair UI)',
      gSaved && gSaved.preset === 7 && gSaved.basePreset === 4 && gSaved.internalScalePct === 50 &&
      gSaved.resolutionIdx === 2 && gSaved.runtimeW === 1920 && gSaved.runtimeH === 1080 &&
      gSaved.windowMode === 1 && gSaved.vsync === 0 && gSaved.crosshairMode === 1 &&
      gSaved.fxPct[14] === 50 && gSaved.lensVignetteScale === 0.5 &&
      gSaved.visMode === 1 && gSaved.visContrast === 1.5 && gSaved.visPresharp === 0 &&
      gSaved.osd === 0 && gSaved.osdReadable === 0 && gSaved.osdAlphaPct === 60 &&
      gSaved.hud === 1 && gSaved.hudScalePct === 125 &&
      gSaved.cameraProfile === 2 && gSaved.cameraFovDeg === 100 && gSaved.cameraTiltDeg === 20 &&
      gSaved.applyError === 0, sc2.beforeSave);
    /* Сохранение */
    await cdp.eval(`document.getElementById('btn-save').click()`);
    await sleep(200);
    let gfxKeyRaw2 = await cdp.eval(`localStorage.getItem('fuckpv.graphics.v1')`);
    let gfxJson2 = null;
    try { gfxJson2 = JSON.parse(gfxKeyRaw2 || 'null'); } catch (e) {}
    sc2.savedJson = gfxJson2;
    check('persist: fuckpv.graphics.v1 содержит сохранённый набор',
      gfxJson2 && gfxJson2.preset === 'custom' && gfxJson2.base_preset === 'high' && gfxJson2.settings &&
      gfxJson2.settings.internal_scale_pct === 50 &&
      gfxJson2.settings.post_enabled === true && gfxJson2.settings.fx_lens_vignette_pct === 50 &&
      gfxJson2.settings.visibility_mode === 'contrast' &&
      gfxJson2.settings.osd === false && gfxJson2.settings.osd_mode === 'realistic' &&
      gfxJson2.settings.hud === true && gfxJson2.settings.hud_scale_pct === 125 &&
      gfxJson2.settings.osd_alpha_pct === 60 &&
      gfxJson2.settings.camera_profile === 2 && gfxJson2.settings.camera_fov_deg === 100 &&
      gfxJson2.settings.camera_tilt_deg === 20 &&
      gfxJson2.settings.resolution_idx === 2 && gfxJson2.settings.window_mode === 'borderless' &&
      gfxJson2.settings.vsync === false && gfxJson2.settings.crosshair === 'ui',
      gfxJson2 && gfxJson2.settings);
    /* Reload */
    await cdp.send('Page.navigate', { url: levelUrl });
    wr = await waitRunning();
    check('persist: reload выполнен без ошибок', wr.done && !wr.error, wr);
    if (wr.done && !wr.error) {
      await sleep(250);
      let gReload = await getGfx();
      let dReload = await getDisplay();
      sc2.afterReload = { gfx: gReload, display: dReload };
      check('persist: после reload применены пресет/масштаб/пост/visibility/камера/OSD',
        gReload && gReload.preset === 7 && gReload.basePreset === 4 && gReload.internalScalePct === 50 &&
        gReload.postEnabled === 1 && gReload.postPasses === 7 && gReload.postEffects === 125 &&
        gReload.fxPct[14] === 50 && gReload.lensVignetteScale === 0.5 &&
        gReload.visMode === 1 && gReload.visContrast === 1.5 && gReload.visPresharp === 0 &&
        gReload.osd === 0 && gReload.osdReadable === 0 && gReload.osdAlphaPct === 60 &&
        gReload.hud === 1 && gReload.hudScalePct === 125 &&
        gReload.cameraProfile === 2 && gReload.cameraFovDeg === 100 && gReload.cameraTiltDeg === 20 &&
        gReload.applyError === 0, sc2.afterReload);
      check('persist: после reload применены разрешение 1920x1080, borderless, vsync off',
        gReload && gReload.resolutionIdx === 2 && gReload.runtimeW === 1920 && gReload.runtimeH === 1080 &&
        gReload.windowMode === 1 && gReload.vsync === 0 && gReload.renderLoop === 1 &&
        dReload && dReload.canvasAttrW === 1920 && dReload.canvasAttrH === 1080 &&
        dReload.glW === 1920 && dReload.glH === 1080 &&
        dReload.borderless === true && String(dReload.wrapClass).indexOf('borderless') >= 0 &&
        dReload.loopMode === 1 && dReload.fullscreen === false, sc2.afterReload);
      check('persist: после reload применён прицел «ЦВЕТ UI» (crosshair_mode=1)',
        gReload && gReload.crosshairMode === 1 && gReload.applyError === 0, sc2.afterReload);
      await clickCanvasCenter();
      await cdp.eval(`window.MTWebAppInstance.pause()`);
      const shotReload = await capture('reloaded');
      checkNonBlack('persist: кадр после reload не чёрный', shotReload, 15);
      const reloadGeom = crosshairGeom((dReload && dReload.canvasAttrW) || 1920,
                                       (dReload && dReload.canvasAttrH) || 1080);
      const reloadUiCount = (shotReload && shotReload.img)
                                ? crosshairUiColorCount(shotReload.img, reloadGeom)
                                : -1;
      check('persist: после reload прицел отрисован в центре кадра (цвет UI)',
        reloadUiCount >= reloadGeom.count - 1,
        { uiColor: reloadUiCount, expected: reloadGeom.count });
      let uReload = await getUi();
      check('persist: после reload полёт активен (FLIGHT, level loaded)',
        uReload && uReload.screen === 3 && uReload.flightActive === 1, uReload);
    }
    sc1.events = null;
  } catch (e) {
    fatalError = { message: String(e && e.message ? e.message : e), stack: e && e.stack ? String(e.stack) : '' };
  } finally {
    cleanup();
  }

  const failed = checks.filter(c => !c.pass);
  if (fatalError) report.error = fatalError;
  report.summary = {
    total: checks.length,
    passed: checks.length - failed.length,
    failed: failed.length,
    failedNames: failed.map(c => c.name),
    verdict: failed.length === 0 ? 'PASS' : 'FAIL'
  };
  fs.writeFileSync(path.join(OUT, 'result.json'), JSON.stringify(report, null, 2));
  console.log('web_graphics_e2e: ' + report.summary.verdict + ' ' +
              report.summary.passed + '/' + report.summary.total + ' checks');
  for (const c of failed) console.log('FAIL ' + c.name + ' ' + JSON.stringify(c.detail));
  if (fatalError) console.log('FATAL: ' + fatalError.message);
  process.exit(fatalError ? 2 : (failed.length === 0 ? 0 : 1));
}

main().catch(e => { console.error(e && e.stack ? e.stack : e); process.exit(2); });
