#!/usr/bin/env node
/* web_audio_e2e.js — T-259: браузерная e2e-проверка web-аудио (WASM as_render →
 * WebAudio AudioWorklet/ScriptProcessor): запуск полёта, отсутствие JS-ошибок,
 * 48 кГц stereo, статус/настройки/дескриптор, телеметрия/события, пауза/фокус/
 * visibility mute, fuckpv.audio.v1 reload (громкость/профиль/качество/писки),
 * enabled=off, остановка AudioContext при stop().
 *
 * Честное ограничение: фактический акустический вывод в headless-браузере не
 * проверяется (нет/фиктивное аудиоустройство); проверяются состояние моста,
 * вызовы as_render, буферы очереди, счётчики C и отсутствие ошибок.
 *
 * Zero-npm harness (Node 22: fetch/WebSocket). Использование:
 *   node tests/e2e/web_audio_e2e.js --bundle build/wasm-release/web-bundle \
 *        --out build/wasm-release/web-audio-e2e [--chrome <path>] [--timeout 60000]
 * Коды возврата: 0 PASS; 1 FAIL; 2 ошибка окружения.
 */
'use strict';

const http = require('http');
const fs = require('fs');
const path = require('path');
const os = require('os');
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
const OUT = path.resolve(args.out || path.join(ROOT, 'build', 'wasm-release', 'web-audio-e2e'));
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
  if (p.endsWith('.mtlvl')) return 'application/octet-stream';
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
      if (err || !st.isFile()) { res.writeHead(404, { 'Content-Type': 'text/plain' }); res.end('not found'); return; }
      res.writeHead(200, { 'Content-Type': contentType(fp), 'Content-Length': st.size });
      fs.createReadStream(fp).pipe(res);
    });
  });
  return new Promise(resolve => server.listen(0, '127.0.0.1', () => resolve({ server, port: server.address().port })));
}

const sleep = ms => new Promise(r => setTimeout(r, ms));
async function waitFor(fn, timeoutMs, stepMs = 200) {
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
  async eval(expr) {
    const r = await this.send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) {
      const d = r.exceptionDetails;
      throw new Error('eval exception: ' + (d.exception && d.exception.description ? d.exception.description : d.text));
    }
    return r.result.value;
  }
}

const PAGE_HELPERS = `
(() => {
  window.__audioErrors = [];
  window.addEventListener('error', function (e) {
    try { window.__audioErrors.push('error: ' + (e.message || (e.error && e.error.message) || e.error || e.type)); }
    catch (x) {}
  });
  window.addEventListener('unhandledrejection', function (e) {
    try { window.__audioErrors.push('rejection: ' + String(e.reason && e.reason.message ? e.reason.message : e.reason)); }
    catch (x) {}
  });
  function cinfo() {
    const m = window.Module;
    if (!m || typeof m._mt_web_get_audio_info !== 'function' || !m._malloc) return null;
    const ptr = m._malloc(388);
    if (!ptr) return null;
    try {
      const h = m.HEAPU8;
      const i32 = new Int32Array(h.buffer, ptr, 65);
      i32[0] = 388;
      const rc = m._mt_web_get_audio_info(ptr);
      if (rc !== 0) return { rc: rc };
      const v = Array.from(new Int32Array(h.buffer, ptr, 65));
      let end = ptr + 260;
      const lim = ptr + 388;
      while (end < lim && h[end] !== 0) end++;
      let err = '';
      try { err = new TextDecoder('utf-8').decode(h.subarray(ptr + 260, end)); } catch (e) {}
      const names = ['struct_size','initialized','enabled','output_active','muted','paused','visible',
        'window_focus','mute_unfocused','flight_active','profile','profile_target','quality_ui',
        'channels','block_frames','sample_rate','master_pct','motors_pct','props_pct','wind_pct',
        'beeps_pct','beep_profile_ui','beep_firmware','beep_strength','desc_blades0',
        'desc_pole_pairs0','desc_pwm_khz0','desc_spin_dir0','desc_startup_enable',
        'desc_beacon_enable','desc_sets','config_rev','last_error_code','render_calls',
        'render_frames','telemetry_pushes','event_pushes','impact_pushes','beeper_triggers',
        'events_startup','events_arm','events_disarm','events_respawn','events_beacon',
        'as_blocks_rendered','as_events_processed','as_dropped_events','as_dropped_impacts',
        'as_underruns','as_active_voices','as_limiter_blocks','armed','startup_sent',
        'last_event_type','last_impact_milli','desc_prop_dia_mm','desc_prop_pitch_mm',
        'desc_rpm_max0','desc_motor_gain_permille','desc_prop_gain_permille',
        'desc_wind_gain_coeff_micro','master_gain_permille','desc_beep_source','os_factor','os_setting'];
      const o = {};
      for (let i = 0; i < names.length; i++) o[names[i]] = v[i];
      o.last_error = err;
      o.rc = 0;
      return o;
    } finally { m._free(ptr); }
  }
  window.__a = {
    bridge() {
      const app = window.MTWebAppInstance;
      const m = window.Module;
      const e = document.getElementById('error');
      return {
        js: app && app.getAudioStatus ? app.getAudioStatus() : null,
        cinfo: cinfo(),
        frames: m && m._mt_web_frame_count ? m._mt_web_frame_count() : -1,
        running: !!(app && app.isRunning && app.isRunning()),
        errorText: e ? e.textContent : '',
        errors: window.__audioErrors ? window.__audioErrors.slice() : [],
        statusText: (document.getElementById('status') || {}).textContent || ''
      };
    },
    clearErrors() { window.__audioErrors = []; },
    blurFocus(focus) {
      var fn = window.Module && window.Module._mt_web_set_focus;
      if (window.dispatchEvent) window.dispatchEvent(new Event(focus ? 'focus' : 'blur'));
      if (fn) { try { fn(focus ? 1 : 0); } catch (e) {} }
      if (window.MTWebAppInstance && window.MTWebAppInstance.syncAudio)
        window.MTWebAppInstance.syncAudio();
      return window.__a.bridge();
    },
    setHidden(hidden) {
      try {
        if (hidden) Object.defineProperty(document, 'hidden', { configurable: true, value: true });
        else delete document.hidden;
      } catch (e) {}
      try { document.dispatchEvent(new Event('visibilitychange')); } catch (e) {}
    }
  };
})();
`;

/* ------------------------------- run ---------------------------------- */
const checks = [];
const scenarios = [];
function check(name, cond, detail) {
  checks.push({ name, pass: !!cond, detail: detail === undefined ? null : detail });
  return !!cond;
}

async function main() {
  fs.mkdirSync(OUT, { recursive: true });
  for (const need of ['index.html', 'mt_web_audio.js', 'mt_web_audio_worklet.js']) {
    if (!fs.existsSync(path.join(BUNDLE, need))) {
      console.error('bundle incomplete: нет ' + need + ' в ' + BUNDLE);
      process.exit(2);
    }
  }
  const chromePath = findChrome();
  if (!chromePath) { console.error('Chrome/Edge not found (use --chrome <path>)'); process.exit(2); }

  const { server, port } = await startServer(BUNDLE);
  const baseUrl = 'http://127.0.0.1:' + port + '/';
  const levelUrl = baseUrl + '?level=levels/race_ring/race_ring.mtlvl&preset=' + encodeURIComponent('presets/drone_5_freestyle.json');
  const cdpPort = 9600 + Math.floor(Math.random() * 200);
  const profile = path.join(os.tmpdir(), 'mt-audio-chrome-' + process.pid + '-' + Date.now());
  const child = spawn(chromePath, [
    '--headless=new', '--remote-debugging-port=' + cdpPort, '--user-data-dir=' + profile,
    '--no-first-run', '--no-default-browser-check', '--enable-unsafe-swiftshader',
    '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--window-size=1440,1000',
    '--disable-background-timer-throttling', '--disable-renderer-backgrounding',
    '--autoplay-policy=user-gesture-required',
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
      const list = await (await fetch('http://127.0.0.1:' + cdpPort + '/json/list')).json();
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

  const report = { date: new Date().toISOString(), bundle: BUNDLE, chrome: chromePath, checks, scenarios,
    limitations: ['фактический акустический вывод в headless не проверяется (нет/фиктивное аудиоустройство); проверяются состояние моста, вызовы as_render, очередь/счётчики и ошибки'] };

  async function bridge() { return cdp.eval('window.__a ? window.__a.bridge() : null'); }
  async function clickCanvas() {
    const pt = await cdp.eval('(() => { const c = document.getElementById("canvas"); const r = c.getBoundingClientRect(); return { x: r.left + r.width / 2, y: r.top + r.height / 2 }; })()');
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: pt.x, y: pt.y });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await cdp.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: pt.x, y: pt.y, button: 'left', clickCount: 1 });
    await sleep(120);
  }
  const keyMap = {
    KeyP: ['KeyP', 'p', 80], ArrowUp: ['ArrowUp', 'ArrowUp', 38], Enter: ['Enter', 'Enter', 13],
    Escape: ['Escape', 'Escape', 27]
  };
  async function tapKey(code) {
    const k = keyMap[code] || [code, code, 0];
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyDown', code: k[0], key: k[1], windowsVirtualKeyCode: k[2], nativeVirtualKeyCode: k[2] });
    await sleep(20);
    await cdp.send('Input.dispatchKeyEvent', { type: 'keyUp', code: k[0], key: k[1], windowsVirtualKeyCode: k[2], nativeVirtualKeyCode: k[2] });
    await sleep(180);
  }
  async function waitRunning(timeout) {
    return waitFor(async () => {
      const b = await bridge();
      if (b && b.running && b.frames > 5 && b.cinfo && b.cinfo.rc === 0 && !b.errorText) return { done: true, b };
      if (b && b.errorText) return { done: true, error: b.errorText, b };
      return { done: false, b };
    }, timeout || TIMEOUT_MS);
  }
  async function waitAudioActive(timeout) {
    return waitFor(async () => {
      const b = await bridge();
      if (!b || !b.js || !b.cinfo) return { done: false, b };
      const ready = b.js.mode !== 'unavailable' && b.js.contextState === 'running' &&
        b.cinfo.output_active === 1 && b.js.chunksPosted > 0 && b.js.framesRendered > 0 &&
        b.cinfo.render_calls > 0 && b.cinfo.as_blocks_rendered > 0;
      return { done: !!ready, b };
    }, timeout || 12000);
  }
  function runtimeExceptions() {
    return cdp.events.filter(e => e.method === 'Runtime.exceptionThrown').map(e => e.params && e.params.exceptionDetails ? e.params.exceptionDetails.text : 'exception');
  }
  function noteScenario(name, data) { scenarios.push({ name, data }); }

  try {
    await cdp.send('Page.navigate', { url: levelUrl });
    let w = await waitRunning(TIMEOUT_MS);
    check('запуск: приложение работает, кадры идут, ошибок нет', !!(w && w.done && w.b && !w.error), w && w.last || w);

    /* Жест пользователя (trusted click) для autoplay policy. */
    await clickCanvas();
    let a = await waitAudioActive(12000);
    let b = a && a.b ? a.b : await bridge();
    noteScenario('default_start', b);
    const js0 = b && b.js ? b.js : {};
    const c0 = b && b.cinfo ? b.cinfo : {};
    check('audio: мост создан (AudioWorklet или ScriptProcessor)', js0.mode === 'worklet' || js0.mode === 'script',
      { mode: js0.mode, error: js0.error, workletError: js0.workletError });
    check('audio: выбран AudioWorklet (предпочтительный путь)', js0.mode === 'worklet' && js0.workletReady === true,
      { mode: js0.mode, workletError: js0.workletError });
    check('audio: AudioContext 48000 Гц и running после жеста',
      js0.sampleRate === 48000 && js0.contextState === 'running', { rate: js0.sampleRate, state: js0.contextState });
    check('audio: as_render вызывается и даёт блоки (очередь/счётчики)',
      js0.chunksPosted > 0 && js0.framesRendered > 0 && c0.render_calls > 0 &&
      c0.as_blocks_rendered > 0, { chunks: js0.chunksPosted, frames: js0.framesRendered,
        render_calls: c0.render_calls, blocks: c0.as_blocks_rendered });
    check('audio: настройки по умолчанию применены к as_config (48k stereo, LOW/512, master 70%, OS x2)',
      c0.initialized === 1 && c0.enabled === 1 && c0.channels === 2 && c0.sample_rate === 48000 &&
      c0.profile === 0 && c0.profile_target === 255 && c0.quality_ui === 0 && c0.block_frames === 512 &&
      c0.master_pct === 70 && c0.master_gain_permille === 700 && c0.os_factor === 2 && c0.os_setting === 0,
      { profile: c0.profile, target: c0.profile_target, block: c0.block_frames,
        master: c0.master_pct, os: c0.os_factor });
    check('audio: моторы/пропеллеры/ветер/писки и дескриптор 5" пресета применены (v1.2)',
      c0.motors_pct === 70 && c0.props_pct === 100 && c0.wind_pct === 60 && c0.beeps_pct === 80 &&
      c0.beep_profile_ui === 1 && c0.beep_firmware === 2 && c0.beep_strength === 40 &&
      c0.desc_beep_source === 0 &&
      c0.desc_blades0 === 3 && c0.desc_pole_pairs0 === 7 && c0.desc_pwm_khz0 === 48 &&
      c0.desc_prop_dia_mm === 130 && c0.desc_prop_pitch_mm === 117 &&
      c0.desc_motor_gain_permille === 700 && c0.desc_prop_gain_permille === 1000 &&
      c0.desc_wind_gain_coeff_micro >= 660 &&
      c0.desc_wind_gain_coeff_micro <= 673 && c0.desc_rpm_max0 >= 25000 && c0.desc_rpm_max0 <= 35000 &&
      c0.desc_sets >= 1, c0);
    check('audio: телеметрия и стартовое событие идут из web-рана',
      c0.telemetry_pushes > 0 && c0.startup_sent === 1 && c0.events_startup >= 1,
      { telemetry: c0.telemetry_pushes, startup: c0.events_startup, sent: c0.startup_sent });
    check('audio: нет JS-ошибок на старте/выводе', (b && b.errors ? b.errors.length : 0) === 0 &&
      runtimeExceptions().length === 0, { errors: b && b.errors, exceptions: runtimeExceptions() });

    /* Пауза (UI KeyP): экран PAUSE => C output_active=0/as_set_muted(1), JS active=false. */
    await tapKey('KeyP');
    await sleep(250);
    let p = await bridge();
    noteScenario('paused', p);
    check('пауза: вывод заглушён (output_active=0, muted=1, JS active=false)',
      !!p && p.cinfo && p.cinfo.output_active === 0 && p.cinfo.muted === 1 && p.js && p.js.active === false,
      p && { output_active: p.cinfo.output_active, muted: p.cinfo.muted, active: p.js.active });
    await tapKey('KeyP');
    let r = await waitAudioActive(6000);
    r = r && r.b ? r.b : await bridge();
    noteScenario('resumed', r);
    check('пауза: вывод восстановлен после resume',
      !!r && r.cinfo && r.cinfo.output_active === 1 && r.cinfo.muted === 0 && r.js && r.js.active === true,
      r && { output_active: r.cinfo.output_active, muted: r.cinfo.muted, active: r.js.active });

    /* Фокус: blur глушит (mute_unfocused=1); UI при этом ставит полёт на паузу. */
    let f1 = await cdp.eval('window.__a.blurFocus(false)');
    await sleep(220);
    check('фокус: blur глушит вывод при mute_unfocused=1',
      !!f1 && f1.cinfo && f1.cinfo.window_focus === 0 && f1.cinfo.output_active === 0 &&
      f1.cinfo.muted === 1 && f1.js && f1.js.active === false,
      f1 && { focus: f1.cinfo.window_focus, output: f1.cinfo.output_active, active: f1.js.active });
    const f2 = await cdp.eval('window.__a.blurFocus(true)');
    await sleep(250);
    check('фокус: возврат фокуса фиксируется; UI авто-пауза держит вывод выключенным до resume',
      !!f2 && f2.cinfo && f2.cinfo.window_focus === 1 && f2.cinfo.output_active === 0 &&
      f2.cinfo.muted === 1, f2 && { focus: f2.cinfo.window_focus, output: f2.cinfo.output_active });
    await tapKey('KeyP');
    let f3 = await waitAudioActive(6000);
    f3 = f3 && f3.b ? f3.b : await bridge();
    check('фокус: после resume (KeyP) вывод возобновлён',
      !!f3 && f3.cinfo && f3.cinfo.output_active === 1 && f3.cinfo.muted === 0 &&
      f3.js && f3.js.active === true,
      f3 && { output: f3.cinfo.output_active, muted: f3.cinfo.muted, active: f3.js.active });

    /* Видимость: hidden => visible=0/mute; возврат => resume. */
    await cdp.eval('window.__a.setHidden(true)');
    await sleep(200);
    let v1 = await bridge();
    check('visibility: hidden глушит вывод и снимает visible',
      !!v1 && v1.cinfo && v1.cinfo.visible === 0 && v1.cinfo.output_active === 0 &&
      v1.cinfo.muted === 1, v1 && { visible: v1.cinfo.visible, output: v1.cinfo.output_active });
    await cdp.eval('window.__a.setHidden(false)');
    await sleep(300);
    let v2 = await waitAudioActive(6000);
    v2 = v2 && v2.b ? v2.b : await bridge();
    check('visibility: возврат вкладки возобновляет вывод',
      !!v2 && v2.cinfo && v2.cinfo.visible === 1 && v2.cinfo.output_active === 1 &&
      v2.cinfo.muted === 0, v2 && { visible: v2.cinfo.visible, output: v2.cinfo.output_active });

    /* Reload с fuckpv.audio.v1: master=45, motors=85, props=70, wind=30, beeps=20,
     * beep_profile=blheli_s, quality=medium, mute_unfocused=false. */
    const custom = JSON.stringify({
      format_version: 1,
      audio: { enabled: true, master: 45, motors: 85, props: 70, wind: 30, beeps: 20,
        beep_profile: 'blheli_s', quality: 'medium', mute_unfocused: false }
    });
    await cdp.eval('localStorage.setItem("fuckpv.audio.v1", ' + JSON.stringify(custom) + ')');
    await cdp.eval('window.__a.clearErrors()');
    await cdp.send('Page.reload');
    await sleep(300);
    w = await waitRunning(TIMEOUT_MS);
    check('reload: приложение снова запущено', !!(w && w.done && !w.error), w && w.last || w);
    await clickCanvas();
    a = await waitAudioActive(12000);
    b = a && a.b ? a.b : await bridge();
    noteScenario('reload_custom_audio', b);
    const c = b && b.cinfo ? b.cinfo : {};
    const js1 = b && b.js ? b.js : {};
    check('fuckpv.audio.v1 reload: громкость/моторы/пропеллеры/ветер/писки/профиль/качество применены',
      c.initialized === 1 && c.enabled === 1 && c.master_pct === 45 && c.master_gain_permille === 450 &&
      c.motors_pct === 85 && c.props_pct === 70 && c.wind_pct === 30 && c.beeps_pct === 20 &&
      c.beep_profile_ui === 2 && c.beep_firmware === 1 && c.beep_strength === 10 &&
      c.quality_ui === 2 && c.profile === 1 && c.profile_target === 1 && c.block_frames === 256 &&
      c.os_factor === 4 &&
      c.desc_motor_gain_permille === 850 && c.desc_prop_gain_permille === 700 &&
      c.desc_wind_gain_coeff_micro === 333 &&
      c.mute_unfocused === 0 && c.desc_sets >= 1, c);
    check('fuckpv.audio.v1 reload: вывод идёт на новом профиле (Medium/256 x4, BLHeli_S)',
      js1.mode === 'worklet' && js1.contextState === 'running' && js1.chunksPosted > 0 &&
      c.render_calls > 0, { mode: js1.mode, state: js1.contextState, chunks: js1.chunksPosted });
    const savedAudio = await cdp.eval('(() => { try { return JSON.parse(localStorage.getItem("fuckpv.audio.v1")); } catch (e) { return null; } })()');
    check('fuckpv.audio.v1 сохранён в localStorage без искажения',
      !!savedAudio && savedAudio.format_version === 1 && savedAudio.audio &&
      savedAudio.audio.master === 45 && savedAudio.audio.motors === 85 &&
      savedAudio.audio.props === 70 && savedAudio.audio.rotors === undefined &&
      savedAudio.audio.beep_profile === 'blheli_s' &&
      savedAudio.audio.quality === 'medium' && savedAudio.audio.oversampling === 'auto' && savedAudio.audio.beeps === 20,
      savedAudio);
    /* mute_unfocused=false: gate не глушит по blur; проверяем сразу (до авто-паузы UI). */
    const fu = await cdp.eval('window.__a.blurFocus(false)');
    check('mute_unfocused=0: blur не глушит вывод (до UI авто-паузы)',
      !!fu && fu.cinfo && fu.cinfo.window_focus === 0 && fu.cinfo.mute_unfocused === 0 &&
      fu.cinfo.output_active === 1 && fu.cinfo.muted === 0,
      fu && { focus: fu.cinfo.window_focus, mute_unfocused: fu.cinfo.mute_unfocused,
        output: fu.cinfo.output_active });
    await sleep(150);
    await cdp.eval('window.__a.blurFocus(true)');

    /* T-262: миграция старого ключа rotors -> motors+props через reload;
     * quality=high => профиль HIGH / OSF x8. */
    const legacy = JSON.stringify({
      format_version: 1,
      audio: { enabled: true, master: 70, rotors: 65, wind: 60, beeps: 80,
        beep_profile: 'bluejay', quality: 'high', oversampling: 'x2', mute_unfocused: true }
    });
    /* Seed через addScriptToEvaluateOnNewDocument: beforeunload текущей страницы
     * мог бы перезаписать ключ своим (custom) снимком. */
    const legacySeed = await cdp.send('Page.addScriptToEvaluateOnNewDocument', {
      source: 'try { localStorage.setItem("fuckpv.audio.v1", ' + JSON.stringify(legacy) + '); } catch (e) {}'
    });
    await cdp.eval('window.__a.clearErrors()');
    await cdp.send('Page.reload');
    await sleep(300);
    try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: legacySeed.identifier }); } catch (e) {}
    w = await waitRunning(TIMEOUT_MS);
    await clickCanvas();
    a = await waitAudioActive(12000);
    b = a && a.b ? a.b : await bridge();
    noteScenario('reload_legacy_rotors_high', b);
    const cm = b && b.cinfo ? b.cinfo : {};
    check('T-262/T-266: старый rotors мигрирован, quality High + oversampling x2 -> profile HIGH / OSF x2',
      cm.initialized === 1 && cm.motors_pct === 65 && cm.props_pct === 65 &&
      cm.desc_motor_gain_permille === 650 && cm.desc_prop_gain_permille === 650 &&
      cm.quality_ui === 3 && cm.profile === 2 && cm.profile_target === 2 &&
      cm.block_frames === 256 && cm.os_factor === 2 && cm.os_setting === 1, cm);

    /* enabled=off: as_set_muted(1)/output_active=0, as_render не обязан вызываться, игра идёт.
     * Seed через addScriptToEvaluateOnNewDocument, чтобы beforeunload старой страницы
     * не перезаписал тестовый ключ. */
    const disabled = JSON.stringify({
      format_version: 1,
      audio: { enabled: false, master: 45, motors: 85, props: 70, wind: 30, beeps: 20,
        beep_profile: 'blheli_s', quality: 'medium', mute_unfocused: false }
    });
    const seed = await cdp.send('Page.addScriptToEvaluateOnNewDocument', {
      source: 'try { localStorage.setItem("fuckpv.audio.v1", ' + JSON.stringify(disabled) + '); } catch (e) {}'
    });
    await cdp.eval('window.__a.clearErrors()');
    await cdp.send('Page.reload');
    await sleep(300);
    try { await cdp.send('Page.removeScriptToEvaluateOnNewDocument', { identifier: seed.identifier }); } catch (e) {}
    w = await waitRunning(TIMEOUT_MS);
    await sleep(300);
    b = await bridge();
    noteScenario('disabled_audio', b);
    const jsd = b && b.js ? b.js : {};
    const cd = b && b.cinfo ? b.cinfo : {};
    check('enabled=off: звук отключён, as_set_muted(1), игра/кадры работают без JS-ошибок',
      !!(w && w.done && !w.error) && cd.enabled === 0 && cd.initialized === 1 &&
      cd.output_active === 0 && cd.muted === 1 && jsd.active === false &&
      (!b || !b.errors || b.errors.length === 0) && runtimeExceptions().length === 0,
      { enabled: cd.enabled, output: cd.output_active, muted: cd.muted, active: jsd.active,
        errors: b && b.errors, frames: b && b.frames });

    /* Выход/остановка: stop() закрывает AudioContext. */
    await cdp.eval('window.MTWebAppInstance.stop();');
    await sleep(200);
    const stopped = await bridge();
    check('stop(): AudioContext остановлен/закрыт',
      !!stopped && stopped.js && stopped.js.contextClosed === true &&
      (stopped.js.contextState === 'closed' || stopped.js.state === 'closed'),
      stopped && stopped.js && { closed: stopped.js.contextClosed, state: stopped.js.contextState });
  } catch (e) {
    report.fatalError = String(e && e.stack ? e.stack : e);
  }

  cleanup();
  const failed = checks.filter(c => !c.pass);
  report.summary = { total: checks.length, passed: checks.length - failed.length, failed: failed.length,
    verdict: failed.length === 0 && !report.fatalError ? 'PASS' : 'FAIL' };
  fs.writeFileSync(path.join(OUT, 'result.json'), JSON.stringify(report, null, 2));
  console.log('web_audio_e2e: ' + report.summary.verdict + ' ' + report.summary.passed + '/' + report.summary.total + ' checks');
  for (const c of failed) console.log('FAIL ' + c.name + ' ' + JSON.stringify(c.detail));
  if (report.fatalError) console.log('FATAL: ' + report.fatalError);
  process.exit(report.fatalError ? 2 : (failed.length === 0 ? 0 : 1));
}

main().catch(e => { console.error(e && e.stack ? e.stack : e); process.exit(2); });
