/* mt_web_audio_worklet.js — T-259: AudioWorklet-процессор очереди блоков
 * as_render (48 кГц stereo). Main thread рендерит as_render в WASM и передаёт
 * готовые Float32Array-блоки через MessagePort (transferable, без SAB/COOP);
 * процессор проигрывает их sample-accurate по 128-фреймовым квантам WebAudio
 * и сообщает main-потоку underrun/queue статистику.
 *
 * Регистрируется как 'mt-web-audio'. Без внешних зависимостей.
 */
'use strict';

class MTWebAudioProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.queue = [];
    this.cur = null;
    this.curFrames = 0;
    this.curPos = 0;
    this.generation = 0;
    this.underruns = 0;
    this.blocksReceived = 0;
    this.blocksPlayed = 0;
    this.maxQueue = 0;
    this.lastStatsFrame = -100000;
    this.port.onmessage = (ev) => {
      const msg = ev && ev.data ? ev.data : null;
      if (!msg || !msg.type) return;
      if (msg.type === 'push') {
        if (msg.generation !== this.generation) return;
        if (!msg.samples || typeof msg.samples.length !== 'number') return;
        const frames = (msg.frames | 0) > 0 ? (msg.frames | 0) : Math.floor(msg.samples.length / 2);
        if (frames <= 0 || msg.samples.length < frames * 2) return;
        this.queue.push({ frames: frames, samples: msg.samples });
        this.blocksReceived++;
        if (this.queue.length > this.maxQueue) this.maxQueue = this.queue.length;
        /* Защита от переполнения при замыкании main-потока: не держим > 32
         * блоков (512 фреймов = 341 мс). */
        while (this.queue.length > 32) this.queue.shift();
        return;
      }
      if (msg.type === 'clear') {
        this.generation = (msg.generation | 0);
        this.queue.length = 0;
        this.cur = null;
        this.curFrames = 0;
        this.curPos = 0;
        this.postStats(true);
        return;
      }
      if (msg.type === 'ping') {
        this.postStats(true);
      }
    };
  }

  postStats(force) {
    const frame = (typeof currentFrame === 'number') ? currentFrame : 0;
    if (!force && frame - this.lastStatsFrame < 24000) return; /* ~2 раза/с */
    this.lastStatsFrame = frame;
    try {
      this.port.postMessage({
        type: 'stats',
        generation: this.generation,
        underruns: this.underruns,
        queue: this.queue.length,
        blocksReceived: this.blocksReceived,
        blocksPlayed: this.blocksPlayed,
        maxQueue: this.maxQueue
      });
    } catch (e) { /* канал закрыт при shutdown */ }
  }

  process(inputs, outputs) {
    const out = outputs && outputs[0];
    if (!out || out.length === 0) return true;
    const ch0 = out[0];
    const ch1 = out.length > 1 ? out[1] : null;
    const n = ch0 ? ch0.length : 128;
    if (ch0) ch0.fill(0);
    if (ch1) ch1.fill(0);
    let off = 0;
    while (off < n) {
      if (!this.cur || this.curPos >= this.curFrames) {
        if (this.queue.length === 0) {
          this.underruns++;
          if (this.underruns <= 4 || (this.underruns % 128) === 0) this.postStats(true);
          break;
        }
        const blk = this.queue.shift();
        this.cur = blk.samples;
        this.curFrames = blk.frames;
        this.curPos = 0;
        this.blocksPlayed++;
      }
      const avail = this.curFrames - this.curPos;
      const cnt = Math.min(n - off, avail);
      for (let i = 0; i < cnt; i++) {
        const si = (this.curPos + i) * 2;
        if (ch0) ch0[off + i] = this.cur[si];
        if (ch1) ch1[off + i] = this.cur[si + 1];
      }
      off += cnt;
      this.curPos += cnt;
      if (this.curPos >= this.curFrames) {
        this.cur = null;
        this.curPos = 0;
      }
    }
    if ((this.blocksPlayed & 31) === 0 && this.blocksPlayed > 0) this.postStats(false);
    return true;
  }
}

registerProcessor('mt-web-audio', MTWebAudioProcessor);
