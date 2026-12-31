/* mt_web_input.js — T-231/T-250: WebHID → Gamepad → клавиатура для platform_hid.
 *
 * Без npm-зависимостей; UMD (браузер: window.MTWebInput, Node: module.exports)
 * для tooling-тестов. Контракт с C-бэкендом (platform_hid_backend_web.c):
 *   takeReport(dstU8) -> длина нормализованного EdgeTX Classic отчёта (19 Б);
 *   fillKeys(dstU8)   -> 11 байт HID_KB_* (1 = нажата);
 *   deviceCount(), deviceInfo(i) — только реально открытые WebHID (backend 3) и Gamepad (backend 4);
 *   requestHid() — navigator.hid.requestDevice из DOM-жеста (кнопка HTML);
 *   keyboardAvailable() — true.
 *
 * T-250: реальный путь WebHID — разбор collections/inputReports (usage page 1
 * Generic Desktop 0x30..0x37, page 9 buttons) и нормализация каждого inputreport
 * в 19-байтовый EdgeTX Classic (24 кнопки + 8 осей uint16 0..2047). Без
 * дескриптора — raw 19-байтовый отчёт. Устройство считается подключённым только
 * после успешного open() и свежих отчётов; потеря устройства (disconnect)
 * снимает устройство и даёт понятную ошибку.
 *
 * Захват клавиатуры (T-250): canvas с tabindex=0; клик/фокус canvas включает
 * захват, keydown/keyup обрабатываются на window только при захвате (или без
 * canvas — Node-тесты), preventDefault для игровых/UI клавиш, blur/потеря фокуса
 * очищают нажатия. Pointer Lock не используется.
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
  var HID_FRESH_MS = 250;
  var KEY_MAP = {
    KeyA: 0, KeyD: 1, KeyW: 2, KeyS: 3, KeyQ: 4, KeyE: 5,
    ShiftLeft: 6, ShiftRight: 6, ControlLeft: 7, ControlRight: 7,
    Digit1: 8, Digit2: 9, Digit3: 10
  };
  /* Клавиши, для которых захват canvas подавляет действие браузера. */
  var PREVENT_CODES = {
    KeyA: 1, KeyD: 1, KeyW: 1, KeyS: 1, KeyQ: 1, KeyE: 1,
    ShiftLeft: 1, ShiftRight: 1, ControlLeft: 1, ControlRight: 1,
    Digit1: 1, Digit2: 1, Digit3: 1, Space: 1,
    ArrowUp: 1, ArrowDown: 1, ArrowLeft: 1, ArrowRight: 1,
    Enter: 1, Escape: 1, Tab: 1, Backspace: 1, Delete: 1,
    PageUp: 1, PageDown: 1, KeyP: 1, KeyR: 1, KeyO: 1, KeyL: 1, F3: 1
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

  function usageValue(u) {
    if (typeof u === 'number') return (u >>> 0);
    if (u && typeof u === 'object') {
      if (typeof u.usage === 'number') return (u.usage >>> 0);
      if (typeof u.value === 'number') return (u.value >>> 0);
      if (typeof u.usagePage === 'number' && typeof u.id === 'number') {
        return ((((u.usagePage | 0) & 0xFFFF) << 16) | ((u.id | 0) & 0xFFFF)) >>> 0;
      }
    }
    if (typeof u === 'string') {
      var m = /0x([0-9a-fA-F]+)/.exec(u);
      if (m) return parseInt(m[1], 16) >>> 0;
    }
    return -1;
  }

  function usagePageOf(v) {
    if (typeof v === 'number') return v & 0xFFFF;
    if (typeof v === 'string') {
      var m = /0x([0-9a-fA-F]+)/.exec(v);
      if (m) return parseInt(m[1], 16) & 0xFFFF;
    }
    if (v && typeof v === 'object') {
      if (typeof v.usagePage === 'number') return v.usagePage & 0xFFFF;
      if (typeof v.value === 'number') return v.value & 0xFFFF;
    }
    return 0;
  }

  /* WebHID отдаёт usage как 32-битное (page<<16)|usage; plain usage наследует
   * usage page элемента/коллекции. */
  function splitUsage(raw, inheritedPage) {
    var v = usageValue(raw);
    if (v < 0) return { page: inheritedPage | 0, usage: -1, combined: false };
    v = v >>> 0;
    if (v > 0xFFFF) {
      return { page: (v >>> 16) & 0xFFFF, usage: v & 0xFFFF, combined: true };
    }
    return { page: inheritedPage | 0, usage: v & 0xFFFF, combined: false };
  }

  function parseDescriptor(device) {
    var reports = {};
    var reportOffsets = {};
    var found = false;
    function itemPage(item, inheritedPage) {
      if (item && item.usagePage !== undefined && item.usagePage !== null) {
        var p = usagePageOf(item.usagePage);
        if (p) return p;
      }
      return inheritedPage | 0;
    }
    function walk(collections, inheritedPage) {
      if (!collections) return;
      for (var ci = 0; ci < collections.length; ci++) {
        var col = collections[ci];
        if (!col) continue;
        var colPage = usagePageOf(col.usagePage);
        if (!colPage) {
          var cu = splitUsage(col.usage, 0);
          if (cu.combined) colPage = cu.page;
          else colPage = inheritedPage | 0;
        }
        var inReports = col.inputReports || [];
        for (var ri = 0; ri < inReports.length; ri++) {
          var rep = inReports[ri];
          if (!rep) continue;
          var reportId = (rep.reportId | 0);
          if (reportOffsets[reportId] === undefined) reportOffsets[reportId] = 0;
          var bitOffset = reportOffsets[reportId];
          var fields = [];
          var items = rep.items || [];
          for (var ii = 0; ii < items.length; ii++) {
            var item = items[ii];
            if (!item) continue;
            var rsize = item.reportSize | 0;
            var rcount = item.reportCount | 0;
            if (rsize <= 0 || rcount <= 0) continue;
            var totalBits = rsize * rcount;
            if (!item.isConstant) {
              var page = itemPage(item, colPage);
              var usages = item.usages || [];
              var umin = (item.usageMinimum !== undefined && item.usageMinimum !== null)
                ? splitUsage(item.usageMinimum, page) : null;
              var umax = (item.usageMaximum !== undefined && item.usageMaximum !== null)
                ? splitUsage(item.usageMaximum, page) : null;
              if (umin && umin.combined && umin.page) page = umin.page;
              else if (umax && umax.combined && umax.page) page = umax.page;
              var lmin = item.logicalMinimum !== undefined ? (item.logicalMinimum | 0) : 0;
              var lmax;
              if (item.logicalMaximum !== undefined) {
                lmax = item.logicalMaximum | 0;
              } else if (rsize > 0 && rsize < 32) {
                lmax = Math.pow(2, rsize) - 1;
              } else {
                lmax = 0x7fffffff;
              }
              var btnBits = [];
              var axes = [];
              for (var k = 0; k < rcount; k++) {
                var su = null;
                if (usages.length > k) {
                  su = splitUsage(usages[k], page);
                } else if (usages.length === 1) {
                  su = splitUsage(usages[0], page);
                } else if (umin && umax && umin.usage >= 0 && umax.usage >= umin.usage) {
                  var ru = umin.usage + k;
                  if (!(k > 0 && ru > umax.usage)) {
                    var rp = umin.combined ? umin.page : (umax.combined ? umax.page : page);
                    if (!rp) rp = page;
                    su = { page: rp, usage: ru, combined: true };
                  }
                } else if (usages.length === 0 && page === 0x09) {
                  su = { page: 0x09, usage: k + 1, combined: false };
                } else if (usages.length === 0 && rcount <= 8 && (page === 0 || page === 0x01)) {
                  su = { page: 0x01, usage: 0x30 + k, combined: false };
                }
                if (!su || su.usage < 0) continue;
                var effPage = su.page || page;
                var fieldBit = bitOffset + k * rsize;
                if (effPage === 0x09) {
                  if (rsize === 1) btnBits.push(fieldBit);
                } else if ((effPage === 0x01 || effPage === 0x02) &&
                           su.usage >= 0x30 && su.usage <= 0x37) {
                  var axisIdx = su.usage - 0x30;
                  if (axisIdx >= 0 && axisIdx < 8) {
                    axes.push({
                      kind: 'axis', axis: axisIdx,
                      bitOffset: fieldBit, bitSize: rsize,
                      lmin: lmin, lmax: lmax,
                      signed: lmin < 0
                    });
                  }
                }
              }
              if (btnBits.length > 0) {
                fields.push({ kind: 'buttons', bits: btnBits });
                found = true;
              }
              for (var ai = 0; ai < axes.length; ai++) {
                fields.push(axes[ai]);
                found = true;
              }
            }
            bitOffset += totalBits;
          }
          reportOffsets[reportId] = bitOffset;
          if (fields.length > 0) {
            var prevRep = reports[reportId];
            if (!prevRep) reports[reportId] = { fields: fields };
            else prevRep.fields = prevRep.fields.concat(fields);
          }
        }
        if (col.children && col.children.length) walk(col.children, colPage);
      }
    }
    try {
      walk(device && device.collections, 0);
    } catch (e) {
      return null;
    }
    return found && Object.keys(reports).length > 0 ? reports : null;
  }

  function readBits(bytes, bitOffset, bitSize) {
    var byteOff = Math.floor(bitOffset / 8);
    var shift = bitOffset & 7;
    var acc = 0;
    var nbytes = Math.ceil((shift + bitSize) / 8);
    for (var i = 0; i < nbytes && (byteOff + i) < bytes.length; i++) {
      acc += bytes[byteOff + i] * Math.pow(2, 8 * i);
    }
    acc = Math.floor(acc / Math.pow(2, shift));
    if (bitSize < 32) {
      var mask = Math.pow(2, bitSize) - 1;
      acc = acc - Math.floor(acc / (mask + 1)) * (mask + 1);
    } else {
      acc = acc >>> 0;
    }
    return acc;
  }

  function normalizeReport(entry, data, reportId) {
    var src;
    if (data instanceof ArrayBuffer) src = new Uint8Array(data);
    else if (data && data.buffer) src = new Uint8Array(data.buffer, data.byteOffset || 0, data.byteLength);
    else if (data && data.length !== undefined) src = new Uint8Array(data);
    else return null;
    var out = new Uint8Array(REPORT_LEN);
    var desc = entry && entry.descriptor;
    var rep = null;
    if (desc) {
      if (desc[reportId] !== undefined) rep = desc[reportId];
      else if (desc[0] !== undefined) rep = desc[0];
    }
    if (!rep) {
      /* Без дескриптора: EdgeTX Classic raw 19 Б (или дополнить нулями). */
      var n = Math.min(REPORT_LEN, src.length);
      for (var k = 0; k < n; k++) out[k] = src[k];
      if (src.length < REPORT_LEN) {
        /* Недостаточно данных: оси в центр, газ в минимум. */
        for (var ai = 0; ai < 8; ai++) {
          var v = (ai === 2) ? 0 : 1024;
          out[3 + ai * 2] = v & 0xFF;
          out[4 + ai * 2] = (v >> 8) & 0xFF;
        }
      }
      return out;
    }
    /* Нейтраль по умолчанию: кнопки 0, оси 1024 (газ — 0). */
    for (var di = 0; di < 8; di++) {
      var dv = (di === 2) ? 0 : 1024;
      out[3 + di * 2] = dv & 0xFF;
      out[4 + di * 2] = (dv >> 8) & 0xFF;
    }
    var outBtn = 0;
    for (var fi = 0; fi < rep.fields.length; fi++) {
      var f = rep.fields[fi];
      if (f.kind === 'buttons') {
        for (var bi = 0; bi < f.bits.length; bi++) {
          var val = readBits(src, f.bits[bi], 1);
          if (outBtn < 24) {
            if (val) out[outBtn >> 3] |= (1 << (outBtn & 7));
            outBtn++;
          }
        }
      } else if (f.kind === 'axis') {
        var raw = readBits(src, f.bitOffset, f.bitSize);
        var num;
        if (f.signed && f.bitSize < 32) {
          var signBit = Math.pow(2, f.bitSize - 1);
          if (raw >= signBit) num = raw - Math.pow(2, f.bitSize);
          else num = raw;
        } else if (f.signed && f.bitSize === 32) {
          num = raw >= 0x80000000 ? raw - 0x100000000 : raw;
        } else {
          num = raw;
        }
        var lmin = f.lmin;
        var lmax = f.lmax;
        var norm;
        if (lmax > lmin) {
          if (lmin === 0 && lmax === AXIS_MAX) {
            norm = num;
          } else {
            norm = Math.round(((num - lmin) / (lmax - lmin)) * AXIS_MAX);
          }
        } else {
          norm = 1024;
        }
        norm = clamp(norm, 0, AXIS_MAX);
        var axisIdx = f.axis | 0;
        if (axisIdx < 0 || axisIdx > 7) continue;
        var off = 3 + axisIdx * 2;
        out[off] = norm & 0xFF;
        out[off + 1] = (norm >> 8) & 0xFF;
      }
    }
    return out;
  }

  function createInput(env) {
    env = env || {};
    var win = env.window || (typeof window !== 'undefined' ? window : null);
    var nav = env.navigator || (typeof navigator !== 'undefined' ? navigator : null);
    var perf = env.performance || (typeof performance !== 'undefined' ? performance : null);
    var doc = env.document || (typeof document !== 'undefined' ? document : null);

    var state = {
      keys: new Uint8Array(11),
      hidDevices: [], /* открытые WebHID-устройства */
      hidOpening: [],
      hidReport: null,
      hidTime: -1e9,
      hidReportId: 0,
      hidReports: 0,
      lastError: '',
      hidRequested: false,
      listener: null,
      hidBound: false,
      canvas: null,
      captured: false,
      windowFocused: true,
      handlers: null,
      deviceVersion: 0,
      lastDevice: null,
      lastDisconnectAt: 0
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

    function out(s) {
      if (typeof env.log === 'function') {
        try { env.log(s); } catch (e) {}
      }
    }

    function callHandler(name, args) {
      var h = state.handlers && state.handlers[name];
      if (typeof h === 'function') {
        try { h.apply(null, args || []); } catch (e) { out('handler: ' + e); }
      }
    }

    function isCaptured() {
      if (!state.canvas) return true;
      if (doc && typeof doc.activeElement !== 'undefined')
        return doc.activeElement === state.canvas;
      return state.captured;
    }

    function clearKeys() {
      for (var i = 0; i < state.keys.length; i++) state.keys[i] = 0;
    }

    function onKeyEvent(ev, down) {
      if (!ev) return;
      var t = ev.target;
      if (t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' ||
                t.isContentEditable))
        return;
      var captured = isCaptured();
      if (!down) {
        var upIdx = KEY_MAP[ev.code];
        if (upIdx !== undefined) state.keys[upIdx] = 0;
        if (captured || state.canvas) {
          if (ev.code && PREVENT_CODES[ev.code] && typeof ev.preventDefault === 'function')
            ev.preventDefault();
        }
        callHandler('onKey', [ev.code, false, false, ev]);
        return;
      }
      var idx = KEY_MAP[ev.code];
      if (idx !== undefined && captured) {
        state.keys[idx] = 1;
      }
      if (captured && ev.code && PREVENT_CODES[ev.code]) {
        if (typeof ev.preventDefault === 'function') ev.preventDefault();
      }
      if (captured || !state.canvas)
        callHandler('onKey', [ev.code, true, !!ev.repeat, ev]);
    }

    function attachKeyboard() {
      if (!win || typeof win.addEventListener !== 'function' || state.listener) return;
      state.listener = onKeyEvent;
      win.addEventListener('keydown', function (ev) { onKeyEvent(ev, true); });
      win.addEventListener('keyup', function (ev) { onKeyEvent(ev, false); });
      win.addEventListener('blur', function () {
        state.windowFocused = false;
        clearKeys();
        callHandler('onFocus', [false]);
      });
      win.addEventListener('focus', function () {
        state.windowFocused = true;
        callHandler('onFocus', [true]);
      });
    }

    function setCanvas(canvas) {
      state.canvas = canvas || null;
      if (!canvas || typeof canvas.addEventListener !== 'function') return;
      canvas.addEventListener('blur', function () {
        state.captured = false;
        clearKeys();
      });
      canvas.addEventListener('focus', function () {
        state.captured = true;
      });
      if (doc && typeof doc.addEventListener === 'function') {
        doc.addEventListener('visibilitychange', function () {
          if (doc.hidden) {
            state.windowFocused = false;
            clearKeys();
            callHandler('onFocus', [false]);
          } else {
            state.windowFocused = true;
            callHandler('onFocus', [true]);
          }
        });
      }
    }

    function removeDevice(entry, reason) {
      var i = state.hidDevices.indexOf(entry);
      if (i >= 0) state.hidDevices.splice(i, 1);
      var j = state.hidOpening.indexOf(entry);
      if (j >= 0) state.hidOpening.splice(j, 1);
      entry.opened = false;
      state.hidReport = null;
      state.hidTime = -1e9;
      state.deviceVersion++;
      state.lastDisconnectAt = now();
      var name = (entry.device && entry.device.productName) || 'пульт';
      setError(reason || ('WebHID: устройство отключено (' + name + ')'));
      out('WebHID disconnected: ' + name);
    }

    function openHidDevice(dev) {
      if (!dev) return;
      for (var i = 0; i < state.hidDevices.length; i++)
        if (state.hidDevices[i].device === dev) return;
      for (var j = 0; j < state.hidOpening.length; j++)
        if (state.hidOpening[j].device === dev) return;
      var entry = {
        device: dev,
        opened: false,
        descriptor: parseDescriptor(dev),
        reportCount: 0,
        lastReportAt: -1e9,
        lastReportId: 0
      };
      state.hidOpening.push(entry);
      function onReport(ev) {
        try {
          if (!entry.opened) {
            entry.pending = ev;
            return;
          }
          var data = ev && ev.data;
          if (!data) return;
          var norm = normalizeReport(entry, data, (ev.reportId | 0));
          if (!norm) return;
          state.hidReport = norm;
          state.hidTime = now();
          state.hidReportId = (ev.reportId | 0);
          state.hidReports++;
          entry.reportCount++;
          entry.lastReportAt = state.hidTime;
          entry.lastReportId = (ev.reportId | 0);
        } catch (e) { setError('hid report: ' + e); }
      }
      function onDisconnect() { removeDevice(entry, 'WebHID: пульт отключён'); }
      if (typeof dev.addEventListener === 'function') {
        dev.addEventListener('inputreport', onReport);
        dev.addEventListener('disconnect', onDisconnect);
      }
      function finishOpen() {
        var k = state.hidOpening.indexOf(entry);
        if (k >= 0) state.hidOpening.splice(k, 1);
        if (state.hidDevices.indexOf(entry) < 0) state.hidDevices.push(entry);
        entry.opened = true;
        state.deviceVersion++;
        state.lastDevice = {
          product: dev.productName || 'WebHID Joystick',
          vid: dev.vendorId | 0, pid: dev.productId | 0
        };
        setError('');
        out('WebHID opened: ' + (dev.productName || 'device'));
        if (entry.pending) {
          var ev = entry.pending;
          entry.pending = null;
          onReport(ev);
        }
      }
      if (dev.opened === true) {
        finishOpen();
        return;
      }
      try {
        var p = (typeof dev.open === 'function') ? dev.open() : null;
        if (p && typeof p.then === 'function') {
          p.then(finishOpen).catch(function (e) {
            var k = state.hidOpening.indexOf(entry);
            if (k >= 0) state.hidOpening.splice(k, 1);
            entry.opened = false;
            setError('WebHID: не удалось открыть устройство: ' + (e && e.message ? e.message : e));
            out('WebHID open failed: ' + e);
          });
        } else {
          finishOpen();
        }
      } catch (e) {
        var k2 = state.hidOpening.indexOf(entry);
        if (k2 >= 0) state.hidOpening.splice(k2, 1);
        setError('WebHID: не удалось открыть устройство: ' + e);
      }
    }

    function bindHid() {
      if (state.hidBound || !nav || !nav.hid) return;
      state.hidBound = true;
      try {
        if (typeof nav.hid.getDevices === 'function') {
          nav.hid.getDevices().then(function (devs) {
            (devs || []).forEach(openHidDevice);
          }).catch(function (e) { setError('WebHID: список устройств недоступен: ' + e); });
        }
        if (typeof nav.hid.addEventListener === 'function') {
          nav.hid.addEventListener('connect', function (ev) {
            if (ev && ev.device) openHidDevice(ev.device);
          });
          nav.hid.addEventListener('disconnect', function (ev) {
            if (!ev || !ev.device) return;
            for (var i = 0; i < state.hidDevices.length; i++) {
              if (state.hidDevices[i].device === ev.device) {
                removeDevice(state.hidDevices[i], 'WebHID: пульт отключён');
                return;
              }
            }
          });
        }
      } catch (e) { setError('WebHID: ошибка инициализации: ' + e); }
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
          { usagePage: 0x01, usage: 0x02 },
          { usagePage: 0x01 }
        ];
        var p = nav.hid.requestDevice({ filters: filters });
        if (p && typeof p.then === 'function') {
          p.then(function (devs) {
            if (!devs || devs.length === 0) {
              setError('WebHID: пульт не выбран');
              return;
            }
            devs.forEach(openHidDevice);
            setError('');
          }).catch(function (e) {
            setError('WebHID: запрос отклонён: ' + (e && e.message ? e.message : e));
          });
        }
        return 0;
      } catch (e) {
        setError('WebHID: ошибка запроса: ' + e);
        return -2;
      }
    }

    function gamepadList() {
      if (!nav || typeof nav.getGamepads !== 'function') return [];
      try {
        var pads = nav.getGamepads() || [];
        var list = [];
        for (var i = 0; i < pads.length; i++) {
          if (pads[i] && pads[i].connected !== false) list.push(pads[i]);
        }
        return list;
      } catch (e) { setError('gamepad: ' + e); return []; }
    }

    function buildGamepadReport(pad) {
      var outBuf = new Uint8Array(REPORT_LEN);
      var axes = pad.axes || [];
      var buttons = pad.buttons || [];
      /* EdgeTX Classic: 24 кнопки (3 Б) + 8 осей uint16 LE (0..2047).
       * Дефолтный профиль: ch0 roll, ch1 pitch, ch2 throttle, ch3 yaw. */
      var roll = axisToRaw(axes[2] !== undefined ? axes[2] : 0, false);
      /* Standard gamepad: стик вверх = axes[3] < 0; в HID/RC вперёд = рост
       * канала (как клавиатура W/desktop), поэтому инвертируем ось. */
      var pitch = axisToRaw(axes[3] !== undefined ? axes[3] : 0, true);
      var yaw = axisToRaw(axes[0] !== undefined ? axes[0] : 0, false);
      var thrNorm = (axes[1] !== undefined ? axes[1] : 1);
      var thr = axisToRaw(clamp(-thrNorm, -1, 1), false);
      var vals = [roll, pitch, thr, yaw, 1024, 1024, 1024, 1024];
      var btn = 0;
      for (var b = 0; b < 24 && b < buttons.length; b++) {
        var pressed = buttons[b] && (buttons[b].pressed || buttons[b].value > 0.5);
        if (pressed) btn |= (1 << b);
      }
      outBuf[0] = btn & 0xFF;
      outBuf[1] = (btn >> 8) & 0xFF;
      outBuf[2] = (btn >> 16) & 0xFF;
      for (var i = 0; i < 8; i++) {
        var v = clamp(vals[i], 0, AXIS_MAX) | 0;
        outBuf[3 + i * 2] = v & 0xFF;
        outBuf[4 + i * 2] = (v >> 8) & 0xFF;
      }
      return outBuf;
    }

    function connectedDevices() {
      var list = [];
      for (var i = 0; i < state.hidDevices.length; i++) {
        var entry = state.hidDevices[i];
        var d = entry.device;
        if (!entry.opened) continue;
        list.push({
          vid: (d.vendorId | 0) || 0,
          pid: (d.productId | 0) || 0,
          backend: 3,
          usage_page: 1,
          usage: 5,
          report_len: REPORT_LEN,
          product: d.productName || 'WebHID Joystick',
          path: 'webhid://' + ((d.vendorId | 0).toString(16)) + ':' +
                ((d.productId | 0).toString(16)) + ':' + i,
          opened: true,
          reports: entry.reportCount,
          last_report_age_ms: entry.reportCount > 0 ? Math.max(0, now() - entry.lastReportAt) : null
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
          path: 'gamepad://' + j + ':' + (p.index !== undefined ? p.index : j),
          opened: true,
          reports: 0,
          last_report_age_ms: null
        });
      }
      return list;
    }

    function openedHidCount() {
      var count = 0;
      for (var i = 0; i < state.hidDevices.length; i++) {
        if (state.hidDevices[i] && state.hidDevices[i].opened) count++;
      }
      return count;
    }

    function takeReport(dst) {
      if (!dst || dst.length === undefined) return 0;
      var t = now();
      /* T-250: активный источник не подменяется между вызовами. Пока открыт
       * WebHID, между его отчётами возвращается 0 (ядро держит последний сэмпл
       * через ZOH/failsafe), а Gamepad не перебивает WebHID на частых опросах
       * полёта. Gamepad — только когда WebHID не открыт. */
      if (openedHidCount() > 0) {
        if (state.hidReport && (t - state.hidTime) <= HID_FRESH_MS) {
          var n = Math.min(REPORT_LEN, dst.length, state.hidReport.length);
          dst.set(state.hidReport.subarray(0, n), 0);
          state.hidReport = null;
          return n;
        }
        if (state.hidReport && (t - state.hidTime) > HID_FRESH_MS) state.hidReport = null;
        return 0;
      }
      if (state.hidReport && (t - state.hidTime) <= HID_FRESH_MS) {
        var hn = Math.min(REPORT_LEN, dst.length, state.hidReport.length);
        dst.set(state.hidReport.subarray(0, hn), 0);
        state.hidReport = null;
        return hn;
      }
      if (state.hidReport) state.hidReport = null;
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

    function hidStatusText() {
      var devs = connectedDevices();
      var t = now();
      var parts = [];
      for (var i = 0; i < devs.length; i++) {
        var d = devs[i];
        if (d.backend === 3) {
          var age = d.last_report_age_ms;
          parts.push('WebHID: ' + d.product + (d.reports > 0
            ? (' · открыт · отчёты ' + d.reports + (age !== null ? (' · ' + Math.round(age) + ' мс') : ''))
            : ' · открыт · ожидание отчётов'));
        } else {
          parts.push('Gamepad: ' + d.product);
        }
      }
      if (parts.length === 0)
        parts.push(state.hidOpening.length > 0 ? 'WebHID: открытие…' : 'Клавиатура (fallback)');
      if (state.lastError) parts.push('Ошибка: ' + state.lastError);
      return parts.join(' | ');
    }

    function status() {
      var devs = connectedDevices();
      var hidOpen = 0;
      var hidReports = state.hidReports;
      for (var i = 0; i < state.hidDevices.length; i++)
        if (state.hidDevices[i].opened) hidOpen++;
      var pads = gamepadList();
      return {
        keyboard: true,
        hidSupported: !!(nav && nav.hid && typeof nav.hid.requestDevice === 'function'),
        gamepadSupported: !!(nav && typeof nav.getGamepads === 'function'),
        hidRequested: state.hidRequested,
        hidDevices: hidOpen,
        hidOpening: state.hidOpening.length,
        hidReports: hidReports,
        hidLastReportMs: state.hidReports > 0 ? Math.max(0, now() - state.hidTime) : null,
        gamepads: pads.length,
        devices: devs.length,
        deviceList: devs,
        connected: hidOpen > 0 || pads.length > 0,
        captured: isCaptured(),
        windowFocused: state.windowFocused,
        lastError: state.lastError,
        statusText: hidStatusText()
      };
    }

    function deviceList() { return connectedDevices(); }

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
      hidStatusText: hidStatusText,
      setCanvas: setCanvas,
      setHandlers: function (h) { state.handlers = h || null; },
      isCaptured: isCaptured,
      clearKeys: clearKeys,
      _buildGamepadReport: buildGamepadReport,
      _normalizeReport: normalizeReport,
      _parseDescriptor: parseDescriptor,
      _setError: setError,
      _state: state
    };
  }

  var api = createInput();
  api.create = createInput;
  api.REPORT_LEN = REPORT_LEN;
  return api;
});
