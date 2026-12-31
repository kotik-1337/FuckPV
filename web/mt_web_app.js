/* mt_web_app.js — T-231/T-250: сценарий браузерного запуска FuckPV.
 *
 * После инициализации WASM: runtime_init (WebGL1/ES100) → UI-ассеты →
 * каталог уровней/пресетов из manifest.json (fetch → _mt_web_catalog_* ) →
 * режим меню desktop-паритета (_mt_web_runtime_menu_start) или прямой запуск
 * по ?level=... → цикл кадров requestAnimationFrame → _mt_web_frame(dt),
 * отложенные fetch-действия (_mt_web_get_action/_mt_web_action_finish),
 * клавиатура/мышь/WebHID → C UI-API (_mt_web_ui_key/_mt_web_ui_pointer),
 * статус/ошибки в HTML-оболочку. Без npm-зависимостей.
 */
(function (root) {
  'use strict';

  var STRIKE_NAMES = [
    'ui_font_xs', 'ui_font_small', 'ui_font', 'ui_font_small_lg', 'ui_font_lg',
    'ui_font_2x', 'ui_font_small_2x', 'ui_font_3x', 'ui_font_small_3x'
  ];
  var UI_KEY = {
    UP: 1, DOWN: 2, LEFT: 3, RIGHT: 4, CONFIRM: 5, BACK: 6, PAUSE: 7, RESTART: 8,
    TAB_PREV: 9, TAB_NEXT: 10, DELETE: 11, PAGE_UP: 12, PAGE_DOWN: 13, LANG: 14,
    OSD_TOGGLE: 15, DEBUG: 16
  };
  var UI_SCREEN_PAUSE = 4;

  function enc(str) {
    if (typeof TextEncoder !== 'undefined') return new TextEncoder().encode(str);
    var out = [];
    for (var i = 0; i < str.length; i++) out.push(str.charCodeAt(i) & 0xff);
    return new Uint8Array(out);
  }

  function dec(u8) {
    if (typeof TextDecoder !== 'undefined') {
      try { return new TextDecoder('utf-8').decode(u8); } catch (e) {}
    }
    var s = '';
    for (var i = 0; i < u8.length; i++) s += String.fromCharCode(u8[i]);
    return s;
  }

  function uiKeyFromCode(code, ev) {
    if (!code) return 0;
    if (code === 'ArrowUp' || code === 'KeyW') return UI_KEY.UP;
    if (code === 'ArrowDown' || code === 'KeyS') return UI_KEY.DOWN;
    if (code === 'ArrowLeft' || code === 'KeyA') return UI_KEY.LEFT;
    if (code === 'ArrowRight' || code === 'KeyD') return UI_KEY.RIGHT;
    if (code === 'Enter' || code === 'Space') return UI_KEY.CONFIRM;
    if (code === 'Escape' || code === 'Backspace') return UI_KEY.BACK;
    if (code === 'KeyP') return UI_KEY.PAUSE;
    if (code === 'KeyR') return UI_KEY.RESTART;
    if (code === 'Tab') return (ev && ev.shiftKey) ? UI_KEY.TAB_PREV : UI_KEY.TAB_NEXT;
    if (code === 'KeyQ') return UI_KEY.TAB_PREV;
    if (code === 'KeyE') return UI_KEY.TAB_NEXT;
    if (code === 'Delete') return UI_KEY.DELETE;
    if (code === 'PageUp') return UI_KEY.PAGE_UP;
    if (code === 'PageDown') return UI_KEY.PAGE_DOWN;
    if (code === 'KeyL') return UI_KEY.LANG;
    if (code === 'KeyO') return UI_KEY.OSD_TOGGLE;
    if (code === 'F3') return UI_KEY.DEBUG;
    return 0;
  }

  function createApp(mod, uiHooks) {
    uiHooks = uiHooks || {};
    var statusEl = uiHooks.statusEl || null;
    var logEl = uiHooks.logEl || null;
    var errorEl = uiHooks.errorEl || null;
    var canvas = uiHooks.canvas || null;
    var bridge = root.MTWeb || null;
    var input = root.MTWebInput || null;
    var storage = root.MTWebStorage || null;
    var running = false;
    var paused = false;
    var rafId = 0;
    var lastTime = 0;
    var statusPtr = 0;
    var errPtr = 0;
    var uiInfoPtr = 0;
    var hidInfoPtr = 0;
    var actionPtr = 0;
    var statusFrames = 0;
    var savedOnHide = false;
    var actionBusy = false;
    var directFlight = false;
    var catalog = { levels: [], presets: [] };
    var quitDone = false;

    function logLine(text) {
      if (logEl) logEl.value += text + '\n';
      else if (typeof console !== 'undefined') console.log(text);
    }
    function setStatus(text) {
      if (statusEl) statusEl.textContent = text;
    }
    function showError(text) {
      if (errorEl) {
        errorEl.textContent = String(text);
        errorEl.style.display = 'block';
      }
    }
    function clearError() {
      if (errorEl) {
        errorEl.textContent = '';
        errorEl.style.display = 'none';
      }
    }
    function cfn(name) {
      return mod && typeof mod[name] === 'function' ? mod[name] : null;
    }
    function lastError() {
      var fn = cfn('_mt_web_last_error');
      if (!fn || !mod._malloc) return '';
      if (!errPtr) errPtr = mod._malloc(256);
      if (!errPtr) return '';
      var n = fn(errPtr, 256);
      if (!(n > 0)) return '';
      var heap = mod.HEAPU8;
      return dec(heap.subarray(errPtr, errPtr + n));
    }
    function submitBytes(kind, u8, fnName) {
      var fn = cfn(fnName);
      if (!fn) return -1;
      var ptr = mod._malloc(u8.length);
      if (!ptr) return -4;
      try {
        mod.HEAPU8.set(u8, ptr);
        return fn.apply(null, kind !== null ? [kind, ptr, u8.length] : [ptr, u8.length]);
      } finally {
        mod._free(ptr);
      }
    }
    function callCString(fnName, str) {
      var fn = cfn(fnName);
      if (!fn) return -1;
      var bytes = enc(String(str || ''));
      var ptr = mod._malloc(bytes.length + 1);
      if (!ptr) return -4;
      try {
        mod.HEAPU8.set(bytes, ptr);
        mod.HEAPU8[ptr + bytes.length] = 0;
        return fn(ptr);
      } finally {
        mod._free(ptr);
      }
    }
    function fetchArrayBuffer(url, optional) {
      return fetch(url).then(function (resp) {
        if (!resp.ok) {
          if (optional) return null;
          throw new Error('HTTP ' + resp.status + ' для ' + url);
        }
        return resp.arrayBuffer();
      }).then(function (ab) { return ab ? new Uint8Array(ab) : null; })
        .catch(function (e) {
          if (optional) return null;
          throw new Error('сеть: ' + (e && e.message ? e.message : e) + ' (' + url + ')');
        });
    }
    function fetchText(url, optional) {
      return fetch(url).then(function (resp) {
        if (!resp.ok) {
          if (optional) return null;
          throw new Error('HTTP ' + resp.status + ' для ' + url);
        }
        return resp.text();
      }).catch(function (e) {
        if (optional) return null;
        throw new Error('сеть: ' + (e && e.message ? e.message : e) + ' (' + url + ')');
      });
    }

    async function loadUiAssets(module) {
      var submit = cfn('_mt_web_asset_submit');
      if (!submit) return false;
      var ok = 0;
      for (var i = 0; i < STRIKE_NAMES.length; i++) {
        try {
          var bytes = await fetchArrayBuffer('assets/ui/' + STRIKE_NAMES[i] + '.r8', false);
          var rc = submitBytes(i, bytes, '_mt_web_asset_submit');
          if (rc === 0) ok++;
        } catch (e) {
          logLine('ui asset ' + STRIKE_NAMES[i] + ': ' + e.message);
        }
      }
      try {
        var panels = await fetchArrayBuffer('assets/ui/ui_panels.rgba', false);
        if (submitBytes(9, panels, '_mt_web_asset_submit') === 0) ok++;
      } catch (e) { logLine('ui panels: ' + e.message); }
      try {
        var icons = await fetchArrayBuffer('assets/ui/ui_icons.rgba', false);
        if (submitBytes(10, icons, '_mt_web_asset_submit') === 0) ok++;
      } catch (e) { logLine('ui icons: ' + e.message); }
      if (ok === 11) {
        var apply = cfn('_mt_web_assets_apply');
        if (apply && apply() === 0) {
          logLine('ui assets: 11/11 applied');
          return true;
        }
        logLine('ui assets apply failed: ' + lastError());
      } else {
        logLine('ui assets incomplete: ' + ok + '/11 (UI text may be missing)');
      }
      return false;
    }

    async function loadCatalog() {
      var addLevel = cfn('_mt_web_level_add');
      var addPreset = cfn('_mt_web_preset_add');
      var reset = cfn('_mt_web_catalog_reset');
      if (!addLevel || !addPreset || !reset) return false;
      var manifest = null;
      try {
        manifest = await fetchText('manifest.json', true);
      } catch (e) { manifest = null; }
      if (!manifest) return false;
      var list;
      try {
        var j = JSON.parse(manifest);
        list = (j.files || []).map(function (f) { return f.path; });
      } catch (e) {
        logLine('manifest.json: ' + e.message);
        return false;
      }
      var levelPaths = list.filter(function (p) {
        return /^levels\/.+\/.+\.mtlvl$/.test(p);
      }).sort();
      var presetPaths = list.filter(function (p) {
        return /^presets\/drone_.+\.json$/.test(p);
      }).sort();
      reset();
      catalog.levels = [];
      catalog.presets = [];
      for (var i = 0; i < levelPaths.length; i++) {
        var lpath = levelPaths[i];
        var m = /^levels\/([^/]+)\/([^/]+)\.mtlvl$/.exec(lpath);
        var id = m ? (m[1] === m[2] ? m[1] : m[1]) : 'level' + i;
        var nameRu = '', nameEn = '', descRu = '', descEn = '';
        try {
          var itxt = await fetchText('levels/' + id + '/level.i18n.json', true);
          if (itxt) {
            var ij = JSON.parse(itxt);
            nameRu = ij.name_ru || '';
            nameEn = ij.name_en || '';
            descRu = ij.description_ru || '';
            descEn = ij.description_en || '';
          }
        } catch (e) { logLine('level i18n ' + id + ': ' + e.message); }
        var rc = callArgs(addLevel, [id, nameRu, nameEn, descRu, descEn, lpath]);
        if (rc === 0 || rc === undefined) {
          catalog.levels.push({ id: id, path: lpath, name: nameEn || nameRu || id });
        }
      }
      for (var j2 = 0; j2 < presetPaths.length; j2++) {
        var ppath = presetPaths[j2];
        var pm = /^presets\/([^/]+)\.json$/.exec(ppath);
        var pid = pm ? pm[1] : 'preset' + j2;
        var pname = pid, psub = '';
        try {
          var ptxt = await fetchText(ppath, true);
          if (ptxt) {
            var pj = JSON.parse(ptxt);
            if (pj.name) pname = String(pj.name);
            if (pj.class) psub = String(pj.class);
          }
        } catch (e) { logLine('preset meta ' + pid + ': ' + e.message); }
        var prc = callArgs(addPreset, [pid, pname, psub, '', '', ppath]);
        if (prc === 0 || prc === undefined) {
          catalog.presets.push({ id: pid, path: ppath, name: pname });
        }
      }
      logLine('catalog: уровней ' + catalog.levels.length + ', пресетов ' + catalog.presets.length);
      return catalog.levels.length > 0;
    }
    function callArgs(fn, args) {
      var ptrs = [];
      try {
        for (var i = 0; i < args.length; i++) {
          var b = enc(String(args[i] === undefined || args[i] === null ? '' : args[i]));
          var p = mod._malloc(b.length + 1);
          if (!p) return -4;
          mod.HEAPU8.set(b, p);
          mod.HEAPU8[p + b.length] = 0;
          ptrs.push(p);
        }
        return fn.apply(null, ptrs);
      } catch (e) {
        return -1;
      } finally {
        for (var k = 0; k < ptrs.length; k++) mod._free(ptrs[k]);
      }
    }

    async function applyPresetPath(path) {
      try {
        var bytes = await fetchArrayBuffer(path, false);
        var rc = submitBytes(null, bytes, '_mt_web_preset_submit');
        if (rc !== 0) throw new Error('preset rejected (' + rc + '): ' + lastError());
        logLine('preset loaded: ' + path);
        return true;
      } catch (e) {
        logLine('preset error: ' + e.message);
        return false;
      }
    }

    async function loadLevelPath(path) {
      if (!bridge || typeof bridge.loadLevelFromUrl !== 'function') {
        throw new Error('JS-мост mt_web_bridge.js не загружен');
      }
      var res = await bridge.loadLevelFromUrl(path, mod);
      if (!res || !res.ok) {
        var code = res ? res.code : 'error';
        throw new Error('уровень: ' + code + ' — ' + (res ? res.error : 'нет ответа') +
                        (res && res.detail ? ' (' + res.detail + ')' : ''));
      }
      /* T-250: синхронизировать выбранный уровень UI с реально загруженным
       * (direct ?level= раньше оставлял uist.level_id=0 → HUD показывал
       * «Бандо» для race_ring). */
      callCString('_mt_web_select_level_path', path);
      logLine('level loaded: ' + (res.name || path) + ' tris=' + res.tri_count +
              ' verts=' + res.vertex_count + ' bytes=' + res.image_bytes);
      return res;
    }

    async function handleAction(op, levelIdx, presetIdx, start, levelPath, presetPath) {
      var ok = true;
      var msg = '';
      try {
        if (op === 1 || op === 2) {
          var pp = presetPath || (catalog.presets[presetIdx] && catalog.presets[presetIdx].path) ||
                   'presets/drone_5_freestyle.json';
          if (!(await applyPresetPath(pp))) {
            ok = false;
            msg = 'не удалось загрузить пресет ' + pp;
          }
          if (ok && op === 1) {
            var lp = levelPath || (catalog.levels[levelIdx] && catalog.levels[levelIdx].path);
            if (!lp) throw new Error('уровень не выбран');
            await loadLevelPath(lp);
          }
        }
      } catch (e) {
        ok = false;
        msg = 'Ошибка загрузки: ' + (e && e.message ? e.message : e);
        logLine(msg);
        setStatus(msg);
      }
      var finish = cfn('_mt_web_action_finish');
      if (finish) {
        var mptr = callCStringRaw(msg);
        try {
          finish(ok ? 1 : 0, mptr);
        } catch (e2) { logLine('action_finish: ' + e2); }
        if (mptr && mod._free) mod._free(mptr);
      }
      if (ok) {
        logLine('действие выполнено: op=' + op + ' уровень=' + levelIdx + ' пресет=' + presetIdx);
        statusUpdate();
      }
    }
    function callCStringRaw(str) {
      /* callCString принимает fnName; здесь возвращаем указатель на строку в куче. */
      var bytes = enc(String(str || ''));
      var p = mod._malloc(bytes.length + 1);
      if (!p) return 0;
      mod.HEAPU8.set(bytes, p);
      mod.HEAPU8[p + bytes.length] = 0;
      return p;
    }

    function processAction() {
      if (actionBusy) return;
      var get = cfn('_mt_web_get_action');
      if (!get || !mod._malloc) return;
      if (!actionPtr) actionPtr = mod._malloc(532);
      if (!actionPtr) return;
      var i32 = new Int32Array(mod.HEAPU8.buffer, actionPtr, 5);
      i32[0] = 532;
      var rc = 0;
      try { rc = get(actionPtr); } catch (e) { return; }
      if (rc !== 1) return;
      i32 = new Int32Array(mod.HEAPU8.buffer, actionPtr, 5);
      var op = i32[1];
      var lidx = i32[2];
      var pidx = i32[3];
      var start = i32[4];
      var lpath = dec(mod.HEAPU8.subarray(actionPtr + 20, actionPtr + 20 + 256)).replace(/\0.*$/, '');
      var ppath = dec(mod.HEAPU8.subarray(actionPtr + 276, actionPtr + 276 + 256)).replace(/\0.*$/, '');
      actionBusy = true;
      handleAction(op, lidx, pidx, start, lpath, ppath).then(function () {
        actionBusy = false;
      }, function (e) {
        actionBusy = false;
        logLine('action: ' + e);
      });
    }

    function readUiInfo() {
      var fn = cfn('_mt_web_get_ui_info');
      if (!fn || !mod._malloc) return null;
      if (!uiInfoPtr) uiInfoPtr = mod._malloc(384);
      if (!uiInfoPtr) return null;
      var i32 = new Int32Array(mod.HEAPU8.buffer, uiInfoPtr, 1);
      i32[0] = 384;
      if (fn(uiInfoPtr) !== 0) return null;
      var a = new Int32Array(mod.HEAPU8.buffer, uiInfoPtr, 21);
      var heap = mod.HEAPU8;
      var extra = new Int32Array(heap.buffer, uiInfoPtr + 364, 5);
      return {
        screen: a[1], modal: a[2], focus: a[3], focusCount: a[4], tab: a[5], tabCount: a[6],
        levelId: a[7] >>> 0, dronePresetId: a[8] >>> 0,
        levelCursor: a[9] >>> 0, presetCursor: a[10] >>> 0,
        dirty: a[11], flags: a[12], loading: a[13], windowFocus: a[14], pointerConnected: a[15],
        flightActive: a[16], quitRequested: a[17],
        levelCount: a[18], presetCount: a[19], windowVisible: a[20],
        armed: extra[0], controlScreen: extra[1], controlDirty: extra[2],
        controlHasProfile: extra[3], controlField0: extra[4],
        screenId: dec(heap.subarray(uiInfoPtr + 84, uiInfoPtr + 108)).replace(/\0.*$/, ''),
        error: dec(heap.subarray(uiInfoPtr + 108, uiInfoPtr + 364)).replace(/\0.*$/, '')
      };
    }

    function readHidInfo() {
      var fn = cfn('_mt_web_get_hid_info');
      if (!fn || !mod._malloc) return null;
      if (!hidInfoPtr) hidInfoPtr = mod._malloc(484);
      if (!hidInfoPtr) return null;
      var i32 = new Int32Array(mod.HEAPU8.buffer, hidInfoPtr, 1);
      i32[0] = 484;
      if (fn(hidInfoPtr) !== 0) return null;
      var a = new Int32Array(mod.HEAPU8.buffer, hidInfoPtr, 10);
      var f = new Float32Array(mod.HEAPU8.buffer, hidInfoPtr + 40, 4);
      var u16 = new Uint16Array(mod.HEAPU8.buffer, hidInfoPtr + 56, 8);
      var heap = mod.HEAPU8;
      return {
        backend: a[1], connected: a[2], deviceOpen: a[3], hasSample: a[4],
        inputSource: a[5], keyboardFallback: a[6],
        samplesProduced: a[7] >>> 0, samplesConsumed: a[8] >>> 0, timeouts: a[9] >>> 0,
        ch: [f[0], f[1], f[2], f[3]],
        rcUs: [u16[0], u16[1], u16[2], u16[3]],
        vid: u16[4], pid: u16[5],
        product: dec(heap.subarray(hidInfoPtr + 68, hidInfoPtr + 196)).replace(/\0.*$/, ''),
        path: dec(heap.subarray(hidInfoPtr + 196, hidInfoPtr + 452)).replace(/\0.*$/, ''),
        fcRcUs: Array.from(new Uint16Array(heap.buffer, hidInfoPtr + 452, 16))
      };
    }

    function statusUpdate() {
      var fn = cfn('_mt_web_get_status');
      if (!fn || !mod._malloc) return;
      if (!statusPtr) statusPtr = mod._malloc(60);
      if (!statusPtr) return;
      var heap = mod.HEAPU8;
      var i32 = new Int32Array(heap.buffer, statusPtr, 15);
      var f32 = new Float32Array(heap.buffer, statusPtr, 15);
      i32[0] = 60; /* struct_size == sizeof(mt_web_status) (T-248 / D-4) */
      if (fn(statusPtr) !== 0) return;
      var src = i32[6];
      var srcName = src === 3 ? 'WebHID' : src === 4 ? 'Gamepad' : src === 5 ? 'клавиатура' : ('#' + src);
      var fps = f32[14];
      var ui = readUiInfo();
      var hid = input && typeof input.status === 'function' ? input.status() : null;
      var parts = [
        gfxInfo(),
        'кадров: ' + i32[3],
        'FPS: ' + (fps > 0 ? fps.toFixed(0) : '—'),
        'тиков: ' + i32[5],
        'ввод: ' + srcName,
        'OSD: ' + i32[7],
        'UI: ' + i32[8],
        'UI-ассеты: ' + (i32[9] ? 'да' : 'нет'),
        'storage: ' + (i32[10] | 0) + '/' + (i32[11] | 0)
      ];
      if (ui) {
        parts.push('экран: ' + ui.screenId + (ui.tabCount ? (' [вкл. ' + (ui.tab + 1) + '/' + ui.tabCount + ']') : ''));
        parts.push('фокус: ' + (ui.windowFocus ? 'окно' : 'потерян') +
                   ' · ' + ((hid && hid.captured) ? 'canvas' : 'нет захвата'));
      }
      if (hid) parts.push('HID: ' + hid.statusText);
      setStatus(parts.join(' | '));
    }
    function gfxInfo() {
      return 'WebGL1 · ' + (canvas ? canvas.width + '×' + canvas.height : '1280×720');
    }

    function frame(ts) {
      if (!running || paused) return;
      var dt = lastTime ? (ts - lastTime) / 1000 : 1 / 60;
      lastTime = ts;
      var fn = cfn('_mt_web_frame');
      if (!fn) return;
      var rc = fn(dt);
      if (rc !== 0) {
        running = false;
        showError('Ошибка рендера (' + rc + '): ' + (lastError() || 'см. консоль'));
        return;
      }
      processAction();
      var ui = readUiInfo();
      if (ui && ui.quitRequested && !quitDone) {
        quitDone = true;
        stop();
        logLine('выход из приложения');
        statusUpdate();
        setStatus('Выход из приложения · экран остановлен (перезагрузите страницу)');
        return;
      }
      statusFrames++;
      if (statusFrames % 15 === 0) statusUpdate();
      rafId = root.requestAnimationFrame(frame);
    }

    function attachCanvasHandlers() {
      if (!canvas || typeof canvas.addEventListener !== 'function') return;
      if (input && typeof input.setCanvas === 'function') input.setCanvas(canvas);
      if (input && typeof input.setHandlers === 'function') {
        input.setHandlers({
          onKey: function (code, down, repeat, ev) {
            if (!running) return;
            var uiKey = uiKeyFromCode(code, ev);
            if (!uiKey) return;
            var fn = cfn('_mt_web_ui_key');
            if (fn) {
              try { fn(uiKey, down ? 1 : 0, repeat ? 1 : 0); } catch (e) {}
              if (down) statusUpdate();
            } else if (down) {
              handleKey(ev || { code: code, preventDefault: function () {} });
            }
          },
          onFocus: function (focused) {
            var fn = cfn('_mt_web_set_focus');
            if (fn) { try { fn(focused ? 1 : 0); } catch (e) {} }
          }
        });
      }
      var sendPtr = function (ev, connected, wheel) {
        var fn = cfn('_mt_web_ui_pointer');
        if (!fn) return;
        var rect = canvas.getBoundingClientRect ? canvas.getBoundingClientRect() : null;
        var x = 0, y = 0;
        if (rect && rect.width > 0 && rect.height > 0) {
          x = Math.round((ev.clientX - rect.left) * canvas.width / rect.width);
          y = Math.round((ev.clientY - rect.top) * canvas.height / rect.height);
        }
        x = Math.max(0, Math.min(canvas.width - 1, x));
        y = Math.max(0, Math.min(canvas.height - 1, y));
        try {
          fn(x, y, (ev.buttons || 0) & 7, wheel || 0, connected ? 1 : 0);
        } catch (e) {}
      };
      var hasPointer = typeof root.PointerEvent !== 'undefined';
      var downEv = hasPointer ? 'pointerdown' : 'mousedown';
      var upEv = hasPointer ? 'pointerup' : 'mouseup';
      var moveEv = hasPointer ? 'pointermove' : 'mousemove';
      var leaveEv = hasPointer ? 'pointerleave' : 'mouseleave';
      canvas.addEventListener(downEv, function (ev) {
        if (canvas.focus) { try { canvas.focus(); } catch (e) {} }
        sendPtr(ev, true, 0);
        if (ev.preventDefault && ev.button !== 2) {
          /* не блокируем фокус: фокус выставлен выше */
        }
      });
      canvas.addEventListener(upEv, function (ev) { sendPtr(ev, true, 0); });
      canvas.addEventListener(moveEv, function (ev) { sendPtr(ev, true, 0); });
      canvas.addEventListener(leaveEv, function (ev) { sendPtr(ev, false, 0); });
      canvas.addEventListener('wheel', function (ev) {
        if (ev.preventDefault) ev.preventDefault();
        /* SDL/desktop: wheel вверх (+1) -> фокус вверх; DOM deltaY>0 — вниз. */
        var w = ev.deltaY > 0 ? -1 : (ev.deltaY < 0 ? 1 : 0);
        sendPtr(ev, true, w);
      }, { passive: false });
      canvas.addEventListener('contextmenu', function (ev) {
        if (ev.preventDefault) ev.preventDefault();
      });
      if (window.addEventListener) {
        window.addEventListener('blur', function () {
          if (input && typeof input.clearKeys === 'function') input.clearKeys();
          var fn = cfn('_mt_web_set_focus');
          if (fn) { try { fn(0); } catch (e) {} }
        });
        window.addEventListener('focus', function () {
          var fn = cfn('_mt_web_set_focus');
          if (fn) { try { fn(1); } catch (e) {} }
        });
      }
    }

    async function start(module) {
      mod = module;
      clearError();
      if (input && typeof input.init === 'function') input.init();
      if (bridge && typeof bridge.initModule === 'function') bridge.initModule(mod);
      var initFn = cfn('_mt_web_runtime_init');
      if (!initFn) {
        showError('WASM-модуль не экспортирует _mt_web_runtime_init (нужен бандл T-231)');
        return false;
      }
      setStatus('Инициализация WebGL1…');
      var rc = initFn(1280, 720, 0);
      if (rc !== 0) {
        showError('WebGL1 недоступен или ошибка инициализации (' + rc + '): ' +
                  (lastError() || 'убедитесь, что браузер Chrome/Edge 110+ и WebGL1 включён'));
        return false;
      }
      if (storage) {
        var ls = cfn('_mt_web_settings_load');
        if (ls) { try { ls(); } catch (e) {} }
      }
      statusUpdate();
      setStatus('Загрузка UI-ассетов и каталога…');
      await loadUiAssets(mod);
      await loadCatalog();
      attachCanvasHandlers();
      var params = new URLSearchParams(root.location ? root.location.search : '');
      var levelParam = params.get('level');
      var presetParam = params.get('preset') || 'presets/drone_5_freestyle.json';
      var menuFn = cfn('_mt_web_runtime_menu_start');
      if (levelParam || !menuFn) {
        /* Прямой запуск (совместимость/отладка и старый tooling-контракт). */
        await applyPresetPath(presetParam);
        var levelUrl = levelParam || 'levels/race_ring/race_ring.mtlvl';
        setStatus('Загрузка уровня ' + levelUrl + '…');
        if (!bridge || typeof bridge.loadLevelFromUrl !== 'function') {
          showError('JS-мост mt_web_bridge.js не загружен');
          return false;
        }
        var res;
        try {
          res = await loadLevelPath(levelUrl);
        } catch (e) {
          showError('Ошибка загрузки уровня: ' + (e && e.message ? e.message : e));
          return false;
        }
        /* T-250: синхронизировать выбор UI с реально загруженными уровнем/пресетом
         * (паритет HUD/паузы с desktop при прямом запуске по URL). */
        var selectFn = cfn('_mt_web_ui_select');
        if (selectFn) {
          var lvIdx = -1, prIdx = -1;
          for (var li = 0; li < catalog.levels.length; li++) {
            if (catalog.levels[li].path === levelUrl) { lvIdx = li; break; }
          }
          for (var pi2 = 0; pi2 < catalog.presets.length; pi2++) {
            if (catalog.presets[pi2].path === presetParam) { prIdx = pi2; break; }
          }
          if (lvIdx >= 0 || prIdx >= 0) selectFn(lvIdx, prIdx);
        }
        var startFn = cfn('_mt_web_runtime_start');
        rc = startFn ? startFn() : -2;
        if (rc !== 0) {
          showError('Не удалось запустить сцену (' + rc + '): ' + (lastError() || 'ошибка конфигурации'));
          return false;
        }
        directFlight = true;
        logLine('level loaded: ' + ((res && res.name) || levelUrl));
      } else {
        rc = menuFn();
        if (rc !== 0) {
          showError('Не удалось запустить меню (' + rc + '): ' + (lastError() || 'ошибка настройки UI'));
          return false;
        }
        directFlight = false;
      }
      statusUpdate();
      running = true;
      paused = false;
      lastTime = 0;
      if (canvas && canvas.focus) { try { canvas.focus(); } catch (e) {} }
      setStatus(directFlight ? 'Сцена запущена · WebGL1 · свободный полёт' :
                              'Меню · WebGL1 · стрелки/Enter или мышь');
      if (root.requestAnimationFrame) {
        rafId = root.requestAnimationFrame(frame);
      }
      return true;
    }

    function stop() {
      running = false;
      paused = false;
      if (rafId && root.cancelAnimationFrame) root.cancelAnimationFrame(rafId);
      rafId = 0;
    }

    /* T-248 / D-5: fallback-управление паузой/выходом (без C UI API);
     * в браузере P/Escape обрабатывает ui_layer через _mt_web_ui_key. */
    function pause() {
      if (!running || paused) return false;
      paused = true;
      if (rafId && root.cancelAnimationFrame) root.cancelAnimationFrame(rafId);
      rafId = 0;
      setStatus('Пауза · WebGL1 · P — продолжить, Esc — выход');
      logLine('пауза: P — продолжить, Esc — выход');
      return true;
    }

    function resume() {
      if (!running || !paused) return false;
      paused = false;
      lastTime = 0;
      statusUpdate();
      setStatus('Сцена запущена · WebGL1 · свободный полёт');
      logLine('пауза снята');
      if (root.requestAnimationFrame) rafId = root.requestAnimationFrame(frame);
      return true;
    }

    function exit() {
      if (!running) return false;
      running = false;
      paused = false;
      if (rafId && root.cancelAnimationFrame) root.cancelAnimationFrame(rafId);
      rafId = 0;
      setStatus('Выход из полёта · меню (перезагрузите страницу для нового запуска)');
      logLine('выход из полёта');
      return true;
    }

    function togglePause() {
      if (paused) return resume();
      return pause();
    }

    function handleKey(ev) {
      if (!ev || !running) return false;
      var t = ev.target;
      var tag = t && t.tagName ? String(t.tagName).toUpperCase() : '';
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return false;
      var code = ev.code || '';
      var key = ev.key || '';
      var uiKey = uiKeyFromCode(code, ev);
      var uiFn = cfn('_mt_web_ui_key');
      if (uiFn && uiKey) {
        if (ev.preventDefault) ev.preventDefault();
        uiFn(uiKey, 1, ev.repeat ? 1 : 0);
        return true;
      }
      if (code === 'KeyP' || key === 'p' || key === 'P' || key === 'з' || key === 'З') {
        if (ev.preventDefault) ev.preventDefault();
        togglePause();
        return true;
      }
      if (code === 'Escape' || key === 'Escape') {
        if (ev.preventDefault) ev.preventDefault();
        exit();
        return true;
      }
      return false;
    }

    function requestHid() {
      var fn = cfn('_mt_web_request_hid');
      var rc = fn ? fn() : -2;
      if (rc === 0) {
        logLine('WebHID: запрос устройства отправлен (выберите пульт в диалоге)');
      } else {
        var st = input && typeof input.status === 'function' ? input.status() : null;
        var msg = (st && st.lastError ? st.lastError :
                  'Chrome/Edge 110+, secure context (https/localhost)');
        logLine('WebHID недоступен: ' + msg);
        setStatus('WebHID недоступен: ' + msg);
      }
      return rc;
    }

    function saveSettings() {
      var fn = cfn('_mt_web_settings_save');
      var rc = fn ? fn() : -2;
      logLine(rc === 0 ? 'Настройки сохранены в localStorage' :
              'Ошибка сохранения настроек: ' + (lastError() || rc));
      return rc;
    }

    function onHide() {
      if (savedOnHide) return;
      savedOnHide = true;
      var fn = cfn('_mt_web_settings_save');
      if (fn) { try { fn(); } catch (e) {} }
    }

    function isPaused() {
      if (cfn('_mt_web_get_ui_info')) {
        var ui = readUiInfo();
        return !!(ui && ui.screen === UI_SCREEN_PAUSE);
      }
      return paused;
    }

    return {
      start: start,
      stop: stop,
      pause: pause,
      resume: resume,
      exit: exit,
      togglePause: togglePause,
      handleKey: handleKey,
      requestHid: requestHid,
      saveSettings: saveSettings,
      onHide: onHide,
      statusUpdate: statusUpdate,
      lastError: lastError,
      getUiInfo: readUiInfo,
      getHidInfo: readHidInfo,
      loadCatalog: loadCatalog,
      isRunning: function () { return running; },
      isPaused: isPaused,
      isDirectFlight: function () { return directFlight; }
    };
  }

  root.MTWebApp = { create: createApp };

  root.MTWebStart = function (module) {
    var app = createApp(module, {
      canvas: typeof document !== 'undefined' ? document.getElementById('canvas') : null,
      statusEl: typeof document !== 'undefined' ? document.getElementById('status') : null,
      logEl: typeof document !== 'undefined' ? document.getElementById('log') : null,
      errorEl: typeof document !== 'undefined' ? document.getElementById('error') : null
    });
    root.MTWebAppInstance = app;
    if (typeof document !== 'undefined') {
      var btnHid = document.getElementById('btn-hid');
      var btnSave = document.getElementById('btn-save');
      if (btnHid) btnHid.addEventListener('click', function () { app.requestHid(); });
      if (btnSave) btnSave.addEventListener('click', function () { app.saveSettings(); });
      window.addEventListener('beforeunload', function () { app.onHide(); });
      if (!root.MTWebInput) {
        window.addEventListener('keydown', function (ev) { app.handleKey(ev); });
      }
      document.addEventListener('visibilitychange', function () {
        if (document.hidden) app.onHide();
      });
    }
    return app.start(module).catch(function (e) {
      var errorEl = document.getElementById('error');
      if (errorEl) {
        errorEl.textContent = 'Ошибка запуска: ' + (e && e.message ? e.message : e);
        errorEl.style.display = 'block';
      }
      return false;
    });
  };
})(typeof globalThis !== 'undefined' ? globalThis : this);
