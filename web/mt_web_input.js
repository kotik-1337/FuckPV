/* mt_web_input.js — T-231: WebHID → Gamepad → клавиатура для platform_hid.
 *
 * Без npm-зависимостей; UMD (браузер: window.MTWebInput, Node: module.exports)
 * для tooling-тестов. Контракт с C-бэкендом (platform_hid_backend_web.c):
 *   takeReport(dstU8) -> длина (копирует 19-байтовый EdgeTX Classic отчёт в dst);
 *   fillKeys(dstU8)   -> 11 байт HID_KB_* (1 = нажата);
 *   deviceCount(), deviceInfo(i) — WebHID (backend 3) и Gamepad (backend 4);
 *   requestHid() — navigator.hid.requestDevice из DOM-жеста (кнопка HTML);
 *   keyboardAvailable() — true.
 * Приоритет: свежий WebHID-отчёт > Gamepad (преобразован в тот же отчёт 19 Б) >
 * клавиатура (fallback ядра platform_hid). Ошибки (нет navigator.hid, отказ
 * пользователя, нет secure context) сохраняются в lastError и не бросаются.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.MTWebInput = factory();
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var REPORT_LEN = 19;
  var AXIS_MAX = 2047;
  var GAMEPAD_PERIOD_MS = 8;
  var HID_FRESH_MS = 1000;
  var KEY_MAP = {
    KeyA: 0, KeyD: 1, KeyW: 2, KeyS: 3, KeyQ: 4, KeyE: 5,
    ShiftLeft: 6, ShiftRight: 6, ControlLeft: 7, ControlRight: 7,
    Digit1: 8, Digit2: 9, Digit3: 10
  };

  function nowMs() {
    if (typeof performance !== 'undefined' && performance && typeof performance.now === 'function') {
      return performance.now();
    }
    return Date.now();
  }

  function clamp(v, lo, hi) {
    if (!(v === v)) return 0;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
  }

  function axisToRaw(v, invert) {
    var n = clamp(Number(v) || 0, -1, 1);
    if (invert) n = -n;
    return Math.round((n * 0.5 + 0.5) * AXIS_MAX);
  }

  function createInput(env) {
    env = env || {};
    var win = env.window || (typeof window !== 'undefined' ? window : null);
    var nav = env.navigator || (typeof navigator !== 'undefined' ? navigator : null);
    var perf = env.performance || (typeof performance !== 'undefined' ? performance : null);

    var state = {
      keys: new Uint8Array(11),
      hidDevices: [],
      hidReport: null,
      hidTime: -1e9,
      hidReportId: 0,
      lastError: '',
      hidRequested: false,
      listener: null,
      hidBound: false
    };
    var lastGamepadReport = new Uint8Array(REPORT_LEN);
    var lastGamepadTime = -1e9;
    var hasGamepadReport = false;

    function now() {
      return perf && typeof perf.now === 'function' ? perf.now() : nowMs();
    }

    function setError(msg) {
      state.lastError = String(msg || '');
    }

    function attachKeyboard() {
      if (!win || typeof win.addEventListener !== 'function' || state.listener) return;
      state.listener = function (ev, down) {
        var t = ev && ev.target;
        if (t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.isContentEditable)) return;
        var idx = KEY_MAP[ev.code];
        if (idx === undefined) return;
        state.keys[idx] = down ? 1 : 0;
        if (down && (ev.code === 'Space' || ev.code === 'Tab')) {
          if (typeof ev.preventDefault === 'function') ev.preventDefault();
        }
      };
      win.addEventListener('keydown', function (ev) { state.listener(ev, true); });
      win.addEventListener('keyup', function (ev) { state.listener(ev, false); });
      win.addEventListener('blur', function () { state.keys.fill(0); });
    }

    function openHidDevice(dev) {
      if (!dev || state.hidDevices.indexOf(dev) >= 0) return;
      state.hidDevices.push(dev);
      if (typeof dev.addEventListener === 'function') {
        dev.addEventListener('inputreport', function (ev) {
          try {
            var data = ev && ev.data;
            if (!data) return;
            var len = data.byteLength !== undefined ? data.byteLength : (data.length || 0);
            if (len <= 0) return;
            var src = new Uint8Array(data.buffer || data, data.byteOffset || 0, len);
            var out = new Uint8Array(REPORT_LEN);
            out.set(src.subarray(0, Math.min(REPORT_LEN, src.length)));
            state.hidReport = out;
            state.hidTime = now();
            state.hidReportId = (ev.reportId | 0);
          } catch (e) { setError('hid report: ' + e); }
        });
        if (typeof dev.addEventListener === 'function') {
          dev.addEventListener('disconnect', function () {
            var i = state.hidDevices.indexOf(dev);
            if (i >= 0) state.hidDevices.splice(i, 1);
            state.hidReport = null;
            state.hidTime = -1e9;
          });
        }
      }
      try {
        var p = dev.open ? dev.open() : null;
        if (p && typeof p.catch === 'function') {
          p.catch(function (e) { setError('hid open: ' + e); });
        }
      } catch (e) { setError('hid open: ' + e); }
    }

    function bindHid() {
      if (state.hidBound || !nav || !nav.hid) return;
      state.hidBound = true;
      try {
        if (typeof nav.hid.getDevices === 'function') {
          nav.hid.getDevices().then(function (devs) {
            (devs || []).forEach(openHidDevice);
          }).catch(function (e) { setError('hid getDevices: ' + e); });
        }
        if (typeof nav.hid.addEventListener === 'function') {
          nav.hid.addEventListener('connect', function (ev) { if (ev && ev.device) openHidDevice(ev.device); });
          nav.hid.addEventListener('disconnect', function (ev) {
            if (!ev || !ev.device) return;
            var i = state.hidDevices.indexOf(ev.device);
            if (i >= 0) state.hidDevices.splice(i, 1);
          });
        }
      } catch (e) { setError('hid bind: ' + e); }
    }

    function requestHid() {
      if (!nav || !nav.hid || typeof nav.hid.requestDevice !== 'function') {
        setError('WebHID недоступен (нужен Chrome/Edge 110+ и HTTPS/localhost)');
        return -1;
      }
      try {
        state.hidRequested = true;
        var filters = [
          { usagePage: 0x01, usage: 0x04 },
          { usagePage: 0x01, usage: 0x05 },
          { usagePage: 0x01, usage: 0x06 },
          { usagePage: 0x01, usage: 0x02 }
        ];
        var p = nav.hid.requestDevice({ filters: filters });
        if (p && typeof p.then === 'function') {
          p.then(function (devs) {
            if (!devs || devs.length === 0) {
              setError('пульт не выбран');
              return;
            }
            devs.forEach(openHidDevice);
            setError('');
          }).catch(function (e) {
            setError('WebHID запрос отклонён: ' + (e && e.message ? e.message : e));
          });
        }
        return 0;
      } catch (e) {
        setError('WebHID ошибка: ' + e);
        return -2;
      }
    }

    function gamepadList() {
      if (!nav || typeof nav.getGamepads !== 'function') return [];
      try {
        var pads = nav.getGamepads() || [];
        var out = [];
        for (var i = 0; i < pads.length; i++) {
          if (pads[i] && pads[i].connected !== false) out.push(pads[i]);
        }
        return out;
      } catch (e) { setError('gamepad: ' + e); return []; }
    }

    function buildGamepadReport(pad) {
      var out = new Uint8Array(REPORT_LEN);
      var axes = pad.axes || [];
      var buttons = pad.buttons || [];
      /* EdgeTX Classic: 24 кнопки (3 Б) + 8 осей uint16 LE (0..2047).
       * Дефолтный профиль: ch0 roll=axis0, ch1 pitch=axis1, ch2 thr=axis2,
       * ch3 yaw=axis3. Mode 2: правый стик — roll/pitch, левый — yaw/gas. */
      var roll = axisToRaw(axes[2] !== undefined ? axes[2] : 0, false);
      var pitch = axisToRaw(axes[3] !== undefined ? axes[3] : 0, false);
      var yaw = axisToRaw(axes[0] !== undefined ? axes[0] : 0, false);
      var thrNorm = (axes[1] !== undefined ? axes[1] : 1);
      var thr = axisToRaw(clamp(-thrNorm, -1, 1), false); /* вверх = газ больше */
      var vals = [roll, pitch, thr, yaw, 1024, 1024, 1024, 1024];
      var btn = 0;
      for (var b = 0; b < 4 && b < buttons.length; b++) {
        var pressed = buttons[b] && (buttons[b].pressed || buttons[b].value > 0.5);
        if (pressed) btn |= (1 << b);
      }
      out[0] = btn & 0xFF;
      out[1] = (btn >> 8) & 0xFF;
      out[2] = (btn >> 16) & 0xFF;
      for (var i = 0; i < 8; i++) {
        var v = clamp(vals[i], 0, AXIS_MAX) | 0;
        out[3 + i * 2] = v & 0xFF;
        out[4 + i * 2] = (v >> 8) & 0xFF;
      }
      return out;
    }

    function connectedDevices() {
      var list = [];
      for (var i = 0; i < state.hidDevices.length; i++) {
        var d = state.hidDevices[i];
        list.push({
          vid: (d.vendorId | 0) || 0,
          pid: (d.productId | 0) || 0,
          backend: 3,
          usage_page: 1,
          usage: 5,
          report_len: REPORT_LEN,
          product: d.productName || 'WebHID Joystick',
          path: 'webhid://' + ((d.vendorId | 0).toString(16)) + ':' +
                ((d.productId | 0).toString(16)) + ':' + i
        });
      }
      var pads = gamepadList();
      for (var j = 0; j < pads.length; j++) {
        var p = pads[j];
        list.push({
          vid: (p.vendorId !== undefined ? p.vendorId : 0) || 0,
          pid: (p.productId !== undefined ? p.productId : 0) || 0,
          backend: 4,
          usage_page: 1,
          usage: 5,
          report_len: REPORT_LEN,
          product: p.id || 'Web Gamepad',
          path: 'gamepad://' + j + ':' + (p.index !== undefined ? p.index : j)
        });
      }
      return list;
    }

    function takeReport(dst) {
      if (!dst || dst.length === undefined) return 0;
      var t = now();
      /* 1. WebHID (приоритет). */
      if (state.hidReport && (t - state.hidTime) <= HID_FRESH_MS) {
        var n = Math.min(REPORT_LEN, dst.length, state.hidReport.length);
        dst.set(state.hidReport.subarray(0, n), 0);
        var saved = state.hidReport;
        state.hidReport = null;
        state.hidLast = saved;
        return n;
      }
      /* 2. Gamepad: преобразование в EdgeTX Classic, троттлинг 8 мс. */
      var pads = gamepadList();
      if (pads.length > 0) {
        if (!hasGamepadReport || (t - lastGamepadTime) >= GAMEPAD_PERIOD_MS) {
          lastGamepadReport = buildGamepadReport(pads[0]);
          lastGamepadTime = t;
          hasGamepadReport = true;
        }
        var gn = Math.min(REPORT_LEN, dst.length);
        dst.set(lastGamepadReport.subarray(0, gn), 0);
        return gn;
      }
      return 0;
    }

    function fillKeys(dst) {
      if (!dst) return;
      var n = Math.min(11, dst.length);
      for (var i = 0; i < n; i++) dst[i] = state.keys[i] ? 1 : 0;
    }

    function init() {
      attachKeyboard();
      bindHid();
      return true;
    }

    function status() {
      var devs = connectedDevices();
      return {
        keyboard: true,
        hidSupported: !!(nav && nav.hid && typeof nav.hid.requestDevice === 'function'),
        gamepadSupported: !!(nav && typeof nav.getGamepads === 'function'),
        hidRequested: state.hidRequested,
        hidDevices: state.hidDevices.length,
        devices: devs.length,
        lastError: state.lastError
      };
    }

    init();

    return {
      init: init,
      requestHid: requestHid,
      takeReport: takeReport,
      fillKeys: fillKeys,
      deviceCount: function () { return connectedDevices().length; },
      deviceInfo: function (idx) { return connectedDevices()[idx | 0] || null; },
      keyboardAvailable: function () { return true; },
      status: status,
      _buildGamepadReport: buildGamepadReport,
      _setError: setError,
      _state: state
    };
  }

  var api = createInput();
  api.create = createInput;
  api.REPORT_LEN = REPORT_LEN;
  return api;
});
