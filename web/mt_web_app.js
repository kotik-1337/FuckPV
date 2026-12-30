/* mt_web_app.js — T-231: сценарий браузерного запуска FuckPV.
 *
 * После инициализации WASM: runtime_init (WebGL1/ES100) → UI-ассеты
 * (assets/ui/*.r8, panels, icons через fetch → heap → _mt_web_asset_submit) →
 * пресет (presets/drone_5_freestyle.json) → уровень через существующий
 * MTWeb.loadLevelFromUrl (fetch-мост) → _mt_web_runtime_start → цикл кадров
 * requestAnimationFrame → _mt_web_frame(dt), статус/ошибки в HTML-оболочку.
 * Без npm-зависимостей; ошибки сети/памяти/формата показываются в #error.
 */
(function (root) {
  'use strict';

  var STRIKE_NAMES = [
    'ui_font_xs', 'ui_font_small', 'ui_font', 'ui_font_small_lg', 'ui_font_lg',
    'ui_font_2x', 'ui_font_small_2x', 'ui_font_3x', 'ui_font_small_3x'
  ];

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
    var statusFrames = 0;
    var savedOnHide = false;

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

    async function loadPreset() {
      var submit = cfn('_mt_web_preset_submit');
      if (!submit) return;
      var params = new URLSearchParams(root.location ? root.location.search : '');
      var presetUrl = params.get('preset') || 'presets/drone_5_freestyle.json';
      try {
        var bytes = await fetchArrayBuffer(presetUrl, false);
        var rc = submitBytes(null, bytes, '_mt_web_preset_submit');
        if (rc === 0) logLine('preset loaded: ' + presetUrl);
        else logLine('preset rejected (' + rc + '): ' + lastError());
      } catch (e) {
        logLine('preset fallback to default: ' + e.message);
      }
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
      var src = i32[6]; /* input_source: 0 auto,3 webhid,4 gamepad,5 keyboard,6 replay */
      var srcName = src === 3 ? 'WebHID' : src === 4 ? 'Gamepad' : src === 5 ? 'клавиатура' : ('#' + src);
      var fps = f32[14];
      setStatus(
        gfxInfo() +
        ' | кадров: ' + i32[3] +
        ' | FPS: ' + (fps > 0 ? fps.toFixed(0) : '—') +
        ' | тиков: ' + i32[5] +
        ' | ввод: ' + srcName +
        ' | OSD: ' + i32[7] +
        ' | UI: ' + i32[8] +
        ' | UI-ассеты: ' + (i32[9] ? 'да' : 'нет') +
        ' | storage: ' + (i32[10] | 0) + '/' + (i32[11] | 0)
      );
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
      statusFrames++;
      if (statusFrames % 15 === 0) statusUpdate();
      rafId = root.requestAnimationFrame(frame);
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
      setStatus('Загрузка UI-ассетов и пресета…');
      await loadUiAssets(mod);
      await loadPreset();
      var params = new URLSearchParams(root.location ? root.location.search : '');
      var levelUrl = params.get('level') || 'levels/race_ring/race_ring.mtlvl';
      setStatus('Загрузка уровня ' + levelUrl + '…');
      if (!bridge || typeof bridge.loadLevelFromUrl !== 'function') {
        showError('JS-мост mt_web_bridge.js не загружен');
        return false;
      }
      var res = await bridge.loadLevelFromUrl(levelUrl, mod);
      if (!res || !res.ok) {
        var code = res ? res.code : 'error';
        showError('Ошибка загрузки уровня: ' + code + ' — ' + (res ? res.error : 'нет ответа') +
                  (res && res.detail ? ' (' + res.detail + ')' : ''));
        logLine(JSON.stringify(res));
        return false;
      }
      logLine('level loaded: ' + (res.name || levelUrl) + ' tris=' + res.tri_count +
              ' verts=' + res.vertex_count + ' bytes=' + res.image_bytes);
      var startFn = cfn('_mt_web_runtime_start');
      rc = startFn ? startFn() : -2;
      if (rc !== 0) {
        showError('Не удалось запустить сцену (' + rc + '): ' + (lastError() || 'ошибка конфигурации'));
        return false;
      }
      statusUpdate();
      running = true;
      paused = false;
      lastTime = 0;
      setStatus('Сцена запущена · WebGL1 · свободный полёт');
      if (root.requestAnimationFrame) {
        rafId = root.requestAnimationFrame(frame);
      }
      return true;
    }

    function stop() {
      running = false;
      paused = false;
      if (rafId && root.cancelAnimationFrame) root.cancelAnimationFrame(rafId);
    }

    /* T-248 / D-5: минимальные пауза/возобновление/выход (P / Escape). */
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
        logLine('WebHID недоступен: ' + (st && st.lastError ? st.lastError :
                 'Chrome/Edge 110+, secure context (https/localhost)'));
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
      isRunning: function () { return running; },
      isPaused: function () { return paused; }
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
      window.addEventListener('keydown', function (ev) { app.handleKey(ev); });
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
