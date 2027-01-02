/* web_runtime_test.js — T-231: Node-тесты JS-модулей браузерного рантайма.
 * Без npm. Проверяет WebHID/Gamepad/клавиатуру (mt_web_input.js), localStorage
 * адаптер (mt_web_storage.js), контракт HTML-оболочки и C ABI приложения.
 */
'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');

let checks = 0;
function check(cond, msg) {
  checks++;
  if (!cond) throw new Error('FAIL: ' + msg);
}

const inputPath = process.argv[2];
const storagePath = process.argv[3];
const appPath = process.argv[4];
const shellPath = process.argv[5];

function loadModule(file) {
  return require(path.resolve(file));
}

/* ---------------- mt_web_input.js ---------------- */
const inputMod = loadModule(inputPath);
check(typeof inputMod.create === 'function', 'input: create()');
check(typeof inputMod.takeReport === 'function', 'input: takeReport экспортирован');
check(inputMod.REPORT_LEN === 19, 'input: REPORT_LEN == 19');

/* ---------------- mt_web_storage.js ---------------- */
const storageMod = loadModule(storagePath);
check(typeof storageMod.create === 'function', 'storage: create()');
check(typeof storageMod.getItem === 'function' && typeof storageMod.setItem === 'function',
      'storage: getItem/setItem');
check(typeof storageMod.readCString === 'function' && typeof storageMod.writeCString === 'function',
      'storage: readCString/writeCString');

/* ---------------- app.js / shell контракт ---------------- */
const appText = fs.readFileSync(appPath, 'utf8');
for (const tok of ['_mt_web_runtime_init', '_mt_web_runtime_start', '_mt_web_frame',
                   '_mt_web_asset_submit', '_mt_web_get_status', '_mt_web_last_error',
                   '_mt_web_request_hid', '_mt_web_settings_save', 'loadLevelFromUrl',
                   'requestAnimationFrame', 'motors_pct', 'props_pct', 'os_factor']) {
  check(appText.indexOf(tok) >= 0, 'app.js содержит ' + tok);
}
const shell = fs.readFileSync(shellPath, 'utf8');
for (const tok of ['mt_web_bridge.js', 'mt_web_input.js', 'mt_web_storage.js',
                   'mt_web_app.js', 'canvas', '{{{ SCRIPT }}}',
                   'MTWebStart', 'WebHID', 'WebGL1']) {
  check(shell.indexOf(tok) >= 0, 'shell содержит ' + tok);
}
/* T-248 / D-4, D-5: контракт статуса (struct_size == 60) и пауза/выход. */
check(/i32\[0\]\s*=\s*60\b/.test(appText), 'app.js: struct_size статуса == 60 (D-4)');
check(!/i32\[0\]\s*=\s*64\b/.test(appText), 'app.js: нет struct_size == 64 (D-4)');
for (const tok of ['pause', 'resume', 'exit', 'KeyP', 'Escape', 'isPaused']) {
  check(appText.indexOf(tok) >= 0, 'app.js содержит ' + tok + ' (D-5)');
}

async function main() {
  // 1) Нет navigator.hid/getGamepads: requestHid -> -1, deviceCount 0, ошибка записана.
  {
    const inp = inputMod.create({ navigator: {}, window: null });
    check(inp.requestHid() === -1, 'input: requestHid без WebHID -> -1');
    check(inp.status().lastError.length > 0, 'input: ошибка WebHID записана');
    check(inp.deviceCount() === 0, 'input: нет устройств');
    check(inp.keyboardAvailable() === true, 'input: клавиатура доступна как fallback');
    const dst = new Uint8Array(32);
    check(inp.takeReport(dst) === 0, 'input: пустой отчёт без источников');
  }

  // 2) WebHID: inputreport 19 Б отдаётся в takeReport; запрос из DOM-жеста.
  let hidListeners = {};
  let opened = 0;
  let requested = 0;
  const fakeDevice = {
    vendorId: 0x1209, productId: 0x4f54, productName: 'Radiomaster Pocket',
    addEventListener: function (ev, cb) { hidListeners[ev] = cb; },
    open: function () { opened++; return Promise.resolve(); }
  };
  const fakeNav = {
    hid: {
      getDevices: function () { return Promise.resolve([]); },
      addEventListener: function () {},
      requestDevice: function () { requested++; return Promise.resolve([fakeDevice]); }
    },
    getGamepads: function () { return []; }
  };
  {
    const inp = inputMod.create({ navigator: fakeNav, window: null });
    check(inp.requestHid() === 0, 'input: requestHid -> 0 при доступном navigator.hid');
    await Promise.resolve();
    await Promise.resolve();
    check(inp.deviceCount() === 1, 'input: WebHID устройство появилось');
    const info = inp.deviceInfo(0);
    check(info.backend === 3 && info.vid === 0x1209 && info.pid === 0x4f54,
          'input: deviceInfo WebHID (backend=3)');
    check(opened === 1, 'input: устройство открыто');
    check(typeof hidListeners.inputreport === 'function', 'input: подписан inputreport');
    const d = new Uint8Array(19);
    for (let i = 0; i < 19; i++) d[i] = i + 1;
    hidListeners.inputreport({ data: d.buffer, reportId: 0 });
    const dst = new Uint8Array(19);
    check(inp.takeReport(dst) === 19, 'input: takeReport вернул 19 Б');
    check(dst[0] === 1 && dst[18] === 19, 'input: байты отчёта скопированы');
    const dst2 = new Uint8Array(19);
    check(inp.takeReport(dst2) === 0, 'input: HID-отчёт не дублируется');
    check(requested === 1, 'input: requestDevice вызван один раз');
  }

  // 2a) T-250: sticky WebHID — при открытом WebHID Gamepad не подменяет
  //     источник между отчётами (частая полётная выборка 1 кГц), после
  //     disconnect — Gamepad fallback.
  {
    const lsH = {};
    const devH = {
      vendorId: 0x1209, productId: 0x4f54, productName: 'Radiomaster Pocket (sticky)',
      addEventListener: function (ev, cb) { lsH[ev] = cb; },
      open: function () { return Promise.resolve(); }
    };
    const pad = {
      index: 0, id: 'Conflicting Pad', connected: true,
      axes: [0.9, -0.9, 0.9, -0.9, 0, 0, 0, 0],
      buttons: [{ pressed: false, value: 0 }, { pressed: false, value: 0 }]
    };
    const navMix = {
      hid: {
        getDevices: function () { return Promise.resolve([]); },
        addEventListener: function () {},
        requestDevice: function () { return Promise.resolve([devH]); }
      },
      getGamepads: function () { return [pad]; }
    };
    const inp = inputMod.create({ navigator: navMix, window: null });
    inp.requestHid();
    await Promise.resolve();
    await Promise.resolve();
    check(inp.deviceCount() === 2, 'priority: WebHID и Gamepad перечислены');
    const hidRaw = new Uint8Array(19);
    for (let i = 0; i < 19; i++) hidRaw[i] = 0xA0 + i;
    lsH.inputreport({ data: hidRaw.buffer, reportId: 0 });
    const d1 = new Uint8Array(19);
    check(inp.takeReport(d1) === 19 && d1[0] === 0xA0 && d1[18] === 0xB2,
          'priority: свежий WebHID отчёт отдан');
    const d2 = new Uint8Array(19);
    check(inp.takeReport(d2) === 0,
          'priority: между отчётами WebHID не подменяется Gamepad');
    lsH.inputreport({ data: hidRaw.buffer, reportId: 0 });
    const d3 = new Uint8Array(19);
    check(inp.takeReport(d3) === 19 && d3[0] === 0xA0,
          'priority: следующий WebHID отчёт отдан');
    lsH.disconnect({ device: devH });
    const d4 = new Uint8Array(19);
    check(inp.takeReport(d4) === 19,
          'priority: после disconnect WebHID — Gamepad fallback');
    const btn = d4[0] | (d4[1] << 8) | (d4[2] << 16);
    check(btn === 0, 'priority: Gamepad-отчёт имеет свою кнопочную маску');
  }

  // 2b) T-250: реальный дескриптор Radiomaster Pocket (WebHID combined usages,
  //     reportId=0, 24 кнопки + 8 осей 16 бит) → 19-байтовый EdgeTX Classic.
  {
    const pocketItems = [
      { usageMinimum: 589825, usageMaximum: 589848, reportSize: 1, reportCount: 24,
        logicalMinimum: 0, logicalMaximum: 1, isConstant: false }
    ];
    for (let i = 0; i < 8; i++) {
      pocketItems.push({
        usages: [65584 + i], reportSize: 16, reportCount: 1,
        logicalMinimum: 0, logicalMaximum: 2047, isConstant: false
      });
    }
    const pocketDev = {
      vendorId: 0x1209, productId: 0x4f54, productName: 'Radiomaster Pocket',
      collections: [{
        usagePage: 1, usage: 5,
        inputReports: [{ reportId: 0, items: pocketItems }]
      }]
    };
    const desc = inputMod._parseDescriptor(pocketDev);
    check(desc && desc[0] && desc[0].fields.length >= 9, 'descriptor: Pocket распознан');
    const raw = new Uint8Array([
      0x00, 0x00, 0x00, 0xff, 0x03, 0x00, 0x04, 0x57, 0x00, 0xfe,
      0x03, 0xff, 0x07, 0x00, 0x00, 0x00, 0x00, 0xff, 0x07
    ]);
    const norm = inputMod._normalizeReport({ descriptor: desc }, raw, 0);
    check(norm && norm.length === 19, 'descriptor: normalizeReport 19 Б');
    for (let i = 0; i < 19; i++) {
      check(norm[i] === raw[i], 'descriptor: байт ' + i + ' совпадает с raw');
    }
    const raw2 = new Uint8Array([
      0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x04, 0x00, 0x04, 0x00,
      0x04, 0x00, 0x00, 0xff, 0x07, 0xff, 0x07, 0x00, 0x00
    ]);
    const norm2 = inputMod._normalizeReport({ descriptor: desc }, raw2, 0);
    for (let i = 0; i < 19; i++) {
      check(norm2[i] === raw2[i], 'descriptor: переключатели байт ' + i);
    }
    // Интеграция: inputreport → takeReport через открытый fake WebHID.
    const ls = {};
    const dev = Object.assign({}, pocketDev, {
      addEventListener: function (ev, cb) { ls[ev] = cb; },
      open: function () { return Promise.resolve(); }
    });
    const navP = {
      hid: {
        getDevices: function () { return Promise.resolve([]); },
        addEventListener: function () {},
        requestDevice: function () { return Promise.resolve([dev]); }
      },
      getGamepads: function () { return []; }
    };
    const inpP = inputMod.create({ navigator: navP, window: null });
    inpP.requestHid();
    await Promise.resolve();
    await Promise.resolve();
    ls.inputreport({ data: raw.buffer, reportId: 0 });
    const dstP = new Uint8Array(19);
    check(inpP.takeReport(dstP) === 19, 'descriptor: Pocket takeReport 19');
    for (let i = 0; i < 19; i++) check(dstP[i] === raw[i], 'descriptor: Pocket takeReport байт ' + i);
  }

  // 2c) Синтетические универсальные раскладки WebHID.
  {
    const mkNav = function (dev) {
      return {
        hid: {
          getDevices: function () { return Promise.resolve([]); },
          addEventListener: function () {},
          requestDevice: function () { return Promise.resolve([dev]); }
        },
        getGamepads: function () { return []; }
      };
    };

    // (a) reportId=1, 16 кнопок (page 9 plain usages), 8 signed 16-bit осей.
    {
      const dev = {
        collections: [{
          usagePage: 1, usage: 4,
          inputReports: [{
            reportId: 1,
            items: [
              { usagePage: 9, usages: [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16],
                reportSize: 1, reportCount: 16, logicalMinimum: 0, logicalMaximum: 1 },
              { usagePage: 1, usages: [0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37],
                reportSize: 16, reportCount: 8, logicalMinimum: -32768, logicalMaximum: 32767 }
            ]
          }]
        }]
      };
      const d = inputMod._parseDescriptor(dev);
      check(d && d[1] && d[1].fields.length === 9, 'synthetic: reportId=1 16 btn + 8 axes');
      const buf = new ArrayBuffer(18);
      const dv = new DataView(buf);
      dv.setUint8(0, 0x01);
      dv.setUint8(1, 0x80); /* кнопки 0 и 15 */
      const axes = [-32768, 32767, 0, 16384, -16384, 32767, -32768, 0];
      for (let i = 0; i < 8; i++) dv.setInt16(2 + i * 2, axes[i], true);
      const out = inputMod._normalizeReport({ descriptor: d }, new Uint8Array(buf), 1);
      check(out[0] === 0x01 && out[1] === 0x80 && out[2] === 0x00, 'synthetic: кнопки 0/15');
      const ax = function (i) { return out[3 + i * 2] | (out[4 + i * 2] << 8); };
      check(ax(0) === 0 && ax(1) === 2047, 'synthetic: signed min/max -> 0/2047');
      check(ax(2) === 1024, 'synthetic: signed center -> 1024');
      check(ax(3) > 1530 && ax(3) < 1540, 'synthetic: signed 16384 ~ 1536');
      check(ax(4) > 508 && ax(4) < 516, 'synthetic: signed -16384 ~ 512');
    }

    // (b) 4 оси 8-бит, 8 кнопок, constant-паддинг 8 бит, reportId=5.
    {
      const dev = {
        collections: [{
          usagePage: 1, usage: 5,
          inputReports: [{
            reportId: 5,
            items: [
              { reportSize: 8, reportCount: 1, isConstant: true },
              { usageMinimum: 589825, usageMaximum: 589832, reportSize: 1, reportCount: 8,
                logicalMinimum: 0, logicalMaximum: 1 },
              { usages: [65584, 65585, 65586, 65587], reportSize: 8, reportCount: 4,
                logicalMinimum: 0, logicalMaximum: 255 }
            ]
          }]
        }]
      };
      const d = inputMod._parseDescriptor(dev);
      check(d && d[5] && d[5].fields.length === 5, 'synthetic: reportId=5 4 оси 8-бит');
      const bytes = new Uint8Array(6);
      bytes[0] = 0xaa; /* constant */
      bytes[1] = 0x05; /* кнопки 0 и 2 */
      bytes[2] = 0xff; bytes[3] = 0x00; bytes[4] = 0x01; bytes[5] = 0x80;
      const out = inputMod._normalizeReport({ descriptor: d }, bytes, 5);
      check(out[0] === 0x05 && out[1] === 0 && out[2] === 0, 'synthetic: кнопки 8');
      const ax = function (i) { return out[3 + i * 2] | (out[4 + i * 2] << 8); };
      check(ax(0) === 2047 && ax(1) === 0, 'synthetic: 8-bit 255/0 -> 2047/0');
      check(ax(2) === Math.round((1 / 255) * 2047), 'synthetic: 8-bit 1');
      check(ax(3) === Math.round((128 / 255) * 2047), 'synthetic: 8-bit 128');
      check(ax(4) === 1024 && ax(7) === 1024, 'synthetic: отсутствующие оси нейтраль');
    }

    // (c) Вложенные коллекции: page наследуется (9 -> кнопки, 1 -> оси), plain usages.
    {
      const dev = {
        collections: [{
          usagePage: 1, usage: 5,
          inputReports: [{ reportId: 0, items: [] }],
          children: [
            {
              usagePage: 9, usage: 1,
              inputReports: [{
                reportId: 0,
                items: [{ usages: [1,2,3,4,5,6,7,8], reportSize: 1, reportCount: 8,
                          logicalMinimum: 0, logicalMaximum: 1 }]
              }]
            },
            {
              usagePage: 1, usage: 1,
              inputReports: [{
                reportId: 0,
                items: [{ usages: [0x30,0x31], reportSize: 16, reportCount: 2,
                          logicalMinimum: 0, logicalMaximum: 2047,
                          usagePage: 1 }]
              }]
            }
          ]
        }]
      };
      const d = inputMod._parseDescriptor(dev);
      check(d && d[0] && d[0].fields.length === 3, 'synthetic: вложенные коллекции');
      const bytes = new Uint8Array(5);
      bytes[0] = 0x0a; /* кнопки 1 и 3 */
      bytes[1] = 0x00; bytes[2] = 0x04; /* ось0 = 1024 */
      bytes[3] = 0xff; bytes[4] = 0x07; /* ось1 = 2047 */
      const out = inputMod._normalizeReport({ descriptor: d }, bytes, 0);
      check(out[0] === 0x0a, 'synthetic: nested кнопки на битах 0..7');
      const ax = function (i) { return out[3 + i * 2] | (out[4 + i * 2] << 8); };
      check(ax(0) === 1024 && ax(1) === 2047, 'synthetic: nested оси после кнопок (offset 8)');
    }

    // (d) Нераспознанный/нестандартный дескриптор → raw fallback 19 Б.
    {
      const descBad = inputMod._parseDescriptor({
        collections: [{ usagePage: 0xff00, usage: 1, inputReports: [{
          reportId: 0, items: [{ usages: [0x30], reportSize: 16, reportCount: 1 }]
        }] }]
      });
      check(descBad === null, 'synthetic: нестандартный дескриптор -> null');
      const raw = new Uint8Array(19);
      for (let i = 0; i < 19; i++) raw[i] = i + 1;
      const out = inputMod._normalizeReport({ descriptor: null }, raw, 0);
      for (let i = 0; i < 19; i++) check(out[i] === raw[i], 'synthetic: raw fallback байт ' + i);
    }
  }

  // 3) Gamepad: преобразование в EdgeTX Classic (19 Б, оси uint16 LE 0..2047).
  {
    const pad = {
      index: 0, id: 'Fake Pad', connected: true, vendorId: 0x045e, productId: 0x028e,
      axes: [0.5, -1, 1, 0, 0, 0, 0, 0],
      buttons: [{ pressed: true, value: 1 }, { pressed: false, value: 0 },
                { pressed: false, value: 0 }, { pressed: false, value: 0 }]
    };
    const nav = { getGamepads: function () { return [pad]; } };
    const inp = inputMod.create({ navigator: nav, window: null });
    check(inp.deviceCount() === 1, 'input: gamepad найден');
    const info = inp.deviceInfo(0);
    check(info.backend === 4 && info.vid === 0x045e && info.pid === 0x028e,
          'input: deviceInfo Gamepad (backend=4)');
    const dst = new Uint8Array(19);
    check(inp.takeReport(dst) === 19, 'input: gamepad отчёт 19 Б');
    const btn = dst[0] | (dst[1] << 8) | (dst[2] << 16);
    check((btn & 1) === 1, 'input: кнопка 0 (ARM) в бите 0');
    const axis = function (i) { return dst[3 + i * 2] | (dst[4 + i * 2] << 8); };
    check(axis(0) === 2047, 'input: roll (right X) = 2047');
    check(axis(1) === 1024, 'input: pitch (right Y) = 1024');
    check(axis(2) === 2047, 'input: throttle (left Y up) = 2047');
    check(axis(3) === 1535, 'input: yaw (left X) = 1535');
    for (let i = 0; i < 8; i++) check(axis(i) >= 0 && axis(i) <= 2047, 'input: ось в 0..2047');
  }

  // 4) Клавиатура: fillKeys отдаёт 11 байт в dst (маску HID_KB_*).
  {
    const listeners = {};
    const fakeWin = {
      addEventListener: function (ev, cb) { listeners[ev] = cb; }
    };
    const inp = inputMod.create({ navigator: {}, window: fakeWin });
    check(typeof listeners.keydown === 'function', 'input: keydown подписан');
    listeners.keydown({ code: 'KeyW', target: { tagName: 'BODY' }, preventDefault: function () {} });
    listeners.keydown({ code: 'Digit1', target: { tagName: 'BODY' }, preventDefault: function () {} });
    const keys = new Uint8Array(11);
    inp.fillKeys(keys);
    check(keys[2] === 1, 'input: W -> PITCH_FWD');
    check(keys[8] === 1, 'input: 1 -> SW1');
    listeners.keyup({ code: 'KeyW', target: { tagName: 'BODY' }, preventDefault: function () {} });
    inp.fillKeys(keys);
    check(keys[2] === 0, 'input: keyup снимает W');
  }

  // 5) Storage: fallback в память без localStorage; UTF-8 в памяти WASM.
  {
    const st = storageMod.create({ localStorage: null });
    check(st.setItem('fuckpv.ui.v1', '{"format_version":1}') === true, 'storage: setItem (memory)');
    check(st.getItem('fuckpv.ui.v1') === '{"format_version":1}', 'storage: getItem (memory)');
    check(st.getItem('missing') === null, 'storage: отсутствующий ключ null');
    check(st.setItem('k', 'x'.repeat(70000)) === false, 'storage: лимит размера значения');
    const heap = new Uint8Array(128);
    const n = st.writeCString(heap, 8, 64, 'привет');
    check(n > 0 && heap[8] !== 0 && heap[8 + n] === 0, 'storage: writeCString UTF-8 + NUL');
    check(st.readCString(heap, 8) === 'привет', 'storage: readCString UTF-8');
  }
  // 6) Storage: localStorage с исключением квоты -> setItem false, ошибка без throw.
  {
    const broken = {
      getItem: function () { return null; },
      setItem: function () { throw new Error('QuotaExceededError'); },
      removeItem: function () {}
    };
    const st = storageMod.create({ localStorage: broken });
    check(st.hasLocalStorage() === true, 'storage: localStorage определён');
    check(st.setItem('fuckpv.ui.v1', '{}') === false, 'storage: ошибка квоты -> false');
    check(st.lastError().length > 0, 'storage: ошибка квоты записана');
  }
  // 7) Storage: рабочий localStorage.
  {
    const map = {};
    const ls = {
      getItem: function (k) { return Object.prototype.hasOwnProperty.call(map, k) ? map[k] : null; },
      setItem: function (k, v) { map[k] = String(v); },
      removeItem: function (k) { delete map[k]; }
    };
    const st = storageMod.create({ localStorage: ls });
    check(st.setItem('fuckpv.graphics.v1', '{"format_version":1}') === true,
          'storage: localStorage setItem');
    check(st.getItem('fuckpv.graphics.v1') === '{"format_version":1}',
          'storage: localStorage getItem');
    check(st.removeItem('fuckpv.graphics.v1') === true && st.getItem('fuckpv.graphics.v1') === null,
          'storage: localStorage removeItem');
    // T-001: ключ fuckpv.esc.v1 (settings_esc.json v1) — round-trip через адаптер.
    const escJson = '{"$schema":"urn:fuckpv:schema:settings_esc:v1","format_version":1,' +
      '"firmware":"bluejay","fw_revision":"0.21","layout_revision":208,' +
      '"defaults":{"startup_power_min":33}}';
    check(st.setItem('fuckpv.esc.v1', escJson) === true, 'storage: esc key setItem');
    check(st.getItem('fuckpv.esc.v1') === escJson, 'storage: esc key getItem round-trip');
    check(st.getItem('fuckpv.audio.v1') === null && st.getItem('fuckpv.ui.v1') === null,
          'storage: esc key независим от других ключей');
    check(st.removeItem('fuckpv.esc.v1') === true && st.getItem('fuckpv.esc.v1') === null,
          'storage: esc key removeItem');
  }

  // 8) T-248: app lifecycle (struct_size 60, pause/resume/exit по P/Escape).
  {
    require(path.resolve(appPath));
    const appFactory = globalThis.MTWebApp;
    check(appFactory && typeof appFactory.create === 'function', 'app: MTWebApp.create');
    const saved = {
      MTWeb: globalThis.MTWeb,
      MTWebInput: globalThis.MTWebInput,
      MTWebStorage: globalThis.MTWebStorage,
      fetch: globalThis.fetch,
      raf: globalThis.requestAnimationFrame,
      caf: globalThis.cancelAnimationFrame
    };
    try {
      globalThis.MTWeb = {
        initModule: function () { return true; },
        loadLevelFromUrl: async function () {
          return { ok: true, name: 'Test', tri_count: 1, vertex_count: 1, image_bytes: 1 };
        }
      };
      globalThis.MTWebInput = { init: function () {} };
      globalThis.MTWebStorage = {};
      globalThis.fetch = async function () { throw new Error('offline'); };
      let rafCb = null;
      globalThis.requestAnimationFrame = function (cb) { rafCb = cb; return 1; };
      globalThis.cancelAnimationFrame = function () { rafCb = null; };

      const heap = new Uint8Array(2048);
      let nextPtr = 64;
      let statusStructSize = 0;
      let statusCalls = 0;
      let frameCalls = 0;
      const mod = {
        HEAPU8: heap,
        _malloc: function (n) { const p = nextPtr; nextPtr += Math.max(n, 32); return p; },
        _free: function () {},
        _mt_web_runtime_init: function () { return 0; },
        _mt_web_runtime_start: function () { return 0; },
        _mt_web_frame: function () { frameCalls++; return 0; },
        _mt_web_get_status: function (ptr) {
          statusStructSize = new Int32Array(heap.buffer, ptr, 1)[0];
          statusCalls++;
          return statusStructSize === 60 ? 0 : -1;
        },
        _mt_web_last_error: function () { return 0; },
        _mt_web_settings_load: function () { return 0; },
        _mt_web_settings_save: function () { return 0; },
        _mt_web_preset_submit: function () { return 0; },
        _mt_web_asset_submit: function () { return 0; },
        _mt_web_assets_apply: function () { return 0; }
      };
      const els = {
        status: { textContent: '' },
        log: { value: '' },
        error: { textContent: '', style: { display: 'none' } },
        canvas: { width: 1280, height: 720 }
      };
      const app = appFactory.create(mod, {
        statusEl: els.status, logEl: els.log, errorEl: els.error, canvas: els.canvas
      });
      const ok = await app.start(mod);
      check(ok === true, 'app: start с фейковым module');
      check(statusCalls > 0 && statusStructSize === 60,
            'app: _mt_web_get_status вызывается со struct_size 60 (D-4)');
      check(app.isRunning() === true && app.isPaused() === false, 'app: running после старта');
      check(rafCb !== null, 'app: rAF запланирован');
      let cb = rafCb;
      rafCb = null;
      cb(16);
      check(frameCalls === 1, 'app: кадр выполнен');
      const ev = function (code, key) {
        return { code: code, key: key, target: { tagName: 'BODY' }, preventDefault: function () {} };
      };
      app.handleKey(ev('KeyP', 'p'));
      check(app.isPaused() === true && app.isRunning() === true, 'app: P ставит паузу (D-5)');
      check(rafCb === null, 'app: rAF остановлен на паузе');
      app.handleKey(ev('KeyP', 'p'));
      check(app.isPaused() === false && rafCb !== null, 'app: P снимает паузу (D-5)');
      app.handleKey(ev('Escape', 'Escape'));
      check(app.isRunning() === false, 'app: Escape завершает полёт (D-5)');
      check(els.status.textContent.indexOf('Выход') >= 0, 'app: статус выхода показан');
    } finally {
      globalThis.MTWeb = saved.MTWeb;
      globalThis.MTWebInput = saved.MTWebInput;
      globalThis.MTWebStorage = saved.MTWebStorage;
      globalThis.fetch = saved.fetch;
      globalThis.requestAnimationFrame = saved.raf;
      globalThis.cancelAnimationFrame = saved.caf;
    }
  }

  console.log('web_runtime_test: PASS checks=' + checks);
}

main().catch(function (e) {
  console.error(e && e.stack ? e.stack : String(e));
  process.exit(1);
});
