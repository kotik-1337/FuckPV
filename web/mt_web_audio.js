/* mt_web_audio.js — T-259: WebAudio-мост as_render (WASM, 48 кГц stereo).
 *
 * Выбор пути:
 *   1. AudioWorklet 'mt-web-audio' + MessagePort-очередь готовых блоков
 *      (render на main-потоке в WASM, transferable Float32Array, без SAB и
 *      COOP/COEP). Работает в однопоточной сборке mt_web.
 *   2. Fallback: ScriptProcessorNode (createScriptProcessor 1024) — если
 *      AudioWorklet/addModule недоступны или отклонены браузером.
 *   3. При отсутствии AudioContext/устройства/несовпадении sampleRate != 48000
 *      аудио помечается unavailable и НИКОГДА не ломает игру/e2e.
 *
 * Autoplay policy: AudioContext создаётся при ensure(), resume() вызывается по
 * первому пользовательскому жесту (pointerdown/keydown/mousedown/touchstart,
 * capture) и при активации вывода. Headless/беззвучный Chrome: ошибки не
 * бросаются наружу, состояние видно в status().
 *
 * Громкость/пауза: GainNode плавно (20–30 мс) глушит/восстанавливает вывод;
 * фактическое условие вывода (enabled/flight/focus/visibility/pause/menu)
 * считает C-рантайм (mt_web_get_audio_info.output_active), сюда оно приходит
 * через аудио-инфо; as_set_muted(1) синхронизирован в C.
 *
 * UMD (browser: window.MTWebAudio, Node: module.exports), без npm-зависимостей.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.MTWebAudio = factory();
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var INFO_WORDS = 65; /* T-266: + os_setting (388 Б) */
  var INFO_BYTES = 388; /* sizeof(mt_web_audio_info) (T-262/T-266: motors/props, os_factor, os_setting) */
  var SAMPLE_RATE = 48000;
  var CHANNELS = 2;
  var WORKLET_CHUNK = 512;   /* ~10.67 мс; Low block_frames=512 */
  var SCRIPT_CHUNK = 1024;   /* ~21.33 мс; fallback ScriptProcessor */
  var TARGET_SECONDS = 0.032; /* 3 × 512 фреймов ≈ 32 мс очереди */
  var MAX_CHUNKS_PER_TICK = 8;
  var FADE_IN_S = 0.02;
  var FADE_OUT_S = 0.03;

  /* Индексы полей mt_web_audio_info (int32/uint32, 4 байта; см. mt_web.h). */
  var I = {
    size: 0, initialized: 1, enabled: 2, output_active: 3, muted: 4, paused: 5,
    visible: 6, window_focus: 7, mute_unfocused: 8, flight_active: 9,
    profile: 10, profile_target: 11, quality_ui: 12, channels: 13, block_frames: 14,
    sample_rate: 15, master_pct: 16, motors_pct: 17, props_pct: 18, wind_pct: 19,
    beeps_pct: 20, beep_profile_ui: 21, beep_firmware: 22, beep_strength: 23,
    desc_blades0: 24, desc_pole_pairs0: 25, desc_pwm_khz0: 26, desc_spin_dir0: 27,
    desc_startup_enable: 28, desc_beacon_enable: 29, desc_sets: 30, config_rev: 31,
    last_error_code: 32, render_calls: 33, render_frames: 34, telemetry_pushes: 35,
    event_pushes: 36, impact_pushes: 37, beeper_triggers: 38, events_startup: 39,
    events_arm: 40, events_disarm: 41, events_respawn: 42, events_beacon: 43,
    as_blocks_rendered: 44, as_events_processed: 45, as_dropped_events: 46,
    as_dropped_impacts: 47, as_underruns: 48, as_active_voices: 49,
    as_limiter_blocks: 50, armed: 51, startup_sent: 52, last_event_type: 53,
    last_impact_milli: 54, desc_prop_dia_mm: 55, desc_prop_pitch_mm: 56,
    desc_rpm_max0: 57, desc_motor_gain_permille: 58, desc_prop_gain_permille: 59,
    desc_wind_gain_coeff_micro: 60, master_gain_permille: 61,
    desc_beep_source: 62, os_factor: 63, os_setting: 64
  };
  var INFO_ERROR_OFFSET = INFO_WORDS * 4; /* 260 байт (T-266: + os_setting) */

  function create(env) {
    env = env || (typeof globalThis !== 'undefined' ? globalThis : {});
    var rootObj = env.root || (typeof globalThis !== 'undefined' ? globalThis : null);
    var mod = env.module || null;
    var AudioCtor = env.AudioContext || env.webkitAudioContext ||
      (rootObj && (rootObj.AudioContext || rootObj.webkitAudioContext)) || null;
    var WorkletNodeCtor = env.AudioWorkletNode ||
      (rootObj && rootObj.AudioWorkletNode) || null;
    var workletUrl = env.workletUrl || 'mt_web_audio_worklet.js';
    var manualTimer = !!env.manualTimer;
    var setIntervalFn = env.setInterval ||
      (rootObj && rootObj.setInterval ? rootObj.setInterval.bind(rootObj) : null) ||
      (typeof setInterval === 'function' ? setInterval : null);
    var clearIntervalFn = env.clearInterval ||
      (rootObj && rootObj.clearInterval ? rootObj.clearInterval.bind(rootObj) : null) ||
      (typeof clearInterval === 'function' ? clearInterval : null);
    var addListener = env.addEventListener ||
      (rootObj && rootObj.addEventListener ? rootObj.addEventListener.bind(rootObj) : null);

    var ctx = null;
    var gain = null;
    var workletNode = null;
    var scriptNode = null;
    var mode = 'none'; /* none | worklet | script | unavailable */
    var state = 'uninitialized'; /* uninitialized | suspended | running | closed | unavailable */
    var contextClosed = false;
    var sampleRate = 0;
    var error = '';
    var workletError = '';
    var initPromise = null;
    var timer = 0;
    var activeFlag = false;
    var unlocked = false;
    var gestureBound = false;
    var generation = 0;
    var playbackEndTime = 0;
    var infoPtr = 0;
    var lastInfo = null;
    var lastInfoError = '';
    var targetSeconds = TARGET_SECONDS;

    var stats = {
      renderCalls: 0,
      renderErrors: 0,
      framesRendered: 0,
      chunksPosted: 0,
      workletUnderruns: 0,
      workletQueue: 0,
      workletMaxQueue: 0,
      workletBlocksPlayed: 0,
      scriptCallbacks: 0,
      scriptSilent: 0,
      scriptUnderruns: 0,
      resumeAttempts: 0,
      resumePromises: 0
    };

    function setError(msg) {
      if (!msg) return;
      error = String(msg);
    }

    function decodeCString(heap, ptr, byteLen) {
      var end = ptr;
      var limit = Math.min(ptr + byteLen, heap.length);
      while (end < limit && heap[end] !== 0) end++;
      var sub = heap.subarray(ptr, end);
      if (typeof TextDecoder !== 'undefined') {
        try { return new TextDecoder('utf-8').decode(sub); } catch (e) {}
      }
      var out = '';
      for (var i = 0; i < sub.length; i++) out += String.fromCharCode(sub[i]);
      return out;
    }

    function readInfo() {
      if (!mod || typeof mod._mt_web_get_audio_info !== 'function') return null;
      try {
        if (!infoPtr) infoPtr = mod._malloc(INFO_BYTES);
        if (!infoPtr) return null;
        var heap = mod.HEAPU8;
        if (!heap) return null;
        var i32 = new Int32Array(heap.buffer, infoPtr, INFO_WORDS);
        i32[0] = INFO_BYTES;
        var rc = mod._mt_web_get_audio_info(infoPtr);
        if (rc !== 0) {
          lastInfoError = 'get_audio_info rc=' + rc;
          return null;
        }
        heap = mod.HEAPU8;
        i32 = new Int32Array(heap.buffer, infoPtr, INFO_WORDS);
        var o = {};
        for (var k in I) {
          if (Object.prototype.hasOwnProperty.call(I, k)) o[k] = i32[I[k]];
        }
        o.last_error = decodeCString(heap, infoPtr + INFO_ERROR_OFFSET, 128);
        o.rc = 0;
        lastInfoError = '';
        lastInfo = o;
        return o;
      } catch (e) {
        lastInfoError = String(e && e.message ? e.message : e);
        return null;
      }
    }

    function rampGain(target) {
      if (!gain || !ctx) return;
      try {
        var t = (typeof ctx.currentTime === 'number') ? ctx.currentTime : 0;
        var g = gain.gain;
        if (!g) return;
        if (typeof g.cancelScheduledValues === 'function') g.cancelScheduledValues(t);
        if (typeof g.setValueAtTime === 'function') g.setValueAtTime(g.value || 0, t);
        var dest = target > 0 ? 1 : 0;
        var dt = target > 0 ? FADE_IN_S : FADE_OUT_S;
        if (typeof g.linearRampToValueAtTime === 'function') {
          g.linearRampToValueAtTime(dest, t + dt);
        } else if (typeof g.setTargetAtTime === 'function') {
          g.setTargetAtTime(dest, t, dt / 3);
        } else {
          g.value = dest;
        }
      } catch (e) {
        try { if (gain.gain) gain.gain.value = target > 0 ? 1 : 0; } catch (e2) {}
      }
    }

    function renderChunk(frames) {
      if (!mod || typeof mod._mt_web_audio_render !== 'function') {
        stats.renderErrors++;
        return null;
      }
      var ptr;
      try {
        ptr = mod._mt_web_audio_render(frames);
      } catch (e) {
        stats.renderErrors++;
        setError('audio render: ' + (e && e.message ? e.message : e));
        return null;
      }
      if (!ptr) {
        stats.renderErrors++;
        return null;
      }
      var heap = mod.HEAPF32;
      if (!heap) {
        stats.renderErrors++;
        return null;
      }
      var base = ptr >>> 2;
      var need = frames * CHANNELS;
      if (base < 0 || base + need > heap.length) {
        stats.renderErrors++;
        return null;
      }
      var out = new Float32Array(need);
      out.set(heap.subarray(base, base + need));
      stats.renderCalls++;
      stats.framesRendered += frames;
      return out;
    }

    function postWorkletPush(samples, frames) {
      if (!workletNode || !workletNode.port) return false;
      try {
        workletNode.port.postMessage({
          type: 'push', generation: generation, frames: frames, samples: samples
        }, [samples.buffer]);
        stats.chunksPosted++;
        return true;
      } catch (e) {
        setError('worklet post: ' + (e && e.message ? e.message : e));
        return false;
      }
    }

    function workletOnMessage(ev) {
      var msg = ev && ev.data ? ev.data : null;
      if (!msg || msg.type !== 'stats') return;
      if (typeof msg.underruns === 'number') stats.workletUnderruns = msg.underruns;
      if (typeof msg.queue === 'number') stats.workletQueue = msg.queue;
      if (typeof msg.maxQueue === 'number') stats.workletMaxQueue = msg.maxQueue;
      if (typeof msg.blocksPlayed === 'number') stats.workletBlocksPlayed = msg.blocksPlayed;
    }

    function onScriptProcess(ev) {
      stats.scriptCallbacks++;
      var out = ev && ev.outputBuffer ? ev.outputBuffer : null;
      var ch0 = out && out.getChannelData ? out.getChannelData(0) : null;
      var ch1 = out && out.numberOfChannels > 1 && out.getChannelData ? out.getChannelData(1) : null;
      if (!ch0) return;
      var frames = ch0.length;
      var canPlay = activeFlag && ctx && ctx.state === 'running' && lastInfo &&
        lastInfo.output_active && lastInfo.enabled && !contextClosed;
      if (!canPlay) {
        ch0.fill(0);
        if (ch1) ch1.fill(0);
        stats.scriptSilent++;
        return;
      }
      var samples = renderChunk(frames);
      if (!samples) {
        ch0.fill(0);
        if (ch1) ch1.fill(0);
        stats.scriptUnderruns++;
        return;
      }
      for (var i = 0; i < frames; i++) {
        ch0[i] = samples[i * 2];
        if (ch1) ch1[i] = samples[i * 2 + 1];
      }
    }

    function fillWorklet() {
      if (!workletNode || !workletNode.port || !ctx || ctx.state !== 'running') return;
      var now = (typeof ctx.currentTime === 'number') ? ctx.currentTime : 0;
      if (!(playbackEndTime > now)) playbackEndTime = now;
      var posted = 0;
      while (playbackEndTime < now + targetSeconds && posted < MAX_CHUNKS_PER_TICK) {
        var samples = renderChunk(WORKLET_CHUNK);
        if (!samples) break;
        if (!postWorkletPush(samples, WORKLET_CHUNK)) break;
        playbackEndTime += WORKLET_CHUNK / SAMPLE_RATE;
        posted++;
      }
    }

    function tryResume() {
      if (!ctx || contextClosed) return;
      if (ctx.state === 'running') {
        state = 'running';
        unlocked = true;
        return;
      }
      if (typeof ctx.resume !== 'function') return;
      stats.resumeAttempts++;
      try {
        var p = ctx.resume();
        stats.resumePromises++;
        if (p && typeof p.then === 'function') {
          p.then(function () {
            if (ctx) { state = ctx.state || 'running'; unlocked = true; }
            feedTick();
          }, function (e) {
            setError('audio resume: ' + (e && e.message ? e.message : e));
          });
        } else {
          state = ctx.state || state;
          unlocked = true;
        }
      } catch (e) {
        setError('audio resume: ' + (e && e.message ? e.message : e));
      }
    }

    function unlock() {
      if (!ctx) {
        ensure();
        return;
      }
      tryResume();
    }

    function bindGesture() {
      if (gestureBound || !addListener) return;
      gestureBound = true;
      var types = ['pointerdown', 'mousedown', 'keydown', 'touchstart'];
      for (var i = 0; i < types.length; i++) {
        try {
          addListener(types[i], function () {
            if (!unlocked || (ctx && ctx.state !== 'running')) {
              unlocked = true;
              tryResume();
            }
          }, true);
        } catch (e) {}
      }
    }

    function ensureInactive() {
      if (!activeFlag) {
        if (gain) rampGain(0);
        return;
      }
      activeFlag = false;
      rampGain(0);
      /* Очередь worklet доигрывает уже поставленные блоки под ramp GainNode;
       * новые блоки не шлём. ScriptProcessor сам выдаёт нули при !activeFlag. */
    }

    function ensureActive() {
      if (!ctx || contextClosed || mode === 'none') return;
      if (!activeFlag) {
        activeFlag = true;
        generation++;
        playbackEndTime = (typeof ctx.currentTime === 'number') ? ctx.currentTime : 0;
        if (mode === 'worklet' && workletNode && workletNode.port) {
          try { workletNode.port.postMessage({ type: 'clear', generation: generation }); } catch (e) {}
        }
        rampGain(1);
      }
      if (ctx.state !== 'running') tryResume();
    }

    function feedTick() {
      if (contextClosed) return;
      if (!ctx) return;
      var info = readInfo();
      var active = !!(info && info.initialized && info.enabled && info.output_active);
      if (ctx.state && ctx.state !== state) state = ctx.state;
      if (active) {
        ensureActive();
        if (mode === 'worklet') fillWorklet();
      } else {
        ensureInactive();
      }
    }

    function startTimer() {
      if (manualTimer || timer || !setIntervalFn) return;
      timer = setIntervalFn(feedTick, 10);
    }

    function stopTimer() {
      if (!timer) return;
      try {
        if (clearIntervalFn) clearIntervalFn(timer);
      } catch (e) {}
      timer = 0;
    }

    function buildNodes() {
      gain = null;
      workletNode = null;
      scriptNode = null;
      try {
        if (typeof ctx.createGain === 'function') {
          gain = ctx.createGain();
          gain.gain.value = 0;
          if (typeof gain.connect === 'function') gain.connect(ctx.destination);
        }
      } catch (e) {
        setError('gain: ' + (e && e.message ? e.message : e));
        gain = null;
      }
      var dest = gain || ctx.destination;
      var workletOk = false;
      if (ctx.audioWorklet && typeof ctx.audioWorklet.addModule === 'function' && WorkletNodeCtor) {
        try {
          var modPromise = ctx.audioWorklet.addModule(workletUrl);
          var afterModule = function () {
            try {
              var wn = new WorkletNodeCtor(ctx, 'mt-web-audio', {
                numberOfInputs: 0,
                numberOfOutputs: 1,
                outputChannelCount: [CHANNELS]
              });
              if (wn.port) wn.port.onmessage = workletOnMessage;
              if (typeof wn.connect === 'function') wn.connect(dest);
              workletNode = wn;
              mode = 'worklet';
              state = ctx.state || state;
              startTimer();
              feedTick();
              return status();
            } catch (e) {
              workletError = 'AudioWorkletNode: ' + (e && e.message ? e.message : e);
            }
            return fallbackScript(dest);
          };
          if (modPromise && typeof modPromise.then === 'function') {
            return modPromise.then(afterModule, function (e) {
              workletError = 'addModule: ' + (e && e.message ? e.message : e);
              return fallbackScript(dest);
            });
          }
          return Promise.resolve(afterModule());
        } catch (e) {
          workletError = 'addModule: ' + (e && e.message ? e.message : e);
        }
      } else {
        workletError = 'AudioWorklet недоступен';
      }
      return Promise.resolve(fallbackScript(dest));
    }

    function fallbackScript(dest) {
      try {
        if (typeof ctx.createScriptProcessor !== 'function') {
          mode = 'unavailable';
          state = 'unavailable';
          setError(workletError ? workletError + '; ScriptProcessor недоступен' :
            'ScriptProcessor недоступен');
          return status();
        }
        var sn = ctx.createScriptProcessor(SCRIPT_CHUNK, 0, CHANNELS);
        sn.onaudioprocess = onScriptProcess;
        if (typeof sn.connect === 'function') sn.connect(dest);
        scriptNode = sn;
        mode = 'script';
        state = ctx.state || state;
        startTimer();
        feedTick();
        return status();
      } catch (e) {
        mode = 'unavailable';
        state = 'unavailable';
        setError('ScriptProcessor: ' + (e && e.message ? e.message : e));
        return status();
      }
    }

    function init() {
      if (initPromise) return initPromise;
      if (!AudioCtor) {
        mode = 'unavailable';
        state = 'unavailable';
        setError('AudioContext недоступен');
        initPromise = Promise.resolve(status());
        return initPromise;
      }
      var c = null;
      try {
        c = new AudioCtor({ sampleRate: SAMPLE_RATE, latencyHint: 'interactive' });
      } catch (eOpt) {
        try { c = new AudioCtor(); } catch (e2) {
          mode = 'unavailable';
          state = 'unavailable';
          setError('AudioContext: ' + (e2 && e2.message ? e2.message : e2));
          initPromise = Promise.resolve(status());
          return initPromise;
        }
      }
      ctx = c;
      sampleRate = (typeof ctx.sampleRate === 'number') ? ctx.sampleRate : 0;
      if (sampleRate !== SAMPLE_RATE) {
        setError('AudioContext sampleRate=' + sampleRate + ', требуется 48000');
        try { if (typeof ctx.close === 'function') ctx.close(); } catch (e) {}
        ctx = null;
        mode = 'unavailable';
        state = 'unavailable';
        initPromise = Promise.resolve(status());
        return initPromise;
      }
      state = ctx.state || 'suspended';
      try {
        ctx.onstatechange = function () {
          if (!ctx) return;
          state = ctx.state || state;
          if (state === 'running' && activeFlag && mode === 'worklet') fillWorklet();
        };
      } catch (e) {}
      bindGesture();
      initPromise = Promise.resolve(buildNodes()).then(function () {
        return status();
      });
      return initPromise;
    }

    function ensure() {
      if (!initPromise) return init();
      return initPromise;
    }

    function status() {
      var info = readInfo();
      var st = info || lastInfo;
      return {
        mode: mode,
        state: contextClosed ? 'closed' : state,
        contextState: contextClosed ? 'closed' : (ctx ? (ctx.state || state) : state),
        sampleRate: sampleRate,
        available: mode !== 'unavailable' && mode !== 'none' && !contextClosed,
        active: activeFlag,
        unlocked: unlocked,
        error: error,
        workletError: workletError,
        infoError: lastInfoError,
        workletReady: mode === 'worklet',
        contextClosed: contextClosed,
        renderCalls: stats.renderCalls,
        renderErrors: stats.renderErrors,
        framesRendered: stats.framesRendered,
        chunksPosted: stats.chunksPosted,
        workletUnderruns: stats.workletUnderruns,
        workletQueue: stats.workletQueue,
        workletMaxQueue: stats.workletMaxQueue,
        workletBlocksPlayed: stats.workletBlocksPlayed,
        scriptCallbacks: stats.scriptCallbacks,
        scriptSilent: stats.scriptSilent,
        scriptUnderruns: stats.scriptUnderruns,
        resumeAttempts: stats.resumeAttempts,
        resumePromises: stats.resumePromises,
        info: st
      };
    }

    function shutdown() {
      activeFlag = false;
      stopTimer();
      try {
        if (workletNode) {
          if (workletNode.port) workletNode.port.onmessage = null;
          if (typeof workletNode.disconnect === 'function') workletNode.disconnect();
        }
      } catch (e) {}
      try {
        if (scriptNode) {
          scriptNode.onaudioprocess = null;
          if (typeof scriptNode.disconnect === 'function') scriptNode.disconnect();
        }
      } catch (e) {}
      try { if (gain && typeof gain.disconnect === 'function') gain.disconnect(); } catch (e) {}
      workletNode = null;
      scriptNode = null;
      gain = null;
      if (ctx && typeof ctx.close === 'function') {
        try {
          var p = ctx.close();
          if (p && typeof p.catch === 'function') p.catch(function () {});
        } catch (e) {}
      }
      ctx = null;
      contextClosed = true;
      state = 'closed';
      mode = mode === 'unavailable' ? 'unavailable' : 'none';
    }

    function setModule(module) {
      mod = module || null;
      return mod;
    }

    return {
      ensure: ensure,
      init: init,
      setModule: setModule,
      unlock: unlock,
      sync: feedTick,
      tick: feedTick,
      status: status,
      shutdown: shutdown,
      readInfo: readInfo,
      _renderChunk: renderChunk,
      _setTargetSeconds: function (s) { if (s > 0) targetSeconds = s; },
      _getInfoPtr: function () { return infoPtr; },
      INFO_WORDS: INFO_WORDS,
      INFO_BYTES: INFO_BYTES
    };
  }

  return {
    create: create,
    INFO_WORDS: INFO_WORDS,
    INFO_BYTES: INFO_BYTES,
    SAMPLE_RATE: SAMPLE_RATE,
    CHANNELS: CHANNELS,
    WORKLET_CHUNK: WORKLET_CHUNK,
    SCRIPT_CHUNK: SCRIPT_CHUNK
  };
});
