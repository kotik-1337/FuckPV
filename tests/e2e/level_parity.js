#!/usr/bin/env node
/* level_parity.js — T-250: регрессионный тест визуального паритета уровней
 * WASM/WebGL1 ↔ desktop (идентичность уровня + рендер в нескольких ракурсах).
 *
 * Zero-npm harness (Node 22: fetch/WebSocket, built-in zlib/child_process):
 *   1. поднимает локальный HTTP-сервер над web-bundle;
 *   2. запускает Chrome/Edge в headless-режиме с CDP;
 *   3. для каждого уровня (bando, race_ring) открывает direct ?level=... (тот же
 *      путь, что кнопки оболочки) и проверяет, что UI-состояние выбрало именно
 *      загруженный уровень (uist.level_id/level_cursor == индекс каталога) —
 *      регрессия T-250: HUD показывал «Бандо» для race_ring;
 *   4. рендерит виды из tests/fixtures/web_parity/manifest.json через
 *      _mt_web_parity_render_cam (камера как mt_test_frames: MEDIUM/100 %,
 *      clean-аналог, post по умолчанию, без OSD/UI), 640x360;
 *   5. сравнивает 2x-уменьшенные кадры с desktop-эталонами (320x180 RGB PNG,
 *      mt_test_frames --camera-profile none --profile clean --no-osd):
 *      средняя абсолютная разница и доля пикселей с |Δ|>16 против жёстких
 *      порогов из manifest.json.
 *
 * Использование:
 *   node tests/e2e/level_parity.js --bundle build/wasm-release/web-bundle \
 *        --out build/wasm-release/level-parity [--chrome <path>] [--timeout 60000]
 *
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
const OUT = path.resolve(args.out || path.join(ROOT, 'build', 'wasm-release', 'level-parity'));
const GOLDEN = path.resolve(args.golden || path.join(ROOT, 'tests', 'fixtures', 'web_parity'));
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

/* 2x box downscale RGBA/RGB -> RGB 320x180 (как эталоны). */
function downscale2(img) {
  const nw = img.width >> 1, nh = img.height >> 1;
  const out = Buffer.alloc(nw * nh * 3);
  const s = img.width * img.bpp;
  for (let y = 0; y < nh; y++) {
    for (let x = 0; x < nw; x++) {
      const i0 = (2 * y) * s + (2 * x) * img.bpp;
      const i1 = (2 * y + 1) * s + (2 * x) * img.bpp;
      for (let c = 0; c < 3; c++) {
        const sum = img.data[i0 + c] + img.data[i0 + img.bpp + c] +
                    img.data[i1 + c] + img.data[i1 + img.bpp + c];
        out[(y * nw + x) * 3 + c] = (sum + 2) >> 2;
      }
    }
  }
  return { width: nw, height: nh, data: out };
}

function compareRgb(a, b) {
  if (a.width !== b.width || a.height !== b.height) {
    return { error: 'size mismatch ' + a.width + 'x' + a.height + ' vs ' + b.width + 'x' + b.height };
  }
  const n = a.width * a.height;
  let sum = 0, big = 0;
  for (let i = 0; i < n; i++) {
    const dr = Math.abs(a.data[i * 3] - b.data[i * 3]);
    const dg = Math.abs(a.data[i * 3 + 1] - b.data[i * 3 + 1]);
    const db = Math.abs(a.data[i * 3 + 2] - b.data[i * 3 + 2]);
    const d = (dr + dg + db) / 3.0;
    sum += d;
    if (d > 16.0) big++;
  }
  return {
    meanAbsDiff: +(sum / n).toFixed(3),
    outlier16Pct: +(100.0 * big / n).toFixed(3)
  };
}

/* ------------------------------ run ------------------------------------- */
const checks = [];
function check(name, cond, detail) {
  checks.push({ name, pass: !!cond, detail: detail === undefined ? null : detail });
  return !!cond;
}

async function main() {
  fs.mkdirSync(OUT, { recursive: true });
  const bundleManifestPath = path.join(BUNDLE, 'manifest.json');
  const goldenManifestPath = path.join(GOLDEN, 'manifest.json');
  if (!fs.existsSync(path.join(BUNDLE, 'index.html')) || !fs.existsSync(bundleManifestPath)) {
    console.error('bundle not found: ' + BUNDLE);
    process.exit(2);
  }
  if (!fs.existsSync(goldenManifestPath)) {
    console.error('golden manifest not found: ' + goldenManifestPath);
    process.exit(2);
  }
  const chromePath = findChrome();
  if (!chromePath) {
    console.error('Chrome/Edge not found (use --chrome <path>)');
    process.exit(2);
  }
  const bundleManifest = JSON.parse(fs.readFileSync(bundleManifestPath, 'utf8'));
  const goldenManifest = JSON.parse(fs.readFileSync(goldenManifestPath, 'utf8'));
  const thresholds = goldenManifest.thresholds || {};
  const maxMean = typeof thresholds.max_mean_abs_diff === 'number' ? thresholds.max_mean_abs_diff : 3.0;
  const maxOut = typeof thresholds.max_outlier16_pct === 'number' ? thresholds.max_outlier16_pct : 2.0;
  /* Порядок каталога в web/mt_web_app.js: manifest.files filtered by
   * /^levels\/.+\/.+\.mtlvl$/ and sorted (loadCatalog). */
  const catalogPaths = (bundleManifest.files || []).map(f => f.path)
    .filter(p => /^levels\/.+\/.+\.mtlvl$/.test(p)).sort();

  const { server, port } = await startServer(BUNDLE);
  const baseUrl = `http://127.0.0.1:${port}/`;
  const cdpPort = 9400 + Math.floor(Math.random() * 200);
  const profile = path.join(os.tmpdir(), 'mt-parity-chrome-' + process.pid + '-' + Date.now());
  const child = spawn(chromePath, [
    '--headless=new', `--remote-debugging-port=${cdpPort}`, `--user-data-dir=${profile}`,
    '--no-first-run', '--no-default-browser-check', '--enable-unsafe-swiftshader',
    '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--window-size=1440,1000', '--disable-background-timer-throttling',
    '--disable-renderer-backgrounding', 'about:blank'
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

  const report = { date: new Date().toISOString(), bundle: BUNDLE, golden: GOLDEN, checks, levels: {} };
  try {
    for (const lvl of goldenManifest.levels) {
      const levelPath = lvl.path || (`levels/${lvl.id}/${lvl.id}.mtlvl`);
      const expectedIndex = catalogPaths.indexOf(levelPath);
      const lvReport = { id: lvl.id, path: levelPath, expectedIndex, cameras: [] };
      report.levels[lvl.id] = lvReport;
      check(`${lvl.id}: путь уровня есть в каталоге бандла`, expectedIndex >= 0,
            { levelPath, catalogPaths });

      /* Ретрай на флейк headless SwiftShader (контекст может потеряться на
       * первом запуске: «context lost» / post target B incomplete). */
      let ready = false;
      let lastState = null;
      for (let attempt = 0; attempt < 5 && !ready; attempt++) {
        await cdp.send('Page.navigate', { url: baseUrl + '?level=' + encodeURIComponent(levelPath) + '&parityAttempt=' + attempt });
        const t0 = Date.now();
        while (Date.now() - t0 < TIMEOUT_MS) {
          let st;
          try {
            st = await cdp.eval(`(() => {
              const m = window.Module;
              const e = document.getElementById('error');
              const err = e ? e.textContent : '';
              const fr = m && m._mt_web_frame_count ? m._mt_web_frame_count() : -1;
              const ld = m && m._mt_web_level_loaded ? m._mt_web_level_loaded() : 0;
              return { fr, ld, err };
            })()`);
          } catch (e) { st = null; }
          lastState = st;
          if (st && st.fr > 2 && st.ld && !st.err) { ready = true; break; }
          if (st && st.err && /framebuffer incomplete|context/i.test(st.err)) break;
          await sleep(200);
        }
        if (!ready) await sleep(400);
      }
      check(`${lvl.id}: direct ?level= запущен (WebGL1, без ошибок)`, ready, lastState);
      if (!ready) continue;

      const info = await cdp.eval(`(() => {
        const m = window.Module;
        const p = m._malloc(64);
        const n = m._mt_web_level_name(p, 64);
        const name = n > 0 ? new TextDecoder().decode(m.HEAPU8.subarray(p, p + n)) : '';
        m._free(p);
        return { name, loaded: m._mt_web_level_loaded(), id: m._mt_web_level_id() };
      })()`);
      if (lvl.name_contains) {
        check(`${lvl.id}: загруженный уровень соответствует ожидаемому`,
              info && info.loaded && info.name.toLowerCase().indexOf(String(lvl.name_contains).toLowerCase()) >= 0,
              info);
      }
      /* mt_web_ui_info: sizeof == 384; level_id @ offset 28 (i[7]), level_cursor @ 36 (i[9]),
       * screen @ 4 (i[1]), level_count @ 72 (i[18]). */
      const ui = await cdp.eval(`(() => {
        const m = window.Module;
        const p = m._malloc(384);
        new Uint32Array(m.HEAPU8.buffer, p, 1)[0] = 384;
        const rc = m._mt_web_get_ui_info(p);
        const i = Array.from(new Int32Array(m.HEAPU8.buffer, p, 96));
        m._free(p);
        return { rc, screen: i[1], level_id: i[7], level_cursor: i[9], level_count: i[18] };
      })()`);
      lvReport.ui = ui;
      check(`${lvl.id}: UI выбран загруженный уровень (level_id/cursor == ${expectedIndex})`,
            ui && ui.rc === 0 && ui.level_id === expectedIndex && ui.level_cursor === expectedIndex,
            ui);
      check(`${lvl.id}: экран FLIGHT (3)`, ui && ui.screen === 3, ui);

      /* Нормальный кадр с HUD/UI для артефакта (до уменьшения canvas):
       * рисуем кадр и читаем canvas в одной задаче JS (preserveDrawingBuffer=0). */
      try {
        const hud = await cdp.eval(`(() => { const m = window.Module; if (m._mt_web_frame) m._mt_web_frame(1 / 60); const c = document.getElementById('canvas'); return c.toDataURL('image/png'); })()`);
        if (hud && hud.startsWith('data:image/png;base64,')) {
          fs.writeFileSync(path.join(OUT, lvl.id + '-hud-canvas.png'), Buffer.from(hud.slice(22), 'base64'));
        }
      } catch (e) {}

      await cdp.eval(`(() => {
        const c = document.getElementById('canvas');
        c.width = 640; c.height = 360;
        window.Module._mt_web_runtime_resize(640, 360);
        return true;
      })()`);

      for (const cam of lvl.cameras) {
        const parts = String(cam.spec).split(',').map(Number);
        const x = parts[0], y = parts[1], z = parts[2], yaw = parts[3], pitch = parts[4];
        const fov = parts.length > 5 ? parts[5] : 120;
        let shot;
        try {
          shot = await cdp.eval(`(() => {
            const m = window.Module;
            const rc = m._mt_web_parity_render_cam(${x}, ${y}, ${z}, ${yaw}, ${pitch}, ${fov});
            if (rc !== 0) {
              const ep = m._malloc(256);
              const n = m._mt_web_last_error(ep, 256);
              const err = n > 0 ? new TextDecoder().decode(m.HEAPU8.subarray(ep, ep + n)) : '';
              m._free(ep);
              return { rc, err };
            }
            return { rc: 0, png: document.getElementById('canvas').toDataURL('image/png') };
          })()`);
        } catch (e) { shot = { rc: -999, err: String(e) }; }
        const camRep = { name: cam.name, file: cam.file };
        lvReport.cameras.push(camRep);
        if (!shot || shot.rc !== 0 || !shot.png) {
          check(`${lvl.id}/${cam.name}: web-рендер вида`, false, shot);
          continue;
        }
        const buf = Buffer.from(shot.png.slice(22), 'base64');
        fs.writeFileSync(path.join(OUT, `${lvl.id}__${cam.name}.png`), buf);
        const goldenPath = path.join(GOLDEN, cam.file);
        if (!fs.existsSync(goldenPath)) {
          check(`${lvl.id}/${cam.name}: эталон найден`, false, { goldenPath });
          continue;
        }
        let metrics;
        try {
          const webImg = downscale2(decodePng(buf));
          const goldImg = decodePng(fs.readFileSync(goldenPath));
          metrics = compareRgb(webImg, goldImg);
        } catch (e) { metrics = { error: String(e) }; }
        camRep.metrics = metrics;
        const ok = !metrics.error && metrics.meanAbsDiff <= maxMean && metrics.outlier16Pct <= maxOut;
        check(`${lvl.id}/${cam.name}: desktop↔web паритет рендера (mean<=${maxMean}, out16<=${maxOut}%)`,
              ok, metrics);
      }
    }
  } finally {
    cleanup();
  }

  const failed = checks.filter(c => !c.pass);
  report.summary = {
    total: checks.length,
    passed: checks.length - failed.length,
    failed: failed.length,
    failedNames: failed.map(c => c.name),
    verdict: failed.length === 0 ? 'PASS' : 'FAIL'
  };
  fs.writeFileSync(path.join(OUT, 'result.json'), JSON.stringify(report, null, 2));
  console.log('level_parity: ' + report.summary.verdict + ' ' +
              report.summary.passed + '/' + report.summary.total + ' checks');
  for (const c of failed) {
    console.error('FAIL ' + c.name + ' ' + JSON.stringify(c.detail));
  }
  process.exit(failed.length === 0 ? 0 : 1);
}

main().catch(e => { console.error(e); process.exit(2); });
