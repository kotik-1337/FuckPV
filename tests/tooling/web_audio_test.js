#!/usr/bin/env node
/* web_audio_test.js — T-259: Node-тесты web/mt_web_audio.js (без npm).
 * Мокает WASM-модуль (mt_web_get_audio_info/_mt_web_audio_render) и
 * AudioContext/AudioWorkletNode/ScriptProcessor; проверяет AudioWorklet-путь,
 * fallback, autoplay/resume, mute/ramp, shutdown и ошибки без устройства. */
'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');

let checks = 0;
function check(cond, msg) {
  checks++;
  if (!cond) throw new Error('FAIL: ' + msg);
}

const audioPath = process.argv[2];
const workletPath = process.argv[3];
const mod = require(path.resolve(audioPath));
const workletText = fs.readFileSync(path.resolve(workletPath), 'utf8');

check(typeof mod.create === 'function', 'audio: create()');
check(mod.INFO_BYTES === 388 && mod.INFO_WORDS === 65, 'audio: INFO 388/65 (T-266)');
check(mod.SAMPLE_RATE === 48000 && mod.CHANNELS === 2, 'audio: 48000/2ch');
for (const tok of ['AudioWorkletProcessor', 'registerProcessor', 'mt-web-audio', 'underruns', 'postMessage']) {
  check(workletText.indexOf(tok) >= 0, 'worklet содержит ' + tok);
}

function makeMockModule() {
  const heap = new Uint8Array(16384);
  const f32 = new Float32Array(heap.buffer);
  const state = {
    enabled: 1, outputActive: 1, flight: 1, initialized: 1, profile: 0,
    masterPct: 70, motorsPct: 70, propsPct: 100, blockFrames: 512, rev: 1, error: 'none',
    osFactor: 2, osSetting: 0, renderResult: 4096 /* byte offset */, renderCalls: 0, renderNull: false
  };
  const infoPtr = 512;
  const mod = {
    HEAPU8: heap, HEAPF32: f32, state, infoPtr,
    _malloc(bytes) { return bytes <= 388 ? infoPtr : 0; },
    _free() {},
    _mt_web_get_audio_info(ptr) {
      const i32 = new Int32Array(heap.buffer, ptr, 65);
      i32.fill(0);
      i32[0] = 388;
      i32[1] = state.initialized; i32[2] = state.enabled; i32[3] = state.outputActive;
      i32[4] = state.outputActive ? 0 : 1; i32[9] = state.flight;
      i32[10] = state.profile; i32[11] = state.profile; i32[13] = 2;
      i32[14] = state.blockFrames; i32[15] = 48000; i32[16] = state.masterPct;
      i32[17] = state.motorsPct; i32[18] = state.propsPct;
      i32[31] = state.rev; i32[63] = state.osFactor; i32[64] = state.osSetting;
      const bytes = new TextEncoder().encode(state.error);
      heap.fill(0, ptr + 260, ptr + 388);
      heap.set(bytes.subarray(0, 127), ptr + 260);
      return 0;
    },
    _mt_web_audio_render(frames) {
      state.renderCalls++;
      if (state.renderNull || frames === 0 || frames > 2048) return 0;
      const base = 1024; /* float index */
      for (let i = 0; i < frames * 2; i++) f32[base + i] = (i % 17) / 100.0;
      return base * 4;
    }
  };
  return mod;
}

function makeFakeEnv(mod, opts) {
  opts = opts || {};
  const listeners = {};
  let context = null;
  class FakeParam {
    constructor() { this.value = 0; this.events = []; }
    cancelScheduledValues(t) { this.events.push(['cancel', t]); }
    setValueAtTime(v, t) { this.value = v; this.events.push(['set', v, t]); }
    linearRampToValueAtTime(v, t) { this.events.push(['ramp', v, t]); this.rampedTo = v; }
    setTargetAtTime(v) { this.events.push(['target', v]); this.rampedTo = v; }
  }
  class FakeGain {
    constructor(ctx) { this.ctx = ctx; this.gain = new FakeParam(); this.connected = false; }
    connect(dest) { this.connected = true; this.dest = dest; }
    disconnect() { this.connected = false; }
  }
  class FakeWorkletNode {
    constructor(ctx, name, options) {
      this.ctx = ctx; this.name = name; this.options = options;
      this.connected = false; this.messages = [];
      const self = this;
      this.port = {
        onmessage: null,
        postMessage(msg, transfer) {
          self.messages.push({ msg, transfer: transfer || null });
          if (msg.type === 'clear' && self.port.onmessage) {
            self.port.onmessage({ data: { type: 'stats', generation: msg.generation, underruns: 0, queue: 0, blocksPlayed: 0 } });
          }
        }
      };
    }
    connect(dest) { this.connected = true; this.dest = dest; }
    disconnect() { this.connected = false; }
  }
  class FakeScriptNode {
    constructor(ctx, bufferSize, inputs, outputs) {
      this.ctx = ctx; this.bufferSize = bufferSize; this.connected = false;
      this.onaudioprocess = null;
    }
    connect(dest) { this.connected = true; this.dest = dest; }
    disconnect() { this.connected = false; }
  }
  class FakeAudioContext {
    constructor(options) {
      context = this;
      this.options = options;
      this.sampleRate = opts.sampleRate || 48000;
      this.state = 'suspended';
      this.currentTime = 0;
      this.destination = { name: 'destination' };
      this.resumeCount = 0;
      this.closeCount = 0;
      this.gains = [];
      this.audioWorklet = opts.noWorklet ? undefined : {
        addModuleCalls: [],
        addModule(url) {
          this.addModuleCalls.push(url);
          if (opts.workletReject) return Promise.reject(new Error('worklet reject'));
          return Promise.resolve();
        }
      };
      this.scriptNodes = [];
      this.workletNodes = [];
      this.onstatechange = null;
    }
    createGain() { const g = new FakeGain(this); this.gains.push(g); return g; }
    createScriptProcessor(buf, ins, outs) {
      const s = new FakeScriptNode(this, buf, ins, outs);
      this.scriptNodes.push(s);
      return s;
    }
    resume() {
      this.resumeCount++;
      if (opts.resumeReject) return Promise.reject(new Error('autoplay blocked'));
      this.state = 'running';
      if (this.onstatechange) this.onstatechange();
      return Promise.resolve();
    }
    close() {
      this.closeCount++;
      this.state = 'closed';
      return Promise.resolve();
    }
  }
  class FakeWorkletNodeCtor extends FakeWorkletNode {
    constructor(ctx, name, options) {
      super(ctx, name, options);
      ctx.workletNodes.push(this);
    }
  }
  const env = {
    module: mod,
    root: null,
    manualTimer: true,
    AudioContext: opts.noAudioContext ? undefined : FakeAudioContext,
    AudioWorkletNode: opts.noWorklet ? undefined : FakeWorkletNodeCtor,
    workletUrl: 'mt_web_audio_worklet.js',
    addEventListener(type, fn, capture) {
      listeners[type] = listeners[type] || [];
      listeners[type].push(fn);
    }
  };
  env._listeners = listeners;
  env._getContext = () => context;
  env.FakeAudioContext = FakeAudioContext;
  return env;
}

async function main() {
  const mod1 = makeMockModule();
  const env1 = makeFakeEnv(mod1);
  const a = mod.create(env1);
  let st = await a.ensure();
  check(st.mode === 'worklet', 'worklet: выбран AudioWorklet-путь');
  check(st.sampleRate === 48000, 'worklet: context rate 48000');
  check(st.info && st.info.output_active === 1, 'info: output_active прочитан');
  check(st.info && st.info.motors_pct === 70 && st.info.props_pct === 100 &&
        st.info.master_pct === 70 && st.info.os_factor === 2 && st.info.os_setting === 0 &&
        st.info.last_error === 'none',
        'info T-266: motors_pct/props_pct/os_factor/os_setting/last_error@260');
  mod1.state.motorsPct = 65;
  mod1.state.propsPct = 95;
  mod1.state.osFactor = 8;
  a.tick();
  check(a.status().info && a.status().info.motors_pct === 65 &&
        a.status().info.props_pct === 95 && a.status().info.os_factor === 8,
        'info T-262: motors/props/os_factor обновляются из C');
  mod1.state.motorsPct = 70;
  mod1.state.propsPct = 100;
  mod1.state.osFactor = 2;
  const ctx = env1._getContext();
  check(ctx.resumeCount >= 1, 'autoplay: resume запрошен при ensure/tick');
  check(ctx.audioWorklet.addModuleCalls.length === 1 &&
        ctx.audioWorklet.addModuleCalls[0] === 'mt_web_audio_worklet.js', 'worklet: addModule URL');
  check(ctx.workletNodes.length === 1 && ctx.workletNodes[0].name === 'mt-web-audio',
        'worklet: node mt-web-audio создан');
  check(ctx.gains.length === 1 && ctx.gains[0].connected, 'worklet: gain -> destination');
  a.tick();
  check(ctx.resumeCount >= 1, 'autoplay: resume запрошен при активном выводе');
  await Promise.resolve(); await Promise.resolve();
  check(ctx.state === 'running', 'autoplay: context running после resume');
  a.tick();
  const node = ctx.workletNodes[0];
  const pushes = node.messages.filter(m => m.msg.type === 'push');
  check(pushes.length >= 1, 'worklet: блоки as_render отправлены');
  check(pushes[0].msg.frames === 512 && pushes[0].msg.samples.length === 1024,
        'worklet: 512 stereo фреймов');
  check(Math.abs(pushes[0].msg.samples[1] - 1 / 100) < 1e-6,
        'worklet: interleaved выборка из HEAPF32');
  check(pushes[0].transfer && pushes[0].transfer.length === 1, 'worklet: transferable buffer');
  check(mod1.state.renderCalls >= 1, 'worklet: as_render вызван');
  check(a.status().chunksPosted >= 1 && a.status().framesRendered >= 512, 'status: счётчики рендера');
  check(ctx.gains[0].gain.rampedTo === 1, 'gain: ramp к 1 при активации');

  /* Выключение вывода: mute/ramp к 0, новые блоки не отправляются. */
  const pushesBefore = pushes.length;
  mod1.state.outputActive = 0;
  a.tick();
  check(a.status().active === false, 'mute: active=false при output_active=0');
  check(ctx.gains[0].gain.rampedTo === 0, 'mute: gain ramp к 0');
  a.tick();
  const pushesAfter = node.messages.filter(m => m.msg.type === 'push').length;
  check(pushesAfter === pushesBefore, 'mute: новые блоки не отправляются');
  mod1.state.outputActive = 1;
  a.tick();
  check(ctx.gains[0].gain.rampedTo === 1, 'resume: gain ramp к 1');
  check(node.messages.some(m => m.msg.type === 'clear'), 'resume: worklet queue clear');
  a.tick();
  check(node.messages.filter(m => m.msg.type === 'push').length > pushesAfter,
        'resume: отправка блоков возобновлена');

  /* Ошибка рендера не бросает исключение. */
  mod1.state.renderNull = true;
  check(a._renderChunk(16) === null, 'render error: NULL от as_render');
  check(a.status().renderErrors > 0, 'render error: счётчик увеличен');
  mod1.state.renderNull = false;

  a.shutdown();
  st = a.status();
  check(st.contextClosed === true && st.contextState === 'closed' && ctx.closeCount === 1,
        'shutdown: context закрыт');
  check(ctx.workletNodes[0].connected === false, 'shutdown: node отключён');

  /* Fallback ScriptProcessorNode (AudioWorklet недоступен). */
  const mod2 = makeMockModule();
  const env2 = makeFakeEnv(mod2, { noWorklet: true });
  const b = mod.create(env2);
  st = await b.ensure();
  const ctx2 = env2._getContext();
  check(st.mode === 'script' && st.workletReady === false, 'fallback: ScriptProcessor выбран');
  check(ctx2.scriptNodes.length === 1 && ctx2.scriptNodes[0].bufferSize === 1024,
        'fallback: createScriptProcessor(1024)');
  ctx2.state = 'running';
  b.tick();
  const sn = ctx2.scriptNodes[0];
  const out = {
    numberOfChannels: 2,
    ch: [new Float32Array(1024), new Float32Array(1024)],
    getChannelData(i) { return this.ch[i]; }
  };
  sn.onaudioprocess({ outputBuffer: out });
  check(b.status().scriptCallbacks === 1, 'fallback: onaudioprocess вызван');
  check(out.ch[0][0] === 0 && Math.abs(out.ch[0][1] - 2 / 100) < 1e-6 &&
        Math.abs(out.ch[1][0] - 1 / 100) < 1e-6 &&
        Math.abs(out.ch[1][1] - 3 / 100) < 1e-6, 'fallback: stereo вывод as_render');
  mod2.state.outputActive = 0;
  b.tick();
  sn.onaudioprocess({ outputBuffer: out });
  check(out.ch[0][0] === 0 && out.ch[1][0] === 0, 'fallback: тишина при output_active=0');
  b.shutdown();

  /* Worklet addModule rejected -> fallback ScriptProcessor. */
  const mod3 = makeMockModule();
  const env3 = makeFakeEnv(mod3, { workletReject: true });
  const c = mod.create(env3);
  st = await c.ensure();
  check(st.mode === 'script' && /addModule/.test(st.workletError || ''), 'reject: fallback в ScriptProcessor');
  c.shutdown();

  /* Нет AudioContext -> unavailable, без исключений. */
  const d = mod.create({ module: makeMockModule(), root: null, noAudioContext: true, manualTimer: true });
  const env4 = makeFakeEnv(makeMockModule(), { noAudioContext: true });
  const d2 = mod.create(env4);
  st = await d2.ensure();
  check(st.mode === 'unavailable' && st.available === false && st.error.length > 0,
        'no AudioContext: unavailable + error без исключения');
  d2.tick();
  d2.shutdown();

  /* Неверный sampleRate (не 48000) -> unavailable. */
  const env5 = makeFakeEnv(makeMockModule(), { sampleRate: 44100 });
  const e = mod.create(env5);
  st = await e.ensure();
  check(st.mode === 'unavailable' && /48000/.test(st.error), 'rate mismatch -> unavailable');
  e.shutdown();

  /* Autoplay policy: context suspended, resume rejected -> ошибка видна, игра не падает. */
  const env6 = makeFakeEnv(makeMockModule(), { resumeReject: true });
  const f = mod.create(env6);
  await f.ensure();
  f.tick();
  await Promise.resolve();
  st = f.status();
  check(st.mode === 'worklet' && /resume/.test(st.error || ''), 'autoplay reject: ошибка зафиксирована');

  /* Жест пользователя (capture listener) вызывает resume. */
  const listeners = env6._listeners;
  check(listeners.keydown && listeners.keydown.length >= 1, 'gesture: keydown listener установлен');
  f.shutdown();

  console.log('web_audio_test: PASS checks=' + checks);
}

main().catch(e => { console.error(String(e && e.stack ? e.stack : e)); process.exit(1); });
